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

#ifndef NATRON_GUI_VIEWERTAB_H
#define NATRON_GUI_VIEWERTAB_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include "Global/GlobalDefines.h"
#include "Global/KeySymbols.h" // Key
#include "Global/QtCompat.h"

#include "Engine/RenderStats.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"

#include "Gui/PanelWidget.h"
#include "Gui/GuiFwd.h"

#include <list>
#include <string>

#include <QSize>

NATRON_NAMESPACE_ENTER

typedef std::map<NodePtr, NodeRenderStats > RenderStatsMap;

struct ViewerTabPrivate;
class ViewerTab
    : public QWidget, public PanelWidget
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:


    explicit ViewerTab(const std::list<NodeGuiPtr> & existingNodesContext,
                       const std::list<NodeGuiPtr>& activePluginsContext,
                       Gui* gui,
                       ViewerInstance* node,
                       QWidget* parent = 0);

    virtual ~ViewerTab() OVERRIDE;


    ViewerInstance* getInternalNode() const;
    void discardInternalNodePointer();

    ViewerGL* getViewer() const;

    void setCurrentView(ViewIdx view);

    ViewIdx getCurrentView() const;

    void seek(SequenceTime time);

    virtual void notifyGuiClosing() OVERRIDE FINAL;
    virtual void onPanelMadeCurrent() OVERRIDE FINAL;

    /**
     *@brief Tells all the nodes in the grpah to draw their overlays
     **/
    /*All the overlay methods are forwarding calls to the default node instance*/
    void drawOverlays(double time, const RenderScale & renderScale) const;

    /// An overlay that drawOverlays() drew at the last redraw of the viewer, recorded in test mode only
    /// (NatronGuiTest.getOverlayInfo())
    struct DrawnOverlay
    {
        std::string node; // the fully qualified name of the node
        std::string kind; // "ofx" (a node that is an OpenFX effect), "node" (another node's overlay) or "host" (a handle drawn by Natron)
        std::string param; // the parameter of a "host" handle, else empty
        double time = 0.; // the time at which it was drawn
    };

    /// The overlays drawn at the last redraw, in drawing order (test mode only)
    const std::list<DrawnOverlay>& getDrawnOverlays() const;

    /// Called at each redraw of the viewer, before drawOverlays() (which is not called when the overlays are hidden)
    void clearDrawnOverlays();

    bool notifyOverlaysPenDown(const RenderScale & renderScale, PenType pen, const QPointF & viewportPos, const QPointF & pos, double pressure, double timestamp, KeyboardModifiers modifiers);

    bool notifyOverlaysPenDoubleClick(const RenderScale & renderScale, const QPointF & viewportPos, const QPointF & pos);

    bool notifyOverlaysPenMotion(const RenderScale & renderScale, const QPointF & viewportPos, const QPointF & pos, double pressure, double timestamp, KeyboardModifiers modifiers);

    bool notifyOverlaysPenUp(const RenderScale & renderScale, const QPointF & viewportPos, const QPointF & pos, double pressure, double timestamp, KeyboardModifiers modifiers);

    /**
     * @brief Whether the drag of an overlay in this viewer holds back the renders that a change of node asks for: from
     * the pen down that an overlay caught to its pen up, while the button is down, with the preference "Refresh viewer
     * only when editing is finished". The end of the drag then renders the viewers and the previews of node.
     * isPainting: the drag paints a stroke, which is rendered as it is painted.
     **/
    bool holdRenders(const NodePtr& node, bool isPainting);

    /**
     * @brief Compute the cursor requested by the overlays shown on this viewer (OFX interact
     * cursors), from the current requests of the overlays that received the last pen or key
     * event: the overlay that caught the event wins, else the first non-default request in
     * dispatch order. Returns false for the default (viewer) cursor.
     **/
    bool getOverlaysCursor(QCursor* cursor);

private:
    bool getOverlayCursorFor(const NodePtr& node, QCursor* cursor);

public:

    bool notifyOverlaysKeyDown(const RenderScale & renderScale, QKeyEvent* e);

    bool notifyOverlaysKeyUp(const RenderScale & renderScale, QKeyEvent* e);

    bool notifyOverlaysKeyRepeat(const RenderScale & renderScale, QKeyEvent* e);

    bool notifyOverlaysFocusGained(const RenderScale & renderScale);

    bool notifyOverlaysFocusLost(const RenderScale & renderScale);

    /**
     * @brief The viewer is removed (its node deleted, or the GUI closing): the overlays that have the keyboard focus
     * from it get kOfxInteractActionLoseFocus, as the viewer gets no FocusOut then.
     **/
    void notifyOverlaysViewerRemoved();

    /**
     * @brief The pen up of the last pen down will not come (a context menu took it): the drag is over, and a LoseFocus
     * left for its pen up is sent now.
     **/
    void notifyOverlaysPenCancelled();

    /**
     * @brief The keyboard focus changed (ViewerTabFocusTracker): the overlays get kOfxInteractActionGainFocus when
     * it comes into the viewer's widget tree (the ViewerTab or one of its children), kOfxInteractActionLoseFocus when
     * it leaves it.
     **/
    void updateOverlaysFocus();

    /**
     * @brief Overlays may have appeared (a settings panel opened, a node activated or enabled): if the viewer has
     * the keyboard focus and its window is the active one, they get kOfxInteractActionGainFocus now
     * (Gui::giveFocusToNewOverlaysLater()). A drag whose pen up a dialog took, or that came while it showed, ends
     * now with a pen up at the last pen position. If the viewer lost the focus while a dialog showed (even if it got
     * it back since), its overlays then get kOfxInteractActionLoseFocus, and GainFocus if the viewer has the focus
     * (sendActionsPutOffByDialog()).
     **/
    void giveFocusToNewOverlaysNow();

    /// Whether the keyboard focus is in the viewer's widget tree (its OpenGL view, its tab)
    bool hasFocusInTree() const;

private:

    /// The viewer is destroyed: the effects whose calling viewport for the overlays it is have none any more (#2753)
    void forgetViewportOfOverlays();

    /// Whether a drag started in this viewer is still going on (a mouse button is down)
    bool isDraggingOverlays() const;

    /**
     * @brief Ends a drag whose overlays get no pen up (the viewer goes while a dialog shows, or the drag left only its
     * draft render on): its overlay undo gesture, and the draft render of its pen motions. viewerRemoved: this viewer
     * is being removed, and the render that ends the draft render is that of the other viewers.
     **/
    void endDragWithoutPenUp(bool viewerRemoved = false);

    /**
     * @brief The pen up of a drag, to the overlays that are shown (notifyOverlaysPenUp(), or the one a dialog took,
     * from sendPenUpPutOff()), then their LoseFocus if the focus went during the drag (loseFocusOnPenUp). It does not
     * end the overlay undo gesture: its callers do, except takeFocusFromOtherViewers() while the calling viewer has a
     * pen down or is in its own sendOverlaysPenUp(). viewerRemoved (or the viewer's node gone): the overlays that have
     * the focus from this viewer get it, at the untransformed position, since they are no longer on its path.
     **/
    bool sendOverlaysPenUp(const RenderScale & renderScale, const QPointF & viewportPos, const QPointF & pos,
                           double pressure, double timestamp, KeyboardModifiers modifiers, bool viewerRemoved);

    /**
     * @brief The actions that a dialog put off, once it is gone (or the focus goes, without a dialog): a drag whose pen
     * up the dialog took, or that came while it showed, ends with a pen up at the last pen position (#2874); then, if
     * the focus left the viewer (while the dialog showed, even if it came back since, or now), the overlays get
     * LoseFocus, after the pen up, or after the pen up of the drag if it goes on. The caller gives GainFocus to the
     * overlays if the viewer has the focus. Returns true if an overlay did something.
     **/
    bool sendActionsPutOffByDialog(const RenderScale & renderScale);

    /**
     * @brief The pen up that a dialog took from the drag, at its last pen position, then the end of its overlay undo
     * gesture; focusLost: the overlays get LoseFocus after it; viewerRemoved: see sendOverlaysPenUp(). Returns true if
     * an overlay did something.
     **/
    bool sendPenUpPutOff(const RenderScale & renderScale, bool focusLost, bool viewerRemoved);

    /// Whether another viewer gave the overlay of node the keyboard focus (one interact is shared by all viewers)
    bool isOverlayFocusedByOtherViewer(const NodePtr& node) const;

    /// The overlays that have the keyboard focus from another viewer get LoseFocus, unless a drag goes on there
    bool takeFocusFromOtherViewers();

    /**
     * @brief While the viewer has the keyboard focus, the overlays of nodes that have not got it from this viewer
     * yet (an overlay that appeared after the FocusIn: its node created or enabled, its settings panel opened) get
     * kOfxInteractActionGainFocus, before their first pen or key action. Returns true if one of them did something.
     **/
    bool giveFocusToNewOverlays(const NodesList& nodes, const RenderScale & renderScale);

    /**
     * @brief kOfxInteractActionLoseFocus to every overlay that has the keyboard focus from this viewer. Returns true
     * if one of them did something.
     **/
    bool takeFocusFromOverlays(const RenderScale & renderScale);

    /// GainFocus (gained) or LoseFocus to the overlay of node, at its time nodeTime
    bool sendOverlayFocus(const NodePtr& node, double nodeTime, bool gained, const RenderScale & renderScale);


    bool notifyOverlaysPenDown_internal(const NodePtr& node, const RenderScale & renderScale, PenType pen, const QPointF & viewportPos, const QPointF & pos, double pressure, double timestamp, KeyboardModifiers modifiers);

    bool notifyOverlaysPenMotion_internal(const NodePtr& node, const RenderScale & renderScale, const QPointF & viewportPos, const QPointF & pos, double pressure, double timestamp, KeyboardModifiers modifiers);
    bool notifyOverlaysKeyDown_internal(const NodePtr& node, const RenderScale & renderScale, Key k,
                                        KeyboardModifiers km, const QString& keyText, Qt::Key qKey, const Qt::KeyboardModifiers& mods);

    bool checkNodeViewerContextShortcuts(const NodePtr& node, Qt::Key qKey, const Qt::KeyboardModifiers& mods);

    bool notifyOverlaysKeyRepeat_internal(const NodePtr& node, const RenderScale & renderScale, Key k,
                                          KeyboardModifiers km, const QString& keyText, Qt::Key qKey, const Qt::KeyboardModifiers& mods);

public:


    ////////
    /////////////The following functions are used when serializing/deserializing the project gui
    ///////////// so the viewer can restore the exact same settings to the user.
    bool isClippedToProject() const;

    std::string getColorSpace() const;

    void setUserRoIEnabled(bool b);

    void setUserRoI(const RectD & r);

    void setClipToProject(bool b);

    void setFullFrameProcessing(bool fullFrame);

    bool isFullFrameProcessingEnabled() const;

    void setColorSpace(const std::string & colorSpaceName);

    void setGain(double d);

    double getGain() const;

    void setGamma(double gamma);

    double getGamma() const;

    static std::string getChannelsString(DisplayChannelsEnum c);
    std::string getChannelsString() const;

    DisplayChannelsEnum getChannels() const;

    void setChannels(const std::string & channelsStr);

private:

    void setDisplayChannels(int index, bool setBothInputs);

public:

    bool isAutoContrastEnabled() const;

    void setAutoContrastEnabled(bool b);

    void setMipmapLevel(unsigned int level);

    unsigned int getMipmapLevel() const;

    void setRenderScaleActivated(bool act);

    bool getRenderScaleActivated() const;

    void setZoomOrPannedSinceLastFit(bool enabled);

    bool getZoomOrPannedSinceLastFit() const;

    /**
     * @brief Creates a new viewer interface context for this node. This is not shared among viewers.
     **/
    void createNodeViewerInterface(const NodeGuiPtr& n);

    /**
     * @brief Set the current viewer interface for a given plug-in to be the one of the given node
     **/
    void setPluginViewerInterface(const NodeGuiPtr& n);

    /**
     * @brief Removes the interface associated to the given node.
     * @param permanently The interface is destroyed instead of being hidden
     * @param setAnotherFromSamePlugin If true, if another node of the same plug-in is a candidate for a viewer interface, it will replace the existing
     * viewer interface for this plug-in
     **/
    void removeNodeViewerInterface(const NodeGuiPtr& n, bool permanently, bool setAnotherFromSamePlugin);

    /**
     * @brief Get the list of all nodes that have a user interface created on this viewer (but not necessarily displayed)
     * and a list for each plug-in of the active node.
     **/
    void getNodesViewerInterface(std::list<NodeGuiPtr>* nodesWithUI,
                                 std::list<NodeGuiPtr>* perPluginActiveUI) const;

    /**
     * @brief Called to refresh the current selected tool on the toolbar
     **/
    void updateSelectedToolForNode(const QString& toolID, const NodeGuiPtr& node);

    ViewerCompositingOperatorEnum getCompositingOperator() const;

    ViewerCompositingOperatorEnum getCompositingOperatorPrevious() const;

    void setCompositingOperator(ViewerCompositingOperatorEnum op);

    bool isFPSLocked() const;

    void connectToViewerCache();

    void disconnectFromViewerCache();

    void clearTimelineCacheLine();

    bool isInfobarVisible() const;
    bool isTopToolbarVisible() const;
    bool isPlayerVisible() const;
    bool isTimelineVisible() const;
    bool isLeftToolbarVisible() const;
    bool isRightToolbarVisible() const;

    ///Not MT-safe
    void setAsFileDialogViewer();
    bool isFileDialogViewer() const;

    void setCustomTimeline(const TimeLinePtr& timeline);
    TimeLinePtr getTimeLine() const;

    bool isCheckerboardEnabled() const;
    void setCheckerboardEnabled(bool enabled);

    double getDesiredFps() const;
    void setDesiredFps(double fps);

    ///Called by ViewerGL when the image changes to refresh the info bar
    void setImageFormat(int textureIndex, const ImagePlaneDesc& components, ImageBitDepthEnum depth);

    void redrawGLWidgets();

    void getTimelineBounds(int* left, int* right) const;

    void setTimelineBounds(int left, int right);

    void centerOn(SequenceTime left, SequenceTime right);

    ///Calls setTimelineBounds + set the frame range line edit
    void setFrameRange(int left, int right);

    void setFrameRangeEdited(bool edited);

    void setPlaybackMode(PlaybackModeEnum mode);

    PlaybackModeEnum getPlaybackMode() const;


    void refreshLayerAndAlphaChannelComboBox();

    void setProjection(double zoomLeft, double zoomBottom, double zoomFactor, double zoomAspectRatio);

    /// the projection of a project being restored (see ViewerGL::restoreProjection())
    void restoreProjection(double zoomLeft, double zoomBottom, double zoomFactor, double zoomAspectRatio);

    bool isViewersSynchroEnabled() const;

    void synchronizeOtherViewersProjection();

    void centerOn_tripleSync(double left, double right);

    void zoomIn();
    void zoomOut();

    void refresh(bool enableRenderStats);

    void connectToInput(int inputNb, bool isASide);
    void connectToAInput(int inputNb);
    void connectToBInput(int inputNb);

    bool isPickerEnabled() const;
    void setPickerEnabled(bool enabled);

    void onMousePressCalledInViewer();

    void updateViewsMenu(const std::vector<std::string>& viewNames);

    void getActiveInputs(int* a, int* b) const;

    void setViewerPaused(bool paused, bool allInputs);

    void toggleViewerPauseMode(bool allInputs);

    bool isViewerPaused(int texIndex) const;

    QString getCurrentLayerName() const;

    QString getCurrentAlphaLayerName() const;

    void setCurrentLayers(const QString& layer, const QString& alphaLayer);

    void setInfoBarAndViewerResolution(const RectI& rect, const RectD& canonicalRect, double par, int texIndex);

public Q_SLOTS:

    void onPauseViewerButtonClicked(bool clicked);

    void onPlaybackInButtonClicked();
    void onPlaybackOutButtonClicked();
    void onPlaybackInSpinboxValueChanged(double value);
    void onPlaybackOutSpinboxValueChanged(double value);

    void onZoomComboboxCurrentIndexChanged(int index);

    void toggleStartForward();
    void toggleStartBackward();

    void startPause(bool);
    void abortRendering();
    void startBackward(bool);
    void previousFrame();
    void nextFrame();
    void previousIncrement();
    void nextIncrement();
    void firstFrame();
    void lastFrame();
    void centerViewer();
    void togglePlaybackMode();
    void onViewerChannelsChanged(int);
    void onFullFrameButtonToggle(bool);
    void onClipToProjectButtonToggle(bool);
    void onTimeLineTimeChanged(SequenceTime time, int);
    void onCurrentTimeSpinBoxChanged(double);
    /*Updates the comboBox according to the real zoomFactor. Value is in % */
    void updateZoomComboBox(int value);

    void onRenderScaleComboIndexChanged(int index);

    /*makes the viewer black*/
    void disconnectViewer();

    void refresh();

    void onViewsComboboxChanged(int index);

    void onEnableViewerRoIButtonToggle(bool);

    void onCreateNewRoIPressed();

    void onAutoContrastChanged(bool b);

    void onRenderScaleButtonClicked(bool checked);

    void onColorSpaceComboBoxChanged(int v);

    void onCompositingOperatorIndexChanged(int index);

    void onFirstInputNameChanged(const QString & text);

    void onSecondInputNameChanged(const QString & text);

    void switchInputAAndB();

    void setInputA(int index);

    void setInputB(int index);

    void onActiveInputsChanged();

    void onInputNameChanged(int inputNb, const QString & name);

    void onInputChanged(int inputNb);

    ///refresh the names of the inputs in the A/B menus, e.g. after a Dot input was reconnected
    void refreshInputNames();

    void onCanSetFPSClicked(bool toggled);
    void onCanSetFPSLabelClicked(bool toggled);
    void setFPSLocked(bool fpsLocked);

    void onTimelineBoundariesChanged(SequenceTime, SequenceTime);

    void setLeftToolbarVisible(bool visible);
    void setRightToolbarVisible(bool visible);
    void setTopToolbarVisible(bool visible);
    void setPlayerVisible(bool visible);
    void setTimelineVisible(bool visible);
    void setInfobarVisible(bool visible);


    void toggleInfobarVisbility();
    void togglePlayerVisibility();
    void toggleTimelineVisibility();
    void toggleLeftToolbarVisiblity();
    void toggleRightToolbarVisibility();
    void toggleTopToolbarVisibility();

    void showAllToolbars();
    void hideAllToolbars();

    void onCheckerboardButtonClicked();

    void onPickerButtonClicked(bool);

    void onSpinboxFpsChanged(double fps);

    void onEngineStopped();
    void onEngineStarted(bool forward);

    void onSetDownPlaybackButtonsTimeout();

    void refreshViewerRenderingState();

    void setTurboButtonDown(bool down);

    void onClipPreferencesChanged();

    void onAvailableComponentsChanged();

    void onInternalNodeLabelChanged(const QString& name);
    void onInternalNodeScriptNameChanged(const QString& name);

    void onAlphaChannelComboChanged(int index);
    void onLayerComboChanged(int index);

    void onGammaToggled(bool clicked);

    void onGammaSliderValueChanged(double value);

    void onGammaSpinBoxValueChanged(double value);

    void onGainToggled(bool clicked);

    void onGainSliderChanged(double v);

    void onGainSpinBoxValueChanged(double value);

    void onGammaSliderEditingFinished(bool hasMovedOnce);
    void onGainSliderEditingFinished(bool hasMovedOnce);

    void onSyncViewersButtonPressed(bool clicked);

    void onRenderStatsAvailable(int time, ViewIdx view, double wallTime, const RenderStatsMap& stats);

    void nextLayer();
    void previousLayer();

    void previousView();
    void nextView();

    void toggleTripleSync(bool toggled);

private:

    ///shows the zoom factor in the zoom menu
    void refreshZoomComboBox(double zoomFactor);

    ///appends the overlays that drawOverlays() drew for node, at time, to getDrawnOverlays()
    void recordDrawnOverlays(const NodePtr& node, const NodeGuiPtr& nodeUi, double time) const;

    ///the name of a viewer input in the A/B menus: the name of the node, or of the first non-Dot node upstream of a Dot,
    ///made unique among the inputs
    QString getInputDisplayName(const NodePtr& input, int inputNb);

    ///is this name used by another input than inputNb in the A/B menus?
    bool isInputNameUsed(const QString& name, int inputNb) const;

    ///rename an input in the A/B menus
    void setInputName(int inputNb, const QString& name);

    void abortViewersAndRefresh();

    void refreshFPSBoxFromClipPreferences();

    void onSpinboxFpsChangedInternal(double fps);

    void onPickerButtonClickedInternal(ViewerTab* caller, bool);

    void onCompositingOperatorChangedInternal(ViewerCompositingOperatorEnum oldOp, ViewerCompositingOperatorEnum newOp);


    void manageTimelineSlot(bool disconnectPrevious, const TimeLinePtr& timeline);

    void manageSlotsForInfoWidget(int textureIndex, bool connect);

    virtual bool eventFilter(QObject *target, QEvent* e) OVERRIDE FINAL;
    virtual void keyPressEvent(QKeyEvent* e) OVERRIDE FINAL;
    virtual void keyReleaseEvent(QKeyEvent* e) OVERRIDE FINAL;
    virtual void enterEvent(QtCompat::QEnterEvent* e) OVERRIDE FINAL;
    virtual void leaveEvent(QEvent* e) OVERRIDE FINAL;
    virtual QSize minimumSizeHint() const OVERRIDE FINAL;
    virtual QSize sizeHint() const OVERRIDE FINAL;
    std::unique_ptr<ViewerTabPrivate> _imp;
};

NATRON_NAMESPACE_EXIT

#endif // NATRON_GUI_VIEWERTAB_H
