.. _ofx-host-conformance-params:

OFX host conformance: parameters
================================

This page is part of the :ref:`OpenFX 1.5.1 host conformance <ofx-host-conformance>` pages.
It covers parameters and the parameter suites; the note on the :ref:`chapter page <ofx-host-conformance>`
says which code the page describes.

**Spec scope.** The headers ``ofxParam.h`` and ``ofxParametricParam.h``, and the Reference page
``ofxParameter.rst`` (the suite reference pages ``ofxParametersSuiteReference.rst`` and
``ofxParametricParamReference.rst`` only wrap the header structs).

**Spec reference abbreviations.** ``rst:`` is ``ofxParameter.rst``. A bare ``:line`` in the
spec column is in ``ofxParam.h``, or in ``ofxParametricParam.h`` in Table 6.

**Code reference abbreviations.** OPI is ``Engine/OfxParamInstance.cpp``, OIEI is
``Engine/OfxImageEffectInstance.cpp``, OEI is ``Engine/OfxEffectInstance.cpp``, oPP is
``libs/OpenFX_extensions/ofxhParametricParam.cpp`` (Natron's own parametric-param host code).
hP, hIE and hPS are ``ofxhParam.cpp``, ``ofxhImageEffect.cpp`` and ``ofxhPropertySuite.cpp``
in ``libs/OpenFX/HostSupport/src/``. Other Natron files are named without their directory
(``Engine/`` or ``Gui/``).

The table rows have their own identifiers (H, T, P, S, L, R); the problems at the end of the page
are numbered "Problem 1" to "Problem 7", and the verdict column refers to them as "problem N".

Verdicts: **OK**; **MISSING** (not implemented); **WRONG** (implemented, but contradicts the spec); **PARTIAL** (partly implemented, or only in some cases); **N/A** (does not apply to Natron); **NEXT** (seen, but out of scope of these pages). The level column gives the strength of the spec statement (MUST, SHOULD, MAY) or DEFAULT for a default value. Spec references link to the upstream ``OFX_Release_1.5.1`` tag. Code references give a path and the function, method or variable they point to (a property table, for instance), without line numbers, so that they stay valid when the code moves. Items marked **deliberate, won't fix** are known deviations that Natron keeps on purpose.

Table 1: ofxParam.h, host properties
------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - Spec (1.5.1)
     - Level
     - Natron + HostSupport
     - Verdict
   * - H1
     - `ofxParam.h:98-104 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L98-L104>`__ ``kOfxParamHostPropSupportsCustomAnimation`` host, ro, 0/1
     - DEFAULT
     - OfxHost.cpp (``OfxHost::setProperties``) sets ``KnobString::canAnimateStatic()`` = 1. Between two keys, an animated custom param calls the plug-in's interpolation callback with the param set handle and checks its status (T15)
     - OK
   * - H2
     - `ofxParam.h:106-112 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L106-L112>`__ SupportsStringAnimation
     - DEFAULT
     - OfxHost.cpp ``OfxHost::setProperties`` → 1; string keys are step-interpolated (Knob.cpp ``AnimatingKnobStringHelper::getStringFromCurve``)
     - OK
   * - H3
     - `ofxParam.h:114-120 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L114-L120>`__ SupportsBooleanAnimation
     - DEFAULT
     - OfxHost.cpp ``OfxHost::setProperties`` → 1 (KnobTypes.h ``KnobBool::canAnimateStatic``)
     - OK
   * - H4
     - `ofxParam.h:122-128 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L122-L128>`__ SupportsChoiceAnimation
     - DEFAULT
     - OfxHost.cpp ``OfxHost::setProperties`` → 1 (KnobTypes.h ``KnobChoice::canAnimateStatic``)
     - OK
   * - H5
     - `ofxParam.h:130-139 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L130-L139>`__ SupportsCustomInteract
     - DEFAULT
     - OfxHost.cpp ``OfxHost::setProperties`` → 1; interacts created in OEI.cpp ``OfxEffectInstance::tryInitializeOverlayInteracts``
     - OK
   * - H6
     - `ofxParam.h:141-148 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L141-L148>`__ MaxParameters, -1 = unlimited
     - DEFAULT
     - OfxHost.cpp ``OfxHost::setProperties`` → -1
     - OK
   * - H7
     - `ofxParam.h:150-159 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L150-L159>`__ MaxPages; "hosts that do not support paged layout should set this to zero"
     - SHOULD
     - OfxHost.cpp ``OfxHost::setProperties`` → 0. Natron shows Page params as tabs of a hierarchical panel, not as a row/column paged layout
     - OK
   * - H8
     - `ofxParam.h:161-168 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L161-L168>`__ PageRowColumnCount int x2
     - DEFAULT
     - OfxHost.cpp ``OfxHost::setProperties`` → (0,0)
     - OK
   * - H9
     - `ofxParam.h:684-692 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L684-L692>`__ SupportsStrChoiceAnimation (1.5)
     - DEFAULT
     - OfxHost.cpp sets it to 1: a StrChoice param whose plug-in sets kOfxParamPropAnimates = 1 animates with step interpolation, as a Choice param. Its keyframes hold option indices, and a project saves the enum of each one next to its index (``KnobChoice::getKeyframeOptionIDs()``): a loaded keyframe gets the option of its enum, or the default if the plug-in removed it, with a warning in the log (``KnobChoice::restoreKeyframeOptions()``). The keyframes also follow their enums when the plug-in changes the options of an instance (``KnobChoice::remapKeyframeOptions()``)
     - OK
   * - H10
     - `ofxParam.h:694-702 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L694-L702>`__ SupportsStrChoice (1.5)
     - DEFAULT
     - OfxHost.cpp sets it to 1 (``OfxStrChoiceInstance``)
     - OK
   * - H11
     - `ofxParametricParam.h:88-96 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L88-L96>`__ SupportsParametricAnimation
     - DEFAULT
     - OfxHost.cpp ``OfxHost::setProperties`` → 0; parametric getValue ignores time (OPI.cpp ``OfxParametricInstance::getValue``)
     - OK

Table 2: ofxParam.h, parameter types
------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - Spec
     - Level
     - Natron + HostSupport
     - Verdict
   * - T1
     - `ofxParam.h:41-74 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L41-L74>`__ the 17 types + Parametric; `ofxParameter.rst:79-97 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L79-L97>`__
     - MUST (paramDefine)
     - hP.cpp ``typeMap`` type map; OIEI.cpp ``newParam`` builds a knob for every type (StrChoice and Bytes included)
     - OK
   * - T2
     - `ofxParam.h:49 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L49>`__ StrChoice (1.5)
     - MAY
     - SupportsStrChoice=1, so paramDefine accepts them; OIEI ``newParam`` makes an ``OfxStrChoiceInstance``: a ``KnobChoice`` whose entry IDs are the enums and labels the options (ChoiceParam in Python). paramGetValue/paramSetValue pass the enum (kOfxStatErrValue for another string; per-thread storage for the returned string), the default is the plug-in's enum or the first option. The keyframe functions (paramSetValueAtTime, paramGetNumKeys, paramGetKeyTime, paramGetKeyIndex, paramDeleteKey, paramDeleteAllKeys) work on a StrChoice param that animates (H9)
     - OK
   * - T3
     - `ofxParam.h:67-85 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L67-L85>`__ Bytes + OfxBytes
     - MAY
     - Natron sets ``kOfxHostSupportHostPropSupportsBytes`` (``OfxHost::setProperties``), so paramDefine accepts Bytes params (hP.cpp ``paramDefineImpl``, which gives kOfxStatErrUnsupported to a host that doesn't set it: the spec has no host property for Bytes, so the status is the only way for a plug-in to find out). OIEI ``newParam`` makes an ``OfxBytesInstance``, held by a ``KnobBytes``: like a Custom param it has no user interface, and it doesn't animate (kOfxParamPropAnimates = 1 is ignored with a warning, OIEI.cpp ``warnIfAnimates``)
     - OK
   * - T4
     - `ofxParameter.rst:120-124 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L120-L124>`__ multi-dim params are atomic, "this applies to keyframes as well"; X/Y/Z labels
     - SHOULD
     - get/set of all dimensions together (e.g. OPI.cpp ``OfxDouble2DInstance::get`` and ``OfxDouble2DInstance::set``). Natron curves are per dimension and the user can key one dimension only; getNumKeys/KeyTime return the union over all dimensions (OPI.cpp ``getOfxKeyFrames``), so the plug-in always sees one consistent key list
     - OK
   * - T5
     - `ofxParameter.rst:133 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L133>`__ Integer between INT_MIN and INT_MAX
     - DEFAULT
     - hP.cpp ``Descriptor::addNumericParamProps``
     - OK
   * - T6
     - `ofxParameter.rst:151-154 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L151-L154>`__ colour values normalised 0..1
     - DEFAULT
     - Display range 0..1 by default (hP.cpp ``Descriptor::addNumericParamProps``); values are not clamped (allowed)
     - OK
   * - T7
     - `ofxParameter.rst:162 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L162>`__ Boolean 0/1
     - DEFAULT
     - KnobBool (OPI.cpp ``OfxBooleanInstance::get`` and ``OfxBooleanInstance::set``)
     - OK
   * - T8
     - `ofxParameter.rst:171-195 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L171-L195>`__ Choice 0..N-1; "if no default... host should use index 0"; host stores the index
     - SHOULD
     - Default "0" (hP.cpp ``Descriptor::addValueParamProps``); set() rejects out-of-range with kOfxStatErrBadIndex (OPI.cpp ``OfxChoiceInstance::set``). Natron stores the option *string* (the option ID, ``kOfxParamPropChoiceEnum``, else the label) plus the index. A plug-in that gives no option IDs and sets its options only when it describes the param (``KnobChoice::hasFixedOptions()``) gets the saved index back (``KnobChoice::eOptionRestorationSavedIndex``), whatever the option is called now; a saved index that is no longer an option falls back to the saved string. A menu with ``kNatronOfxParamPropChoiceKeepsMissingOption`` (a Natron extension, which the Support library's layer menus set) is restored by its saved string instead, even with fixed options and no IDs: a saved option that the menu lacks is appended, with its enum, and selected (for a value that doesn't animate; keyframes are restored as for the other menus), so that the plug-in sees it; it is removed at the end of the load if the plug-in sets no options meanwhile (the saved index then comes back), and kept while the instance is disabled. A project's values are loaded before kOfxActionCreateInstance and before the inputs are connected: if the plug-in sets other options on the instance while the project (or the node tree) loads, the menu is not fixed, and the new options find the saved string instead. A Python project writes such a menu by its index too. A plug-in that gives option IDs (a Natron extension, which Natron's Support library sets for every option, to the label when the plug-in gives no ID, P26), or whose menu changes on the instance or gets options from the host, gets the option that matches the saved string (``KnobChoice::choiceMatch()``), with compatibility filters (``Node::loadKnob()``). An ID that is the label is matched by its text: renaming such an option is a compatibility change for the plug-in
     - OK
   * - T9
     - `ofxParameter.rst:197-261 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L197-L261>`__, `ofxParam.h:630-666 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L630-L666>`__ ChoiceOrder (1.5): "If the host supports this property, it should sort the options... display in increasing order"; "To query whether a host supports this, a plugin should attempt to set the property and check the return status"
     - SHOULD
     - HostSupport declares the property on Choice and StrChoice descriptors (hP.cpp ``Descriptor::addStandardParamProps``), so setting it **succeeds**. Natron sorts the options by it (stable sort; no order, or not one value per option: the natural order) into ``KnobChoice``'s display order (``OfxChoiceInstance``, ``KnobChoice::getDisplayOrder_mt_safe()``), which the menus (cascading ones included: they show their items in the order they are added), the tooltip and the generated documentation use (Gui/KnobGuiChoice.cpp); changes on an instance are followed (notify hook). Options with negative values are shown ("some hosts may choose to hide" them). The value stays the option index, and projects restore by index or by option ID (T8)
     - OK
   * - T10
     - `ofxParameter.rst:264-309 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L264-L309>`__ StrChoice behaviour (store the enum, restore by enum, unknown enum → default)
     - SHOULD
     - The project saves the enum (the option string of the ``KnobChoice``, T8) and restores it by exact match, else by the only enum that differs from it by letter case only (``KnobChoice::eOptionRestorationExactIDOrDefault``); an enum that is not found gives the default, which is the plug-in's (not the option index saved in the project). Options and enums changed on an instance keep the selected enum. ChoiceOrder: T9
     - OK
   * - T11
     - `ofxParameter.rst:311-331 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L311-L331>`__, `ofxParameter.rst:798-847 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L798-L847>`__ String modes: SingleLine/MultiLine/FilePath/DirectoryPath/Label/RichText
     - DEFAULT
     - OPI.cpp ``OfxStringInstance::OfxStringInstance`` maps every mode (FilePath→KnobFile/KnobOutputFile by FilePathExists, Dir→KnobPath, Label→disabled label, RichText→multi-line rich text)
     - OK
   * - T12
     - `ofxParam.h:814-823 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L814-L823>`__ StringFilePathExists default 1; 0 lets the user name a new file
     - DEFAULT
     - hP.cpp ``Descriptor::addStandardParamProps``; OPI.cpp ``OfxStringInstance::OfxStringInstance`` picks an output-file knob when 0
     - OK
   * - T13
     - `ofxParameter.rst:336-353 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L336-L353>`__ Group: tree hierarchy, Parent "" = root, ordering by addition
     - SHOULD
     - Group knobs (OIEI.cpp ``OfxImageEffectInstance::newParam``); Parent default "" (hP.cpp ``Descriptor::Descriptor``)
     - OK
   * - T14
     - `ofxParameter.rst:363-394 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L363-L394>`__ Custom: no interface by default; "if they animate, the host's animation sheet should present a keyframe/curve representation"; "if the custom param sets kOfxParamPropInteractV1, this should be used by the host in any normal interface"
     - SHOULD
     - A custom param with an InteractV1 is shown, its interact as its interface, with the secret and enabled states that the plug-in sets, also in a loaded project, which does not restore them: an ``.ntp`` project keeps no secret or enabled state of a custom param (a Python script or a PyPlug still sets them), as earlier versions saved them all secret and disabled, so a plug-in that changes them sets them again after a load, in CreateInstance or InstanceChanged (``OfxImageEffectInstance::newParam``, ``OfxCustomInstance::setSecret`` and ``setEnabled``, ``Node::loadKnob``; tests ``OfxParamUI.CustomParamWithInteractIsShown`` and ``OfxParamUI.CustomParamStateNotRestored``). A custom param without one stays secret and disabled, as in other hosts (it may hold a very long string). An animated custom param, shown or not, is in the dope sheet, which lists every parameter that animates, hidden or not (``DopeSheet.cpp``, the node's knob GUIs, which exist for hidden parameters too)
     - OK
   * - T15
     - `ofxParameter.rst:373-379 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L373-L379>`__, `ofxParameter.rst:787-796 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L787-L796>`__, `ofxParameter.rst:879-902 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L879-L902>`__ Custom interp callback: called with ``(OfxParamSetHandle instance, inArgs{Name,Time,CustomValue x2,InterpolationTime x2,InterpolationAmount}, outArgs{CustomValue})``
     - MUST (host calls it as typed)
     - inArgs/outArgs are built as specified (``StringAnimationManager::customInterpolation``). The first argument is the param set handle of the effect instance (``effectInstance()->getParamSetHandle()``, given in the ``OfxCustomInstance`` constructor). On an error status, or a C++ exception, the value of the previous key is used (``AnimatingKnobStringHelper::getStringFromCurve``, Knob.cpp), not outArgs' default ""
     - OK
   * - T16
     - `ofxParameter.rst:401-408 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L401-L408>`__ PushButton: "if pressed, kOfxActionInstanceChanged... with kOfxChangeUserEdited"
     - MUST
     - KnobButton → knobChanged with UserEdited → kOfxChangeUserEdited (OEI.cpp ``OfxEffectInstance::natronValueChangedReasonToOfxValueChangedReason``)
     - OK
   * - T17
     - `ofxParameter.rst:413-438 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L413-L438>`__ animation defaults: Int/Double/Colour animate; Group/Page/PushButton cannot; Custom/String/Bool/Choice/StrChoice "do not animate by default"
     - DEFAULT
     - hP.cpp ``Descriptor::addValueParamProps``: Animates=1 for numeric/colour, 0 for Custom/String/Boolean/Choice/StrChoice/Bytes. Group/Page/PushButton have no value properties (eNone in type map)
     - OK
   * - T18
     - `ofxParameter.rst:529-547 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L529-L547>`__ PageOrder, PageChild, SkipRow/SkipColumn
     - MAY
     - PageOrder read (OEI.cpp); PageChild read (OIEI.cpp ``OfxImageEffectInstance::newParam``); SkipRow/SkipColumn ignored (MaxPages=0, so no grid layout)
     - OK

Table 3: ofxParam.h, parameter properties
-----------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - Spec
     - Level
     - Natron + HostSupport
     - Verdict
   * - P-Int1
     - `ofxParam.h:186-198 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L186-L198>`__ InteractV1, desc rw / inst ro, default NULL
     - DEFAULT
     - hP.cpp ``Descriptor::addInteractParamProps``; used by OEI.cpp ``OfxEffectInstance::tryInitializeOverlayInteracts``
     - OK
   * - P-Int2
     - `ofxParam.h:200-207 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L200-L207>`__ InteractSize double x2 "set by a host to indicate the current size of a custom interface" on the param **instance**
     - MUST (host sets)
     - ``OfxParamOverlayInteract::setSize()`` (OfxOverlayInteract.cpp), called when the widget is resized (Gui/CustomParamInteract.cpp), sets the double kOfxParamPropInteractSize of the parameter instance, and the int one of the interact descriptor that the Support library reads
     - OK
   * - P-Int3
     - `ofxParam.h:209-240 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L209-L240>`__ InteractSizeAspect (default 1), MinimumSize (10,10), PreferedSize (10,10) on the **param descriptor**; "A host should attempt to set ... to be this size"
     - SHOULD
     - Defaults OK (hP.cpp ``Descriptor::addInteractParamProps``). Natron also declares them on the interact descriptor, where the Support library sets them (OIEI.cpp ``getOfxParamOverlayInteractDescProps``). A value the plug-in set on the param wins over the interact descriptor's (``OfxParamOverlayInteract::getMinimumSize``, ``getPreferredSize`` and ``getPixelAspectRatio`` in OfxOverlayInteract.cpp); a param value equal to the default (10x10, aspect 1) counts as unset. The widget keeps the aspect ratio, and takes the preferred size when the panel has room for it, never less than the minimum size (Gui/CustomParamInteract.cpp; see interacts I29)
     - OK
   * - P1
     - `ofxParam.h:242-249 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L242-L249>`__ ParamPropType, ro, "set to the type the parameter was created with"
     - MUST
     - hP.cpp ``Descriptor::Descriptor`` (read-only)
     - OK
   * - P2
     - `ofxParam.h:251-260 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L251-L260>`__ Animates default 1 (see T17), desc rw / inst ro
     - DEFAULT
     - hP.cpp ``Descriptor::addValueParamProps``; OIEI.cpp ``OfxImageEffectInstance::newParam`` ``setAnimationEnabled``
     - OK
   * - P3
     - `ofxParam.h:262-269 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L262-L269>`__ CanUndo default 1: "whether changes to a parameter should be put on the undo/redo stack"
     - DEFAULT/MUST
     - Default OK (hP.cpp); OIEI.cpp ``setCanUndo(descriptor.getCanUndo())`` for every OFX param. ``KnobHelper::getCanUndo`` is the one rule, whatever EvaluateOnChange, and ``KnobGui::pushUndoCommand`` (Gui/KnobGui.cpp) pushes the command only if it is true. Plug-in writes to CanUndo=0 params are applied without an undo command and don't start the undo command of an edit block (S19)
     - OK
   * - P4
     - `ofxParam.h:271-295 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L271-L295>`__ kOfxPropParamSetNeedsSyncing on the param set: the host "will examine this property each time it does a copy or save"; if unset, "will always call SyncPrivateData"
     - MUST
     - HostSupport declares it on the effect instance (hIE.cpp), hidden from the plug-in until its first propSetInt (``Property::Set::hideNeedsSyncingUntilPluginSets``). ``Instance::syncPrivateDataAction`` (hIE.cpp) then calls SyncPrivateData for 1 (and resets it to 0) and not for 0; a plug-in that never sets it is always synced. Natron syncs before save and copy (``OfxEffectInstance::syncPrivateDataForSerialization()``, from NodeSerialization.cpp; L6)
     - OK
   * - P5
     - `ofxParam.h:297-307 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L297-L307>`__ IsAnimating, inst ro: "set by a host... non-constant value... animation, scripting or expression"
     - MUST (host sets)
     - Computed when the plug-in reads it: a get hook (``OfxParamToKnob::connectAnimationProperties``, called from OIEI.cpp ``newParam``) returns ``OfxParamToKnob::isAnimatingForOfx()``, which is 1 if any dimension of the param has keys or an expression, following links to the master knob. No GUI is needed (NatronRenderer too), and every dimension counts
     - OK
   * - P6
     - `ofxParam.h:309-321 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L309-L321>`__ PluginMayWrite (deprecated in 1.4) default 0
     - DEFAULT
     - hP.cpp ``Descriptor::addValueParamProps`` declared, unused
     - OK
   * - P7
     - `ofxParam.h:323-332 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L323-L332>`__ Persistant default 1: "should be saved"
     - MUST
     - hP.cpp ``Descriptor::addValueParamProps`` (``OfxParamPropPersistant``, the string of kOfxParamPropPersistant); OIEI.cpp ``OfxImageEffectInstance::newParam`` ``setIsPersistent`` (forced 0 for Group/Page); NodeSerialization.cpp ``NodeSerialization::NodeSerialization`` skips non-persistent knobs (unless they have an expression or link)
     - OK
   * - P8
     - `ofxParam.h:334-343 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L334-L343>`__ EvaluateOnChange default 1, inst rw
     - DEFAULT
     - hP.cpp ``Descriptor::addValueParamProps``; notify hook (hP.cpp ``Instance::Instance`` and ``Instance::notify``) → ``setEvaluateOnChange`` in each OPI class; OIEI.cpp ``OfxImageEffectInstance::newParam``
     - OK (EvaluateOnChange doesn't affect undo: P3)
   * - P9
     - `ofxParam.h:345-356 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L345-L356>`__ Secret default 0, inst rw; hidden "but should otherwise behave as a normal parameter"
     - MUST
     - hP.cpp ``Descriptor::Descriptor``; notify hook → setSecret (e.g. OPI.cpp ``OfxIntegerInstance::setSecret``). Custom params without an interact ignore it: they stay hidden (T14). On project load Natron also restores Secret/Enabled from the project (``Node::loadKnob``), except for custom params (T14): not a spec requirement, but it keeps plug-in logic that toggles visibility consistent; after the load, the plug-in also gets an instanceChanged with kOfxChangePluginEdited for each input clip with an input node
     - OK
   * - P10
     - `ofxParam.h:358-367 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L358-L367>`__ ScriptName default = name: "the name of a parameter in [host] scripts"
     - MAY
     - hP.cpp ``Descriptor::Descriptor`` default. A ScriptName that differs from the name is the param's Python name (``KnobI::getPythonName``, set in OIEI.cpp ``newParam``): node attribute, ``Effect.getParam``, ``Param.getScriptName``, tooltip; the name stays an alias, and projects save the name. ``checkKnobPythonNames`` (Node.cpp, from ``Node::initializeKnobs`` and ``Node::declarePythonFields``) falls back to the name, with one error-log warning per plug-in and param, for a ScriptName that is not a Python identifier, is the name or ScriptName of another knob (of the Read or Write node too), or an attribute of ``Effect``; a user param can't take a ScriptName (``KnobHolder::getKnobByPythonName``). Tests ``OfxParamScriptName.*``
     - OK
   * - P11
     - `ofxParam.h:369-394 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L369-L394>`__ CacheInvalidation default ValueChange
     - MAY
     - hP.cpp ``Descriptor::addValueParamProps`` declared; Natron ignores it, but its node hash covers the whole curve, so any key change invalidates every frame of the node (as with kOfxParamInvalidateAll): conservative
     - OK
   * - P12
     - `ofxParam.h:396-402 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L396-L402>`__ Hint default "", inst rw
     - DEFAULT
     - hP.cpp ``Descriptor::Descriptor``; notify → setHint
     - OK
   * - P13
     - `ofxParam.h:404-429 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L404-L429>`__ Default per type (0 / "" / nullptr for Bytes; none for Group/Page/PushButton), inst rw
     - DEFAULT
     - hP.cpp ``typeMap`` and ``Descriptor::addValueParamProps``; notify → setDefault (e.g. OPI.cpp ``OfxIntegerInstance::setDefault``). On project load, ``cloneDefaultValues`` replaces the plug-in default with the default saved in the project (Node.cpp ``Node::loadKnob``) for every knob in the project: "reset to default" then gives the old plug-in default (spec `ofxParameter.rst:629-632 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L629-L632>`__ step 4 says the plug-in defaults). Kept on purpose, as the "should" of that text allows: the defaults set from Python or by a PyPlug survive a save (see :ref:`ofx-host-conformance-ambiguities`)
     - PARTIAL (deliberate, won't fix)
   * - P14
     - `ofxParam.h:431-487 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L431-L487>`__ DoubleType default Plain; Angle in degrees, Scale, Time/AbsoluteTime in frames, X/Y/XY(Absolute) canonical
     - DEFAULT
     - hP.cpp ``Descriptor::addNumericParamProps``. Values are passed through unchanged (no unit conversion: OK). Normalised types are de/normalised (OPI.cpp ``OfxDoubleInstance::OfxDoubleInstance``). XYAbsolute 2D get a host overlay handle (OIEI.cpp ``OfxImageEffectDescriptor::paramDefine``)
     - OK
   * - P15
     - `ofxParam.h:489-512 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L489-L512>`__ DefaultCoordinateSystem default Canonical; Normalised default means a fraction of the project size
     - MUST
     - hP.cpp ``Descriptor::addNumericParamProps``; OPI.cpp ``OfxDoubleInstance::OfxDoubleInstance`` ``setDefaultValuesAreNormalized``; denormalised at reset/apply (KnobImpl.h ``KnobDoubleBase::resetToDefaultValueWithoutSecretNessAndEnabledNess`` and ``KnobDoubleBase::resetToDefaultValue``)
     - OK
   * - P16
     - `ofxParam.h:514-533 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L514-L533>`__ HasHostOverlayHandle (desc ro, host sets) / UseHostOverlayHandle default 0
     - MAY
     - hP.cpp ``Descriptor::addInteractParamProps`` (HasHost read-only); set to 1 for 2D XYAbsolute/NormalisedXYAbsolute (OIEI.cpp ``OfxImageEffectDescriptor::paramDefine``); UseHost honoured in OPI.cpp
     - OK
   * - P17
     - `ofxParam.h:536-547 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L536-L547>`__ ShowTimeMarker default 0, for AbsoluteTime doubles
     - MAY
     - hP.cpp ``Descriptor::addNumericParamProps`` declared; Natron never reads it
     - PARTIAL (low)
   * - P18
     - `ofxParam.h:549-558 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L549-L558>`__ PluginPropParamPageOrder, default declaration order
     - SHOULD
     - Read in OEI.cpp
     - OK
   * - P19
     - `ofxParam.h:560-571 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L560-L571>`__ PageChild
     - MAY
     - OIEI.cpp ``OfxImageEffectInstance::newParam``
     - OK
   * - P20
     - `ofxParam.h:573-584 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L573-L584>`__ Parent, default "" = root
     - SHOULD
     - hP.cpp ``Descriptor::Descriptor``
     - OK
   * - P21
     - `ofxParam.h:586-596 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L586-L596>`__ GroupOpen default 1
     - DEFAULT
     - hP.cpp ``Descriptor::addStandardParamProps``; read in OPI.cpp (OfxGroupInstance)
     - OK
   * - P22
     - `ofxParam.h:598-607 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L598-L607>`__ Enabled default 1, inst rw; "the plug-in itself can still change the value of a disabled parameter"
     - MUST
     - hP.cpp ``Descriptor::Descriptor``; notify → setAllDimensionsEnabled; plug-in setValue is not blocked by Enabled
     - OK
   * - P23
     - `ofxParam.h:609-617 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L609-L617>`__ DataPtr, inst rw, default NULL, unique per instance
     - MUST
     - hP.cpp ``Descriptor::Descriptor``. Instances copy the descriptor's properties (hP.cpp ``Instance::Instance``), so the default is NULL and each instance has its own storage
     - OK
   * - P24
     - `ofxParam.h:619-628 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L619-L628>`__ ChoiceOption, desc/inst rw
     - MUST
     - Instance options re-read on change: ``ChoiceInstance::notify`` → ``OfxChoiceInstance::setOption`` (OPI.cpp)
     - OK
   * - P25
     - `ofxParam.h:630-666 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L630-L666>`__ ChoiceOrder
     - SHOULD
     - See T9
     - OK
   * - P26
     - `ofxParam.h:668-682 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L668-L682>`__ ChoiceEnum (StrChoice)
     - MAY
     - Declared for StrChoice (hP.cpp ``Descriptor::addStandardParamProps``): the IDs of the ``KnobChoice`` entries (T2). Natron also accepts it on plain Choice as a Natron extension (hP.cpp ``Descriptor::addStandardParamProps``, ``choiceOptionFromProperties`` in OPI.cpp)
     - OK
   * - P27
     - `ofxParam.h:704-742 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L704-L742>`__ Min/Max/DisplayMin/DisplayMax defaults INT_MIN/MAX, ±DBL_MAX; inst rw; "Setting [Min] will also reset kOfxParamPropDisplayMin" (same for Max)
     - DEFAULT/MUST
     - Defaults OK (hP.cpp ``Descriptor::addNumericParamProps``; colour display range 0..1). Notify hooks → setRange/setDisplayRange in each OPI class. The plug-in's setting of Min/Max sets DisplayMin/Max to the new value, per dimension, on descriptors and instances (a linked-property hook in hP.cpp; instances: setRange(), then setDisplayRange()); Natron's own updates of the OFX range from a knob (``OfxParamToKnob::onMinMaxChanged()``) don't (tests ``OfxParamRange.RangeResetsDisplayRange``, ``OfxParamLinkedProperties``)
     - OK
   * - P28
     - `ofxParam.h:744-753 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L744-L753>`__ Increment default 1, >0; `ofxParameter.rst:922-925 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L922-L925>`__ "Normalised parameters specify their increments in canonical coordinates, rather than in normalised coordinates"
     - DEFAULT
     - hP.cpp ``Descriptor::addNumericParamProps``; OPI.cpp ``OfxDoubleInstance::OfxDoubleInstance``, ``OfxDouble2DInstance::OfxDouble2DInstance`` and ``OfxDouble3DInstance::OfxDouble3DInstance`` (applied only if >0, to the param's own dimensions of its knob: ``setKnobIncrement``). A plug-in's write on an instance is applied too (a notify hook: ``setIncrement`` of the same classes; test ``OfxParamRangeTest.IncrementAndDigits``). When "Value increments based on cursor position" is off in the preferences, the Up and Down keys and the mouse wheel step the field of a double parameter by its increment (SpinBox.cpp ``SpinBox::increment``), and that of a normalised parameter, which shows its value in canonical coordinates, by its increment as it is (KnobGuiValue.cpp ``KnobGuiValue::createWidget``, ``KnobGuiValue::onIncrementChanged``); test Tests/gui/test_field_increment.py. Colour params ignore a plug-in's Increment: OFX 1.5.1 lists the property for double params only (``ofxPropertiesByObject.rst``, "Properties Common to All Double Parameters"), and upstream main's property sets give ParamsRGB and ParamsRGBA neither Increment nor Digits (`ofxPropsBySet.h:600-670 <https://github.com/AcademySoftwareFoundation/openfx/blob/f18597cd5d417f1fc0bc9ded24d9c2e1a066291b/openfx-cpp/include/openfx/ofxPropsBySet.h#L600-L670>`__); their knobs show a fixed increment
     - OK
   * - P29
     - `ofxParam.h:755-764 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L755-L764>`__ Digits default 2
     - DEFAULT
     - hP.cpp ``Descriptor::addNumericParamProps``; OPI.cpp ``OfxDoubleInstance::OfxDoubleInstance``, ``OfxDouble2DInstance::OfxDouble2DInstance`` and ``OfxDouble3DInstance::OfxDouble3DInstance`` (applied only if >0: ``setKnobDigits``). A plug-in's write on an instance is applied too (``setDigits`` of the same classes, as for Increment, P28); colour params ignore it, as in P28
     - OK
   * - P30
     - `ofxParam.h:766-775 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L766-L775>`__ DimensionLabel default "x","y","z"
     - DEFAULT
     - hP.cpp ``Descriptor::addNumericParamProps`` (colour: r,g,b,a); OPI.cpp sets dimension names
     - OK
   * - P31
     - `ofxParam.h:777-785 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L777-L785>`__ IsAutoKeying, inst ro: "set by the host simply to indicate the state"
     - MUST (host sets)
     - Computed when the plug-in reads it, by the same get hook as P5: ``OfxParamToKnob::isAutoKeyingForOfx()`` is 1 if the param can animate and a dimension that is not linked and has no expression has keys, since in Natron a change to such a dimension always sets a key (``Knob<T>::setValue``). No GUI needed, every dimension counts
     - OK
   * - P32
     - `ofxParam.h:787-796 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L787-L796>`__ CustomInterpCallbackV1
     - MUST
     - See T15
     - OK
   * - P33
     - Read-only properties on instances ("instance (read only)": Animates, CanUndo, Persistant, ScriptName, DoubleType, DimensionLabel, StringMode, ...; ``ofxPropertiesByObject.rst``: Name, Icon and DefaultCoordinateSystem "read only on an instance")
     - MUST
     - The instance copies of these properties (and kOfxParamInterpType) are plug-in read-only (``gInstanceReadOnlyProps`` in hP.cpp); kOfxParamPropGroupOpen stays writable (a Natron extension, ofxNatron.h). With Natron's ``ePluginReadOnlyWarn`` policy (Engine/OfxHost.cpp, core R2, deliberate), a write succeeds, with one warning per property name
     - OK (warns, deliberate: core R2)
   * - P34
     - `kOfxParamInterpType <https://github.com/AcademySoftwareFoundation/openfx/blob/main/include/ofxParam.h>`__ (upstream ``main``, not in OFX 1.5.1): "Sets the default interpolation type of a Integer or Double parameter", 1D, descriptor read/write, instance read only; values ConstantStep, Linear and Smooth
     - DEFAULT (Linear)
     - The descriptors of the integer and double params of every dimension have it, and those of the RGB and RGBA params (HostSupport hP.cpp ``Descriptor::addNumericParamProps``; the dimensions and the colour params are an extension of the fork's ofxParam.h). The knob takes it at creation (``setKnobDefaultKeyFrameInterpolation`` in OPI.cpp, ``KnobI::setDefaultKeyFrameInterpolation``), and the keyframes added later by the plug-in, the user (value at a time, Set Key, the Curve Editor) or Python get it in every dimension (``Knob<T>::makeKeyFrame``, ``CurveWidget::addKey``). A copy of the param on another node (``createDuplicateOnHolder``) takes it, and its user-knob serialization saves it. Each keyframe keeps its own interpolation, which the Curve Editor and the Dope Sheet still change, and a new value at its time keeps it; projects save it with the keyframe, so a loaded project's keyframes keep the interpolation they were saved with. Only a value that the plug-in set counts (``Property::isSetByPlugin``): unset, or set to a value that isn't one of the three, the keyframes keep Natron's default, Smooth (Constant on integer params), with no warning, rather than the documented default, Linear, on purpose: the plug-ins that don't set it keep the keyframes they had. The instance's property then says what Natron does (Smooth or ConstantStep), so a plug-in that reads it isn't told Linear. Natron has no host property for it: a plug-in tells whether a host knows it by the status of its write (``kOfxStatErrUnknown`` on a host that doesn't)
     - OK (unset: Natron's default, deliberate)

Table 4: OfxParameterSuiteV1 (`ofxParam.h:905-1278 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L905-L1278>`__)
-----------------------------------------------------------------------------------------------------------------------------------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - Spec
     - Level
     - Natron + HostSupport
     - Verdict
   * - S1
     - paramDefine `ofxParam.h:908-932 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L908-L932>`__: OK / ErrBadHandle / ErrExists / **ErrUnknown if the type is unknown** / ErrUnsupported if known but unsupported
     - MUST
     - hP.cpp ``paramDefineImpl``: a handle that is not a param set descriptor → ErrBadHandle; a NULL or unknown type → ErrUnknown; a NULL name → ErrValue; an existing name → ErrExists (with the existing param's property set); StrChoice or Bytes on a host that doesn't support them → ErrUnsupported (ErrUnknown on a host that doesn't declare the host property at all, i.e. one older than the type). Natron's override of ``SetDescriptor::paramDefine`` (``OfxImageEffectDescriptor::paramDefine``, OIEI.cpp) is called only after these checks
     - OK
   * - S2
     - paramDefine "Parameters cannot be defined outside describe"
     - MAY enforce
     - hP.cpp ``paramDefineImpl`` returns kOfxStatErrBadHandle for the param set of an instance (only a descriptor's set is accepted), so params can only be defined in describe actions
     - OK
   * - S3
     - paramGetHandle `ofxParam.h:934-951 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L934-L951>`__: OK / ErrBadHandle / ErrUnknown; "you cannot call this in a plugin's describe function"
     - MUST
     - hP.cpp ``paramGetHandleImpl``: unknown name → ErrUnknown, bad set → ErrBadHandle. Also works on descriptors, which the parametric example in `ofxParameter.rst:1074-1087 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L1074-L1087>`__ relies on
     - OK
   * - S4
     - paramSetGetPropertySet `ofxParam.h:953-966 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L953-L966>`__: same handle as the plug-in instance's
     - MUST
     - hP.cpp ``paramSetGetPropertySetImpl`` → ``getParamSetProps()``, which is the image effect's properties (hIE.cpp)
     - OK
   * - S5
     - paramGetPropertySet `ofxParam.h:968-981 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L968-L981>`__
     - MUST
     - hP.cpp ``paramGetPropertySetImpl`` (magic check)
     - OK
   * - S6
     - paramGetValue / AtTime `ofxParam.h:983-1028 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L983-L1028>`__: OK / ErrBadHandle
     - MUST
     - hP.cpp ``paramGetValue`` and ``paramGetValueAtTime``; NaN time → ErrValue (extra); types without getV (Group/Page/PushButton/Parametric) → ErrUnsupported, which matches `ofxParameter.rst:971-982 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L971-L982>`__ for Parametric
     - OK
   * - S7
     - paramGetDerivative `ofxParam.h:1030-1050 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1030-L1050>`__, paramGetIntegral `ofxParam.h:1052-1073 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1052-L1073>`__: "Only double and colour params"
     - MUST
     - Double 1/2/3D and RGB/RGBA implemented (OPI.cpp: ``derive`` and ``integrate`` of ``OfxDoubleInstance``, ``OfxDouble2DInstance``, ``OfxDouble3DInstance``, ``OfxRGBInstance`` and ``OfxRGBAInstance``) via the curve derivative and integral (KnobImpl.h ``Knob<T>::getIntegrateFromTimeToTime``, Simpson's rule for expressions). Integer, Integer2D and Integer3D → ErrUnsupported (hP.cpp ``derive`` and ``integrate`` of ``IntegerInstance``, ``Integer2DInstance`` and ``Integer3DInstance``)
     - OK
   * - S8
     - paramSetValue / AtTime `ofxParam.h:1075-1117 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1075-L1117>`__; only in InstanceChanged / interact actions
     - MUST
     - hP.cpp ``paramSetValue`` and ``paramSetValueAtTime`` → ``setValueFromPlugin`` / ``setValueAtTimeFromPlugin``. Natron doesn't reject calls from other actions: writes made where a set isn't possible are queued (KnobImpl.h ``Knob<T>::setValue``), and there is a DEBUG-only warning (KnobImpl.h ``Knob<T>::setValue``). ``paramChangedByPlugin`` is a no-op (OIEI.cpp ``OfxImageEffectInstance::paramChangedByPlugin``), instanceChanged is sent by ``OfxEffectInstance::knobChanged`` (OEI.cpp). Choice out of range → ErrBadIndex. A NULL string given to a String or Custom param (``OfxStringInstance::set`` and ``OfxCustomInstance::set``, at a time or not, OPI.cpp) → ErrValue, as for a StrChoice param, and the value is kept (test ``OfxStringValuesTest.NullStringIsRefused``)
     - OK
   * - S9
     - Keyframe ordering `ofxParam.h:1120-1131 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1120-L1131>`__: "time(kf[i]) < time(kf[i+1])", indices stable within an action
     - MUST
     - std::set with epsilon compare (OPI.cpp ``OfxKeyFrames_compare``)
     - OK
   * - S10
     - paramGetNumKeys `ofxParam.h:1134-1149 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1134-L1149>`__
     - MUST
     - OPI.cpp ``OfxKeyFrame::getNumKeys``. The keys are those of every dimension of the parameter (of the master, for a linked dimension). **A parameter with an expression on any dimension and no key reports 2 fake keys at t=0 and t=1** (OPI.cpp ``getOfxKeyFrames``, deliberate, for GeneratorPlugin isIdentity and the plug-ins that test getNumKeys() == 0); paramGetKeyTime then returns these fake times, and paramDeleteKey at one of them returns kOfxStatOK and changes nothing. A parameter with keys reports only its keys (test ``OfxParamKeysTest.ExpressionOnOneDimension``). A NULL numberOfKeys gives kOfxStatErrBadHandle (hP.cpp ``paramGetNumKeysImpl``). A group or page handle is a valid handle, with no keys, in every key function (hP.cpp ``keyframeParamOf``)
     - PARTIAL (problem 4, deliberate, won't fix)

       **Deliberate, won't fix.**
   * - S11
     - paramGetKeyTime `ofxParam.h:1151-1164 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1151-L1164>`__: ErrBadIndex if nthKey does not exist
     - MUST
     - OPI.cpp ``OfxKeyFrame::getKeyTime``; unsigned→int cast handled (nth<0 → BadIndex)
     - OK
   * - S12
     - paramGetKeyIndex `ofxParam.h:1167-1185 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1167-L1185>`__: direction 0/±; **index "set to -1 if no key was found"**; kOfxStatFailed if none
     - MUST
     - ``OfxKeyFrame::getKeyIndex`` (OPI.cpp), used by every param type: direction 0 finds the key at ``time``, direction<0 the last key before it, direction>0 the first key after it (a key within 1e-6 of ``time`` is at ``time``); ``index`` is set to -1 and kOfxStatFailed returned when no key is found
     - OK
   * - S13
     - paramDeleteKey `ofxParam.h:1187-1198 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1187-L1198>`__: **ErrBadIndex if no key at the given time**
     - MUST
     - ``OfxKeyFrame::deleteKey`` (OPI.cpp), used by every param type: kOfxStatErrBadIndex when no key is at ``time``; parametric params (no keys) also return kOfxStatErrBadIndex (oPP.cpp). The InstanceChanged that follows has the reason kOfxChangePluginEdited (``KnobI::deleteValueAtTimeFromPlugin``, Knob.cpp), as for paramSetValue and paramCopy: "the plugin itself has changed the value of the instance in some action" (`ofxCore.h:418-419 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L418-L419>`__; test ``OfxParamKeysTest.DeleteKeyIsPluginEdited``)
     - OK
   * - S14
     - paramDeleteAllKeys `ofxParam.h:1200-1212 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1200-L1212>`__
     - MUST
     - OPI.cpp ``OfxKeyFrame::deleteAllKeys``: ``KnobI::removeAnimationFromPlugin`` (Knob.cpp) on each dimension, so that the InstanceChanged that follows has the reason kOfxChangePluginEdited, as in S13 (test ``OfxParamKeysTest.DeleteKeyIsPluginEdited``)
     - OK
   * - S15
     - paramCopy `ofxParam.h:1216-1237 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1216-L1237>`__: "copies the value of paramFrom to paramTo, including any animation... All the previous values in paramTo will be lost"; frameRange NULL or **[0,0] = all**; dstOffset
     - MUST
     - Every type's ``copyFrom`` calls ``OfxKeyFrame::copyFrom`` (OPI.cpp), which clones all the dimensions with ``KnobI::clone(from, dstOffset, frameRange)`` (values and keys), or, for the rectangle halves and matrix rows that share a knob (Double2D, Integer2D, Double3D), only their own dimensions, from a snapshot when both are in the same knob; then it sends a plug-in-edited value change for each copied dimension. frameRange [0,0] means all keys; dstOffset is a double (``KnobHelper::cloneCurves``); params of different types → kOfxStatErrBadHandle; two groups, pages or push buttons → kOfxStatOK, with nothing to copy (hP.cpp ``paramCopy``). StrChoice copies the enums of the value and of the keyframes (its options may differ: kOfxStatErrValue if paramTo doesn't have one of them); Parametric copies its curves, which don't depend on time, so offset and range don't apply. Tests/OfxParamCopy_Test.cpp covers every type
     - OK
   * - S16
     - paramEditBegin `ofxParam.h:1240-1258 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1240-L1258>`__ "start of a set of parameter changes that should be considered part of a single undo/redo block"; ``name`` = "label to attach to any undo/redo string"
     - MUST
     - hP.cpp ``paramEditBeginImpl`` returns kOfxStatErrBadHandle unless the handle is a param set instance, and turns a NULL ``name`` into "" → OIEI.cpp ``editBegin`` → ``setMultipleParamsEditLevel(OnCreateNewCommand, name)``. Plug-in writes in the block → one ``MultipleKnobEditsUndoCommand`` (``Knob<T>::setValue`` in KnobImpl.h). Its text is "Multiple edits of <node> (<name>)", or "Multiple edits of <node>" for an empty name (Gui/KnobUndoCommand.cpp). Each outermost block is its own undo step, also when it changes the same params as the previous one, except that the blocks of one gesture (a drag in the overlay or in a param interact, or a key held down there or as a viewer shortcut of a param) are one step (``MultipleKnobEditsUndoCommand::mergeWith``). The block survives nested actions: an unmatched Begin is closed when the outermost main-thread action returns (``MainThreadAction_RAII`` → ``endPluginEditBlocks``, OIEI.cpp). Blocks are supported on the Qt main thread only; a Begin on another thread is ignored with a warning (the changes are then not grouped), although the spec allows edit blocks in kOfxActionInstanceChanged, which Natron runs on another thread only for the TrackerPM plug-in of the tracker's pattern-matching mode
     - PARTIAL (problem 1: edit blocks opened off the main thread are ignored)
   * - S17
     - paramEditEnd `ofxParam.h:1260-1277 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1260-L1277>`__
     - MUST
     - OIEI.cpp ``editEnd`` → EditOff, for a block that the plug-in opened on the main thread only (an unmatched End doesn't end a block of Natron); an unmatched Begin is closed when the outermost main-thread action returns (``endPluginEditBlocks``)
     - OK
   * - S18
     - `ofxParameter.rst:575-583 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L575-L583>`__: writes outside an edit block "will ordinarily be put on the undo stack, one event per parameter"
     - SHOULD
     - Outside a block, plug-in writes are undoable only during interact actions (``Knob<T>::setValue`` in KnobImpl.h: ``isDoingInteractAction`` → one ``KnobUndoCommand`` per dimension). Writes made from kOfxActionInstanceChanged (e.g. one param's handler setting others) stay off the undo stack, on purpose (documented in ``Knob<T>::setValue``): they follow the change of another param, whose undo and redo make the plug-in recompute them, and pushing commands while the stack undoes or redoes that change would corrupt the redo history. A plug-in that wants them undoable as one step brackets them with paramEditBegin/paramEditEnd
     - PARTIAL (problem 2, deliberate: "ordinarily" leaves room)

       **Deliberate, won't fix.**
   * - S19
     - `ofxParameter.rst:572-573 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L572-L573>`__, `ofxParameter.rst:262-269 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L262-L269>`__: params with CanUndo=0 are "excluded from being undone/redone"; the sky-preset example (`ofxParameter.rst:585-600 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L585-L600>`__) mixes a CanUndo=0 preset with undoable params in one block
     - MUST
     - Writes to CanUndo=0 knobs are applied directly, without an undo command (``Knob<T>::setValue`` / ``setValueAtTime`` in KnobImpl.h check ``getCanUndo()`` before taking the block's "create new command" state), so they don't start the block's command: the first undoable write of the block creates it (``takeMultipleParamsEditCreateNewCommand``), and the block is one undo step of its own, without the preset write, as in the sky-preset example. Tests/OfxParamUndo_Test.cpp
     - OK

Table 5: Parameter persistence / project load (`ofxParameter.rst:612-640 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L612-L640>`__)
----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - Spec
     - Level
     - Natron
     - Verdict
   * - L1
     - `ofxParameter.rst:615-621 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L615-L621>`__ persistent params persist; save the plug-in's major version and identifier
     - MUST
     - NodeSerialization.cpp ``NodeSerialization::NodeSerialization`` (persistent and modified knobs; plug-in ID and version saved by the node). Major-version matching belongs to the loading/plug-in cache area
     - OK
   * - L2
     - `ofxParameter.rst:623-633 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L623-L633>`__ load order: create the instance with its params → set plug-in defaults → set persistent values from the setup → call CreateInstance
     - MUST
     - OEI.cpp ``OfxEffectInstance::createOfxImageEffectInstance``: ``populate()`` (knobs with plug-in defaults) → ``initializeKnobs`` → ``loadKnobs(serialization)`` → ``createInstanceAction()``
     - OK
   * - L3
     - `ofxParameter.rst:635-640 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L635-L640>`__ "not an error for a parameter to exist in the plugin but not the setup, and vice versa"
     - MUST
     - Unmatched knobs skipped (Node.cpp ``Node::loadKnob``); unmodified knobs aren't saved, so a new plug-in default applies. Type changes are skipped (Node.cpp ``Node::loadKnob``)
     - OK
   * - L4
     - Choice restore by index (`ofxParameter.rst:190-193 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L190-L193>`__, 238-242)
     - MUST
     - By index for a plug-in without option IDs whose options are fixed, as the spec says; otherwise by option ID, the value that the Natron extension (P26) stores for the plug-in, as T8 says
     - OK
   * - L5
     - Saved setup → plug-in defaults (step 4)
     - MUST
     - Defaults overwritten by the defaults saved in the project (Node.cpp ``Node::loadKnob``): see P13
     - PARTIAL (deliberate, won't fix)
   * - L6
     - SyncPrivateData before save/copy (`ofxParam.h:283-293 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L283-L293>`__, `ofxParameter.rst:20-25 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L20-L25>`__)
     - MUST
     - NodeSerialization.cpp ``NodeSerialization::NodeSerialization`` calls ``OfxEffectInstance::syncPrivateDataForSerialization()`` for every OFX node before serialising (save, copy/paste, PyPlug). It sends SyncPrivateData on the main thread only, and not while a dialog is shown; the autosave, which serialises in another thread, syncs every OFX node on the main thread before it starts (``Project::syncOpenFXPrivateData``, Project.cpp)
     - OK
   * - L7
     - instanceChanged after project load
     -
     - Once the inputs, links and expressions of a loaded project are restored, ``Node::onInputsRestoredAfterProjectLoad`` (NodeInputs.cpp) sends an InstanceChanged with kOfxChangePluginEdited for each parameter whose value differs from the value that CreateInstance saw, before those of the clips: see core A1
     - OK

Table 6: ofxParametricParam.h (+ `ofxParameter.rst:929-1117 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L929-L1117>`__)
----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - Spec
     - Level
     - Natron (libs/OpenFX_extensions/ofxhParametricParam.cpp = oPP, OPI)
     - Verdict
   * - R1
     - `ofxParametricParam.h:47-56 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L47-L56>`__ ParametricDimension default 1, >0
     - DEFAULT
     - hP.cpp ``Descriptor::addStandardParamProps``
     - OK
   * - R2
     - `ofxParametricParam.h:58-71 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L58-L71>`__ ParametricUIColour, default unset, 3 doubles per dimension; "**If not set, the host should generally draw these in white**"
     - SHOULD
     - The curves whose colour the plug-in doesn't set are white: the ``OfxParametricInstance`` constructor (OPI.cpp) reads the colours that are set and makes the others white, and ``ParametricInstance::defaultInitializeFromDescriptor`` (oPP.cpp) fills kOfxParamPropParametricUIColour with white up to three values per curve, keeping those of the plug-in. Test ``OfxParamUI.ParametricCurveColours``.
     - OK
   * - R3
     - `ofxParametricParam.h:73-86 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L73-L86>`__ ParametricInteractBackground default NULL; host draws the default background; ortho transform in parametric space; no pen/key actions
     - MAY
     - OPI.cpp ``OfxParametricInstance::OfxParametricInstance`` → overlay interact on the curve widget
     - OK (transform not checked: interacts area)
   * - R4
     - `ofxParametricParam.h:98-107 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L98-L107>`__ ParametricRange default (0,1), first < second
     - DEFAULT
     - hP.cpp ``Descriptor::addStandardParamProps``; OPI.cpp ``OfxParametricInstance::OfxParametricInstance`` applied only if max>min
     - OK
   * - R5
     - `ofxParametricParam.h:135-139 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L135-L139>`__, `ofxParameter.rst:1027-1031 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L1027-L1031>`__ defaults: identity curve unless the plug-in sets control points on the **descriptor**; instances get that curve
     - MUST
     - Descriptor control points stored as ``kOfxParamPropControlPoints_<i>`` and replayed into the instance (oPP.cpp ``ParametricInstance::defaultInitializeFromDescriptor``, OIEI.cpp ``OfxImageEffectInstance::newParam`` ``defaultInitializeAllCurves`` + ``setDefaultCurvesFromCurves``). A curve whose control points the plug-in deleted on the descriptor, all of them or the last one, has none in the instance (test ``CurveChanges.OfxParametricDescriptorControlPoints``). A curve with no control point, on a descriptor where the plug-in set none or deleted them all, or in an instance whose points the plug-in deleted, is the identity, within the curve's minimum and maximum (kOfxParamPropMin and kOfxParamPropMax), as a curve with points is (``KnobParametric::getValue``, used by parametricParamGetValue and the Python API; test ``CurveChanges.OfxParametricEmptyCurveIsIdentity``). The curve editor applies the same rule in ``KnobCurveGui::evaluate`` (CurveGui.cpp), without the clamp, as for a curve with points, and draws the identity line
     - OK
   * - R6
     - parametricParamGetValue `ofxParametricParam.h:143-160 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L143-L160>`__: OK / ErrBadHandle / **ErrBadIndex for a bad curve index**
     - MUST
     - oPP.cpp → ``OfxParametricInstance::getValue`` (OPI.cpp): every parametric suite function of ``OfxParametricInstance`` returns kOfxStatErrBadIndex for a bad curve index, and for a bad control point index
     - OK
   * - R7
     - GetNControlPoints `ofxParametricParam.h:163-178 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L163-L178>`__ OK/ErrBadHandle/ErrBadIndex
     - MUST
     - oPP.cpp ``parametricParamGetNControlPoints`` checks the index → ErrBadIndex
     - OK
   * - R8
     - GetNthControlPoint `ofxParametricParam.h:180-199 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L180-L199>`__ OK/ErrBadHandle/ErrUnknown
     - MUST
     - oPP.cpp ``parametricParamGetNthControlPoint`` (ErrBadIndex for a bad curve or point: more precise)
     - OK
   * - R9
     - SetNthControlPoint `ofxParametricParam.h:201-229 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L201-L229>`__ (addAnimationKey meaningless without parametric animation)
     - MUST
     - oPP.cpp ``parametricParamSetNthControlPoint`` → OPI.cpp ``OfxParametricInstance::setNthControlPoint``. On a descriptor, the points stay sorted by key (oPP.cpp ``parametricParamSetNthControlPoint``), so that a later AddControlPoint finds the point close to its key (R10), and SetNthControlPoint and AddControlPoint return kOfxStatErrValue for a NaN or infinite key or value, which an instance refuses too (test ``CurveChanges.OfxParametricDescriptorControlPoints``)
     - OK
   * - R10
     - AddControlPoint `ofxParametricParam.h:231-256 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L231-L256>`__: "If a key exists sufficiently close to 'key', then it will be set"
     - MUST
     - OPI.cpp ``OfxParametricInstance::addControlPoint`` → ``KnobParametric::addControlPoint`` (replacing a close key not checked); rejects NaN/inf; per-plug-in interpolation hack
     - OK (partly checked)
   * - R11
     - DeleteControlPoint / DeleteAllControlPoints `ofxParametricParam.h:258-274 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L258-L274>`__
     - MUST
     - oPP.cpp ``parametricParamDeleteControlPoint`` and ``parametricParamDeleteAllControlPoints`` → OPI.cpp ``OfxParametricInstance::deleteControlPoint`` and ``OfxParametricInstance::deleteAllControlPoints``. On a descriptor, they work on the stored points, and a curve left with no point can get new ones from AddControlPoint (test ``CurveChanges.OfxParametricDescriptorControlPoints``)
     - OK
   * - R12
     - `ofxParameter.rst:971-982 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L971-L982>`__: paramGetValue/AtTime/Derivative/Integral/SetValue/AtTime are invalid on parametric params
     - MUST
     - ParametricInstance has no getV/setV → kOfxStatErrUnsupported (the defaults of ``Instance::getV``, ``setV``, ``deriveV`` and ``integrateV`` in hP.cpp)
     - OK
   * - R13
     - `ofxParameter.rst:973-975 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L973-L975>`__ "All [other] functions in the standard parameter suite are valid" (keys: none without animation; paramCopy)
     - MUST
     - Key functions return "no keys" (oPP.cpp ``ParametricInstance::getNumKeys``, ``getKeyTime``, ``getKeyIndex``, ``deleteKey`` and ``deleteAllKeys``). paramCopy goes to ``OfxParametricInstance::copyFrom`` → ``OfxKeyFrame::copyFrom``, which copies the curves (``KnobParametric::cloneExtraData``; S15)
     - OK

Problems (MISSING / WRONG / PARTIAL), by severity
-------------------------------------------------

Severity order: crash or data loss > wrong results > spec-only. No problem on this page causes a crash, data loss
or wrong results.

Undo grouping (no data loss)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

**Problem 1. Edit blocks opened off the main thread are ignored (PARTIAL).** Spec `ofxParam.h:1240-1258 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1240-L1258>`__. Natron supports edit blocks on the Qt main thread only: ``OfxImageEffectInstance::editBegin`` (OIEI.cpp) ignores a paramEditBegin made on another thread, with a warning, so the changes made there are not grouped into one undo step. The spec allows edit blocks in kOfxActionInstanceChanged, which Natron runs on another thread only for the TrackerPM plug-in of the tracker's pattern-matching mode. The label, a NULL name and a handle that is not a param set instance are handled as the spec says (S16, S17).

*Second check:* ``editBegin`` has one override (OIEI.cpp), and ``editEnd`` only ends a block opened on the main thread.

**Problem 2. Plug-in writes outside an edit block are undoable only in interact actions (PARTIAL, deliberate).** Spec `ofxParameter.rst:575-578 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L575-L578>`__ ("will ordinarily be put on the undo stack, one event per parameter"). Without an edit block, plug-in writes get an undo command only if ``holder->isDoingInteractAction()`` (``Knob<T>::setValue`` in KnobImpl.h). Writes from kOfxActionInstanceChanged are applied without undo; undoing the user's triggering edit replays instanceChanged, which usually recomputes them. **Deliberate, won't fix** (documented in ``Knob<T>::setValue``): pushing undo commands while the undo stack undoes or redoes the triggering change would corrupt the redo history; a plug-in that wants its writes undoable as one step uses paramEditBegin/paramEditEnd (S18).

*Second check:* no other path pushes undo commands for eValueChangedReasonPluginEdited outside an edit level.

Spec-only / UI / return codes
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

**Problem 4. paramGetNumKeys/KeyTime report 2 fake keys (t=0, t=1) when a parameter has an expression and no key (PARTIAL, deliberate).** Spec `ofxParam.h:1134-1164 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1134-L1164>`__. ``getOfxKeyFrames`` (OPI.cpp, a documented workaround so that GeneratorPlugin isIdentity sees animation). An expression on any dimension counts. The fake keys are never mixed with real keys: a plug-in that sets a value at each key time of a parameter that has keys doesn't add keys at 0 and 1 (a parameter with only an expression still gets them, and such a plug-in makes them real keys). **Deliberate, won't fix** (S10).

**Problem 6. Project load replaces plug-in defaults with the defaults saved in the project (PARTIAL, deliberate).** Spec `ofxParameter.rst:630 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L630>`__ (step 4). ``cloneDefaultValues`` in Node.cpp; this only affects "reset to default" for knobs saved in the project (P13, L5). **Deliberate, won't fix:** the defaults that Python or a PyPlug set survive a save.

**Problem 7. Small ones (PARTIAL, low):** ShowTimeMarker is ignored (P17).

Counts
------

Table rows (105): OK 99, PARTIAL 6. Some topics appear in more than one row: paramCopy in S15 and R13, custom interpolation in H1, T15 and P32, ChoiceOrder in T9 and P25, the project defaults (problem 6) in P13 and L5.

Distinct problems (1, 2, 4, 6 and 7): 5 PARTIAL (1; 2, 4 and 6 deliberate; 7).
