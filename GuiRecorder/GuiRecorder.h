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

#ifndef NATRON_GUIRECORDER_GUIRECORDER_H
#define NATRON_GUIRECORDER_GUIRECORDER_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <memory>

#include <QString>

#include "Global/Enums.h"
#include "Engine/EngineFwd.h"
#include "Engine/RectD.h"

/*
 * The NatronGuiRecorder Python module: the GUI data of a project (window layout, Viewer settings, settings panels,
 * Script Editor input, Python panels), recorded by the GUI part of a Python project in a ProjectGuiSerialization,
 * the GUI data of a .ntp file. ProjectGuiRecorder.apply() hands them to the project: the GUI restores them as from a
 * .ntp file, NatronRenderer keeps them to save them with the project. This library depends on the Engine only, and
 * both Natron and NatronRenderer register its module (install()).
 */

NATRON_NAMESPACE_ENTER

// the GUI data of a project (Engine/ProjectGuiSerialization.h)
struct ApplicationWindowSerialization;
struct SplitterSerialization;
struct ViewerData;
class PythonPanelSerialization;

NATRON_PYTHON_NAMESPACE_ENTER

class App;
class Param;

// the data recorded by a ProjectGuiRecorder and by the recorders it returns
struct GuiRecording;
typedef std::shared_ptr<GuiRecording> GuiRecordingPtr;

class SplitterRecorder;

/// the content of a window or of a side of a splitter: a pane or a splitter
class WindowRecorder
{
    GuiRecordingPtr _recording;
    ApplicationWindowSerialization* _window;

    // made by ProjectGuiRecorder and the recorders it returns
    friend class ProjectGuiRecorder;
    friend class SplitterRecorder;

    WindowRecorder(const GuiRecordingPtr& recording, ApplicationWindowSerialization* window);

public:

    ~WindowRecorder();

    /// the window holds the pane name, with the tabs (script names of panels), the current one, and whether it is the anchor
    void pane(const QString& name, const std::list<QString>& tabs, int currentIndex = 0, bool anchor = false);

    /// the window holds a splitter: eOrientationHorizontal (side by side) or eOrientationVertical, sizes of its two sides
    SplitterRecorder* splitter(Natron::OrientationEnum orientation, const std::list<int>& sizes);
};

class SplitterRecorder
{
    GuiRecordingPtr _recording;
    SplitterSerialization* _splitter;

    // made by ProjectGuiRecorder and the recorders it returns
    friend class ProjectGuiRecorder;
    friend class WindowRecorder;

    SplitterRecorder(const GuiRecordingPtr& recording, SplitterSerialization* splitter);

public:

    ~SplitterRecorder();

    /// the next side (left or top first) holds a pane (see WindowRecorder.pane())
    void pane(const QString& name, const std::list<QString>& tabs, int currentIndex = 0, bool anchor = false);

    /// the next side holds a splitter
    SplitterRecorder* splitter(Natron::OrientationEnum orientation, const std::list<int>& sizes);
};

/// the settings of a Viewer, as the setters of PyViewer name them
class ViewerRecorder
{
    GuiRecordingPtr _recording;
    ViewerData* _data;

    // true after setting RuntimeError if the data were applied
    bool raiseIfApplied() const;

    // made by ProjectGuiRecorder and the recorders it returns
    friend class ProjectGuiRecorder;
    friend class WindowRecorder;
    friend class SplitterRecorder;

    ViewerRecorder(const GuiRecordingPtr& recording, ViewerData* data);

public:

    ~ViewerRecorder();

    /// the canvas point at the bottom-left of the viewport, and the zoom factor
    void setProjection(double left, double bottom, double zoom);

    /// whether the user zoomed or panned since the image was fitted: if not, the Viewer fits the image again
    void setZoomedOrPannedSinceFit(bool zoomedOrPanned);

    void setGain(double gain);
    void setGamma(double gamma);
    void setAutoContrastEnabled(bool enabled);
    void setColorspace(const QString& colorspace);
    void setChannels(Natron::DisplayChannelsEnum channels);
    void setLayer(const QString& layer);
    void setAlphaChannel(const QString& channel);
    void setCompositingOperator(Natron::ViewerCompositingOperatorEnum op);
    void setAInput(int index);
    void setBInput(int index);
    void setProxyModeEnabled(bool enabled);
    void setProxyIndex(int index);
    void setCheckerboardEnabled(bool enabled);
    void setUserRoIEnabled(bool enabled);
    void setUserRoI(const RectD& roi);
    void setClipToProjectEnabled(bool enabled);
    void setFullFrameProcessingEnabled(bool enabled);
    void setFps(double fps);
    void setFpsLocked(bool locked);
    void setPaused(bool paused, bool allInputs = true);
    void setFrameRange(int firstFrame, int lastFrame);
    void setLeftToolbarVisible(bool visible);
    void setRightToolbarVisible(bool visible);
    void setTopToolbarVisible(bool visible);
    void setPlayerVisible(bool visible);
    void setInfobarVisible(bool visible);
    void setTimelineVisible(bool visible);
};

/// a Python panel (PyPanel) and the values of its parameters
class PythonPanelRecorder
{
    GuiRecordingPtr _recording;
    PythonPanelSerialization* _panel;

    // made by ProjectGuiRecorder and the recorders it returns
    friend class ProjectGuiRecorder;
    friend class WindowRecorder;
    friend class SplitterRecorder;

    PythonPanelRecorder(const GuiRecordingPtr& recording, PythonPanelSerialization* panel);

public:

    ~PythonPanelRecorder();

    /**
     * @brief A parameter of the panel, of the type typeName of the project files ("Double", "Int", "Bool", "Choice",
     * "Color", "String", "InputFile", "OutputFile", "Path"...), with dimension dimensions: its values and animation,
     * set with the methods of Param, are given to the parameter scriptName of the panel when it is created.
     **/
    Param* param(const QString& scriptName, const QString& typeName, int dimension = 1);
};

class ProjectGuiRecorder
{
    GuiRecordingPtr _recording;

    bool raiseIfApplied() const;

public:

    ProjectGuiRecorder();

    ~ProjectGuiRecorder();

    /// the main window, at (x, y), of size width x height
    WindowRecorder* mainWindow(int x, int y, int width, int height);

    /// a floating window, after those recorded before
    WindowRecorder* floatingWindow(int x, int y, int width, int height);

    /// the settings panel of a node (its script name) or of the project ("Natron_Project_Settings_Panel"), in a floating window
    void floatingPanel(const QString& name, int x, int y, int width, int height);

    /// the settings of the Viewer scriptName
    ViewerRecorder* viewer(const QString& scriptName);

    /// the settings panel of a node (its fully qualified name) or of the project ("Natron_Project_Settings_Panel") is
    /// open, after those recorded before, folded if minimized, showing only the modified parameters if hideUnmodified
    void openPanel(const QString& name, bool minimized = false, bool hideUnmodified = false);

    /// a histogram panel (its script name, as the tabs of the panes name it: the GUI names the histograms
    /// histogram1, histogram2... in their order)
    void histogram(const QString& scriptName);

    /// the text of the input of the Script Editor
    void setScriptEditorInput(const QString& script);

    /// the Python panel of label, created by calling the Python function pythonFunction, with its saved userData
    PythonPanelRecorder* pythonPanel(const QString& label, const QString& pythonFunction, const QString& userData = QString());

    /**
     * @brief Hands the recorded data to the project of app (see Project::loadGuiData()): the GUI restores them, as from
     * a .ntp file; without a GUI, the project keeps them for its next saves. ValueError if they are incomplete (a window
     * or a splitter side without content), RuntimeError if they were already applied.
     **/
    void apply(App* app);
};

NATRON_PYTHON_NAMESPACE_EXIT

#ifndef SBK_RUN
namespace GuiRecorder {
/// registers the NatronGuiRecorder module (AppManager::addBuiltinPythonModule()); before the AppManager is loaded
void install();
}
#endif

NATRON_NAMESPACE_EXIT

#endif // NATRON_GUIRECORDER_GUIRECORDER_H
