.. _maint-gui:

The Gui Module
==============

``Gui`` is the Qt desktop application built on top of ``Engine``. Every class
here may use ``Engine``; several implement the ``…I`` interfaces the Engine
calls back into (see :ref:`maint-design-interfaces`). Several large Gui
classes are split across numbered ``.cpp`` files (``Gui20.cpp``,
``ViewerTab30.cpp`` …) that all implement one class (see :ref:`maint-naming`).

Main window and application
---------------------------

- ``Gui`` (``Gui.cpp`` and ``Gui05``–``Gui50.cpp``, ``GuiPrivate.*``): the main
  window. Owns the docked panes, menus, the node graph, viewers and editors.
- ``GuiApplicationManager`` (``GuiApplicationManager*.cpp``): the
  ``AppManager`` subclass for GUI mode — shortcuts (``ActionShortcuts``),
  icons/resources, the application event loop, known plug-in menus.
- ``GuiAppInstance``: the ``AppInstance`` subclass that owns a ``Gui``.
- Docking/layout: ``TabWidget``, ``Splitter``, ``FloatingWidget``,
  ``SerializableWindow``, ``ProjectGuiSerialization`` (layouts are saved with
  the project).

The node graph
--------------

- ``NodeGraph`` (``NodeGraph.cpp`` and ``NodeGraph05``–``NodeGraph45.cpp``,
  ``NodeGraphPrivate.*``): the ``QGraphicsView`` canvas; implements
  ``NodeGraphI``.
- ``NodeGui`` (``NodeGui.cpp``): the on-canvas node item; implements
  ``NodeGuiI``. ``BackdropGui``, ``DotGui``, ``Edge`` (connections),
  ``NodeGraphTextItem``/``NodeGraphRectItem`` are the graphics items.
- ``NodeGraphUndoRedo`` and ``NodeCreationDialog`` handle edits and node
  creation. Node clipboard: ``NodeClipBoard``.

The viewer
----------

- ``ViewerGL`` (``ViewerGL.cpp``, ``ViewerGLPrivate.*``): the ``QOpenGLWidget``
  viewport; implements ``OpenGLViewerI``. Draws the rendered textures, overlays
  and the user's interactions.
- ``ViewerTab`` (``ViewerTab.cpp`` and ``ViewerTab10``–``40.cpp``,
  ``ViewerTabPrivate.*``): the panel around the GL widget — playback controls,
  channel/view selectors, the timeline.
- ``InfoViewerWidget``, ``Histogram`` (also a ``QOpenGLWidget``),
  ``TimeLineGui``.

Animation editors
-----------------

- ``CurveEditor`` / ``CurveWidget`` (``CurveWidget.cpp``,
  ``CurveWidgetPrivate.*``, ``CurveGui``): the keyframe curve editor
  (``QOpenGLWidget``).
- ``DopeSheet`` / ``DopeSheetView`` / ``DopeSheetEditor`` /
  ``DopeSheetHierarchyView`` (with ``DopeSheetEditorUndoRedo``): the dope sheet.
- Undo/redo for curves: ``CurveEditorUndoRedo``.

Parameter panels (Knob GUIs)
----------------------------

- ``DockablePanel`` (``DockablePanel.cpp``, ``DockablePanelPrivate.*``):
  a node's settings panel; implements ``DockablePanelI``.
- ``KnobGui`` (``KnobGui.cpp``, ``KnobGui10/20.cpp``, ``KnobGuiPrivate.*``):
  base class implementing ``KnobGuiI``; ``KnobGuiFactory`` builds the right
  widget for each knob type. Concrete widgets: ``KnobGuiValue`` (int/double),
  ``KnobGuiBool``, ``KnobGuiChoice``, ``KnobGuiColor``, ``KnobGuiString``,
  ``KnobGuiFile``, ``KnobGuiButton``, ``KnobGuiGroup``, ``KnobGuiParametric``,
  ``KnobGuiSeparator``, ``KnobGuiTable``.
- ``KnobUndoCommand`` (undo for parameter edits), ``KnobWidgetDnD`` (drag-and-
  drop linking), ``ManageUserParamsDialog``/``AddKnobDialog`` (user parameters),
  ``EditExpressionDialog``/``EditScriptDialog`` (Python expressions/scripts).

Tool panels
-----------

- ``RotoPanel`` (``RotoPanel.cpp``): the roto/paint item tree and tools.
- ``TrackerPanel`` (``TrackerPanel.cpp``) and ``MultiInstancePanel``: the
  tracker's marker table.
- ``PreferencesPanel``: the settings UI, generated from the ``Settings``
  knobs.
- ``HostOverlay`` (``HostOverlay.cpp``): draws the host-provided overlays
  (position/transform/corner-pin handles) for plug-ins that request them.

Custom widgets and helpers
--------------------------

Natron ships many hand-built widgets to get the look and behavior it wants:
``ComboBox``, ``SpinBox`` (+ ``SpinBoxValidator``), ``Button``, ``Label``,
``LineEdit``, ``ScaleSliderQWidget``, ``ColorSelectorWidget`` /
``QtColorTriangle``, ``Menu``, ``ClickableLabel``, ``AnimatedCheckBox``,
``TableModelView`` (a generic model/view table), ``ScriptTextEdit`` /
``ScriptEditor`` (the Python console), ``ProgressPanel`` /
``ProgressTaskInfo``, ``MessageBox`` / ``LogWindow`` / ``AboutWindow`` /
``SplashScreen``, and the file dialog ``SequenceFileDialog`` (sequence-aware,
backed by ``Engine``'s ``FileSystemModel``). ``QtEnumConvert`` translates
between Qt enums and Natron's toolkit-independent enums (``Global/Enums.h``,
``KeySymbols.h``) so Engine code never sees Qt key/modifier types.

.. _maint-gui-flows:

How the Gui follows the Engine
------------------------------

Three paths cover most "the widget doesn't update", "the viewer shows an old
frame" and "undo does the wrong thing" bugs. The Engine reaches the Gui only
through the interfaces and signals of the seam table in
:ref:`maint-design-interfaces`; in headless mode nothing is connected to them.

An Engine change reaching a widget
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

- **A parameter value.** Whoever sets it (the user, Python, a plug-in, an
  expression, an undo command), ``Knob<T>::setValue`` ends in
  ``KnobHelper::evaluateValueChange``, which queues the change in its holder
  (``KnobHolder::appendValueChange``) and calls ``KnobHolder::endChanges``.
  For each change, ``endChanges`` calls the node's action
  (``onKnobValueChanged_public``, see :ref:`maint-ofx-params` for an OpenFX
  node), then emits ``KnobSignalSlotHandler::s_valueChanged`` (unless the GUI
  is frozen during playback), and finally asks the Viewers to render again
  (``EffectInstance::evaluate``). For a change made on another thread, a node
  that can't handle changes there moves the whole of ``endChanges`` to the
  main thread (``doEndChangesOnMainThread``), where the action of a change that
  came from another thread is queued again (``doValueChangeOnMainThread``). A
  node that can (``canHandleEvaluateOnChangeInOtherThread``) runs the action
  on that thread, but its render request is always queued to the main thread
  (``doEvaluateOnMainThread``; see :ref:`maint-main-thread-handoff`).
- ``KnobGui::initialize`` connects the knob's ``KnobSignalSlotHandler``
  signals to the ``KnobGui`` slots: ``valueChanged`` to
  ``onInternalValueChanged``, which updates the widget (``updateGuiInternal``)
  unless the reason is ``eValueChangedReasonUserEdited``, the widget's own
  edit; and the keyframe, expression, enabled, secret, label and help signals
  to their slots. The ``KnobGui`` lives on the main thread, so a change made on
  a render or Python thread reaches the widget through the main thread's event
  loop (Qt's queued connection).
- **A node.** ``NodeGui::initialize`` connects the ``Node``'s signals
  (``labelChanged``, ``inputChanged``, ``persistentMessageChanged``,
  ``previewImageChanged``, …) to ``NodeGui`` slots, and registers itself with
  ``Node::setNodeGuiPointer``. The Engine calls the ``NodeGuiI`` interface for
  what it asks of the node's widget directly: its position, size and colour,
  host overlays, cursors, and the undo commands below.

A rendered frame reaching the screen
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. mermaid::
   :alt: On a render thread, ViewerInstance::renderViewer calls
         renderViewer_internal, which calls renderRoI on the Viewer's input
         and converts the image with renderFunctor into the RAM buffer of the
         display texture, 8-bit sRGB or Rec.709, or linear float, in cached
         FrameEntry tiles. The UpdateViewerParams go, during playback, to the
         scheduler's buffer with appendToBuffer, and the ViewerDisplayScheduler
         shows them in order on the main thread with processFrame; for the
         current frame, the ViewerCurrentFrameRequestScheduler processes the
         produced frame on the main thread, or, when the texture of the frame
         is already in the viewer cache, renderCurrentFrame uses it at once on
         the main thread, without a render thread. All three call
         ViewerInstance::updateViewer, which uploads each tile with
         OpenGLViewerI::transferBufferFromRAMtoGPU, ViewerGL's upload into the
         display texture, then endTransferBufferFromRAMToGPU. The viewer is
         then redrawn: ViewerGL::update schedules paintGL, which draws the
         texture with drawRenderingVAO and then the overlays.
   :caption: From a rendered frame to the screen (ViewerInstance.cpp,
             OutputSchedulerThread.cpp, ViewerGL.cpp).

   flowchart TD
       R["Render thread: ViewerInstance::renderViewer()<br/>→ renderViewer_internal(): renderRoI() on the input"]
       R --> C["renderFunctor(): convert into the texture's RAM buffer<br/>(8-bit sRGB or Rec.709, or linear float, in FrameEntry tiles of the viewer cache)"]
       C --> U["UpdateViewerParams"]
       U -->|"playback: appendToBuffer()"| D["ViewerDisplayScheduler::processFrame()<br/>(main thread, in order, at the frame rate)"]
       U -->|"current frame: notifyFrameProduced()"| F["ViewerCurrentFrameRequestScheduler<br/>processProducedFrame() (main thread)"]
       K["Current frame whose texture is cached:<br/>ViewerCurrentFrameRequestScheduler::renderCurrentFrame() (main thread)"] --> V
       D --> V["ViewerInstance::updateViewer()"]
       F --> V
       V --> T["OpenGLViewerI::transferBufferFromRAMtoGPU(), per tile<br/>(ViewerGL: upload into the display texture)"]
       T --> E["OpenGLViewerI::endTransferBufferFromRAMToGPU()<br/>(the image, its RoD and the display parameters of the texture)"]
       E --> W["ViewerInstance::redrawViewerNow() / redrawViewer()<br/>→ ViewerGL::update()"]
       W --> P["ViewerGL::paintGL(): drawRenderingVAO() (the texture, through the shader),<br/>then drawOverlay() and the selection rectangle"]

1. ``ViewerInstance::renderViewer`` (``Engine/ViewerInstance.cpp``) runs on a
   render thread. ``renderViewer_internal`` installs the
   ``ViewerParallelRenderArgsSetter``, calls ``renderRoI`` on the Viewer's
   input, and ``renderFunctor`` converts the result into the RAM buffer of the
   texture: 8-bit, already sRGB or Rec.709, or linear float, for which the
   shader applies the transfer function, gain and offset. The tiles are kept
   in the viewer cache (``FrameEntry``).
2. The frame reaches the main thread through its scheduler (see
   :ref:`maint-scheduler-threads`): during playback,
   ``appendToBuffer`` and ``ViewerDisplayScheduler::processFrame``, which shows
   the frames in order and at the frame rate; for the current frame,
   ``ViewerCurrentFrameRequestScheduler``, which drops stale requests. A
   current frame whose texture is already in the viewer cache (scrubbing back
   to a frame seen before) needs no render thread:
   ``ViewerCurrentFrameRequestScheduler::renderCurrentFrame`` calls
   ``updateViewer`` with the cached tiles at once, on the main thread.
3. ``ViewerInstance::updateViewer`` makes the viewer's OpenGL context current
   and, for each tile, calls ``OpenGLViewerI::transferBufferFromRAMtoGPU``.
   ``ViewerGL`` (``Gui/ViewerGL.cpp``) uploads it into the display texture of
   the input (A or B, ``textureIndex``) through a pixel buffer object. Then
   ``endTransferBufferFromRAMToGPU`` records the image, its :term:`region of
   definition` and the display parameters, and updates the info bar and the
   colour picker.
4. ``redrawViewerNow`` (after a playback frame) or ``redrawViewer``
   (otherwise) calls ``ViewerGL::update``, and Qt calls ``ViewerGL::paintGL``: the checkerboard
   (if it is on), the textures (``drawRenderingVAO``, one or two for a wipe),
   then the overlays of the nodes (``drawOverlay``) and the selection rectangle. A
   viewer that doesn't update after a render has usually lost one of these
   steps: no frame reached ``updateViewer`` (an aborted or stale render), or
   the texture was not uploaded (its OpenGL context was destroyed while the
   widget was hidden; ``initializeGL`` renders the frame again).

A user action becoming an undo command
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Each panel with its own edits has a ``QUndoStack``: the node graph, every
settings panel, the curve editor and the dope sheet. ``Gui::registerNewUndoStack``
adds each one to the main window's ``QUndoGroup``; Edit > Undo and Redo act on
the active stack, which a push makes active.

- **A widget edit.** The ``KnobGui`` subclass (for example a spin box of
  ``KnobGuiValue``) does not set the knob: it pushes a ``KnobUndoCommand<T>``
  or a ``MultipleKnobEditsUndoCommand`` (``KnobGui::pushUndoCommand`` →
  ``KnobGuiContainerHelper::pushUndoCommand``). ``QUndoStack::push`` calls the
  command's ``redo()``. A knob that can't be undone (``getCanUndo()`` false,
  e.g. an OpenFX parameter with ``kOfxParamPropCanUndo`` 0) runs ``redo()`` at
  once and deletes the command instead. ``redo()`` sets the value (reason
  ``eValueChangedReasonUserEdited``, or ``eValueChangedReasonNatronGuiEdited``
  for a knob also shown in the viewer, so that the other widget is refreshed),
  and the change then takes the path above.
- **A node-graph edit.** ``NodeGraph`` pushes the commands of
  ``NodeGraphUndoRedo.h`` (``MoveMultipleNodesCommand``, ``ConnectCommand``,
  ``AddMultipleNodesCommand``, …) onto its own stack
  (``PanelWidget::pushUndoCommand``).
- **A plug-in's edit.** A value set by a plug-in (reason
  ``eValueChangedReasonPluginEdited``) on a knob that can be undone
  (``getCanUndo()``) becomes an undo command only inside a
  ``paramEditBegin`` / ``paramEditEnd`` block, or during an overlay interact
  action. The knob then emits ``s_appendParamEditChange`` or
  ``s_setValueWithUndoStack`` instead of setting the value, and
  ``KnobGui::onAppendParamEditChanged`` or ``onSetValueUsingUndoStack`` pushes
  the command. The changes a plug-in makes in ``kOfxActionInstanceChanged``,
  outside such a block, are not undo commands: undoing the change that caused them makes the plug-in
  recompute them.
- **An Engine command.** ``EffectInstance::pushUndoCommand`` (an Engine
  ``UndoCommand``, e.g. ``OfxUndoCommand`` for the undo text that a plug-in
  sets with Natron's undo extension) goes through
  ``Node::pushUndoCommand`` to ``NodeGuiI::pushUndoCommand``: ``NodeGui``
  wraps it in a ``QUndoCommand`` and pushes it onto the node's settings panel
  stack. Without a GUI, or without a settings panel, ``redo()`` runs at once.

GUI Python integration
----------------------

``PyGuiApp`` and ``PythonPanels`` expose the GUI to Python (custom panels and
menus), bound through Shiboken with ``typesystem_natronGui.xml``. See
:ref:`maint-python`.
