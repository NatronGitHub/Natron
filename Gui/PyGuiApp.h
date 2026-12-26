/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

#ifndef GUIAPPWRAPPER_H
#define GUIAPPWRAPPER_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <vector>

#include "Engine/PyAppInstance.h"
#include "Engine/PyParameter.h" // ColorTuple
#include "Engine/RectD.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"

#include "Gui/GuiAppInstance.h"
#include "Gui/GuiFwd.h"

NATRON_NAMESPACE_ENTER;
NATRON_PYTHON_NAMESPACE_ENTER;

class PyViewer
{
    NodeWPtr _node;
    ViewerTab* _viewer;

public:

    PyViewer(const NodePtr& node);

    ~PyViewer();


    NodePtr getInternalNode() const
    {
        return _node.lock();
    }

    void seek(int frame);

    int getCurrentFrame();

    void startForward();

    void startBackward();

    void pause();

    void redraw();

    void renderCurrentFrame(bool useCache = true);

    void setFrameRange(int firstFrame, int lastFrame);

    void getFrameRange(int* firstFrame, int* lastFrame) const;

    void setPlaybackMode(Natron::PlaybackModeEnum mode);

    Natron::PlaybackModeEnum getPlaybackMode() const;

    Natron::ViewerCompositingOperatorEnum getCompositingOperator() const;

    void setCompositingOperator(Natron::ViewerCompositingOperatorEnum op);

    int getAInput() const;

    void setAInput(int index);

    int getBInput() const;

    void setBInput(int index);

    void setChannels(Natron::DisplayChannelsEnum channels);

    Natron::DisplayChannelsEnum getChannels() const;

    void setProxyModeEnabled(bool enabled);

    bool isProxyModeEnabled() const;

    void setProxyIndex(int index);

    int getProxyIndex() const;

    /* Python API: do not use ViewIdx */
    void setCurrentView(int index);

    /* Python API: do not use ViewIdx */
    int getCurrentView() const;

    /// the gain, a factor (2 to the power of the f-stops shown by the viewer); it must be positive
    double getGain() const;

    void setGain(double gain);

    double getGamma() const;

    void setGamma(double gamma);

    bool isAutoContrastEnabled() const;

    void setAutoContrastEnabled(bool enabled);

    /// the colorspace of the display, as its menu names it ("Linear(None)", "sRGB", "Rec.709")
    QString getColorspace() const;

    void setColorspace(const QString& colorspace);

    /// the layer and the alpha channel displayed, as their menus name them
    QString getLayer() const;

    void setLayer(const QString& layer);

    QString getAlphaChannel() const;

    void setAlphaChannel(const QString& channel);

    bool isCheckerboardEnabled() const;

    void setCheckerboardEnabled(bool enabled);

    /// the user region of interest, in canonical coordinates
    bool isUserRoIEnabled() const;

    void setUserRoIEnabled(bool enabled);

    RectD getUserRoI() const;

    void setUserRoI(const RectD& roi);

    bool isClipToProjectEnabled() const;

    void setClipToProjectEnabled(bool enabled);

    bool isFullFrameProcessingEnabled() const;

    void setFullFrameProcessingEnabled(bool enabled);

    /// the playback frame rate of the viewer, used while it is not locked to the project's
    double getFps() const;

    void setFps(double fps);

    bool isFpsLocked() const;

    void setFpsLocked(bool locked);

    /// whether the viewer is paused for the input A (0) or B (1)
    bool isPaused(int input = 0) const;

    /// pauses or resumes the input A, and the input B too if allInputs
    void setPaused(bool paused, bool allInputs = true);

    bool isLeftToolbarVisible() const;

    void setLeftToolbarVisible(bool visible);

    bool isRightToolbarVisible() const;

    void setRightToolbarVisible(bool visible);

    bool isTopToolbarVisible() const;

    void setTopToolbarVisible(bool visible);

    bool isPlayerVisible() const;

    void setPlayerVisible(bool visible);

    bool isInfobarVisible() const;

    void setInfobarVisible(bool visible);

    bool isTimelineVisible() const;

    void setTimelineVisible(bool visible);

    /// fits the image to the viewer, as the F key does
    void fit();

    /// the zoom factor: 1 shows one image pixel per screen pixel (100%)
    double getZoom() const;

    /// sets the zoom factor, keeping the canvas point at the centre of the viewport fixed
    void setZoom(double zoom);

    /// the canvas coordinates of the centre of the viewport
    Double2DTuple getCenter() const;

    /// pans so that the canvas point (x, y) is at the centre of the viewport
    void setCenter(double x, double y);

    /// canvas coordinates to the coordinates of the viewer widget (Qt logical pixels, origin top-left)
    Double2DTuple canvasToWidget(double x, double y) const;

    /// the coordinates of the viewer widget to canvas coordinates
    Double2DTuple widgetToCanvas(double x, double y) const;

    /**
     * @brief The linear RGBA value displayed at the canvas point (x, y) for the input A (0) or B (1),
     * before the display LUT. Raises a Python exception if there is no image there.
     **/
    ColorTuple getPixel(double x, double y, int input = 0) const;

    /**
     * @brief The linear RGBA image displayed for the input A (0) or B (1), before the display LUT, at the
     * mipmap level of the last render, within region (canvas coordinates; the whole image if NULL).
     * Python: getImage(input=0, region=None) -> (RectD bounds, bytes of float32 RGBA, row-major from the
     * bottom row). Call App.waitForRenders() first: during a render, it is the previous image.
     **/
    bool getImage(RectD* bounds, std::vector<float>* pixels, int input = 0, const RectD* region = 0) const;

private:

    // the viewer widget, or NULL if the viewer node is deactivated
    ViewerGL* getViewerGL() const;
};

class GuiApp
    : public App
{
    Q_DECLARE_TR_FUNCTIONS(GuiApp)

private:
    GuiAppInstanceWPtr _app;

public:

    GuiApp(const GuiAppInstancePtr& app);

    virtual ~GuiApp();

    GuiAppInstancePtr getInternalGuiApp() const
    {
        return _app.lock();
    }

    Gui* getGui() const;
    PyModalDialog* createModalDialog();
    PyTabWidget* getTabWidget(const QString& name) const;
    PyTabWidget* getActiveTabWidget() const;

    /// the default layout of the windows, as Layout > Restore Default Layout (the floating windows are closed)
    void restoreDefaultLayout();

    bool moveTab(const QString& scriptName, PyTabWidget* pane);

    void registerPythonPanel(PyPanel* panel, const QString& pythonFunction);
    void unregisterPythonPanel(PyPanel* panel);

    QString getFilenameDialog( const QStringList& filters, const QString& location = QString() ) const;

    QString getSequenceDialog( const QStringList& filters, const QString& location = QString() ) const;

    QString getDirectoryDialog( const QString& location = QString() ) const;

    QString saveFilenameDialog( const QStringList& filters, const QString& location = QString() ) const;

    QString saveSequenceDialog( const QStringList& filters, const QString& location = QString() ) const;

    ColorTuple getRGBColorDialog() const;

    std::list<Effect*> getSelectedNodes(Group* group = 0) const;

    void selectNode(Effect* effect, bool clearPreviousSelection);
    void setSelection(const std::list<Effect*>& nodes);
    void selectAllNodes(Group* group = 0);
    void copySelectedNodes(Group* group = 0);
    void pasteNodes(Group* group = 0);
    void deselectNode(Effect* effect);
    void clearSelection(Group* group = 0);

    PyViewer* getViewer(const QString& scriptName) const;
    PyViewer* getActiveViewer() const;
    PyPanel* getUserPanel(const QString& scriptName) const;

    // renderScale: as in App.render()
    void renderBlocking(Effect* writeNode, int firstFrame, int lastFrame, int frameStep = 1, double renderScale = 1.);
    void renderBlocking(const std::list<Effect*>& effects, const std::list<int>& firstFrames, const std::list<int>& lastFrames, const std::list<int>& frameSteps);
    // the C++ function of the Python renderBlocking(tasks) (renderTasksFromPyList in Engine/typesystem_engine.xml), not bound
    void renderBlocking(const std::list<Effect*>& effects, const std::list<int>& firstFrames, const std::list<int>& lastFrames, const std::list<int>& frameSteps,
                        const std::list<double>& renderScales);

    /**
     * @brief Saves an image of the main window, or of the tab or pane with the given
     * script name (e.g. "Viewer1", "nodeGraph", "properties", "pane1"), to filePath.
     * Only Natron's own widgets are captured (QWidget::grab()), never the screen.
     * The content of OpenGL widgets (viewers, curve editor, dope sheet...) is read from
     * their framebuffer. The file format follows the extension of filePath.
     * Returns true on success, false when not called from the main thread.
     **/
    bool saveScreenshot( const QString& filePath, const QString& scriptName = QString() ) const;
};

NATRON_PYTHON_NAMESPACE_EXIT;
NATRON_NAMESPACE_EXIT;

#endif // GUIAPPWRAPPER_H
