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

#ifndef Gui_ViewerTabPrivate_h
#define Gui_ViewerTabPrivate_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <map>
#include <set>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QCursor>
#include <QMutex>
#include <QTimer>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Global/Enums.h"

#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"

#include "Gui/ComboBox.h"
#include "Gui/GuiFwd.h"
#include "Gui/NodeViewerContext.h"
#include "Gui/ViewerTab.h" // ViewerTab::DrawnOverlay


#define NATRON_TRANSFORM_AFFECTS_OVERLAYS

NATRON_NAMESPACE_ENTER

/**
 * @brief An application event filter that makes the keyboard focus of the overlays follow that of the viewer's widget
 * tree (the ViewerTab, its ViewerGL, its spin boxes...): ViewerTab::updateOverlaysFocus() at each FocusIn and FocusOut.
 **/
class ViewerTabFocusTracker
    : public QObject
{
public:
    explicit ViewerTabFocusTracker(ViewerTab* tab)
        : QObject(tab)
        , _tab(tab)
    {
    }

protected:
    virtual bool eventFilter(QObject* target, QEvent* e) OVERRIDE FINAL;

private:
    ViewerTab* _tab;
};

struct ViewerTabPrivate
{
    struct InputName
    {
        QString name;
        NodeWPtr input;
    };

    typedef std::map<int, InputName> InputNamesMap;

    ViewerTab* publicInterface;

    /*OpenGL viewer*/
    ViewerGL* viewer;
    QWidget* viewerContainer;
    QHBoxLayout* viewerLayout;
    QWidget* viewerSubContainer;
    QVBoxLayout* viewerSubContainerLayout;
    QVBoxLayout* mainLayout;

    /*Viewer Settings*/
    QWidget* firstSettingsRow, *secondSettingsRow;
    QHBoxLayout* firstRowLayout, *secondRowLayout;

    /*1st row*/
    //ComboBox* viewerLayers;
    ComboBox* layerChoice;
    ComboBox* alphaChannelChoice;
    mutable QMutex currentLayerMutex;
    QString currentLayerChoice, currentAlphaLayerChoice;
    ChannelsComboBox* viewerChannels;
    bool viewerChannelsAutoswitchedToAlpha;
    ComboBox* zoomCombobox;
    Button* syncViewerButton;
    Button* centerViewerButton;
    Button* clipToProjectFormatButton;
    Button* fullFrameProcessingButton;
    Button* enableViewerRoI;
    Button* refreshButton;
    Button* pauseButton;
    QIcon iconRefreshOff, iconRefreshOn;
    Button* activateRenderScale;
    bool renderScaleActive;
    ComboBox* renderScaleCombo;
    Label* firstInputLabel;
    ComboBox* firstInputImage;
    Label* compositingOperatorLabel;
    ComboBox* compositingOperator;
    Label* secondInputLabel;
    ComboBox* secondInputImage;

    /*2nd row*/
    Button* toggleGainButton;
    SpinBox* gainBox;
    ScaleSliderQWidget* gainSlider;
    double lastFstopValue;
    Button* autoContrast;
    SpinBox* gammaBox;
    double lastGammaValue;
    Button* toggleGammaButton;
    ScaleSliderQWidget* gammaSlider;
    ComboBox* viewerColorSpace;
    Button* checkerboardButton;
    Button* pickerButton;
    ComboBox* viewsComboBox;
    ViewIdx currentViewIndex;
    QMutex currentViewMutex;
    /*Info*/
    InfoViewerWidget* infoWidget[2];


    /*TimeLine buttons*/
    QWidget* playerButtonsContainer;
    QHBoxLayout* playerLayout;
    SpinBox* currentFrameBox;
    Button* firstFrame_Button;
    Button* previousKeyFrame_Button;
    Button* play_Backward_Button;
    Button* previousFrame_Button;
    Button* nextFrame_Button;
    Button* play_Forward_Button;
    Button* nextKeyFrame_Button;
    Button* lastFrame_Button;
    Button* previousIncrement_Button;
    SpinBox* incrementSpinBox;
    Button* nextIncrement_Button;
    Button* playbackMode_Button;
    Button* playBackInputButton;
    SpinBox* playBackInputSpinbox;
    Button* playBackOutputButton;
    SpinBox* playBackOutputSpinbox;
    mutable QMutex playbackModeMutex;
    PlaybackModeEnum playbackMode;
    Button* tripleSyncButton;
    QCheckBox* canEditFpsBox;
    ClickableLabel* canEditFpsLabel;
    mutable QMutex fpsLockedMutex;
    bool fpsLocked;
    SpinBox* fpsBox;
    double userFps;
    ComboBox* timeFormat;
    Button* turboButton;
    QTimer mustSetUpPlaybackButtonsTimer;

    /*frame seeker*/
    TimeLineGui* timeLineGui;

    // This is all nodes that have a viewer context
    typedef std::map<NodeGuiWPtr, NodeViewerContextPtr, std::owner_less<NodeGuiWPtr>> NodeViewerContextsMap;
    NodeViewerContextsMap nodesContext;

    /*
       Tells for a given plug-in ID, which nodes is currently activated in the viewer interface
     */
    struct PluginViewerContext
    {
        std::string pluginID;
        NodeGuiWPtr currentNode;
        NodeViewerContextPtr currentContext;
    };


    // This is the current active context for each plug-in
    // We don't use a map because we need to retain the insertion order for each plug-in
    std::list<PluginViewerContext> currentNodeContext;
    InputNamesMap inputNamesMap;
    mutable QMutex compOperatorMutex;
    ViewerCompositingOperatorEnum compOperator;
    ViewerCompositingOperatorEnum compOperatorPrevious;
    ViewerInstance* viewerNode; // < pointer to the internal node
    mutable QMutex visibleToolbarsMutex; //< protects the 4 bool below
    bool infobarVisible;
    bool playerVisible;
    bool timelineVisible;
    bool leftToolbarVisible;
    bool rightToolbarVisible;
    bool topToolbarVisible;
    bool isFileDialogViewer;
    mutable QMutex checkerboardMutex;
    bool checkerboardEnabled;
    mutable QMutex fpsMutex;
    double fps;

    bool hasPenDown;
    // the last pen event of the drag (its pen down, a pen motion, or the pen up that came while a dialog showed): the
    // overlays get the pen up that a dialog took, or that came while it showed, at its position once the dialog is
    // gone (ViewerTab::sendActionsPutOffByDialog())
    QPointF lastPenViewportPos;
    QPointF lastPenPos;
    double lastPenTimestamp;
    KeyboardModifiers lastPenModifiers;
    // ViewerTab::sendOverlaysPenUp() is running (its overlay undo gesture is not over)
    bool sendingPenUp;
    bool hasCaughtPenMotionWhileDragging;
    // this viewer's drag switched the draft render on (the flag is global: the timeline, the sliders and the curve
    // editor use it for their own drags)
    bool draftRenderByDrag;
    // the overlay drag of this viewer holds back the renders (ViewerTab::holdRenders()), and the nodes whose changes
    // were held back
    bool holdsRenders;
    std::set<NodeWPtr, std::owner_less<NodeWPtr> > heldNodes;

    // The keyboard focus of the overlays: "An interact instance should be issued a gain focus action before any key
    // or pen actions are issued, and a lose focus action when it goes" (ofxInteracts.rst). overlaysFocused is true
    // while the keyboard focus is in the viewer's widget tree (focusTracker); focusedOverlays are the overlays that
    // got GainFocus from this viewer and no LoseFocus since (ViewerTab::giveFocusToNewOverlays()); loseFocusOnPenUp
    // is true when the focus went during a drag: the overlays get LoseFocus after its pen up, not in the middle of it.
    bool overlaysFocused;
    std::list<NodeWPtr> focusedOverlays;
    // the application, for ~ViewerTab(): Gui::removeViewerTab() leaves the tab without its Gui before deleting it
    GuiAppInstanceWPtr app;
    bool loseFocusOnPenUp;
    // the keyboard focus left the viewer's widget tree while a dialog showed (the dialog took it): the overlays get
    // its LoseFocus once the dialog is gone, even if the focus came back meanwhile, then GainFocus
    // (ViewerTab::sendActionsPutOffByDialog())
    bool focusLostDuringDialog;
    // an overlay got GainFocus since the last pen motion: the next pen down comes after a pen motion at its position
    // (the click that gives the viewer the focus), where a plug-in may pick the handle under the pen
    bool penMotionDue;
    ViewerTabFocusTracker* focusTracker; // owned by the ViewerTab

    ViewerTabPrivate(ViewerTab* publicInterface,
                     ViewerInstance* node);

    // the overlay drag no longer holds back the renders: starts those of the previews, and returns whether the caller
    // must render the viewers
    bool endHoldingRenders();

    // the position of the pen up that the overlays get if a dialog takes the drag's one (lastPenPos...)
    void recordLastPen(const QPointF & viewportPos,
                       const QPointF & pos,
                       double timestamp,
                       KeyboardModifiers modifiers)
    {
        lastPenViewportPos = viewportPos;
        lastPenPos = pos;
        lastPenTimestamp = timestamp;
        lastPenModifiers = modifiers;
    }

    // The channels of an item of the channels combo box (see ViewerTab's constructor), RGB for an invalid index
    static DisplayChannelsEnum channelsForComboIndex(int index);
    static int channelsComboItemCount();

#ifdef NATRON_TRANSFORM_AFFECTS_OVERLAYS
    // return the tronsform to apply to the overlay as a 3x3 homography in canonical coordinates
    bool getOverlayTransform(double time,
                             ViewIdx view,
                             const NodePtr& target,
                             EffectInstance* currentNode,
                             Transform::Matrix3x3* transform) const;

    // The time of target's overlay, upstream of currentNode at time (the time offsets of the nodes in between
    // applied), in *newTime. If target is not upstream, returns false, and *newTime is time.
    bool getTimeTransform(double time,
                          ViewIdx view,
                          const NodePtr& target,
                          EffectInstance* currentNode,
                          double *newTime) const;

#endif

    void getComponentsAvailabel(std::set<ImagePlaneDesc>* comps) const;

    std::list<PluginViewerContext>::iterator findActiveNodeContextForPlugin(const std::string& pluginID);

    // Returns true if this node has a viewer context but it is not active
    bool hasInactiveNodeViewerContext(const NodePtr& node);

    // Whether the overlay of node may get a pen action, or a key action (keyAction): an OFX plug-in's interact only
    // after its GainFocus from this viewer, so only while the viewer has the keyboard focus and its window is the
    // active one, and its pen actions also during the drag in which the focus went; Natron's own overlays (Roto,
    // Tracker), and the host handles of a plug-in without an interact, always
    bool overlayMayGetEvents(const NodePtr& node, bool keyAction = false) const;

    // the overlays drawn at the last redraw, in test mode (ViewerTab::getDrawnOverlays())
    std::list<ViewerTab::DrawnOverlay> drawnOverlays;

    // OFX interact cursors: the overlays that received the last pen/key event (in dispatch order)
    // and the one that caught it, so that only their current requests are considered
    std::list<NodeWPtr> overlayEventNodes;
    NodeWPtr overlayEventCatcher;
    void beginOverlayEvent() { overlayEventNodes.clear(); overlayEventCatcher.reset(); }
    void recordOverlayEvent(const NodePtr& node, bool caught)
    {
        overlayEventNodes.push_back(node);
        if (caught && !overlayEventCatcher.lock()) {
            overlayEventCatcher = node;
        }
    }
    // custom cursor images (PNG files from the plug-in resources), and the ones that failed to load
    std::map<QString, QCursor> overlayCursorCache;
    std::set<QString> overlayCursorFailures;
};

NATRON_NAMESPACE_EXIT

#endif // Gui_ViewerTabPrivate_h
