<!--
Pull requests don't edit this file: their descriptions end with a "### CHANGELOG"
section, which tools/utils/collect-changelog.py collects here, weekly and before
each pre-release tag (see "CHANGELOG" in
Documentation/source/maintainers/contributing.rst).
-->
# Known Bugs

- The known issues of each version are listed under its "Known issues" heading below (for this version, under "Version 2.6.0").
- All the open bug reports are on [GitHub](https://github.com/NatronGitHub/Natron/issues?q=is%3Aissue+is%3Aopen+label%3Atype%3Abug).

# History


## Version 2.6.0

### New features

- Python: new functions for keyframe tangents and interpolation, the interpolation and broken tangents of Roto shapes, paint strokes, the selected Roto items, and tracks (creation, labels, user keyframes, tracking state). #1745 #1798 #1749 #2414 #1929 #1256 #405
- Python: new functions for nodes (outputs, container group, frame range, layers, clones, `Effect.connectInputWithReformat()`) and projects (timeline, load errors, GUI data, a `format` argument to the save functions); `saveTempProject()` is now `app.saveProjectCopy()`; two-dimensional `ChoiceParam` (view pairs); `ChoiceParam.setValue()` and `setValueAtTime()` take an option ID, a label or an index, and `getValueID()` and `getValueIDAtTime()` return the option ID; stable object names for the viewer's controls. #1797 #1799 #2336 #1796 #1747 #1056 #1642 #2334 #2328 #2776 #2638
- Python: `Effect.destroyLater()`, `connectInputLater()`, `disconnectInputLater()`, `setScriptNameLater()` and `setLabelLater()` edit the graph from any thread, e.g. from a render callback. #2495 #2515
- Expressions: the `thisApp` variable is the application instance that evaluates the expression (`thisApp.Group1.Blur1.size.get()`); Ctrl+Shift+drag uses it for a node outside the target's scope. #2372
- PyPlugs: a PyPlug can ship inside an OpenFX plug-in bundle, in `Contents/Resources/PyPlugs`. #1854
- Python: `Effect.setSavedGroupPyPlug()` makes a Group the PyPlug of a given ID, version and module, for the projects that Natron saves as Python scripts and the PyPlugs that it exports. #2995
- Python: `createIntParam()` and `createDoubleParam()` take an optional `dimension`, and Int and Double parameters of more than three values are `IntParam`/`DoubleParam` instead of `None`. #3134
- Python: `DoubleParam.setValueIsNormalized()`, `DoubleParam.getValueIsNormalized()`, `DoubleParam.setDefaultValueIsNormalized()`, `DoubleParam.getDefaultValueIsNormalized()` and `Natron.ValueIsNormalizedEnum`. #3161
- Python: `with param.curvesChanges():` (and `Param.beginCurvesChanges()`/`endCurvesChanges()`) sets many keys or control points with one refresh and one change of the parameter. #3203
- Python: `PyViewer` gets and sets every viewer setting that a project keeps; `PyTabWidget` gets and sets its splitter sizes and its window geometry; `GuiApp.restoreDefaultLayout()`; the new `NatronGuiRecorder` module records the GUI data of a project (layout, viewer settings, panels, Python panels) from a script, with or without a GUI. #3260
- Python: `Roto.createOpenBezier()` makes an open Bezier, and `BezierCurve.isOpenBezier()` tells whether a shape is open. #2411 #2719
- Python: `app.render()` and `renderBlocking()` take an optional render scale (proxy rendering), also as a keyword and as the fifth item of a render task. #2413
- Python: `Roto.selectItem()`, `Roto.deselectItem()` and `Roto.clearSelection()`; Python projects keep the selection of Roto shapes, strokes and layers (#2455).
- Python and NatronRenderer: `Effect.upgradeToLatestVersion()`, `app.upgradeAllNodes()` and `NatronRenderer --upgrade-nodes <file>` replace nodes by nodes of the latest installed major version of their plug-in, or of the installed version of their PyPlug, keeping the node's name, connections, parameters, animation, expressions and links, and report what could not be carried over and which defaults changed; a new PyPlug version may define `upgradeInstance(app, group, fromVersion, old)` to carry over the parameters it renamed or changed. `natron.getPluginMajorVersions()` and `Effect.getPluginMajorVersion()` give the versions. #3328 #3338
- Viewer: the tooltips of the Roto and Tracker tools give their keyboard shortcuts. #3222
- Node graph: connecting an input whose pixel aspect ratio differs from the other inputs of a node that doesn't support different ones (e.g. Merge), or dropping or creating a node there, proposes to insert a Reformat node that resamples it. #2776
- Node graph: preferences for the color and the thickness of the links, and for the diameter of the Dots. #3222
- Node graph: preferences to show the connection hints without holding Ctrl, and to open a node's settings panel with a single click. #3222
- Node graph: Edit > Select Similar Nodes selects the nodes of the same kind as the selected ones. #3222
- Roto/RotoPaint: a Fall-off curve for the feather and inward (negative) feathers, a Premultiply by parameter, and a Downscale Filtering choice (Exact, Rows, Rows (compat), Feline, Supersampling, None) for Clone and Reveal strokes; the brush spacing can be set above 1, which leaves gaps between the dabs. #2394 #2397 #2418 #2324 #2558 #2860 #2727
- Roto/RotoPaint: Shift + drag of a feather bar moves all the feather points of the shape by the same distance, and a Life Time menu in the viewer toolbar sets the life time of the next strokes. #92 #172
- Roto/RotoPaint: a Clip To parameter (No Clip, BBox, Format, Union, Intersect), so that a shape drawn past the edge of the image no longer makes the output larger than its format: new nodes clip to the format of their Bg input, files of Natron 2.5 keep No Clip. An Output Format parameter sets the format without a Bg input (files of Natron 2.5 keep the format of their inputs), and closed shapes can be inverted. #2330 #2718 #2804
- Roto/RotoPaint: open shapes are drawn as a ribbon, with Width, Start Type and End Type, a width and a feather per point, and Visible portion; open shapes of Natron 2.5 files keep the brush. A script's brush size no longer sets the width of an open shape (use `openSplineWidth`). #2330 #531
- RotoPaint: the Sharpen brush (an unsharp mask whose radius is the Effect Strength). #1909
- Roto/RotoPaint: the parameters of shapes and strokes take expressions, which read the shape as `thisItem`, and are saved; an expression set on the node's parameter while shapes are selected goes to each selected shape. #3156
- Tracker: a Downscale Filtering choice for the transform it applies or exports, so that scaling down doesn't alias. #2324 #2211
- Tracker: Extend Edges, as in Transform and CornerPin, for the transform it applies or exports. #2917
- OpenFX host: StrChoice parameters (OFX 1.5), which can be animated, menus in the order the plug-in gives, and the view chooser and view pair parameters of the Foundry extension; the keyframes of a menu keep their options when a plug-in reorders or removes options. #1101 #1137 #2334 #2638
- OpenFX host: a parameter's script name (`kOfxParamPropScriptName`) is its name in Python and expressions; its name stays an alias. #2946
- OpenFX host: overlays and parameter interacts get the state of the keyboard modifiers (Shift, Ctrl, Alt, Meta) in every interact action, with the `kOfxInteractPropKeyModifiers` property proposed for OpenFX 1.6, so a modifier held before the viewer had the focus is seen. #3243
- Read/Write: JPEG XL (.jxl) files are read and written on Linux and Windows too, and GIF, WebP, HTJ2K and Ultra HDR JPEG on every platform; an Ultra HDR JPEG (with the HDR gain map that recent phones write) is read as its HDR image. #980 #2667
- Preferences > Appearance > Theme: Dark, Light, System (follows the dark or light mode of the operating system) or Custom (the colours of the Appearance pages, which are used and editable only with it) (#3270).
- About window: "Copy version info" copies the versions of Natron, of its libraries and of the system as a list to paste into a bug report, and "Report a bug..." opens a new GitHub bug report with them filled in. #3283
- Color management: a project saves its OpenColorIO configuration (Project Settings > LUT > OpenColorIO Configuration) and uses it when it is opened again; the Preferences give the configuration of new projects, and the OCIO environment variable, if set when Natron starts, overrides it. The OpenColorIO menu of the Preferences lists the configurations built into OpenColorIO (`ocio://default`, `ocio://studio-config-latest`, `ocio://cg-config-latest`). #3083 #1261
- Command line: `--cache-dir <folder>` sets the disk cache folder. #2276
- Command line: `NatronRenderer -t script.py args`: arguments may follow the script, which reads them in `sys.argv` (Natron's whole command line, as before); Natron's options after the script still apply, and everything after `--` is the script's. #3205
- GPU rendering: OpenFX plug-ins can render with OpenCL, Metal (macOS) and CUDA (Linux and Windows) as well as OpenGL, each of which can be turned off in the Preferences, for a plug-in (Preferences > Plug-ins) or on a node; OpenGL rendering needs no window system, so NatronRenderer renders GPU projects headless, under Wayland or over ssh; Preferences > GPU Rendering can enable several GPUs at once. #1984 #2680
- NatronRenderer: `--render-scale <scale>` renders the Write nodes at a render scale, to their Proxy File, which `--proxy-file <Write node> <filename>` sets. #2413
- Projects: a portable binary project format, about ten times smaller and faster to save and load, is the default for new projects ("Save projects as binary by default" preference); *Save As...* has a "File format" choice, and each project keeps its format. #1056
- Projects: projects can be saved as Python scripts (*File > Save Project As...*), and *File > Open*, `Natron` and `NatronRenderer` open them, so that other programs can generate Natron projects. #1669 #1929 #2336
- Projects: the `natron_convert_project` Python module converts projects between the binary, text and Python formats. #1586 #1918 #2484
- Projects: missing or unusable plug-ins can be replaced by placeholder nodes that keep their parameters and connections, deleted, or stop the load (`--missing-plugins fail|delete|placeholder`, `App.loadProject(missingPlugins=...)`). #2134 #2174 #2444
- Projects: NatronRenderer and `Natron -b` keep the GUI data (node positions, Viewers, window layout) of the projects they load and save. #1930 #2484
- Projects: when a project loads in the GUI, the *Plug-in versions and color spaces* window lists the nodes whose plug-in or PyPlug has another version installed, or none (the nodes keep their version; a new node gets the newest one), and the nodes whose OpenColorIO color space, display or view is not in their configuration, or that have no configuration. It names each node as Find in the Node Graph finds it, can stay open while the nodes are fixed, and its text can be copied; the Script Editor gets the same text. #2995 #3184

### Known issues

- OpenFX host: third-party plug-ins that break the OpenFX rules on threads or memory (a nested `multiThread()` call, a `memoryAlloc` block freed with `free()`) now fail; no bundled plug-in does. #1385
- Linux: toolbar icons are small on HiDPI displays. #770
- Python projects (projects saved as Python scripts) don't keep the window layout and the viewer settings; saving one warns about it. #1937
- Projects: a Save As during a render can save a file path whose change is still queued relative to the old project folder. #3143
- Projects: saving the same project twice gives `.ntp` files that differ in a few bytes per node, so a generated project can't be compared by its checksum. #3111
- Roto: a feather whose points are inside the shape at one end of a segment and outside at the other renders slightly differently from other compositing applications (at most 0.075, where the feather crosses the edge). #2428
- Settings panels: a click in a parameter field while a dialog is shown gives the field the focus only after the dialog closes, and the field then loses it when the mouse moves over the viewer. #2851
- The G'MIC nodes are grouped under "G'MIC" instead of "GMIC": a PyPlug whose grouping starts with "GMIC/" gets its own "GMIC" toolbar button; change its grouping to "G'MIC/...". #1226

### Changes

- PyPlugs: the "Load PyPlugs in projects from .py if possible" preference no longer works backwards, and a project restores the values saved in its PyPlug instances: Natron 2.5 projects that use the bundled Glow, AngleBlur, DropShadow or PIKColor may render differently. #1646 #2544
- PyPlugs: the bundled PyPlugs are at version 2 and use the current plug-ins (new instances render as before, except ZRemap with a Gamma other than 1 and LightWrap with an Alpha-only foreground; existing projects keep their saved nodes); PIKColor and EdgeBlur now come with openfx-misc. #1679 #1854
- PyPlugs: a PyPlug that moved is found again, one that can't be imported loads as the Group saved in the project, and Export as PyPlug proposes the ID and version of a converted PyPlug. #1645 #1920 #1527
- Python: expressions that read another node with `get()` read it at the frame being rendered, not at the timeline's frame: renders of existing projects may change (values that stayed constant now animate; use `get(frame)` where time is remapped). #1564 #1578
- Python: expressions no longer write their variables into `__main__`: an expression that only worked because of a name leaked by another one fails with `NameError` (use `app.NodeName` or `thisGroup.NodeName`). #1252
- Python: `ExprUtils.cnoise()` returns colour noise, the y and z of `ccellnoise()` are cell noise, and the cell noise and hash functions (also in SeExpr and SeNoise) give the same results on arm64 as on x86_64, so expressions that use them may change. #1683 #1684 #1678 #1671
- Python: new projects saved by scripts are binary: scripts that write projects for Natron 2.5, or parse `.ntp` files as XML, must pass `eProjectFileFormatText`. #1056
- Python: the functions that edit the graph raise `RuntimeError` off the main thread (use the `*Later()` functions there), and a destroyed node or parameter, a dimension or an index out of range raise an exception instead of crashing; `Effect.connectInput()` raises `ValueError` for an input whose pixel aspect ratio the node doesn't support (use `connectInputWithReformat()`); on a StrChoice parameter, `ChoiceParam.get()`, `getValue()` and `getValueAtTime()`, which return an index, are deprecated (`FutureWarning`). #2495 #2515 #1615 #2446 #1743 #2656 #2776 #2638
- Python: renaming a node keeps its expressions, `onProjectCreated` runs after the project loads, the After Node Created and Before Node Removal callbacks run once per node, `Param.setExpression()` runs `onParamChanged` and the instance changed action, a value set on several dimensions at once (`set(x, y)`, paste, undo) runs `onParamChanged` once with all the values and gives plug-ins one instance changed action, a value set from another thread (e.g. a render callback) runs it on the main thread after the set returns, expressions accept an operation as the time of `getValueAtTime()` (`frame - 1`), and `natron.appendToNatronPath()` no longer saves the folder in the preferences. #1686 #1463 #488 #1336 #1271 #2638 #2831 #2647
- Python: scripts can import only the PySide2 modules that Natron uses (QtCore, QtGui, QtWidgets, QtNetwork, QtConcurrent, QtPrintSupport, QtXml, QtUiTools, QtOpenGLFunctions, and QtQml or QtAxContainer on some platforms; QtSvg is no longer shipped, nor are Qt's TIFF, WebP, ICNS, TGA, WBMP, JPEG 2000, MNG and HEIF image format plug-ins), and python-future is no longer bundled (`natron-python -m pip install future`). #2376 #2003 #3017
- Expressions: the parameters read through a name with a comment inside its parentheses are found, and a call in a comment or in the text of a string is no longer taken for a parameter that the expression reads (a call in the field of an f-string still is). #2914
- PyPlugs: a PyPlug's hidden graph lock is kept when the node is loaded from its saved Group. #3028
- Python: the undo and the redo of an undo group (`app.undoGroup()`) tell the nodes (OpenFX plug-ins, `onParamChanged` callbacks) and the project about the values they restore. #2788
- PyPlugs: ZMask and ZRemap keep their Output Layer when an input is connected, and a menu made an alias with `setAsAlias()` keeps its option when the node's options change. #3134
- Python: an expression that fails at frame 0, such as one that divides by `frame`, is no longer refused, and a project no longer loses the other expressions of its parameter. #3121
- Python: an expression no longer loses track of the parameters it reads when it has a function whose name ends in `get` (`target()`), or ends with a variable whose name does (`budget`), and it is no longer refused when it calls `get()` on something that isn't a parameter (a dict) or on the argument of one of its functions. #2848
- Python: Ctrl+V outside the Script Editor runs clipboard text, or a pasted .py script name or file, as Python, as Natron 2.5 did, only once a dialog that shows the text (and the script's path) is confirmed; a pasted .ntp that holds a Python project only loads it into the Script Editor's input; a pasted XML .ntp name still opens the project. #2784
- Python: plug-in paths, script directories and project directories with quotes or backslashes work in Python; a command-line script with `createInstance()`, or a PyPlug, loads whatever its file name; a PyPlug exported with quotes or backslashes in its ID or grouping loads. #2785
- Python: an expression that could not be validated (for example, one naming a deleted node) is no longer run as raw text. #2758
- Python: checking an expression (the Edit Expression dialog, a formula typed in a field) no longer replaces the parameter's expression. #2840
- Python: a callback parameter read from a file saved by Natron 2.6 or later (a project, an auto-save, a node copy, a preset, a PyPlug exported by 2.6) runs only if its text is a function name; otherwise it is reported as an error and doesn't run. Files of Natron 2.5 and older, PyPlugs written by hand, and callbacks typed in the settings panel or set by Python still run an expression that gives a function, such as `handlers['cb']`, as 2.5 did, also in a duplicated node, until the node is saved by 2.6 and loaded again (a project, an auto-save, Ctrl+C then Ctrl+V, a preset). #3051
- Python: opening a project no longer runs its layout's pane names and Python panel functions, or its track names, as code: a panel whose function is not the name of a Python function is not restored, and a pane or a track whose name is not a Python identifier (or, for a track, a keyword) is renamed. Projects of Natron 2.5 and older call their panel functions as 2.5 did. #3068
- Python: `app.getProjectParam("defaultLayers")` returns the project's Default Layers (a `StringParamBase`) instead of `None`. #3107
- PyPlugs: a Roto node inside a PyPlug instance whose base layer was deleted stays empty when the project is reloaded. #2540
- Expressions: a paste or a rename of a node renames it only where it is a whole name (`Ref` no longer changes `Ref10`). #3029
- PyPlugs: the error log line about a saved node that the PyPlug's script doesn't make fits a paste as well as a project load. #3029
- Python: on a Group, PyPlug, Write or Tracker node, `getPixelAspectRatio()`, `getOutputFormat()`, `getFrameRate()`, `getPremult()` and `getBitDepth()` return the values of the node inside it, and `connectInput()` raises ValueError (`canConnectInput()` returns False) for a Group whose pixel aspect ratio differs from the other inputs of a node that doesn't support several, as for other nodes; the Node Graph then proposes a Reformat. #2765
- Python: a callback that begins an undo group while a Node Graph edit is undone or redone no longer adds an undo step, which lost the steps to redo. #3065
- Python: an expression whose dimension is a variable (`for i in range(2): ret += p.getValue(i)`, `p.getValue(int(frame) % 2)`) is updated when any dimension of the parameter changes. #3239
- Python: callbacks (signature checks, onProjectSave, PyPlug lookups) no longer read another thread's results, which could refuse a valid callback or break an auto-save. #3239
- Python: an onProjectSave callback that returns no file name keeps the project's file name, instead of saving to `(not a string)`. #3239
- PyPlugs and node presets: a node preset, a PyPlug or a toolset with a Read or Write node now tells the decoder or encoder about the values loaded onto it, as about a user edit, so that the plug-in can update the parameters that depend on them. #2869
- PyPlugs and node presets: Undo of Load presets restores the node's previous parameter values. #2869
- PyPlugs: a PyPlug node keeps the PyPlug version that its project saved: when another version is installed, or none, the project loads the node as it saved it, in the GUI, NatronRenderer and Python scripts alike, and no longer asks whether to update. Its copies keep that version too, and so do projects saved as Python scripts, which now write each PyPlug node with its nodes (the nodes of each PyPlug version once). Projects saved by Natron 2.5 still use the installed version. #2995
- PyPlugs: *Export as PyPlug* writes the PyPlugs inside the Group with their nodes, so the exported PyPlug keeps their versions. #2995
- PyPlugs: *Export as PyPlug* of a new version of a PyPlug into the folder of its old version writes `<Label>_v<Version>.py`, with its own Ext file, instead of overwriting the old one, so that the nodes of projects that use the old version keep calling its callbacks. #3332
- PyPlugs: copy/paste, duplicate and clone of a PyPlug node keep the edits made inside it; a PyPlug node copied in Natron 2.5 is pasted as 2.5 did. #3028
- Python: the `afterProjectLoad` callback of an `.ntp` project runs once the project is loaded: the plug-ins are told of the values it sets, which render, and it can save the project. Its values count as edits, so a callback that sets values marks the project as modified. #3057
- PyPlugs: OpenFX nodes inside a PyPlug are told of the values that a project load and the PyPlug's script set on them. #3057
- Python: tracks, Roto items and user parameters whose name is a Python keyword get their Python attribute; such a name no longer prints a SyntaxError when the project loads, nor breaks the other parameters of the node. #3190
- Python: a parameter named with a Python keyword, dropped onto the Script Editor, writes valid Python; a Python panel named with a keyword gets its Python attribute. #3191
- Python: Natron no longer hangs at exit after a Python panel was closed in a pane of the main window. #3191
- Python: a Python panel inserted in a pane before the current tab (PyTabWidget.insertTab()) no longer shows over the main window; appending or inserting a panel that is already in another pane moves it, as GuiApp.moveTab() does, and one already in the pane stays where it is, instead of being listed twice. #3191
- Expressions: Python expressions get the exact time at sub-frames (1001.125, not 1001.12) and at whole frames of 7 digits or more (1234567, which was rounded to 1234570.0); at a whole frame, or within a rounding error of one, `frame` is still an integer. #3207
- PyPlugs and node presets: Import Presets loads presets saved from another version of the node's plug-in (e.g. the Tracker presets of Natron 2.5) onto a new node of that version, next to the node, instead of refusing them. #3181
- PyPlugs and node presets: Import Presets no longer crashes on a presets file with instances (of a Natron 1 tracker) loaded on a node that has none. #3181
- Expressions: an expression that raises at the frame a project opens on (e.g. a division by `frame - 1`) now evaluates at the other frames instead of being dropped, also in PyPlugs. #3180
- Python: a malformed value of a table parameter (project paths, views, multi-path parameters) set from Python raises `ValueError` and keeps the old value, instead of being set and failing later where it is read; a PyPlug or a project being loaded still sets it, with a warning. #3214
- PyPlugs: PyPlugs keep the state of the mask and Process R/G/B/A checkboxes. #3026
- PyPlugs and node presets: presets saved from another major version of a plug-in are refused, instead of loading values that may mean something else. #3063
- PyPlugs: *Export as PyPlug* keeps the links to a node that the script creates later, such as a Roto node, or to a node in another Group: such a PyPlug failed to load. It also keeps the connections and links of nodes whose name starts with "group". #2995
- PyPlugs: a tracker track whose label has a double quote or a backslash no longer makes a PyPlug exported with it fail to load. #3180
- PyPlugs: after opening the documentation of a PyPlug node (or creating a PyPlug from Python without a GUI), the nodes made next have their node GUI again, and a new Group gets its Input and Output. #3338
- PyPlugs: a PyPlug that another PyPlug of the same file name, earlier in the search path, hides is named in the error log; a project of Natron 2.5 that saved the hidden PyPlug reports it as not installed. #3004
- PyPlugs: a PyPlug instance in a project keeps the expressions, links and default values that the user set on the PyPlug node's own parameters, and undoing a preset removes the expressions that it gave to user parameters; a PyPlug or a toolset keeps a layer that its script sets before connecting the node's input, which Natron 2.5 lost. #2539 #3280
- Python: a PyPlug exported by Natron 2.6 or later that is given to NatronRenderer as its script sets its callbacks by function name only, from its script and from the `createInstanceExt()` of its extension module, as an installed one does; a PyPlug exported by Natron 2.5 still runs its callback expressions, and its Tracker keeps the values of Natron 2.5. #3102
- Python: a menu entry that `addMenuCommand()` registers a second time with the same menu path runs its function, instead of doing nothing, and keeps the shortcut the user set in the Shortcut Editor after a restart. #3283
- Python: an afterRender callback that raises, or has the wrong signature, makes the render fail (NatronRenderer exits with status 1). #2184
- Python: the functions that edit Roto items, create, rename or reset tracks or start a tracking, `AnimatedParam.setInterpolationAtTime()` and `ParametricParam.setCurveColor()` raise `RuntimeError` when they are called off the main thread, e.g. in a render callback, instead of editing the items under the renders. The parameters of shapes (e.g. `BezierCurve.setOpacity()`), `Roto.getItemByName()`, `getBaseLayer()`, `Effect.getParams()`, `Track.getParams()` and `natron.getSettings().getParams()` can be used on any thread. #2523 #3306
- Python: `natron.getInstance()`, `natron.getGuiInstance()`, `natron.getActiveInstance()`, `App.loadProject()`, `App.newProject()` and `Effect.getContainerGroup()` return the object bound as `app1`, `app2`... (and `app`), so `app = natron.getInstance(0)` in a script no longer breaks the expressions of the project. #3297
- Python: `app.render(effect, ...)` and `GuiApp.renderBlocking(effect, ...)` render only a writer or a DiskCache node; another node, a Viewer or a group's Output node included, prints "Invalid write node" and renders nothing, in the single form as in the list form. #3306
- Python: with OpenSSL 4, the `ssl` module no longer has `PROTOCOL_TLSv1`, `PROTOCOL_TLSv1_1` and `PROTOCOL_TLSv1_2` (deprecated since Python 3.6): use `PROTOCOL_TLS_CLIENT` with `minimum_version`. #3085
- Python: creating a PyPlug with Read or OpenColorIO nodes no longer crashes Natron while previews are on. #3314
- Python: the NatronGui functions that change the user interface (the PyViewer playback, frame, input, operator, channel, proxy and view setters and `renderCurrentFrame()`, `app.moveTab()`, the file, directory and colour dialogs of `app`, `createModalDialog()`, `registerPythonPanel()`, `unregisterPythonPanel()`, and the PyTabWidget, PyPanel and PyModalDialog functions that change the layout or add widgets) raise `RuntimeError` when not called from the main thread, instead of driving the user interface from a render or Python thread. #3337
- Python: `natron.informationDialog()`, `warningDialog()`, `errorDialog()` and `questionDialog()` called from a render or Python thread no longer hang Natron when the main thread runs Python before the dialog closes. #3337
- Python: undoing a Python undo group no longer reverts the connections made after it. #2551
- Viewer: 8- and 16-bit images, alpha and mattes are displayed correctly (8- and 16-bit alpha looks brighter than in 2.5), and autocontrast (which ignores infinite and NaN values), gamma and wipes give the expected image. #1118 #1110 #1111 #1337 #1551 #1109 #2761
- Viewer: playback starts at the frame rate, Loop and Bounce play the right frames, J, K and L no longer hold it, a viewer with nothing to show plays instead of waiting at the first frame, and a playback restarted before its first frame no longer skips it. #2435 #2328 #1652 #2854
- Viewer: on macOS, the GUI also starts when no hardware-accelerated OpenGL renderer is available (e.g. in a virtual machine). #2128
- Viewer: a modifier key typed in a viewer no longer reaches its OpenFX interacts twice. #2867
- Viewer: after a dialog shown during a drag in the viewer, the overlays get the drag's pen up, then lose the keyboard focus, so a handle no longer follows the mouse until the next click. #2874
- Viewer: a viewer deleted during a drag in it is no longer rendered while it is removed. #3063
- Viewer: a playback started while the current frame is outside the viewer's range starts at the nearest end of the range (in Once mode, from past the end in the direction of play, it shows only that end). #2856
- Viewer: a seek during a Bounce playback that has turned around goes on the way the playback was going, not the way it started. #3089
- Viewer: "Display View 9" and "Display View 10" show views 9 and 10, not 7 and 8. #3018
- Viewer: the active view stays the same view when the project's views are reordered or another view is removed. #3108
- Viewer: the Rec.709 viewer curve is the same with 8-bit and float textures, and negative values show as 0 with float textures too. #3189
- Viewer: the overlays of the nodes above a node that passes its input through at another time are drawn at that time, not at the first frame that the node says it needs. #3239
- Viewer: Natron no longer hangs at quit, or when a viewer's render engine is destroyed, while the viewer is displaying a frame. #3109
- Viewer: the player shortcuts of a node graph go to another viewer when its last selected one is deleted; they did nothing until a viewer was clicked, and in a group's node graph they could crash. #3135
- Viewer: fix a hang with multi-threading off when a script changed a parameter while another render needed Python. #2700
- Viewer: a playback stopped right after a parameter change no longer shows, and caches, a black or older frame, and a playback started, or a seek made, just as a playback in the Once mode ends still restarts after a parameter change or a seek. #3355
- Node graph: "Duplicate Nodes" and "Paste Nodes" in the right-click menu make copies instead of clones, Group from selection (Ctrl+G) keeps the links between the selected nodes, and Edit > Undo names its steps; Clone Nodes, Group from selection, Expand Group and paste no longer crash or lose nodes when a node can't be copied, and the rename dialog (N) keeps the typed name. #1512 #1462 #2331 #2818 #2855 #2789
- Node graph: a backdrop keeps its size when its label changes and wraps its label, and the label editor changes the font, size, colour, bold and italic of labels. #626 #1807 #1883
- Node graph: in the Tab dialog, plug-ins with the same label in different subgroups of one group (e.g. G'MIC About) get distinct entries, and each entry creates its own plug-in. #2972
- Node graph: the Tab dialog opens faster with many plug-ins (e.g. G'MIC). #2966
- Node graph: a paste that stops on a missing plug-in pastes nothing and adds no undo step. #2294
- Node graph: each resize drag of a backdrop is its own undo step. #1744
- Node graph: a node dropped (Ctrl+drag) where several connections cross it is inserted into the nearest visible one, and a node dropped onto several nodes (Ctrl+Shift+drag) merges with the nearest one, not with an arbitrary one. #3047
- Node graph: without a wipe, only the arrow of the input that the Viewer shows is solid, and it is no longer faded. #2980
- Node graph: the Tab dialog opens at the mouse pointer with its list of nodes below it, on Linux window managers where they opened apart, and stays on the screen near its edges. #2982
- Node graph: a node created from the right-click menu goes where the menu was opened, not to the centre of the view. #2982
- Node graph: a node created from the Tab dialog goes where Tab was pressed, even when its entry is clicked in the list; the list is hidden when nothing matches. #2982
- Node graph: the rename field (N, and Rename in the Dope Sheet) opens over the node on Linux window managers that placed it in the middle of the window, and stays on the screen near its edges. #3187
- Node graph: Group From Selection and Expand Group change nothing when a node inside a group of the selection can't be created, and a paste is cancelled when the plug-in of a node inside a pasted group is missing. Before, the group was made without that node. #3213
- Node graph: a Group reports the pixel aspect ratio and the other output properties of its Output node, not of its first input. #2765
- Node graph: removing a tab that isn't the one shown, such as the graph of a deleted group or PyPlug, no longer switches its pane to another tab, and Undo after deleting a group or PyPlug works again. #3257
- Node graph: a project in which a Group's parameter was linked to a node deleted before the save opens again: the parameter keeps its value, and a warning tells which link was dropped. Undoing a node's deletion restores the links of other nodes to it. #2450
- Node graph: Edit > Paste of a single node with one node selected inserts it after the selected node, as a created node. #819
- Node graph: the expressions and links inside a pasted PyPlug or Group name the copies of the nodes pasted with it, and keep naming the nodes inside it; the links of a pasted tracker's tracks are restored, and a link that a paste can't restore shows the error log. #3029
- Node graph: the Reformat that Natron inserts for a pixel aspect ratio mismatch keeps an image whose format doesn't start at (0, 0) in place (with an openfx-misc whose Reformat has Keep Origin). #3205
- Node graph: Ctrl+Z of a rename after a Python script destroyed the renamed node, and closing the rename popup (N, also in the Dope Sheet) after its node was deleted, for example when Natron quits with the popup open, no longer crash. #3300 #3334
- Node graph: the undo group that a Python callback makes during the user's edit (for example `onInputChanged` when a node is connected) is part of that edit's undo step, in a Group's graph too. #3172
- Roto/RotoPaint: shapes and strokes render as in other compositing applications (linear feathers, blending modes inside the shape only, antialiased edges, soft brushes, Blur, Smear, Clone and Reveal with time offset, transformed source and earlier strokes in the foreground, Premultiply by the shapes' alpha, a working Mask input). #157 #2393 #2395 #2398 #2396 #2416 #2417 #2418 #367 #1792 #629
- Roto/RotoPaint: projects saved by Natron 2.5 keep their render, their Clone and Reveal strokes included (Downscale Filtering Supersampling). #2394 #2393 #2626 #3229
- Roto/RotoPaint: a value set on one of several selected shapes changes only that shape, pasted and duplicated items keep their values, Ctrl+Shift+drag with a paint tool sets the brush opacity, not its size, and Ctrl+click (Cmd on macOS) with a colour picker on picks instead of painting. #2543 #2626 #1813 #206
- RotoPaint, Tracker: the internal nodes keep the plug-in major version that Natron was written for, so that a new major version of an openfx-misc plug-in (such as FrameHold 2) doesn't change or break Clone and Reveal strokes and track markers. #2931
- Roto/RotoPaint: the Downscale Filtering menus of Clone and Reveal strokes and of the RotoPaint panel now have the Transform plug-in's options, order, hints and default, and follow the plug-in when it changes them; projects keep each stroke's option, and its keyframes, by option ID. #3030
- Roto/RotoPaint: a shape keyframe moved in the Curve Editor keeps the side of its feather. #2720
- Roto/RotoPaint: a shape's Life Time saved by Natron 2.0 to 2.3 loads as saved ("Custom" loaded as "To end"). #3057
- Roto: a selected shape no longer gets a copy of the node's expression, which printed a Python error at every evaluation. #3141
- Roto: after a move of a selected shape's keyframe in the Curve Editor, the node's parameter shows the moved curve at once. #3142
- Roto: a click on a corner handle of the selected points' box scales them, also where the handle lies on a point's feather bar. #2278
- Roto/RotoPaint: an operator animated from a blending mode to another operator renders each frame with its own operator. #3229
- Roto/RotoPaint: while a stroke is painted with the Natron 2.5 brush, the parts already painted no longer disappear when the colour has no blue or is black, and painting on an RGB image no longer fails. #3240
- Roto: the undo of Set expression, Clear expression and a group drag in the Dope Sheet gives the selected shapes their own values back. #2613
- Roto/RotoPaint: opening the properties panel again starts with no shape selected; the selection stays while the panel is closed, and a Dope Sheet group drag then moves the selected shapes. #3144
- Roto/RotoPaint: deleting a Roto or RotoPaint node, or closing its project, now frees its shapes and their internal nodes; they used to stay in memory until Natron quit. Renders no longer get slower as nodes are created and deleted during a session. The Curve Editor no longer leaks memory while it draws an expression curve. #3207
- Roto/RotoPaint: after the click that closes a shape drawn with the Bezier tool, a drag sets the tangents of its first point, the shape is finished on the release, and the viewer toolbar shows the selection tool; the feather bar of a feather point moved along an axis can be dragged; two separate drags of the same points, a drag and the nudges after it, or two clicks with Cusp or Smooth Points are separate undo steps; the Time Offset Mode menu of the Clone tool has its own label and tooltip, and the tooltips of its options are no longer swapped. #653 #3277
- RotoPaint: the Clone tool clones the painted image (the foreground) by default; strokes of older projects keep their source. #2485
- RotoPaint: the default brush spacing is 0.05 of the brush size (0.1 before): new strokes are smoother and end up to one spacing longer. #3298
- Roto: a project also selects its saved strokes again, and a saved layer alone, as it was saved; projects of Natron 2.5 still load a selected layer as 2.5 did (its shapes), and now also select a stroke saved in their selection, which doesn't change their render. #2455
- Roto: in a project of Natron 2.5, the selected shapes get the expressions of the Roto node's parameters, which they followed in 2.5; with no shape selected, the error log says that such an expression is not kept. A script written for Natron 2.5 that sets the shape it just made through the Roto node's parameters still does so, until the script returns or the selection changes. #3156
- Roto/RotoPaint: with a perspective extra matrix (CornerPin, Tracker), the fill, the feather, the overlay and the hit tests of a shape agree (a Natron 2.5 project with such a matrix renders the fill that matches its feather), and shapes, paint strokes and open shapes transformed close to the line at infinity, or far outside the image, render correctly and in bounded time instead of crashing or running out of memory. #1942 #1943 #1954
- Roto: smoothing a point of a shape that has a transform keeps the curve in place, editing the first point of a shape at a new frame keys the whole shape, and the right tangent handle of a selected point is drawn when only its x differs from the point's. #3298
- RotoPaint: a Clone stroke over a transformed input no longer resamples the image twice. #2489
- Roto: undoing an edit made while the node rendered no longer loses later edits of the points. #2714
- Roto/RotoPaint: clipboard copies and PyPlugs exported by Natron 2.5 render as in Natron 2.5 (Premultiply by, shapes and strokes), as 2.5 projects already did. #2330
- RotoPaint: a Smear stroke's last dot lands on the end of the stroke, and its Write On / Write Off follow the length of the stroke, as for the other paint strokes. #3341
- Tracker: works without a viewer (NatronRenderer, Python), tracks that use pattern matching can be created and loaded, with Smooth above 1 the smoothed Transform and CornerPin include the first tracked frame, and rare crashes at the end of a tracking are fixed. #1256 #1949 #1941 #2772
- Tracker: Clamp means the same with Transform Type Transform and CornerPin, and the new Deringing limits the ringing of the sharp filters to the nearby source values. Both are copied to the exported node, which is the latest version of Transform or CornerPin. #2912
- Tracker: the Trackers of Natron 2.5 projects, PyPlugs and Python projects open as the obsolete version 1 of the Tracker, which renders as in Natron 2.5 (Transform 1 and CornerPin 1 inside and on export, without Deringing, Downscale Filtering or Extend Edges); new Trackers are version 2, with Transform 2 and CornerPin 2 (Clamp sets the negative values to 0, Deringing limits the ringing of the sharp filters). #2916
- Tracker: with Robust Model on, the Transform and CornerPin solve iterates as intended and down-weights outlier tracks further; the Fitting Error is the RMS of the track errors (half the distance to the model) in pixels, weighted as the robust solver weights them when Robust Model is on (it was NaN, too small, or half of today's value in some solves); a track without a position no longer gives a NaN transform. #3055
- Tracker: `Tracker.stopTracking()` right after `startTracking()`, and a second click on Track Forward or Track Backward, stop the tracking. #3055
- Tracker: the Fitting Error of new Trackers is the distance in pixels between the tracks and their reference points moved by the solved Transform or CornerPin (it was about half of it), and their Warn If Error Is Above defaults to 2 pixels; the Trackers of Natron 2.5 projects and PyPlugs report the Fitting Error of Natron 2.5.0 and keep its default, so that they warn as in 2.5. #3079
- Tracker: deleting a Viewer while tracking from it no longer crashes Natron; the tracking goes on without it. #3133
- Tracker: tracking no longer leaks memory at every tracked frame. #2887
- Tracker: Reset to default of the Transform center and the CornerPin From and To points gives the plug-in's default in pixels, not the normalised value, and the points of Natron 2.5 projects, copies, presets and PyPlugs keep their values. #3212
- Tracker: renaming a track to a name that, made script-friendly, is another track's name is refused. #3190
- OpenFX host: superseded versions of the bundled plug-ins are hidden with the standard "obsolete" property, so mixing the 2.5 and 2.6 plug-in bundles shows about 50 old versions in the menus (Preferences > Plug-ins can enable one again); plug-ins that only support the Retimer context are no longer loaded. #1491 #171 #1418
- OpenFX host: Natron follows the OpenFX 1.5.1 specification much more closely, which may change the behaviour of some third-party plug-ins; the Transition parameter of transitions is clamped to 0-1 in existing projects. #1385 #2463 #2529 #1992 #87 #2734 #2831
- OpenFX host: the viewer overlays get the keyboard focus whenever the viewer has it, also when they appear while it has it (in the active window). They lose it when their viewer is deleted, never in the middle of a drag. #2867
- OpenFX host: an interact gets pen and key actions only after its GainFocus: no hover pen motions while a field is being edited, and no keys from other panels. #2748
- OpenFX host: a custom parameter interact keeps the aspect ratio that its plug-in asks for (`kOfxParamPropInteractSizeAspect`) when the settings panel is too narrow for its preferred size, and never goes below its minimum size. #2867
- OpenFX host: follow OFX 1.5.1 for the statuses of purgeCaches and syncPrivateData, the setable fielding and invalid field orders, the field of images from fielded clips, the default frame-varying flag, output clip image handles, interacts whose draw failed, interacts slaved to parameters, default parametric curve colours, custom parameters with an interact, the type of parameter instances, effect handles that are not effects, and duplicate plug-ins in two plug-in path entries. #1385
- OpenFX host: the undo of Restore Defaults tells the node (an OpenFX plug-in) and the project about the values it restores. #2788
- OpenFX host: the normalised default of a 1D size or position in Y is scaled by the project's height, not its width; projects saved by Natron 2.5 keep their values. #3037
- OpenFX host: a plug-in that passes a wrong parameter, parameter set, clip, image memory or interact handle to the host gets an error status instead of crashing Natron. #3198
- OpenFX host: effects of the General context that don't set their own frame range get the OpenFX default, the union of their connected non-optional inputs' ranges, infinite when there are none. Optional inputs, such as a Mask, no longer count there. In every context, an infinite input makes the default range infinite, whatever its place. Natron's own nodes (JoinViews, Roto, RotoPaint, Groups and PyPlugs) follow the same rule: masks no longer extend their range, and a node whose first input isn't connected no longer gets an infinite one. #3011
- OpenFX host: renders no longer hang when the multi-thread suite threads of an Unsafe plug-in render another node of the same plug-in, when an Unsafe OpenGL node is upstream of a FullySafeFrame effect in an OpenGL render, when a parameter changes during an OpenGL render, or when NatronRenderer renders many Write nodes at once. #2697 #2687 #2701 #2556
- OpenFX host: node previews are thumbnail renders (OpenFX 1.5.1 `kOfxImageEffectPropThumbnailRender`), so that a plug-in may draw a simpler preview; no bundled plug-in does. #1385
- OpenFX host: the keyframes of a view parameter follow their views when the project's views are reordered, renamed or removed, and undoing the change restores them; the View menu of OneView no longer adds a keyframe when the views change. #3101
- OpenFX host: the threads that a plug-in starts with the OpenFX multi-thread suite fetch the image of the view and proxy level being rendered, not the left view at full size. #3239
- OpenFX host: overlays no longer read a deleted viewer's freed memory: a plug-in that reads its interact's viewport properties outside the interact actions, and RotoPaint's Smooth, Cusp and Nudge actions, no longer get garbage, hang or crash after a viewer is deleted, or before any viewer drew the overlay. #2753
- OpenFX host: a plug-in that declines Natron when it is first used is no longer loaded again at every launch, and the plug-in cache is written even without a writable temporary folder (a failure to write it is reported in the error log). #3281
- OpenFX host: in the general context, unconnected inputs no longer count in the default region of definition, and an effect with no connected input gets the project window. OpenFX plug-ins are no longer rendered with a required input unconnected (in Write nodes, previews and Python renders), as the specification requires: such a render fails, with a message naming the input. #3281
- OpenFX host: no crash when a plug-in deletes the default control points of a parametric parameter or sets a non-finite one, sets a NULL string on a String or Custom parameter, posts a message without a type or a format, or releases an image on another thread than the one that fetched it; a plug-in whose time domain action fails gets the default frame range; an invalid output frame rate is ignored with a warning, and a NaN frame rate or pixel aspect ratio no longer discards the plug-in's other clip preferences. #3289 #3326
- OpenFX host: a parametric curve without control points is the identity, as the specification says, not 0: projects with such a curve render differently. #3289
- OpenFX host: the background interact of a parametric parameter is drawn at the current frame, not at frame 0, the parameter interacts are drawn again when the frame changes, and an interact that swaps the OpenGL buffers in its Draw action no longer makes the viewer or the curve repaint without end. #3350
- OpenFX host: a plug-in's changes to the slider increment and the number of digits of a double parameter show in the parameter's UI, and `clipGetRegionOfDefinition` returns `kOfxStatFailed` when the region of definition of the node upstream failed (for example a Read node with a missing file), instead of an empty region. #3353
- OpenFX host: the parameters that a plug-in sets in the actions of its overlay or parameter interacts are evaluated once the action has returned, as in its other actions. #2479
- Read/Write: Read and Write nodes save the major version of their decoder or encoder, so a project renders as when it was saved. #1681
- Read/Write: a Write node writes its files only when it is rendered itself, not when it is upstream of the one rendered or shown in the Viewer, and a render to a video file no longer stops partway. #815 #1785 #248
- Read/Write: a `#` in the name of a video file or of a folder is no longer replaced by the frame number; negative frames are written as `-005` (Natron 2.5 wrote `00-5`, so renders of negative frames get new file names). #848 #693 #1511
- Read/Write: a preset load or an Undo tells the plug-in only of the values that changed. #3134
- Write: a parameter set while a Write node renders (by a render callback or a Python thread) no longer aborts the render, which writes every frame; the frames that start after the change use the new value (in the Natron application, once none of the frames of its nodes is rendering), and a value set on the Write node itself, or on a parameter that it follows, is set when its render ends. #2480
- Read/Write: a new file name keeps the decoder or encoder chosen in the menu when the new file's extension offers it, instead of going back to Default. #3256
- Read/Write: changing the file of a Read node while its preview renders no longer fails the preview, nor leaves a "Decoder was not created" or "Unknown failure reason." error on the node; changing it to a format that its decoder doesn't read, or deleting the Read node, while it renders no longer crashes Natron; a file change of a Write node during a render to disk applies when the render ends, and every frame is written with the settings that the render started with. #3184 #3314
- Preferences: Restore defaults and Discard work and never delete the settings file; the OpenColorIO configuration can be a built-in one (e.g. `ocio://default`); the "Sony Vegas" OpenFX host name is now "VEGAS Pro"; the switches of Preferences > Plug-ins need no restart, except enabling or disabling a plug-in. #1728 #1538 #1261 #841 #1666 #2641
- Settings panels: each value typed in a field and committed with Return or the focus out is its own undo step; a value typed in a numeric field is no longer lost after a cursor key; Ctrl+Z after Return undoes the edit, not the field's text; leaving a multi-line text field commits nothing when its text didn't change; a formula typed in one dimension's field no longer changes another dimension's expression. #2858
- Settings panels: a field that shows its expression commits nothing when it wasn't edited (#2790), and editing that expression sets it. #2793
- Settings panels: after Return in a parameter's field, the mouse over a viewer or a panel gives it the keyboard focus again. #2867
- Preferences: the first opening is faster and uses less memory with many plug-ins; the Plug-ins page's checkboxes are drawn by the Qt style, and the arrow keys and Space move between them and toggle them. #2966
- Settings panels: a right-click in a numeric field, or a switch to another application, no longer commits or loses an expression being typed in it; editing continues when the focus comes back. #2842
- Preferences: Restore Defaults no longer shows the GPU settings that the machine has no device for, nor enables the Windows-only preferences on macOS and Linux. #3196
- Preferences: Appearance colour changes no longer queue one restyle of the whole application per move of the colour selector, the timeline, curve editor, dope sheet, slider and Script Editor colours apply at once without a restyle, and the other colours apply about three times faster with the Preferences window open. #3252
- Preferences: a change of the Expression colour applies at once. #3262
- Preferences: the Script Editor's Current Line Color preference is used. #3262
- Preferences: "use the new default appearance" at startup resets the colours and keeps them at the next launch. #3262
- Preferences: a GPU device chosen in the Preferences that is gone no longer reports that the default device renders while the other chosen devices do. #2915
- Settings panels: quitting, closing or resetting the project with a value typed in a parameter's field, without Return, no longer crashes. The value is set first, and is part of the saved project. #3239
- Settings panels: Unlink, Declone and Reset to default no longer enable a parameter that the plug-in greyed out; a page that an OpenFX plug-in or a Python script hides no longer shows its tab, and a page that a plug-in hides keeps its enabled state; inside a locked PyPlug, the parameters of a node stay read-only when its settings panel is rebuilt. #3272
- Settings panels: with "Value increments based on cursor position" off, the numeric fields step by their increment (the plug-in's, in pixels for a normalised parameter; 0.1 f-stop for the viewer's gain; 0.01 in the colour selector), and Control+arrow steps by a tenth of it in integer fields too. #3350
- Settings panels: a Save or Close of one project no longer commits a numeric field's edit kept in another project's floating settings panel. #3128
- Build/packaging: macOS packages need macOS 14 (Sonoma) or later, and run on Apple Silicon and Intel Macs. #1347 #1662 #1976
- Build/packaging: Linux packages are portable archives for x86_64 and aarch64 that need glibc 2.34 or later (RHEL/Rocky/AlmaLinux 9, Debian 12, Ubuntu 22.04 and later), with a script that adds Natron to the desktop. #1343 #1344 #1515 #1661 #1587
- Build/packaging: Windows packages for x86-64 and, new, native ARM64; `Setup.exe` and the portable zip are separate downloads, and Setup refuses to install over a Natron 2.5 folder; long paths work where Windows allows them; plug-ins are also looked for in `Common Files\OFX\Natron`. #1197 #1552 #1948 #2064 #1912 #2229 #2039 openfx#339
- Build/packaging: Python 3.11 on macOS and Linux and Python 3.13 on Windows (the VFX Reference Platform CY2027 version, instead of MSYS2's Python), with Qt 5.15 and PySide2 5.15.19; Qt includes KDE's Qt5 Patch Collection (fixes backported from Qt 6) on every platform; Python 2 is no longer supported. #1227 #1322 #985 #2003 #3149 #3017
- Build/packaging: FFmpeg 9.1, OpenImageIO 3.2.3, ImageMagick 7.1.2 and Mesa 25.0.7 (Shadertoy's CPU rendering) on every platform. #2644 #2645 #2622 #1974
- Build/packaging: the Breakpad crash reporter is removed. Natron's source code is GPL 2.0 or later, and its binary packages are distributed under the GPL 3.0 as a whole; every package has a SOURCES.txt that says where to get the source code of everything it contains, and Shadertoy carries Mesa's complete licence. #1904 #2553 #2366 #2181
- Build/packaging: macOS: the DMG is no longer ad-hoc signed, so macOS opens it once downloaded (the app still needs "Open Anyway" on first launch). #3013
- Build/packaging: the corresponding source of the packages is also published as GitHub release assets, before the packages, next to SourceForge. #3100
- Build/packaging: the bundled OpenColorIO configurations, natron and nuke-default, are distributed under the BSD 3-Clause license, which the About window shows. #3090
- Build/packaging: openfx-gmic, G'MIC and CImg are listed under the GPL 3.0, and the macOS and Windows source archives list the libraries that plug-ins link statically. #3228
- Build/packaging: on x86-64 (Linux and Windows), Natron and its plug-ins need a processor with SSE4.2 (x86-64-v2): most processors since 2009–2011; Intel Core 2, AMD Phenom II and older, and the first Atoms are no longer supported. Windows 10 is still supported. On an older processor, Natron now says so at start-up and exits instead of crashing. The installation guide explains how to check a processor. #2954
- Build/packaging: the bundled libraries get their security fixes (giflib 6.1.3, poppler 26.12.0, pango 1.59.0, curl 8.24.0, PCRE2 10.50, ImageMagick 7.1.2-38, librsvg 2.63.5, OpenSSL 4.1.1, and patched LibRaw, OpenJPEG, libsndfile, libxml2 and gdk-pixbuf); poppler is built without its PDF-signature backends (GnuPG, NSS); the macOS packages no longer bundle OpenColorIO 1. #3085 #3347
- About window: the Changelog tab and the third-party components' README are formatted Markdown with clickable links, instead of raw text, and the window is modal. #3283
- Animation curves: the tangents of Smooth, Catmull-Rom, Linear and Cubic keyframes no longer depend on the order they were set, and Cubic is a cubic spline: curves made by scripts, PyPlugs and Python projects change, as does a curve of an older project when one of its keyframes is edited. #2462
- Animation curves: setting many animation keys or parametric control points (from Python, by loading a `.py` project, from an OFX plug-in such as Sampler, or with the interpolation commands of the parameter menu, the Curve Editor and the Dope Sheet) no longer slows down quadratically. #3203
- Animation curves: the Interpolation menu of a parameter reports its change, as the Curve Editor and the Dope Sheet do: the parameter's `onParamChanged` callback and the plug-in's instance changed action run once after it. #3203
- Cache: the RAM cache is trimmed in steps under memory pressure instead of being emptied, the image cache stays within its limit when the images in it grow, "System RAM to keep free" defaults to 10 % instead of 20 %, and a DiskCache node set to "Project frame range" follows changes of the range. #2625 #2226 #1843 #1812 #2773
- Cache: deleting a node no longer removes the cached images of an identical node created after it, which then had to render them again. #3232
- Cache: two projects whose nodes have the same names no longer remove each other's entries from the Viewer cache and the DiskCache cache, which are kept across sessions. #3232
- Cache: a disk cache file that can't grow on a full disk no longer leaves Natron unmapping memory it doesn't own, and cache files without a mapping are closed. #3033
- Color management: a Natron 2.5 project opens with the OpenColorIO configuration of new projects (2.5 used blender by default, which is no longer bundled: a warning says how to get it); a change of the configuration in the Preferences applies to new projects without a restart, as long as no Read, Write or OpenColorIO node was made in the session. #3083
- Command line: an argument that contains `-o` (such as `2026-out.exr`, or a project in a folder named `a-old`) is no longer taken as the `-o` option, and no longer makes Natron refuse a later `-o`. #3205
- Command line: `Natron -v`, the About window and saved projects report the commit and branch that Natron was built from. #3113
- Curve Editor, Dope Sheet: undo restores the keyframes exactly, a double click adds a keyframe, and trimming and scaling clips follow the mouse. #2326
- Curve Editor, Dope Sheet: the undo of a move or a scale in the Curve Editor of a Roto shape's keyframes gives back every keyframe and its points. #2720
- Curve Editor, Dope Sheet: a new or closed project clears their undo history. #2823
- Curve Editor, Dope Sheet: each drag of keyframes, derivatives, clips or the selection box, each move, scale, trim or slip, and each use of a keyframe's value fields is one undo step (Escape there leaves none); Undo or Ctrl+Z after a script deleted a node or a parameter that they edited no longer crashes (their undo history is emptied); a parameter removed by a script or in the Manage User Parameters dialog no longer leaves its row behind, and a node whose settings panel was rebuilt or created closed no longer gets a second row. #3295 #3300
- Documentation: new User Guide pages answer the questions users ask most (Viewer size, Roto masks, rendering, decoders, black or unplayable videos, delivering ProRes, H.264 or GIF, mattes without a green screen, retexturing with UV passes, motion graphics) and describe the filtering of the transform nodes; the plug-in reference describes the plug-in versions that 2.6 ships; the online documentation has a new theme, with light and dark modes. #2712 #2810 #2864 #2829 #2817
- Documentation: a "Panes and panels" page in the User Guide (pane menu, layouts, Script Editor, histogram, Project Settings, Shortcut Editor); the stereoscopic compositing page covers per-view files, viewing stereo, the review nodes and one-view corrections; the readers table lists `.j2c` and `.jph` for JPEG 2000. #3042
- Documentation: the HEVC tutorial describes WriteFFmpeg's hardware encoders (VideoToolbox on macOS; NVENC, AMF and QSV on Linux and Windows; Media Foundation on Windows). #3042
- Documentation: the node groups of the Reference Guide, online and in Natron's Help menu, list every node: of two nodes with the same label, such as Noise and NoiseCImg, one was missing. #3186
- Documentation: the colour-management guide and the tooltip of the OpenColorIO configuration preference explain that the Read, Write and most OCIO nodes have their own configuration, defaulting to the global one, and what changing either does to saved colorspaces. #3220
- Documentation: the node and Preferences help pages that Natron opens in the browser use the colours of the documentation, in light or dark mode, and load no scripts from the Internet. #2839
- Dope Sheet: a drag of a group's clip moves the keyframes of the nodes of a group inside it once, not twice. #3159
- Dope Sheet: dragging a group's clip moves the keyframes of the Roto and RotoPaint shapes inside it (the selected shapes, or all of them when none is selected), their points' keyframes included, and each shape keeps its own animation. Redoing such a drag no longer merges keyframes that were exactly the drag distance apart. #3144
- File > New Project Version never overwrites an existing version: it saves the version after the newest one, with as many digits as the current one, and asks for a file when the project was never saved. #3295
- File > Open Recent lists each project once, also a project reached through a symbolic link or spelled with another case on a case-insensitive volume. #3295 #3300
- File dialogs: "Relative to" a project path defined through another one (such as `[Project]/shots`) gives a path relative to that folder, and such a folder is a bookmark; an unsaved project no longer offers the paths defined through `[Project]` there. #3123
- File dialogs: a dialog opens in the home folder when it has no remembered folder, a name typed without a folder goes into the folder shown, and the extension of the chosen format is added or replaces the old one. #825 #1534 #1539 #1744 #1883
- File paths: a file path that is a project path variable alone, such as `[Project]`, is now the variable's folder; it was taken as a file named `[Project]`. "Make relative to project" no longer drops characters from a path whose folder name only starts with the project's folder name, and on Windows it keeps a file on another drive absolute. #3124
- GPU rendering: software OpenGL renderers (llvmpipe, Microsoft Basic Render, Apple's) render plug-ins only with `NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1`; plug-ins that can't render on the CPU are not listed when none of their GPU APIs has a device (nodes of them in a project still load, and render once a device is found), and say why they can't render; a plug-in that can also render on the CPU does so when OpenGL is turned off for it, unavailable or fails, as does a GPU render that runs out of memory. #1984 #2083 #2134 #1945 #2151 #2742 #2780 #2641
- GPU rendering: a frame's threads no longer wait for each other while one of them creates a GPU queue, and a frame whose threads fail to create a queue together counts as one failure of the device. #3205
- GPU rendering: an OpenCL render that compiles its kernel after Clear All Caches (a Write node, a background render) no longer fails. #2915
- GPU rendering: the OpenGL renderers found at startup are printed in release builds, and `NATRON_GPU_RENDER_LOG=1` also prints the OpenGL renders. #2915
- GPU rendering: the GPU memory and the OpenGL textures of a render, and the system memory of the copies to and from the GPU, are kept for the next renders, up to 512 MiB per GPU, which saves an allocation per image and per frame; Natron gives them back on Clear All Caches, when the GPU preferences change, when the system is short of memory, and after a render that ran out of GPU memory, also for the contexts whose nodes were deleted. #3308 #3349 #3353 #3363
- GUI: with Qt 5, a short right-click no longer triggers the first item of a context menu (as in the node graph, where it opened "Create node"). Menus follow Qt 6's rule: mouse moves count only past the drag distance or after a few moves. #3197
- Images: an alpha-only image in a colour input has black colour channels, not its alpha (projects saved by Natron 2.5 keep the old look through the "Natron 2.5 Alpha to Color" project setting, which the Project Settings show only for them); the colour is no longer black after a Shuffle whose Output Layer isn't Color, and passing all the layers through a node no longer swaps or drops them. #2351 #2561 #2554 #1660 #2574 #2777 #2792
- JoinViews: after the project's views are reordered or a middle view is removed, each input keeps the node of its view. #3107
- Linux: a crash is no longer followed by a second crash that hid its report. #3314
- Linux: Natron no longer crashes at startup under `LIBGL_ALWAYS_SOFTWARE=1` on a computer with a GPU that Mesa lists and a Mesa older than 26.0.2: Mesa's entries for those GPUs are left out under that variable. #3363
- Masks: a project saved by Natron 2.6 keeps the checkbox of each mask, so that a mask set to None renders the same after the project is reopened; projects saved by Natron 2.5 keep Natron 2.5's rule. A script that sets a mask of a Natron 2.5 project to None unchecks it, and Export as PyPlug keeps the checkbox. #3088
- Masks: in new nodes, the Mask Channel of an alpha-only mask selects alpha by default (the mask had no effect, e.g. in EdgeBlur). #1685 #2285
- Masks: a mask channel reset to its default (Reset to default, Restore Defaults, also while the Viewer renders) on an alpha-only input stays the alpha channel when the input becomes RGBA (it became the red channel). #3098 #3205
- Masks: in a project saved by Natron 2.5, an alpha-only or RGB mask left at its default channel masks the node out again, as in Natron 2.5: the node outputs its input (B for KeyMix 1). The mask's channel becomes None, with its checkbox checked. New nodes still default to the alpha. #3059
- Menus: when a menu's selected option is missing (a layer that its input no longer has, or a project saved with an option that the plug-in removed), the plug-in gets the menu's default instead of another option, and the option is selected again when it comes back. #3161
- Menus: a plug-in's layer menu with a "New" entry can create a plane on a node that has no output layer menu, and the new plane is selected in that menu. #2866
- Menus: two plug-ins with the same label in the same plug-in menu keep their suffix ("OFX", "CImg", "OIIO") also when a plug-in with that label is in another menu. #2966
- Missing plug-ins: a copy of a node whose plug-in is missing, pasted after a rename of a node that its links or expressions name, keeps them. #2512
- Missing plug-ins: placeholder nodes and the nodes of plug-ins that can't render on this machine are shown disabled from the moment the project loads, with an error badge that says why (for a plug-in that is installed but not loaded, the reason and the GPU APIs that this host lacks, instead of "not installed"), and pass their input through instead of failing the render. #2739 #3331
- NatronRenderer: a render fails when an upstream node is in error (e.g. a Read with a missing file and "On missing frame: Error", the default; choose "Black" for black frames) instead of using a black input, and NatronRenderer exits with status 1 when a render or its script fails and prints each message of the error log once. #1602 #1131 #1656 #1599 #1276 #817 #2639
- NatronRenderer: started without `LANG` or `LC_ALL` (in a container or on a render farm), Python scripts no longer raise `UnicodeEncodeError` on non-ASCII file names or output: Python uses its UTF-8 mode under the C locale, as the `python` executable does, and `PYTHONUTF8` is honoured. #3356
- NatronRenderer: a node destroyed from a Python script just after a render (`Effect.destroy()`) is destroyed at once, instead of staying, with a thread, until Natron quits. #3287
- Node documentation: plug-in descriptions use CommonMark Markdown, so some Markdown renders differently (`_text_` is emphasis, not underlined). #1522 #1694
- OneView: a renamed view stays chosen. #3107
- OpenColorIO: the natron configuration accepts the colorspace names of Natron 2.5's blender and nuke-default configurations that have the same transform (sRGB, rec709, nuke_rec709, Cineon, AlexaV3LogC, SLog3...), so 2.5 projects that use them render the same. #3090
- OpenColorIO: the default configuration is now *natron*, a minimal configuration; *nuke-default* is still bundled. *blender*, the default of Natron 2.5, is no longer bundled: it is a separate download, and projects made with it need it. If the preferences select a configuration that is not installed, Natron keeps that choice and says at startup how to install it (NatronRenderer in one line). #3137 #3184
- OpenColorIO: a project saved by Natron 2.5 or earlier under its default blender configuration, opened under another configuration (such as the default one), gets for its colorspaces saved as roles of blender (color_picking, compositing_log, color_timing...) the colorspaces that these roles named in blender, where the configuration in use gives the role another colorspace, so that it renders as in Natron 2.5; the load lists them, marks the project modified, and warns about the colorspaces that the configuration in use doesn't have. #3261
- OpenGL: when all OpenGL contexts are busy, only the nodes downstream of a node that needs OpenGL fail without an error message; the other nodes of the frame report their errors. A message or question that a plug-in posts from a render thread, during an OpenGL render, or while it is detached from an OpenGL context, goes to the error log instead of a dialog. #3336
- Panes: floating windows, maximized panes and tabs dropped on a pane behave as expected. #2086 #2104 #2327 #2610
- Panes: a tab dropped near the left or top edge of a pane goes into the new pane on that side, not into the old one, and a tab dropped on an empty pane goes into it. #3022
- Panes: the tab bars of the panes and of the settings panels always show scroll arrows when their tabs don't fit, instead of sometimes cutting the last tabs off, and dragging a tab that the arrows cut off moves it. #3283
- Parameters: a parameter that doesn't animate no longer gets keyframes: keyframes saved on it are dropped when the project loads; an undo, Unlink or Reset to default no longer makes a layer menu that was never set (e.g. Shuffle's output layer) a chosen one, which the project saved. #2341 #2744
- Parameters: a value change no longer recurses forever (and crashes) when two dimensions of a parameter are linked to a parameter that is itself linked to a third dimension. #3031
- Parameters: a table no longer shows empty rows after its value gets shorter. #3107
- Parameters: Remove in a table removes the selected rows, also when the selection has gaps. #3108
- Parameters: quitting while a typed value or expression in a field isn't committed no longer crashes. #2850
- Parameters: Natron no longer crashes after a node is deleted following an edit of its parametric curves (e.g. ColorLookup) in its settings panel. #3340
- Parameters: a parameter linked to another one now animates when an expression is set on the other one, so that its node renders each frame. #3034
- Parameters: projects keep the normalisation of group copies of parameters of the deprecated OpenFX Normalised types, and "Reset to default" on such a copy gives the parameter's default. Parameters of these types no longer show as modified when they are at their default. #3161
- Parameters: the parameter dialog refuses a new script name that is already a Python attribute of the node, such as a method of Effect (getParam); a renamed parameter keeps its Python attribute, and its expressions keep working. A parameter named after such an attribute, which Natron 2.5 allowed, can now have expressions of its own, and the onParamChanged callback gets it as `thisParam`. #3207
- Precomp: a project file given through a project path (`[Project]/sub.ntp`) or as a relative path is found (it was looked up as typed); the render statistics (`-s`) of a Write whose file is `[Project]/…` are written next to its frames. #3097
- Progress panel: the Restart button renders the frames that are missing, and every frame of a finished task; with "Render in a separate process", it and `app.render()` render their own frames, not the Write node's frame range. #3279
- Projects: the rows added, edited and removed in the Views and Default Layers lists of the Project Settings can be undone; the undo of a view's removal also gives its nodes and view choices back. #3107
- Projects: the views of the Views list can be reordered by drag and drop, and the new order can be undone. #3108
- Projects: a file parameter set to an absolute path in the project's folder, or in the folder of one of the project's own project paths, is saved through that project path (`[Project]/…`), so that the project still finds the file when it is moved to another folder or computer. Copies of the project saved elsewhere keep finding the project's files. #3097
- Projects: projects whose folder, or whose files, are reached through a symbolic link keep their files relative to `[Project]` when saved, as written (a link to a version folder stays a link). #3097
- Projects: Natron 2.5 and earlier can't open the projects saved by 2.6, in any format (binary, "Text (XML)" or Python), nor nodes copied from 2.6, its node presets or the PyPlugs it exports. #1754 #1056 #2995 #3180 #2411
- Projects: saving no longer writes a damaged file when another save of the same project runs (e.g. on a render farm), loading never saves the project, load errors go to the Project Errors Log, and Restore Defaults and Undo in the Project Settings work (Undo no longer applies a closed project's settings to the next one). #1590 #2444 #1642 #2787 #2812
- Projects: the "BT1886" LUT of the project settings is BT.1886 (it behaved as "Linear"), so projects saved with it may render differently. #1117
- Projects: a change of the views that is not a user edit (Restore Defaults, the views that a Read node adds, the stereo setup, Python) now reaches the nodes. #2788
- Projects: a saved project names no folder of the machine that saved it when its files are in its folder: `[Project]` is left out, `[OCIO]` unless it is the project's own, project paths inside the project's folder are saved as `[Project]/…`, and installed PyPlugs' scripts and icons by their file names. Simplify uses a project path defined through another one, such as `[Project]/shots`. #3206
- Projects: restoring a project whose open panels include a Dot no longer crashes. #3260
- Projects: a restored Viewer keeps its zoom and its projection, and Viewers inside groups get their settings back. #3260
- Projects: the open settings panels keep their minimized and hide-unmodified states; a project saved just after it is loaded keeps its Script Editor input; histograms keep their names and panes; Python panels are matched by label first, so each gets its own parameter values. #3260
- Projects: a project keeps the value of a parameter whose plug-in changed only the letter case of its name (e.g. G'MIC Blur [Depth-of-Field]'s type), and of a StrChoice option whose ID changed only in letter case; a PyPlug that names such a parameter restores its value too, with a warning in the error log. #2963 #2986
- Projects: an auto-save that fails to restore is renamed `<name>.failed` and no longer offered at every start; answering No to the auto-save question keeps these files. #1744
- Projects: a `.ntp` file whose content is a Python project is no longer run when it is opened; Python projects must have the `.py` extension, and saving a project as Python to another name fails. #3214
- Projects: a project keeps a parameter value that was the default of the previous project format. #3212
- Projects: loading a project no longer says that a layer "does not exist" when it is only missing until the node's input is connected. #3212
- Projects: when a plug-in changes a parameter while a project loads, the project is marked modified, and frames cached with the old value are no longer used. #2705
- Projects: a change marks the project modified at once, the graph edits of Python's `Effect` (connecting, renaming, moving, deleting nodes) included: closing, reloading or quitting right after a change, or during a playback, asks whether to save it. Closing a project that was loaded while one of its nodes rendered no longer asks to save changes that nobody made. #3294
- Projects: a project loaded while a layer menu's input lacks the selected layer keeps that layer selected, as when the input loses it, for the plug-ins whose layer menus keep a missing layer: openfx-misc's Copy, Shuffle, IDistort, STMap, Premult, Unpremult and VectorBlur. A Natron 2.5 project that got another layer at the load (the saved index) now shows the plug-in's error until the input has the layer again. #3246
- Rendering: with "Number of render threads" at 0 (the default), the render thread pool is sized at launch as documented, min(hardware threads, RAM / 3.5 GiB), and not only after the preference is changed: machines with less than 3.5 GiB of RAM per hardware thread now start fewer render threads. #2885
- Rendering: a render that doesn't respond to an abort is now reported for every render, not only the Viewer's current frame: in a dialog for the Viewer (current frame, playback, paint strokes), in the error log for the others and in background mode. #2886
- Rendering: stereo and multi-view renders no longer mix up the requests of the views of one frame. #3034
- Rendering: a stop or a parameter change made just as a render, playback or tracking step finished no longer aborts the next one, or keeps it from ever starting. #3054
- Rendering: a node with Enable Lifetime renders with its plug-in's clip preferences (components, premultiplication, frame rate, format) inside its lifetime even when the project was saved, or its metadata last computed, at a frame outside it. Such a project may render differently, inside and outside the node's lifetime. #3246
- Rendering: enabling a Group or a Write node gives the nodes inside it, such as a Write node's encoder, their plug-ins' clip preferences, instead of the default metadata computed while it was disabled. #3246
- Rendering: a render that converts a layer to the color plane (e.g. a Blur of size 0 with a Source layer) no longer gives that layer where the color of the image it came from is asked, and a node whose Alpha feeds a mask no longer gives that Alpha, converted up, where its RGBA is asked: its RGBA comes from the cache, or is rendered. #3239
- Rendering: no more crashes or hangs at exit, when a project is closed, or when a node or a Group is deleted, while a render is still running or queued (the Viewer, Write nodes, NatronRenderer, after `natron.quit()`), nor at the exit of NatronRenderer when the plug-in path named a directory twice. #3238
- Rendering: two inputs of a node that read the same node (A and B of a Merge, Source and Mask) no longer lose part of their image; a transform that Natron concatenates into one input of a node, and that another input reads as a mask, no longer gives a black mask; tracking a node into which a transform is concatenated, while the node also reads that transform's input, no longer misses pixels. #3343
- Rendering: a node no longer stops re-rendering after a Curve Editor drag with "Refresh viewer only when editing is finished", after a paste of control points to a parametric curve, or after an error while the project's paths were updated. #3340
- Rendering: a render, or a Python script's `get()`, no longer mixes the old and new values of a color, 2D or 3D parameter that a Python callback or another thread sets or keys at the same time. #3236
- Script Editor: scripts, their output and their errors, the output of the Python callbacks, the messages of `App.writeToScriptEditor()`, and Python pasted in the Node Graph or run by Python panels are shown as written (text that looks like HTML is no longer interpreted, as Natron 2.5 did; spaces, tabs and line breaks are kept), and the auto-declared variables keep their indentation. #3294 #3295 #3300 #3306
- Startup: Natron and NatronRenderer start faster with many plug-ins (about 0.6 s less with the G'MIC plug-ins). #2966
- Startup: Natron no longer crashes when the user ID has no entry in the password database (e.g. in a container). #3034
- Undo: an overlay drag is one undo step, undoing a value typed on a keyframe restores it, and Add Keyframe, Remove Keyframe and Clear animation of Roto shapes, and the deletion or paste of their keyframes in the Curve Editor, undo exactly. #839 #2321 #2725
- Undo: Edit > Undo reads "Undo Clear expression" after Clear expression. #3159
- Update check: works again, and tells users about a new stable release. #2611 #2601
- User parameters: group parameters can be edited (label, tooltip, page, Group As Tab), and keep the parameters in them. #129
- Windows: a render could lose the thread storage of an effect and crash or render wrong images; the thread storage also leaked handles for every knob, clip and effect. #2124
- Windows: when OpenGL doesn't meet the viewer's requirements, the message now says how to turn on the software renderer included with Natron, or that this Natron has none. #2877
- Windows: the software OpenGL renderer, Mesa 25.0.7 (llvmpipe) with its licence files, now also in the ARM64 packages (the installer's "OpenGL Software Renderer (FOR LEGACY HARDWARE ONLY)" component, or, with the portable zip, every DLL of `bin\mesa` copied to `bin\`), gives the viewer an OpenGL context, plug-in overlays included. #2920 #2847
- Windows: a debugger started by `NATRON_BACKTRACE_COMMAND` no longer inherits the bundled Python's `PYTHONPATH`. #3188
- Windows: the recursive mutexes of knobs and curves no longer leak memory and an event handle once they are destroyed. #3188
- Bug fixes, performance improvements.

### Plugins

- New OCIOColorSpace, OCIOLookTransform and OCIODisplay nodes default their colourspaces to the `scene_linear` role, as in other compositing applications (with a config without it: the config's `default` role, else its first colourspace). Before, they used the `reference` role, and failed with configs that lack it, such as the ACES configs. Their colourspaces, display and view are always saved in projects. OCIODisplay has a new version 2; version 1 is kept for old projects. (openfx-io#784)
- OCIO colourspace menus: the default entry comes from the node's own OCIO config; a reset on a config without the expected colourspace gives the default role. (openfx-io#801)
- OCIO plug-ins: the colorspace menus also list OCIO 2 named transforms, OCIODisplay's View menu follows the config's viewing rules, the colorspace parameters no longer animate (an animated one takes the value of its first key), and the new 2.0 versions clamp the mask weight to [0, 1]. openfx-io#354 openfx-io#544 openfx-io#625
- OCIO plug-ins: the GPU render is turned off while (Un)premult is animated. (openfx-io#677)
- OCIO plug-ins: a `/` in a colourspace or named-transform name no longer creates extra levels in cascading menus. (openfx-io#756)
- OCIO plug-ins: the error of an OCIO config that doesn't load stays visible after a parameter change (OCIOLogConvert: a warning). (openfx-io#756)
- OCIO plug-ins: the cascading colourspace and named-transform menus follow the config's `family_separator`. (openfx-io#780)
- OCIO plug-ins (new versions): (Un)premult leaves pixels whose alpha is 1 or more, infinite or NaN as the plain conversion, makes pixels with an alpha of 0 or less black, and keeps the alpha unchanged, as other OCIO implementations do; a transform that does nothing passes the image through unchanged; with (Un)premult checked, OCIODisplay's gain and gamma no longer change the alpha. (openfx-io#807)
- OCIOCDLTransform: corrected description of the saturation and of negative values. (openfx-io#756)
- OCIOCDLTransform: the error of a CDL file that fails to load stays after a parameter change that doesn't render. (openfx-io#780)
- OCIOCDLTransform: the File and CCC Id hints say that .cdl files are read too, and that CCC Id is optional (an ID or a 0-based index; empty: the first correction). (openfx-io#784)
- OCIOCDLTransform, OCIOFileTransform: new Working Space parameter. (openfx-io#803)
- OCIOColorSpace, OCIOCDLTransform, OCIOFileTransform, OCIOLogConvert, OCIOLookTransform: version 2 leaves the alpha channel unchanged, also in the OpenGL render. (openfx-io#756)
- OCIOColorSpace, OCIOCDLTransform, OCIOFileTransform, OCIOLogConvert, OCIOLookTransform and OCIONamedTransform: an Invert checkbox for (Un)premult, which uses 1 − alpha. (openfx-io#807)
- OCIODisplay: new Direction (Forward/Inverse) and Saturation parameters, and a "Matte overlay" channel view. (openfx-io#803)
- OCIOFileTransform: an empty File passes the source through in every render. (openfx-io#677)
- OCIOLogConvert: the Help button shows the config's description on one line, as the other OCIO plug-ins. (openfx-io#796)
- OCIOLookTransform: Append and Single Look are shown once a config that loads is set. (openfx-io#801)
- OCIOLookTransform: new Ignore Errors parameter (a look whose file is missing is skipped). (openfx-io#803)
- OCIOLookTransform: the help says where to download the film looks (the blender OCIO configuration) and how to use them. (openfx-io#813)
- OCIONamedTransform (new): applies a named transform of an OpenColorIO 2 config to RGB, keeping alpha, also in the OpenGL render. (openfx-io#730) (openfx-io#780) (openfx-io#801)
- Readers: a user edit of a parameter clears the error of the last render, so that hosts that don't render a failed node again render it once the parameter is fixed. (openfx-io#677)
- Readers: an RGB file read into an Alpha output gives alpha 1 in every reader (ReadPFM gave the red channel). (openfx-io#747)
- Readers, writers and OCIOLookTransform: the OCIO colourspaces and the look are always saved in the project, and new nodes take them from their own OCIO config. Natron 2.5.0 projects with default colourspaces open as modified. (openfx-io#801)
- Readers: when Proxy File is set, the scale of a proxy file that holds none is the ratio of the formats of the proxy and full-size files, not of their data windows, which a file may crop to its content. Saved projects keep their stored scale. (openfx-io#839)
- Readers: a Read whose file, image sequence or video was missing when it was set (for example footage downloaded after the project was saved) now finds its frame range, frame rate and Start Timecode, and guesses its File Colorspace, premultiplication and components, when the project loads with the files there. Before, it kept the reader's defaults (linear for JPEG files) and the frame range 1..1. A proxy file that was missing when it was set also gets its proxy scale then. (openfx-io#851)
- Readers and writers: converting between straight and premultiplied colors now divides by every alpha between 0 and 1, and leaves the color unchanged where the alpha is 1 or more, infinite or NaN. (openfx-io#828)
- Readers and writers: with Natron's default OCIO config, the FFmpeg reader and writer, WriteOIIO and ReadPNG default to "Rec 709 Curve" for Rec.709 files, DPX and Cineon outputs to "Cineon Log Curve", and Adobe RGB images are read as "AdobeRGB D65 Compatible Space". (openfx-io#822)
- ReadEXR: the layers of an EXR file are read as planes, and each view of a multi-view file is read. openfx-io#390 openfx-io#446
- ReadEXR: luminance/chroma EXR files (Y, RY, BY) are converted to RGB as OpenEXR reads them, also in layers and views, and files of luminance alone are read as grey (openfx-io#641).
- ReadFFmpeg: frame-accurate seeks and reverse playback in many more files (MPEG-TS and MPEG-PS, VOB, AVCHD, open-GOP HEVC, H.264 with intra refresh), the right frame rate and count for more files, damaged frames show the previous good one or fail, HEVC alpha and VP8/VP9 WebM alpha are read, 10-bit DNxHD and DNxHR no longer decode with black streaks on arm64, and new Start Timecode, File Info and Frame Info. openfx-io#432 openfx-io#424 openfx-io#336 openfx-io#426 openfx-io#634 openfx-io#206 openfx-io#662 openfx-io#266
- ReadFFmpeg: an Apply Film Grain switch reads AV1 and H.274 film grain without the grain when the decoder can export it, and Probe Film Grain shows in File Info which frames carry grain. (openfx-io#701)
- ReadFFmpeg: the decoders get the stream's packet time base, as in ffplay and the ffmpeg CLI (animated JPEG XL timestamps with libjxl, FFV1 damage messages, interlace detection of AVID Multiscope-2 MJPEG). (openfx-io#746)
- ReadFFmpeg: File Info and Probe Film Grain report H.274 film grain in H.264 with its own colour description as applied; whether the grain is applied is now read from the decoded frames. (openfx-io#746)
- ReadFFmpeg, WriteFFmpeg: the file extensions come from FFmpeg's own lists. Audio, music, subtitle and playlist extensions are no longer offered, and neither are format names used as extensions (e.g. `out.matroska`, `x.mpegts`, `x.yuv4mpegpipe`): rename such files. ReadFFmpeg also opens `.vob`, `.m2t`, `.m2v`, `.wmv`, `.dnxhr`, `.qt`, `.rmvb` and `.tod` files. (openfx-io#335)
- ReadFFmpeg: the usual colorspace names of a movie's metadata (e.g. sRGB) map to the current OCIO config's colorspace. (openfx-io#822)
- ReadOIIO: a grey file is grey, no longer Alpha (an older project that uses one as a matte may need Output Components set to Alpha); TIFF pages and GIF frames are no longer layers; faster proxies from MIP-mapped, JPEG 2000, JPEG and camera raw files; MinIsWhite TIFFs are no longer negative; AMaZE demosaicing of camera raw files on every platform; a file whose colour space the OCIO config doesn't name is read in the config's matching colour space, else in the one its bit depth suggests, with a warning (saved projects keep their File Colorspace). openfx-io#600 openfx-io#563 openfx-io#564 openfx-io#603 #2553 openfx-io#645 openfx-io#648 openfx-io#652
- ReadOIIO: at proxy scales, reads the reduced resolutions of JPEG, JPEG 2000 and HTJ2K files, centred on their pixels, and LibRaw's half-size image of Bayer and X-Trans RAW files (colour fringes at edges unless LibRaw has the half-size centring patch, as in Natron's builds); other RAW files are read at full resolution and downscaled (openfx-io#645, openfx-io#647, openfx-io#703, openfx-io#704).
- ReadOIIO: a two-channel layer without alpha read into Alpha gives 1, not its first channel. (openfx-io#750)
- ReadOIIO: a file that OpenImageIO can't open fails with its error instead of an empty image (openfx-io#641).
- ReadOIIO, ReadEXR: a layer of more than 4 channels is split into planes of at most 4 (e.g. `deep` and `deep.2`), which render; before, it rendered nothing (openfx-io#641).
- ReadOIIO: deep images (e.g. deep OpenEXR files) are read flattened (openfx-io#641).
- ReadOIIO: in proxy mode or a zoomed-out viewer, JPEG 2000 and JPEG files of odd sizes are also decoded at a reduced resolution (with Natron's OpenImageIO), and RAW files are no longer reopened at each such render to check their colour filter. (openfx-io#802)
- ReadOIIO: in Natron's packages, RAW proxy renders that read LibRaw's half-size image (Bayer files) have no extra colour fringes at edges; their LibRaw also centres X-Trans half-size images. LinearRaw DNG, Foveon and sRAW files have no half-size level any more (it was garbled). openfx-io#702 openfx-io#703 #2968
- ReadOIIO: JPEG 2000 files whose image doesn't start at the origin get the right format width and height (it was larger by the offset), a JPEG 2000 proxy render no longer decodes the full image when it opens the file, and an HTJ2K file keeps its image offset at reduced resolutions. openfx-io#73 #3266
- ReadOIIO and ReadEXR: the R, G, B, A of a named part of an EXR file (e.g. `rgba`, or `subimage01` in files written by WriteOIIO with Split Views,Layers) are the Color layer, and in ReadOIIO Color is the first option of Output Layer. (openfx-io#850)
- ReadPFM: a grey PFM file is guessed as RGB, not Alpha, as in the other readers. (openfx-io#750)
- SeExpr, SeExprSimple, SeGrain, SeNoise: the new versions (SeExpr and SeExprSimple 3.0, SeGrain and SeNoise 2.0) clamp the weight of the mask to [0, 1]; the `interp` values of `cpixel()` and `apixel()` give the filters of the help (projects that used them render differently). openfx-io#625 openfx-io#592
- SeExpr, SeExprSimple: the alpha of an 8-bit or 16-bit RGB input is 1 (it was the lowest non-zero value). (openfx-io#693)
- SeExpr, SeExprSimple, SeNoise, RunScript: in the general context, the frame range is the union of the connected inputs' frame ranges (masks excluded; an unlimited input makes it unlimited), also in hosts that follow the OpenFX default (which made it infinite, since all their inputs are optional). (openfx-io#727)
- SeExpr: the help of cpixel() and apixel() lists the interp filters with the labels and descriptions of the Filter menus. (openfx-io#805)
- SeExpr: `cpixel()` with a filter no longer gives NaN next to an infinite source pixel. (openfx-io#824)
- SeExpr, SeExprSimple, readers: render into the output components that the host chooses in the filter and generator contexts, instead of failing. (openfx-io#693)
- SeGrain: the noise is sampled as in the Grain node its presets come from (a real rotation for Irregularity, in that node's order, at the pixels rather than their centres); the size is 2-D (width and height); a new "Apply Only Through Alpha" option (on by default) masks the grain by the input's alpha; the presets are mapped so that their grain has the original presets' intensity and size (openfx-io#653).
- SeGrain: the grain width now takes the pixel aspect ratio into account, as openfx-misc's Grain does, and a grain size of 0 gives no grain in that channel (openfx-io#777).
- SeGrain: Analyze Sample measures a sample of the plate's grain (with its degrained version, if any) and sets the grain's sizes, intensities, Black and Correlation to match it. (openfx-io#806)
- SeGrain: the Digital Noise preset sets Correlation to 1, the same grain in the three channels (openfx-io#653).
- SeGrain: 8-bit and 16-bit images render correctly (they were almost black), and an Alpha image keeps its alpha. (openfx-io#847)
- SeNoise: Scale has no hard range (it was ±10000). (openfx-io#707)
- SeNoise: X Rotate and Y Rotate turn the noise as the Noise plug-in's do (about Y, then about X), and the noise is sampled at the same position; projects that use the previous version keep its rotation and position. (openfx-io#743)
- SeNoise: Reset Center no longer makes the noise NaN when the scale is huge. (openfx-io#743)
- SeNoise: no integer overflow in SeExpr's noise with a very large Z0, a very small Scale or Noise Size, or many FBM octaves; the noise is 0 where SeExpr's noise can't be computed. (openfx-io#796)
- SeNoise: Alpha outputs get the noise (they were 0) and keep the Source's alpha with Process A off, and 8-bit and 16-bit images render correctly (they were almost black). (openfx-io#847)
- Windows: file sequences are found in folders whose names are not ASCII. (openfx-io#752)
- WriteFFmpeg: hardware encoders with a software fallback (VideoToolbox on macOS; NVENC, AMF and QSV on Linux and Windows, Media Foundation on Windows; they need the GPU's driver), 10- and 12-bit HEVC on macOS and Linux aarch64 too, Field Order, DNxHR 444, every FFmpeg pixel format, and a failed render keeps the previous movie; the Codec menu says where each hardware encoder works, and a warning says when the encoder writes no alpha; libaom-av1 uses Output Quality by default, also in existing projects. openfx-io#634 openfx-io#332 openfx-io#269 openfx-io#344 openfx-io#420 openfx-io#343 #1658 openfx-io#651 openfx-io#660
- WriteFFmpeg: warn that the alpha channel is dropped when an encoder given a pixel format with alpha writes a stream that decodes without it (e.g. hevc_videotoolbox in a macOS virtual machine), and say so in hevc_videotoolbox's Codec hint. (openfx-io#669)
- WriteFFmpeg: MOV files carry the QuickTime compressor name of their codec (e.g. "Apple ProRes 422 HQ"), and DNxHD movies with Alpha checked no longer declare a depth of 32. (openfx-io#335)
- WriteFFmpeg: each ProRes profile writes at its own data rate, so Proxy, LT and 422 movies are smaller than before and 4444 XQ is larger than 4444 (except with alpha, where FFmpeg's encoder makes them the same size). Set `bits_per_mb=8000` in Codec Options to get the old rate. (openfx-io#335)
- WriteFFmpeg: a Display P3 output colorspace (sRGB Encoded P3-D65 in Natron's config) is tagged with the Display P3 primaries, not BT.709. (openfx-io#824)
- WriteFFmpeg: warns when the FFmpeg in use writes the MOV/MP4 timecode track at a wrong rate, and leaves out a timecode track that FFmpeg could not write. (openfx-io#826)
- WriteFFmpeg: ProRes 4444 and 4444 XQ with alpha are written at the profile's rate (about 4 to 6 times smaller on detailed pictures, 4444 XQ now larger than 4444; the alpha is still lossless), and MOV/MP4 timecode tracks keep exact rates such as 12.5 fps. openfx-io#815 openfx-io#255 #3258
- WriteFFmpeg: HEVC (libx265) can write an alpha channel (yuva420p). #2933
- WriteOIIO, WritePNG: new Metadata, Wrap Mode, Texture Format and Embed ICC Profile parameters, more EXR options, HTJ2K compression and colour-space tags; a full disk or a refused render no longer hangs or deletes the existing file; with Input Premult set to Opaque, every writer writes an alpha of 1. openfx-io#81 openfx-io#82 openfx-io#601 openfx-io#476 openfx-io#604 openfx-io#496
- WriteOIIO: a Custom tile size larger than the image is reduced to the image size rounded up to a multiple of 16, or, for a power of two, to the smallest power of two that holds the image, so that a single-channel DWA EXR keeps its compression. (openfx-io#745)
- WriteOIIO: with Views "All", in hosts that render the writer for every view (e.g. Natron 2.5 and earlier), the output of every view is its input view; only the first view's was written. (openfx-io#759)
- WriteOIIO: `.jph` (HTJ2K in a JPH file) is offered only where OpenImageIO writes it correctly; otherwise write HTJ2K as `.j2c`. (openfx-io#745) (openfx-io#763)
- WriteOIIO: with one view selected in Views, the other views pass that view's image through, with its region of definition, and write nothing, instead of failing with "Inconsistent view to render requested". (openfx-io#770)
- WriteOIIO: Line Order randomY for tiled EXR files and textures. (openfx-io#810)
- WriteOIIO: the render fails with an error when the input no longer has the selected output layer, instead of writing another layer. (openfx-io#810)
- WriteOIIO: a loaded output layer that the input lacks stays selected, and the render fails until the input has it, instead of falling back to the colour layer. (openfx-io#820)
- WriteOIIO: the Output Channels menu keeps its Color option while the input is disconnected. (openfx-io#824)
- WriteOIIO, WritePNG, WriteFFmpeg: an Output Colorspace saved as a role (e.g. compositing_log, color_picking) gives the file the colorspace metadata of its colorspace, and WriteFFmpeg the primaries and transfer function of that colorspace. (openfx-io#824)
- WriteOIIO: a straight input written to JPEG, HDR, PNM or Z with no color conversion is no longer composited over black; formats without alpha get the input's RGB as it is, with or without a conversion. (openfx-io#828)
- WriteOIIO: greyscale HTJ2K and 32-bit or float JPEG 2000 images are written correctly, OpenJPH errors and a full disk are reported instead of crashing, a JPEG 2000 file that could not be written completely fails the render, and a failed write leaves no file. openfx-io#732 openfx-io#733 #3266 (openfx-io#856)
- WriteOIIO: RGBA, 1- and 2-channel images can be written to formats whose writers refuse them (PFM, PPM, HDR, BMP, GIF, WebP, IFF, JPEG 2000, HEIF): the alpha is dropped, with a warning (also for JPEG), unless the image is opaque, a single channel is grey, and 2 channels get a zero third. (openfx-io#856)
- WriteFFmpeg, WriteOIIO, WritePNG, ReadPNG: the gamma 1.8, 2.2 and 2.4, Rec 1886 and sRGB colorspaces of Natron 2.6's OCIO config, of nuke-default and of OpenColorIO's built-in configs, and their aliases, are tagged in the files with their transfer function and primaries (WriteFFmpeg in every format, as HD Y'CbCr movies already were; no primaries for "sRGB Encoded AP1", which got BT.709's), WritePNG writes a valid gAMA chunk for gamma 1.8, and ReadPNG gives a gamma 2.2 PNG the File Colorspace that the menu lists. (openfx-io#840)
- Writers: with several views, a layer that a view lacks is written black, instead of shifting the next layers into its part or channels; a layer with other channels in a later view fails the render. (openfx-io#747)
- Writers: when a host gives the output a different number of channels than the input, the output image is black outside the copied pixels, an RGB input is opaque in an RGBA output, and an Alpha input goes to alpha instead of red. (openfx-io#759)
- Writers: in a host that gives the output other components than the input, the output's channels are converted as Natron converts them (alpha to alpha, colour to colour) instead of being copied by position. (openfx-io#778)
- Writers: Proxy File and Proxy Scale, to render proxies to disk in hosts that render at a reduced scale. (openfx-io#830)
- AddMix, ConvolveCImg, Copy, DiscBlades, Exposure, FilterErode, HueShift, LayerRename, VectorBlur, WhiteBalance, ZDefocusCImg: new plug-ins, to add A and B weighted by curves of A's alpha (AddMix), copy channels from A into B (Copy), change the exposure in stops, printer lights, densities or Cineon code values (Exposure), erode or dilate by a weighted structuring element (FilterErode; ErodeSmooth is obsolete), rotate the hue around the grey axis (HueShift), blur each pixel along its motion vector (VectorBlur), convolve by an image with the FFT (ConvolveCImg), generate the shape of a lens aperture (DiscBlades), rename layers (LayerRename), correct the white balance (WhiteBalance) and defocus by depth (ZDefocusCImg, whose Disc is faster on depth maps spread over many layers). openfx-misc#610 openfx-misc#540 openfx-misc#544 openfx-misc#604 openfx-misc#315 openfx-misc#609 openfx-misc#542 openfx-misc#161 openfx-misc#162 openfx-misc#107 openfx-misc#108 openfx-misc#110 openfx-misc#130 openfx-misc#269
- AdjustRoD 2, CheckerBoard 2, ColorBars 2, Constant, Solid, CopyRectangle 3, Crop 2, Radial 3, Rectangle 3: whole-pixel and smoothstep edges as in other compositing applications; new Infinite (Constant, Solid), Grid Origin (CheckerBoard), PAL (ColorBars) and Falloff (Radial, Rectangle) options; existing projects keep the previous versions. openfx-misc#299 openfx-misc#285 openfx-misc#286 openfx-misc#284 openfx-misc#282 openfx-misc#298 openfx-misc#288
- Anaglyph, MixViews, SideBySide, OneView: menus choose the views; SideBySide with Vertical has a black row between the views (saved projects that use it change). openfx-misc#512
- AppendClip: an input with an infinite frame range no longer overflows the frame computations, and makes the output last until the end of time. (openfx-misc#733)
- AppendClip 2, FrameRange, Retime 2, TimeBlur 2, TimeOffset 2: quadratic fades (AppendClip), a frame range that follows the speed, Shutter, Reverse input, and a Timing of Input frame that plays the input unchanged until it is edited (Retime), fractional time offsets (TimeOffset); existing projects keep the previous versions. openfx-misc#319 openfx-misc#400 openfx-misc#309 openfx-misc#273 openfx-misc#306 openfx-misc#598 openfx-misc#647
- Blur, Laplacian, Sharpen, Soften, ChromaBlur and Bloom: a negative Size is its magnitude. (openfx-misc#578)
- BlurCImg, DenoiseSharpen: the descriptions no longer depend on the build (compiler, OpenMP) (openfx-misc#625).
- BlurCImg, BloomCImg, EdgeExtend, EdgeDetectCImg, EdgeDetectWrapperCImg, ErodeBlur, ErodeSmoothCImg: with Expand RoD and the Nearest boundary, the expanded margin is black where the input is (outside the input, and where the mask is 0), as are the unchecked channels outside the input, instead of bands of repeated edge pixels that depended on the mask and on the tiling. In the default setup of EdgeDetectCImg 4 and ErodeSmoothCImg 2, the alpha in the expanded border is now 0, and so is the colour there with (Un)premult checked. (openfx-misc#856) (openfx-misc#870)
- BlurCImg 5, ErodeBlurCImg 5, ErodeCImg and DilateCImg 3, LaplacianCImg, SharpenCImg and SoftenCImg 5: render on the GPU with OpenCL and Metal on OFX 1.5 hosts (BlurCImg: the FIR Gaussian, Box, Triangle and Quadratic filters; very large Erode and Dilate sizes render on the CPU). (openfx-misc#831)
- BlurCImg and ErodeBlurCImg: a blur larger than Quality no longer turns an infinite pixel into NaN pixels around it, nor does EdgeDetectWrapperCImg's reduced erosion (openfx-misc#690).
- CheckerBoard, ColorBars, ColorWheel, Constant, Solid, DiscBlades, Noise, Radial, Rand, Rectangle: the Frame Range hint describes the From Source option. (openfx-misc#733)
- CImg plug-ins: CImg 4.1.1; better defaults in new versions of Blur, Laplacian, Sharpen and Soften 5, EdgeDetect 5, ErodeBlur 5, Erode, Dilate and Median 3, and HistEQ 3 (Mode Fraction), which existing projects don't use; Blur 5's new Quality parameter blurs large sizes on a reduced image, much faster; also in existing projects, Equalize's Clamp to Range is on, Equalize, HistEQ and G'MIC Expression's `equalize()` no longer darken by one level and leave NaN values (and, with Clamp to Range off, out-of-range ones) unchanged, G'MIC Expression's `vargkth()` is 1-based, and SmoothBilateral, SmoothBilateralGuided and SmoothRollingGuidance change slightly. openfx-misc#514 openfx-misc#312 openfx-misc#314 openfx-misc#433 openfx-misc#315 openfx-misc#587 openfx-misc#429 openfx-misc#543 openfx-misc#596
- CImg plug-ins: in the new versions of Blur, Laplacian, Sharpen, Soften, ChromaBlur, Bloom, ErodeBlur, EdgeDetect, Median, Erode, Dilate, Bilateral, BilateralGuided, Denoise, Equalize, Expression, Guided, Inpaint, Distance, Matrix3x3, Matrix5x5, Plasma, RollingGuidance, SharpenInvDiff, SharpenShock, Smooth, HistEQ and Noise, with (Un)premult checked, the alpha is left unchanged (A is greyed out); the colour is divided only by an alpha between 0 and 1 and multiplied back by the input alpha, black where the alpha is 0 or less and filtered as it is where it is 1 or more. Connecting a premultiplied input no longer checks (Un)premult. Existing projects keep the previous versions. (openfx-misc#844)
- CImgExpression: an expression with a `*` or `:` prefix that uses `merge()` gives the same result whatever the number of threads. It is evaluated as if by 64 threads, so a merged variable's start value counts 64 times instead of once per thread (`*begin(S=1);end(merge(S,+);...)` gives 64); projects that merge a non-zero start value render differently. (openfx-misc#732)
- CMSTestPattern, GenerateLUT, ColorTransfer (new): CMSTestPattern generates the colours of a 3D LUT cube, and GenerateLUT writes the 3D LUT (.csp or .cube) of the colour corrections applied to it; ColorTransfer matches the colours of one image to those of another, through the mean and standard deviation of each channel. (openfx-misc#868)
- ColorCorrect, Grade, PLogLin, Log2Lin: a result beyond the float range is now ±inf instead of ±3.4e38, and an intermediate result beyond it is no longer capped (a later step that brings it back gives the exact value); an infinite value gives the limit of the formula instead of NaN or a capped value. (openfx-misc#666)
- ColorCorrect 3, ColorMatrix 3, HSVTool 2, Saturation 3: Clamp Black is off by default (negative values are kept); Invert (ColorMatrix); Set Saturation, Set Brightness, Hue, Saturation and Brightness masks, and Output Alpha weighting (HSVTool). Existing projects keep the previous versions. openfx-misc#272 openfx-misc#289 openfx-misc#291 openfx-misc#293 openfx-misc#444
- ColorLookup: values outside the lookup table's range render much faster. (openfx-misc#871)
- ColorLookup 2, Dissolve, FrameBlend, HueCorrect: channel checkboxes (not in FrameBlend); 8- and 16-bit results are rounded, not truncated (Dissolve, FrameBlend; they may change by one level); ColorLookup's Luminance master curve no longer gives huge values for zero, negative or tiny luminances, and version 2 adds the Composed mode and Master Curve on Alpha. openfx-misc#271 openfx-misc#290 openfx-misc#411 openfx-misc#448
- ColorTransform conversions (RGBToHSV, HSVToRGB, RGBToHSL, RGBToHSI, Y'CbCr, Y'PbPr, Y'UV, XYZ, L\*a\*b\*), HueCorrect, Anaglyph: an infinite colour gives the limit of the formula instead of NaN. (openfx-misc#839)
- ColorWheel: version 2 has a wheel radius half a pixel larger, as in other compositing applications (ColorWheel 1 projects are unchanged). (openfx-misc#578)
- Colour plug-ins: in Add 3, Clamp 3, ClipTest 3, Gamma 3, Invert 3, HueCorrect 3, Quantize 2, Log2Lin 2, PLogLin 2, Grade 3, ColorCorrect 3, Saturation 3, ColorMatrix 3, Multiply 3, ColorLookup 2, ColorSuppress 2, HSVTool 2 and the colour conversions 2 (such as RGBToHSV), with (Un)premult checked, the alpha is left unchanged. The colour is divided only by an alpha between 0 and 1, then multiplied back by the input alpha (black where it is 0 or less), and connecting a premultiplied input no longer checks (Un)premult. The previous versions are kept for existing projects. (openfx-misc#823)
- ContactSheet 2, LayerContactSheet 2: cells on whole pixels, placed as in other hosts; LayerContactSheet has a Snake column order. openfx-misc#305 openfx-misc#547
- ContactSheet 2, LayerContactSheet 2: when the cells don't divide the sheet, each cell is drawn once in its place, and the pixels that no cell covers are black; magnified images are filtered at the exact sample positions. (openfx-misc#681)
- Crop: removed the Frame Range parameter, which had no effect. (openfx-misc#722)
- Crosstalk (new): add or remove the bleeding of each colour channel into the others, with one curve per channel pair and a Range for values above 1. (openfx-misc#777) (openfx-misc#805)
- DefocusCImg (new): a lens blur without depth (Disc, Bladed or Image aperture), with the Defocus, Aspect Ratio, Scaling, Quality and Method params of the usual Defocus node. (openfx-misc#680)
- DenoiseSharpen: also in existing projects, the finest wavelet level is sharpened too (Sharpen Amount is stronger) and the 8- and 16-bit Noise and Sharpen outputs no longer wrap around (0.5 means no difference); a new Invert AnalysisMask checkbox, as the Mask's Invert no longer inverts the analysis region. openfx-misc#640 openfx-misc#648
- DenoiseSharpen: with Adaptive Radius, tiles match the full render; with a global threshold, renders are the same from run to run (openfx-misc#636, openfx-misc#637).
- DenoiseSharpen: the noise analysis rectangle is in canonical coordinates on non-square pixels too. (openfx-misc#819)
- DenoiseSharpen: connecting the AnalysisSource or AnalysisMask input no longer changes the output's depth, pixel aspect ratio or premultiplication, and on hosts that remap the channels of the clips on request, no longer changes the output's channels nor makes the render fail when the inputs have different channels; the analysis reads these inputs at their own depth and pixel aspect ratio. (openfx-misc#819)
- DenoiseSharpen 2: with (Un)premult checked, the alpha is left unchanged (A is greyed out); the colour is divided only by an alpha between 0 and 1 and multiplied back by the input alpha, black where the alpha is 0 or less and denoised as it is where it is 1 or more. Connecting a premultiplied Source no longer checks (Un)premult. Existing projects keep version 1. (openfx-misc#843)
- DirBlur 2: blurs along a direction (Linear), towards a centre (Zoom) or around it (Radial), with Length, Angle, Quality and Holdout; version 1, the transform-based DirBlur of Natron 2.5, is obsolete (labelled "DirBlur (Transform)", hidden from the menus) and kept for saved projects. (openfx-misc#713) #3200
- Dissolve: in version 2, Which stops at the last connected input (Dissolve 1 projects are unchanged: on Natron, a Which past the last connected input fades to black). (openfx-misc#578)
- Dither (new): add random noise to hide the banding of quantized images. (openfx-misc#785)
- EdgeDetectCImg: the Sobel and Rotation Invariant detectors no longer give NaN or wrong values between two very large pixel values (openfx-misc#690).
- EdgeDetectCImg, EdgeDetectWrapperCImg: an infinite pixel no longer makes NaN edges (after a blur, or with the Tensor operation) (openfx-misc#753).
- EdgeDetectWrapperCImg (new): edge detection between a blur and an erosion, with the blur of BlurCImg, the edges and threshold of EdgeDetectCImg and the erosion of ErodeBlurCImg. (openfx-misc#685)
- EdgeExtend: Unpremult Result also divides by alphas below 1.2e-7, which it left black. (openfx-misc#827)
- ErodeCImg, DilateCImg, EdgeDetectCImg: a NaN in the structuring element (EdgeDetectCImg's Erode Size) gives NaN, whatever the render window, and a tile 2 pixels wide at the image edge no longer gets the minimum or maximum of the whole line. (openfx-misc#862)
- Fill (new): replace the selected channels with a constant colour, weighted by the alpha with (Un)premult. (openfx-misc#777) (openfx-misc#805)
- FlareOFX (new): a lens flare element (ring, disc or polygon), with chromatic effects and presets. (openfx-misc#783)
- FrameHold 2: First Frame and Increment can be fractional, and a Mode (Whole Frames, the default, or Fractional Time) says whether they are truncated to whole frames. Increment can be negative: it then holds the earliest First Frame plus a multiple of Increment that is not before the current frame. FrameHold 1 is kept for old projects. (openfx-misc#684) (openfx-misc#699)
- Generators: a From Source checkbox next to Frame Range gives Frame Range the frame range of the Source clip: checked by default in NoiseOFX, DiscBlades, Radial 3, Rectangle 3, CheckerBoard 2, ColorBars 2 and ColorWheel 2, unchecked in the versions in Natron 2.5.0 (Radial 2, Rectangle 2, CheckerBoard 1, ColorBars 1, ColorWheel 1, Constant, Solid and Rand), which keep their Frame Range. (openfx-misc#722)
- GlintOFX (new): star-shaped rays from the bright parts of an image. (openfx-misc#783)
- GodRays: with the Box filter, under a perspective that Natron concatenates from an upstream node (CornerPin, Card3D), a render in tiles now gives the same image as a render in one piece. (openfx-misc#813)
- GodRays 2: the ray colours fade geometrically from From Color to To Color over Steps passes, and Black Outside is on by default; a new Translate parameter (also in GodRays 1). Existing projects keep GodRays 1, which renders as before. openfx-misc#583
- GrainOFX (new): synthetic film grain, with film-stock presets; an Analyze Sample button, as SeGrain's, sets the sizes, intensities and Black from a grainy plate on the Sample input (and its degrained version on Sample Clean), measured in a rectangle over a frame range. (openfx-misc#705) (openfx-misc#849)
- Histogram (new): adjust the tonal range with input and output ranges and a gamma. (openfx-misc#785)
- HSVTool: with the full hue range, Hue Range Rolloff fades the hue coefficient from the end of the range to the rolloff past it, and a negative rolloff shrinks the range, as in other compositing applications. (openfx-misc#578)
- HSVTool: a negative Saturation or Brightness Range Rolloff now shrinks the range at both ends, instead of counting as 0. (openfx-misc#824)
- HueKeyer: an Invert checkbox (checked by default, the previous output); unchecked, the output alpha is the key itself. (openfx-misc#684)
- HueKeyer: R, G, B channel checkboxes and an Output channel choice. (openfx-misc#833)
- HueKeyer: with Output Alpha, the output is declared unpremultiplied. (openfx-misc#833)
- IDistort, STMap: a negative Blur Scale now blurs the pixels whose Blur Channel is negative, instead of none. (openfx-misc#824)
- IDistort 3, STMap 3, LensDistortion 5: much less aliasing where the map minifies; "Unpremult UV" is now Premultiplied; STMap 3 has Black Outside off by default; LensDistortion defaults to Undistort, has the Twist and Scale parameters of the Nuke model and a Lens choice (Spherical or Anamorphic). Existing projects keep the previous versions. In every version of IDistort and STMap, a UV channel of a layer other than Color is read (it read as 1). openfx-misc#421 openfx-misc#432 openfx-misc#526 openfx-misc#583
- Keyer 2, PIK 2, PIKColor 3, EdgeBlur 3: Red, Green and Blue Screen modes and Combine (Keyer); Luminance Match, Screen Range, Autolevels and RGBA Legal (PIK); the IBKColour clean-plate graph (PIKColor); edges blurred again (EdgeBlur). Existing projects keep the previous versions, but in all of them PIK's Clean Plate without a C input is transparent black, its Composite output composites over Bg, and with Screen Subtraction off the clip and the masks no longer darken the colour. openfx-misc#413 openfx-misc#442 openfx-misc#328 openfx-misc#414 openfx-misc#439 openfx-misc#640 openfx-misc#633
- KeyMix: in the filter context with the Source disconnected, an A input with other components than the output no longer makes the render fail. (openfx-misc#696)
- KeyMix: inputs whose components differ from the output's are converted instead of failing to render (openfx-misc#697).
- Laplacian, Sharpen and Soften: a Quality parameter, as in Blur, which speeds up large sizes. (openfx-misc#812)
- LensDistortion: where the solved direction of the model has no inverse, or the solver lands on a mirrored or rotated copy of the source, the output is transparent black instead of showing that copy or a wrong estimate (Undistort, and Distort with PanoTools) (openfx-misc#600).
- Masked plug-ins: in their new versions, the weight of the mask is clamped to [0, 1], so a mask outside [0, 1] no longer extrapolates the effect: the colour, merge (AddMix, CopyRectangle, Dissolve, KeyMix, Merge), distortion, generator (Noise, Radial, Ramp, Rectangle) and CImg plug-ins, Blur and its family included, Despill, DenoiseSharpen and EdgeExtend; Dissolve clamps the mask before it applies Which (projects saved with Natron 2.5.0 render as before). (openfx-misc#830) (openfx-misc#835)
- MatchGrade (new): match the colours of one clip to another with a 3D LUT or a CDL, from a graded copy of the same shot or from a different clip, with Pitié's distribution transfer and regraining as a third task, Align Target to Source, and `.csp`, `.cube` and CDL export and import. (openfx-misc#759)
- Merge, Copy, Shuffle, Switch, KeyMix, Dissolve, AddMix, ContactSheet, TimeDissolve, LensDistortion, Ramp, Shadertoy, and the CImg Plasma, Noise and Expression plug-ins: in the general context, the frame range is the union of the connected inputs' frame ranges (masks excluded), also on hosts that only count the mandatory inputs. In Natron, a Mask longer than the other inputs no longer extends the frame range, and an input with an infinite frame range makes it infinite. (openfx-misc#733)
- Merge, KeyMix: an Alpha input is read as (0, 0, 0, a) whatever the host's conversion of Alpha to RGBA, in new Merge and KeyMix nodes (openfx-misc#627).
- Merge: with no Output channel checked, B passes through as an identity on hosts without the image-plane extension too (openfx-misc#741).
- Merge: faster, as it merges whole rows at a time: on one thread, without a mask, Merge 3's over, plus, multiply and the other plain operators are about 2 to 3.5 times faster, Merge 2 up to about 2 times; Merge 3's own operators, atop, matte and Alpha masking are faster too, and masked merges read B once. Renders change only within rounding. (openfx-misc#724) (openfx-misc#850)
- Merge 3: the operators match other compositing applications (Merge 1 and 2 render as before); in every version, B's channel checkboxes, Mask and Mix apply with A disconnected, and hard light, overlay, exclusion and divide no longer give NaN or infinite values; an infinite pixel value stays infinite through Merge, Premult, Mix, Roto and the colour plug-ins (it became ±3.4e38 or NaN). openfx-misc#277 openfx-misc#328 openfx-misc#448 openfx-misc#642
- MinColor (new): offset channels so that the darkest value of the image reaches a target. (openfx-misc#777)
- Mirror, Premult 3, RGBToHSV: Mirror Around option (Mirror); Clamp Alpha, on by default (Premult 3; existing projects keep Premult 2); Mask input, Mix and Transfer Function (RGBToHSV and the other colour-transform nodes). openfx-misc#301 openfx-misc#295 openfx-misc#296
- Multiply 3: alpha is processed by default (A checked), so Multiply fades a premultiplied image. (Un)premult is unchecked by default, and when checked it leaves alpha unchanged and multiplies only the colours. Version 2 is kept, obsolete, for saved projects. (openfx-misc#682)
- NoiseOFX (new): a fractal noise generator (fBm or turbulence): size, Z, a period, octaves, the Nyquist limit, lacunarity, gain, gamma, a 2D transform and a 3D rotation of the noise, drawn over its input with the output channels, premult, clip to, replace, invert, opacity, a mask and a colour ramp, with an overlay for the area, the transform and the ramp points (openfx-misc#566).
- NoiseOFX, HueShift, Copy: R and G of a two-channel XY input are X and Y (masks and channels). (openfx-misc#722)
- NoOp: Output Field Order offers only None, Lower and Upper, the field orders that an output clip can have. (openfx-misc#815)
- NoTimeBlur: the default rounding sends a half frame to the even frame. (openfx-misc#801)
- openfx-misc plug-ins: descriptions and parameter hints rewritten, and corrected where they didn't match what the plug-ins do. (openfx-misc#803)
- openfx-misc plug-ins: the error message of a failed render (an unknown option, invalid settings, a missing channel or input) now clears when a parameter changes, so the node renders again once the parameter is fixed. (openfx-misc#822)
- Parameters of many plug-ins: a parameter has no hard limit where a value beyond its slider changes the result, and stops at the slider's end where it doesn't. Some slider ranges changed. The ranges of Anaglyph Colour Amount (below 0), Radial Softness (above 1) and Crop Softness (above 1000) are wider: a 2.5.0 project that holds a value past the old range (set by a script or an expression) now renders that value instead of the old limit. Mix has the range that the render uses: 0 to 1 in most plug-ins, from 0 in TransformMasked and CornerPinMasked, unbounded in AddMix and CopyRectangle. (openfx-misc#578) (openfx-misc#722) (openfx-misc#824)
- PIK 2.0: the inside and outside masks combine with the matte as coverages (inside: α + m − αm, with the colour blended towards the opaque pixel; outside: matte and colour times 1 − m), and Replace Source puts back the colour that the screen subtraction removed. PIK 1.x keeps the old rules. (openfx-misc#668)
- PIKColor: no black ring at the edge of the holes of the clean plate. (openfx-misc#827)
- PIKColor 3: Erode uses ErodeBlur 5 (no erosion from the image border) and the hole mask uses FilterErodeCImg instead of the obsolete ErodeSmooth. (openfx-misc#677)
- Premult 3: with Clamp Alpha, a NaN alpha keeps the colour. (openfx-misc#827)
- ReConverge: Offset is an integer. (openfx-misc#578)
- Rectangle, Crop, Radial, ColorCorrect, Grade, CheckerBoard, Laplacian, Log2Lin, PLogLin, Quantize, Card3D: soft edges wider than half the size, Radial softness above 1, ColorCorrect gamma 0 or below and negative contrast, Grade equal black and white points and gamma 0 or below, CheckerBoard center lines over wide lines, Laplacian size 0, negative Log2Lin gamma, a PLogLin Negative Gamma of 0, ColorCorrect Mix Luminance below 0, Quantize with fewer than 2 colours, and a negative or zero Card3D lens-in focal now render without errors, NaN or infinite values. Gamma with a value of 0 or below no longer renders inf. A Reformat scale of 0 or below is an error. (openfx-misc#578)
- Reformat: a Keep Origin checkbox, to keep the input format's origin. (openfx-misc#807)
- Reformat, GodRays, IDistort, STMap, LensDistortion: Clamp sets only negative values to 0 and keeps the overshoot of sharp filters; a new Deringing checkbox limits the ringing. (openfx-misc#807)
- Retime, Deinterlace: an input frame range with an infinite end keeps the input's range, instead of a scaled range with a meaningless end. (openfx-misc#733)
- Retime: the Box filter works with any Speed or Shutter when the input is looped or bounced before or after its range (it used to fail beyond one million frames). (openfx-misc#810)
- RolloffContrast (new): change the contrast around a center value, with soft shoulders towards black and white. (openfx-misc#785)
- Sampler (new): samples a row of the image into editable curves. (openfx-misc#802)
- Saturation, ColorCorrect and Anaglyph: the Rec. 709 luminance weights are 0.2125, 0.7154 and 0.0721. (openfx-misc#578)
- ScreenKeyer (new, Keyer menu): a colour-difference keyer against one screen colour, with an intrinsic despill, matte clip, rollback, despot, dilate, softness and pre-blur, inside and outside masks, source crops and diagnostic views. (openfx-misc#730)
- SectorStar (new): a sector star test chart (sinusoidal or binary), each pixel the exact mean of the chart over its area, through any 2D transform. (openfx-misc#737)
- Shadertoy: the MergeOut and Color Grid presets compile, the Circular Blur and Gaussian Blur presets compile on NVIDIA's OpenGL driver, and several presets no longer render NaN pixels. openfx-misc#517 (openfx-misc#853)
- Shadertoy: the CPU Driver menu lists only the Mesa drivers that the plug-in includes (swr is gone with Mesa 22 and later); a project saved with a missing driver renders with the default driver (llvmpipe when available). (openfx-misc#723)
- Shadertoy (CPU rendering, the OSMesa builds): built with osmesa-install r7 (Mesa 25.0.7 and LLVM 19.1.7, with backported Mesa fixes), which fixes a possible hang at exit on Windows after a CPU render; some CPU renders may differ slightly. (openfx-misc#821)
- Shuffle, IDistort and STMap: in new nodes (Shuffle 4, IDistort 3, STMap 3), the R channel of an Alpha-only input is 0, since such an input has no red (Natron 2.5.0 gave its alpha); projects saved by Natron 2.5.0 keep their renders. (openfx-misc#750)
- Shuffle, IDistort, STMap, Premult, Unpremult: in Natron, a channel of a motion-vector or disparity layer that the input lacks makes the render fail, instead of reading 0 or 1. (openfx-misc#837)
- Shuffle, IDistort, STMap, Premult, Unpremult: a channel that the input lacks is reported as soon as the input loses it, and the error goes away once the input has the channel again. (openfx-misc#837)
- Shuffle 4: a disconnected input reads 0 in every channel, alpha included, and the bounding box includes B when it is connected. openfx-misc#409 openfx-misc#405
- SoftClip (new): compress bright colours into the 0–1 range, optionally preserving their hue. (openfx-misc#777)
- SparklesOFX (new): rays, sparkles or fireworks from a point. (openfx-misc#783)
- TimeOffset: an infinite input frame range (e.g. a generator's) stays infinite, instead of becoming a huge range that a Write tried to render. (openfx-misc#733)
- Toe (new): lift the blacks with a smooth rolloff, leaving the whites unchanged. (openfx-misc#777)
- Transform, TransformMasked, CornerPin, CornerPinMasked, Card3D, Reformat, DirBlur: Downscale Filtering against aliasing (Exact, Rows, Rows (compat), Feline, Supersampling, None; Reformat: Exact, Supersampling), Exact by default in the new versions (Transform, TransformMasked, CornerPin, CornerPinMasked and Card3D 2, Reformat 3); existing projects keep the previous versions, which, like DirBlur, default to Supersampling as in 2.5; Extend Edges (Transform, CornerPin and their Masked versions); in Transform 2, TransformMasked 2, CornerPin 2, CornerPinMasked 2 and Card3D 2, Clamp only sets negative values to 0, and a new Deringing checkbox limits the ringing of the sharp filters; CornerPinMasked 2 weights the transformed image by the mask times Mix clamped to [0, 1]; exact rotations by multiples of 90 degrees (also in GodRays); a transform that can't be computed renders black. In every version, so also in existing projects: with Black Outside, the edges of an image scaled down are antialiased instead of cut off (also in GodRays, IDistort, STMap and LensDistortion), Box under a perspective renders slightly differently, and a concatenated chain of transforms, Extend Edges included, keeps the Black Outside or Extend Edges of its first node that has one. openfx-misc#440 openfx-misc#511 openfx-misc#534 openfx-misc#472 openfx-misc#448 openfx-supportext#383 openfx-misc#583 openfx-misc#646 openfx-misc#665 openfx-misc#670 openfx-misc#681 openfx-misc#744 openfx-misc#750
- Transform, TransformMasked, DirBlur, CornerPin, CornerPinMasked, Reformat and Card3D: with motion blur, a transform that is the same over the shutter but differs at the current time (for example with a Custom Offset) is no longer passed through untransformed, and Extend Edges covers the source (https://github.com/NatronGitHub/openfx-supportext/issues/419). (openfx-misc#574)
- Transform, TransformMasked, DirBlur and GodRays: Scale has no hard limit (https://github.com/NatronGitHub/openfx-supportext/issues/422). (openfx-misc#574)
- Transform, CornerPin, Reformat, Card3D, Mirror, Position, LensDistortion, IDistort, STMap and the other filtering nodes: an infinite source pixel no longer makes NaN. (openfx-misc#839)
- Unpremult 3: the colour is divided by every alpha between 0 and 1, however small, and left unchanged where the alpha is 0 or less, 1 or more, or NaN. Unpremult 2 is kept for existing projects. (openfx-misc#827)
- AudioCurve: the suggested frame range covers the whole file, and every frame gets a key; it uses sox_ng 14.9.0.1, the maintained fork of SoX, and no longer reads `.opus` audio files. openfx-arena#248 openfx-arena#326 #3085
- Magick, Morphology, Oilpaint, Reflection, Sketch, Texture: the output of the ImageMagick plug-ins is labelled premultiplied, interactive renders use several threads, and a missing font or invalid value fails the render with an error; Sketch and Texture draw the same noise on every platform at negative frames, and a different one at each (Sketch's renders change at frames below -1, Texture's at frames of -1 and below). openfx-arena#315 openfx-arena#251 openfx-arena#373 openfx-arena#382
- OpenRaster, ReadCDR, ReadKrita, ReadPDF, ReadSVG, ReadPSD, ReadMisc: when a file is picked, the input colorspace is set to sRGB under the name that a menu edit saves ("sRGB D65" in Natron's config; "color_picking" in nuke-default, where it was "sRGB"). The input and output colorspaces are always saved with the project, and a Natron 2.5 project opens with the same colorspaces but marked modified. A colorspace name that the config lacks becomes the config's default role. The colorspace menus show the config's families as submenus. (openfx-arena#419)
- Polaroid: render the frame without a caption when Caption is empty or blank, which failed before (openfx-arena#391).
- ReadCDR, ReadPDF, ReadSVG: the output format follows the DPI; ReadCDR applies the DPI once (projects saved at a DPI other than 90 get the page at its correct size); ReadPDF finds the fonts a PDF doesn't embed (e.g. CJK text); ReadSVG's transform overlay no longer drifts. openfx-arena#257 openfx-arena#279 openfx-arena#348 openfx-arena#255
- ReadKrita, OpenRaster, ReadMisc: the colorspace parameters no longer animate, an OpenRaster file without a merged image shows its top layer, and ReadMisc warnings no longer put the node in error. openfx-arena#358 openfx-arena#348 openfx-arena#276
- ReadPSD: an XCF file shows its layers merged by default, and a saved colour profile that isn't installed no longer makes the node fail, also in a Python project. openfx-arena#319 openfx-arena#317 openfx-arena#342 openfx-arena#384
- ReadPSD: setting an ICC profile name from a script clears the error of the last render, so that a host that does not render a failed node again renders it. (openfx-arena#400)
- ReadPSD: with an animated ICC profile menu, going to another frame no longer adds a key to its menus or switches it to a "(not installed)" option. (openfx-arena#415) (openfx-arena#424)
- ReadSVG: text in an SVG no longer changes its fonts after a Text node has rendered: on Windows and macOS it is always drawn with the system's fonts, and on every platform it no longer uses the fonts added to Text. (openfx-arena#415)
- Text, Polaroid: Bold renders bold, subtitle cues start on the frame that covers their time, and the overlay no longer drifts or sets a keyframe on a click. openfx-arena#247 openfx-arena#349 openfx-arena#267
- Text, Polaroid, TextOFX: in Natron, a font family whose name starts with a non-ASCII character is listed under a submenu named after that character, instead of an unreadable one. (openfx-arena#390)
- Text: rendering no longer fails at a Scale of about 768 and more at the default size. Above about 32768 pixels per em (a Scale of about 512 at the default size), markup colours, underlines and strikethroughs are not drawn (openfx-arena#404).
- Text: a Font variations parameter sets the axes of variable fonts (e.g. wght=650). (openfx-arena#429)
- Text, ReadSVG: a huge Scale (about 1e154 and more) draws nothing instead of failing the render (openfx-arena#404).
- Text: on Windows, a rare crash when the host quits after rendering text is now much rarer. (openfx-arena#415)
- Text (ImageMagick) and Polaroid: the Font family menu defaults to Arial whenever it is installed; it defaulted to DejaVu Sans when Arial was the first font and DejaVu Sans was installed too (openfx-arena#402).
- Text (ImageMagick) and Polaroid: without Arial, the Font family menu defaults to DejaVu Sans under either of its names (DejaVu-Sans-Book, DejaVu-Sans); with ImageMagick 7 on systems that name it DejaVu-Sans, it defaulted to the first font (openfx-arena#402).
- G'MIC: G'MIC 4.1.1 (was 2.8.4) and its community filters, 1143 filters (was 360) in G'MIC-Qt's folders that behave as in G'MIC-Qt (self-updating parameters, buttons, faves, point handles, up to 15 layer inputs, sequence generators); Output Layer defaults to Merged, also in saved projects; filters removed upstream no longer load, and many render differently (also those that use `equalize`); the filters whose licences add a restriction to the GPL v3 are left out (the plug-in's README lists them), and so are the filters that make no sense in an OpenFX host (batch converters, filters that write files, interactive tools) or that upstream disabled as broken. The bundle is `GMIC4.ofx.bundle`, with plug-ins at version 4.1 (nodes saved with 1.x or 2.0 load with it, and are listed in the error log); upgrading removes the beta GMIC.ofx plug-in, and Natron 2.5's G'MIC 2.8.4 plug-in (https://github.com/NatronGitHub/openfx-gmic/releases/tag/Natron-2.5.0-gmic-legacy) can be installed next to it, outside Natron's own plug-in folder. openfx-gmic#204 openfx-gmic#206 openfx-gmic#173 openfx-gmic#174 openfx-gmic#187 openfx-gmic#255 openfx-gmic#175 openfx-gmic#207 openfx-gmic#365 openfx-gmic#361 openfx-gmic#363 #2672 openfx-gmic#449 openfx-gmic#64 openfx-gmic#70
- G'MIC: Plasma, and the filters built on it (e.g. Lava, Textured Glass, Circle Art, Cosmic Nebula, Spatial Transition), give the same image on every machine: the one a single thread gave before. Multi-thread renders change; single-thread renders are unchanged (openfx-gmic#410).
- G'MIC: filters that call `run()` from a math expression evaluated on several threads no longer fail at random or crash the host; user filters that set `_name` variables from `run()` (outside `critical()`) in a math expression evaluated on several threads (a fill forced with `*` or `:`, or one on a large image) no longer see any thread's changes, thread 0's included: use `__name` variables, or put every `run()` of the expression in `critical()`; the variables that a command sets through a `run()` nested in such a `run()` are kept, as with one thread. (openfx-gmic#413) (openfx-gmic#423) (openfx-gmic#439)
- G'MIC: Reproducible Results (Advanced Options), on by default: the filters that use patch matching (Resynthesize Texture [Patch-Based], Inpaint [Multi-Scale], Stylize) give the same result at each render, whatever the number of threads, unless other G'MIC renders run at the same time, and render differently from earlier versions, with the same look. Off is up to about 8 % faster with several threads (openfx-gmic#396, openfx-gmic#409).
- G'MIC: size prediction: the host's GUI is no longer frozen past the Size Prediction Limit (plus 2 s) when G'MIC is slow to stop a probe, for example while a point handle is dragged on a loaded machine. (openfx-gmic#446)
- G'MIC: projects that use filters G'MIC renamed (Flip & Rotate Blocs, Blur [Depth-of-Field], Resynthetize Texture [FFT] and [Patch-Based]) load again: their old identifiers are plug-ins that Natron hides from its menus. (openfx-gmic#391) (openfx-gmic#395)
- G'MIC: on Windows, a file or folder path that a filter's status gives back (Premade Palette's Output Location, for instance) no longer gets twice as many backslashes on each run; the filter gets the path as typed, as in G'MIC-Qt. (openfx-gmic#390)
- G'MIC: projects of Natron 2.3.8 to 2.3.14 (G'MIC 2.2.1 to 2.3.3) whose G'MIC filters were renamed load too, with most parameters at their defaults. (openfx-gmic#394)
- G'MIC: push buttons and statuses after an edit: the host's GUI is no longer frozen when a filter's preview command is slow or slow to stop: at most 2 s after a Cancel, and at most 20 s by a status after an edit. The parameters then keep their values. (openfx-gmic#447)
- Bug fixes, performance improvements.


## Version 2.5.0

### Known issues

- Rendering sometimes silently stalls after X frames. #248
- Some image formats may have issues (PCX, PSB). #602
- MTS video files are sometimes not read correctly. #186

### Changes

- Use Python 3 rather than Python 2 (which is not maintained anymore). This will require very few changes to the Python code (mainly print statements), and most code can be easily adapted to be [2-3 compatible](https://python-future.org/compatible_idioms.html). #686
- Use [QtPy](https://github.com/spyder-ide/qtpy/tree/v1.11.2)==1.11.2 rather than PySide. QtPy is an abstraction layer for PyQt5/PyQt4/PySide2/PySide (newer versions support PyQt6/PySide6).  QtPy uses the Qt5 layout (where the QtGui module has been split into QtGui and QtWidgets).  Using QtPy guarantees a higher level of forward-compatibility with future versions of Natron, which may use Qt5 or Qt6. PySide can still be imported explicitly, if required, but the resulting code will not be forward-compatible. #687


## Version 2.4.4

### Known issues

- Crash when closing a project window on macOS 12+ (Qt4 only). #712
- Rendering sometimes silently stalls after X frames. #248
- Some image formats may have issues (PCX, PSB). #602
- MTS video files are sometimes not read correctly. #186

### Changes

- Rework the right-click nodegraph menu. #836
- Allow simple expressions in project settings (e.g., frame range). #837
- Allow dot in writer name on the command-line. #840

### Plugins

- Fix issues with Transform viewer interaction and undo support. #839
- SeNoise: Fix handling of the YRotate parameter. #805


## Version 2.4.3

### Changes

- Added support for render progress in taskbar icon (Windows/macOS). #766
- Added palette support in color selector. #754
- Allow creating a node with the same name that was just deleted. #732
- Natron can now keep up to 32 project backups (see Preferences/General/Save versions). #562
- Only display the overlays for nodes that are in the viewer render path and have their properties panel maximized. Can be disabled in Preferences/Viewer. #744
- Fix rendering from Python (by calling app.render()) when nodes use Python expressions. #560
- Fix drawing of closed Bezier overlays. #659
- RotoPaint does not reconnect to the viewer at each stroke by default. Added a button to the viewer interface to re-enable this behavior. #641


## Version 2.4.2

### Changes

- Fix OpenFX overlay actions being executed in the wrong order. #711
- Fix enabling node preview from Python. #710
- Do not display the "Loading project" splashscreen on macOS 12+ to avoid crash due to Qt4 bug. #712

### Plugins

- Fix bug in Transform plugin interact. #708
- Fix EXR reader outputting the color plane only when an OCIO transform is applied. #714
- The OpenColorIO plugins can now use OpenColorIO 2.1.


## Version 2.4.1

### Changes

- Default number of render threads is more reasonable on multi-core systems: `min(num_cores, RAM/3.5Gb)`. #554
- Fix checkerboard drawing on macOS Catalina and later. #614
- Fix undoing "Reset to default" on parameters. #630
- Fix NodeGraph manipulation and navigation issues. #491 #627
- Fix Retina/High-DPI display issues on macOS, Windows and Linux/X11. #635
- Fix multi-dimensional parameter linking (bug introduced in 2.4.0 #594). #631
- Fix bug where any argument containing an integer between commas would be interpreted as a frame range. #644
- Python: `app.saveProject`  and `app.saveProjectAs` now do project variable substitution, as in `app.saveProjectAs("[Variable]/output.ntp")`.
- Fix ASCII curve import. #656
- New color selection dialog for RGB and RGBA knobs. #210
- Fix histogram smoothing (was 5 times too strong).
- Add Python functions `guiApp.copySelectedNodes` and `guiApp.pasteNodes`. #390 #674 #675


### Plugins

- Transform, CornerPin, Position and Ramp nodes now display the motion path.
- HueCorrect now has the ability to do hue vs. hue adjustments, with an option to change the background curve guide. #610
- Merge: Fix behavior on most operators when A is not connected or A's RoD and B's RoD are disjoint. #647
- Reformat: fix bugs when "turn" is checked with Resize Type = None or Type = Scale.
- Write: Remove file first when overwriting. #666
- Mirror: Fix crash. #660
- SeNoise: Add option for colored noise.


## Version 2.4.0

### Changes

- Updated documentation. #572 #566 #551 #539 #538 #537 #520 #514
- Handle console output on Windows. #524
- Detect user installed fonts on Windows 10. #523
- New Windows installer. #596
- Improvements to SequenceFileDialog. #565
- Snap timeline alpha cursor to nearest frame. #574
- Handle UTF-8 values in KnobTable (fixes use of project path containing Unicode). #578
- Tabs UI adjustments. #564
- Do not allow Python keywords as node name or scriptname. #588
- Always serialize nodes with an expression or a link, even if they have the default value. #585
- Support cloned group nodes or hard links between groups. #568 #579 #594 #598
- Default keyframe interpolation method for strokes and shapes is now "Smooth" (was "Linear"). #597
- Fix animation of Roto Beziers with non-broken tangents. #102
- Remember properties panels state when reopening project. #168
- Fix slow nodegraph display on macOS 11 Big Sur. #606

### Plugins

- ReadFFmpeg, WriteFFmpeg: upgrade to work more nicely with the FFmpeg 4 API. #148 #231 #241
- ReadFFmpeg: add support for reading AV1 & Canopus HQ/HQX/Lossless.
- WriteFFmpeg: add support for writing AV1 & Cineform HD.
- Fix another bug in DenoiseSharpen that caused crash when stoping/aborting. #300
- Fix Lin2Log to be consistent with Log2Lin. #570
- Merge: never consider RGB as being transparent by default - this is OK for unpremultiplied compositing (After Effects) but is invalid in a premultiplied compositor such as Natron or Nuke. Users still have the option to ignore the alpha channel. #571
- WriteOIIO: Do not add "Color." to the channel names of the color plane (affects mainly OpenEXR). #583
- Writers: when writing RGBA to format that does not support alpha, just drop alpha - don't premultiply. #582
- RGBtoHSL: Fix bug with white and superwhite values. #512
- Reformat: Default to project size. #533


## Version 2.3.15

- Inputs of the selected nodes are now always visible.
- Avoid crash and issues when NatronEngine.Effect.destroy() is called. #368
- macOS: fix version numbers in Finder information. #372
- Fix callbacks in PyPanel and PyModalDialog. #379
- Fix recursive Python calls and handle the Python GIL properly.
- Fix loading of Python Toolsets, and document how Toolsets are detected.
- Fix using Rotopaint with multiple layers. #420 #205
- Fix loading project settings. #439
- Fix property panels of PyPlug nodes. #449
- Fix missing python API entry points. #485
- Make "Use Host Interact" setting available from user parameters. #490
- Fix deadlock when creating a dialog from initGui.py. #487

### Plugins

- Fix bugs in DenoiseSharpen that caused crashes. #300
- Add support for chromatic aberration correction when reading RAW files. #309
- Update CImg and G'MIC to 2.8.4 and fix several issues in G'MIC plugins (which are still beta).
- Many new G'MIC plugins, including G'MIC Custom Code.
- FrameRange: New options "Loop" and "Bounce". #411
- Update OpenImageIO to 2.1.11.0. #350
- Fix reading multi-view EXRs. #429
- Support for reading and writing HEIF/HEIC images. HEIC is the still-image sibling of HEVC (a.k.a. H.265), and compresses to about half the size of JPEG but with higher visual quality.
- Text: Added SRT subtitle format support.
- AudioCurve (audio curve generator): new plugin.
- Fix plugin bugs (IO and CImg) with images that take more than 2GiB of memory (e.g. 12000x12000 RGBA float). #456
- Fix "Fill" PyPlug: was not filling everything if the Source was larger than the project. #475
- Shadertoy: use the preset name as a sublabel.
- LensDistortion/IDistort/STMap: add "Use src RoD" option to override format.
- Blur: fix handling of render scale when computing derivatives. #496
- Text: fix animating font family and retiming the text output. #482 #476


## Version 2.3.14

- Error messages are not cleared anymore at each rendered frame. They can be cleared explicitly using the "Refresh" button in the viewer.
- ReadSVG: Fix reading layers of SVG files. #292
- Fix many G'MIC plugins. Changes are not backward compatible and existing graphs may need to be reworked. Note that G'MIC plugins are still beta. #295
- LensDistortion: fix loading PFBarrel files. #296
- Label parameters now use both columns in the parameters panel.


## Version 2.3.13

- Fix default value for file premult in ReadSVG (should be premultiplied).
- HSV values in the viewer info lines are now computed from linear RGB. #286
- RGBToHSV, HSVToRGB, RGBToHSL, HSLToRGB, RGBToHSI, HSIToRGB: Use linear RGB values in computation. #286
- Tracker: fix bug where Transform tracking was wrong when using more than 1 point. #289


## Version 2.3.12

*Note*: all github issues were moved to https://github.com/NatronGitHub/Natron/issues , and issue numbers in the change log now refer to this github repository.
Issue numbers up to version 2.3.10 refer to archived issues in https://github.com/MrKepzie/Natron/issues .

- Fix font selection in the plugins that render text (Text and Polaroid from openfx-arena). #269
- Python: add Effect.getOutputFormat() method.
- GCC 8.1 (used for the 2.3.11 binaries) breaks the timeline GUI, revert to GCC 7.3 for Linux builds. #279
- Disable crash reporter in official binaries (requires maintenance to get it working again), and add crash reporter code to the source tree.


## Version 2.3.11

- User Guide: Add documentation on tracking and stabilizing.
- FrameBlend: Add Over operation, add decay parameter, and fix bugs.
- Fix Python Pseudo-random number generators random(min,max,time,seed) and randomInt(min,max,time,seed).
- Shadertoy: Document the process to adapt a shader from shadertoy.com to the Shadertoy plugin.
- Support FFmpeg 4.0 in the ReadFFmpeg and WriteFFmpeg plugins.


## Version 2.3.10

- Add "Overwrite" checkbox to writers to avoid re-rendering the whole sequence. #1683
- Writers do not render the whole RoD on their input anymore (this may result in a huge speed improvement on some projects).
- Fix bug where effects could be marked as pass-through if their RoD was larger than the project format. #1578
- Add python method setCanAutoFoldDimensions(enable) to Double2DParam and Double3DParam.
- Fix several plugins when included in a PyPlug: ColorSuppress, HSVTool, ImageStatistics, Ramp, Shuffle, Reformat. #1749
- Fix Matrix3x3 and Matrix5x5 GUI (y was reversed).


## Version 2.3.9

- Numerical text fields (aka SpinBoxes) are now auto-reselected when validated. #1737
- When a node is selected, make its inputs/outputs more visible.
- Node shape is now thinner in the node graph.
- In the node graph, the cursor now really reflects what a mouse click would do.
- All nodes inside a backdrop can be enabled/disabled using the "D" key. #1720
- Fix the "." shortcut for creating a Dot in the nodegraph on non-French keyboards.
- Only auto-connect a newly-created node to the input of the selected node if it cannot have an input itself.
- Made more clear what the "LUT" tab in the project settings is for. #1744
- Better "hide all parameters without modifications" behaviour. #1625
- Only the keypad number keys should be used to nudge Bezier/tracker, regular number keys switch the viewer. #1582


## Version 2.3.8

- Fix crash when Viewer/maxNodeUiOpened=1 in the preferences.
- Fix bug where an exported PyPlug would not have a correct Python syntax if a string had a backslash followed by newline (as may be seen in Shadertoy sources).
- Fix behaviour of loop/bounce in the Read node when there is a time offset. #1734
- G'MIC plugins by Tobias Fleischer are now bundled with the binary distributions (beta).
- Fix bug where the "&" character was not displayed in the plugin creation menus.


## Version 2.3.7

- The viewer timeline can now display information as timecode instead of frames (see TC/TF choice next to fps below the timeline)
- Disabled Merge nodes (and other nodes with input A and B) now always pass-thru the B input. Preferences should never affect the render results.
- Shuffle now passes through B by default, and has a new toggle parameter "setGBAFromR" to disable automatically setting G B and A from R.
- Grade: Add "Reverse" option to apply the inverse function. Usage: clone or copy-paste a Grade node, insert it downstream of the original node, and check "Reverse" in the downstream Grade.
- Fix RunScript (the bugs were in ReadOIIO and Natron), and better document it.
- GIF format is now read and written by ReadFFmpeg (most GIFs these days are animated).


## Version 2.3.6

- Fix bug when using PyPlugs containing Shadertoy (and possibly other plugins too). #1726 #1637
- Fix bug when creating a group from a plugin with invisible inputs (e.g. Shadertoy).
- Fix bug where Natron would crash when the "clear all panels" button is pressed. #1729
- Fix bug where Roto and RotoPaint lifetime would change randomly. #1707

### Plugins

- ReadOIIO/ReadPNG: "Image Info..." gives a more explicit message, containing the filename and more info.
- Fix bug in all OCIO plugins where GPU render is wrong if (un)premult is checked (disable GPU render in this case).


## Version 2.3.5

### Plugins

- ReadOIIO: fix a bug where the Read nodes are not properly restored when timeOffset is used. #1711
- ReadOIIO: add options for reading RAW files: rawUserSat, rawHighlightMode, rawHighlightRebuildLevel.
- DenoiseSharpen: fix a bug where the plugin would not abort processing when required.
- ColorCorrect: fix luminance computation when applying saturation. #1706
- Reformat: add a checkbox to use the input RoD instead of the input format (useful when preceded by a crop).
- ContactSheet/LayerContactSheet: correctly set the format when the output size is changed.


## Version 2.3.4

- Binaries distributed through Natron's web site are now built with 8-bit x264. 10-bit x264 (introduced with 2.2.6) causes too many compatibility issues. There are other codecs that support 10-bit output (especially ProRes, vc2, libopenjpeg, libvpx-vp9, and x265 on some systems). In order to get 10-bit x264, it is recommended to encode a quasi-lossless using one of these codecs, and then transcode with a ffmpeg binary capable of encoding 10-bit x264.
- Work around a possible Qt/Linux  bug where tablet events have a negative pressure on Wacom Intuos tablet. #1697
- Binaries: add 10-bit HEVC encoding, Cisco openh264 encoding, VidVox Hap encoding.

### Plugins

- Upgrade SeExpr to version 2.11.
- Grade: add a "Normalize" button to automatically compute the clack and white points.
- Matrix3x3, Matrix5x5: new plugins, apply a 3x3 or 5x5 custom filter.
- ColorCorrect: Fix wrong render for input values outside the [0-1] range. #1703
- ReadOIIO: Adjust Maximum Thr. (used when reading RAW camera files) should default to 0.0. #1705


## Version 2.3.3

- Fix computation of remaining time when rendering.
- Fix loading third-party plugins on Linux. #1682

### Plugins

- ColorLookup: add "Master Curve Mode" parameter, which enable selecting different algorithms to apply the tone curve with more or less color shifting. These curve modes are inspired by [RawTherapee](http://rawpedia.rawtherapee.com/Exposure#Curve_Mode). Also add the possibility to compute and display the RGB histogram of the source input.
- WriteFFmpeg: support 10-bit DNxHR 444 and DNxHR HQX (and fix a related FFmpeg bug).
- Shadertoy: rework many presets so that they work better with Natron, especially the effects in the Blur, Effect, and Source categories. Most blur effects can also be modulated per-pixel using the "Modulate" input to get Z-dependent blur.
- Shadertoy: new presets: Blur/Bokeh Disc, Blur/Mipmap Blur, Effect/Anaglyphic, Effect/Bloom Paint, Effect/Sawnbringer 4bit, Effect/Sharpen, Effect/CRT, Effect/Fisheye, Effect/Image Cel Shade, Effect/Kaleidoscope, Effect/Noisy Mirror, Effect/Quad Mirror, Effect/Q*Bert-ify, Effect/Stripes, Effect/Vignette, Source/Cloud, Source/Cloudy Sky, Source/Disks, Source/Fireball, Source/Flash, Source/Seascape, Source/Star Nest, Source/Voronoi
- Shadertoy: add iChannelOffset extension.
- LensDistortion: add cropToFormat parameter (true by default), to avoid computing areas outside of the project frame.


## Version 2.3.2

- Merge: fix bug where the alpha from the B input would be used for all consecutive merge operations, rather than updated at each operation. #1648


## Version 2.3.1

- Python: Fix the setTable() function of the PathParam class.
- Windows: Fix a bug where most image formats would not read and write correctly.


## Version 2.3.0

- Fix lots of bugs when loading older Natron project files.
- Internal changes: implement a new OpenFX multiplane suite.


## Version 2.2.9

- Fix a bug where the channel selector would be wrong when loading older projects (e.g. Spaceship).

### Plugins

- SpriteSheet: convert a sprite sheet to an animation.


## Version 2.2.8

- OpenGL interact is now always affected by transforms even if there is motion blur.

### Plugins

- Radial, Rectangle and generators: when the Extent is set to Size, and Reformat is not checked, Bottom Left and Size can be animated.
- add Box filter to Transform, CornerPin, GodRays, and all Distortion nodes.
- ContactSheet, LayerContactSheet: Make a contact sheet from several inputs, frames or layers (beta)


## Version 2.2.7

- Reduce noise on the roto shape borders #1594

### Plugins

- ReadOIIO: fix bug when reading EXRs with datawindow different from displaywindow.
- (beta feature) Inpaint: New plugin. Inpaint the areas indicated by the Mask input using patch-based inpainting. Please read the plugin documentation.


## Version 2.2.6

- Multi-dimensional parameters don't automatically fold into a single dimension, except for scale and size params.
- Binaries distributed through Natron's web site are now built with 10-bit x264 and 10/12-bit libvpx-vp9 support. That means the produced video files may be unplayable on some hardware (e.g. phones or TVs), but Natron should really be used to produce digital intermediates with the highest possible fidelity, which can then be transcoded to more suitable distribution codecs.
- Better cache usage for Readers, ReadOIIO does not use the OIIO cache anymore (partly due to https://github.com/OpenImageIO/oiio/issues/1632).
- Fix a bug where custom OpenFX plugins directories would be ignored #1584
- Add a documentation chapter on importing camera data from PanoTools-based software (PTGui, PTAssembler, Hugin).

### Plugins

- WriteFFmpeg: the preferred pixel coding and bit depth can now be selected, which is very useful for codecs that propose multiple pixel formats (e.g. ffv1, ffvhuff, huffyuv, jpeg2000, mjpeg, mpeg2video, vc2, libopenjpeg, png, qtrle, targa, tiff, libschroedinger, libtheora, libvpx, libvpx-vp9, libx264, libx265).
- WriteFFmpeg: Bitrate-based (CBR) encoding was removed from the following codecs in favor of quality-based (VBR) encoding, mainly because CBR should be used in 2-pass mode (using handbrake or the ffmpeg command-line tool): mpeg4, mpeg2video, mpeg1video, flv.
- ColorCorrect: changed the Contrast formula to make adjustments more intuitive, see https://compositormathematic.wordpress.com/2013/07/06/gamma-contrast/ - this may affect existing projects that used the previously buggy Contrast parameter.
- LensDistortion: add PanoTools/PTGui/PTAssembler/Hugin model.
- Card3D can now import/export chan files from Natron, Nuke, 3D-Equalizer, Maya, etc., and txt files from Boujou.
- Card3D and CornerPin: only show things that are in front of the camera. In cornerPin, point 1 is always considered to be in front.
- Noise, Plasma: result is now reproductible (a given render always gives the same result).
- ReadOIIO: add advanced options for reading RAW files.
- STMap: Use the format of the Source input rather than its RoD to determine the texture size (useful when using an STMap written by LensDistortion).
- SmoothBilateral, SmoothBilateralGuided, SmoothRollingGuidance: The Value Std Dev. was clamped by CImg to a rather high value (0.1), making the filters almost useless. Fixed.


## Version 2.2.5

- Fix undo when manipulating 2D points in the viewer interact #1576
- Fix manipulating the interact plugin on non-retiming inputs of retiming effects (e.g. the Retime Map in Slitscan) #1577
- Fix exporting curves to ascii (eg ColorLookup), and values for xstart, xincr and xend can now be simple expressions.

### Plugins

- DenoiseSharpen: the output is now the noisy source when Noise Analysis is not locked. It is easier to see where there is noise that way, and it also makes the plugin usable in Resolve (which calls render even if non-significant parameters are changed)
- Generators now may set the output format when Extent=Size (as they do when Extent=Format or Extent=Project).
- Rework many plugins so that they work better in DaVinci Resolve (all generators including Radial and Rectangle, CopyRectangle, DenoiseSharpen, LensDistortion, HSVTool, ImageStatistics, Position)
- Card3D (beta): Transform and image as if it were projected on a 3D card.


## Version 2.2.4

- Write: remove Python page, add Info page
- ReadFFmpeg: fix "Image Info..." button (which calls ffprobe) when file path is relative to a project variable
- fix high-resolution application icons

### Plugins

- Readers and writers now only get the colorspace from the filename if it is before the extension and preceded by a delimiter
- BilateralGuided: bug fix
- Natron can now use plugins compiled with the DaVinci Resolve OpenFX SDK (which assumes that the host is Resolve), such as the Paul Dore plugins (see https://github.com/baldavenger/). These plugins may require CUDA runtime library to run. It can be found in the Resolve installation. On macOS, execute `cp "/Applications/DaVinci Resolve/DaVinci Resolve.app/Contents/Libraries/libcudart.dylib /Applications/Natron.app/Contents/Frameworks/libcudart.7.5.dylib`


## Version 2.2.3

- add proper quality options to WriteFFmpeg, including CRF-based encoding for libx264.
- the online documentation for Read and Write now show the documentation of the underlying plugin.
- fix bug in the recent files menu #1560
- fix reading of transparent PNG #1567
- fix clearing error message for readers/writers.
- disable MXF writing (too many constraints, use an external transcoder)
- fix MKV writing


## Version 2.2.2

This is a bug-fix release

- fix hue display in the viewer #1554
- EdgeBlur now has an optional Matte input used to compute the edges #1553
- fix reading image sequences that do not have frame number 1 in them #1556
- better/simpler GUI and documentation for the file dialog.


## Version 2.2.1

This is a bug-fix release.

- fix a bug with the file dialog when network drives are detached on Windows
- the "Open Recent" menu now shows the directory name if there are several files with the same name.

### Plugins

- STMap: was broken in 2.2, fix it.
- WritePNG: fix writing 16 bit PNG


## Version 2.2

- OpenGL rendering is enabled by default for interactive editing in plugins that support it (but still disabled for background rendering)
- Roto & RotoPaint: ellipses and circles are more accurate #1524
- When a plugin is not available with the right major version, use the smallest major version above for better compatibility (before that change, the highest major version was returned)
- Natron can now be launched in 32-bits mode on macOS
- Documentation is now licensed under CC BY-SA 4.0, and external contributions are welcome
- Organize nodes documentation
- New project formats: HD_720, UHD_4K, 2K_DCP, 4K_DCP

### Plugins

- The plugins that were made available as beta features in the 2.1 releases are now considered stable:
    - DenoiseSharpen: new wavelet-based denoising plugin
    - EdgeBlur: Blur the image where there are edges in the alpha/matte channel.
    - EdgeDetect: Perform edge detection by computing the image gradient magnitude.
    - EdgeExtend: Fill a matte (i.e. a non-opaque color image with an alpha channel) by extending the edges of the matte.
    - ErodeBlur: Erode or dilate a mask by smoothing.
    - HueCorrect: Apply hue-dependent color adjustments using lookup curves.
    - HueKeyer: Compute a key depending on hue value.
    - KeyMix: Copies A to B only where Mask is non-zero.
    - Log2Lin: Convert from/to the logarithmic space used by Cineon files.
    - PIK: A per-pixel color difference keyer that uses a mix operation instead of a max operation to combine the non-backing screen channels.
    - PIKColor: Generate a clean plate from each frame for keying with PIK.
    - PLogLin: Convert between linear and log representations using the Josh Pines log conversion.
    - Quantize: Reduce the number of color levels with posterization or dithering
    - SeExprSimple: new simple expression plugin with one expression per channel
    - Sharpen & Soften: new plugins.
    - SlitScan: Per-pixel retiming.
- SeNoise: fix bugs in the Transform parameters #1527
- PIKColor: do not expand region of definition
- Shadertoy: support iDate, add presets, fix CPU rendering #1526
- Transform & CornerPin: additional "Amount" parameter to control the amount of transform to apply.
- ColorLookup: fix a bug where output was always clamped to (0,1) #1533
- Grade: fix a bug where negative values were clamped even when gamma=1 #1533
- STMap, IDistort, LensDistortion, Transform, CornerPin: reduce supersampling to avoid artifacts
- LensDistortion: add STMap output mode, add undistort output, add PFBarrel and 3DEqualizer distortions model, add proper region of definition support.
- RotoMerge: a merge plugin that takes an external mask as the alpha for the A input.
- WriteFFmpeg: DNxHD codec now supports DNxHR HQ, DNxHR SQ and DNxHR LB profiles.


## Version 2.1.9

- Read/Write: Do not automatically set parameters when changing the filename (#1492). Creating a new Reader/Writer still sets those automatically.
- ctrl-click on a node in the nodegraph (cmd-click on Mac) now opens its control-panel (same as double-click)
- Curves with a single keyframe can now have a slope.
- Fix gamma=0 in the viewer
- Fix a bug where removing all control points from ColorLookup would crash the application
- Fix bugs in curves drawing.
- Fix potential crashes when using KDE on Linux
- Fix a bug where Roto strokes drawn at a different frame than the current frame would disappear
- (macOS) Fix a bug where the interface would become very slow after a String parameter is disabled or enabled

### Plugins

- ColorWheel: antialiased rendering
- Rectangle: add rounded corners
- PIKColor: fix black rims issue #1502, rework & optimize
- PIKColor: remove hard limits on parameters b85f558
- Grade & Gamma: fix behaviour when gamma=0
- Shadertoy: support iChannelResolution


## Version 2.1.8

- Fix a bug where several images with file names that contain two numbers would be be considered as a sequence even if both numbers differed.
- Fix a bug where a disabled Merge node would pas input A if the preferences say Merge should auto-connect to B (#1484)
- Node Graph: hints for possible links between nodes are now only active when holding the Control key (Command on macOS) (#1488)
- Roto: The default shortcuts to nudge Control Points has been changed to the num-pad 2,4,6 and 8 keys instead of the arrow keys
which were conflicting with the timeline shortcuts. (#1408)
- Fix a bug where the output channels of the Shuffle node could forget their link or expression (#1480)
- Fix a bug where the focus on parameter would jump randomly (#1471)

### Plugins

- Rectangle: antialiased rendering + remove the "black outside" param
- Radial: antialiased rendering (can render an antialiased disc or ellipse when softness=0)
- Merge: fix a bug where the "A" checkbox of the B input would always be turned off when an RGB clip is connected. This is now done only if the user never toggled that checkbox.
- (beta feature) EdgeDetect: Perform edge detection by computing the image gradient magnitude.
- (beta feature) EdgeBlur: Blur the image where there are edges in the alpha/matte channel.


## Version 2.1.7

- Fix a bug where PyPlugs would not load if the PYTHONPATH environment variable was set

### Plugins

- (beta feature) SlitScan: Per-pixel retiming.


## Version 2.1.6

- Fix a bug where Natron would freeze or be extremely slow when using big node graphs

### Plugins

- DenoiseSharpen: Use a more intuitive "Sharpen Size" parameter instead of "Sharpen Radius", and do not sharpen the noise. Add "Denoise Amount" parameter, which can be set to 0 to sharpen only.
- ErodeBlur: fix the "Crop To Format" parameter (which did not work)
- (beta feature) HueCorrect: Apply hue-dependent color adjustments using lookup curves.
- (beta feature) HueKeyer: Compute a key depending on hue value.


## Version 2.1.5

- Introduce the notion of "Format", which is basically the area of the image to be displayed (similar to the display window in OpenEXR). Each clip has a format attached, so a project can contain images of different sizes.
- Fix a bug where deprecated plugins would not be loaded from project file 2561778
- macOS: clicking the dock icon now raises all windows
- macOS: fix ColorLookUp curves parameter display
- PyPlug: fix a bug where removing a node inside a Group would break any expression on its siblings
- Reader: fix a bug where copy/pasting a node would display a "Bad Image Format" error
- The whole user interface now uses the same font, and dialogs were cleaned up to use standard buttons
- Roto: fix a bug where the selected tool in the viewer would not refresh properly
- Fix a bug where Natron would not work properly when installed in a directory containing unicode characters
- OpenEXR: fix a bug where auto-crop files would not have their origin placed correctly

### Plugins

- Crop: add the "Extent" choice, to chose either a predefined format or a custom size
- Blur: add the "Crop To Format" option.
- Reformat: if input has a format, use it to compute the reformated output.
- NoOp: can also set the format.
- Shuffle: re-enable the "Output Components" choice"
- Premult/UnPremult: don't try to check processed channel when rewiring the input
- (beta feature) ErodeBlur: Erode or dilate a mask by smoothing.
- (beta feature) KeyMix: Copies A to B only where Mask is non-zero.
- (beta feature) PIK: A per-pixel color difference keyer that uses a mix operation instead of a max operation to combine the non-backing screen channels.
- (beta feature) PIKColor: Generate a clean plate from each frame for keying with PIK.
- (beta feature) Sharpen & Soften: new plugins.
- (beta feature) EdgeExtend: Fill a matte (i.e. a non-opaque color image with an alpha channel) by extending the edges of the matte.


## Version 2.1.4

- Windows: Fix a bug where the UI would freeze for a long time when reading files over a network share
- Python: Add ExprUtils class that adds helpers for FBM and Perlin noise (taken from Walt Disney Animation SeExpr library)
- Tracker: fix add/remove jitter motion types
- Fix creation of SeNoise node
- Fix a bug where the data-window would not be read correctly with auto-crop EXR image sequences
- Fix a bug where the group expand/fold feature would not work correctly


## Version 2.1.3

- Gui: sliders have a cleaner look with less ticks and a round handle 231c7f7
- fix bug where the OFX plugin cache could be wrong if OpenGL was disabled 32c1532
- fix dynamic kOfxSupportsTiles handling
- add more properties to the "Info" node panel
- the log window now becomes visible whenever a message is sent
- Fix a bug where entering a Group node could crash Natron
- Fix a bug where copy pasting a Group could loose expressions/links used nodes within the Group
- Fix a bug when reading auto-crop EXR image sequences
- Fix a bug where a project could use all the RAM available plus hit the swap when reading scan-line based multi-layered EXR files

### Plugins

- (beta feature) SeExprSimple: new simple expression plugin with one expression per channel
- (beta feature) DenoiseSharpen: new wavelet-based denoising plugin
- (beta feature) Log2Lin: Convert from/to the logarithmic space used by Cineon files.
- (beta feature) PLogLin: Convert between linear and log representations using the Josh Pines log conversion.
- (beta feature) Quantize: Reduce the number of color levels with posterization or dithering
- ImageStatistics: can now extract the pixels with the maximum and minimum luminance, as well as their values


## Version 2.1.2

- Viewer: A new button can now force full-frame rendering instead of the visible portion. This may be useful to remove borders artifacts when panning/zooming during playback
- Fix a bug where the Glow node would not work correctly
- Windows: Fix a bug where the 32-bit version would crash on launch with AMD Graphic Cards
- Fix a bug where the Read node would sometimes show an error dialog but everything was in fact fine
- Fix a bug where changing the output filename in a Write node would reset encoder specific parameters
- Tracker: when clicking "Set Input RoD" in the From points of the corner pin, automatically re-compute the To points over all keyframes
- Tracker: A bug was found in the internal algorithm when tracking with a rotation/affine model. This was fixed in co-operation with Blender developers
- Fix a bug where the .lock file of a project would not go away even if closing Natron correctly
- Fix a bug where expressions would not work in some circumstances


## Version 2.1.1

- Fix a bug where enabling GPU rendering from the settings would not be taken into account correctly by the ShaderToy node
- Fix a bug where panning the viewport during playback could show banding artifacts
- Fix a bug where the Reformat node would not work properly when loading a project and then switching the Type parameter
- Fix a crash when adding a control point to a roto shape with CTRL + ALT + LMB
- Fix a bug where the writing of the OpenFX plug-ins loading cache was not thread-safe. Multiple Natron processes on a same node of a render farm could corrupt the cache thus failing some renders because plug-ins could not load.
- The Dilate/Erode nodes now have the Alpha checkbox checked by default and also have a parameter to expand the bounding box
- The Auto-Turbo mode is now also enabled when writing out on disk


## Version 2.1.0

- The point tracker was completely reworked. It now uses libmv (from Blender). It now allows tracking different motion types (translation, rotation, scaling, perspective) and can be used for anything that needs match-moving or stabilizing.
- Readers/Writers are now all under the same Read/Write node. If 2 readers/writers can decode/encode the same format, a drop-down allows one to choose between them.
- Python: it is now possible to pass extra properties to the createNode function to control how nodes are created, see (Python reference)[http://natron.readthedocs.io/en/master/devel/PythonReference/NatronEngine/App.html#NatronEngine.NatronEngine.App.createNode].
- (beta feature) New documentation for Natron: Whenever pressing the "?" button in the properties panel of a node, Natron will open-up a page in your web-browser with documentation for this node. Natron also has a user-guide that is work in progress.
You may contribute to this user guide, follow (these)[http://natron.readthedocs.io/en/master/guide/writedoc.html] instructions to enrich the documentation.
- (beta feature) Shadertoy is a new plugin that allows writing plugins using GLSL fragment shaders. It supports both GPU rendering using OpenGL and CPU rendering using Mesa.
- (beta feature) OpenGL rendering is now supported (enable it in Preferences/GPU rendering). Tested with the Shadertoy plugin and the HitFilm Ignite plugins.
-  ColorLookup now has a background that makes it easier to use as a color ramp.
- (beta feature) TextFX is a new text plugin with more features than the original text node(s).
- (beta feature) ReadCDR is a new reader plugin that supports CorelDRAW(R) documents.
- (beta feature) ReadPDF is a new reader plugin that supports PDF documents.


## Version 2.0.5

- Viewer: The number keys now always switch input A when not shifted, and B when shifted, even on keyboards where numbers should be shifted (such as French AZERTY).
- Viewer: Reworked the wipe modes. added Onion Skin and stack modes.


## Version 2.0.3

- Fixed a bug where some image sequences would fail to read when a first frame would be missing
- Fixed a bug where a PyPlug containing another PyPlug would fail to load in some cases
- Fixed a bug where the play button would not be pressed on all viewers during playback
- Python: add a function to File parameters to reload the file
- Fixed a bug where the gui could stop giving feedback when rendering
- CTRL + left mouse button click can now be used on sliders to reset to their default value
- Fixed Python call to the onProjectSave callback which would not work


## Version 2.0.2

- Expressions are now persistent: it can become invalid if a condition is not met currently to successfully run the expression, but can become valid again automatically.
- Layers/Channels are now persistent: when copy pasting small "graphlets" or even creating PyPlugs, they will be remembered for convenience. An error may occur next to the corresponding parameter if the channel/layer does not exist any longer. You may right click the drop-down parameter to synchronize the menu to the actual state of the node to see the layers available.
- Fix a bug where expressions would not be evaluated at the correct time for nodes outside of the tree currently being rendered
- Fix a bug where the Format parameter would be reset automatically for the Reformat node
- Fix a bug with QGroupBox stylesheet for PySide
- Fix a bug with keyframes for Rotoshapes where some control points would not get keyframed
- Fix a bug where a size parameter could get ignored from the project if with=1 and height=1
- Fix a bug with PNG reading: if a sequence of PNG would contain grayscale/RGB images then it would be assumed that the format of the first image in the sequence would be the format of the whole sequence.
- It is now possible to turn off the file dialog prompt when creating a Write node from the Preferences->General tab
- Write nodes now default their frame range to the project range
- Fix a bug where the Write node channels checkboxes would not be taken into account correctly
- Python API: add app.getActiveViewer() and app.getActiveTabWidget(), see Python reference for documentation
- Viewer: Whenever the B input is not set, set it automatically to the A input for convenience
- Drag and Drop: It is now possible to drag&drop images to anywhere in the Natron UI, not necessarily in the Node Graph. It is also possible to drop Natron projects or Python scripts.
- Copy/Paste: It is now possible to paste python code directly into Natron UI, which will be run in the Script Editor automatically if valid
- Node graph: improve performances
- Script Editor font and font size can now be customized from the Preferences-->Appearance tab
- Fix a bug where rendering in a separate process would always fail on Windows.
- WriteFFMPEG: fix a bug with multi-threading that was introduced with enhancements in 2.0.1 for certain codecs that do not support it


## Version 2.0.1

- Major performance improvement for ReadFFMPEG and WriteFFMPEG
- Fix crash received from crash reporter
- Roto: fix interaction with feather
- Roto: It is now possible to add points to a shape by pressing CTRL+ALT+click
- Roto: fix a bug where animating any parameter would crash Natron
- Python: add ability to query the *active project* (i.e: the top level window) with the NatronEngine.natron.getActiveInstance() function
- Python: fix issue where the argument of *saveProject(filename)* would be ignored


## Version 2.0

- Python: PyPlugs can now be used to create toolsets, such as Split And Join in the views menu
- New Glow PyPlug
- New bloom node
- The HSVTool node now has an analysis button to set the src color
- The file dialog performances have been greatly improved
- It is now possible to list all available drives in the file dialog on Windows
- New progress panel to manage renders to cancel, queue, pause or restart them
- EXR format reading/writing speed has been greatly improved
- ReadFFMPEG/WriteFFMPEG performances have been improved
- WriteFFMPEG has now a better interface to display possible format/codec combination
- The viewer now has the ability to pause updates so that no render is triggered upon any change that would modify the displayed image
- User interface for parameters has been improved and requires less mouse clicks
- Undo/Redo shortcuts (CTRL-Z or CMD-Z on Mac) now follow the mouse over focus indicated on the interface tabs
- The curve editor has received major speed enhancements when manipulating thousands of keyframes
- The dope sheet zoom is now always appropriate, even for still images
- Fixed issues on Linux/Windows where Natron interface would not display correctly on screens with high DPI
- Fixed issues on Windows where file paths with non ASCII characters would not be read/written correctly
- Fixed issues on Windows where reading from/writing to a network share would not work correctly
- Value parameters can now have Python expressions written directly in their spinbox and can be used as calculators
- A new demo project from Francois Grassard is available at [sourceforge.net/projects/natron](https://sourceforge.net/projects/natron/files/Examples/).
  It contains a fully-featured project demonstrating the use of a complex node-graph including usage of PyPlugs.


## Version 2.0rc4

- Write nodes now have a Frame Increment parameter which allows one to skip frames while rendering.
- The command-line parameters and Python API have been updated in this regard (see Python documentation).
- Fix multiple bugs when rendering a multi-layered exr
- Linux: when crashing, Natron will now print a backtrace if launched from the Terminal. This is temporary and will be soon replaced by a cross-platform crash reports handler.
- RotoPaint: enhancements in the rendering algorithm
- Color, Double and Integer parameters can now have an expression entered directly in a SpinBox for convenience
- NodeGraph: optimize for speed when the scene contains a lot of nodes and add auto-scrolling when reaching the border of the view


## Version 2.0rc3

- The Read node can now read multi-view EXR files. Decoding speed of EXR has been greatly improved.
- The Write node can now write multi-view and multi-layered EXR files. Encoding speed of EXR has been greatly improved.
- Viewer: The channel selected in the "Alpha channel" drop-down can now be overlayed on the image when using the "Matte" display channels
- The RotoPaint/Roto Transform and Clone tabs now have a viewer handle overlay to help manipulating the parameters
- DopeSheet and CureEditor: The scaling interactions with the bounding box of selected keyframes are now correct but may lead to keyframes being located at floating point times.
- A "P" indicator at the bottom right of a node will indicate that a node is a pass-through. Hovering the mouse over the "P" will indicate from which input this node is a pass-through of.
The pass-through input will also be indicated with a plain arrow whereas all other inputs will have their arrow dashed.
- Python API: it is now possible to retrieve the layers available on a node with the getAvailableLayers() function, see [Python Reference](http://natron.rtfd.org)


## Version 2.0rc2

- Python 2.7 API:
  - Parameters expressions
  - User-defined parameters
  - Script editor to control the application overall
  - User-defined python callbacks
  - Integration of Pyside to the GUI so that the interface is extensible with new menus and windows
  - Python API is available at http://natron.readthedocs.org
- Nodes group to have cleaner graphs with hidden sub-nodegraphs
- PyPlug: You can export a  group as a Python plug-in and it be re-used in any other project as a single node as you would use any other plug-in
- SeExpr integration within a node: http://www.disneyanimation.com/technology/seexpr.html
- New SeNoise and SeGrain nodes based on SeExpr
- RotoPaint node with Wacom tablets support
- DopeSheet editor: This is where you can control easily keyframes and clips in time for motion graphics purposes
- Render statistics: Available in the Render menu, use this to debug complex compositions
- New Text plug-in with much more controls than the previous Text node
- New TextPango node based on the Pango library to directly input Pango Markup Language (html-like),  see https://github.com/olear/openfx-arena/wiki/Pango
- Many new nodes, based on the ImageMagick library: ReadPSD, ReadSVG, Charcoal, Oilpaint, Sketch, Arc, Polar, Polaroid, Reflection, Roll, Swirl, Tile, Texture
- New nodes:
  - STMap
  - IDistort
  - LensDistortion
  - TimeBlur
  - OCIODisplay node
  - GmicEXPR, to enter G'MIC expressions
- Rewrote entirely the WriteFFMPEG and ReadFFMPEG nodes. Most widely used codecs are supported
- New merge operators: grain-extract, grain-merge, color, hue, luminosity
- New gamma and gain controllers on the viewer
- Multiple viewers can now have their projection synchronised to enhance image comparison
- Support for multi-layered workflows for cleaner graphs
- Better support for multi-view workflows
- Various performance and stability enhancements across the board


## Version 1.2.1

- New GodRays and DirBlur nodes.
- New RGBToHSI/HSIToRGB YUVToRGB/RGBToYUB YCbCrToRGB/RGBToYCbCr nodes
- Fixed a bug where some TIFF files would not read correctly on Windows versions of Natron
- FIxed a bug where a crash could occur with the Merge node with mix = 0
- Fixed a bug where ReadFFMPEG would sometimes decode incorrectly files with bit depth higher than 8
- Miscellaneous stability fixes


## Version 1.2.0

- Overlays on the viewer are now transformed by all Transform effects such as CornerPin,Transform
- The user interface colors can now be changed in the "Appearance" tab of the Preferences of Natron
- Bezier curves motion now have a constant or linear interpolation
- The dialog that pops up when trying to merge 2 clips that do not have a matching FPS is now a bit clearer regarding possible solutions
- Wacom support is now more intuitive and supported on all widgets that can zoom or pan.
- New "Image statistics" node to analyse various significant values from an image
- It is now possible to connect any node to a Writer node

### Bug fixes

- ReadFFMPEG would crash when reading video files with a videostream bitdepth > 8bit
- ReadFFMPEG would crash when reading image sequences
- The viewer would not redraw correctly
- The nodegraph would not redraw correctly, hence producing a latency effect
- Readers would not recognize some image sequences
- Some TIFF files would not be read correctly by the ReadOIIO node

### Known issues

- Stereo workflows are broken and will be re-introduced with a more
  clever approach in the next version. The only way for now is to use
  a Switch node.


## Version 1.1.0

- Fix stability of the software as a whole. This build has been reported to be robust to several hours of work.
- The tracker node can now be offset to track elements that go beyond the bounds of the image
- The roto node interaction has been improved:
- The composing of selection is now easier:
    - A new button can now toggle on/off the click capture of the bounding box of selected points
    - The smooth/cusp options are now applied with smaller steps and depending of the zoom factor
    - A simple left click is required to cycle through tool buttons and a right click to open the menu
    - A new button in the settings panel allows one to clear the animation of the selected Beziers
    - Only the keyframes of the selected shapes are now displayed on the timeline instead of all shapes keyframes
- CurveEditor: added a filter to display only nodes containing the filter
- CurveEditor: double-clicking the item of a node will open the settings panel much like a double-click in the NodeGraph does
- The interpolation submenu of the animation menu of the parameter is working again
- A simple click on an arrow of the node graph no longer disconnects nodes to prevent mistakes, instead now, to disconnect only with a simple click it is required to hold the control modifier.
- Playback: The behaviour when using multiple viewers is now much more logical: all viewers are kept in sync and follow the frame range of the viewer that started the playback. The frame range is now per viewer.
- The frame range is now a property of the project: Each time a Reader node the frame range of the project is unioned with the frame range of the sequence read (unless the Lock range parameter is checked). New viewers that have their frame range untouched will use the project frame range by default.
- New nodes: Add, Multiply, Gamma, ColorConvert, SharpenInvDiff, SharpenShock


## Version 1.0.0

- Transform effects (such as Transform, CornerPin, Dot, Switch) now concatenates: the filtering
is now only applied by the "bottom" node of the transform chain. For example if 2
Transform nodes are setup one after another, the first with a scale of 0.1 and the second
with a scale of 10 then only the downstream node will be rendered with a scale of 1.
- The font of the application and its size are now customizable in the preferences, however a change to these settings requires a restart of Natron. The new default font is "Muli": https://www.google.com/fonts/specimen/Muli
- We slightly adjusted how caching works in Natron which should globally make the software much faster. Previous versions of Natron had what's called an "Agressive caching" behaviour: every image of every node was cached in RAM, resulting in heavy memory usage and sometimes degraded performances. The new default behaviour is to cache the output of a node only if:
    * Several outputs are connected to this node
    * The node has a single output, but that output has its settings panel opened (Meaning the user is heavily editing the output effect and would like the input branch being in the cache)
    * The node has its preview image enabled (in interactive session only)
    * The node is using several images at different times to compute the result of the output (e.g. a retimer node)
    * The parameter "Force caching" in the "Node" tab of the settings panel is checked
Aggressive caching can however make the interactivity of Natron slightly faster (when using it in GUI mode) but would not be any useful in background render mode, so make sure it is checked off when rendering on disk.
You can by-pass this behaviour and come-back to the original "Aggressive caching" solution by turning it on in the Preferences of Natron. At least 8GiB of RAM are required to use aggressive caching, 16GiB  are recommended.
- New HSVTool node to adjust hue, saturation and brightnes, or perform color replacement.
- New HSVToRGB & RGBToHSV nodes to convert between these 2 color-spaces
- New Saturation node to modify the color saturation of an image.
- New DiskCache node. This node allows one to cache a branch of the compositing tree to re-use it later on without re-computing the images. This cache is persistent on disk and is saved between 2 runs of Natron. You can configure the location and maximum size of the cache in the preferences of Natron; in the Cache tab.
- A new progress bar will display the progression while loading a project
- When zooming out of the node-graph, all texts on nodes / arrows will be hidden to increase performances when handling huge compositions.
- Tracker: all tracks are now multi-threaded for better performances. Also fixed a bug where the overlay displayed while tracking wasn't matching the underlying displayed image.
- Roto: Selected points can now be dragged from everywhere within the bounding box instead of only the cross-hair.
- Roto: It is now possible to move a Bezier just by dragging a part of the curve where there is no control point.
- Roto: Holding shift while dragging a scale handle of the bounding box will now scale only the half of the shape on the side of the handle
- Improved parameters alignment and spacing in the settings panel
- A new tab in the preferences is now dedicated to plug-ins management. You can now choose to enable/disable a plug-in. This can be seen as a blacklist of the plug-ins you don't want to use. By default most TuttleOFX nodes that are redundant with the bundled nodes will be disabled.
- Also another per plug-in control has been added to regulate whether the a plug-in should be aware of zoom levels or not. Zoom level aware means that a plug-in will attempt to render images at lower resolution if the viewer is zoomed-out or if proxy mode is enabled. This setting is set by the plug-in internally, but some plug-ins are known to be bugged (they flag that do support zoom levels but in fact they don't).
- A new changelog tab in the About window is now available
- Roto: When restoring a project, the default tool will be "Select All" instead of "Bezier"
to avoid creating new beziers by mistake
- Timeline: when pressing the left and right arrows of the keyboard, the cursor will no longer cross the bounds of the timeline but loop over the range instead.
- Viewer: the drop-down to select the currently visualized channels now reflects the current choice with a specific border color for each options.
- A new Auto-turbo setting has been added: when enabled, the Turbo-mode (originally toggleable with the button on the right of the media player) will be enabled/disabled automatically when playback is started/finished. You can turn on/off this preference in the settings (NodeGraph tab) or in the right click menu of the node-graph.
- Transform: When holding down the SHIFT modifier and controlling the translate handle on the viewer, the direction will be constrained to either the X or  Y axis.
- Fixed a crash on windows when connecting nodes
- Fixed a bug on windows where the properties pane would overlap the viewer if placed below it
- Fixed a bug where the locale won't be taken into account and files with accents wouldn't be correctly displayed in the file dialog
- Viewer: fixed a bug when the "Auto-wipe" preferences in the settings was disabled. The wipe would still show up automatically.
- Fixed a bug where the extra OpenFX plug-ins search paths would be ignored
- Backdrop: only move nodes which are initially within the backdrop, not the ones that are crossed when moving it.
- Nodegraph: zooming is now done under the mouse cursor
- Readers: when a file changes externally, don't reload it automatically, instead a warning is displayed on the viewer and it is up to the user to reload it with the button created specifically
for the occasion. The warning notification can be disabled in the preferences of Natron. The tooltip of the field with the filename now indicates the last modification date of the file.


## Version 1.0.0rc3

- The internal renderer now estimates the amount of RAM needed by a compositing tree to render out a single frame and will thus limit the number of parallel renders so that all parallel renders can fit in RAM if possible. Before this change the renderer would only take into account CPU load which would seriously slow down computers without enough RAM to support all the CPU power available.
- Focus has been re-worked through all the interface so the focus switches correctly among the widgets when pressing Tab. Drop-downs can now get the focus so the user can
scroll the items by pressing the up/down arrows. Checkbox can now also have focus and you can check/uncheck them by pressing the space bar. Left toolbar buttons also get the focus and you can expand them by pressing the right arrow.
- Added possibility to move the timeline from anywhere in the interface, assuming the widget your mouse is currently hovering doesn't interpret those key-binds for another functionality.
- Focus is now indicated by a orange border around the widget that currently owns it.
- The node-graph navigator has been speeded-up, there was a bug where everything was rendered twice.
- A new button in the settings panel of a node can now hide all parameters that do not have any modification.
- It is now possible to close a settings panel by pressing the Escape key when hovering it
- When double-clicking a backdrop node and holding down the control key, this will clear all settings panel currently opened in the properties bin, and open the panels of all the nodes within the backdrop.
- It is now possible to zoom the range of a slider around the current position by holding certain modifiers: Hold CTRL to zoom-in x10, hold CTRL + SHIFT to zoom-in x100. This can help adjusting precisely a parameter value
- It is now possible to extract one or more nodes from the graph by pressing CTRL + SHIFT + X or via the right click menu. This will keep the connections between all extracted nodes but remove them from the surrounding tree and shift them by 200 pixels on the right.
- It is now possible to merge 2 nodes (with a MergeOFX node) by holding CTRL + SHIFT and moving a node close to another one. The bounding box of both nodes should be green, indicating that a merge is possible.
- A new Info tab on each node now contains information about the format of images coming from each input and out-going from the node. This can help understand what data is really processed under the hood.
- New shortcut to set the zoom level of the viewer to 100% (CTRL + 1)
- New shortcut to toggle preview images for selected nodes: ALT + P
- Added the possibility to edit node names in the node graph by pressing the key N
- The backdrop node now has its name in the header affected by the font family and color. However the size of the name is controlled by a different parameter so the name and the content can have different font sizes.
- Roto: when selecting points with the selection rectangle, only points that belong to selected curves will be eligible for selection, unless no curve is selected, in which case all the points are eligible.
- Roto : when selecting points with the selection rectangle, if the SHIFT modifier is held down, it will not clear the previous selection. Also when holding down SHIFT, clicking on a selected point will remove it from the selection. Similarly, if selecting points with the selection rectangle but while holding down both SHIFT and CTRL will now allow one to keep the previous selection but remove from the selection the newly selected points.
- Roto : the beziers animation can now be controlled in the curve editor, as well as the per-shape parameters.
- The ColorCorrect and Grade nodes can now choose on which channels to operate on, including the alpha channel
- The viewer info bar font has been changed to the same font of the rest of the application and a line of 1 pixel now separates the Viewer from the information.
- The viewer refresh button will now be red when it is actively rendering (not using the cache).
- The turbo-mode button is now next to the FPS box of the viewer’s player bar instead of being on top of the properties bin.
- The paste/duplicate/clone nodes operations now position new nodes under the mouse cursor.
- The D (for disabling nodes) and CTRL+F (for finding nodes) shortcuts are now available across the UI. The same thing was applied for timeline interaction (such as seek next/previous/start/end,etc…) wherever it was possible.
- New Blender OpenColorIO-Config which is now the default one instead of nuke-default. Warning dialogs will show up if the current configuration is not the default one.
- New OCIOLook node to apply a look to the image. This node uses the 67 looks provided by the Blender OpenColorIO config.
- New luma Keyer node
- New ramp node
- New BlurGuided node using the CImg library. This is a faster bilateral blur
- New AdjustRoD node to enlarge/shrink the region of definition (bounding box) of an image
- A new button on the Transform node allows one to recenter the handle to the center of the input image.
- The project can now be versioned by pressing CTRL + ALT + SHIFT + S (or by the File menu). This will save the project and increment its version, e.g.:
  - MyProject_001.ntp
  - MyProject_002.ntp
  - ...
- The Tab dialog to create quickly a node now remembers the name of the last node that was created
- A BlurCImg node can now be created using the B key
- The right click menu of parameters now proposes 2 options for keyframes operations such as set key, remove key or remove animation. It can operate on either 1 dimension at a time or all dimensions at the same time.

### Bug fixes

- The tracker node now once again works on Windows.
- Fixed a bug where color dialogs wouldn't refresh the color until the OK button was pressed
- Fixed a bug where the bounding box of the image wasn't correct when using motion blur of the Transform node.
- Fixed a bug where the bounding box of roto beziers wouldn't take the feather distance into account.
- Fixed a bug where changing the number of panels in the property bin wouldn't have any effect
- Fixed a bug where CImg channels parameter wouldn't be saved into the project
- The ColorLookUp node’s curve editor now properly gets keyboard focus


## Version 1.0.0rc2

- New nodes using the CImg library :
  - Blur
  - Dilate
  - Erode
  - Bilateral
  - Noise
  - Denoise
  - Plasma
  - Smooth
  - Equalize
  - New Clamp node
- Re-written internal rendering engine. It now uses CPU at almost 100%. The default settings
in the preferences are set to tune the render engine for basic usage and are optimal
for a station with 8 cores. Some tuning may be needed for stations with huge number of cores
(24, 32...).
- Here's a description of the new settings controlling the multi-threading in Natron, use it wisely:
  - Number of render threads: This will limit the number of threads used by any rendering globally. By default this will use the number of cores of your CPU, indicated by the value 0.
  - Number of parallel renders: New in RC2, Natron now parallelise the rendering of frames by rendering ahead during playback or rendering on disk.  By default this is adjusted automatically and synchronised with the Number of render threads parameter so that it never exceeds the CPU maximum number of cores. Setting a value different than 0, will set the number of frames that will be computed at the same time.
  - Effect use thread-pool: New in RC2, Natron uses internally what is called a thread-pool to manage all the multi-threading and to ensure we never overload the CPU. This is a very efficient technology to avoid the system to spend to much time in scheduling threads by recycling threads. Unfortunately, some plug-ins expect threads to be fresh and new before they start rendering and using the application's thread-pool will make them unstable. In particular all plug-ins of The Foundry Furnace product seems to crash if used in a thread-pool environment. We recommend to uncheck this setting before using any of The Foundry Furnace plug-in. Natron will warn you if the setting is checked and you attempt to use any of The Foundry Furnace plug-in.
  - Max threads usable per effect: New in RC2, this controls how many threads a single node can use to render an image. By default the value internally is set to 4 if you select 0. Beyond that value we observed degraded performance because the system spends most of its time scheduling the threads rather than doing the actual processing. You may however set the value as you wish for convenience.
- The background renderer can now take an optional frame range in parameter with the following syntax:
  - NatronRenderer —w MyFirstWriter 10-40 -w MySecondWriter MyProject.ntp
  - If no frame range is specified, the whole frame range specified by the node will be rendered.
- The setting "Render in a separate process" is now off by default as it seems that rendering live is always a little bit faster due to the setup time of the second process.
- RGBLut plug-in has been renamed to ColorLookUp and now allows arbitrary input values range (instead of clamping input values to 0-1) and can now clamp output values with specific parameters (Clamp black/Clamp white). The curves can now be constrained to move either in X or Y direction by holding the control key.
- The keyframes in the curve editor and in the ColorLookUp plug-in can now have their value set by double clicking on their text. This also applies to the derivatives.
- Fixed the file dialog by changing radically its implementation making it faster and more reliable.
- Added a new Find node dialog that is accessible by pressing CTRL-F in the node graph or by the right click menu
- Natron will read correctly the pixel aspect ratio of the images and display them correctly. Due to an OpenFX limitation, if several images in a sequence don't have the same pixel aspect ratio, only the pixel aspect ratio of the first image in the sequence will be taken into account. This cannot be dynamic.
- When reading RGB opaque images, and using them as RGBA, Natron will set the alpha channel to 0 to match what other compositing software does. In some rare cases there might be issues with premultiplication state in some filter plug-ins. In particular the unpremult parameter of the filter nodes (such as Grade) will be checked and can cause a black image. If you really do not want to have support for RGB images, you can disable RGB support in the General preferences of Natron.
- Roto node will now output RGBA data by default. You can switch it to Alpha only when editing masks for maximum efficiency.
- Interface clean-up: We adjusted all drop-down menus so that they look more consistent  with the rest of the interface and on Windows the menu bar has also been redesigned.
- You can now click in the navigator window of the node graph to move the center the node graph on a position
- MacOSX retina displays are not supported yet (icons needs to be all reshaped) hence we disabled high DPI support when Natron is used on a mac.
- Adjusted slightly the ReadFFMPEG node to be more tolerant with files that may have failed to be read in the past.
- Fixed a few bugs with project paths
- The user can now simplify a project path or make it relative or absolute by right clicking any
filepath parameter.
- Fixed a few bugs with the render progression report
- Copy/Paste of a node will use an index-based copy differentiation instead of an incremental number of "- copy" appended to the original node name. For example: "Blur" "Blur.1" "Blur.2", etc...
- The project now contains more information visible in the Infos tab of the project settings. In particular, we added the following:
  - Original author name (the person who created the project) (read-only)
  - Last author name (the person who last saved this project) (read-only)
  - Creation date (read-only)
  - Last save date (read-only)
- Added a comments area where you can write anything the user might want to write. For example it can be used to add the license of the project, give a description of what it does, etc...
- The viewer FPS is now properly saved into the project file.
- Natron is now more flexible for plug-ins that do not respect entirely the OpenFX
specification so that more plug-ins can be used in Natron. In particular you can now
use the TuttleHistogramKeyer node.


## Version 1.0.0rc1

- New ResizeOIIO node to reformat footage. It internally uses the OpenImageIO library and offers numerous optimized filters. One should prefer Lanczos filter for downscaling and Blackman-harris filter for upscaling.
- New ColorMatrix node to apply a matrix to colors
- New TextOIIO node to render some text. The node is not finished and you currently have to set the name of a system font yourself. We will try to improve the node later on and propose more options.
- Rework of all the alpha premultiplication state of the workflow in Natron:
  1. All readers now have a "Premultiplied" choice, that is automatically set to what's found in the image file header. However some images are badly encoded and say they are not premultiplied but in fact they are and vice versa. To overcome the issue, the user can still modify the parameter if it is obviously wrong. You can assume that *readers always output alpha premultiplied images* (or opaque)!
  2. Writers have the same parameter and work kind of the same way: It detects what's the pre-multiplication state of the input-stream and set automatically the value it has found. However, again it can be wrong, so the user is free to modify the parameter.
  3. Readers output pixel components can now be specified. They will be set by default when loading and image, but the user can control it.
- Writers can now choose the format to render
- New node-graph bird view, though you cannot interact with it yet.
- New "turbo-mode": when enabled nothing but the viewer will be refreshed during playback for maximum efficiency. Mainly this overcomes the issue that all parameters animation refresh can be expensive during playback.
- New checkerboard mode for the viewer: when checked, everything transparent in the image will have a checkerboard behind. This can enable you to better appreciate transparency. You can control the color of the checkerboard and its size in Natron's preferences.
- Project paths: The project can now have path variables that allows you to express file paths relative to a variable instead of always using absolute file paths. This is great for sharing work with others and/or moving image files safely.By default there is always the variable [Project] that will be set to the location of your project file (.ntp).
- Project paths are to be used between brackets, e.g.:
  - [MyPath]myImage.png
- You can also express files in a relative manner to a variable, e.g.:
  - [MyPath]../../Images/myImage.png
- By default if you don't specify any project path but express the file in a relative manner, it will be understood as being relative to the [Project] path. For example, if [Project] is:
`/Users/Me/Project/`
Then
`../Images/Pictures/img.png`
would in fact expand to: `/Users/Me/Images/Pictures/img.png`
You can also have some project paths depending on other paths, e.g.:
```
[Project] = /Users/Me/Project/
[Scene1] = [Project]Footage/Scene1/
[Shot1] = [Scene1]001/
```
If you're using project paths, be sure to use them at the start of the file-path and no where else. For example
`C:\Lalala[Images]Images.png` would not be interpreted correctly.
Lastly, in the preferences of Natron there is an option in the General tab (disabled by default) to auto-fix file paths when you change the content of a project path or the variable name.
For example if you change
`[Project] = /Users/Me/Project/`
to
`[Project] = /Users/Me/MySuperProject/`
Then all file-paths that depended on this variable will be updated to point to the correct location of the file.
- File-paths are now "watched" by Natron: When a file changes outside of Natron, for example because another software have overwritten it or modified it, Natron will be notified and will reload the images.
- New shortcuts editor: you can now customise the entire keyboard layout for the application.
- Caching has been improved and should now be more aware of your system capabilities. It should strive for being as close possible to what the settings in the preferences are set to. Note that it might still need some tweeking on some platforms though because we're using system-dependents information to make the Cache work.
- You can now add control points/keyframes to curves by double-clicking on them. However, it doesn't apply for the Roto beziers.
- File dialog speed has been increased drastically
- ReadFFMPEG: improve stability a lot
- Parameters links and expressions are now displayed in the nodegraph (you can disable them in the right click menu).
- File Dialog: New preview viewer that allows you to visualise quickly what the selected image file/sequence corresponds to.
- Saving application's layout: You can now import/export the application's layout in the Layout menu. You can also change the default layout by setting the parameter in the preferences to point to a valid natron's layout file (.nl).
- Node presets: You can now import/export node presets. You can then re-use any configuration on any other project and share it with others.
- The command line renderer is back! You can pass it a project filename in arguments and render with it. For the final release we will also add the possibility to set a frame range for a writer.
- TrackerNode: more export modes: basically we added the possibility to export to a CornerPin where the "to" points would be linked against the tracks. We also added a stabilise mode which is in fact just a regular export to CornerPin with the "Invert" parameter of the CornerPin checked.
- Undo/Redo support was added for restoring default parameters
- The "link to..." dialog for parameters have been re-designed for a better user interface
- The "Tab" menu to quickly create a node has been slightly adjusted: you can now type in
anything any word , e.g. "Blur" and it will propose all types of Blurs.
- Value parameters can now have their increment based on where the mouse cursor is
- New nodes menu icons were made by Jean Christophe Levet.


## Version 0.96

- Roto can now output RGBA colors and all beziers have a blending mode. It is now easier to layer your work within the same roto node.
- New Dot node to break connections and make cleaner graphs
- New OCIOCDLTransform to apply an ASC Color decision list, it also supports the .ccc (Color correction collection) or .cc (Color correction) file formats.
- New OCIOFileTransform to apply a transform from a given file. Supported formats:
  - .3dl (flame or lustre)
  - .ccc (color correction collection)
  - .cc (color correction)
  - .csp (cinespace)
  - .lut (houdini)
  - .itx (iridas_itx)
  - .cube (iridas_cube)
  - .look (iridas_look)
  - .mga (pandora_mga)
  - .m3d (pandora_m3d)
  - .spi1d (spi1d)
  - .spi3d (spi3d)
  - .spimtx (spimtx)
  - .cub (truelight)
  - .vf (nukevf)
- Natron now includes Aces 0.7.1 OpenColorIO profiles
- Can now read multilayer/multiview images using ReadOIIO (the standard image reader plugin in Natron) for formats that support it (such as OpenEXR or Photoshop PSD). ReadOIIO now lets you select the layer/view/channel for each output component.
- Multiple nodes can now be selected/edited in the nodegraph at the same time. Hold CTRL-A to select all nodes, CTRL-SHIFT-A to select only visible nodes in the visible portion
- The “Tab” shortcut menu is now more intuitive and easy to use
- New shortcuts to create basic nodes: - O : Roto - C : ColorCorrect - G : Grade - T : Transform - M : Merge
- In addition the “L” shortcut allows you to rearrange automatically the layout of the selected nodes.
- New Tracker node: 4 different algorithms can be used to track points. Tracks can be created and controlled directly from the Viewer. You can then export the results in a CornerPin node. (Transform export will be included later).
- In addition for convenience you can also link the control points of the Roto splines directly to a given track. The tracker nodes accepts a mask in input: When tracking points inside a roto shape, plug that same shape as a mask of the tracker to help the tracker giving better results.
- The cache has been greatly improved so it is more clever with the usage of the memory and can be cleared totally using the menu option.
- The green-line on the timeline now has 2 different colours:
- Dark green meaning that the frame is cached on the disk
- Bright green meaning that the frame is present in memory (RAM) New tools icons in the interface (thanks to Jean Christophe Levet) Combobox (Choice) parameters now display in their tooltip the help for all the choices so it is easier to understand the parameter than to cycle through all the list 1 by 1
- Fixed multiple bugs in the curve editor that prevented to select and move several keyframes
- Fixed a bug where some image sequences wouldn’t be recognised correctly
- Fixed stability of the software across the board
- Improved the efficiency of the rendering engine across the board, making it faster and more robust to some rare configurations
- Linux builds now offer a complete installer and maintenance tools allowing to install/uninstall/update the software easily (thanks to Ole Andre)
- Linux 32 bit platforms are now also officially supported.


## Version 0.95

- This was shortly after 0.94 but we needed to deploy various fixes to the major bugs that were mainly impairing usability of the software on Linux distributions.
- This is a minor patch but it makes Natron much more stable than in 0.94.
- New setting in the preferences to allow Natron to only render once you finish editing a parameter/slider/curve
- New right click menu for roto splines/control points
- The RGBLut node now has a master curve and an alpha curve
- New shift-X shortcut on nodes to quickly switch their input A and B
- The project loader is now more flexible and will still try load a project even if it detects some incompatibilities or corrupted file.
- Fixed a bug in the render engine which would cause a freeze of the application.
- Fixed a bug where images from the cache wouldn't go away
- Fixed multiple crashs on exit
- Fixed compatibility with Qt4 on Linux (this bug was not Linux specific but only noticed on this platform).
- Fixed a bug with the colour parameters that would not provide to the plug-in the correct values.
- Fixed a bug in the Transform interact that would arise when the user would be zoomed in
- Fixed a bug where the background renderer would crash
- Improved performance in the refreshing of the graphical user interface of the parameters, it should increase the performances of Natron across the board.


## Version 0.94

- Windows users are now proposed a regular installer and double clicking .ntp projects icons will now open them within Natron.
- New premult and unpremult nodes.
- The cache received some enhancements, as a result of it Natron should consume less memory. This should also speed up the rendering engine as a whole. Rendering complex graphs of 4K sequences should now almost always fit in the cache size limit and be faster.
- Nodes now have a color according to their role (Channel processing, Color processing, Filter, Merge, etc...)
- The roto points can now be moved with the keyboard arrows by a constant size depending on the viewport scale factor.
- The color picker on the viewer will now show pixel components according to the components present in the image being viewed.
- Added a setting in the preferences panel allowing to change the application's name as seen by the OpenFX plug-ins. This can help loading plug-ins that wouldn't load otherwise because they restrict their usage to specific applications.
- Invert/Transform/CornerPin/Merge nodes can now invert their mask
- Holding control while moving a backdrop now allows one to move only the backdrop without moving the nodes within it.
- Connecting a viewer to the selected node using the 1,2,3,4... shortcuts will now select back the viewer afterwards so that the user doesn't have to deselect the node to switch quickly between inputs.

### Bug fixes

- Fixed preview images rendering
- Fixed a bug where the curves in the RGBLut plug-in would not allow one to move the control points in more than 1 direction at a time.
- Fixed a crash that would occur when drag&dropping images within Natron. The same bug would also make Natron crash in some other cases.
- Fixed a bug where inverting alpha channel would not work
- Fixed bugs where timeline keyframe markers wouldn't reflect the actual keyframes
- Fixed the cache green line on the timeline so it is more in-line with what really is in the cache.
- Fixed a bug in the color correct node where the saturation would not be applied correctly
- Fixed a bug in the transform/corner pin nodes that wouldn't work when proxy mode would be activated.
- Fixed the ReadFFMPEG node as a whole, it should now work properly.
