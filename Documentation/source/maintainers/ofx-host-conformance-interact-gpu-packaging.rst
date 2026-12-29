.. _ofx-host-conformance-interact-gpu-packaging:

OFX host conformance: interacts, GPU, colour and packaging
==========================================================

This page is part of the :ref:`OpenFX 1.5.1 host conformance <ofx-host-conformance>` pages. The note on that page
says which code this page describes.

**Spec scope.** The headers ``ofxInteract.h``, ``ofxKeySyms.h``, ``ofxDrawSuite.h``,
``ofxGPURender.h`` and ``ofxColour.h``; the Reference pages ``ofxInteracts.rst``,
``ofxInteractActions.rst``, ``suites/ofxDrawSuiteReference.rst`` and the interact sections of
``ofxPropertiesByObject.rst``; and, for binary loading, the plug-in cache and plug-in versions,
``ofxPackaging.rst``, ``ofxPluginStruct.rst`` and ``ofxLoadingSequence.rst``.
Section 3 describes Natron's DrawSuite support.

**Spec reference abbreviations.** A bare ``:line`` in the spec column is in the header of that
section (``ofxInteract.h``, ``ofxDrawSuite.h``, ``ofxGPURender.h`` or ``ofxColour.h``).

**Code reference abbreviations.** HS is HostSupport (``libs/OpenFX/HostSupport/src/``); ofxhI,
ofxhIE, ofxhPC and ofxhAPI are its ``ofxhInteract.cpp``, ``ofxhImageEffect.cpp``,
``ofxhPluginCache.cpp`` and ``ofxhImageEffectAPI.cpp``. Natron paths are relative to the
repository root, or named without their directory.

Verdicts: **OK**; **MISSING** (not implemented); **WRONG** (implemented, but contradicts the spec); **PARTIAL** (partly implemented, or only in some cases); **N/A** (does not apply to Natron); **NEXT** (seen, but out of scope of these pages). The level column gives the strength of the spec statement (MUST, SHOULD, MAY) or DEFAULT for a default value. Spec references link to the upstream ``OFX_Release_1.5.1`` tag. Code references give the file and the function, method or property table (``...Stuffs``) they point to, so they stay valid when the code moves. Items marked **deliberate, won't fix** are known deviations that Natron keeps on purpose.

1. ofxInteract.h / ofxInteracts.rst / ofxInteractActions.rst
------------------------------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron + HostSupport
     - verdict
   * - I1
     - `ofxInteract.h:35-48 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L35-L48>`__ kOfxInteractPropSlaveToParam, "interact instance property (read/write)", default none; "will need to be redrawn if any of those parameters' values change"
     - DEFAULT / SHOULD
     - HS ofxhI ``interactInstanceStuffs`` declares it RW, dim 0. Overlays: Natron redraws the overlay of an effect at any change of one of its parameters (``EffectInstance::onKnobValueChanged_public``), which covers the slave parameters whatever the property says. Parameter interacts: at each change of a parameter on the main thread, ``EffectInstance::onKnobValueChanged_public`` redraws the parameter interacts of the effect whose property lists it, and at each time change ``EffectInstance::refreshExtraStateAfterTimeChanged`` (called for the nodes whose settings panel is open, which are the only ones whose parameter interacts are shown) redraws those whose property lists an animated parameter or one with an expression, reading the property each time, so that later changes of it are followed; the interact's own parameter redraws it too (``KnobGui::updateGuiInternal``). Test ``OfxOverlayInput.ParamInteractSlaveToParam``.
     - OK
   * - I2
     - `ofxInteract.h:50-56 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L50-L56>`__ kOfxInteractPropPixelScale, double X2, "interact instance and actions (read only)": "size of a real screen pixel under the interact's canonical projection"
     - MUST (valid value)
     - Hooked on instance and args (ofxhI ``interactInstanceStuffs``, ``interactArgsStuffs`` and ``Instance::Instance``). Viewer: ``ViewerGL::getPixelScale`` (Gui/ViewerGL.cpp) = 1/zoom, in Qt logical pixels, not device pixels (the Natron extension kOfxInteractPropScreenPixelRatio gives the ratio). Param interact: 1,1 (Gui/CustomParamInteract.cpp ``CustomParamInteract::getPixelScale``), consistent with its pixel projection. A screen pixel is a logical pixel on HiDPI screens, as the DrawSuite implies ("The host should adjust for screen density"); see :ref:`ofx-host-conformance-ambiguities`.
     - OK (by decision: logical pixels)
   * - I3
     - `ofxInteract.h:60-69 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L60-L69>`__ kOfxInteractPropBackgroundColour, double X3, 0..1, RO on instance and in Draw args
     - MUST
     - Hooked (ofxhI ``interactInstanceStuffs``, ``interactArgsStuffs`` and ``Instance::Instance``). Viewer: clear colour (ViewerGL.cpp ``ViewerGL::getBackgroundColour``). Param interact: 0,0,0 (CustomParamInteract.cpp ``CustomParamInteract::getBackgroundColour``).
     - OK
   * - I4
     - `ofxInteract.h:71-83 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L71-L83>`__ kOfxInteractPropSuggestedColour, RO, default 1.0; "If a host does not support such a colour, it should return kOfxStatReplyDefault"
     - SHOULD
     - HS ofxhI ``interactInstanceStuffs`` dim 0/3 via getDimension hook (ofxhI); getters throw ``Property::Exception(kOfxStatReplyDefault)`` when unsupported (ofxhI ``Instance::getDoubleProperty`` and ``Instance::getDoublePropertyN``). Overlay: node overlay colour (Engine/OfxOverlayInteract.cpp ``OfxOverlayInteract::getSuggestedColour``); param interact: none (OfxOverlayInteract.cpp ``NatronOverlayInteractSupport::n_getSuggestedColour``).
     - OK
   * - I5
     - `ofxInteract.h:86-93 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L86-L93>`__ kOfxInteractPropPenPosition, canonical coords, in Pen\* args
     - MUST
     - ofxhI ``Instance::setPenArgProps``; viewer passes canonical pos (transformed for NATRON_TRANSFORM_AFFECTS_OVERLAYS); param interact: widget pixels, y flipped (CustomParamInteract.cpp ``CustomParamInteract::mousePressEvent``), which is its canonical space.
     - OK
   * - I6
     - `ofxInteract.h:95-101 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L95-L101>`__ kOfxInteractPropPenViewportPosition, int X2, "openGL viewport coordinates, with 0,0 being at the bottom left"
     - MUST (valid value)
     - Viewer overlays: ``ViewerGL`` passes Qt widget coordinates (origin top-left), which Natron's own overlays use; ``OfxEffectInstance::onOverlayPenDown``/``PenMotion``/``PenUp`` convert them with ``NatronOverlayInteractSupport::toPenViewportPosition`` (Engine/OfxOverlayInteract.cpp): y = viewport height - 1 - y, so 0,0 is at the bottom left. Param interacts: y flipped in ``CustomParamInteract::mousePressEvent``/``mouseMoveEvent``/``mouseReleaseEvent``. On HiDPI screens the unit is the logical pixel, as for I2.
     - OK
   * - I7
     - `ofxInteract.h:104-112 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L104-L112>`__ kOfxInteractPropPenPressure, 0..1; "If a pen has only two states (eg: a mouse button), these should map to 0.0 and 1.0"
     - SHOULD
     - Viewer (``ViewerGL::mouseMoveEvent``, ``mouseReleaseEvent``, ``tabletEvent``): mouse press 1.0, mouse motion 1.0 with a button down and 0.0 without one (mouse tracking is on), release 0.0; tablets give their pressure, 0.0 for hover and pen up. Param interact (``CustomParamInteract``): press 1.0, motion 1.0 with a button down else 0.0, release 0.0.
     - OK
   * - I8
     - `ofxInteract.h:114-130 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L114-L130>`__ kOfxInteractPropBitDepth / HasAlpha, descriptor+instance RO
     - MUST
     - HS ofxhI ``interactDescriptorStuffs``, set in ``Descriptor::describe`` (ofxhI), instance chains to descriptor (ofxhI ``Instance::Instance``). Overlay: 8, alpha (OfxEffectInstance.cpp ``OfxEffectInstance::tryInitializeOverlayInteracts``); param: 8, no alpha (same function), matching "double buffered 24 bit RGB" (`ofxInteracts.rst:140 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxInteracts.rst?plain=1#L140>`__).
     - OK
   * - I9
     - `ofxInteract.h:146-169 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L146-L169>`__ Describe: inArgs/outArgs NULL; kOfxStatFailed "the host should ignore the interact"; ErrMemory "describe may be called again after a memory purge"
     - MUST / MAY
     - ofxhI ``Descriptor::describe`` passes NULL,NULL; failure sets eFailed and every later callEntry returns kOfxStatFailed (ofxhI ``Descriptor::describe``, ``Descriptor::callEntry`` and ``Instance::Instance``). No retry after ErrMemory (MAY).
     - OK
   * - I10
     - `ofxInteracts.rst:184 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxInteracts.rst?plain=1#L184>`__ "The host must first call the effect's Describe action before calling its interact Describe action"
     - MUST
     - Overlay descriptor is described lazily from the described effect descriptor (ofxhIE ``Descriptor::getOverlayDescriptor``); param interacts described in tryInitializeOverlayInteracts after instance creation (OfxEffectInstance.cpp).
     - OK
   * - I11
     - `ofxInteract.h:172-195 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L172-L195>`__ CreateInstance: NULL args, "kOfxStatFailed in which case the host should ignore this interact"
     - MUST
     - ofxhI ``Instance::createInstanceAction``: OK/ReplyDefault -> eCreated else eFailed, later calls return Failed. Natron ignores the return value but the state guards it.
     - OK
   * - I12
     - `ofxInteract.h:198-224 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L198-L224>`__ DestroyInstance: pre "kOfxActionCreateInstance has been called"; host "should continue destruction regardless"
     - MUST
     - ofxhI ``Instance::~Instance`` only if eCreated, return ignored.
     - OK
   * - I13
     - `ofxInteracts.rst:186-187 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxInteracts.rst?plain=1#L186-L187>`__ "An interact instance must always be associated with an effect instance, so it gets created after the effect and destroyed before the effect."
     - MUST
     - ``~OfxEffectInstance`` (and ``suspendSingleInstance``) call ``OfxEffectInstance::destroyInteracts`` before the effect's kOfxActionDestroyInstance: it sends kOfxActionDestroyInstance to the param interacts of this instance (``OfxParamOverlayInteract::destroyInstanceAction``) and removes them from their knobs, then resets the overlay interact. A param interact still held by the GUI (``CustomParamInteract``, ``CurveWidget``) is then marked failed, with no effect or param pointer, so it gets no further action.
     - OK
   * - I14
     - `ofxInteract.h:227-264 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L227-L264>`__ Draw inArgs: kOfxPropEffectInstance, PixelScale, BackgroundColour, kOfxPropTime, RenderScale
     - MUST
     - ``Instance::initArgProp`` (ofxhI) sets all of them (+ Nuke view, Natron picker colour, screen ratio, key modifiers, kOfxPropInstanceData). kOfxPropTime is the viewer's time for an overlay, and the current frame of the timeline for a parameter interact (CustomParamInteract.cpp ``CustomParamInteract::paintGL``) and for the background interact of a parametric parameter (CurveWidget.cpp ``CurveWidget::paintGL``); both are drawn again when the frame changes (the ``CustomParamInteract`` constructor, ``KnobGuiParametric::createWidget``; test Tests/gui/test_parametric_background_time.py). The inArgs of every interact action are read-only for the plug-in (ofxhI ``interactArgsStuffs``; a write succeeds with one warning, Natron's ``ePluginReadOnlyWarn`` policy, core R2).
     - OK
   * - I15
     - `ofxInteract.h:254-257 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L254-L257>`__ Draw pre: "the openGL context for this interact has been set", "projection matrix will correspond to the interact's canonical view"; `ofxInteracts.rst:92-95 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxInteracts.rst?plain=1#L92-L95>`__ overlay GL_PROJECTION canonical, GL_MODELVIEW identity; `ofxInteracts.rst:134-138 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxInteracts.rst?plain=1#L134-L138>`__ param interact ortho -0.5..w-0.5
     - MUST
     - Overlay draw runs in ViewerGL::paintGL with the viewer projection; ``OGLContextSaver`` saves/restores state (OfxOverlayInteract.cpp ``OfxOverlayInteract::drawAction``). Param: glOrtho(-0.5, w-0.5, -0.5, h-0.5), modelview identity (CustomParamInteract.cpp ``CustomParamInteract::paintGL``).
     - OK
   * - I16
     - `ofxInteract.h:263 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L263>`__ Draw returns kOfxStatFailed: "the host should ignore this interact in future"
     - SHOULD
     - After a Draw that returns kOfxStatFailed, Natron's interacts (``OfxOverlayInteract`` and ``OfxParamOverlayInteract``, through ``NatronOverlayInteractSupport::callEntryUnlessIgnored``) fail every later action without calling the plug-in, but kOfxActionDestroyInstance: the overlay or parameter interact is no longer drawn and gets no pen, key or focus action, and the viewer passes the events on; the error log says so once. Test ``OfxOverlayInput.IgnoredAfterFailedDraw``. Plug-ins written with the Support library return kOfxStatFailed from Draw only when it throws.
     - OK
   * - I17
     - `ofxInteract.h:236-238 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L236-L238>`__ / `ofxInteracts.rst:85 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxInteracts.rst?plain=1#L85>`__ "If this is called via ...OverlayInteractV2, drawing MUST use DrawSuite"; V1 SHOULD use OpenGL
     - MUST (host side: choose entry)
     - HS ``Base::isOverlayInteractV2`` (ofxhImageEffect.cpp) picks V2 only if ``gImageEffectHost->supportsDrawSuite()`` and the plug-in has a V2 entry, and V1 when it has both and the host's ``preferOverlayInteractV1()`` is true. Natron's ``OfxHost`` returns true for both (Engine/OfxHost.h): a V2-only plug-in gets its V2 overlay, drawn with the DrawSuite (section 3), and a plug-in with both gets its V1 (OpenGL) overlay. The spec does not say which one a host must pick when both are set.
     - OK
   * - I18
     - `ofxInteract.h:240-242 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L240-L242>`__, `ofxInteracts.rst:97-100 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxInteracts.rst?plain=1#L97-L100>`__ overlays must not swap buffers; `ofxInteracts.rst:142-144 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxInteracts.rst?plain=1#L142-L144>`__ "A parameter's interact draw function will have full responsibility for ... swapping buffers"
     - MUST (host provides swap for param interacts)
     - interactSwapBuffers -> ``n_swapBuffers`` -> the ``swapOpenGLBuffers`` of the interact's widget: ``CustomParamInteract`` (a param interact), ``CurveWidget`` (the background interact of a parametric param) or ``ViewerGL`` (an overlay that swaps anyway). Each one does nothing during its ``paintGL()`` (the QOpenGLWidget presents its frame buffer when paintGL returns) and calls ``update()`` otherwise, so an interact that swaps in Draw does not schedule a new paint, which would draw it again, forever; a swap outside a paint still redraws. Test Tests/gui/test_interact_swap_buffers.py.
     - OK
   * - I19
     - `ofxInteract.h:267-302 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L267-L302>`__ PenMotion: "issued whenever the pen moves an the interact's has focus ... whether the pen is currently up or down"; inArgs incl. PenPosition, PenViewportPosition, PenPressure; pre: GainFocus called
     - MUST (args) / SHOULD (focus)
     - Args: ``Instance::penAction`` (ofxhI; see I6, I7 for the values). Focus is the keyboard focus of the viewer's widget tree: the ``ViewerTab`` or one of its children (``ViewerTab::updateOverlaysFocus``, from an application event filter at each FocusIn and FocusOut). Inside Natron the focus follows the mouse: the mouse over the viewer gives it the focus (``PanelWidget::enterEventBase``), unless a text field keeps it (``Gui::isFocusStealingPossible``: a Natron text field, a ``LineEdit`` such as a parameter's field, a filter field or a node's name in its settings panel, from the click that gives it the focus until Return commits its text, and while text is typed; a plain ``QLineEdit`` and the multi-line text fields, the Script Editor and a multi-line parameter, always). After Return with the mouse already over the viewer, the viewer takes the focus at once (``LineEdit::giveFocusToPanelUnderMouse``). A click gives it (``setFocus()`` in ``ViewerGL::mousePressEvent``). Natron's windows get the keyboard focus only from the system. An OpenFX interact gets GainFocus when the viewer gets the focus, before the pen motions of the hover, and gets PenMotion, PenDown, PenUp and the key actions only after that GainFocus from the viewer (``ViewerTabPrivate::overlayMayGetEvents``): none while the viewer doesn't have the focus or its window isn't the active one. On a click that gives the viewer the focus, a PenMotion at the click comes between GainFocus and PenDown (``ViewerTab::notifyOverlaysPenDown``). Natron's own overlays (Roto, Tracker), and the handles that Natron draws for a plug-in without an interact, are not OpenFX interacts: they get the pen motions of the hover also without the focus. An overlay that appears while the viewer has the focus (its node created, activated or enabled, its settings panel opened) gets GainFocus then if the viewer's window (the main window, or the floating window of its pane) is the active one (``Gui::giveFocusToNewOverlaysLater``, ``ViewerTab::giveFocusToNewOverlaysNow``), else when the window is activated again and gives the viewer the focus back, and in any case before its first pen or key action (``ViewerTab::giveFocusToNewOverlays``, Gui/ViewerTab20.cpp). Param interacts get the focus on click (I24). See :ref:`ofx-host-conformance-ambiguities`. Tests: Tests/gui/test_overlay_focus.py, test_hover_focus_committed_field.py, test_overlay_builtin_hover.py.
     - OK
   * - I20
     - `ofxInteract.h:293-300 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L293-L300>`__, 331-338, 367-374 post: "if the instance returns kOfxStatOK the host should not pass the pen motion to any other interactive object" (PenMotion/Down/Up)
     - SHOULD
     - PenDown/PenMotion/KeyDown/KeyRepeat stop at the first overlay that traps (``return true``, Gui/ViewerTab20.cpp ``ViewerTab::notifyOverlaysPenDown``, ``ViewerTab::notifyOverlaysPenMotion`` and their ``_internal`` helpers, ``ViewerTab::notifyOverlaysKeyDown_internal`` and ``ViewerTab::notifyOverlaysKeyRepeat_internal``). PenUp and KeyUp are sent to all overlays (``didSomething |= caught``, ViewerTab20.cpp ``ViewerTab::sendOverlaysPenUp``, called by ``notifyOverlaysPenUp``, and ``ViewerTab::notifyOverlaysKeyUp``), deliberately, so that every overlay sees the release.
     - PARTIAL (deliberate, won't fix)
   * - I21
     - `ofxInteract.h:378-476 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L378-L476>`__ KeyDown/Up/Repeat inArgs: kOfxPropKeySym, kOfxPropKeyString ("UTF8 string representing a character key that was pressed ... in which case this is \\"\\""), Time, RenderScale
     - MUST
     - The Engine key API (``EffectInstance::onOverlayKeyDown`` etc.) carries the key's text (``QKeyEvent::text()``); ``OfxEffectInstance::onOverlayKeyDown``/``KeyUp``/``KeyRepeat`` and ``CustomParamInteract::keyPressEvent``/``keyReleaseEvent`` pass it through ``NatronOverlayInteractSupport::keyStringFromText``: its UTF-8, or "" for keys that give a control character (Return, Tab, Escape, Ctrl+letter).
     - OK
   * - I22
     - `ofxKeySyms.h:13-29 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxKeySyms.h#L13-L29>`__, 108-118 kOfxPropKeySym: "raw key press", values from ofxKeySyms.h; kOfxKey_Unknown when the key has a UTF8 value but no keysym
     - MUST (valid values)
     - ``QtEnumConvert::fromQtKey`` (Gui/QtEnumConvert.cpp) maps Qt keys to the kOfxKey\_\* values of Global/KeySymbols.h; unmapped keys -> Key_Unknown (0). Letters are always the uppercase keysym (Qt::Key_A -> kOfxKey_A) regardless of Shift, which fits "raw key press".
     - OK
   * - I23
     - `ofxInteract.h:478-526 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L478-L526>`__ GainFocus/LoseFocus inArgs (EffectInstance, PixelScale, BackgroundColour, Time, RenderScale); `ofxInteracts.rst:189-191 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxInteracts.rst?plain=1#L189-L191>`__ "should be issued a gain focus action before any key or pen actions ... and a lose focus action when it goes"
     - SHOULD
     - Args: ofxhI ``Instance::gainFocusAction`` and ``Instance::loseFocusAction``. Viewer: GainFocus as in I19. LoseFocus goes to the overlays that got GainFocus from the viewer (``ViewerTab::takeFocusFromOverlays``), when the focus leaves its widget tree, and when the viewer is removed (``ViewerTab::notifyOverlaysViewerRemoved``, from ``Gui::removeViewerTab`` and ``~ViewerTab``), which gets no FocusOut. Never in the middle of a drag: when the focus goes while a mouse button is down, LoseFocus comes after its PenUp (``notifyOverlaysPenUp``), or once the dialog is gone when the focus went to a dialog shown during the drag, whose PenUp the viewer never gets; the drag keeps its pen actions until then but gets no key action. A held mouse button keeps the focus where the drag started, so only a window deactivation, a dialog or a programmatic focus change can move it during a drag, and only the last one, inside Natron's window, can bring the dragging viewer a key from elsewhere (a modifier that Natron passes on); only a viewer removed during a drag, and a dialog that took the drag's PenUp, end the drag without a PenUp. When the focus goes while a dialog shows (a plug-in's message), the LoseFocus waits until the last dialog is gone (``ShowingDialogScope`` in Gui/GuiAppInstance.cpp, then ``ViewerTab::giveFocusToNewOverlaysNow``), and the interact gets no pen or key action meanwhile, unless the focus comes back to the viewer first. An overlay has one interact for all the viewers: a viewer that gets the focus first takes it from the other viewers (``ViewerTab::takeFocusFromOtherViewers``), and gives none to an overlay whose drag goes on in another viewer until its PenUp. Key actions: an OpenFX interact gets them only after its GainFocus from the viewer, so only while the viewer has the focus and its window is the active one. The keys that Natron passes to a viewer without the focus (``Gui::keyPressEvent`` and ``keyReleaseEvent``: a modifier key to the first viewer, a key that no other panel took to the panel of the last click) still reach the viewer and its shortcuts, but no OpenFX interact; a viewer gets each modifier key once, from the focus, the panel of the last click or the first viewer. The overlays and the parameter interacts get the state of the modifiers in every interact action, draw, pen, key and focus (``kOfxInteractPropKeyModifiers``, proposed for OFX 1.6, which the Support library reads), so they don't need the key actions of the modifier keys. See :ref:`ofx-host-conformance-ambiguities`. Test: Tests/gui/test_overlay_focus.py.
     - OK
   * - I24
     - `ofxInteracts.rst:161-182 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxInteracts.rst?plain=1#L161-L182>`__ param interacts receive pen/key/focus actions "whenever the interact has the input focus"
     - SHOULD
     - The ``CustomParamInteract`` constructor sets ``Qt::StrongFocus``: a click (or Tab) gives the widget the focus before the press is delivered, ``focusInEvent``/``focusOutEvent`` send GainFocus/LoseFocus, and ``keyPressEvent``/``keyReleaseEvent`` send KeyDown/KeyRepeat/KeyUp, passing unused keys on to the panel. Without mouse tracking, pen motion only arrives with a button down, i.e. after the click that gave the focus.
     - OK
   * - I25
     - `ofxInteracts.rst:63-70 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxInteracts.rst?plain=1#L63-L70>`__ one interact instance used in several views, "the relevant properties controlling the view being changed before any action"
     - MUST
     - ``setCurrentViewportForOverlays`` before each viewer's actions (``OfxEffectInstance::setCurrentViewportForOverlays``, OfxEffectInstance.cpp; called by ``ViewerTab::drawOverlays`` and the ``notifyOverlays*`` and ``sendOverlay*`` functions of ViewerTab20.cpp); hooks read the calling viewport.
     - OK
   * - I26
     - `ofxInteract.h:531-543 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L531-L543>`__ OfxInteractSuiteV1: swapBuffers, redraw, getPropertySet
     - MUST
     - ofxhI ``interactSwapBuffers``, ``interactRedraw`` and ``interactGetPropertySet``, version 1 only (ofxhI ``GetSuite``). redraw: overlay -> redraw/queue all viewers (OfxOverlayInteract.cpp ``OfxOverlayInteract::redraw``); param -> ``update()`` (CustomParamInteract.cpp ``CustomParamInteract::redraw``). getPropertySet returns the instance (or descriptor) property set.
     - OK
   * - I27
     - `ofxParam.h:130-139 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L130-L139>`__ kOfxParamHostPropSupportsCustomInteract; `ofxInteracts.rst:112-119 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxInteracts.rst?plain=1#L112-L119>`__ the interact "will completely replace the parameters default user interface in the 'paged' and hierarchical interfaces, but ... not ... in any animation sheet"
     - MUST (if advertised)
     - Host sets 1 (Engine/OfxHost.cpp ``OfxHost::setProperties``). KnobGui replaces the widget by CustomParamInteract (Gui/KnobGui.cpp ``KnobGui::createGUI``), the curve editor keeps the param.
     - OK
   * - I28
     - `ofxParam.h:207 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L207>`__ kOfxParamPropInteractSize "set by a host to indicate the current size of a custom interface ... plugin parameter instance (read only)", double x2
     - MUST
     - ``OfxParamOverlayInteract::setSize`` (Engine/OfxOverlayInteract.cpp), called from ``CustomParamInteract::resizeGL``, sets the size on the parameter instance as a double, and also on the interact descriptor as an int for the Support library (``OFX::ParamInteract::getInteractSize()`` reads the interact).
     - OK
   * - I29
     - `ofxParam.h:218-240 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L218-L240>`__ kOfxParamPropInteractSizeAspect ("the custom interface ... will be of a size with this aspect ratio"), MinimumSize ("Any custom interface will not be less than this size"), PreferedSize ("A host should attempt to set ... to be this size") — param descriptor properties
     - MUST / SHOULD
     - The plug-in sets these on the *param* descriptor (HS ofxhParam.cpp), the Support library on the interact descriptor (``OFX::ParamInteractDescriptor``). ``OfxParamOverlayInteract::getMinimumSize``/``getPreferredSize``/``getPixelAspectRatio`` (Engine/OfxOverlayInteract.cpp) read the parameter instance, and the interact descriptor when the parameter has the default value; the aspect as a double. ``CustomParamInteract`` applies the minimum size, rounded up (``minimumSizeHint``; with an aspect of 0, ``setMinimumSize``), and the preferred size (``sizeHint``). With an aspect other than 0, it has a ``Maximum`` horizontal and a ``Fixed`` vertical size policy, and the height of its size hint is that of the aspect ratio for the width it has (``CustomParamInteract::sizeHint``, ``heightForWidth``, updated at each width change), not a Qt height for width, which the settings panel's tab widget would ask for a width of 0: the widget gets its preferred size when the settings panel has room for it, and is otherwise narrower, with the aspect ratio, never below its minimum size. That height is also its minimum height, so that a floating settings panel shorter than its contents scrolls instead of squeezing it. Where scroll bars take room (Linux, Windows), the height for the width could loop at the height where the panel's vertical scroll bar appears (with the bar, the interact is narrower, so shorter, so the bar goes): a width that goes back to the previous one by at most the scroll bar's width keeps its height (``CustomParamInteract::resizeEvent``), so the layout settles, with an aspect ratio off by at most the scroll bar's width until the next width change. The settings panel's height is the size hint of its current page plus the real height of the tab bar and frame (``DockablePanelTabWidget::sizeHint``: 22 px on macOS, 30 px with Natron's style sheet on Linux), so that no row is squeezed. With the default aspect, 1, a wide interact that sets no aspect is square when the panel is narrower than its preferred width. See :ref:`ofx-host-conformance-ambiguities`. Test: Tests/gui/test_param_interact_aspect.py.
     - OK

2. ofxDrawSuite.h (RB-2.6)
--------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron + HostSupport
     - verdict
   * - D1
     - `ofxDrawSuite.h:21-22 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxDrawSuite.h#L21-L22>`__, ofxCore "If the host does not implement a requested suite ... it should return NULL"
     - MUST
     - HS ``Host::fetchSuite`` (ofxhImageEffect.cpp) returns the suite only if ``supportsDrawSuite()``, and only version 1 (``Interact::GetDrawSuite``). Natron's ``OfxHost::supportsDrawSuite()`` returns true, so fetchSuite(kOfxDrawSuite, 1) succeeds.
     - OK
   * - D2
     - `ofxDrawSuite.h:28-34 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxDrawSuite.h#L28-L34>`__ kOfxInteractPropDrawContext, pointer, RO in Draw inArgs
     - MUST (if supported)
     - HS ``Interact::Instance::drawAction`` (ofxhInteract.cpp) sets it to the interact instance's handle during Draw only, and back to NULL after it (also when the plug-in throws).
     - OK
   * - D3
     - `ofxDrawSuite.h:86-175 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxDrawSuite.h#L86-L175>`__ getColour/setColour/setLineWidth/setLineStipple/draw/drawText return codes (OK, ErrValue, Failed outside Draw)
     - MUST (if supported)
     - HS wrappers (``drawGetColour`` ... ``drawDrawText``, ofxhInteract.cpp) return kOfxStatFailed for a NULL or wrong context or outside Draw, and validate std_colour, pattern, primitive and point counts (Lines even, Rectangle/Ellipse exactly 2, Polygon >= 3), text and pos (kOfxStatErrValue). Natron's interacts implement the hooks with ``OfxDrawSuiteGL`` (section 3). setLineWidth returns kOfxStatFailed for a negative, NaN or infinite width (the spec lists only OK and Failed for it), and setColour kOfxStatErrValue for NULL (not in its list; harmless).
     - OK
   * - D4
     - `ofxDrawSuite.h:82-84 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxDrawSuite.h#L82-L84>`__ "To use this, the plugin must use kOfxImageEffectPluginPropOverlayInteractV2"
     - —
     - The suite works for any interact during its Draw, so also for V1 overlays and param interacts (beyond the spec, harmless); a V2 overlay is used as I17 says.
     - OK

3. The DrawSuite support
------------------------

- ``OfxHost::supportsDrawSuite()`` returns true (Engine/OfxHost.h), so fetchSuite(kOfxDrawSuite, 1) succeeds and V2-only overlays are used; a plug-in that has both a V1 and a V2 overlay gets the V1 (OpenGL) one (``OfxHost::preferOverlayInteractV1()``). Test: Tests/OfxDrawSuite_Test.cpp. See rows I17 and D1.

- ``OfxDrawSuiteGL`` (Engine/OfxDrawSuiteGL.cpp), a thin adapter over HostSupport's ``OFX::Host::Interact::OpenGLDrawSuite`` (ofxhDrawSuiteOpenGL.h) and the OpenGL DrawSuite core of libs/OpenFX (include/ofxDrawSuiteOpenGL.h), draws in the calling viewport's GL context, for overlay interacts and (beyond the spec, harmless) param interacts; the state is reset to opaque white, width 0, solid at each Draw (``beginDraw``).

  - getColour: Background black, Active green, Selected/MarqueeFG = the selection colour of the preferences, MarqueeBG = the selection colour at 0.25 alpha, Deselected/Text white; invalid -> kOfxStatErrValue. OK.

  - setColour; lines and fills are drawn with "over" blending (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA). OK.

  - setLineWidth: 0 -> an aliased line of one screen pixel (max(1, round(ratio)) device pixels), non-zero -> GL_LINE_SMOOTH with width x screen pixel ratio ("The host should adjust for screen density"). Negative/NaN/inf -> kOfxStatFailed. OK.

  - setLineStipple: glLineStipple patterns scaled by the pixel ratio; invalid -> kOfxStatErrValue. OK.

  - draw: Lines/LineStrip/LineLoop/Polygon as the GL primitives, Rectangle as a filled quad from 2 corners, Ellipse as an unfilled line loop inside the 2-corner box. OK.

  - drawText: the viewport's font (``OverlaySupport::renderText``), with the alignment flags incl. CenterH (Left\|Right) and CenterV (Top\|Baseline), in the current colour with its alpha ("over" compositing, `ofxDrawSuite.h:99-104 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxDrawSuite.h#L99-L104>`__). A viewport that can't draw text gets a built-in 5x7 font (printable ASCII). OK.

  - Shadows (Natron extension, a preference, on by default): lines, outlines and text are drawn a second time, one device pixel right and down, in black under the element, as Natron's own OpenGL overlays. Plug-ins can't ask for them.

- The DrawSuite support does not affect rows I1, I2, I16, I19, I20 and I23 (it only adds the DrawSuite hooks and the text helpers).

4. ofxGPURender.h
-----------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron + HostSupport
     - verdict
   * - G1
     - `ofxGPURender.h:41-59 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L41-L59>`__ kOfxImageEffectPropOpenGLRenderSupported, host descriptor RO; plug-in default "false"; V1.4 instance may switch
     - MUST / DEFAULT
     - Host: ``OfxHost::setProperties()`` sets "true" only if the startup probe found an OpenGL renderer, before the plug-in scan, so a plug-in that needs OpenGL can refuse in describe, as the spec asks, and the plug-in scan doesn't offer an OpenGL "needed" plug-in when it is "false" (HostSupport's ``ImageEffect::canRenderOnHost()``); the plug-in cache has one file per value (``getCacheFilePath()``). It doesn't depend on the preferences: with OpenGL rendering disabled there, a "needed" plug-in says at render why it can't render (``Node::getOpenGLRenderUnavailableMessage``). Plug-in default "false" (HS); the instance value is read at render time (``OfxEffectInstance::supportsOpenGLRender``).
     - OK
   * - G2
     - `ofxGPURender.h:63-87 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L63-L87>`__ kOfxOpenGLPropPixelDepth: "the host will try to provide buffers/textures in one of the supported formats"
     - SHOULD
     - Declared (ofxhIE ``effectDescriptorStuff``). HostSupport's OpenGL render (``textureDepth()`` in opengl/ofxhOpenGLRender.cpp) gives the output texture and the input textures loaded without a ``format`` the image's depth if the plug-in lists it (or lists none), else the first of Float, Half, Short and Byte that it lists (``Base::isOpenGLPixelDepthSupported``, ofxhIE); a requested ``format`` is honoured.
     - OK
   * - G3
     - `ofxGPURender.h:90-114 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L90-L114>`__ kOfxImageEffectPropOpenGLEnabled in Render/BeginSequence/EndSequence inArgs
     - MUST
     - ofxhIE ``Instance::beginRenderAction``, ``Instance::renderAction`` and ``Instance::endRenderAction``; Natron passes args.useOpenGL / isOpenGLRender.
     - OK
   * - G4
     - `ofxGPURender.h:118-150 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L118-L150>`__ texture handle props TextureIndex/Target (RO) and the clipGetImage set
     - MUST
     - HS ``ImageEffect::Texture`` (ofxhClip.cpp ``textureStuffs``) declares TextureIndex/Target RO; ``RenderSession::loadTexture()`` (opengl/ofxhOpenGLRender.cpp) returns a ``RenderSession::Handle`` with the texture's index and target and the image properties.
     - OK
   * - G5
     - `ofxGPURender.h:153-167 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L153-L167>`__ kOfxImageEffectPropCPURenderSupported (1.5.1), host RO, default "true"
     - DEFAULT
     - Host "true", plug-in default "true" (ofxhIE ``hostStuffs`` and ``effectDescriptorStuff``). A plug-in with CPU "false" and OpenGL "true" is treated as GL-needed (``OfxHost::applyCPURenderSupport``). A plug-in whose OpenGL is "needed" and that set CPU to "true" itself renders as one whose OpenGL is "true": on the CPU when OpenGL is off in the plug-in's switch in Preferences > Plug-ins, in the project or on the node, after a failed context attach, and again after a failed OpenGL render (HostSupport's ``ImageEffect::canRenderOnCPU()``, ``OfxEffectInstance::canRenderOnCPU()``, ``Node::getCurrentOpenGLRenderSupport()``, which also applies the plug-in's switch to a plug-in whose OpenGL is "true"); the spec doesn't define this pair of values, and HostSupport departs from the spec here, with a warning; with the default, it may not render on the CPU. A plug-in with CPU "false" is offered only while the host property of one of its GPU APIs is "true", from the plug-in scan on and again after each re-probe of a GPU API, which rebuilds the plug-in menus ("A host SHOULD NOT offer a plug-in that sets this property to "false" if none of these GPU APIs is supported by both the host (on its descriptor) and the plug-in", NatronGitHub/openfx's ofxGPURender.h; HostSupport's ``ImageEffect::canRenderOnHost()``, applied by ``OfxHost::canOfferPlugin()``; its existing nodes, and those of a project that loads or of a PyPlug, stay), and never rendered on the CPU (``EffectInstance::canRenderOnCPU``): it renders with the first GPU API it supports that can render the frame, else the render fails with a persistent message, also when none of the GPU APIs it supports can render in this build (``chooseGPUApi``, ``renderRoI``); tests ``Tests/OpenCLRender_Test.cpp`` (GPUApisNoCPU), ``CUDARender.ReprobeChangesThePluginsOffered`` and ``OfxCPURenderSupport.ProjectNodeOfAPluginNotOfferedFailsToRender``.
     - OK
   * - G6
     - `ofxGPURender.h:171-191 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L171-L191>`__ "If a plug-in returns kOfxStatGLRenderFailed, the host should retry the render with OpenGL rendering disabled"; GLOutOfMemory: "may ... free resources on the GPU and retry"
     - SHOULD / MAY
     - In an OpenGL render, ``OfxEffectInstance::render`` maps kOfxStatGPURenderFailed, kOfxStatGPUOutOfMemory and kOfxStatErrMemory (the status of a failed clipLoadTexture, G7) to eStatusOutOfMemory, and ``renderRoI`` renders the frame again without OpenGL if the plug-in can render on the CPU (HostSupport's ``OpenGL::cpuRetryAllowed()`` rule, ``ImageEffect::canRenderOnCPU()``: also a plug-in whose OpenGL is "needed" when it set kOfxImageEffectPropCPURenderSupported to "true" itself, not with the default), else fails with a persistent message; tests ``Tests/OpenGLRenderFailed_Test.cpp`` and ``OfxOpenGLSupport.ContextAttachFailedNeededWithCPU``. GPUOutOfMemory goes straight to the CPU: the GPU resources are not freed for an OpenGL retry, which the spec allows ("may").
     - OK
   * - G7
     - `ofxGPURender.h:199-282 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L199-L282>`__ clipLoadTexture: format honoured, Output clip binds the render target (may be done before Render), region clipped to RoD / default RoI; returns Failed (black), ErrBadHandle, ErrMemory
     - MUST
     - HS clipLoadTexture gets the textures from HostSupport's ``RenderSession::loadTexture()``; the output FBO is bound before render. It returns kOfxStatErrMemory for a ``std::bad_alloc``, when OpenGL is out of memory, or when the texture is larger than ``GL_MAX_TEXTURE_SIZE`` (``Texture::TooLarge``), and kOfxStatFailed for the other errors (no texture format); the frame is then rendered again on the CPU in both cases (``RenderSession::inputFailed()``, G6; test ``Tests/OpenGLRenderFailed_Test.cpp``). The remaining kOfxStatFailed returns (no image at that time, a NaN time) are the spec's "could not be loaded".
     - OK
   * - G8
     - `ofxGPURender.h:284-305 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L284-L305>`__ clipFreeTexture
     - MUST
     - ``clipFreeTexture`` (ofxhIE) releases the handle: a ``RenderSession::Handle`` deletes the texture of an input clip, and leaves the output texture to the host.
     - OK
   * - G9
     - `ofxGPURender.h:308-324 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L308-L324>`__ flushResources: kOfxStatOK "the host has actually released some resources", kOfxStatReplyDefault "nothing the host could do"
     - MUST (return semantics)
     - ``OfxHost::flushOpenGLResources`` deletes the idle textures of the plug-in's context, current on its thread (``GPUContextPool::trimTexturePools()``), and returns kOfxStatOK if it deleted some, kOfxStatReplyDefault otherwise; the other contexts delete theirs when they are next current (test ``OpenGLRenderers.TexturePoolSharedByTheContextsAndTrimmed``).
     - OK
   * - G10
     - `ofxGPURender.h:329-360 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L329-L360>`__ ContextAttached: inArgs/outArgs NULL; no second attach without detach; kOfxStatFailed -> "the host should not attempt to run the plug-in in OpenGL render mode"
     - MUST / SHOULD
     - One attach per instance and context, held by HostSupport's ``OpenGL::Attachment`` until it is detached (``OpenGLRenderScope`` in ``EffectInstance::renderRoI``). Natron passes a Natron-extension outArgs (kNatronOfxImageEffectPropOpenGLContextData) on Attached, and inArgs on Detached: documented extension, harmless. On kOfxStatFailed, ``renderRoI`` marks the node (``Node::setOpenGLContextAttachFailed``): the frame is rendered again on the CPU if the plug-in can, and ``Node::getCurrentOpenGLRenderSupport`` gives "none" from then on, so OpenGL is not tried again; a plug-in that needs OpenGL fails with a persistent message, once, and is not attached again. Test ``Tests/OfxOpenGLSupport_Test.cpp``.
     - OK
   * - G11
     - `ofxGPURender.h:363-387 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L363-L387>`__ ContextDetached "with the same OpenGL context active"
     - MUST
     - HostSupport's ``OpenGL::Attachment::detachLocked`` (opengl/ofxhOpenGLRender.cpp) makes the context of the matching Attached current (``CurrentContext``) before it sends Detached; Natron detaches through ``OfxEffectInstance::dettachAllOpenGLContexts``.
     - OK
   * - G12
     - `ofxGPURender.h:520-534 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L520-L534>`__ GL context current during Render/Begin/EndSequenceRender (if OpenGLEnabled) and Attach/Detach
     - MUST
     - Natron makes the frame's context current around GL renders (``OpenGLRenderScope``: HostSupport's ``CurrentContext`` and ``RenderSession``).
     - OK
   * - G13
     - `ofxGPURender.h:546-617 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L546-L617>`__ CUDA: host descriptor kOfxImageEffectPropCudaRenderSupported / CudaStreamSupported RO, "false" when unsupported; CudaEnabled MAY; CudaStream "will only be set if the host and plug-in both support CUDA streams"
     - DEFAULT / MUST
     - On Linux and Windows, the host sets both to "true" once a CUDA device can render, else "false" (``CUDABackend::setHostProperties``, Engine/GPURenderCUDA.cpp); on macOS, which has no CUDA, they stay "false" (ofxhIE ``hostStuffs``). CudaEnabled is 1 only in a CUDA render (HostSupport's ``GPURenderScope`` with ``API::CUDA``), 0 otherwise. HostSupport adds kOfxImageEffectPropCudaStream, the frame's stream, to the inArgs only when the plug-in supports streams too (``cudaStreamsSupported()``); a plug-in without streams gets none and waits for its own work. Tests ``Tests/CUDARender_Test.cpp`` (fake driver ``Tests/FakeCUDA``).
     - OK
   * - G14
     - `ofxGPURender.h:626-676 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L626-L676>`__ Metal: host kOfxImageEffectPropMetalRenderSupported "false"; MetalEnabled MAY
     - DEFAULT
     - macOS with a Metal device: host "true" for kOfxImageEffectPropMetalRenderSupported and for kOfxImageEffectPropMetalTextureSupported (upstream main, after 1.5.1), whatever the Preferences (``GPURenderMetal.cpp``, ``setHostProperties()``); otherwise "false" (ofxhIE ``hostStuffs``). MetalEnabled or MetalTextureEnabled is 1, and MetalCommandQueue the render's queue, only in a Metal render (HostSupport's Metal ``RenderSession``, a ``GPURenderScope``); else 0 and NULL (ofxhIE ``Instance::beginRenderAction``, ``Instance::renderAction`` and ``Instance::endRenderAction``).
     - OK
   * - G15
     - `ofxGPURender.h:684-766 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L684-L766>`__ OpenCL: host kOfxImageEffectPropOpenCLRenderSupported (Buffers) / kOfxImageEffectPropOpenCLSupported (Images) "false"; OpenCLEnabled; OpenCLImage
     - DEFAULT
     - Host "true" for each when an OpenCL device can render, images only if a usable device supports them, else "false" (``OpenCLBackend::setHostProperties``, ``Engine/GPURenderOpenCL.cpp``). In an OpenCL render, OpenCLEnabled = 1 and kOfxImageEffectPropOpenCLCommandQueue is the render's queue (ofxhIE ``setGPURenderArgs``, HostSupport's OpenCL ``GPURenderScope``), and clipGetImage gives OpenCL buffers, or OpenCL Images to a plug-in that supports only those; otherwise OpenCLEnabled = 0 (note: the header's valid-values text at `ofxGPURender.h:725-729 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L725-L729>`__ is inverted, "0 ... SHOULD use"; the overview at `ofxGPURender.h:824 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L824>`__ says 0 = must not use, which Natron follows). Test ``Tests/OpenCLRender_Test.cpp``.
     - OK
   * - G16
     - `ofxGPURender.h:769-784 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L769-L784>`__ OfxOpenCLProgramSuiteV1 "optional suite the host can provide"
     - MAY
     - fetchSuite returns the suite while an OpenCL device can render (``OfxHost::supportsOpenCLProgramSuite``); ``compileProgram`` builds the program for the device of the calling thread's OpenCL render, with the binaries in the ``OpenCL`` folder of the disk caches (per user by default, the ``--cache-dir`` folder otherwise; ``OfxHost::compileOpenCLProgram``, ``Engine/GPURenderOpenCL.cpp``); test ``Tests/OpenCLRender_Test.cpp``.
     - OK

5. ofxColour.h (Natron advertises no colour management)
-------------------------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron + HostSupport
     - verdict
   * - C1
     - `ofxColour.h:23-57 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxColour.h#L23-L57>`__ kOfxImageEffectPropColourManagementStyle: host descriptor RO, plug-in RW, instance RO, default None; "The chosen style must be set by the host ... on an image effect instance"
     - DEFAULT / MUST
     - Host None (ofxhIE ``hostStuffs``), plug-in default None (ofxhIE ``effectDescriptorStuff``); instance gets its own RO property = None (ofxhIE ``Instance::Instance``), not the plug-in's capability. Natron never calls ``setColourManagementStyle``/``negotiateColourManagementStyle``.
     - OK
   * - C2
     - `ofxColour.h:71-83 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxColour.h#L71-L83>`__ kOfxImageEffectPropColourManagementAvailableConfigs "must be set by both plug-ins and hosts"
     - MUST
     - Host: dim 0 (ofxhIE ``hostStuffs``). With style None there is no native config to list.
     - OK (N/A with None)
   * - C3
     - `ofxColour.h:85-108 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxColour.h#L85-L108>`__ ColourManagementConfig / OCIOConfig "host must set" when negotiated
     - MUST if negotiated
     - Declared empty RO on the instance (ofxhIE ``effectInstanceColourStuffs``, added by ``Instance::addColourManagementInstanceProperties``); never negotiated.
     - N/A
   * - C4
     - `ofxColour.h:110-199 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxColour.h#L110-L199>`__ clip Colourspace / PreferredColourspaces, cross-references
     - MUST if negotiated
     - Declared (ofxhClip.cpp ``clipInstanceStuffs``; Colourspace RO, though the spec says clip instance read/write) and HS has cross-reference helpers; unused with None. PreferredColourspaces is "clip instance (read only) and ::kOfxImageEffectActionGetClipPreferences action out args property (read/write)" (`ofxColour.h:145 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxColour.h#L145>`__): HS declares it read-only for the plug-in on the clip instance, where only the host writes it (HS ``Instance::getClipPreferences()``, from the out args; Natron's ``getClipPreferences_safe()`` does not read them, so it stays empty). Under Natron's ``ePluginReadOnlyWarn`` policy a plug-in write to the clip instance is accepted with a one-time warning (core R2).
     - N/A
   * - C5
     - `ofxColour.h:201-239 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxColour.h#L201-L239>`__ Display/OCIODisplay/OCIOView
     - SHOULD if negotiated
     - Declared empty.
     - N/A
   * - C6
     - `ofxColour.h:241-281 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxColour.h#L241-L281>`__ kOfxImageEffectActionGetOutputColourspace: host "must call this action whenever the effect instance is changed" if it relies on the output colourspace
     - MUST if used
     - HS ``getOutputColourspaceAction`` exists; Natron never calls it (no colour management).
     - N/A

6. Packaging, binary loading, plug-in cache, versions
-----------------------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron + HostSupport
     - verdict
   * - K1
     - `ofxPackaging.rst:23-58 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxPackaging.rst?plain=1#L23-L58>`__ NAME.ofx.bundle/Contents/ARCH/NAME.ofx; "All the binaries must end with .ofx"
     - SHOULD (recommended scheme)
     - HS ``PluginCache::scanDirectory`` (ofxhPluginCache.cpp): a bundle is a directory whose name ends with ``.ofx.bundle`` (so ``X.ofx.bundle.old`` is not one), the binary is Contents/<arch>/<NAME>.ofx.
     - OK
   * - K2
     - `ofxPackaging.rst:78-92 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxPackaging.rst?plain=1#L78-L92>`__, 97-100 architectures: MacOS (universal), MacOS-x86-64 deprecated, Win32, Win64, Linux-x86, Linux-x86-64; "There will not be a specific arm64 folder"
     - MUST (per OS)
     - ``archDirsFor`` (HostSupport/include/ofxhArchDirs.h): MacOS, then MacOS-x86-64 only on x86-64 hosts; Win32/Win64 (+ lowercase); Linux-x86/Linux-x86-64. First folder whose binary matches the host word size/CPU (ELF/Mach-O/PE header check, ``binaryMatchesHost``, ofxhPC, called from ``PluginCache::scanDirectory``).
     - OK
   * - K3
     - `ofxPackaging.rst:110-126 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxPackaging.rst?plain=1#L110-L126>`__ (informative) Win-arm64, Linux-${uname -m} (Linux-aarch64)
     - MAY
     - Linux: Linux-$(uname -m), compiled-arch name, legacy Linux-x86-64 fallback; Windows Arm64: Win-arm64 (+ Win-arm64x). Win-arm64ec is NEXT.
     - OK
   * - K4
     - `ofxPackaging.rst:150-159 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxPackaging.rst?plain=1#L150-L159>`__ "All such directories are examined for plug-in bundles and sub directories are also recursively examined"; OFX_PLUGIN_PATH "examined, first to last, ... then the default location"
     - SHOULD
     - ``PluginCache()`` (ofxhPC): OFX_PLUGIN_PATH entries in order, then the default location; scanPluginFiles walks ``_pluginPath`` in order, recursively (ofxhPC). Natron then adds /…/OFX/Natron and /…/OFX/Nuke, the preference paths, and the bundled Plugins/OFX/Natron (appended, or prepended if "prefer bundled plug-ins"); "use standard OFX location" can be turned off (``OfxHost::loadOFXPlugins``, Engine/OfxHost.cpp). Host choices the spec leaves open ("entirely up to it").
     - OK
   * - K5
     - `ofxPackaging.rst:161-187 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxPackaging.rst?plain=1#L161-L187>`__ Windows: ';' list, ``getStdOFXPluginPath`` (CSIDL_PROGRAM_FILES_COMMON\\OFX\\Plugins), and the deprecated ``C:\Program Files\Common Files\OFX\Plugins`` "should still be examined"
     - SHOULD
     - ofxhPC ``DIRLIST_SEP_CHARS`` (';'), ``PluginCache::getStdOFXPluginPath`` and the ``PluginCache`` constructor: both.
     - OK
   * - K6
     - `ofxPackaging.rst:189-200 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxPackaging.rst?plain=1#L189-L200>`__ macOS ';' list + /Library/OFX/Plugins; Unix ':' list + /usr/OFX/Plugins
     - SHOULD
     - ofxhPC ``DIRLIST_SEP_CHARS`` (Unix and macOS accept both ':' and ';') and the ``PluginCache`` constructor.
     - OK
   * - K7
     - `ofxPackaging.rst:202-203 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxPackaging.rst?plain=1#L202-L203>`__ "Any bundle or sub-directory name starting with the character '@' is to be ignored. Such directories or bundles must be skipped by the host."
     - MUST
     - HS ``PluginCache::scanDirectory`` skips every entry whose name starts with '@' before the bundle test, so both ``@Foo.ofx.bundle`` and ``@dir`` are skipped. Test: ``Tests/OfxPluginScan_Test.cpp``.
     - OK
   * - K8
     - `ofxPackaging.rst:205-237 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxPackaging.rst?plain=1#L205-L237>`__ icons: Resources/<pluginIdentifier>.png (and optional .svg); host resizes keeping the aspect and shows the name next to the icon
     - MAY / SHOULD
     - Natron uses Resources/<id>.png (or kOfxPropIcon dim 1 if a plug-in managed to set it), OfxHost.cpp ``OfxHost::loadOFXPlugins``; NodeGui scales with Qt::KeepAspectRatio (Gui/NodeGui.cpp ``NodeGui::createGui``); label shown next to it. SVG not used (MAY).
     - OK
   * - K9
     - `ofxPackaging.rst:239-254 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxPackaging.rst?plain=1#L239-L254>`__ Resources/NAME.xml external resource file
     - MAY
     - Not read.
     - N/A
   * - K10
     - `ofxPluginStruct.rst:62-70 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxPluginStruct.rst?plain=1#L62-L70>`__, `ofxLoadingSequence.rst:17-19 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxLoadingSequence.rst?plain=1#L17-L19>`__ (steps 4.2-4.3) "If a host does not support the given plug-in type, or ... version it should simply ignore that plug-in"
     - SHOULD
     - ofxhPC ``PluginBinary::loadPluginInfo``: invalid OfxPlugin structs and unsupported pluginApi/apiVersion skipped.
     - OK
   * - K11
     - `ofxLoadingSequence.rst:10 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxLoadingSequence.rst?plain=1#L10>`__ (step 2), `ofxCore.h:571-577 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L571-L577>`__ OfxSetHost "if implemented by plugin and host ... host must check if the plugin implemented it"; plug-in may return kOfxStatFailed to be skipped
     - MAY
     - HS ``PluginBinary`` loading (ofxhPluginCache.cpp) looks up OfxSetHost and, if present, calls it with the scan host (``PluginCache::setScanHost``, set by ``OfxHost::loadOFXPlugins``) before OfxGetNumberOfPlugins/OfxGetPlugin, as ofxCore.h orders them; kOfxStatFailed makes the binary valid with no plug-ins, skipped silently. A host can turn this off with ``Host::supportsOfxSetHost()`` (an OFX 1.4 host); Natron keeps the default (true).
     - OK
   * - K12
     - `ofxCoreAPI.rst:57 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxCoreAPI.rst?plain=1#L57>`__ "The returned pointer to OfxGetPlugin and pointers in the struct do not need to be freed"
     - MUST
     - Not freed.
     - OK
   * - K13
     - `ofxPluginStruct.rst:95-100 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxPluginStruct.rst?plain=1#L95-L100>`__ multiple versions: new instance -> greatest major and minor; loading a setup -> same major, greatest minor
     - SHOULD
     - Natron registers one plug-in per (id, major), the greatest minor (``getPluginsByIDMajor``, in OfxHost.cpp ``OfxHost::loadOFXPlugins``; ``PluginCache::confirmPlugin``, ofxhAPI). ``AppManager::getPluginBinary`` (Engine/AppManager.cpp): major -1 (new node) -> highest (major, minor); a saved major -> that major. If the saved major is missing, Natron loads the next higher major, else the highest (beyond the spec).
     - OK
   * - K14
     - `ofxPluginStruct.rst:72-78 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxPluginStruct.rst?plain=1#L72-L78>`__ pluginIdentifier "should be unique among all plug-ins"; duplicates with the same version
     - (no host rule)
     - Same id+major+minor in two folders: HS keeps the one found by the earlier plug-in path entry. ``PluginCache::scanPluginFiles()`` gives each binary the index of the first entry whose scan found it (``PluginBinary::getPathRank()``), and ``PluginCache::confirmPlugin`` (ofxhAPI) keeps the copy with the lower index, so nested or prefix-sharing path entries keep the path order, and a non-recursive entry doesn't take the bundles of its subdirectories, which a later recursive entry finds (Natron's entries are all recursive); a static plug-in wins over a bundle. ``getPluginById()`` and ``getPluginsByID()`` give the same copy as ``getPluginsByIDMajor()``, which Natron lists. Plug-ins from the bundled path and a system path with the same version: the earlier path in the list wins (see K4 for the order, which the Preferences document).
     - OK
   * - K15
     - `ofxCore.h:683-695 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L683-L695>`__ kOfxPropVersion / VersionLabel on the plug-in descriptor; `ofxImageEffect.h:785-793 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L785-L793>`__ kOfxImageEffectPluginPropGrouping ("purely a user interface hint ... group related effects on any menus")
     - DEFAULT
     - Declared (ofxhIE ``effectDescriptorStuff``); Natron uses the OfxPlugin struct versions and splits the grouping on '/' (``ofxExtractAllPartsOfGrouping``, OfxEffectInstance.cpp), with group icons from Resources/<group>.png.
     - OK
   * - K16
     - `ofxCore.h:706-751 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L706-L751>`__ kOfxPropLabel default kOfxPropName; Short/LongLabel "initially kOfxPropName, but will be reset if kOfxPropLabel is changed"
     - DEFAULT
     - The ``ImageEffect::Descriptor`` constructors give kOfxPropLabel, kOfxPropShortLabel and kOfxPropLongLabel the plug-in identifier as their default (``Property::addLabelProperties``, ofxhPropertySuite.cpp; an effect descriptor has no kOfxPropName, and the identifier is what it was created with), and a plug-in write of kOfxPropLabel also sets the short and long labels (``LinkedPropertiesHook``). ``Base::getShortLabel``/``getLongLabel`` (ofxhIE) fall back to the label, and ``Base::getLabel`` to the name. Natron's menu label is the first of label, short and long label that is set and differs from the identifier, else the identifier (``AbstractOfxEffectInstance::makePluginLabel``, OfxEffectInstance.cpp).
     - OK
   * - K17
     - Plug-in cache (host-specific, not in the spec)
     - —
     - Cache file per user and Natron version, with a separate ``_nogl`` file when no OpenGL renderer was found, and a ``_gpu-<apis>`` suffix naming the other GPU APIs that have a device, e.g. ``_gpu-metal-opencl`` (``getCacheFilePath()``, ``gpuApisCacheSuffix()``); cache version ``NatronOFXCachev3-`` followed by a SHA-1 of the host name (``OfxHost::getPluginCacheVersion``); entries checked against mtime/size. The host properties don't depend on the preferences except the host name, whose hash is in the cache version, so the cached descriptors stay valid (``OfxHost::setProperties``, ``getPluginCacheVersion``).
     - OK

Problems (MISSING / WRONG / PARTIAL), by severity
-------------------------------------------------

Spec-only
~~~~~~~~~

1. **I20 PARTIAL (deliberate): PenUp and KeyUp are sent to every overlay** even after one returned kOfxStatOK (ViewerTab20.cpp ``ViewerTab::sendOverlaysPenUp``, called by ``notifyOverlaysPenUp``, and ``ViewerTab::notifyOverlaysKeyUp``). **Deliberate, won't fix.**

NEXT items met: kOfxImageEffectPropMetalTextureSupported, Win-arm64ec folder, kOfxInteractPropKeyModifiers (proposed for OFX 1.6), the interact cursor extension (a Natron extension).

Verdict counts
--------------

Over the 72 table rows (sections 1, 2, 4, 5, 6; the DrawSuite section 3 is not counted):

.. list-table::
   :header-rows: 1
   :widths: 50 50
   :class: longtable

   * - verdict
     - count
   * - OK
     - 66
   * - PARTIAL
     - 1
   * - WRONG
     - 0
   * - MISSING
     - 0
   * - N/A
     - 5

The DrawSuite support (section 3) makes I17 and D1 OK (DrawSuite and OverlayInteractV2 supported), and has no deviation.
