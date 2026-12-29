.. _ofx-host-conformance-core:

OFX host conformance: core API
==============================

This page is part of the :ref:`OpenFX 1.5.1 host conformance <ofx-host-conformance>` chapter.
It covers the actions, properties and suites that every OFX API shares.

**Spec scope.** The headers ``ofxCore.h``, ``ofxProperty.h``, ``ofxMemory.h``,
``ofxMultiThread.h``, ``ofxMessage.h``, ``ofxProgress.h``, ``ofxTimeLine.h`` and
``ofxDialog.h``; the Reference pages ``ofxCoreAPI.rst``, ``ofxHostStruct.rst``,
``ofxLoadingSequence.rst``, ``ofxPluginStruct.rst``, ``ofxStatusCodes.rst``,
``ofxStructure.rst``, ``ofxThreadSafety.rst``, ``ofxImageEffectActions.rst``, the host
section of ``ofxPropertiesByObject.rst`` and the suite reference pages; and the Guide page
``ofxExample1_Basics.rst``.

**Code references.** ``HS/...`` is ``libs/OpenFX/HostSupport/src/...``. Other paths are in the
Natron tree.

Verdicts: **OK**; **MISSING** (not implemented); **WRONG** (implemented, but contradicts the spec); **PARTIAL** (partly implemented, or only in some cases); **N/A** (does not apply to Natron); **NEXT** (seen, but out of scope of these pages). The level column gives the strength of the spec statement (MUST, SHOULD, MAY) or DEFAULT for a default value. Spec references link to the upstream ``OFX_Release_1.5.1`` tag. Code references give a path and the function, method or variable they point to, without line numbers; the note on the :ref:`chapter page <ofx-host-conformance>` says which code the page describes. Items marked **deliberate, won't fix** are known deviations that Natron keeps on purpose.

1. ofxCore.h: OfxHost, OfxPlugin, entry points, loading sequence
----------------------------------------------------------------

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
     - `ofxCore.h:568-577 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L568-L577>`__ ``OfxSetHost``: "First thing host should call… host must check if the plugin implemented it"; ofxLoadingSequence.rst step 2 "(if implemented by plugin and host)"
     - MAY (optional for the host; if the host does it, it must call it first and treat kOfxStatFailed as "skip silently")
     - ``PluginBinary::loadPluginInfo`` (HS/ofxhPluginCache.cpp) looks up ``OfxSetHost`` and, if the binary exports it, calls it before ``OfxGetNumberOfPlugins``; kOfxStatFailed skips the binary silently (no plug-ins, binary unloaded). A later load of the binary calls it again first, once per load (HS/ofxhPluginCache.cpp ``PluginHandle::PluginHandle``; ``OfxHost::getPluginContextAndDescribe``, Engine/OfxHost.cpp). Test ``OfxHostProperties.OfxSetHostOncePerBinary``.
     - OK
   * - C2
     - ofxLoadingSequence.rst 3-4.1: call OfxGetNumberOfPlugins, then OfxGetPlugin(i)
     - MUST
     - HS/ofxhPluginCache.cpp ``PluginBinary::loadPluginInfo``. A negative count is clamped to 0; NULL or incomplete structs are skipped.
     - OK
   * - C3
     - ofxLoadingSequence.rst 4.2-4.3, ofxPluginStruct.rst "If a host does not support the given plug-in type, or … version it should simply ignore that plug-in"
     - SHOULD
     - ``findApiHandler(pluginApi, apiVersion)`` (HS/ofxhPluginCache.cpp ``PluginBinary::loadPluginInfo``). Only ``OfxImageEffectPluginAPI`` v1 is accepted (HS/ofxhImageEffectAPI.cpp ``PluginCache::PluginCache``).
     - OK
   * - C4
     - ofxLoadingSequence.rst 4.5, `ofxCore.h:118-137 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L118-L137>`__ ``setHost``: "The very first function called… \\pre nothing else has been called"
     - MUST
     - Called lazily in the ``PluginHandle`` ctor (HS/ofxhPluginCache.cpp), which ``ImageEffectPlugin::getPluginHandle`` (HS/ofxhImageEffectAPI.cpp) creates right before Load. The Guide allows this ("If the host decides it wants to use one of the plugins… call setHost"). Load and Describe are sent once per load of the binary, and Natron keeps the scanned plug-ins loaded (``OfxHost::keepPluginsLoadedAfterScan()``, Engine/OfxHost.h), so setHost, Load and Describe are not sent again before Unload (see C9). For a binary known from the plug-in cache, its first use loads it, and setHost comes before Load there too (``OfxHost::getPluginContextAndDescribe``, Engine/OfxHost.cpp).
     - OK
   * - C5
     - `ofxCore.h:56-59 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L56-L59>`__ fetchSuite: same pointer on repeated calls; "recommended… same host and suite pointers to all plugins in the same shared lib"
     - MUST / SHOULD
     - The suites are static structs. A single ``OfxHost`` gives the same ``&_host`` to every plug-in (HS/ofxhHost.cpp ``Host::Host`` and ``Host::getHandle``).
     - OK
   * - C6
     - `ofxCore.h:60-63 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L60-L63>`__, ofxCoreAPI.rst "If the host does not implement a requested suite, or version… return NULL"
     - SHOULD
     - Engine/OfxHost.cpp ``OfxHost::fetchSuite`` → HS/ofxhImageEffect.cpp ``ImageEffect::Host::fetchSuite`` → HS/ofxhHost.cpp ``Host::fetchSuite``, which return NULL.
     - OK
   * - C7
     - ofxHostStruct.rst "host… a property set handle that holds a set of properties which describe the host" (read only, see §8)
     - MUST
     - The host property set exists. Its base properties are declared read-only for plug-ins, but Natron's ``ePluginReadOnlyWarn`` policy lets a plug-in write them, with a one-time warning (see H1 and R2).
     - PARTIAL (deliberate, see H1)
   * - C8
     - ofxPluginStruct.rst plug-in versioning: new instances use the greatest major.minor; loading a setup uses the same major with the greatest minor
     - SHOULD
     - ``confirmPlugin`` keeps one plug-in per (id, major) with the highest minor (HS/ofxhImageEffectAPI.cpp). New nodes use the highest version; projects use the same major, else the closest higher major (Engine/AppManager.cpp ``AppManager::choosePluginVersion`` and ``AppManager::findBestPluginVersion``, called by ``AppManager::getPluginBinary``; "highest" is the highest version that is offered for new nodes).
     - OK
   * - C9
     - `ofxCore.h:174 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L174>`__ kOfxActionLoad \\post "This action will not be called again while the binary containing the plug-in remains loaded"; `ofxCore.h:251 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L251>`__ Unload \\post "No other actions will be called"; `ofxCore.h:212 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L212>`__ Describe "will not be called again, unless it fails"
     - MUST (header). The Guide (`ofxExample1_Basics.rst:446 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Guide/ofxExample1_Basics.rst?plain=1#L446>`__, 779-783) instead allows Load again after Unload "even if it doesn't dynamically unload the binary".
     - ``ImageEffectPlugin::getPluginHandle`` (HS/ofxhImageEffectAPI.cpp) sends setHost → Load → Describe once per load of the binary: its handle keeps the binary loaded until ``ImageEffectPlugin::unload`` (HS/ofxhImageEffectAPI.cpp) sends Unload. When the cache is dirty (first run, or the binary changed), the scan sends Load → Describe (``PluginCache::loadFromPlugin``, HS/ofxhImageEffectAPI.cpp), and Natron keeps the plug-in loaded after it (``OfxHost::keepPluginsLoadedAfterScan()``, Engine/OfxHost.h): the first instance sends no second Load or Describe, and Unload is sent when the plug-in is deleted, at exit (C18). After a failed Load or Describe, they are not sent again while the binary stays loaded.
     - OK
   * - C10
     - `ofxCore.h:179-183 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L179-L183>`__ Load kOfxStatFailed: "no further actions… Do not create an entry in the host's UI"
     - MUST / SHOULD
     - On failure, no further actions are sent (HS/ofxhImageEffectAPI.cpp ``ImageEffectPlugin::getPluginHandle``). Describe never runs, so there are no contexts and the plug-in is not registered (Engine/OfxHost.cpp ``OfxHost::loadOFXPlugins``).
     - OK
   * - C11
     - `ofxCore.h:183 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L183>`__ the plug-in may return 0 from OfxGetNumberOfPlugins, or kOfxStatFailed from OfxSetHost
     - MUST (host tolerates it)
     - 0 is handled. kOfxStatFailed from OfxSetHost skips the binary silently (C1).
     - OK
   * - C12
     - `ofxCore.h:157-160 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L157-L160>`__ Load: handle, inArgs and outArgs "should be set to NULL"; same for Unload (`ofxCore.h:241-242 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L241-L242>`__)
     - MUST
     - ``mainEntry(kOfxActionLoad, 0, 0, 0)`` and Unload likewise (HS/ofxhImageEffectAPI.cpp ``ImageEffectPlugin::getPluginHandle`` and ``ImageEffectPlugin::unload``).
     - OK
   * - C13
     - `ofxCore.h:203-205 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L203-L205>`__ Describe: inArgs and outArgs NULL; handle is the descriptor
     - MUST
     - HS/ofxhImageEffectAPI.cpp ``ImageEffectPlugin::getPluginHandle``.
     - OK
   * - C14
     - `ofxCore.h:212-216 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L212-L216>`__ Describe \\post: the descriptor handle is valid until the end of Unload
     - MUST
     - ``_baseDescriptor`` is deleted after ``unload()`` (HS/ofxhImageEffectAPI.cpp ``ImageEffectPlugin::~ImageEffectPlugin``).
     - OK
   * - C15
     - `ofxCore.h:226 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L226>`__ Describe kOfxStatErrMissingHostFeature: "the plugin will be unloaded and ignored"
     - MUST
     - Unload is sent and the handle dropped (HS/ofxhImageEffectAPI.cpp ``ImageEffectPlugin::getPluginHandle``). The plug-in is not registered (no contexts).
     - OK
   * - C16
     - `ofxCore.h:228 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L228>`__ Describe kOfxStatErrMemory: "may be called again after a memory purge"
     - MAY
     - Not retried.
     - OK (MAY)
   * - C17
     - `ofxCore.h:219-222 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L219-L222>`__ DescribeInContext "will be called once for each context that the host and plug-in mutually support. If a plug-in does not report to support any context supported by host, host should not enable the plug-in."
     - MUST / SHOULD
     - ``OfxHost::getSupportedContexts`` (Engine/OfxHost.cpp) keeps the plug-in's contexts that Natron supports, by order of preference: Reader, Writer, Tracker (a Natron extension), General, Filter, Paint, Generator, Transition. Of these, Natron advertises Generator, Filter, General and Transition in ``kOfxImageEffectPropSupportedContexts`` (Engine/OfxHost.cpp ``OfxHost::setProperties``); Reader and Writer are not advertised (because of Furnace), nor are Tracker and Paint. Retimer is not supported. A plug-in with none of them is not loaded, with a line in the error log (``OfxHost::loadOFXPlugins``, Engine/OfxHost.cpp). DescribeInContext is called lazily when a node is created (``OfxHost::getPluginContextAndDescribe``, Engine/OfxHost.cpp): the supported contexts are described in that order until one succeeds, so a context that returns kOfxStatErrMissingHostFeature is skipped. Contexts after the first that succeeds are never described. Tests ``OfxContexts.*``.
     - PARTIAL (DescribeInContext is not called for each mutually supported context, only until one succeeds)
   * - C18
     - `ofxCore.h:245-249 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L245-L249>`__ Unload \\pre "all instances of a plugin have been destroyed"
     - MUST
     - Unload runs in ``~ImageEffectPlugin`` → ``~PluginBinary`` → ``clearPluginCache`` (Engine/OfxHost.cpp ``OfxHost::unloadPlugins``, called by ``OfxHost::~OfxHost``, or earlier by ``AppManager::cleanUpAtPythonExit`` when a Python script exits), from ``~AppManagerPrivate``, after ``~AppManager`` has quit every AppInstance (Engine/AppManager.cpp ``AppManager::~AppManager``).
     - OK
   * - C19
     - `ofxCore.h:256 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L256>`__ Unload kOfxStatErrFatal "the program will be forced to quit"
     - (describes consequence)
     - Ignored.
     - N/A
   * - C20
     - ofxCoreAPI.rst "Label strings… A host must be aware that when it unloads a plug-in all such pointers will be invalid"; Guide `ofxCore.h:80-83 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L80-L83>`__ copy strings out of OfxPlugin
     - MUST / SHOULD
     - HS copies identifiers and properties into std::string.
     - OK
   * - C21
     - ofxCoreAPI.rst value strings "scope… until the next OFX API function is called" (host-returned strings)
     - MUST
     - Properties return ``c_str()`` of stored std::strings, valid at least until the next set.
     - OK
   * - C22
     - ofxCoreAPI.rst / ofxStatusCodes.rst: actions return kOfxStatReplyDefault if not trapped
     - (host must accept it)
     - ReplyDefault is accepted as success for Load, Describe, DescribeInContext and CreateInstance (HS/ofxhImageEffectAPI.cpp ``ImageEffectPlugin::getPluginHandle`` and ``ImageEffectPlugin::getContext``; HS/ofxhImageEffect.cpp ``Instance::createInstanceAction``; Engine/OfxImageEffectInstance.cpp ``OfxImageEffectInstance::createInstanceAction``).
     - OK

2. ofxCore.h: instance actions, ordering and pre/post conditions
----------------------------------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron + HostSupport
     - verdict
   * - A1
     - `ofxCore.h:330-338 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L330-L338>`__ CreateInstance \\pre "the instance is fully constructed… if the values are being loaded from an old setup, that load should have taken place before the create instance action"
     - MUST
     - ``populate()``, knobs, ``loadKnobs(serialization)`` and ``setValuesFromSerialization`` all run before ``createInstanceAction()`` (Engine/OfxEffectInstance.cpp ``OfxEffectInstance::createOfxImageEffectInstance``). ``knobChanged`` is suppressed until ``_imp->initialized`` (Engine/OfxEffectInstance.cpp). Two exceptions, with the values set after CreateInstance, although the \\pre asks that "if the values are being loaded from an old setup, that load should have taken place before the create instance action is called": the script of a PyPlug or a toolset sets the values of the nodes that it creates after their CreateInstance, and when a project loads, the PyPlug's script creates its nodes, then the values saved in the project replace the script's (``NodeCollectionSerialization::restoreFromSerialization``, Engine/NodeGroupSerialization.cpp). For the values that a script sets, most plug-ins get no InstanceChanged (``EffectInstance::onKnobValueChanged_public`` skips the plug-in while a PyPlug is created), so a plug-in that derives state from its parameter values in CreateInstance keeps the state of the earlier values until the next change. When a project loads, the plug-in is told: ``Node::recordKnobsSeenByCreateInstance`` (Engine/Node.cpp, called by ``Node::load``) records the values of the parameters that the plug-in declared as CreateInstance saw them, and once the inputs, links and expressions are restored, ``Node::onInputsRestoredAfterProjectLoad`` sends one Begin/EndInstanceChanged bracket with an InstanceChanged of kOfxChangePluginEdited for each parameter whose value differs, a value that the script set and the project kept included, before the InstanceChanged of the clips (see A9). The reason is that of the clips of a loaded project: openfx main asks for kOfxChangePluginEdited when a host loads an instance from a saved project for the clips only ("with property kOfxPropType = kOfxTypeClip and kOfxPropChangeReason = kOfxChangePluginEdited", kOfxActionInstanceChanged in ofxCore.h), and Natron applies it to these parameters by analogy, although the spec defines kOfxChangeUserEdited as including "loading values from files or presets": with kOfxChangeUserEdited, plug-ins would apply the side effects of a user edit, which a project load must not (several openfx-misc plug-ins reset or recompute other parameters on a user edit). The decoders and encoders of the same load get kOfxChangeUserEdited (see above). The values that the plug-in sets in these actions are handled as those of the clips' actions after a load: a new knobs age, and the project marked as modified if a saved value changed. The decoder of a Read node and the encoder of a Write node are told: once the outermost script has finished, or once the node's saved values are loaded, ``Node::notifyKnobChanges`` (Engine/Node.cpp) tells the node of a new file name, then of a new decoder choice (either may replace the decoder, as a hand edit of the file does; the decoder is never recreated while they stay the same), loads the other values again, and sends one Begin/EndInstanceChanged bracket per node with an InstanceChanged of kOfxChangeUserEdited for each other changed parameter, as for a preset ("loading values from files or presets", kOfxActionInstanceChanged in ofxCore.h). The script of a Python (``.py``) project also sets the values of the Read and Write nodes that it creates after their CreateInstance. Once it has run, the decoders and encoders whose ``ParamExistingInstance`` the script set, and, in a file that Natron saved, those that have no such parameter, are created again from the node's state, the script's values included, as an ``.ntp`` load creates them, unless one of their parameters has an expression or a link or is read by another one, so that their CreateInstance sees the values (``AppInstance::runPythonProjectScript``, ``ReadNode::recreateDecoderFromSerialization``, ``WriteNode::recreateEncoderFromSerialization``, Engine/AppInstance.cpp, Engine/ReadNode.cpp, Engine/WriteNode.cpp); the decoders and encoders of a project written by hand, and those of the Read and Write nodes added by hand to a saved file, are told of each value that the script set, in the order of the first change of each parameter (of its value, its default, or its visible or enabled state), by one Begin/EndInstanceChanged bracket with an InstanceChanged of kOfxChangeUserEdited each, as of a user edit in the interface.
     - PARTIAL (the nodes that a PyPlug's or a toolset's script creates get their values after CreateInstance; outside a project load, only decoders and encoders are told of the values that the script sets, by InstanceChanged)
   * - A2
     - `ofxCore.h:326-327 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L326-L327>`__ CreateInstance inArgs and outArgs NULL
     - MUST
     - Engine/OfxImageEffectInstance.cpp ``OfxImageEffectInstance::createInstanceAction``.
     - OK
   * - A3
     - `ofxCore.h:349-352 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L349-L352>`__ CreateInstance kOfxStatFailed: "the host should destroy the instance handle and not attempt to proceed further"; ErrMemory: may retry
     - SHOULD / MAY
     - Throws, ``_imp->effect.reset()``. ``_created`` is false, so no DestroyInstance is sent (Engine/OfxEffectInstance.cpp ``OfxEffectInstance::createOfxImageEffectInstance``). No retry.
     - OK
   * - A4
     - `ofxCore.h:340-342 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L340-L342>`__ instance pointer valid until DestroyInstance
     - MUST
     - Yes. Render clones each get their own CreateInstance/DestroyInstance (Engine/OfxEffectInstance.cpp ``OfxEffectInstance::createRenderClone``).
     - OK
   * - A5
     - `ofxCore.h:369-372 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L369-L372>`__ DestroyInstance \\pre "CreateInstance has been called… the instance has not had any of its members destroyed yet"
     - MUST
     - ``~OfxEffectInstance`` → ``destroyInstanceAction()`` (Engine/OfxEffectInstance.cpp). This runs before the KnobHolder base destructor (knobs alive) and before HS deletes the clips (HS/ofxhImageEffect.cpp ``Instance::~Instance``). It is sent only if ``_created`` (HS/ofxhImageEffect.cpp ``Instance::destroyInstanceAction``).
     - OK
   * - A6
     - `ofxCore.h:378-381 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L378-L381>`__ "the host should continue destruction of the instance regardless"
     - SHOULD
     - ``_created=false`` whatever the status (HS/ofxhImageEffect.cpp ``Instance::destroyInstanceAction``).
     - OK
   * - A7
     - `ofxCore.h:396-398 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L396-L398>`__ InstanceChanged "All change actions are bracketed by a pair of BeginInstanceChanged and EndInstanceChanged"; `ofxCore.h:429-432 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L429-L432>`__ \\pre Begin called, \\post End will be called; `ofxCore.h:475-481 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L475-L481>`__
     - MUST
     - Every kOfxActionInstanceChanged is bracketed, with the same reason, by ``InstanceChangedBracket_RAII`` (Engine/OfxEffectInstance.cpp): for parameters in ``OfxEffectInstance::knobChanged`` (Engine/OfxEffectInstance.cpp), for clips in ``onInputChanged`` and ``onInputsRestoredAfterProjectLoad`` (Engine/OfxEffectInstance.cpp). The end is sent by the destructor of the object that sent the begin, so the pairs match. An InstanceChanged that a plug-in edit triggers inside InstanceChanged gets its own bracket, nested in the outer one. A group of value changes with the same reason (``KnobsValuesChangedGroup_RAII``, Engine/Knob.h, used by ``KnobHolder::endChanges`` and ``KnobHolder::resetKnobsToDefaultValues``) shares one bracket, through ``OfxEffectInstance::beginKnobsValuesChanged``/``endKnobsValuesChanged`` (Engine/OfxEffectInstance.cpp); its Begin is sent before its first InstanceChanged only. HostSupport's ``paramChangedByPlugin`` is a no-op in Natron (Engine/OfxImageEffectInstance.cpp), since ``knobChanged`` handles plug-in edits. Tests ``OfxInstanceChangedTest.*``.
     - OK
   * - A8
     - `ofxCore.h:405-424 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L405-L424>`__ InstanceChanged inArgs: kOfxPropType, kOfxPropName, kOfxPropChangeReason, kOfxPropTime, kOfxImageEffectPropRenderScale
     - MUST
     - Params: HS/ofxhImageEffect.cpp ``Instance::paramInstanceChangedAction``. Clips: HS/ofxhClip.cpp ``ClipInstance::instanceChangedAction`` (scale 1,1).
     - OK
   * - A9
     - `ofxCore.h:409-419 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L409-L419>`__ / `ofxCore.h:753-762 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L753-L762>`__ kOfxPropChangeReason values: UserEdited "includes undo/redos, resets and loading values from files or presets"; PluginEdited; Time
     - MUST
     - Mapped in ``natronValueChangedReasonToOfxValueChangedReason`` (Engine/OfxEffectInstance.cpp). Every change that the plug-in doesn't make itself is kOfxChangeUserEdited: GUI edits, undo and redo, Restore Defaults, Python's ``setValue()`` and ``resetToDefault()``, the values that a PyPlug's script or an exported group's script sets, the refresh of a linked (slave) parameter, and the keyframes that the host deletes (Natron's internal reasons NatronGuiEdited, NatronInternalEdited, RestoreDefault and SlaveRefresh). This follows the kOfxActionInstanceChanged doc (`ofxCore.h:414-416 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L414-L416>`__ and `ofxCore.h:464-466 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L464-L466>`__; openfx main, ofxCore.h:468-470 and 529-531): "the user or host changed the instance somehow and caused a change to something, this includes undo/redos, resets and loading values from files or presets". A script restores its values one at a time, in the order in which the plug-in defined its parameters (``exportKnobValues``, Engine/NodeGroup.cpp), each with kOfxChangeUserEdited: a plug-in that changes other parameters when one is edited by the user (a gang) recomputes them from each value in turn, so that an exported group or a PyPlug can load with other values than those it saved. openfx-misc's Exposure keeps its Gang off by default for this reason. Values loaded with a project are set before CreateInstance, so no InstanceChanged is sent for them. After a project load, when all the inputs are connected and the clip preferences computed, each effect gets one InstanceChanged per input clip with an input node, with kOfxChangePluginEdited (``OfxEffectInstance::onInputsRestoredAfterProjectLoad()``). The same is done after a paste, a clone, a PyPlug instance, a toolset or a Python project, whose nodes are connected while Natron sends no instanceChanged, once the clip preferences of the new nodes are computed (``AppInstance::notifyInputsConnectedInNodeTree()``): Natron's extension of the rule for a saved project. After those, the normal knob-changed handlers run for the values that a plug-in sets in this action, and a tree creation that fails (a Python error, a paste error) sends nothing. OFX 1.5.1 has no such rule. openfx main (after 1.5.1) asks for it with kOfxChangePluginEdited in the kOfxActionInstanceChanged doc (upstream ae64194a), while its kOfxActionCreateInstance doc still says kOfxChangeUserEdited (``kProjectLoadChangeReason``). After a project load, values that a plug-in sets in this action get no per-parameter instanceChanged, because knob-changed handlers don't run while a project is loading. If a plug-in changes a value that affects the render or the metadata in this action, the node gets a new knobs age and its metadata are refreshed. If the value is saved, the project is marked as modified, and one line in the Script Editor (stdout in background mode) lists the changed nodes: "Project load: plug-ins changed parameter values in: ... (the project is marked modified)"; the automatic save after a PyPlug update is then skipped. Display-only values (neither saved nor evaluated, e.g. WriteFFmpeg's info parameters) change nothing. Writes to animated parameters set no keyframe while a project is loading: they are lost, and logged.
     - OK
   * - A10
     - `ofxCore.h:428-429 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L428-L429>`__ InstanceChanged \\pre CreateInstance has been called
     - MUST
     - ``!_imp->initialized → return`` (Engine/OfxEffectInstance.cpp ``OfxEffectInstance::knobChanged``). HS skips plug-in edits made during CreateInstance (HS/ofxhImageEffect.cpp ``Instance::paramChangedByPlugin``).
     - OK
   * - A11
     - `ofxCore.h:451-481 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L451-L481>`__ Begin/EndInstanceChanged inArgs: kOfxPropChangeReason; \\post "For BeginInstanceChanged, InstanceChanged will be called at least once"
     - MUST
     - The bracket has the reason of its InstanceChanged actions (``Instance::beginInstanceChangedAction``/``endInstanceChangedAction``, HS/ofxhImageEffect.cpp). A bracket is only sent around at least one InstanceChanged: a parameter bracket is not opened when ``paramInstanceChangedAction`` would fail without calling the plug-in (unknown parameter, NaN time; Engine/OfxEffectInstance.cpp ``OfxEffectInstance::knobChanged``), and a group's Begin waits for its first InstanceChanged (see A7).
     - OK
   * - A12
     - ofxThreadSafety.rst "Recursive Actions": the host may issue InstanceChanged recursively for a param set inside InstanceChanged
     - MAY
     - Yes: main thread, recursion level tracked (Engine/OfxEffectInstance.cpp ``OfxEffectInstance::knobChanged``). InstanceChanged runs on the main thread: a value set on another thread is handled there (``KnobHolder::endChanges``, which posts the change to the main thread, Engine/Knob.cpp; a blocking render handles it while it waits; tests ``OfxInstanceChangedTest.ValueSetOnAnotherThread`` and ``ValueSetByARenderCallbackInABlockingRender``), except in the tracker's pattern-matching mode (see T10).
     - OK
   * - A13
     - `ofxCore.h:262-273 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L262-L273>`__ PurgeCaches: "may be passed… in low memory situations… should be called after EndSequenceRender"
     - MAY / SHOULD
     - Sent on the user "Clear all caches" (Engine/AppInstance.cpp ``AppInstance::clearOpenFXPluginsCaches``), and on file param changes and reloads (Engine/KnobFile.cpp ``KnobFile::reloadFile`` and ``KnobOutputFile::rewriteFile``; Gui/KnobGuiFile.cpp ``KnobGuiFile::checkFileModificationAndWarnInternal``; Gui/KnobUndoCommand.cpp ``RestoreDefaultsCommand::redo``). Not on low memory and not after EndSequenceRender. Only the main instance gets it, not the render clones. ``OfxEffectInstance::purgeCaches`` also sends SyncPrivateData right after (Engine/OfxEffectInstance.cpp).
     - OK (MAY)
   * - A14
     - `ofxCore.h:283-291 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L283-L291>`__ PurgeCaches returns may include kOfxStatErrFatal and kOfxStatFailed
     - (host must tolerate them)
     - ``OfxEffectInstance::purgeCaches`` accepts the four statuses of PurgeCaches and of the SyncPrivateData it sends next, which it still sends after a failed PurgeCaches. The plug-in posts its own message. Test ``OfxActionStatus.PurgeCachesAndSyncPrivateDataFailures``.
     - OK
   * - A15
     - `ofxCore.h:297-301 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L297-L301>`__ SyncPrivateData "generally occurs when an effect is about to be saved or copied"; \\post private state can be reconstructed from the params
     - SHOULD
     - The ``NodeSerialization`` ctor calls ``OfxEffectInstance::syncPrivateDataForSerialization()`` (Engine/NodeSerialization.cpp; Engine/OfxEffectInstance.cpp), which sends SyncPrivateData directly when it runs on the main thread, so a save or a copy syncs before the node is serialized. In another thread it does nothing: the **autosave** timer (main thread) calls ``Project::syncOpenFXPrivateData()`` on every active OpenFX node before it starts the autosave thread (``Project::onAutoSaveTimerTriggered``, Engine/Project.cpp). The sync is skipped while a dialog is shown (Sapphire plug-ins deadlock otherwise), but the autosave also waits until no dialog is shown. ``kOfxPropParamSetNeedsSyncing`` is honoured (HS/ofxhImageEffect.cpp ``Instance::syncPrivateDataAction``). Tests ``OfxSyncPrivateDataTest.*``.
     - OK
   * - A16
     - `ofxCore.h:496-519 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L496-L519>`__ BeginInstanceEdit "called when an instance is *first* actively edited by a user, ie: an interface is open"; \\post "EndInstanceEdit will be called when the last editor is closed"
     - MUST
     - The settings panel is the editor. Begin is sent when the panel is created open (``NodeGui::ensurePanelCreated``, Gui/NodeGui.cpp), when it is opened again (``NodeGui::onSettingsPanelClosed``, Gui/NodeGui.cpp), and when a deleted node is restored with its panel open (``NodeGui::showGui``, Gui/NodeGui.cpp); a multi-instance child, edited through its parent's panel, begins when it is created or activated. ``OfxEffectInstance::beginEditKnobs`` (Engine/OfxEffectInstance.cpp) sends it only if no editing session is open. End is sent when the panel is closed, when the node is deactivated (deleted, ``Node::deactivate``, Engine/Node.cpp), and, if a session is still open, by ``~OfxEffectInstance`` before DestroyInstance (Engine/OfxEffectInstance.cpp), e.g. on project close or quit. Tests ``OfxInstanceEdit.*``.
     - OK
   * - A17
     - `ofxCore.h:536-540 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L536-L540>`__ EndInstanceEdit \\pre "BeginInstanceEdit has been called on the instance handle"
     - MUST
     - ``OfxEffectInstance::endEditKnobs`` (Engine/OfxEffectInstance.cpp) sends End only while a session opened by Begin is open, then closes it, so End never comes without Begin nor twice (e.g. a node whose panel was never opened, or undo-delete then delete). After a reactivation, Begin is sent again when the panel is open (A16).
     - OK
   * - A18
     - `ofxCore.h:613-621 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L613-L621>`__ kOfxPropIsInteractive "Indicates if a host is actively editing the effect with some GUI", instance, read only
     - MUST (valid value)
     - ``OfxEffectInstance::beginEditKnobs`` sets it to 1 before BeginInstanceEdit and ``endEditKnobs`` back to 0 after EndInstanceEdit (Engine/OfxEffectInstance.cpp), so it is 1 while the settings panel is open, and always 0 in background mode. Render clones get the main instance's value when they are handed out (``refreshRenderCloneState``, Engine/OfxEffectInstance.cpp).
     - OK

3. ofxCore.h: general properties
--------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron + HostSupport
     - verdict
   * - P1
     - `ofxCore.h:593-603 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L593-L603>`__ kOfxPropAPIVersion "int X N… version… implemented by a host"
     - DEFAULT / MUST
     - {1,5} (``OfxHost::setProperties``, Engine/OfxHost.cpp): Natron advertises OFX 1.5.
     - OK
   * - P2
     - `ofxCore.h:648-661 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L648-L661>`__ kOfxPropType valid values incl. kOfxTypeImageEffectHost, kOfxTypeImageEffectInstance, kOfxTypeParameterInstance (`ofxImageEffect.h:80-81 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L80-L81>`__, `ofxParam.h:20-21 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L20-L21>`__)
     - DEFAULT
     - Host: kOfxTypeImageEffectHost (HS/ofxhHost.cpp ``hostStuffs``). Effect **instances** copy the descriptor set, then set kOfxTypeImageEffectInstance (HS/ofxhImageEffect.cpp ``Instance::Instance``). Param **instances** copy the descriptor set, then set kOfxTypeParameterInstance (``Param::Instance::Instance``, HS/ofxhParam.cpp). Test ``OfxSuiteStatusTest.ParamInstanceType``.
     - OK
   * - P3
     - `ofxCore.h:625-636 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L625-L636>`__ kOfxPluginPropFilePath, effect descriptor (read only): bundle path
     - MUST
     - ``getBundlePath()`` (HS/ofxhImageEffect.cpp ``Descriptor::Descriptor``), read only (HS/ofxhImageEffect.cpp ``effectDescriptorStuff``).
     - OK
   * - P4
     - `ofxCore.h:638-646 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L638-L646>`__ kOfxPropInstanceData, Default NULL, "unique to each plug-in instance, so two instances … do not share the same data pointer"
     - DEFAULT / MUST
     - Main instances start at NULL. A :term:`render clone` is copy-constructed, and HostSupport's ``Instance(const Instance&)`` sets the pointer to NULL (HS/ofxhImageEffect.cpp), so the clone's CreateInstance sees NULL (test ``OfxRenderClone.DestroyedBeforeMainInstance``).
     - OK
   * - P5
     - `ofxCore.h:663-670 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L663-L670>`__ kOfxPropName (host): "globally unique name of the application" (`ofxPropertiesByObject.rst:19-20 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxPropertiesByObject.rst?plain=1#L19-L20>`__)
     - MUST
     - It is the user setting ``Settings::getHostName()`` (Engine/OfxHost.cpp ``OfxHost::setProperties``). The get-hook ``OfxHost::getStringProperty`` (Engine/OfxHost.cpp) replaces it per plug-in with the Nuke or Vegas name for known vendors (``getHostNameProxy``, Engine/OfxHost.cpp). This is a deliberate compatibility measure.
     - PARTIAL (deliberate, won't fix)
   * - P6
     - `ofxCore.h:672-695 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L672-L695>`__ kOfxPropVersion and kOfxPropVersionLabel (host, read only); "Default - none, the host needs to set this"
     - MUST
     - {MAJOR,MINOR,REVISION} and NATRON_VERSION_STRING (Engine/OfxHost.cpp ``OfxHost::setProperties``).
     - OK (read-only: see H1)
   * - P7
     - `ofxCore.h:708-751 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L708-L751>`__ kOfxPropLabel default = kOfxPropName; "resetting this will also reset kOfxPropShortLabel and kOfxPropLongLabel"; Short/Long "initially kOfxPropName, but will be reset if kOfxPropLabel is changed"
     - DEFAULT / MUST
     - The three labels default to the plug-in identifier on effect descriptors (which have no kOfxPropName) and to the name on clip descriptors. Setting or resetting kOfxPropLabel resets kOfxPropShortLabel and kOfxPropLongLabel (``Property::LinkedPropertiesHook``, HS/ofxhPropertySuite.cpp), on effect, clip and parameter descriptors and parameter instances. Natron shows the short or long label of a plug-in whose label is its identifier (``makePluginLabel()``, test ``OfxPluginLabel``).
     - OK
   * - P8
     - `ofxCore.h:776-783 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L776-L783>`__ kOfxPropHostOSHandle, host descriptor: root window handle
     - SHOULD
     - NULL at startup. It is set to the main window when the GUI is created (Gui/Gui05.cpp ``Gui::setupUi`` → Engine/AppManager.cpp ``AppManager::setOFXHostHandle`` and ``AppManager::setAsTopLevelInstance``). It is still NULL during the Load/Describe scan.
     - OK
   * - P9
     - `ofxCore.h:766-774 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L766-L774>`__ kOfxPropEffectInstance on interacts
     - MUST
     - HS/ofxhInteract.cpp ``interactInstanceStuffs`` and ``Instance::Instance`` (interact area).
     - OK
   * - P10
     - ofxStatusCodes.rst / `ofxCore.h:880-946 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L880-L946>`__ status code values
     - DEFAULT
     - Same header values.
     - OK

4. ofxProperty.h: OfxPropertySuiteV1
------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron + HostSupport
     - verdict
   * - R1
     - `ofxProperty.h:31-36 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxProperty.h#L31-L36>`__ (all setters) returns OK / ErrBadHandle / ErrUnknown / ErrBadIndex / ErrValue
     - MUST
     - ``propSet``/``propSetN`` (HS/ofxhPropertySuite.cpp): NULL or bad magic → BadHandle; unknown name or **type mismatch** → ErrUnknown; index < 0 or past a fixed dimension → BadIndex; read-only → ErrValue (when enforced).
     - OK
   * - R2
     - (setters) a property marked "read only" (for plug-ins) cannot be set
     - MUST
     - ``refusePluginWrite`` (HS/ofxhPropertySuite.cpp). Natron selects ``ePluginReadOnlyWarn`` (Engine/OfxHost.cpp ``OfxHost::OfxHost``): every plug-in write to a read-only property **succeeds**, with a one-time warning. This is deliberate, for old third-party plug-ins that wrote read-only properties when HostSupport did not refuse it.
     - PARTIAL (deliberate, won't fix)
   * - R3
     - propSetN: "count number of values we are setting (ie: indices 0..count-1)"
     - MUST
     - A fixed dimension rejects count > dim. A variable dimension is resized to exactly ``count`` (HS/ofxhPropertySuite.cpp ``PropertyTemplate<T>::setValueN``).
     - OK
   * - R4
     - `ofxProperty.h:154-276 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxProperty.h#L154-L276>`__ getters: OK / BadHandle / Unknown / BadIndex
     - MUST
     - ``propGet*``/``propGetN*`` (HS/ofxhPropertySuite.cpp) return BadHandle, Unknown or BadIndex as documented, and follow the chained (descriptor) set. The host's kOfxPropName get-hook also throws kOfxStatErrBadIndex for an index other than 0 (Engine/OfxHost.cpp ``OfxHost::getStringProperty``).
     - OK
   * - R5
     - `ofxProperty.h:278-288 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxProperty.h#L278-L288>`__ propReset "Resets all dimensions of a property to its default value"; returns OK / BadHandle / Unknown
     - MUST
     - HS/ofxhPropertySuite.cpp ``propReset`` and ``PropertyTemplate<T>::reset``: a fixed dimension goes back to the default and a variable one to empty (its default), or the reset goes through the get-hook. It also returns ErrValue for read-only properties (not in the listed codes, but consistent with the setters).
     - OK
   * - R6
     - `ofxProperty.h:290-301 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxProperty.h#L290-L301>`__ propGetDimension: OK / BadHandle / Unknown
     - MUST
     - ``propGetDimension`` (HS/ofxhPropertySuite.cpp) checks the magic number of the set and the ``count`` pointer, and returns kOfxStatErrBadHandle for a set that is not one, as the other suite functions do.
     - OK
   * - R7
     - ofxPropertySuiteReference.rst "number and types of properties… strictly defined by the API… no scope to add new properties"
     - MUST
     - Setting an undefined name returns ErrUnknown.
     - OK
   * - R8
     - value strings (ofxCoreAPI.rst Strings): the suite does not take ownership; the receiver doesn't free
     - MUST
     - Values are copied into std::string. Note: ``propSetString(…, NULL)`` builds a ``std::string`` from NULL (UB), but that is a plug-in error.
     - OK

5. ofxMemory.h: OfxMemorySuiteV1
--------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron + HostSupport
     - verdict
   * - M1
     - `ofxMemory.h:23-35 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMemory.h#L23-L35>`__ memoryAlloc: "Allocated memory will be aligned for any use"; OK or ErrMemory, "no memory was allocated"
     - MUST
     - ``malloc`` of the requested size plus a header (HS/ofxhHost.cpp ``memoryAlloc``, M3), whose size keeps the alignment of ``malloc``; a request of 0 bytes therefore gets a valid block. Natron doesn't override it (Engine/OfxHost.cpp ``OfxHost::fetchSuite``).
     - OK
   * - M2
     - `ofxMemory.h:25 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMemory.h#L25>`__ handle "effect instance to associate with this memory allocation, or NULL"
     - MAY
     - Ignored.
     - OK
   * - M3
     - `ofxMemory.h:41-50 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMemory.h#L41-L50>`__ memoryFree: kOfxStatErrBadHandle "allocatedData was not a valid pointer returned by memoryAlloc"
     - MUST
     - Each block has a header of at least 64 bytes that holds a magic number (``kMemoryHeaderSize``, ``memoryAlloc`` and ``memoryFree``, HS/ofxhHost.cpp; the alignment of the data is kept). memoryFree of NULL, or of a pointer that memoryAlloc did not return, gives kOfxStatErrBadHandle; memoryAlloc with a NULL output gives kOfxStatErrBadHandle, and a size overflow kOfxStatErrMemory. memoryFree clears the magic number before it frees the block, so a second memoryFree of the same pointer gives kOfxStatErrBadHandle unless the block was given out again in the meantime (it still reads freed memory, which is undefined behaviour, as for any pointer that memoryAlloc did not return).
     - OK

6. ofxMultiThread.h: OfxMultiThreadSuiteV1 (Natron implementation: OfxHost, Engine/OfxHost.cpp)
------------------------------------------------------------------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron
     - verdict
   * - T1
     - `ofxMultiThread.h:46-48 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMultiThread.h#L46-L48>`__ spawn nThreads, each ``func(index, nThreads, arg)``
     - MUST
     - On its threaded paths, ``OfxHost::multiThread()`` runs every function at the same time, each told its index and the number launched. With the useThreadPool setting on, the last function runs on the calling thread and each other one on a free thread of the global pool, or on a thread of its own (``OfxThread``) when the pool has none free. With the setting off, each runs on a thread of its own. Every function goes through ``threadFunctionWrapper()``.
     - OK
   * - T2
     - `ofxMultiThread.h:50-51 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMultiThread.h#L50-L51>`__ "multiThread will not return until all the spawned threads have returned"
     - MUST
     - ``multiThread()`` returns once the functions it launched have returned: it acquires a semaphore that each pool function releases, and calls ``wait()`` on each thread of its own.
     - OK
   * - T3
     - `ofxMultiThread.h:53-54 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMultiThread.h#L53-L54>`__ "threads will be limited to the number of CPUs returned by multiThreadNumCPUs"
     - MUST
     - ``multiThread()`` caps nThreads to the multiThreadNumCPUs value on entry, on every path, so it never launches more functions than that. A function that finds the pool full runs on a thread of its own instead of waiting in the pool's queue.
     - OK
   * - T4
     - `ofxMultiThread.h:56-61 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMultiThread.h#L56-L61>`__ "This function cannot be called recursively"; kOfxStatErrExists on a recursive attempt
     - MUST
     - A call from a thread function (``multiThreadIsSpawnedThread()``) returns kOfxStatErrExists (``OfxHost::multiThread()``). An action called from a thread function (e.g. an upstream render) may still call it.
     - OK
   * - T5
     - `ofxMultiThread.h:84-86 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMultiThread.h#L84-L86>`__ multiThreadIndex "same as the threadIndex argument… If there are no threads currently spawned… 0"
     - MUST
     - The threaded paths keep a thread-local stack of indexes (``threadFunctionWrapper()``). The sequential path (one thread, one CPU, the single-thread setting, or a plug-in that needs OpenGL upstream) pushes ``i`` on that stack around ``func(i, …)`` (``OfxHost::multiThread()``), so multiThreadIndex gives ``i`` and multiThreadIsSpawnedThread gives 1 inside ``func``.
     - OK
   * - T6
     - `ofxMultiThread.h:68-77 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMultiThread.h#L68-L77>`__ multiThreadNumCPUs "may be less than the actual number of CPUs"
     - MAY
     - Settings- and load-dependent, ≥1 (``OfxHost::multiThreadNumCPUS()``).
     - OK
   * - T7
     - `ofxMultiThread.h:102-157 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMultiThread.h#L102-L157>`__ mutexCreate(lockCount) / Destroy / Lock / UnLock / TryLock: a counted (recursive) mutex
     - MUST
     - The handle is an ``OfxSuiteMutex`` (Engine/OfxHost.cpp), which holds a magic number and a **QRecursiveMutex**. ``mutexCreate`` allocates it and locks it ``lockCount`` times; ``mutexDestroy``, ``mutexLock``, ``mutexUnLock`` and ``mutexTryLock`` (``OfxHost`` members) use the same type, so recursive locking and an initial lock count work in Qt5 and Qt6 builds alike. Tests ``OfxMultiThreadSuite.RecursiveLock``, ``InitialLockCount`` and ``NullHandle``.
     - OK
   * - T8
     - `ofxMultiThread.h:112 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMultiThread.h#L112>`__ mutexCreate lockCount "can be negative"
     - DEFAULT
     - A negative count does nothing (loop skipped).
     - OK
   * - T9
     - `ofxMultiThread.h:120 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMultiThread.h#L120>`__,132,142,155 kOfxStatErrBadHandle "if the handle was bad"
     - MUST
     - The handle is an ``OfxSuiteMutex`` with a magic number (Engine/OfxHost.cpp): NULL, or a pointer that is not a live mutex of the suite, gives kOfxStatErrBadHandle.
     - OK
   * - T10
     - ofxThreadSafety.rst list of render-thread actions; "a main thread should generally issue an abort to any linked render thread when a parameter… changed"
     - MUST / SHOULD
     - InstanceChanged and the edit actions run on the main thread; a value set on another thread is handled there (``KnobHolder::endChanges``). One exception: the tracker's pattern-matching mode calls the InstanceChanged of its TrackerPM plug-in for the track buttons from the tracking threads (``TrackMarkerPM::trackMarker``, Engine/TrackMarker.cpp), and the values that a track step sets (reference frame, center and correlation keys) are handled on the main thread, which may run the same instance's InstanceChanged for them while a tracking thread runs it for the next step: two threads at once for one instance ("there can be only one main thread"). This deviation is deliberate, won't fix: the node is internal and the plug-in is Natron's own. Render-thread use of the other image-effect actions belongs to the image-effect area.
     - PARTIAL (deliberate, won't fix; core part: the TrackerPM exception)

7. ofxMessage.h: OfxMessageSuiteV1/V2
-------------------------------------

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
     - `ofxMessage.h:93-95 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMessage.h#L93-L95>`__ "a host can return this struct for both V1 and V2"
     - MAY
     - One V2 struct for both (HS/ofxhImageEffect.cpp ``Host::fetchSuite`` and ``gMessageSuite``).
     - OK
   * - G2
     - `ofxMessage.h:68 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMessage.h#L68>`__, `ofxMessage.h:100 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMessage.h#L100>`__ message handle "effect handle (descriptor or instance)… may be NULL"
     - MUST
     - ``messageHandleToInstance`` checks the magic and falls back to the host for NULL or a descriptor (HS/ofxhImageEffect.cpp).
     - OK
   * - G3
     - `ofxMessage.h:74-78 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMessage.h#L74-L78>`__, `ofxMessage.h:106-110 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMessage.h#L106-L110>`__ message returns "kOfxStatOK - if the message was successfully posted"
     - MUST
     - ``OfxImageEffectInstance::vmessage`` (Engine/OfxImageEffectInstance.cpp) and ``OfxHost::vmessage`` (Engine/OfxHost.cpp) return kOfxStatOK once the message is posted, and kOfxStatFailed for an unknown message type.
     - OK
   * - G4
     - `ofxMessage.h:48-57 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMessage.h#L48-L57>`__ kOfxMessageQuestion: "The host is to enter a modal state which waits for the user to respond yes or no… only return after the user responds"; "It is an error to post a question message if the plugin is not in an interactive session"
     - MUST
     - ``Node::question`` (Engine/Node.cpp) returns the user's answer from a modal question dialog on the main thread with a GUI; for a node inside a Read/Write container, or a hidden node of a group, the container or group asks, and its answer is returned. When nobody can answer (posted from another thread, background mode, an aborted node), it logs the question and returns "no button", which ``OfxImageEffectInstance::vmessage`` maps to kOfxStatFailed (Engine/OfxImageEffectInstance.cpp): kOfxStatReplyYes only when the user answered yes. A host-level question (NULL or descriptor handle) does the same in ``OfxHost::vmessage`` (Engine/OfxHost.cpp), also before the first project window exists. Test ``OfxQuestion.NoReplyIsNeverYes``.
     - OK
   * - G5
     - `ofxMessage.h:21 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMessage.h#L21>`__,28,34,40,46 type semantics: Fatal/Error "recoverable by user intervention", Warning, Message "directly to the user", Log "to a log and not to the end user"
     - SHOULD
     - Instance: Error and Fatal → error dialog, Warning → warning dialog, Message → info dialog, Log → log (Engine/OfxImageEffectInstance.cpp ``OfxImageEffectInstance::vmessage``). Host-level (NULL or descriptor handle): Error, Fatal and Warning go **only to the log**, on purpose because of Sapphire (Engine/OfxHost.cpp ``OfxHost::vmessage``). From non-main threads everything is logged (Engine/Node.cpp ``Node::message``).
     - PARTIAL (deliberate, won't fix)
   * - G6
     - `ofxMessage.h:118-137 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMessage.h#L118-L137>`__ setPersistentMessage: handle "may NOT be null"; ErrBadHandle "the handle was rubbish"; error/warning "associated error states should be flagged"
     - MUST / SHOULD
     - A NULL or bad handle gives BadHandle (HS/ofxhImageEffect.cpp ``setPersistentMessage``). Error, Warning and Message are set on the node and shown on it (Engine/OfxImageEffectInstance.cpp ``OfxImageEffectInstance::setPersistentMessage``), and Fatal as an error, as in vmessage (G5). Another type, which the spec does not list ("should be one of" Error, Warning and Message), is not posted and returns kOfxStatFailed, "if the message could not be posted for some reason", and so does an instance whose node is gone (test ``OfxSuiteStatusTest.PersistentMessageStatus``). A NULL message type or format gives kOfxStatFailed, here and in the message function (test ``OfxSuiteStatusTest.NullMessageTypeOrFormatFails``).
     - OK
   * - G7
     - `ofxMessage.h:134 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMessage.h#L134>`__ "Persistent messages are associated with an effect handle until explicitly cleared by an effect"
     - MUST
     - Natron also clears them itself: on node deactivate (Engine/Node.cpp ``Node::deactivate``) and at the start of ``Node::makePreviewImage`` (Engine/Node.cpp). Also when the viewer is refreshed (Gui/ViewerTab10.cpp ``ViewerTab::refresh``, recursively upstream) and when a file is reloaded (Engine/KnobFile.cpp). Kept on purpose: most bundled plug-ins (about 70 in openfx-misc, several openfx-io and openfx-arena readers) set a persistent error and never clear it, and rely on Natron clearing it when the node renders again; keeping the plug-ins' messages would leave fixed errors on the nodes, and hide Natron's own errors. To be revisited when the plug-ins, or the Support library, clear their own messages.
     - PARTIAL (deliberate, until the plug-ins clear their own messages)
   * - G8
     - `ofxMessage.h:145-157 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxMessage.h#L145-L157>`__ clearPersistentMessage: OK / ErrBadHandle; "Clearing a message will clear any associated error state"
     - MUST
     - HS/ofxhImageEffect.cpp ``clearPersistentMessage`` → Engine/OfxImageEffectInstance.cpp ``OfxImageEffectInstance::clearPersistentMessage``.
     - OK

8. ofxPropertiesByObject.rst: host descriptor (core items; image-effect host properties belong to the image-effect area)
------------------------------------------------------------------------------------------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron + HostSupport
     - verdict
   * - H1
     - `ofxPropertiesByObject.rst:15-26 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxPropertiesByObject.rst?plain=1#L15-L26>`__ and `ofxCore.h:675 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxCore.h#L675>`__, 688: kOfxPropAPIVersion, kOfxPropType, kOfxPropName, kOfxPropLabel, kOfxPropVersion and kOfxPropVersionLabel are **(read only)** on the host
     - MUST
     - The base ``hostStuffs`` declares all six read-only for plug-ins (HS/ofxhHost.cpp), and so are the image-effect host properties. The private ``sf.openfx.net.OfxHostSupportHostPointer``, which ``fetchSuite`` dereferences, can never be written or reset by a plug-in, whatever the policy (``refusePluginWrite``, HS/ofxhPropertySuite.cpp). But Natron selects ``ePluginReadOnlyWarn`` (Engine/OfxHost.cpp ``OfxHost::OfxHost``, see R2): a plug-in write to one of the six succeeds, with a one-time warning, so one plug-in can rename the host for the others. Test ``OfxHostProperties.HostPropertiesReadOnly``.
     - PARTIAL (deliberate, see R2: read-only is only warned about)
   * - H2
     - kOfxPropType = kOfxTypeImageEffectHost
     - DEFAULT
     - HS/ofxhHost.cpp ``hostStuffs``.
     - OK
   * - H3
     - kOfxPropLabel, the user-visible application name
     - MUST
     - "Natron" (Engine/OfxHost.cpp ``OfxHost::setProperties``).
     - OK
   * - H4
     - kOfxPropHostOSHandle
     - SHOULD
     - See P8.
     - OK

9. ofxProgress.h: OfxProgressSuiteV1/V2
---------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron + HostSupport
     - verdict
   * - S1
     - V1 and V2 both provided (best practice: plug-in tries 2 then 1)
     - MAY
     - HS/ofxhImageEffect.cpp ``Host::fetchSuite``.
     - OK
   * - S2
     - `ofxProgress.h:46-57 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxProgress.h#L46-L57>`__ progressStart: effectInstance "cannot be NULL"; ErrBadHandle "effectInstance was invalid"; OK or Failed
     - MUST
     - ``ProgressStartV1`` and ``ProgressStart`` (HS/ofxhImageEffect.cpp) map the handle with ``effectHandleToInstance()`` (HS/ofxhImageEffect.cpp), which checks the magic number of ``ImageEffect::Base`` (``fromHandle<ImageEffect::Base>()``, ofxhPropertySuite.h): a NULL or descriptor handle, or a pointer that is not an effect, gives kOfxStatErrBadHandle, and an exception kOfxStatFailed. A deleted effect is not detected. In background mode the start is a no-op, and the suite returns OK (Engine/AppInstance.h ``AppInstance::progressStart``). Test ``OfxSuiteStatusTest.EffectHandleNotAnEffect``.
     - OK
   * - S3
     - `ofxProgress.h:17-27 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxProgress.h#L17-L27>`__ (API 1.4) "expected that it can be raised in a modal manner and have a 'cancel' button when invoked in instanceChanged… kOfxStatReplyNo should be returned… when the user presses cancel"
     - SHOULD
     - The progress panel task has Cancel. ``wasCanceled()`` gives ReplyNo (``ProgressPanel::updateTask``, Gui/ProgressPanel.cpp). It is **not modal**: ``processEvents()`` lets the user keep editing while the plug-in analyses in instanceChanged.
     - PARTIAL
   * - S4
     - `ofxProgress.h:65-70 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxProgress.h#L65-L70>`__ progressUpdate: OK, ReplyNo (abort), or ErrBadHandle "the progress handle was invalid"
     - MUST
     - Without a started progress, ``OfxImageEffectInstance::progressUpdate()`` (Engine/OfxImageEffectInstance.cpp) throws kOfxStatErrBadHandle, which the HostSupport ``ProgressUpdate`` (HS/ofxhImageEffect.cpp) returns, as it does for a NULL or descriptor handle. With a started progress, a cancelled task gives kOfxStatReplyNo (``ProgressPanel::updateTask``, Gui/ProgressPanel.cpp), and background mode always gives OK. ``progressEnd`` without ``progressStart`` returns kOfxStatOK, where the spec allows kOfxStatErrBadHandle.
     - OK
   * - S5
     - `ofxProgress.h:51 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxProgress.h#L51>`__ / `ofxProgress.h:110 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxProgress.h#L110>`__ progressStart \\pre "no currently ongoing progress display for this instance"
     - (plug-in)
     - A second Start cancels and replaces the task (Gui/ProgressPanel.cpp ``ProgressPanel::startTask``).
     - OK
   * - S6
     - `ofxProgress.h:82 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxProgress.h#L82>`__ progressEnd \\post "you can no longer call progressUpdate"
     - (plug-in)
     - Enforced indirectly (S4).
     - OK

10. ofxTimeLine.h: OfxTimeLineSuiteV1
-------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron + HostSupport
     - verdict
   * - L1
     - `ofxTimeLine.h:18-29 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxTimeLine.h#L18-L29>`__ getTime "current time value of the timeline associated with the effect"
     - MUST
     - ``currentFrame()`` (Engine/OfxImageEffectInstance.cpp ``OfxImageEffectInstance::timeLineGetTime``).
     - OK
   * - L2
     - `ofxTimeLine.h:32-46 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxTimeLine.h#L32-L46>`__ gotoTime "moves the timeline… Any side effects of the timeline change are also triggered and completed before this returns (… instance changed actions and renders…)"; ErrValue "the time was an illegal value"; time in the effect's temporal coordinates (double)
     - MUST
     - ``OfxImageEffectInstance::timeLineGotoTime`` (Engine/OfxImageEffectInstance.cpp) goes to the nearest frame. A time that has no frame (NaN, infinite or out of the int range) gives kOfxStatErrValue (in Natron and in HostSupport). gotoTime returns once the instance changed actions of the time change have run (kOfxChangeTime, which Natron sends to the file parameters of the nodes whose settings panel is open, and to none in NatronRenderer) and the parameters are refreshed at the new time. getTime then gives the new time, and the values read without a time are those at the new time, also in the rest of the instance changed action that called gotoTime, and for a decoder or encoder inside a Read or Write node (``EffectInstance::updateThreadLocalRenderTime``, Engine/EffectInstance.cpp). The calling instance's own kOfxChangeTime actions follow its action. The renders are only started. On the main thread, the timeline moves at once; on another thread, the main thread moves it while gotoTime waits, outside the actions of the instance. gotoTime returns kOfxStatFailed, and the timeline does not move, while another gotoTime is in progress (it is not reentrant), in a thread function of the multithread suite (on any thread) and in a render-thread action of the instance (which must not wait for the main thread: it may be waiting for them), and when the main thread does not start the change within 2 seconds (it is waiting, maybe for the caller).
     - OK by decision (the renders are started, not waited for: the host renders when it needs to; see :ref:`ofx-host-conformance-ambiguities`)
   * - L3
     - `ofxTimeLine.h:49-61 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxTimeLine.h#L49-L61>`__ getTimeBounds
     - MUST
     - The project frame range (Engine/OfxImageEffectInstance.cpp ``OfxImageEffectInstance::timeLineGetBounds``).
     - OK
   * - L4
     - ErrBadHandle "the effect handle was invalid"
     - MUST
     - ``TimeLineGetTime``, ``TimeLineGotoTime`` and ``TimeLineGetBounds`` (HS/ofxhImageEffect.cpp) map the handle with ``effectHandleToInstance()`` (see S2): a NULL or descriptor handle, a pointer that is not an effect, or a NULL return pointer, gives kOfxStatErrBadHandle. Test ``OfxSuiteStatusTest.EffectHandleNotAnEffect``.
     - OK

11. ofxDialog.h: OfxDialogSuiteV1
---------------------------------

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
     - `ofxDialog.h:45-66 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxDialog.h#L45-L66>`__ OfxDialogSuiteV1 {RequestDialog(user_data), NotifyRedrawPending()}, an optional suite
     - MAY
     - ``OFX_SUPPORTS_DIALOG`` is on, but ``OFX_SUPPORTS_DIALOG_V1`` is not (the top-level CMakeLists.txt), so ``fetchSuite(kOfxDialogSuite,1)`` returns NULL (HS/ofxhImageEffect.cpp). Only a fork-specific **V2** (instance and inArgs arguments, NatronGitHub/openfx include/ofxDialog.h) is returned, under the unprefixed standard suite name. Returning NULL is allowed.
     - N/A (not provided). The V2 name could collide with a future standard V2.
   * - D2
     - `ofxDialog.h:33-42 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxDialog.h#L33-L42>`__ kOfxActionDialog "runs in the host's UI thread… host will not send any other messages asynchronous to this one"
     - MUST (if provided)
     - V2 → ``requestOFXDIalogOnMainThread`` (``OfxHost::requestDialog``, Engine/OfxHost.cpp). A handle that is not an effect (``fromHandle<ImageEffect::Base>()``) gives kOfxStatFailed, the only failure that ofxDialog.h lists (test ``OfxSuiteStatusTest.RequestDialog``).
     - N/A for V1
   * - D3
     - `ofxDialog.h:57-64 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxDialog.h#L57-L64>`__ NotifyRedrawPending returns kOfxStatReplyDefault
     - MUST
     - ``OfxHost::notifyRedrawPending`` (Engine/OfxHost.cpp, V2).
     - N/A for V1

12. ofxStructure.rst, ofxThreadSafety.rst: other host statements
----------------------------------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 6 26 10 44 14
   :class: longtable

   * - #
     - spec
     - level
     - Natron
     - verdict
   * - X1
     - ofxStructure.rst "descriptors are typically passed… during Describe, whilst all other actions are passed an instance"
     - MUST
     - Yes.
     - OK
   * - X2
     - ofxThreadSafety.rst "For a given effect instance, there can be only one main thread and zero or more render threads"; the host may use shadow instances for rendering
     - MAY
     - Render clones (Engine/OfxEffectInstance.cpp ``OfxEffectInstance::createRenderClone``).
     - OK
   * - X3
     - ofxThreadSafety.rst param locking "block write/read, not block read/read, fine grained"
     - SHOULD
     - Params area.
     - N/A here

Problems (MISSING / WRONG / PARTIAL), by severity
-------------------------------------------------

Wrong results or behaviour visible to plug-ins
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

1. **C17: DescribeInContext is not called for each mutually supported context.** A Natron node has one context: ``OfxHost::getPluginContextAndDescribe`` (Engine/OfxHost.cpp) describes the supported contexts by order of preference until one succeeds, and never describes the contexts after it (after a failed Reader or Writer context, no other context is tried). A plug-in with no context that Natron supports is not loaded (Engine/OfxHost.cpp ``OfxHost::loadOFXPlugins``). Natron uses the Reader, Writer, Paint and Tracker contexts without advertising them; Reader and Writer are not advertised because of Furnace (Engine/OfxHost.cpp ``OfxHost::setProperties``).

2. **A1: the nodes that a PyPlug's or a toolset's script creates get their values after CreateInstance.** The script sets them after CreateInstance, and when a project loads, the values saved in the project then replace those of the script. Most plug-ins get no InstanceChanged for the values that the script sets (none while a PyPlug is created), and a plug-in that derives state from its parameter values in CreateInstance keeps the state of the earlier values until the next change (see A1). Only the decoders of Read nodes and the encoders of Write nodes are told, after the script, by one InstanceChanged bracket per node with kOfxChangeUserEdited. When a project loads, every plug-in of the PyPlug is told of the values that differ from those that it saw in CreateInstance, with kOfxChangePluginEdited, once the inputs are restored.

3. **H1: plug-ins can write the six host-descriptor properties.** kOfxPropAPIVersion, Type, Name, Label, Version and VersionLabel are declared read-only (HS/ofxhHost.cpp ``hostStuffs``), and no plug-in can write or reset the private host pointer. But Natron's ``ePluginReadOnlyWarn`` policy (deliberate, see R2) lets a plug-in write the six, with a one-time warning, so one plug-in can rename the host for the others (see H1).

4. **T10:** the tracker's pattern-matching mode calls the kOfxActionInstanceChanged of its internal TrackerPM plug-in from the tracking threads (``TrackMarkerPM::trackMarker``, Engine/TrackMarker.cpp), while the main thread may run it for the values that the previous track step set. The node is internal and the plug-in is Natron's own. **Deliberate, won't fix.**

Spec-only
~~~~~~~~~

5. **R2:** read-only properties are writable with a warning (``ePluginReadOnlyWarn``, Engine/OfxHost.cpp ``OfxHost::OfxHost``). This is deliberate, for old third-party plug-ins. **Deliberate, won't fix.**

6. **S3:** progress is not modal: ``processEvents()`` lets the user keep editing while a plug-in analyses in instanceChanged (``ProgressPanel::updateTask``, Gui/ProgressPanel.cpp).

7. **P5:** the host kOfxPropName is user-set and proxied per plug-in. **Deliberate, won't fix.**

8. **G5/G7:** host-level Error and Warning messages go only to the log (deliberate, because of Sapphire), and Natron clears the plug-ins' persistent messages itself (Engine/Node.cpp ``Node::deactivate`` and ``Node::makePreviewImage``). Host-level messages going to the log is deliberate, won't fix. Clearing the plug-ins' persistent messages is kept, deliberately, until the plug-ins clear their own (see G7).

9. **D1:** the standard OfxDialogSuiteV1 is not provided; a fork-only V2 is served under the standard name. This is allowed (optional suite): no issue.

NEXT items met: InstanceChanged after project load, and after a paste, a clone, a PyPlug, a toolset or a Python project, with kOfxTypeClip, for each input clip with an input node, with kOfxChangePluginEdited, as the kOfxActionInstanceChanged doc of openfx main says (its kOfxActionCreateInstance doc still says kOfxChangeUserEdited; see A9).
