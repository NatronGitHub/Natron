.. _ofx-host-conformance-imageeffect:

OFX host conformance: image effects
===================================

This page is part of the :ref:`OpenFX 1.5.1 host conformance <ofx-host-conformance>` chapter.
It covers the image-effect API: contexts, plug-in and host descriptor properties, clip
preferences, clips and images, the image-effect actions, render thread safety and the
image-effect suite.

**Spec scope.** The headers ``ofxImageEffect.h`` and ``ofxPixels.h`` (which only defines pixel
structs and has no host statements), and the Reference pages ``ofxImageEffectContexts.rst``,
``ofxClipPreferences.rst``, ``ofxImageClip.rst``, ``ofxRendering.rst``,
``ofxThreadSafety.rst``, ``ofxProcessingArch.rst``, the temporal and infinite-RoD parts of
``ofxCoordSystem.rst``, ``ofxImageEffectAPI.rst`` and ``ofxImageEffectActions.rst``.
Plug-in-only obligations are skipped unless the host has to check them. Generic actions (Load,
Describe, CreateInstance, InstanceChanged...) are on the :ref:`core page <ofx-host-conformance-core>`;
colour management and GPU rendering are on the
:ref:`interacts, GPU and packaging page <ofx-host-conformance-interact-gpu-packaging>`.

**Spec reference abbreviations.** ``h:`` (and a bare ``:line`` in the spec column) is
``ofxImageEffect.h``. ``clipprefs.rst`` is ``ofxClipPreferences.rst``, ``contexts.rst`` is
``ofxImageEffectContexts.rst``, ``imageclip.rst`` is ``ofxImageClip.rst``, ``render.rst``
and ``rendering.rst`` are ``ofxRendering.rst``, ``procarch.rst`` is ``ofxProcessingArch.rst``,
``coordsys.rst`` is ``ofxCoordSystem.rst`` and ``threadsafety.rst`` is ``ofxThreadSafety.rst``.

**Code references.** ``HS`` is ``libs/OpenFX/HostSupport/src/`` (an ``HS`` symbol without a file is
in ``ofxhImageEffect.cpp``), and ``N`` is Natron. Natron files are named without their directory
(mostly ``Engine/``).
The rows are numbered per section: row 3.9 is row 9 of section 3.

Verdicts: **OK**; **MISSING** (not implemented); **WRONG** (implemented, but contradicts the spec); **PARTIAL** (partly implemented, or only in some cases); **N/A** (does not apply to Natron); **NEXT** (seen, but out of scope of these pages). The level column gives the strength of the spec statement (MUST, SHOULD, MAY) or DEFAULT for a default value. Spec references link to the upstream ``OFX_Release_1.5.1`` tag. Code references give the file and the function, method or variable, without line numbers, so that they stay valid when the code moves. Items marked **deliberate, won't fix** are known deviations that Natron keeps on purpose.

1. ofxImageEffect.h: contexts, types and host descriptor
--------------------------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec (1.5.1)
     - level
     - Natron + HostSupport
     - verdict
   * - 1
     - `ofxImageEffect.h:55-72 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L55-L72>`__ the six standard contexts; `ofxImageEffectContexts.rst:65-74 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxImageEffectContexts.rst?plain=1#L65-L74>`__ "A host indicates which contexts it supports by setting kOfxImageEffectPropSupportedContexts in the global host descriptor"
     - MUST
     - N: Engine/OfxHost.cpp ``OfxHost::setProperties`` advertises Generator, Filter, General and Transition. Paint and Retimer are not advertised. Reader/Writer are commented out there (Furnace bug).
     - OK
   * - 2
     - `ofxImageEffect.h:527-530 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L527-L530>`__ "If a host does not support a certain context, then it need not call DescribeInContext for that context"; `ofxImageEffectContexts.rst:56-63 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxImageEffectContexts.rst?plain=1#L56-L63>`__ a tree host should prefer General
     - MAY/SHOULD
     - N: ``OfxHost::getSupportedContexts()`` (OfxHost.cpp) keeps the plug-in's contexts that Natron can instantiate, by order of preference: Reader > Writer > Tracker > General > Filter > Paint > Generator > Transition. ``OfxHost::getPluginContextAndDescribe()`` describes only those, lazily, until one succeeds, so General is preferred when the plug-in has it. Retimer is never described: a plug-in whose only context is Retimer is not loaded, with a message in the error log (``OfxHost::loadOFXPlugins()``). Paint is described and instantiated, with the clips of the Paint context (Source, Brush and Output, whose clip preferences follow 3.6), although Natron does not advertise it (1.1).
     - OK
   * - 3
     - `ofxImageEffect.h:548 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L548>`__ DescribeInContext returns kOfxStatErrMissingHostFeature: "the context will be ignored by the host"
     - MUST
     - HS ``ImageEffectPlugin::getContext()`` (ofxhImageEffectAPI.cpp) keeps the descriptor only for kOfxStatOK or kOfxStatReplyDefault, and returns NULL otherwise. N ``OfxHost::getPluginContextAndDescribe()`` then tries the plug-in's next supported context (OfxHost.cpp); the plug-in fails to load only when every context fails, with the failed contexts in the message. Exception: a failed Reader or Writer context is not followed by another one, since Natron already registered the plug-in as a reader or writer (test ``OfxContexts.MissingHostFeatureFallback``).
     - OK
   * - 4
     - Reader/Writer contexts (task list)
     - n/a
     - These are TuttleOFX extensions (``kOfxImageEffectContextReader/Writer``) and are not in 1.5.1. Natron uses them without advertising them (OfxHost.cpp ``OfxHost::getSupportedContexts``). Default RoD: HS ofxhImageEffect.cpp ``Instance::calcDefaultRegionOfDefinition``.
     - N/A (extension)
   * - 5
     - `ofxImageEffectContexts.rst:93-97 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxImageEffectContexts.rst?plain=1#L93-L97>`__ the instance context never changes and is readable from kOfxImageEffectPropContext
     - MUST
     - HS ofxhImageEffect.cpp ``effectInstanceStuff`` (read-only) and ``Instance::Instance``.
     - OK
   * - 6
     - `ofxImageEffect.h:74-87 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L74-L87>`__ kOfxPropType values: "kOfxTypeImageEffectInstance ... on image effect instance handles"
     - DEFAULT
     - HS: an instance copies the descriptor property set (``Base(other)``), whose kOfxPropType is kOfxTypeImageEffect, then the ``ImageEffect::Instance`` constructor sets kOfxPropType to kOfxTypeImageEffectInstance. The host has kOfxTypeImageEffectHost (HS ofxhHost.cpp), clips have kOfxTypeClip and images have kOfxTypeImage (ofxhClip.cpp). kOfxPropType is "any object handle (read only)" (`ofxCore.h:651 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L651>`__): HS declares it read-only for the plug-in on every set, images included. Under Natron's ``ePluginReadOnlyWarn`` policy a plug-in write is accepted with a one-time warning (core R2).
     - OK
   * - 7
     - `ofxImageEffectContexts.rst:182-187 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxImageEffectContexts.rst?plain=1#L182-L187>`__ and 287-317: Transition/SourceTime are host-driven pseudo-parameters, "not meant to be treated as normal parameters"
     - SHOULD
     - Natron shows 'Transition' as an ordinary parameter, animated with a curve unless the plug-in disables animation (the "explicit curve" UI), with its own label, hint and 0-1 range, first on the main page and in no group, whatever the plug-in set (``OfxImageEffectInstance::setTransitionParamProperties()``). Natron doesn't support the Retimer context, hence 'SourceTime'.
     - OK
   * - 8
     - `ofxImageEffectContexts.rst:113-133 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxImageEffectContexts.rst?plain=1#L113-L133>`__ generator: "the host must choose" output components and depths among the ones the plug-in supports
     - MUST
     - N ``EffectInstance::getDefaultMetadata()`` maps the output components and depth to the closest ones the plug-in supports (``findClosestSupportedComponents``, ``getClosestSupportedBitDepth``), and ``EffectInstance::Implementation::checkMetadata()`` maps the values the plug-in returns the same way.
     - OK
   * - 9
     - `ofxImageEffect.h:596-604 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L596-L604>`__ kOfxImageEffectHostPropIsBackground
     - DEFAULT
     - N OfxHost.cpp ``OfxHost::setProperties``: ``appPTR->isBackground()``.
     - OK
   * - 10
     - `ofxImageEffect.h:752-767 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L752-L767>`__ kOfxImageEffectHostPropNativeOrigin
     - DEFAULT
     - N OfxHost.cpp ``OfxHost::setProperties`` BottomLeft.
     - OK
   * - 11
     - `ofxImageEffect.h:795-803 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L795-L803>`__ kOfxImageEffectPropSupportsOverlays
     - DEFAULT
     - N OfxHost.cpp ``OfxHost::setProperties`` = 1.
     - OK
   * - 12
     - `ofxImageEffect.h:995-1025 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L995-L1025>`__ host SupportedPixelDepths and SupportedComponents
     - DEFAULT
     - N OfxHost.cpp ``OfxHost::setProperties``: Float, Short, Byte (no Half); RGBA, Alpha, RGB (setting-dependent) plus extensions. Each SupportedComponents value "must be one of" the components (`ofxImageEffect.h:1015 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1015>`__): when the "RGB components support" preference is off, RGB is left out of the list, which leaves no empty value in its place (test ``OfxHostProperties.SupportedComponentsWithoutRGB``).
     - OK
   * - 13
     - `ofxImageEffect.h:649-675 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L649-L675>`__ host kOfxImageEffectPropSupportsMultipleClipDepths / MultipleClipPARs
     - DEFAULT
     - N OfxHost.cpp ``OfxHost::setProperties`` = 1 / 1.
     - OK (see 3.x for honouring)
   * - 14
     - `ofxImageEffect.h:691-715 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L691-L715>`__ host SetableFrameRate / SetableFielding
     - DEFAULT
     - Both 1 (``OfxHost::setProperties``). SetableFrameRate stays 1 for 2.6, see 3.11 (test ``OfxHostProperties.SetableFrameRate``); SetableFielding is 1 because Natron keeps the fielding a plug-in sets, see 3.10 (test ``OfxClipPreferences.SetableFielding``).
     - OK (see 3.10 and 3.11)
   * - 15
     - `ofxImageEffect.h:829-857 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L829-L857>`__ host SupportsMultiResolution, SupportsTiles; `ofxImageEffect.h:860-873 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L860-L873>`__ TemporalClipAccess
     - DEFAULT
     - N OfxHost.cpp ``OfxHost::setProperties`` = 1, 1, 1.
     - OK
   * - 16
     - `ofxImageEffect.h:717-735 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L717-L735>`__ host kOfxImageEffectInstancePropSequentialRender: "2 ... can sometimes render sequentially, and will have set kOfxImageEffectPropSequentialRenderStatus on the relevant actions"
     - DEFAULT
     - N OfxHost.cpp ``OfxHost::setProperties`` = 2. See 5.x for how the status is set.
     - OK (value)
   * - 17
     - `ofxImageEffect.h:1167-1179 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1167-L1179>`__ host kOfxImageEffectPropRenderQualityDraft
     - DEFAULT
     - N OfxHost.cpp ``OfxHost::setProperties`` = 1.
     - OK

2. ofxImageEffect.h: plug-in descriptor properties (defaults, and whether the host honours them)
------------------------------------------------------------------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron + HostSupport
     - verdict
   * - 1
     - `ofxImageEffect.h:606-617 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L606-L617>`__ kOfxImageEffectPluginPropSingleInstance "1 - only one instance can exist at any one time", default 0
     - MUST (host)
     - HS: default 0, getter ``Base::isSingleInstance()``. N ``OfxEffectInstance::createOfxImageEffectInstance()`` keeps the live instances of each single-instance plug-in in a global map and refuses a second node with an error ("allows only one instance at a time"). ``OfxEffectInstance::createRenderClone()`` makes no render clone of such a plug-in: its renders use the main instance, one at a time. Deleting the node destroys its plug-in instance (``suspendSingleInstance()``, from ``Node::deactivate()``; undo makes a new one), so the user can then create another node. Two exceptions, both deliberate: a project that already has several instances is loaded with all of them, with a warning in the error log; and moving nodes into or out of a group (``AllowExtraSingleInstances``, Gui/NodeGraphUndoRedo.cpp) creates the copy before it deletes the original, so two instances exist for a moment. A temporary node out of the project (to show the documentation) is not counted (tests ``OfxSingleInstance.*``).
     - PARTIAL: honoured, except for old projects with several instances and for the copy made when nodes move into or out of a group
   * - 2
     - `ofxImageEffect.h:619-636 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L619-L636>`__ kOfxImageEffectPluginRenderThreadSafety, default InstanceSafe
     - DEFAULT/MUST
     - HS default InstanceSafe (``effectDescriptorStuff``). Honouring: see section 6.
     - OK (default)
   * - 3
     - `ofxImageEffect.h:638-647 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L638-L647>`__ HostFrameThreading, default 1
     - DEFAULT
     - HS default 1 (``effectDescriptorStuff``). See 6.4.
     - OK
   * - 4
     - `ofxImageEffect.h:649-675 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L649-L675>`__ plug-in MultipleClipDepths / MultipleClipPARs, default 0
     - DEFAULT
     - HS ``effectDescriptorStuff``.
     - OK
   * - 5
     - `ofxImageEffect.h:678-689 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L678-L689>`__ ClipPreferencesSlaveParam: "A value change in any one of these will trigger a call to the clip preferences action"
     - MUST
     - N OfxImageEffectInstance.cpp ``OfxImageEffectInstance::newParam`` calls ``setIsMetadataSlave``; Knob.cpp ``KnobHolder::endChanges`` and ``KnobHolder::appendValueChange`` count changes and refresh the metadata, which calls GetClipPreferences.
     - OK
   * - 6
     - `ofxImageEffect.h:717-735 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L717-L735>`__ SequentialRender: "plugin descriptor (read/write) or plugin instance (read/write)"
     - MUST
     - HS: the instance starts with the descriptor's value. N ``OfxEffectInstance::getSequentialPreference()`` reads kOfxImageEffectInstancePropSequentialRender on the instance each time, so a value the plug-in sets later (e.g. in InstanceChanged) is used; ``Node::getCurrentSequentialRenderSupport()`` does not cache it.
     - OK
   * - 7
     - `ofxImageEffect.h:829-842 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L829-L842>`__ SupportsMultiResolution, default 1 for plugins
     - DEFAULT
     - HS ``effectDescriptorStuff``. N OfxEffectInstance.cpp ``OfxEffectInstance::supportsMultiResolution`` (descriptor AND instance).
     - OK
   * - 8
     - `ofxImageEffect.h:844-857 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L844-L857>`__ SupportsTiles, default 1 for plugin and clip; "V1.4: possible to change in Instance Changed"
     - DEFAULT/MUST
     - HS ``effectDescriptorStuff`` and ofxhClip.cpp ``clipDescriptorStuffs``. The instance inherits the descriptor value through ``Base(other)``, so the upstream HostSupport bug (the instance not inheriting the descriptor's SupportsTiles, a NEXT item) is not present here. N OfxEffectInstance.cpp ``OfxEffectInstance::supportsTiles`` reads the instance and the output clip. EffectInstance.cpp ``EffectInstance::onKnobValueChanged_public`` calls ``refreshDynamicProperties()`` after every instanceChanged (Node.cpp).
     - OK
   * - 9
     - `ofxImageEffect.h:860-873 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L860-L873>`__ TemporalClipAccess, default 0 for plugin and clip
     - DEFAULT
     - HS ``effectDescriptorStuff`` and ofxhClip.cpp ``clipDescriptorStuffs``.
     - OK
   * - 10
     - `ofxImageEffect.h:1181-1195 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1181-L1195>`__ kOfxImageEffectPropNoSpatialAwareness (1.5.1), plug-in default "false"
     - DEFAULT
     - HS ``effectDescriptorStuff`` default "false".
     - OK
   * - 11
     - `ofxImageEffect.h:1369-1378 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1369-L1378>`__ FieldRenderTwiceAlways (default 1); `ofxImageEffect.h:1380-1394 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1380-L1394>`__ clip FieldExtraction (default Doubled)
     - DEFAULT
     - HS ``effectDescriptorStuff`` and ofxhClip.cpp ``clipDescriptorStuffs`` set the defaults. Natron never renders fields (see 4.10).
     - OK
   * - 12
     - `ofxImageEffect.h:1027-1048 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1027-L1048>`__ clip Optional (default 0), IsMask (default 0)
     - DEFAULT
     - HS ofxhClip.cpp ``clipDescriptorStuffs``.
     - OK

3. Clip preferences (`ofxImageEffect.h:286-345 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L286-L345>`__, ofxClipPreferences.rst)
------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

Natron does not use HS ``Instance::getClipPreferences()``. It has its own path: N OfxEffectInstance.cpp ``OfxEffectInstance::getPreferredMetadata`` → OfxImageEffectInstance.cpp (``setupClipPreferencesArgsFromMetadata`` / ``getClipPreferences_safe``). The defaults come from EffectInstance.cpp (``getDefaultMetadata``), the post-check from EffectInstance.cpp (``checkMetadata``), and the results are pushed back to the clips at OfxEffectInstance.cpp ``OfxEffectInstance::onMetadataRefreshed``.

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron
     - verdict
   * - 1
     - `ofxImageEffect.h:293-296 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L293-L296>`__ "called once after creation of an instance, each time an input clip is changed, and whenever a [slave] parameter ... has its value changed"
     - SHOULD
     - Done by the metadata refresh on creation, on input change (NodeInputs.cpp ``Node::endInputEdition`` → forceRefreshAllInputRelatedData) and on slave-param change (2.5).
     - OK
   * - 2
     - `ofxClipPreferences.rst:42-43 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxClipPreferences.rst?plain=1#L42-L43>`__ "The clip preferences action is never called until all non-optional clips have been attached"
     - MUST
     - N ``Node::refreshAllInputRelatedData()``: ``canCallRefreshMetadata = true; // = !hasMandatoryInputDisconnected();``, on purpose, "so that layer menus get properly created" (comment there; commit 90d644baa). ``areAllNonOptionalClipsConnected()`` (OfxImageEffectInstance.cpp) and HS ``checkClipConnectionStatus()`` (ofxhImageEffect.cpp) have no callers in Natron.
     - WRONG (deliberate, won't fix)
   * - 3
     - `ofxImageEffect.h:298-299 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L298-L299>`__ inArgs is NULL
     - DEFAULT
     - OfxImageEffectInstance.cpp ``OfxImageEffectInstance::getClipPreferences_safe`` passes 0.
     - OK
   * - 4
     - `ofxImageEffect.h:301-311 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L301-L311>`__ OfxImageClipPropComponents\_/Depth\_ for every attached input clip and the output clip
     - MUST
     - OfxImageEffectInstance.cpp ``OfxImageEffectInstance::setupClipPreferencesArgsFromMetadata`` covers all clips, connected or not.
     - OK
   * - 5
     - `ofxClipPreferences.rst:101-118 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxClipPreferences.rst?plain=1#L101-L118>`__ depth: if host or plug-in sets MultipleClipDepths to 0, all clips get one common depth, "the deepest depth of any input clip mapped to a depth the plugin supports"; "the only case where a plugin may set the output depth" is when both are 1
     - MUST
     - Default: the deepest connected depth, mapped to the closest supported one (``EffectInstance::getDefaultMetadata``). The Depth\_ properties are read-only for the plug-in unless both sides support multiple depths, and the depths are read back only from the properties the plug-in may write (``OfxImageEffectInstance::getClipPreferences_safe``, Engine/OfxImageEffectInstance.cpp). Under Natron's ``ePluginReadOnlyWarn`` policy a write to a read-only one is accepted with a warning, and ignored (test ``OfxClipDepth.PluginWithoutMultipleDepthsCannotSetTheDepth``).
     - OK
   * - 6
     - `ofxClipPreferences.rst:161-170 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxClipPreferences.rst?plain=1#L161-L170>`__ components: "in all contexts, except for the general context, mandated input clips cannot have their component types remapped, nor can the output"; general output default "RGBA if any of the inputs is RGBA, otherwise A if the effect has any inputs, otherwise RGBA"
     - MUST/DEFAULT
     - Default (``EffectInstance::getDefaultMetadata``): in the General context, the output gets the union of the components of the connected inputs other than the masks, mapped to the closest supported value: Alpha with Alpha gives Alpha, RGB with RGB gives RGB, Alpha with RGB or RGBA gives RGBA; with no input, RGBA. This is the rule of the NatronGitHub HostSupport and Support library (``getDefaultOutputClipComponents``); upstream HostSupport takes the most chromatic components instead (RGB with Alpha gives RGB). The spec's default covers RGBA and Alpha only (see :ref:`ofx-host-conformance-ambiguities`). In the Filter, Paint and Retimer contexts the output gets the Source's components, and in the Transition context SourceFrom, SourceTo and the output get the union of the two sources' (``OfxEffectInstance::getInputsWithOutputComponents``). In the Filter, Generator, Paint, Transition and Retimer contexts, the plug-in's requests for the components of the output and the mandated inputs are ignored, with a warning in the error log naming them; in the Paint, Transition and Retimer contexts their depth and PAR requests too, since there "a plugin cannot change any of the pixel preferences of any of the clips" (Paint `ofxImageEffectContexts.rst:232-233 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxImageEffectContexts.rst?plain=1#L232-L233>`__, Transition `:196-197 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxImageEffectContexts.rst?plain=1#L196-L197>`__, Retimer `:266-267 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxImageEffectContexts.rst?plain=1#L266-L267>`__). Optional inputs keep the plug-in's requests (``OfxImageEffectInstance::getClipPreferences_safe``, with HostSupport's ``Instance::pluginMayNotSetComponents`` and ``pluginMayNotSetPixelPreferences``). The Reader and Writer contexts, which are extensions defined only in NatronGitHub/openfx's ofxImageEffect.h (``kOfxImageEffectContextReader`` and ``kOfxImageEffectContextWriter``, under ``OFX_EXTENSIONS_TUTTLE``; upstream's header has neither), and Natron's Tracker context count as General, so that a reader sets the components of the file it reads. Tests: ``OfxClipComponents.*``.
     - OK (General default by decision)
   * - 7
     - `ofxClipPreferences.rst:174-177 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxClipPreferences.rst?plain=1#L174-L177>`__ the host "must map the clip to RGBA in a manner transparent to the plugin" for unsupported input components
     - MUST
     - Done by ``getImage(... mapImageToClipPref ...)`` (OfxClipInstance.cpp ``OfxClipInstance::getInputImageInternal`` → EffectInstance::getImage converts to the clip components).
     - OK
   * - 8
     - `ofxClipPreferences.rst:186-199 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxClipPreferences.rst?plain=1#L186-L199>`__ and `ofxImageClip.rst:232-233 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxImageClip.rst?plain=1#L232-L233>`__ PAR: if the plug-in does not support multiple PARs, "the host must resample all images fed to that effect to agree with the output's PAR"; the common PAR "will be the smallest on all the inputs"
     - MUST
     - The host does not resample by itself: it proposes a Reformat node that does. When the user connects, in the Node Graph, an input whose PAR differs from the PAR of the other inputs of a node that does not support multiple PARs (``Node::canConnectInput`` returns eCanConnectInput_differentPars), Natron asks whether to insert a Reformat (openfx-misc's ``net.sf.openfx.Reformat``, the default answer), connect anyway, or cancel. Dropping a node onto an arrow (for its own input and for the node below), dropping a node onto another one (which creates a Merge), and the automatic connection of a node created with another one selected ask the same question. The Reformat resamples the new input to the PAR of the other inputs (the smallest one if they differ), keeping its displayed size and its RoD outside of the format: To Box, Distort, Preserve BBox, box PAR the target PAR, box width the input width times input PAR / target PAR (``PixelAspectReformat``, Engine/PixelAspectReformat.cpp; tests ``PixelAspectReformat.*``, ``gui.graph_par_reformat``). The target is the other inputs' PAR, as decided for Natron (the new input is adapted), not the spec's common PAR, "the smallest on all the inputs": they differ when the new input has the smallest PAR, and that input then loses horizontal resolution. The Reformat's Keep Origin (``keepOrigin``, Reformat 3 of openfx-misc, in its recent builds) is turned on when the plug-in has it, so that an input whose format does not start at (0, 0) keeps its place (its origin rounded to the output pixels); an older Reformat maps the input format onto a box at (0, 0), and such an input is moved by its origin. In Python, ``Effect.connectInput()`` raises ValueError for such an input and ``Effect.connectInputWithReformat()`` inserts the Reformat (test ``headless.connect_par_reformat``). Without Reformat, the Node Graph warns and connects. Remaining: project loads, pastes, PyPlug and Python project scripts connect such inputs without a check (the PARs are known only once the node tree is refreshed), connections made by other code through ``NodeCollection::connectNodes()`` connect them with a warning in the log, a later change of an upstream PAR keeps them, and ``EffectInstance::Implementation::checkMetadata()`` then relabels the input PAR to the output PAR and, for an OpenFX effect, warns in the Node Graph that the result is wrong. The default output PAR is the first connected input's PAR, not the smallest (``EffectInstance::getDefaultMetadata()``).

       Deferred past 2.6: host-side resampling, the host itself resampling every image fed to such an effect to the common PAR, "the smallest on all the inputs", as the spec asks. It would cover the cases that the Reformat leaves (loads, pastes, PyPlugs, scripts, other code's connections and later upstream PAR changes), where no one can be asked and inserting nodes would change the graph that the user saved, and it would set the default output PAR to the smallest. It needs a PAR conversion in the image path of the inputs (``EffectInstance::getImage``): a resampling filter, and the RoI and RoD mapped between the two PARs, for the CPU and GPU images. That is a change of the render path, too large for 2.6; until then the Reformat proposed at connection time is the fix, and the other cases keep the relabelling and its warning.
     - PARTIAL (host-side resampling deferred past 2.6)
   * - 9
     - `ofxClipPreferences.rst:197-199 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxClipPreferences.rst?plain=1#L197-L199>`__ with both at 1, each clip keeps its own PAR (defaults)
     - DEFAULT
     - With multiple clip PARs supported, a connected input gets the PAR of its own input (Engine/EffectInstance.cpp ``EffectInstance::getDefaultMetadata``), as HostSupport's ``setupClipPreferencesArgs`` does, and that PAR is reported on its images (test ``OfxMultiplePAR.EachInputGetsItsOwnPAR``).
     - OK
   * - 10
     - `ofxClipPreferences.rst:204-223 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxClipPreferences.rst?plain=1#L204-L223>`__, `ofxImageEffect.h:705-715 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L705-L715>`__ fielding: plug-in may set kOfxImageClipPropFieldOrder only if host SetableFielding=1
     - MAY (host may refuse)
     - The host says 1 (``OfxHost::setProperties``): the fielding that the plug-in sets in the out-args (``OfxImageEffectInstance::getClipPreferences_safe``) is the node's metadata fielding, which the output clip and the input clips downstream report (``OfxClipInstance::getFieldOrder``), and which a writer reads (WriteFFmpeg encodes interlaced material). openfx-misc's Deinterlace sets "none", and NoOp offers its field order options only with 1. The default is kOfxImageFieldNone, whatever the inputs ("host dependent"). Natron renders frames, never fields. Test ``OfxClipPreferences.SetableFielding``.
     - OK
   * - 11
     - `ofxClipPreferences.rst:228-263 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxClipPreferences.rst?plain=1#L228-L263>`__ frame rate: SetableFrameRate=1 lets the plug-in change the output FPS, which "is effectively changing the number of frames in the output clip", nFrames' = nFrames\*FPS'/FPS
     - descriptive (consequence)
     - The FPS is accepted (OfxImageEffectInstance.cpp ``OfxImageEffectInstance::getClipPreferences_safe``), but the output frame range is never remapped (OfxEffectInstance.cpp ``OfxEffectInstance::getFrameRange`` has no FPS term). Input clip frame ranges are not converted to output time either (`ofxCoordSystem.rst:287-321 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxCoordSystem.rst?plain=1#L287-L321>`__; OfxClipInstance.cpp ``OfxClipInstance::getFrameRange``). Differing input FPS are refused at connection (NodeInputs.cpp ``Node::canConnectInput``) and warned about (EffectInstance.cpp ``EffectInstance::Implementation::checkMetadata``). Either implement the mapping or advertise SetableFrameRate=0. The output frame rate "must be set to a positive non zero double value" (`ofxImageEffect.h:325 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L325>`__): a frame rate of 0, a negative, an infinite or a NaN one is ignored, with a warning in the error log, the output keeps its default frame rate, and the other results of the action are kept (test ``OfxClipPreferences.InvalidFrameRateIgnored``). Natron reads the frame rate and the clip PARs without HS ``Set::getDoubleProperty``, which throws for a NaN, so that a NaN is ignored like the other invalid values.

       Kept at 1 for 2.6: the plug-in's output FPS is honoured, and a plug-in that changes the number of frames maps time itself, with getTimeDomain and getFramesNeeded (openfx-misc Deinterlace "Double Framerate" does; a host-side mapping would apply its mapping a second time). The shipped plug-ins rely on the value 1: the openfx-io readers (GenericReader::getClipPreferences) set the file's FPS whatever the host says, and it is the only way Natron learns it (viewer playback, the writers' frame rate); openfx-misc Deinterlace only doubles the FPS, and NoOp only defines its "Set Frame Rate" parameter, when the host says 1. Advertising 0 would lose the doubled FPS and NoOp's parameter, and ignoring the readers' FPS would play and write every file at the project FPS. Nuke, Resolve, Fusion, Catalyst Edit and Vegas advertise 0 (`openfx-misc README-hosts.txt <https://github.com/NatronGitHub/openfx-misc/blob/master/README-hosts.txt>`__). Implementing the host-side mapping, as the spec models it (the output frame range scaled, input clips in output time), would change what NoOp and the readers expect.
     - PARTIAL (deliberate, won't fix; see :ref:`ofx-host-conformance-ambiguities`)
   * - 12
     - `ofxClipPreferences.rst:265-280 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxClipPreferences.rst?plain=1#L265-L280>`__ premult: the plug-in cannot change input premult; output default "premultiplied if any input premultiplied, otherwise unpremultiplied if any unpremultiplied, otherwise opaque"
     - DEFAULT
     - Default (EffectInstance.cpp ``EffectInstance::getDefaultMetadata``): only RGBA inputs count; a disconnected optional input counts as premultiplied; RGBA/Alpha output with no premult input → premultiplied, not opaque. checkMetadata forces RGB→opaque and Alpha→premult. This is deliberate (comment "else the output of generators may be opaque"), shared with HS ofxhImageEffect.cpp setDefaultClipPreferences. Input premult is not writable (good).
     - PARTIAL (deliberate, won't fix)
   * - 13
     - `ofxImageEffect.h:328-331 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L328-L331>`__, `ofxClipPreferences.rst:52-75 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxClipPreferences.rst?plain=1#L52-L75>`__ ContinuousSamples default false, FrameVarying default 0
     - DEFAULT
     - ContinuousSamples and FrameVarying default to false (``EffectInstance::getDefaultMetadata``), and the values are read back from the out-args (``OfxImageEffectInstance::getClipPreferences_safe``). An animated parameter doesn't make an effect frame varying: the render and the cache look at the animation itself (``EffectInstance::isFrameVaryingOrAnimated_Recursive``). Test ``OfxClipPreferences.FrameVaryingDefault``.
     - OK
   * - 14
     - `ofxImageEffect.h:315-318 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L315-L318>`__ OfxImageClipPropPreferredColourspaces\_
     - —
     - See the colour management section of the :ref:`interacts, GPU and packaging page <ofx-host-conformance-interact-gpu-packaging>`.
     - N/A here
   * - 15
     - `ofxImageEffect.h:335-343 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L335-L343>`__ return codes: ReplyDefault → defaults; Failed/ErrMemory → error
     - MUST
     - OfxImageEffectInstance.cpp ``OfxImageEffectInstance::getClipPreferences_safe``. Invalid values are caught there: a PAR, a field order or a frame rate that the spec does not allow is ignored with a warning (3.8, 3.10, 3.11).
     - OK
   * - 16
     - `ofxClipPreferences.rst:45-49 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxClipPreferences.rst?plain=1#L45-L49>`__ "these properties cannot animate over the duration of an effect"
     - MUST
     - Metadata are per node, not per time.
     - OK

Which preferences can a host refuse, and what Natron does:

- Depth: the plug-in may set it only if both sides support multiple depths. Natron makes the property read-only; a write is accepted with a warning, and ignored (3.5).

- PAR: the plug-in may set it only if both sides support multiple PARs. Natron forces the inputs to the output PAR, but accepts the plug-in's output PAR (3.8), except in the Paint, Transition and Retimer contexts, where it is ignored with a warning (3.6).

- Fielding: refusable when SetableFielding=0. Natron advertises 1 and keeps the value (3.10).

- Frame rate: refusable when SetableFrameRate=0. Natron advertises 1 and accepts it, without time mapping; the plug-in maps time itself (3.11).

- Components of mandated clips and the output in non-General contexts: refusable. Natron ignores them, with a warning; the depths and PARs too in the Paint, Transition and Retimer contexts (3.6).

- Input premultiplication: never settable. Natron gives the plug-in no way to set it (OK).

4. Clip and image properties (`ofxImageEffect.h:875-1457 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L875-L1457>`__, ofxImageClip.rst)
-----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

N: Engine/OfxClipInstance.cpp. HS: ofxhClip.cpp.

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron
     - verdict
   * - 1
     - `ofxImageEffect.h:890-917 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L890-L917>`__ clip PixelDepth / Components = value set by clip preferences
     - MUST
     - OfxEffectInstance.cpp ``OfxEffectInstance::onMetadataRefreshed`` → ``setComponents``/``setPixelDepth``; OfxClipInstance.cpp ``OfxClipInstance::getComponents``.
     - OK
   * - 2
     - `ofxImageEffect.h:893-917 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L893-L917>`__ and `ofxImageEffect.h:945-970 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L945-L970>`__ the None value "implying a clip is unconnected" (mapped and unmapped)
     - DEFAULT
     - An unconnected input clip, optional or not, reports kOfxImageComponentNone and kOfxBitDepthNone, mapped and unmapped (``OfxClipInstance::getComponents``, ``getUnmappedComponents``, ``getPixelDepth``, ``getUnmappedBitDepth``), also after it is disconnected. kOfxImageClipPropConnected is correct (4.11). Test: ``OfxClipComponents.*``.
     - OK
   * - 3
     - `ofxImageEffect.h:945-970 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L945-L970>`__ Unmapped depth/components = value before mapping
     - MUST
     - Input node's output depth and components (``OfxClipInstance::getUnmappedBitDepth`` and ``OfxClipInstance::getUnmappedComponents``).
     - OK
   * - 4
     - `ofxImageEffect.h:972-992 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L972-L992>`__ clip/image PreMultiplication
     - MUST
     - Clip: input node premult / own metadata (``OfxClipInstance::getPremult``). Image: internal image premult (``OfxImageCommon::OfxImageCommon``).
     - OK
   * - 5
     - `ofxImageEffect.h:1050-1056 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1050-L1056>`__ clip/image PixelAspectRatio
     - MUST
     - Clip: the metadata PAR (``OfxClipInstance::getAspectRatio()``). Image: the clip PAR, given to the ``OfxImageCommon`` constructor. With MultipleClipPARs=1, each input clip has the PAR of its own input (3.9).
     - OK
   * - 6
     - `ofxImageEffect.h:1058-1080 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1058-L1080>`__ FrameRate (input = clip FPS, output = mapped, instance = project) and UnmappedFrameRate
     - MUST
     - Input: nearest non-identity input's FPS (``OfxClipInstance::getFrameRate``). Output: metadata FPS. Instance: project FPS (OfxImageEffectInstance.cpp ``OfxImageEffectInstance::getFrameRate``). Unmapped: input node FPS (``OfxClipInstance::getUnmappedFrameRate``).
     - OK
   * - 7
     - `ofxImageEffect.h:1092-1116 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1092-L1116>`__ FrameRange, UnmappedFrameRange
     - MUST
     - Input node frame range or project range (``OfxClipInstance::getFrameRange`` and ``OfxClipInstance::getUnmappedFrameRange``). No FPS mapping: the plug-in that changes the FPS maps time itself (3.11).
     - PARTIAL (deliberate, won't fix; only matters with FPS changes, see 3.11)
   * - 8
     - `ofxImageEffect.h:931-943 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L931-L943>`__, `ofxImageClip.rst:69-73 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxImageClip.rst?plain=1#L69-L73>`__ ContinuousSamples (and "frame rate should then be set to 0")
     - MUST
     - ``OfxClipInstance::getContinuousSamples`` (``canRenderContinuously()``). A continuous-sample clip keeps the frame rate of its input or of the project, as the "should" of the header allows: the writers take their frame rate from their input, and 0 would break them (see :ref:`ofx-host-conformance-ambiguities`).
     - PARTIAL (deliberate, won't fix)
   * - 9
     - `ofxImageEffect.h:1282-1291 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1282-L1291>`__ clip FieldOrder
     - MUST
     - The metadata fielding (``OfxClipInstance::getFieldOrder()``): the output fielding that the plug-in sets in GetClipPreferences (SetableFielding is 1), given to the output clip and to the input clips that it feeds; a value that is not None, Lower or Upper (Both) is ignored with a warning. The default output fielding is None, whatever the inputs.
     - OK
   * - 10
     - `ofxImageEffect.h:1356-1367 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1356-L1367>`__, `ofxRendering.rst:207-340 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxRendering.rst?plain=1#L207-L340>`__ fields: FieldToRender, kOfxImagePropField, FieldExtraction, render twice at t and t+0.5
     - MUST if fielded
     - Natron renders full frames, also from fielded clips: it always passes kOfxImageFieldNone as FieldToRender (``OfxEffectInstance::render()``, ``isIdentity()`` and ``getTransform()``), and the images are unfielded frames (kOfxImagePropField None, ``OfxImageCommon``). It does not extract fields (FieldExtraction) and does not render twice.
     - PARTIAL
   * - 11
     - `ofxImageEffect.h:1118-1127 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1118-L1127>`__ Connected; "Any clip that is not optional will always be connected during a render action"
     - MUST
     - ``OfxClipInstance::getConnected``. Viewer renders are blocked when a mandatory input upstream is disconnected (ViewerInstance.cpp ``checkTreeCanRender_internal``). The output clip is always connected, whether or not a node reads it (test ``OfxClipConnected.OutputWithoutDownstreamNode``). One case reads 0 during a render, deliberately: Natron treats every mask input as optional, so a non-optional mask that is not connected, or whose mask checkbox is off ("Turning this off will act as though the mask was disconnected"), reads 0 and the effect renders without the mask (``OfxClipInstance::getConnected``, ``Node::isMaskEnabled``, ``OfxEffectInstance::unconnectedRequiredClip``).
     - PARTIAL (deliberate)
   * - 12
     - `ofxImageEffect.h:919-929 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L919-L929>`__ kOfxImagePropUniqueIdentifier
     - MUST
     - ``OfxImageCommon::OfxImageCommon``: the hash of the image's cache key (hex), followed by the mipmap level, the plane, the channels, the depth and the premultiplication of the image. The cache key alone is shared by the images that the cache keeps for one node, time and view, which differ in these (tests ``OfxImageIdentifier.DiffersBetweenRenderScales`` and ``OfxImageIdentifier.DiffersBetweenPlanesDepthsAndPremultiplications``).
     - OK
   * - 13
     - `ofxImageEffect.h:1293-1306 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1293-L1306>`__ kOfxImagePropData points to the bottom-left of the bounds
     - MUST
     - ``OfxImageCommon::OfxImageCommon``: ``pixelAt(bounds.left, bounds.bottom)``.
     - OK
   * - 14
     - `ofxImageEffect.h:1308-1322 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1308-L1322>`__ kOfxImagePropBounds "contained by RegionOfDefinition"
     - MUST
     - ``OfxImageCommon::OfxImageCommon`` = renderWindow ∩ image bounds. Containment is asserted there.
     - OK
   * - 15
     - `ofxImageEffect.h:1324-1338 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1324-L1338>`__ kOfxImagePropRegionOfDefinition in pixel coordinates
     - MUST
     - ``OfxImageCommon::OfxImageCommon``: ``rod.toPixelEnclosing(mipmapLevel, par)``.
     - OK
   * - 16
     - `ofxImageEffect.h:1340-1353 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1340-L1353>`__ RowBytes ≥ sizeof(pixel)\*width; may be negative
     - MUST/MAY
     - ``OfxImageCommon::OfxImageCommon``, always positive.
     - OK
   * - 17
     - `ofxImageEffect.h:1142-1165 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1142-L1165>`__ kOfxImageEffectPropRenderScale on images
     - MUST
     - ``OfxImageCommon::OfxImageCommon``; HS ofxhClip.cpp ``imageBaseStuffs``.
     - OK
   * - 18
     - `ofxImageClip.rst:41-49 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxImageClip.rst?plain=1#L41-L49>`__ bottom-to-top, packed pixels; ofxPixels.h structs
     - MUST
     - Natron's Image layout is bottom-up and packed.
     - OK
   * - 19
     - `ofxImageClip.rst:120-122 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxImageClip.rst?plain=1#L120-L122>`__ PAR, FPS, fielding, components and depth "cannot change from frame to frame"
     - MUST
     - Per-node metadata.
     - OK
   * - 20
     - `ofxImageClip.rst:155-161 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxImageClip.rst?plain=1#L155-L161>`__ images may be fetched in Render, and in InstanceChanged/EndInstanceChanged with UserEdited
     - MAY
     - Supported. OfxClipInstance.cpp ``OfxClipInstance::getInputImageInternal`` falls back to the RoD outside render; analysis is supported.
     - OK
   * - 21
     - `ofxImageClip.rst:163-176 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxImageClip.rst?plain=1#L163-L176>`__ temporal access: a plug-in must flag it; the host flags support
     - MUST
     - Host = 1. Natron does not police plug-ins that fetch other times without flagging it (not required).
     - OK

5. Actions
----------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron + HostSupport
     - verdict
   * - 5.1
     - `ofxImageEffect.h:100-148 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L100-L148>`__ GetRegionOfDefinition: inArgs Time, RenderScale, ThumbnailRender (opt.); outArgs "initially set by the host to the default RoD"; ReplyDefault → default RoD per context
     - MUST
     - HS ofxhImageEffect.cpp ``Instance::getRegionOfDefinitionAction`` pre-fills the outArgs with ``Instance::calcDefaultRegionOfDefinition``. That function covers every context, including General ("non optional + connected Source") and Retimer (floor/ceil of SourceTime). N OfxEffectInstance.cpp ``OfxEffectInstance::getRegionOfDefinition`` calls it, with the RS probe.
     - OK
   * - 5.2
     - `ofxImageEffect.h:108-109 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L108-L109>`__ constant-size hosts need not call it
     - MAY
     - Natron calls it.
     - OK
   * - 5.3
     - `ofxProcessingArch.rst:67-71 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxProcessingArch.rst?plain=1#L67-L71>`__ "Hosts need to clip [infinite] RoDs to an appropriate rectangle, typically the project extent"
     - MUST
     - ``ifInfiniteclipRectToProjectDefault`` (OfxEffectInstance.cpp ``OfxEffectInstance::getRegionsOfInterest``) for RoIs, and the heuristic ``EffectInstance::ifInfiniteApplyHeuristic`` (EffectInstance.cpp, from ``getRegionOfDefinition_public`` and ``retrieveGetImageDataUponFailure``).
     - OK
   * - 5.4
     - `ofxImageEffect.h:151-186 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L151-L186>`__ GetRegionsOfInterest: "The host must initialize all the RoIs in the outArgs ... to [the inArgs RoI]"
     - MUST
     - HS ofxhImageEffect.cpp ``Instance::getRegionOfInterestAction`` does that, except for plug-ins or clips without tile support, where the default is the input clip's RoD (deliberate, comment there). N OfxEffectInstance.cpp ``OfxEffectInstance::getRegionsOfInterest`` uses the results and skips empty RoIs.
     - PARTIAL (deliberate, won't fix)
   * - 5.5
     - `ofxRendering.rst:39-51 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxRendering.rst?plain=1#L39-L51>`__ order RoD → clip → RoI → clip → render inputs → render
     - SHOULD
     - Natron renderRoI follows it. HS does not clamp the RoI to the input RoD (``Instance::getRegionOfInterestAction``); Natron clamps when it renders the inputs.
     - OK
   * - 5.6
     - `ofxImageEffect.h:223-284 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L223-L284>`__ GetFramesNeeded: "need only ever be called if ... TemporalClipAccess"; every range initialised to time..time; ranges in pairs
     - MUST
     - HS ``Instance::getFrameNeededAction`` calls it only when ``temporalAccess()``, initialises each input to (t,t), and fails on an odd dimension. N OfxEffectInstance.cpp ``OfxEffectInstance::getFramesNeeded``.
     - OK
   * - 5.7
     - `ofxImageEffect.h:189-220 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L189-L220>`__ GetTimeDomain: "Only effects instantiated in the General Context can have this called on them"; default "the union of all the frame ranges of the non optional input clips", infinite if none
     - MUST/DEFAULT
     - N ``OfxEffectInstance::getFrameRange()`` also calls it in the Generator context, and in the extension contexts Reader and Writer, for the frame range to generate, read or write. In the General context, the default is the union of the frame ranges of the connected non-optional inputs (an infinite one makes it infinite), and infinite when no non-optional input is connected. In the other contexts, where "the host is in strict control over the temporal duration of the effect", it is the union of all the connected inputs, optional ones included (test ``OfxFrameRange.DefaultTimeDomainOfTheContext``). An action that fails (kOfxStatFailed or kOfxStatErrMemory, `ofxImageEffect.h:214-215 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L214-L215>`__, or an outArgs range that HostSupport refuses, a NaN for instance) gives the same default (test ``OfxFrameRange.FailedTimeDomainGivesTheDefault``).
     - WRONG (Generator call) / OK (default)

       **Deliberate, won't fix** (Generator call).
   * - 5.8
     - `ofxImageEffect.h:286-345 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L286-L345>`__ GetClipPreferences
     - —
     - See section 3.
     - —
   * - 5.9
     - `ofxImageEffect.h:347-394 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L347-L394>`__ IsIdentity: inArgs Time, FieldToRender, RenderWindow (pixels), RenderScale, ThumbnailRender (opt.); outArgs Name default "", Time default = inArgs time; OK → use that clip/time instead of rendering
     - MUST
     - HS ``Instance::isIdentityAction`` (outArgs time pre-set). N OfxEffectInstance.cpp ``OfxEffectInstance::isIdentity`` maps the clip to an input, with "Output" → -2 (time shift), and ignores unknown clip names.
     - OK
   * - 5.10
     - `ofxImageEffect.h:397-437 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L397-L437>`__ Render: inArgs Time, FieldToRender, RenderWindow, RenderScale, SequentialRenderStatus, InteractiveRenderStatus, RenderQualityDraft, NoSpatialAwareness, ThumbnailRender (opt.); pre: BeginSequenceRender called; post: EndSequenceRender called; must not return ReplyDefault
     - MUST
     - HS ``Instance::renderAction`` sets all of them. N OfxEffectInstance.cpp ``OfxEffectInstance::render`` treats anything but OK as a failure, except kOfxStatUnlicensed (after 1.5.1, see the NEXT items below). Begin/End bracket every renderRoI (EffectInstanceRenderRoI.cpp ``EffectInstance::renderRoIInternal``), or the whole sequence for sequential writers (OutputSchedulerThread.cpp ``OutputSchedulerThread::startRender`` and ``OutputSchedulerThread::stopRender``). In both, every successful BeginSequenceRender is followed by an EndSequenceRender, also when the render is aborted or fails before any Render ("kOfxImageEffectActionEndSequenceRender action will be called on the instance", Begin's \\post, `ofxImageEffect.h:465-466 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L465-L466>`__), and a failed BeginSequenceRender is followed by no Render and no EndSequenceRender ("kOfxImageEffectActionRender action was called at least once on the instance", End's \\pre, `ofxImageEffect.h:503-504 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L503-L504>`__; test ``OfxSequenceRenderArgs.NoEndAfterFailedBegin``).
     - OK (values: see 5.12-5.15)
   * - 5.11
     - `ofxImageEffect.h:440-517 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L440-L517>`__ Begin/EndSequenceRender inArgs: FrameRange, FrameStep, IsInteractive, RenderScale, SequentialRenderStatus, InteractiveRenderStatus, ThumbnailRender (opt.); Begin also NoSpatialAwareness (`ofxImageEffect.h:1184 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1184>`__)
     - MUST
     - HS ``Instance::beginRenderAction()`` and ``Instance::endRenderAction()`` set all of them. End has kOfxImageEffectPropThumbnailRender, which `ofxImageEffect.h:495 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L495>`__ lists as optional there, with the value of ``isThumbnailRender()`` ("true" in the render of a node preview, see 5.19).
     - OK
   * - 5.12
     - `ofxImageEffect.h:451 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L451>`__ and `ofxImageEffect.h:490 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L490>`__ kOfxImageEffectPropFrameStep "generally ... 1 ... or 0.5"; `ofxImageEffect.h:1082-1090 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1082-L1090>`__ "can be any positive value"
     - MUST
     - The per-render Begin and End pass a frame step of 1 (Engine/EffectInstanceRenderRoI.cpp ``EffectInstance::renderRoIInternal``). The scheduler's Begin and End for sequential writers pass the same frame step (Engine/OutputSchedulerThread.cpp ``OutputSchedulerThread::startRender`` and ``OutputSchedulerThread::stopRender``).
     - OK
   * - 5.13
     - `ofxImageEffect.h:452 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L452>`__ and `ofxImageEffect.h:491 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L491>`__ kOfxPropIsInteractive "is this a single frame render due to user interaction in a GUI, or a proper full sequence render"
     - MUST
     - A render is interactive if it runs in the GUI and is not a render on disk (whose tree root is a writer or a DiskCache; a group's Output node, the root of its preview render, is a GUI render): Engine/EffectInstanceRenderRoI.cpp ``EffectInstance::renderRoIInternal``, with the same value in Begin and End. The scheduler's Begin and End (renders on disk) pass 0 (Engine/OutputSchedulerThread.cpp ``OutputSchedulerThread::startRender`` and ``OutputSchedulerThread::stopRender``).
     - OK
   * - 5.14
     - `ofxImageEffect.h:770-783 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L770-L783>`__ InteractiveRenderStatus "1 - the instance is being rendered because a user is modifying parameters"
     - MUST
     - Per frame: from ParallelRenderArgs. The scheduler's Begin and End for sequential writers (renders on disk) pass 0 (Engine/OutputSchedulerThread.cpp ``OutputSchedulerThread::startRender`` and ``OutputSchedulerThread::stopRender``).
     - OK
   * - 5.15
     - `ofxImageEffect.h:737-750 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L737-L750>`__ SequentialRenderStatus "1 - the host is currently rendering in a way so that it guarantees sequential rendering"; `ofxRendering.rst:177-179 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxRendering.rst?plain=1#L177-L179>`__
     - MUST
     - ``EffectInstance::renderRoI`` (EffectInstanceRenderRoI.cpp) passes 1 only in a disk render that is in frame order (a ``FrameOrderRender``, see 5.16: one render thread, frames in order), and to the Writer at the root of a disk render. Otherwise, during playback and in ordinary disk renders, the nodes upstream get 0. The exception: the Writer of an ordinary disk render gets 1 while its frames are rendered by several threads, out of order (FFA scheduling, ``DefaultScheduler::getSchedulingPolicy()``). Natron keeps it because a sequential Writer such as WriteFFmpeg writes a movie only with the status 1, and puts the frames in order itself (its render waits for the earlier frames; it gets copies of its source images, OfxClipInstance.cpp ``OfxClipInstance::getInputImageInternal``).
     - PARTIAL: the Writer of a disk render gets 1 while its frames may be rendered in parallel
   * - 5.16
     - `ofxRendering.rst:153-166 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxRendering.rst?plain=1#L153-L166>`__ plug-in value 1: "the host must render an instance on a single computer over it's entire frame range, from first to last"; `ofxRendering.rst:186-194 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxRendering.rst?plain=1#L186-L194>`__ "If eventually rendering the sequence, the host *must* ignore all frames rendered out of order and not cache them for use in the final result"
     - MUST
     - When a node upstream of the output of a disk render has SequentialRender=1 (disabled nodes excluded), ``DefaultScheduler::createFrameOrderRender()`` marks it and every node downstream of it, and the render uses one render thread, which takes the frames in order (``OutputSchedulerThread::adjustNumberOfThreads()``); tiles of a frame may still render in parallel. During that render, the marked nodes use only the cached images that this render rendered (``FrameOrderRender::isClaimed()``, EffectInstanceRenderRoI.cpp ``EffectInstance::renderRoI``), so frames rendered before, out of order, are rendered again. A sequential node's frames are cached even when the node would not cache, so that a temporal node downstream fetches them again instead of rendering them out of order (unless the cache evicts them first). The Writer itself is not rendered in frame order: its frames are rendered by several threads, out of order, and a sequential Writer such as WriteFFmpeg must order them itself (5.15). Playback and viewer renders are not ordered; the spec only requires it for the final render.
     - PARTIAL: honoured for the nodes upstream of the Writer, not for a sequential Writer itself
   * - 5.17
     - `ofxImageEffect.h:1167-1179 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1167-L1179>`__ RenderQualityDraft in render calls
     - MAY
     - Passed in Begin, Render and End (HS ``Instance::beginRenderAction``, ``Instance::renderAction`` and ``Instance::endRenderAction``; N ``frameArgs->draftMode``).
     - OK
   * - 5.18
     - `ofxImageEffect.h:1181-1195 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1181-L1195>`__ NoSpatialAwareness in Begin/Render, "true" only for plug-ins that declared it
     - MAY
     - HS ``Instance::setNoSpatialAwarenessArg``, called by ``Instance::beginRenderAction`` and ``Instance::renderAction``. ``isNoSpatialAwarenessRender()`` is always false: Natron never does such renders.
     - OK
   * - 5.19
     - `ofxImageEffect.h:1197-1222 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1197-L1222>`__ ThumbnailRender, optional, in RoD/RoI/FramesNeeded/ClipPrefs/IsIdentity/Begin/Render/End
     - MAY
     - HS adds it to RoD, RoI, FramesNeeded, IsIdentity, Begin, Render and End (``setThumbnailRenderArg()``), with the value of ``Instance::isThumbnailRender()``, which Natron overrides (``OfxImageEffectInstance::isThumbnailRender()``): "true" in the render of a node preview, for the previewed OpenFX effect only (``Node::makePreviewImage()`` sets ``ParallelRenderArgs::isThumbnailRender`` on the root of its render before its first action, so that the preview is sized by the RoD of the thumbnail render; the tile threads of that render share these render args); the nodes upstream render the ordinary images of its inputs. In a thumbnail render, the RoD, IsIdentity and FramesNeeded of the effect don't use the actions cache, and its images are cached under their own key (``ImageKey::_thumbnail``), so that the answers of the plug-in in one kind of render are never used by the other. Not in GetClipPreferences: Natron computes the clip preferences of a node once for all its renders, with NULL inArgs (``OfxImageEffectInstance::getClipPreferences_safe()``), and the 1.5.1 header lists the property in the outArgs of that action. Tests ``OfxThumbnailRender.*``.
     - OK
   * - 5.20
     - `ofxImageEffect.h:1142-1165 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1142-L1165>`__ RenderScale in Render, Begin, End, IsIdentity, RoD, RoI (and InstanceChanged and interacts, on the other pages)
     - MUST
     - Present in all image-effect actions. Render-scale support is probed with RS 0.5 in RoD (OfxEffectInstance.cpp ``OfxEffectInstance::getRegionOfDefinition``). A plug-in without RS support is rendered at 1 and downscaled.
     - OK
   * - 5.21
     - `ofxProcessingArch.rst:196-210 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxProcessingArch.rst?plain=1#L196-L210>`__ a plug-in without tiles/multi-res: the host "can either choose to refuse to load a plugin, or, preferentially, pad images"; `ofxImageEffect.h:853 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L853>`__ "If a clip or plugin does not support tiled images, then the host should supply full RoD images"
     - SHOULD
     - Tiles: an output without tile support is rendered at full RoD (asserted, OfxEffectInstance.cpp ``OfxEffectInstance::render``). Inputs: the default RoI is the input RoD (5.4), but a plug-in RoI overrides it, so a non-tiled input clip can get less than its RoD. The input-clip flag only feeds the default. Multi-res: Natron refuses the connection (NodeInputs.cpp ``Node::canConnectInput``, ``checkCanConnectNoMultiRes``) instead of padding.
     - PARTIAL

       **Deliberate, won't fix.**

6. Render thread safety and SMP (`ofxImageEffect.h:619-647 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L619-L647>`__, `ofxRendering.rst:72-124 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxRendering.rst?plain=1#L72-L124>`__, ofxThreadSafety.rst)
-------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

Mapping: N OfxEffectInstance.cpp ``OfxEffectInstance::renderThreadSafety`` maps the property to ``eRenderSafetyUnsafe / InstanceSafe / FullySafe / FullySafeFrame``. FullySafeFrame means FullySafe plus HostFrameThreading. The value is cached per node (NodeMain.cpp ``Node::load``, Node.cpp ``Node::refreshDynamicProperties``) and captured per render (ParallelRenderArgs.cpp ``ParallelRenderArgsSetter::ParallelRenderArgsSetter``). Enforcement: EffectInstanceRenderRoI.cpp ``EffectInstance::renderRoI``.

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron
     - verdict
   * - 6.1
     - Unsafe: "only a single 'render' call can be made at any time among all instances"
     - MUST
     - ``EffectInstance::renderRoI`` takes the node's render lock, then the plug-in's lock (``Plugin::getPluginLock()``, shared by all the instances of an Unsafe plug-in), and renders on the main instance (no render clones). The plug-in's code never runs on two threads at once. The plug-in lock is released while a render action waits in ``clipGetImage`` for an upstream render, then taken again (the comment of ``RenderLock`` in EffectInstanceRenderRoI.cpp): holding it could deadlock, since Unsafe plug-ins anywhere in the graph share it. A render of another instance may then run, so the render calls of two instances overlap in time, although their code never runs at the same time and each instance still renders once at a time, under its node lock. This holds for the CPU, OpenCL, Metal and CUDA render actions. For an OpenGL render, and upstream of one, the lock is not released. Unticking the plug-in's multithreading checkbox in Preferences keeps Unsafe: ``Node::applyMultiThreadingPreference()`` (Node.cpp, used by ``Node::getCurrentRenderThreadSafety()``) only lowers FullySafe and FullySafeFrame to InstanceSafe (test ``RenderThreadSafety.MultiThreadingDisabled``). The checkbox starts from ``isMultiThreadingEnabled()`` (``PreferencesPanel::createPluginsView()``).
     - PARTIAL (deliberate): two render calls may overlap while one waits in clipGetImage; the plug-in's code never runs on two threads at once
   * - 6.2
     - InstanceSafe: "any instance can have a single 'render' call at any one time"
     - MUST
     - Honoured. Renders run on a render clone (``getOrCreateRenderInstance``, in ``EffectInstance::renderRoI``), under a per-node mutex, so at most one render per node. Note: clones are extra OFX instances (OfxEffectInstance.cpp ``OfxEffectInstance::createRenderClone``). They share the parameter and clip objects with the main instance and get CreateInstance, but never InstanceChanged or SyncPrivateData. Plug-ins that keep private state updated in instanceChanged may render stale state on a clone. Natron makes no clones of single-instance plug-ins (2.1).
     - OK (with caveat)
   * - 6.3
     - FullySafe: "any instance of a plugin can have multiple renders running simultaneously"
     - MAY
     - No lock (``EffectInstance::renderRoI``).
     - OK
   * - 6.4
     - HostFrameThreading=1 (FullySafe): "the host will attempt to multithread an effect instance by calling it's render function simultaneously ... different renderWindow ... same frame"; 0: "the host only ever calls the render function once per frame"
     - MAY/MUST
     - FullySafeFrame splits the window into tiles when tiles are supported and threads are free (EffectInstanceRenderRoI.cpp ``EffectInstance::renderRoI`` and ``EffectInstance::renderRoIInternal``). With HostFrameThreading=0, Natron does not split a frame across threads, which is what the header defines ("0 - which means that the plugin will perform any per frame SMP threading"). It may still call render several times per frame, one after the other, each with a partial window (the identity split ``optimizeRectsToRender``, EffectInstanceRenderRoI.cpp, during paint strokes, the tiles missing from the cache, separate viewer requests), which a plug-in that supports tiles accepts (see :ref:`ofx-host-conformance-ambiguities`).
     - OK (by decision)
   * - 6.5
     - `ofxThreadSafety.rst:27-35 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxThreadSafety.rst?plain=1#L27-L35>`__ the only actions on render threads are Begin/Render/End, IsIdentity, FramesNeeded, RoD and RoI
     - MUST
     - GetClipPreferences is main-thread only (asserted, OfxEffectInstance.cpp ``OfxEffectInstance::getPreferredMetadata``). The render path calls only the listed actions.
     - OK
   * - 6.6
     - `ofxThreadSafety.rst:41-57 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxThreadSafety.rst?plain=1#L41-L57>`__ host locking of API calls: fine-grained, readers do not block readers
     - SHOULD
     - ``preferencesLock`` is a QRecursiveReadWriteLock (a QReadWriteLock in recursive mode), read-locked in render actions and write-locked only when clip prefs are pushed (OfxEffectInstance.cpp ``OfxEffectInstance::onMetadataRefreshed``).
     - OK
   * - 6.7
     - `ofxThreadSafety.rst:59-62 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxThreadSafety.rst?plain=1#L59-L62>`__ abort the render thread when the user changes a value
     - SHOULD
     - ``abortAnyEvaluation`` (EffectInstance.cpp); ``abort()`` → ``aborted()`` (OfxImageEffectInstance.cpp).
     - OK

7. OfxImageEffectSuiteV1 (`ofxImageEffect.h:1486-1749 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1486-L1749>`__)
---------------------------------------------------------------------------------------------------------------------------------------------------------------------------

HS ofxhImageEffect.cpp: the suite functions, gathered in ``gImageEffectSuite``. Natron overrides ``getImage`` / ``getRegionOfDefinition`` (OfxClipInstance), ``abort`` and ``newMemoryInstance`` (OfxImageEffectInstance).

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - implementation
     - verdict
   * - 7.1
     - getPropertySet / getParamSet: OK or ErrBadHandle
     - MUST
     - Magic check plus dynamic_cast (``getPropertySet`` and ``getParamSet``).
     - OK
   * - 7.2
     - clipDefine: pre "inside the describe in context action"
     - MUST
     - Works on descriptors only; returns kOfxStatErrExists for a duplicate name (``clipDefine``).
     - OK
   * - 7.3
     - clipGetHandle: "Not a valid call in any of the describe actions"; the handle is valid for the instance's lifetime
     - MUST
     - HS ``clipGetHandle()`` (ofxhImageEffect.cpp) sets ``*clip`` (and ``*propertySet``) to NULL first, checks the magic number, then uses ``dynamic_cast<ImageEffect::Instance*>``: a descriptor handle from a describe action, an unknown clip name or a NULL argument give kOfxStatErrBadHandle, and so does any exception. The clip handle belongs to the instance and lives as long as it.
     - OK
   * - 7.4
     - clipGetImage: region NULL → "at least the Region of Interest ... clipped to the clip's RoD"; region set → clipped to the RoD, "returned image will be at least as big as this region"
     - MUST
     - ``OfxClipInstance::getInputImageInternal()`` passes the region to ``EffectInstance::getImage()``, where it replaces the RoI; with NULL, the RoI stored in TLS or the RoD is used (``EffectInstance::getImage()``, EffectInstance.cpp). Each call fetches its own image (comment at OfxClipInstance.cpp ``OfxClipInstance::getInputImageInternal``) and does not reuse the image of an earlier call in the same render, so a second call with a larger region gets an image that covers it (test ``OfxClipGetImage.LargerRegionAndSeparateHandles``).
     - OK
   * - 7.5
     - clipGetImage: "If clipGetImage is called twice with the same parameters, then two separate image handles will be returned, each of which must be release[d]"
     - MUST
     - Each call makes a new ``OfxImage``, so two identical calls return two handles, each released on its own: on the input clips, and on the output clip (``OfxClipInstance::getOutputImageInternal()``), whose handles of one render share the pixels of the output image. Tests ``OfxClipGetImage.LargerRegionAndSeparateHandles``.
     - OK
   * - 7.6
     - clipGetImage returns: Failed when the image does not exist (plug-in assumes black), ErrMemory on OOM, ErrBadHandle on a bad clip
     - MUST
     - A NULL image gives kOfxStatFailed, a bad clip kOfxStatErrBadHandle, and a ``std::bad_alloc`` kOfxStatErrMemory, with NULL outputs, in clipGetImage (HS/ofxhImageEffect.cpp), clipGetImagePlane, clipGetStereoscopicImage, clipGetRegionOfDefinition and imageMemoryLock. A NaN time, or a fetch region with a NaN coordinate, gives kOfxStatFailed with the NULL outputs too (HS/ofxhImageEffect.cpp ``hasNaN``), and clipGetRegionOfDefinition gives the empty rectangle on every failure.
     - OK
   * - 7.7
     - clipReleaseImage: OK / BadHandle
     - MUST
     - ``clipReleaseImage``.
     - OK
   * - 7.8
     - clipGetRegionOfDefinition: bounds in canonical coordinates; Failed if it cannot be determined
     - MUST
     - ``clipGetRegionOfDefinition``, with or without a view, gets the RoD and its status from ``getRegionOfDefinitionStatus()`` (HS). N OfxClipInstance.cpp ``OfxClipInstance::getRegionOfDefinitionStatus`` returns kOfxStatFailed and the empty rectangle when the upstream RoD failed (`ofxImageEffect.h:1647 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1647>`__ "the region could not be determined") or isn't valid, and kOfxStatOK with the empty rectangle for a disconnected input (test ``FailedRoDRender.FailedInputRoDIsAFailureForThePlugin``). The plug-in's action that asks then fails too.
     - OK
   * - 7.9
     - abort: returns 0/1
     - MUST
     - HS ``effectAbort`` → N ``aborted()``, 1 or 0. A handle that is not an image effect instance (NULL, a descriptor) and an exception give 1, so that the plug-in stops.
     - OK
   * - 7.10
     - imageMemoryAlloc: OK, or "kOfxStatErrMemory if there was not enough memory ..., memoryHandle is set to NULL"
     - MUST
     - N ``OfxImageEffectInstance::newMemoryInstance()`` (OfxImageEffectInstance.cpp), and ``OfxHost::newMemoryInstance()`` for a NULL instance handle: when the allocation fails, the object is deleted, the error goes to the error log (no dialog, as this usually runs on a render thread), and ``std::bad_alloc`` is thrown. HS ``imageMemoryAlloc()`` turns it into kOfxStatErrMemory with ``*memoryHandle`` set to NULL. A descriptor handle gives kOfxStatErrBadHandle (test ``OfxImageMemory.AllocFailure``).
     - OK
   * - 7.11
     - imageMemoryFree: frees even with outstanding locks
     - MUST
     - ``freeMem`` clears the data and resets the lock count (PluginMemory.cpp freeMem), and HS ``imageMemoryFree()`` deletes the object.
     - OK
   * - 7.12
     - imageMemoryLock: 16-byte aligned; locks nest; contents kept across relocks; ErrMemory → NULL
     - MUST
     - malloc (``RamBuffer``, CacheEntry.h) is 16-byte aligned on the supported 64-bit platforms. The lock count nests (PluginMemory.cpp lock). The buffer never moves. In HS ``imageMemoryLock()``, a ``std::bad_alloc`` gives kOfxStatErrMemory with ``*returnedPtr`` set to NULL; any other exception gives kOfxStatErrBadHandle. A lock that fails isn't counted (HS unlocks it), so the next imageMemoryUnlock unlocks a lock that succeeded.
     - OK
   * - 7.13
     - imageMemoryUnlock: unlocking an unlocked handle has no effect
     - MUST
     - PluginMemory.cpp unlock clamps at 0.
     - OK

8. Misc instance properties (`ofxImageEffect.h:1224-1280 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L1224-L1280>`__, ofxCoordSystem.rst)
--------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron
     - verdict
   * - 8.1
     - ProjectExtent (rooted at 0,0), ProjectSize, ProjectOffset, ProjectPixelAspectRatio, in canonical coordinates
     - MUST
     - OfxImageEffectInstance.cpp ``getProjectExtent``, ``getProjectSize``, ``getProjectOffset`` and ``getProjectPixelAspectRatio`` (all ``OfxImageEffectInstance::``), from the project format.
     - OK
   * - 8.2
     - EffectDuration
     - MUST
     - ``OfxImageEffectInstance::getEffectDuration``, lifetime or project range.
     - OK
   * - 8.3
     - `ofxImageEffect.h:587-594 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L587-L594>`__ kOfxImageEffectPropPluginHandle "The plugin handle passed to the initial 'describe' action"
     - DEFAULT
     - HS ofxhImageEffect.cpp ``Instance::Instance`` sets it to the ``OfxPlugin*`` struct, not to the descriptor handle passed to kOfxActionDescribe. The spec wording is ambiguous; this long-standing HS behaviour is Natron's reading (see :ref:`ofx-host-conformance-ambiguities`). The property is "plugin instance, (read only)" (`ofxImageEffect.h:590 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L590>`__), and HS declares it read-only for the plug-in (ofxhImageEffect.cpp ``effectInstanceStuff``); under Natron's ``ePluginReadOnlyWarn`` policy a plug-in write is accepted with a one-time warning (core R2).
     - OK (Natron's reading of an ambiguous text, see :ref:`ofx-host-conformance-ambiguities`)
   * - 8.4
     - `ofxCoordSystem.rst:282-285 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxCoordSystem.rst?plain=1#L282-L285>`__ a single temporal coordinate system
     - MUST
     - Natron has no per-node time offset.
     - OK

Verdict counts
--------------

.. list-table::
   :header-rows: 1
   :widths: 50 50
   :class: longtable

   * - verdict
     - count
   * - OK
     - 93
   * - PARTIAL
     - 13
   * - WRONG
     - 2
   * - MISSING
     - 0
   * - N/A
     - 2

Counted from the first word of each table row's verdict. Rows with mixed verdicts count once, by their first word: 5.7 counts as WRONG. Row 5.8 (see section 3) has no verdict. 111 rows in all, 110 of them with a verdict.

Problems (MISSING / WRONG / PARTIAL), by severity
-------------------------------------------------

Instances and thread safety (deliberate)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

1. **SingleInstance** (2.1, PARTIAL, deliberate). Natron refuses a second node of a single-instance plug-in and makes no :term:`render clone` of it (``OfxEffectInstance::createOfxImageEffectInstance`` refuses the node, ``OfxEffectInstance::createRenderClone`` makes no clone, ``OfxEffectInstance::suspendSingleInstance`` / ``resumeSingleInstance``). Two exceptions are kept on purpose: a project that already has several instances loads them all, with a warning, and moving nodes into or out of a group creates the copy before it deletes the original.

2. **Render calls of an Unsafe plug-in can overlap in time** (6.1, PARTIAL, deliberate). The plug-in lock of an Unsafe plug-in is released while a render (CPU, OpenCL, Metal or CUDA; not OpenGL) waits in clipGetImage for an upstream render, so two render calls of the plug-in can overlap in time, although its code never runs on two threads at once. Disabling multithreading for a plug-in in Preferences only lowers FullySafe and FullySafeFrame to InstanceSafe, so an Unsafe plug-in keeps its plug-in lock.

Wrong results
~~~~~~~~~~~~~

3. **A sequential Writer is not rendered in frame order** (5.15 and 5.16, PARTIAL). In a render on disk, the nodes upstream of the Writer that need sequential rendering (SequentialRender=1, read on the instance each time) and the nodes downstream of them render one frame at a time, in frame order, without the frames cached before, and they get SequentialRenderStatus=1. The Writer itself gets SequentialRenderStatus=1 in every render on disk, while its frames are rendered by several threads, out of order; a sequential Writer such as WriteFFmpeg puts its frames in order itself.

4. **PAR mismatch is resampled only through a Reformat that the user accepts** (3.8, PARTIAL). The Node Graph proposes a Reformat for a new input with another PAR, and Python raises ValueError unless the script uses ``Effect.connectInputWithReformat()``; project loads, PyPlugs and later upstream PAR changes keep the mismatch, which checkMetadata relabels with a warning. The target PAR is the other inputs', not the smallest of all inputs. Host-side resampling, which would cover those cases and use the smallest PAR, is deferred past 2.6 (see the row). **Frame-rate change is not mapped to the output frame range** (3.11 and 4.7, PARTIAL) although SetableFrameRate=1. SetableFrameRate stays 1, because the shipped readers, Deinterlace and NoOp rely on it (3.11): **Deliberate, won't fix.** Second check: ``EffectInstance::Implementation::checkMetadata()``, ``Node::canConnectInput()`` (NodeInputs.cpp) and ``OfxEffectInstance::getFrameRange()`` (no FPS term).

5. **Non-tiled input clips can get less than their RoD; no padding for non-multires plug-ins** (5.21 and 5.4, PARTIAL, deliberate per the comment in HS ``Instance::getRegionOfInterestAction()``). **Deliberate, won't fix.**

6. **Fielded clips are rendered as full frames** (4.10, PARTIAL). Natron keeps the field order of a clip, but renders and passes whole frames (FieldToRender and kOfxImagePropField None): no field extraction, no render at t and t+0.5.

Spec-only
~~~~~~~~~

7. **GetClipPreferences is called with mandatory clips disconnected** (3.2, WRONG, deliberate, commit 90d644baa). Second check: ``Node::refreshAllInputRelatedData()``. Neither ``areAllNonOptionalClipsConnected`` nor ``checkClipConnectionStatus`` has a caller in Natron. **Deliberate, won't fix.**

8. **GetTimeDomain is called in the Generator context** (5.7, WRONG), for the frame range to generate (comment in ``OfxEffectInstance::getFrameRange()``). **Deliberate, won't fix.**

9. **The FPS is not zeroed for continuous clips** (4.8, PARTIAL). **Deliberate, won't fix.**

10. **The default output premultiplication differs from the spec default** (3.12, PARTIAL). It is shared with HS and is deliberate, won't fix.

11. **A non-optional clip can read as disconnected during a render** (4.11, PARTIAL): the output clip of a node with nothing downstream, and a mask input whose mask checkbox is off.

NEXT items met: HostSupport descriptor inheritance of SupportsTiles (an upstream HostSupport bug), which is correct in this HostSupport (2.8). kOfxImageEffectPluginPropObsolete: plug-ins that set it are loaded but not offered for new nodes; Natron does not read the Natron extension kNatronOfxImageEffectPropDeprecated. kOfxImageEffectPropBehaviourWhenUnlicensed and kOfxStatUnlicensed (upstream `main <https://github.com/AcademySoftwareFoundation/openfx/blob/f18597cd5d417f1fc0bc9ded24d9c2e1a066291b/include/ofxImageEffect.h#L1743-L1781>`__, after 1.5.1): Natron passes kOfxUnlicensedContinue in the inArgs of BeginSequenceRender and Render (``OfxImageEffectInstance::getBehaviourWhenUnlicensed()``), or kOfxUnlicensedFail when Preferences > Rendering > "Unlicensed plug-ins" is "Fail the render" (the preference as read when the render of each frame starts, ``ParallelRenderArgs::unlicensedRenderContinued``, or for the BeginSequenceRender of a sequential render, when that action is called; the same value for the property and for reading the status, so that a change applies from the next frame; the plug-in "should return kOfxStatUnlicensed and may do this without any rendering, because it knows the host will fail the render": the render fails with "The plug-in ... is not licensed.", and nothing warns at its end). With the default, an unlicensed plug-in "should render an image (typically watermarked or a placeholder) and return kOfxStatUnlicensed, which allows the host to (for example) warn the user, or fail an offline render". Natron uses that image, and a render on disk (a Write or DiskCache node, from the GUI, Python or NatronRenderer) of a graph where a node that is not disabled returned kOfxStatUnlicensed warns once, at its end, that the frames may be degraded or watermarked, naming the nodes (``DefaultScheduler::warnIfUnlicensedPluginsRendered()``, ``Node::hasRenderedUnlicensed()``): in the error log (on stderr in background mode, and so in the process log of a render in a separate process), and in the GUI also as the persistent warning of the output node, unless the render left another message there (the error of a failure), until the next render of the node starts (``DefaultScheduler::aboutToStartRender()`` removes it, so that the encoder can post its own errors). The walk follows every input, including those a Switch does not select, and the decoders and encoders of Read and Write nodes. A node keeps the warning while its images may be in the caches: until every cache is cleared (Clear All Caches, which resets every node of the project, the decoders and encoders of Read and Write nodes included); removing only the node's images doesn't reset it, since the images downstream may keep the watermark, and images of a DiskCache node restored in a later session don't warn. The spec gives no way to know that a plug-in is unlicensed before it renders. kOfxStatUnlicensed from CreateInstance fails the node with the message "The plug-in ... is not licensed." (tests ``OfxActionStatus.BehaviourWhenUnlicensedIsContinue``, ``UnlicensedRenderContinues``, ``UnlicensedWriteRenderWarns``, ``UnlicensedFailFailsTheRender`` and ``UnlicensedMessage``, and ``gui.unlicensed_write_warning``).
