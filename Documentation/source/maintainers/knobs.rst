.. _maint-knobs:

Knobs: Values, Animation, Links and Expressions
===============================================

Every parameter in Natron — of a node, of the project, of the preferences —
is a *knob*. This chapter explains how a knob stores and returns its value,
how a change propagates, and how links ("slaving") and Python expressions
work. The class list is in :ref:`maint-engine`; the code is mostly in
``Engine/Knob.h``, ``Engine/Knob.cpp`` and ``Engine/KnobImpl.h``.

The classes
-----------

- ``KnobI`` is the interface. ``KnobHelper`` implements everything that does
  not depend on the value type: dimensions, animation curves, expressions,
  links, listeners, and the ``KnobSignalSlotHandler`` that emits the knob's Qt
  signals.
- ``Knob<T>`` stores the values (``T`` is ``int``, ``bool``, ``double`` or
  ``std::string``), and the concrete classes (``KnobInt``, ``KnobDouble``,
  ``KnobColor``, ``KnobChoice``, …) derive from it.
- A knob has one or more **dimensions** (a ``KnobColor`` RGBA has 4) and, for
  multi-view projects, values per **view**. Most functions take a dimension
  index and a ``ViewSpec``.
- Knobs are created with ``AppManager::createKnob<KnobType>(holder, label,
  dimension)`` (see :ref:`maint-design`) and belong to a ``KnobHolder``. They
  are held by ``shared_ptr``; the holder is reached with ``getHolder()``.

Reading a value
---------------

``Knob<T>`` keeps two copies of the values: ``_values``, read by the render
threads, and ``_guiValues``, read by the main thread (``Knob.h``). Both are
set together, except while a value change is queued (see below). What each
thread may read and change is in :ref:`maint-thread-ownership`.

``Knob<T>::getValue(dimension, view, clamp)`` (``KnobImpl.h``) returns, in
this order of precedence:

.. mermaid::
   :alt: getValue returns the expression result if the dimension has an
         expression; otherwise the curve value at the current time if it is
         animated, using the master curve if linked; otherwise the master value
         if linked; otherwise the stored value, the GUI copy on the main thread
         and the render copy on other threads, clamped to the range.
   :caption: How Knob<T>::getValue resolves a value (KnobImpl.h).

   flowchart TD
       A["Knob#lt;T#gt;::getValue(dimension, view)"] --> B{"expression on<br/>this dimension?"}
       B -- yes --> B1["getValueFromExpression()<br/>(cached per time, Python)"]
       B -- no --> C{"isAnimated()?<br/>(master's curve if linked)"}
       C -- yes --> C1["getValueAtTime(current time)"]
       C -- no --> D{"getMaster(dimension)?"}
       D -- yes --> D1["getValueFromMaster()"]
       D -- no --> E{"main thread?"}
       E -- yes --> E1["_guiValues[dimension]"]
       E -- no --> E2["_values[dimension]"]
       E1 --> F["clamp to the range"]
       E2 --> F

1. the result of the **expression** of that dimension, if it has one
   (``getValueFromExpression``, which caches the result for each time until
   the expression's inputs change);
2. the value of the **animation curve** at the current time, if the dimension
   is animated (``getValueAtTime``). For a linked dimension, ``getCurve``
   returns the *master's* curve unless it is called with
   ``byPassMaster=true``;
3. the **master's value**, if the dimension is linked to another knob
   (``getValueFromMaster``: a numeric knob accepts an ``int``, ``bool`` or
   ``double`` master, a string knob a string master);
4. its own stored value (``_guiValues`` on the main thread, ``_values`` on other
   threads), clamped to the knob's range if ``clamp`` is true.

``getValueAtTime`` uses the same sources for a given time, but checks the
master before the curve (``KnobImpl.h``). ``getValue`` uses the holder's
current time: for an effect, that is the time of the render in progress on
this thread (read from the TLS), or else the timeline's current frame
(``EffectInstance::getCurrentTime``).

Changing a value
----------------

``Knob<T>::setValue`` (``KnobImpl.h``) stores the value (and sets a keyframe
if the dimension is animated and the change comes from the user or a plug-in),
then calls ``KnobHelper::evaluateValueChange``. That brackets the change in
``KnobHolder::beginChanges()`` / ``appendValueChange()`` / ``endChanges()``
(``Knob.cpp``). ``endChanges()`` does the work:

1. If the change is *significant* (it affects the image), it first calls
   ``onSignificantEvaluateAboutToBeCalled`` — for an effect, this aborts the
   renders in progress and increments the node's :term:`knobs age`, which changes its
   hash (see :ref:`maint-cache`).
2. Then, for each knob changed in the bracket:

   - ``KnobHolder::onKnobValueChanged_public``. For an effect,
     ``EffectInstance::onKnobValueChanged_public`` calls the effect's
     ``knobChanged`` — for an OpenFX plug-in, the ``kOfxActionInstanceChanged``
     action (``OfxEffectInstance::knobChanged``) — and then
     ``Node::onEffectKnobValueChanged`` and the Python ``onParamChanged``
     callback. This runs on the main thread: on another thread,
     ``endChanges`` closes the bracket there and posts the changes to the
     main thread, which handles them later, for every holder (it clears the
     cached results of the expressions that read the knob at once);
   - the knob's ``valueChanged`` signal, which refreshes its widget;
   - ``refreshListenersAfterValueChange``, which updates the knobs that depend
     on this one (see the next sections).
3. Finally, when the outermost bracket ends, ``evaluate``, which re-renders the
   Viewers that show the node.

Brackets nest. Since every ``setValue`` opens and closes its own bracket,
calling ``beginChanges()`` / ``endChanges()`` yourself around several
``setValue`` calls does *not* reduce the number of ``knobChanged`` calls: the
plug-in still gets one ``kOfxActionInstanceChanged`` per value. What it groups
is the evaluation: ``evaluate`` is deferred until the outermost
``endChanges()``, so there is only one render.

A write of several dimensions of one knob is one change, though:
``Knob<T>::setValues()``, the OpenFX ``paramCopy``, the Python ``set(x, y)``
of a multi-dimensional parameter, the paste of a parameter and the undo of a
value set on several dimensions all report it once, after all the dimensions
are set, so that the handler sees no half-set value and the listeners of every
dimension are refreshed. They set the dimensions inside a
``KnobDimensionsChange_RAII``, which collects the knob's changes, or call
``KnobI::evaluateValueChanges()`` with the dimensions that changed.

If the holder cannot take a new value right now, ``setValue`` queues the change
(``_setValuesQueue``). For an effect, this happens while its node is rendering,
except in background mode (``EffectInstance::canSetValue``, used by
``KnobHolder::isSetValueCurrentlyPossible``), so nothing is ever queued in
``NatronRenderer``. On the main thread, a queued change still updates
``_guiValues``, calls ``onKnobValueChanged_public`` and emits ``valueChanged``
right away; ``_values`` and the rest wait. The queue is applied later by
``dequeueValuesSet``, from ``Node::dequeueActions()`` on the main thread
(see :ref:`maint-main-thread-handoff`).

Links (slave and master)
------------------------

.. mermaid::
   :alt: When the master knob changes, its holder brackets the change: on a
         significant change it aborts the renders and increments the knobs age,
         calls knobChanged and the Python callback, then refreshes the
         listeners: for a link the master dimension is cloned into the slave
         dimension, for an expression the cached results are cleared, then the
         slave evaluates the change in its own holder and refreshes its own
         listeners. Finally the master holder re-renders the Viewers.
   :caption: How a change of a master knob reaches a linked knob (Knob.cpp,
             KnobImpl.h).

   sequenceDiagram
       participant U as User or plug-in
       participant M as Master knob
       participant H as Master's KnobHolder
       participant S as Slave knob
       participant SH as Slave's KnobHolder
       Note over M,S: Linking: S.slaveTo(dim, M, masterDim) sets masters[dim] = M, connects M's keyframe signals once, clones M into S, and calls M.addListener(false, dim, masterDim, S)
       U->>M: setValue(v, masterDim)
       M->>H: evaluateValueChange(): beginChanges(), appendValueChange(), endChanges()
       H->>H: significant change: onSignificantEvaluateAboutToBeCalled() (abort renders, incrementKnobsAge())
       H->>H: onKnobValueChanged_public() → knobChanged() (OFX instanceChanged), onParamChanged
       H->>M: refreshListenersAfterValueChange(masterDim)
       loop each listener dimension whose targetDim is masterDim
           alt link
               M->>S: clone(M, dim, masterDim)
           else expression
               M->>S: clearExpressionsResults()
           end
       end
       M->>S: evaluateValueChangeInternal(eValueChangedReasonSlaveRefresh)
       S->>SH: endChanges(): the slave's knobChanged, re-render
       M->>S: refreshListenersAfterValueChange() of the slave (recursion)
       H->>H: evaluate() → renderCurrentFrame() of the Viewers

A dimension of a knob can be **linked** to a dimension of another knob of a
compatible type: the linked dimension (the *slave*) then shows and returns
the value of the other one (the *master*). The user creates links in the
parameter panel; the code calls ``KnobI::slaveTo(dimension, master,
masterDimension)`` (``Knob.cpp``), and ``KnobHolder::slaveAllKnobs`` links all
the knobs of a node to another one (for example to clone a node).

``KnobHelper::slaveToInternal`` (``Knob.cpp``):

- stores the master, as a ``weak_ptr``, and the master dimension in
  ``masters[dimension]`` (refused if that dimension already has a master, or
  if it would create a two-knob cycle);
- connects the master's ``keyFrameSet``, ``keyFrameRemoved``,
  ``keyFrameMoved`` and ``animationRemoved`` signals to the slave's
  ``KnobSignalSlotHandler`` — once per (master, slave) pair of knobs, whatever
  the number of linked dimensions (``Qt::UniqueConnection``);
- copies the master dimension into the slave dimension (value, curve), and
  disables the slave dimension in the GUI (except for buttons);
- registers the slave as a **listener** of the master (``addListener`` with
  ``isExpression`` false). The master's listener table maps each listening
  knob to one entry per dimension, with ``isListening``, ``isExpr`` and the
  master dimension it listens to (``targetDim``).

While the link exists, ``getValue`` and ``getCurve`` of the slave dimension
return the master's (see *Reading a value*). The slave also keeps its own copy
up to date, so that its curve can be shown and edited:

- when the master's value changes, ``refreshListenersAfterValueChange`` copies
  the master dimension into each slave dimension that listens to it
  (``clone``), then calls the slave's ``evaluateValueChangeInternal`` with the
  reason ``eValueChangedReasonSlaveRefresh``, and recurses into the slave's own
  listeners. A slave with two or more dimensions that listen to the change is
  passed on for all its dimensions, so the walk can come back to a knob it is
  going through (two dimensions of a knob linked to a knob that is linked to
  the third one): it keeps, per thread, the knobs and dimensions on its
  current path and doesn't enter one of them again, so such a cycle ends. A
  knob reached by two paths is still refreshed by each. A callback that the
  walk runs starts a new path (``KnobHolder::NewListenerPath``), so that a
  value it sets is passed on in full: ``KnobHolder::onKnobValueChanged_public``
  and ``endKnobsValuesChanged_public`` open one, and so does
  ``EffectInstance::onKnobValueChanged_public``, which overrides the first and
  runs a node's OpenFX instanceChanged and Python onParamChanged. On a
  thread other than the main one, ``clearListenersExpressionsResults`` makes
  the same walk, with its own path, to clear the cached expression results;
  the listeners are refreshed later, on the main thread;
- when a keyframe of the master changes, the ``KnobSignalSlotHandler::onMaster*``
  slots copy it into the slave dimensions that are linked to *that* master
  dimension, and re-emit the signal with the slave's dimension. The mapping
  from master dimension to slave dimensions (``getDimensionsSlavedTo`` in
  ``Knob.cpp``) matters when the slave has fewer dimensions than the master,
  or when slave dimension *i* is linked to master dimension *j*: up to Natron 2.5
  the slots copied master dimension *i* into slave dimension *i*, which crashed
  or overwrote unlinked dimensions.

Unlinking (``KnobI::unSlave(dimension, copyState)``, which calls
``Knob<T>::unSlaveInternal`` in ``KnobImpl.h``) works on **one dimension**, and
must leave the other linked dimensions of the same knob working:

- ``resetMaster`` clears ``masters[dimension]`` under the masters lock (render
  threads read it), and resets the knob-wide ``ignoreMasterPersistence`` flag
  only when no dimension is linked any more;
- the master's keyframe signals are disconnected only if no other dimension of
  the knob is still linked to the same master;
- with ``copyState``, the master's value and curve are copied one last time
  into the slave dimension, which becomes editable again;
- ``removeListener`` clears the listener entry of that dimension only, and
  erases the slave from the master's listener table only when none of its
  dimensions listens any more.

Links are saved in the project as ``MasterSerialization`` entries (node name,
knob name, dimension; ``Engine/KnobSerialization.h``) and restored by
``KnobI::restoreLinks`` once all the nodes are created: by the project load on
every knob, and by a paste or a clone through ``Node::restoreKnobsLinks`` (see
:ref:`maint-lifecycle-load`). A
link made with ``ignoreMasterPersistence`` is not saved; only the old
multi-instance tracker panel makes such links (``Gui/MultiInstancePanel.cpp``). ``Tests/KnobSlave_Test.cpp`` covers
these cases on built-in ``Dot`` nodes, without any plug-in; it checks the
slave's own curves and values (``getCurve(…, true)``, ``getRawValue()``).

Expressions
-----------

An expression is a Python script attached to one dimension
(``KnobHelper::setExpression``, which calls ``setExpressionInternal`` in
``Knob.cpp``). ``validateExpression`` wraps the script in a Python function
``expression<dimension>(frame, view)`` (adding ``ret =`` to a one-line
expression), runs it once, and rejects it if it fails or if ``ret`` cannot be
converted to the knob's type. A load (an ``.ntp`` project, and Python's
``setExpression()`` while a project or a PyPlug loads) sets it without
``failIfInvalid``: the text is kept, the expression is marked invalid, and one
that only fails at the current frame keeps its function, so that it evaluates at
the other frames and becomes valid at the first one that succeeds. The
user-level syntax is described in :ref:`paramExpr`.

To find out what an expression depends on, ``parseListenersFromExpression``
(``Knob.cpp``) rewrites the calls to ``get``, ``getValue``,
``getValueAtTime``, ``getDerivativeAtTime`` and ``getIntegrateFromTimeToTime``
in the script into calls to ``addAsDependencyOf``, and runs it. Each call lands
in ``Param::_addAsDependencyOf`` (``Engine/PyParameter.cpp``), which registers
the expression's knob as a listener of the knob it reads (``addListener`` with
``isExpression`` true). Dependencies are therefore found by running the
script: a knob that is only read in a branch that did not run is missed. The
script runs at the top level, after the expression, at frame 0. Only a call
that follows a ``.`` is read: a longer name that ends in ``get`` (a function
``target()``) is not a call of ``get()``. An object that is not a parameter
there (a dict, whose ``get()`` is another method, or the argument of a
function of the expression, which doesn't exist at the top level) registers
nothing, and so does a dimension below -1 (-1 means all the dimensions). The
dimension of a call is registered as written only when it is an integer
literal (``getValue(1)``) or the variable ``dimension`` (the expression's own
dimension, as in the ``getValue(dimension)`` of a link). Any other dimension
(a variable, such as that of a ``for`` statement, a call, arithmetic such as
``dimension + 1``) registers all the dimensions of the parameter, since the
value that it has at the top level, after one run at frame 0, is not
necessarily the one it has at other frames or in other iterations. The
script can fail where validation doesn't (an expression that raises at frame 0,
such as ``1 / frame``): the expression is kept, with what the script
registered before it failed.

A knob without a holder has no Python variable, and no expression: ``setExpressionInternal`` refuses it, and
``cloneExpressions`` gives it none (the copies that ``createKnobCopy`` makes for undo commands record the expressions
apart). The parameters of a Roto shape or paint stroke are the exception: ``RotoDrawableItem`` makes itself their item
(``KnobHelper::setExpressionItem``), and ``getExpressionHolder`` returns the effect of its Roto node, which gives the
variables, the random seed, and the cache of the results by render (its time and view). ``thisItem`` and
``thisParam`` are found once, when the expression is compiled, and given to the function as the default values of its
arguments: an evaluation looks nothing up. The parameter keeps the function (``Expr::function``), and no Python
attribute is set for it. Its arguments hold the item (a Python ``ItemBase`` keeps a strong reference), so the
function is released when the item is removed or its node destroyed (``RotoContext::uninstallExpressions``,
``KnobHelper::releaseExpressionFunctions``). It is compiled again when the node or the item is renamed
(``RotoContext::onItemScriptNameChanged``) and when the item is inserted (``RotoContext::addItem``: a pasted or
duplicated copy was compiled with the original's name). The parameter reads the item's name only under the lock that
the item's destructor takes to clear it (``KnobHelper::getExpressionItemScriptName``): a render thread may release
the item. These cover every item, those of a deactivated layer too
(``RotoContext::getAllDrawableItems``), as do the restore of a project, the Python export and the dependencies of a
render, which give render arguments to the nodes that the items' expressions read
(``KnobHolder::getAllExpressionDependenciesRecursive``, which walks the items only once one of their parameters may
read another node, ``RotoContext::onItemKnobMayReadOtherParameters``: not for the selection, which links them to the
node's own parameters). Python takes the GIL, and a script that holds it may call the
Roto context: the render reads the items' parameters with the Roto locks released
(`CP.22 <https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rconc-unknown>`_). Read without a time,
an item's parameter with an expression is read at the timeline's frame (``KnobHelper::getCurrentTime``): the items'
tree is chosen at that frame, and the render code reads the per-frame values at its time. Without an expression it is
read at frame 0, as Natron 2.5 read it, so that its projects render the same: an animated Life Time Frame, for
example (``RotoDrawableItem::isActivated``, which reads one with an expression at the frame of the render).

A selected item's parameter that follows the node's parameter has its expressions (``RotoContext::linkItemKnob``).
The node's parameter only shows the expression of the selected item (``KnobI::areExpressionsShownOnly``): it doesn't
compile it, which would fail on ``thisItem``, nor saves or exports it, and its value is the item's own, read without
its master, which is the node's parameter (``KnobHelper::getExpressionShownFrom``, main thread only): when the item's
expression fails, the item gives its own value. An expression set on it is validated with the first selected item
(``KnobHelper::validateExpression``), so that Python and the GUI's expression editor and fields accept ``thisItem``,
and refused, for a script (``failIfInvalid``), when no item is selected and no script made one (see below). An expression set on the node's parameter goes to every
selected item (``onNodeKnobExpressionChanged``), without linking to it those that kept their own value, as an edit of
its value does: each keeps its own value and keyframes under it, and keeps the expression when it is deselected. The
undo of ``SetExpressionCommand`` gives the selected items their own expressions back (``RotoItemKnobStates``).
``RotoDrawableItem::load`` keeps the saved expressions, which ``Node::storeKnobsLinks`` restores once all the nodes
exist, except from a project of Natron 2.5 or earlier, which copied the node's expression into the selected items
without evaluating it; while it restores the node's own (``RotoContext::RestoringExpressions``), they are not given
to the selected items. A node saved by Natron 2.5 or earlier (``NodeSerialization::isSavedByNatron26OrLater``) is the
exception: the selected items followed its parameters there, so they get the node's expressions and render as in
2.5 (``RotoContext::restoreItemsExpressions``): the Beziers that the load of 2.5 selected, those of the saved
selection and of its selected layers, linked or not, and no stroke, which 2.5 didn't select again; when no item gets
one, the error log says that the next save doesn't keep it.

Natron 2.5 selected each shape that ``Roto.create*()`` made, so that a script then set it through the node's
parameters (its PyPlug exporter wrote the node's expressions after the shapes, and hand-written scripts set the
node's Center or Opacity). While no item is selected, a script runs under that rule (``RotoContextPrivate::natron25ScriptRule``),
unless it is the script of a file of Natron 2.6 or later (``AppInstance::isRunningScriptOfNatron26File``, from the
exporter version of the PyPlug, which covers a hand-written ``createInstanceExt()`` in such a file). The
item that it makes (``RotoContext::onShapeMadeByScript``) is treated as 2.5's ``selectInternal`` treated the selected
item: the node's parameters take its values and keyframes and keep their expressions (``Knob::clone`` copies only an
expression), which it gets. It then gets the expressions set on the node's parameters (``onNodeKnobExpressionChanged``,
validated with it by ``getItemKnobShownBy``) and their values and keyframes, copied, not linked
(``giveNodeKnobToNatron25ScriptShape``). After ``Roto.createLayer()`` (2.5 selected the layer) no item follows the
node, whose parameters keep the expressions set then (``RotoContext::keepsNatron25ScriptExpressions``) for the next
item; when the script makes none, ``onNatron25ScriptReturned`` logs those that no shape got. While the item has the
expression of a node's parameter, that parameter reads the item's value (``getItemKnobShownBy``), as 2.5's node
evaluated its expression. The rule ends (``endNatron25ScriptRule``) when the selection changes, on an edit of the
properties panel (``eValueChangedReasonUserEdited``, ``eValueChangedReasonNatronGuiEdited``), and when the outermost
script that ``interpretPythonScript`` runs on the main thread returns (``callWhenMainThreadScriptReturns``), also
after an event loop nested in it (``loadProject``, ``waitForRenders``, a progress bar); a ``create*()`` outside such
a script (the ``-t`` prompt) ends it when the event loop runs (a zero-time ``QTimer``). So it reaches no later
edit. Unlike 2.5, whose items had no parameters of their own, an earlier item keeps the expressions it got, as a
deselected item does.

When a knob that an expression reads changes,
``refreshListenersAfterValueChange`` does not copy anything: it clears the
cached expression results of the listening knob (``clearExpressionsResults``)
and calls its ``evaluateValueChangeInternal``, so the expression is evaluated
again the next time the value is read (``executeExpression``, ``Knob.cpp``).

Expressions and links are both listeners of the knob they read.
``addListener`` also records the link in the listening node
(``KnobHolder::onKnobSlaved``), which is what the NodeGraph draws as an arrow
(``Node::getKnobsLinks``). When a node is deleted, ``Node::deactivate`` goes
through the listeners of its knobs: linked dimensions are unlinked (keeping a
copy of the value), and expressions are marked invalid (see
:ref:`maint-lifecycle-delete`).
