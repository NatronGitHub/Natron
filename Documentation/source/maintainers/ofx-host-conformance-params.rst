.. _ofx-host-conformance-params:

OFX host conformance: parameters
================================

This page is part of the :ref:`OpenFX 1.5.1 host conformance <ofx-host-conformance>` pages.
It covers parameters and the parameter suites, in Natron RB-2.6 at commit 01c7767d1 with
HostSupport at commit c7ffe369; its HostSupport line numbers are those of 2bddf052.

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
are numbered "Problem 1" to "Problem 8", and the verdict column refers to them as "problem N".

Verdicts: **OK**; **MISSING** (not implemented); **WRONG** (implemented, but contradicts the spec); **PARTIAL** (partly implemented, or only in some cases); **N/A** (does not apply to Natron); **NEXT** (seen, but out of scope of these pages). The level column gives the strength of the spec statement (MUST, SHOULD, MAY) or DEFAULT for a default value. Spec references link to the upstream ``OFX_Release_1.5.1`` tag. Code references are plain paths. Where they give line numbers, these are those of Natron 7dea437a6 and HostSupport 93c21ed7, and they are not updated when the code moves; references by function name are those of 01c7767d1 and c7ffe369. Items marked **deliberate, won't fix** are known deviations that Natron keeps on purpose.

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
     - OfxHost.cpp:300 → 1; string keys are step-interpolated (Knob.cpp:6449-6482)
     - OK
   * - H3
     - `ofxParam.h:114-120 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L114-L120>`__ SupportsBooleanAnimation
     - DEFAULT
     - OfxHost.cpp:302 → 1 (KnobTypes.h:173)
     - OK
   * - H4
     - `ofxParam.h:122-128 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L122-L128>`__ SupportsChoiceAnimation
     - DEFAULT
     - OfxHost.cpp:301 → 1 (KnobTypes.h:527)
     - OK
   * - H5
     - `ofxParam.h:130-139 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L130-L139>`__ SupportsCustomInteract
     - DEFAULT
     - OfxHost.cpp:299 → 1; interacts created in OEI.cpp:755-778
     - OK
   * - H6
     - `ofxParam.h:141-148 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L141-L148>`__ MaxParameters, -1 = unlimited
     - DEFAULT
     - OfxHost.cpp:307 → -1
     - OK
   * - H7
     - `ofxParam.h:150-159 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L150-L159>`__ MaxPages; "hosts that do not support paged layout should set this to zero"
     - SHOULD
     - OfxHost.cpp:308 → 0. Natron shows Page params as tabs of a hierarchical panel, not as a row/column paged layout
     - OK
   * - H8
     - `ofxParam.h:161-168 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L161-L168>`__ PageRowColumnCount int x2
     - DEFAULT
     - OfxHost.cpp:309-310 → (0,0)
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
     - OfxHost.cpp:305 → 0; parametric getValue ignores time (OPI.cpp:4728-4743)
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
     - hP.cpp:205-233 type map; OIEI.cpp ``newParam`` builds a knob for every type (StrChoice and Bytes included)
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
     - get/set of all dimensions together (e.g. OPI.cpp:2460-2506). Natron curves are per dimension and the user can key one dimension only; getNumKeys/KeyTime return the union over all dimensions (OPI.cpp:81-120), so the plug-in always sees one consistent key list
     - OK
   * - T5
     - `ofxParameter.rst:133 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L133>`__ Integer between INT_MIN and INT_MAX
     - DEFAULT
     - hP.cpp:655-668
     - OK
   * - T6
     - `ofxParameter.rst:151-154 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L151-L154>`__ colour values normalised 0..1
     - DEFAULT
     - Display range 0..1 by default (hP.cpp:663-664); values are not clamped (allowed)
     - OK
   * - T7
     - `ofxParameter.rst:162 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L162>`__ Boolean 0/1
     - DEFAULT
     - KnobBool (OPI.cpp:1244-1283)
     - OK
   * - T8
     - `ofxParameter.rst:171-195 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L171-L195>`__ Choice 0..N-1; "if no default... host should use index 0"; host stores the index
     - SHOULD
     - Default "0" (hP.cpp:580); set() rejects out-of-range with kOfxStatErrBadIndex (OPI.cpp:1497-1531). Natron stores the option *string* (the option ID, ``kOfxParamPropChoiceEnum``, else the label) plus the index. A plug-in that gives no option IDs and sets its options only when it describes the param (``KnobChoice::hasFixedOptions()``) gets the saved index back (``KnobChoice::eOptionRestorationSavedIndex``), whatever the option is called now; a saved index that is no longer an option falls back to the saved string. A project's values are loaded before kOfxActionCreateInstance and before the inputs are connected: if the plug-in sets other options on the instance while the project (or the node tree) loads, the menu is not fixed, and the new options find the saved string instead. A Python project writes such a menu by its index too. A plug-in that gives option IDs (a Natron extension, which Natron's Support library sets for every option, to the label when the plug-in gives no ID, P26), or whose menu changes on the instance or gets options from the host, gets the option that matches the saved string (``KnobChoice::choiceMatch()``), with compatibility filters (``Node::loadKnob()``). An ID that is the label is matched by its text: renaming such an option is a compatibility change for the plug-in
     - OK
   * - T9
     - `ofxParameter.rst:197-261 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L197-L261>`__, `ofxParam.h:630-666 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L630-L666>`__ ChoiceOrder (1.5): "If the host supports this property, it should sort the options... display in increasing order"; "To query whether a host supports this, a plugin should attempt to set the property and check the return status"
     - SHOULD
     - HostSupport declares the property on Choice and StrChoice descriptors (hP.cpp:397,405), so setting it **succeeds**. Natron sorts the options by it (stable sort; no order, or not one value per option: the natural order) into ``KnobChoice``'s display order (``OfxChoiceInstance``, ``KnobChoice::getDisplayOrder_mt_safe()``), which the menus (cascading ones included: they show their items in the order they are added), the tooltip and the generated documentation use (Gui/KnobGuiChoice.cpp); changes on an instance are followed (notify hook). Options with negative values are shown ("some hosts may choose to hide" them). The value stays the option index, and projects restore by index or by option ID (T8)
     - OK
   * - T10
     - `ofxParameter.rst:264-309 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L264-L309>`__ StrChoice behaviour (store the enum, restore by enum, unknown enum → default)
     - SHOULD
     - The project saves the enum (the option string of the ``KnobChoice``, T8) and restores it by exact match (``KnobChoice::eOptionRestorationExactIDOrDefault``); an enum that is not found gives the default, which is the plug-in's (not the option index saved in the project). Options and enums changed on an instance keep the selected enum. ChoiceOrder: T9
     - OK
   * - T11
     - `ofxParameter.rst:311-331 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L311-L331>`__, `ofxParameter.rst:798-847 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L798-L847>`__ String modes: SingleLine/MultiLine/FilePath/DirectoryPath/Label/RichText
     - DEFAULT
     - OPI.cpp:3790-3830 maps every mode (FilePath→KnobFile/KnobOutputFile by FilePathExists, Dir→KnobPath, Label→disabled label, RichText→multi-line rich text)
     - OK
   * - T12
     - `ofxParam.h:814-823 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L814-L823>`__ StringFilePathExists default 1; 0 lets the user name a new file
     - DEFAULT
     - hP.cpp:382; OPI.cpp:3797 picks an output-file knob when 0
     - OK
   * - T13
     - `ofxParameter.rst:336-353 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L336-L353>`__ Group: tree hierarchy, Parent "" = root, ordering by addition
     - SHOULD
     - Group knobs (OIEI.cpp:623-642); Parent default "" (hP.cpp:338)
     - OK
   * - T14
     - `ofxParameter.rst:363-394 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L363-L394>`__ Custom: no interface by default; "if they animate, the host's animation sheet should present a keyframe/curve representation"; "if the custom param sets kOfxParamPropInteractV1, this should be used by the host in any normal interface"
     - SHOULD
     - OIEI.cpp:762-763 forces every Custom param secret and disabled, and OPI.cpp custom setSecret/setEnabled are no-ops (comment: "Always make custom parameters secret"). So a custom param with an InteractV1 is never shown, and an animated custom param shows no key representation
     - PARTIAL (problem 5)
   * - T15
     - `ofxParameter.rst:373-379 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L373-L379>`__, `ofxParameter.rst:787-796 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L787-L796>`__, `ofxParameter.rst:879-902 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L879-L902>`__ Custom interp callback: called with ``(OfxParamSetHandle instance, inArgs{Name,Time,CustomValue x2,InterpolationTime x2,InterpolationAmount}, outArgs{CustomValue})``
     - MUST (host calls it as typed)
     - inArgs/outArgs are built as specified (``StringAnimationManager::customInterpolation``). The first argument is the param set handle of the effect instance (``effectInstance()->getParamSetHandle()``, given in the ``OfxCustomInstance`` constructor). On an error status, or a C++ exception, the value of the previous key is used (``AnimatingKnobStringHelper::getStringFromCurve``, Knob.cpp), not outArgs' default ""
     - OK
   * - T16
     - `ofxParameter.rst:401-408 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L401-L408>`__ PushButton: "if pressed, kOfxActionInstanceChanged... with kOfxChangeUserEdited"
     - MUST
     - KnobButton → knobChanged with UserEdited → kOfxChangeUserEdited (OEI.cpp:2594-2606)
     - OK
   * - T17
     - `ofxParameter.rst:413-438 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L413-L438>`__ animation defaults: Int/Double/Colour animate; Group/Page/PushButton cannot; Custom/String/Bool/Choice/StrChoice "do not animate by default"
     - DEFAULT
     - hP.cpp:560-585: Animates=1 for numeric/colour, 0 for Custom/String/Boolean/Choice/StrChoice/Bytes. Group/Page/PushButton have no value properties (eNone in type map)
     - OK
   * - T18
     - `ofxParameter.rst:529-547 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L529-L547>`__ PageOrder, PageChild, SkipRow/SkipColumn
     - MAY
     - PageOrder read (OEI.cpp); PageChild read (OIEI.cpp:643-662); SkipRow/SkipColumn ignored (MaxPages=0, so no grid layout)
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
     - hP.cpp:529; used by OEI.cpp:764-777
     - OK
   * - P-Int2
     - `ofxParam.h:200-207 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L200-L207>`__ InteractSize double x2 "set by a host to indicate the current size of a custom interface" on the param **instance**
     - MUST (host sets)
     - ``OfxParamOverlayInteract::setSize()`` (OfxOverlayInteract.cpp), called when the widget is resized (Gui/CustomParamInteract.cpp), sets the double kOfxParamPropInteractSize of the parameter instance, and the int one of the interact descriptor that the Support library reads
     - OK
   * - P-Int3
     - `ofxParam.h:209-240 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L209-L240>`__ InteractSizeAspect (default 1), MinimumSize (10,10), PreferedSize (10,10) on the **param descriptor**; "A host should attempt to set ... to be this size"
     - SHOULD
     - Defaults OK (hP.cpp:531-533). Natron also declares them on the interact descriptor, where the Support library sets them (OIEI.cpp ``getOfxParamOverlayInteractDescProps``). A value the plug-in set on the param wins over the interact descriptor's (``OfxParamOverlayInteract::getMinimumSize``, ``getPreferredSize`` and ``getPixelAspectRatio`` in OfxOverlayInteract.cpp); a param value equal to the default (10x10, aspect 1) counts as unset. The widget takes the minimum and preferred sizes (Gui/CustomParamInteract.cpp); the aspect is read as a double but not applied to the widget
     - PARTIAL (problem 6)
   * - P1
     - `ofxParam.h:242-249 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L242-L249>`__ ParamPropType, ro, "set to the type the parameter was created with"
     - MUST
     - hP.cpp:341 (read-only)
     - OK
   * - P2
     - `ofxParam.h:251-260 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L251-L260>`__ Animates default 1 (see T17), desc rw / inst ro
     - DEFAULT
     - hP.cpp:577; OIEI.cpp:735 ``setAnimationEnabled``
     - OK
   * - P3
     - `ofxParam.h:262-269 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L262-L269>`__ CanUndo default 1: "whether changes to a parameter should be put on the undo/redo stack"
     - DEFAULT/MUST
     - Default OK (hP.cpp); OIEI.cpp ``setCanUndo(descriptor.getCanUndo())`` for every OFX param. ``KnobHelper::getCanUndo`` is the one rule, whatever EvaluateOnChange, and ``KnobGui::pushUndoCommand`` (Gui/KnobGui.cpp) pushes the command only if it is true. Plug-in writes to CanUndo=0 params are applied without an undo command and don't start the undo command of an edit block (S19)
     - OK
   * - P4
     - `ofxParam.h:271-295 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L271-L295>`__ kOfxPropParamSetNeedsSyncing on the param set: the host "will examine this property each time it does a copy or save"; if unset, "will always call SyncPrivateData"
     - MUST
     - HostSupport declares it on the effect instance (hIE.cpp), hidden from the plug-in until its first propSetInt (``Property::Set::hideNeedsSyncingUntilPluginSets``). ``Instance::syncPrivateDataAction`` (hIE.cpp) then calls SyncPrivateData for 1 (and resets it to 0) and not for 0; a plug-in that never sets it is always synced. Natron syncs before save and copy (``syncPrivateData_other_thread()``, NodeSerialization.cpp; L6)
     - OK
   * - P5
     - `ofxParam.h:297-307 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L297-L307>`__ IsAnimating, inst ro: "set by a host... non-constant value... animation, scripting or expression"
     - MUST (host sets)
     - Computed when the plug-in reads it: a get hook (``OfxParamToKnob::connectAnimationProperties``, called from OIEI.cpp ``newParam``) returns ``OfxParamToKnob::isAnimatingForOfx()``, which is 1 if any dimension of the param has keys or an expression, following links to the master knob. No GUI is needed (NatronRenderer too), and every dimension counts
     - OK
   * - P6
     - `ofxParam.h:309-321 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L309-L321>`__ PluginMayWrite (deprecated in 1.4) default 0
     - DEFAULT
     - hP.cpp:554 declared, unused
     - OK
   * - P7
     - `ofxParam.h:323-332 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L323-L332>`__ Persistant default 1: "should be saved"
     - MUST
     - hP.cpp:551 (``OfxParamPropPersistant``, the string of kOfxParamPropPersistant); OIEI.cpp:716-733 ``setIsPersistent`` (forced 0 for Group/Page); NodeSerialization.cpp:105-112 skips non-persistent knobs (unless they have an expression or link)
     - OK
   * - P8
     - `ofxParam.h:334-343 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L334-L343>`__ EvaluateOnChange default 1, inst rw
     - DEFAULT
     - hP.cpp:552; notify hook hP.cpp:913/1041 → ``setEvaluateOnChange`` in each OPI class; OIEI.cpp:712
     - OK (EvaluateOnChange doesn't affect undo: P3)
   * - P9
     - `ofxParam.h:345-356 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L345-L356>`__ Secret default 0, inst rw; hidden "but should otherwise behave as a normal parameter"
     - MUST
     - hP.cpp:335; notify hook → setSecret (e.g. OPI.cpp:762). Custom params ignore it (T14). On project load Natron also restores Secret/Enabled from the project (Node.cpp:1216-1222): not a spec requirement, but it keeps plug-in logic that toggles visibility consistent; after the load, the plug-in also gets an instanceChanged with kOfxChangePluginEdited for each input clip with an input node
     - OK
   * - P10
     - `ofxParam.h:358-367 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L358-L367>`__ ScriptName default = name: "the name of a parameter in [host] scripts"
     - MAY
     - hP.cpp:337 default; Natron's Python API uses the param name, and ScriptName is never read (``git grep kOfxParamPropScriptName`` in Engine/Gui finds nothing)
     - PARTIAL (low)
   * - P11
     - `ofxParam.h:369-394 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L369-L394>`__ CacheInvalidation default ValueChange
     - MAY
     - hP.cpp:557 declared; Natron ignores it, but its node hash covers the whole curve, so any key change invalidates every frame of the node (as with kOfxParamInvalidateAll): conservative
     - OK
   * - P12
     - `ofxParam.h:396-402 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L396-L402>`__ Hint default "", inst rw
     - DEFAULT
     - hP.cpp:336; notify → setHint
     - OK
   * - P13
     - `ofxParam.h:404-429 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L404-L429>`__ Default per type (0 / "" / nullptr for Bytes; none for Group/Page/PushButton), inst rw
     - DEFAULT
     - hP.cpp:205-233, 576-582; notify → setDefault (e.g. OPI.cpp:808). On project load, ``cloneDefaultValues`` replaces the plug-in default with the default saved in the project (Node.cpp:1174) for every knob in the project: "reset to default" then gives the old plug-in default (spec `ofxParameter.rst:629-632 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L629-L632>`__ step 4 says the plug-in defaults)
     - PARTIAL (low)
   * - P14
     - `ofxParam.h:431-487 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L431-L487>`__ DoubleType default Plain; Angle in degrees, Scale, Time/AbsoluteTime in frames, X/Y/XY(Absolute) canonical
     - DEFAULT
     - hP.cpp:698-702. Values are passed through unchanged (no unit conversion: OK). Normalised types are de/normalised (OPI.cpp:935-972). XYAbsolute 2D get a host overlay handle (OIEI.cpp:1531-1541)
     - OK
   * - P15
     - `ofxParam.h:489-512 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L489-L512>`__ DefaultCoordinateSystem default Canonical; Normalised default means a fraction of the project size
     - MUST
     - hP.cpp:701; OPI.cpp:963-969 ``setDefaultValuesAreNormalized``; denormalised at reset/apply (KnobImpl.h:2450-2456, 2537-2543)
     - OK
   * - P16
     - `ofxParam.h:514-533 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L514-L533>`__ HasHostOverlayHandle (desc ro, host sets) / UseHostOverlayHandle default 0
     - MAY
     - hP.cpp:534-535 (HasHost read-only); set to 1 for 2D XYAbsolute/NormalisedXYAbsolute (OIEI.cpp:1524-1543); UseHost honoured in OPI.cpp
     - OK
   * - P17
     - `ofxParam.h:536-547 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L536-L547>`__ ShowTimeMarker default 0, for AbsoluteTime doubles
     - MAY
     - hP.cpp:706-710 declared; Natron never reads it
     - PARTIAL (low)
   * - P18
     - `ofxParam.h:549-558 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L549-L558>`__ PluginPropParamPageOrder, default declaration order
     - SHOULD
     - Read in OEI.cpp
     - OK
   * - P19
     - `ofxParam.h:560-571 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L560-L571>`__ PageChild
     - MAY
     - OIEI.cpp:643-662
     - OK
   * - P20
     - `ofxParam.h:573-584 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L573-L584>`__ Parent, default "" = root
     - SHOULD
     - hP.cpp:338
     - OK
   * - P21
     - `ofxParam.h:586-596 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L586-L596>`__ GroupOpen default 1
     - DEFAULT
     - hP.cpp:423; read in OPI.cpp (OfxGroupInstance)
     - OK
   * - P22
     - `ofxParam.h:598-607 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L598-L607>`__ Enabled default 1, inst rw; "the plug-in itself can still change the value of a disabled parameter"
     - MUST
     - hP.cpp:339; notify → setAllDimensionsEnabled; plug-in setValue is not blocked by Enabled
     - OK
   * - P23
     - `ofxParam.h:609-617 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L609-L617>`__ DataPtr, inst rw, default NULL, unique per instance
     - MUST
     - hP.cpp:340. Instances copy the descriptor's properties (hP.cpp:886-888), so the default is NULL and each instance has its own storage
     - OK
   * - P24
     - `ofxParam.h:619-628 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L619-L628>`__ ChoiceOption, desc/inst rw
     - MUST
     - Instance options re-read on change: ``ChoiceInstance::notify`` → ``OfxChoiceInstance::setOption`` (OPI.cpp:1627-1679)
     - OK
   * - P25
     - `ofxParam.h:630-666 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L630-L666>`__ ChoiceOrder
     - SHOULD
     - See T9
     - OK
   * - P26
     - `ofxParam.h:668-682 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L668-L682>`__ ChoiceEnum (StrChoice)
     - MAY
     - Declared for StrChoice (hP.cpp:402): the IDs of the ``KnobChoice`` entries (T2). Natron also accepts it on plain Choice as a Natron extension (hP.cpp:392, ``choiceOptionFromProperties`` in OPI.cpp)
     - OK
   * - P27
     - `ofxParam.h:704-742 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L704-L742>`__ Min/Max/DisplayMin/DisplayMax defaults INT_MIN/MAX, ±DBL_MAX; inst rw; "Setting [Min] will also reset kOfxParamPropDisplayMin" (same for Max)
     - DEFAULT/MUST
     - Defaults OK (hP.cpp:655-668; colour display range 0..1). Notify hooks → setRange/setDisplayRange in each OPI class. The plug-in's setting of Min/Max sets DisplayMin/Max to the new value, per dimension, on descriptors and instances (a linked-property hook in hP.cpp; instances: setRange(), then setDisplayRange()); Natron's own updates of the OFX range from a knob (``OfxParamToKnob::onMinMaxChanged()``) don't (tests ``OfxParamRange.RangeResetsDisplayRange``, ``OfxParamLinkedProperties``)
     - OK
   * - P28
     - `ofxParam.h:744-753 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L744-L753>`__ Increment default 1, >0
     - DEFAULT
     - hP.cpp:690; OPI.cpp:946-950 (applied only if >0). Not re-read after creation (no notify hook)
     - OK
   * - P29
     - `ofxParam.h:755-764 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L755-L764>`__ Digits default 2
     - DEFAULT
     - hP.cpp:691; OPI.cpp:951-953
     - OK
   * - P30
     - `ofxParam.h:766-775 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L766-L775>`__ DimensionLabel default "x","y","z"
     - DEFAULT
     - hP.cpp:747-752 (colour: r,g,b,a); OPI.cpp sets dimension names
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
     - Read-only properties on instances ("instance (read only)": Animates, CanUndo, Persistant, ScriptName, DoubleType, DimensionLabel, StringMode, ...)
     - MUST
     - The instance copies of these properties (and kOfxParamInterpType) are plug-in read-only (``gInstanceReadOnlyProps`` in hP.cpp); kOfxParamPropGroupOpen stays writable (a Natron extension, ofxNatron.h). With Natron's ``ePluginReadOnlyWarn`` policy (Engine/OfxHost.cpp, core R2, deliberate), a write succeeds, with one warning per property name
     - OK (warns, deliberate: core R2)
   * - P34
     - kOfxParamInterpType (HostSupport hP.cpp:676-685)
     -
     - NEXT, out of scope
     - NEXT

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
     - hP.cpp:2666-2783: unknown name → ErrUnknown, bad set → ErrBadHandle. Also works on descriptors, which the parametric example in `ofxParameter.rst:1074-1087 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L1074-L1087>`__ relies on
     - OK
   * - S4
     - paramSetGetPropertySet `ofxParam.h:953-966 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L953-L966>`__: same handle as the plug-in instance's
     - MUST
     - hP.cpp:2798-2823 → ``getParamSetProps()``, which is the image effect's properties (hIE.cpp:1000)
     - OK
   * - S5
     - paramGetPropertySet `ofxParam.h:968-981 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L968-L981>`__
     - MUST
     - hP.cpp:2853-2882 (magic check)
     - OK
   * - S6
     - paramGetValue / AtTime `ofxParam.h:983-1028 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L983-L1028>`__: OK / ErrBadHandle
     - MUST
     - hP.cpp:2898-2964; NaN time → ErrValue (extra); types without getV (Group/Page/PushButton/Parametric) → ErrUnsupported, which matches `ofxParameter.rst:971-982 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L971-L982>`__ for Parametric
     - OK
   * - S7
     - paramGetDerivative `ofxParam.h:1030-1050 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1030-L1050>`__, paramGetIntegral `ofxParam.h:1052-1073 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1052-L1073>`__: "Only double and colour params"
     - MUST
     - Double 1/2/3D and RGB/RGBA implemented (OPI.cpp:1025-1047, 1823-1857, 2133-2162, 2508-2533, 3130-3159) via the curve derivative and integral (KnobImpl.h:2353-2420, Simpson's rule for expressions). Integer → ErrUnsupported (hP.cpp:1378-1384)
     - OK
   * - S8
     - paramSetValue / AtTime `ofxParam.h:1075-1117 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1075-L1117>`__; only in InstanceChanged / interact actions
     - MUST
     - hP.cpp:3038-3110 → ``setValueFromPlugin`` / ``setValueAtTimeFromPlugin``. Natron doesn't reject calls from other actions: writes made where a set isn't possible are queued (KnobImpl.h:1112-1120), and there is a DEBUG-only warning (KnobImpl.h:1037-1044). ``paramChangedByPlugin`` is a no-op, instanceChanged is sent by ``OfxEffectInstance::knobChanged`` (OIEI.cpp:1548-1556). Choice out of range → ErrBadIndex
     - OK
   * - S9
     - Keyframe ordering `ofxParam.h:1120-1131 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1120-L1131>`__: "time(kf[i]) < time(kf[i+1])", indices stable within an action
     - MUST
     - std::set with epsilon compare (OPI.cpp:66-79)
     - OK
   * - S10
     - paramGetNumKeys `ofxParam.h:1134-1149 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1134-L1149>`__
     - MUST
     - OPI.cpp:125-136. **An expression on dimension 0 reports exactly 2 fake keys at t=0 and t=1** (OPI.cpp:97-108, deliberate, for GeneratorPlugin isIdentity); paramGetKeyTime then returns these fake times. A NULL numberOfKeys gives kOfxStatErrBadHandle (hP.cpp ``paramGetNumKeysImpl``)
     - PARTIAL (problem 4, deliberate, won't fix)

       **Deliberate, won't fix.**
   * - S11
     - paramGetKeyTime `ofxParam.h:1151-1164 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1151-L1164>`__: ErrBadIndex if nthKey does not exist
     - MUST
     - OPI.cpp:139-156; unsigned→int cast handled (nth<0 → BadIndex)
     - OK
   * - S12
     - paramGetKeyIndex `ofxParam.h:1167-1185 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1167-L1185>`__: direction 0/±; **index "set to -1 if no key was found"**; kOfxStatFailed if none
     - MUST
     - ``OfxKeyFrame::getKeyIndex`` (OPI.cpp), used by every param type: direction 0 finds the key at ``time``, direction<0 the last key before it, direction>0 the first key after it (a key within 1e-6 of ``time`` is at ``time``); ``index`` is set to -1 and kOfxStatFailed returned when no key is found
     - OK
   * - S13
     - paramDeleteKey `ofxParam.h:1187-1198 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1187-L1198>`__: **ErrBadIndex if no key at the given time**
     - MUST
     - ``OfxKeyFrame::deleteKey`` (OPI.cpp), used by every param type: kOfxStatErrBadIndex when no key is at ``time``; parametric params (no keys) also return kOfxStatErrBadIndex (oPP.cpp)
     - OK
   * - S14
     - paramDeleteAllKeys `ofxParam.h:1200-1212 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1200-L1212>`__
     - MUST
     - OPI.cpp:247-265 ``removeAnimation`` on each dimension
     - OK
   * - S15
     - paramCopy `ofxParam.h:1216-1237 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1216-L1237>`__: "copies the value of paramFrom to paramTo, including any animation... All the previous values in paramTo will be lost"; frameRange NULL or **[0,0] = all**; dstOffset
     - MUST
     - Every type's ``copyFrom`` calls ``OfxKeyFrame::copyFrom`` (OPI.cpp), which clones all the dimensions with ``KnobI::clone(from, dstOffset, frameRange)`` (values and keys), or, for the rectangle halves and matrix rows that share a knob (Double2D, Integer2D, Double3D), only their own dimensions, from a snapshot when both are in the same knob; then it sends a plug-in-edited value change for each copied dimension. frameRange [0,0] means all keys; dstOffset is a double (``KnobHelper::cloneCurves``); params of different types → kOfxStatErrBadHandle. StrChoice copies the enums of the value and of the keyframes (its options may differ: kOfxStatErrValue if paramTo doesn't have one of them); Parametric copies its curves, which don't depend on time, so offset and range don't apply. Tests/OfxParamCopy_Test.cpp covers every type
     - OK
   * - S16
     - paramEditBegin `ofxParam.h:1240-1258 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1240-L1258>`__ "start of a set of parameter changes that should be considered part of a single undo/redo block"; ``name`` = "label to attach to any undo/redo string"
     - MUST
     - hP.cpp ``paramEditBeginImpl`` returns kOfxStatErrBadHandle unless the handle is a param set instance, and turns a NULL ``name`` into "" → OIEI.cpp ``editBegin`` → ``setMultipleParamsEditLevel(OnCreateNewCommand, name)``. Plug-in writes in the block → one ``MultipleKnobEditsUndoCommand`` (``Knob<T>::setValue`` in KnobImpl.h). Its text is "Multiple edits of <node> (<name>)", or "Multiple edits of <node>" for an empty name (Gui/KnobUndoCommand.cpp). The block survives nested actions: an unmatched Begin is closed when the outermost main-thread action returns (``MainThreadAction_RAII`` → ``endPluginEditBlocks``, OIEI.cpp). Blocks are supported on the Qt main thread only; a Begin on another thread is ignored with a warning (the changes are then not grouped), although the spec allows edit blocks in kOfxActionInstanceChanged, which Natron runs on another thread only for the TrackerPM plug-in of the tracker's pattern-matching mode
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
     - NodeSerialization.cpp:105-118 (persistent and modified knobs; plug-in ID and version saved by the node). Major-version matching belongs to the loading/plug-in cache area
     - OK
   * - L2
     - `ofxParameter.rst:623-633 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L623-L633>`__ load order: create the instance with its params → set plug-in defaults → set persistent values from the setup → call CreateInstance
     - MUST
     - OEI.cpp:436 ``populate()`` (knobs with plug-in defaults) → :473 ``initializeKnobs`` → :517 ``loadKnobs(serialization)`` → :553 ``createInstanceAction()``
     - OK
   * - L3
     - `ofxParameter.rst:635-640 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L635-L640>`__ "not an error for a parameter to exist in the plugin but not the setup, and vice versa"
     - MUST
     - Unmatched knobs skipped (Node.cpp:1141-1156); unmodified knobs aren't saved, so a new plug-in default applies. Type changes are skipped (Node.cpp:1162-1165)
     - OK
   * - L4
     - Choice restore by index (`ofxParameter.rst:190-193 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L190-L193>`__, 238-242)
     - MUST
     - By index for a plug-in without option IDs whose options are fixed, as the spec says; otherwise by option ID, the value that the Natron extension (P26) stores for the plug-in, as T8 says
     - OK
   * - L5
     - Saved setup → plug-in defaults (step 4)
     - MUST
     - Defaults overwritten by the defaults saved in the project (Node.cpp:1174): see P13
     - PARTIAL (low)
   * - L6
     - SyncPrivateData before save/copy (`ofxParam.h:283-293 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L283-L293>`__, `ofxParameter.rst:20-25 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L20-L25>`__)
     - MUST
     - NodeSerialization.cpp:64-70 calls ``syncPrivateData_other_thread()`` for every OFX node before serialising (save, copy/paste, PyPlug)
     - OK
   * - L7
     - instanceChanged after project load
     -
     - NEXT, out of scope
     - NEXT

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
     - hP.cpp:430
     - OK
   * - R2
     - `ofxParametricParam.h:58-71 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L58-L71>`__ ParametricUIColour, default unset, 3 doubles per dimension; "**If not set, the host should generally draw these in white**"
     - SHOULD
     - OPI.cpp:4557-4566 reads 3\*dim values into a zero-filled vector (``Set::getPropertyN`` swallows the BadIndex, hPS.cpp:745-753), so unset colours give **black** (0,0,0) curves, and partly set colours fill the rest with 0. Worse, oPP.cpp:177-187 (the "default colour" code, run for each curve after the constructor) writes its default colour vector **into kOfxParamPropDisplayMax** instead of UIColour, with dim\*3 values (``getDoublePropertyN(kOfxParamPropDisplayMax...)`` / ``setDoublePropertyN(kOfxParamPropDisplayMax, &v[0], dim*3)``). With UIColour unset, DisplayMax becomes [1,0,0,0,1,0,...]: DisplayMax 0 for curves 1 and 2 of a 3D parametric, and the DisplayMax notify hook passes it to the knob (OPI.cpp:4683-4698)
     - WRONG (problem 3)
   * - R3
     - `ofxParametricParam.h:73-86 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L73-L86>`__ ParametricInteractBackground default NULL; host draws the default background; ortho transform in parametric space; no pen/key actions
     - MAY
     - OPI.cpp:4570-4576 → overlay interact on the curve widget
     - OK (transform not checked: interacts area)
   * - R4
     - `ofxParametricParam.h:98-107 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L98-L107>`__ ParametricRange default (0,1), first < second
     - DEFAULT
     - hP.cpp:500-503; OPI.cpp:4567-4571 applied only if max>min
     - OK
   * - R5
     - `ofxParametricParam.h:136-139 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L136-L139>`__, `ofxParameter.rst:1027-1031 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L1027-L1031>`__ defaults: identity curve unless the plug-in sets control points on the **descriptor**; instances get that curve
     - MUST
     - Descriptor control points stored as ``kOfxParamPropControlPoints_<i>`` and replayed into the instance (oPP.cpp:189-201, OIEI.cpp:680-691 ``defaultInitializeAllCurves`` + ``setDefaultCurvesFromCurves``). Not checked: whether an empty descriptor gives an identity curve rather than an empty one (KnobParametric code)
     - OK (partly checked)
   * - R6
     - parametricParamGetValue `ofxParametricParam.h:143-160 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L143-L160>`__: OK / ErrBadHandle / **ErrBadIndex for a bad curve index**
     - MUST
     - oPP.cpp → ``OfxParametricInstance::getValue`` (OPI.cpp): every parametric suite function of ``OfxParametricInstance`` returns kOfxStatErrBadIndex for a bad curve index, and for a bad control point index
     - OK
   * - R7
     - GetNControlPoints `ofxParametricParam.h:163-178 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L163-L178>`__ OK/ErrBadHandle/ErrBadIndex
     - MUST
     - oPP.cpp:418-470 checks the index → ErrBadIndex
     - OK
   * - R8
     - GetNthControlPoint `ofxParametricParam.h:180-199 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L180-L199>`__ OK/ErrBadHandle/ErrUnknown
     - MUST
     - oPP.cpp:494-560 (ErrBadIndex for a bad curve or point: more precise)
     - OK
   * - R9
     - SetNthControlPoint `ofxParametricParam.h:201-229 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L201-L229>`__ (addAnimationKey meaningless without parametric animation)
     - MUST
     - oPP.cpp:619-690 → OPI.cpp:4760-4777
     - OK
   * - R10
     - AddControlPoint `ofxParametricParam.h:231-256 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L231-L256>`__: "If a key exists sufficiently close to 'key', then it will be set"
     - MUST
     - OPI.cpp:4779-4815 → ``KnobParametric::addControlPoint`` (replacing a close key not checked); rejects NaN/inf; per-plug-in interpolation hack
     - OK (partly checked)
   * - R11
     - DeleteControlPoint / DeleteAllControlPoints `ofxParametricParam.h:258-274 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L258-L274>`__
     - MUST
     - oPP.cpp:997-1130 → OPI.cpp:4817-4850
     - OK
   * - R12
     - `ofxParameter.rst:971-982 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L971-L982>`__: paramGetValue/AtTime/Derivative/Integral/SetValue/AtTime are invalid on parametric params
     - MUST
     - ParametricInstance has no getV/setV → kOfxStatErrUnsupported (hP.cpp:982-1014)
     - OK
   * - R13
     - `ofxParameter.rst:973-975 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L973-L975>`__ "All [other] functions in the standard parameter suite are valid" (keys: none without animation; paramCopy)
     - MUST
     - Key functions return "no keys" (oPP.cpp:252-276). paramCopy goes to ``OfxParametricInstance::copyFrom`` → ``OfxKeyFrame::copyFrom``, which copies the curves (``KnobParametric::cloneExtraData``; S15)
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

**Problem 3. Parametric UI colour: black when unset, and the default-colour code clobbers DisplayMax (WRONG, UI).** Spec `ofxParametricParam.h:58-71 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParametricParam.h#L58-L71>`__. The ``OfxParametricInstance`` constructor (OPI.cpp) reads the colours into a zero-filled vector, so unset colours give black curves. ofxhParametricParam.cpp:177-187 reads and writes **kOfxParamPropDisplayMax** where it means kOfxParamPropParametricUIColour (dim\*3 values, pattern [1,0,0,0,1,0,...]), which can set a 0 display max for curves 1 and 2 through the DisplayMax notify hook (R2).

*Second check:* no other code sets UIColour. Plug-ins that set UIColour for every curve (most openfx-misc ones) are not affected.

**Problem 4. paramGetNumKeys/KeyTime report 2 fake keys (t=0, t=1) when dimension 0 has an expression (PARTIAL, deliberate).** Spec `ofxParam.h:1134-1164 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L1134-L1164>`__. ``getOfxKeyFrames`` (OPI.cpp, a documented workaround so that GeneratorPlugin isIdentity sees animation). The expression on dimension 0 is used for every dimension. **Deliberate, won't fix** (S10).

**Problem 5. Custom params are always hidden and disabled, so their InteractV1 is never shown (PARTIAL).** Spec `ofxParameter.rst:381-394 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L381-L394>`__. OIEI.cpp ``newParam`` makes them secret and disabled; ``OfxCustomInstance::setSecret`` and ``setEnabled`` (OPI.cpp) are no-ops (T14).

**Problem 6. The param interact aspect is not applied (PARTIAL).** Spec `ofxParam.h:209-240 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L209-L240>`__. Natron reads kOfxParamPropInteractSizeAspect (``OfxParamOverlayInteract::getPixelAspectRatio``), but the widget doesn't keep that aspect (Gui/CustomParamInteract.cpp). Also, a size or aspect set on the param that equals the default (10x10, aspect 1) counts as unset, so the interact descriptor's value is used instead (P-Int3).

**Problem 7. Project load replaces plug-in defaults with the defaults saved in the project (PARTIAL, low).** Spec `ofxParameter.rst:630 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L630>`__ (step 4). ``cloneDefaultValues`` in Node.cpp; this only affects "reset to default" for knobs saved in the project (P13, L5).

**Problem 8. Small ones (PARTIAL, low):** ScriptName is ignored (Python uses the param name, P10); ShowTimeMarker is ignored (P17).

NEXT items seen (out of scope): kOfxParamInterpType (HostSupport hP.cpp:676-685). InstanceChanged after project load is sent for clips only: params whose value changes after createInstance (links and expressions restored later) are not notified.

Counts
------

Table rows (105): OK 93, PARTIAL 9, WRONG 1, NEXT 2. Some topics appear in more than one row: paramCopy in S15 and R13, custom interpolation in H1, T15 and P32, ChoiceOrder in T9 and P25, the project defaults (problem 7) in P13 and L5.

Distinct problems (1-8): 1 WRONG (3), 7 PARTIAL (1; 2 and 4 deliberate; 5, 6, 7, 8).
