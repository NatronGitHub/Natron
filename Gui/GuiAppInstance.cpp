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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "GuiAppInstance.h"

#include <algorithm> // min, max
#include <iostream>
#include <memory> // make_unique
#include <stdexcept>
#include <sstream> // stringstream

#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QKeySequence>
#include <QMessageBox>
#include <QPushButton>
#include <QStringList>
#include <QSettings>
#include <QMutex>
#include <QCoreApplication>
#include <QDebug>
#include <QPlainTextEdit>
#include <QPointer>
#include <QThread>
#include <QUndoStack>
#include <QVBoxLayout>

#include "Engine/CLArgs.h"
#include "Engine/NatronQSettings.h"
#include "Engine/Project.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeGroupSerialization.h"
#include "Engine/NodeSerialization.h"
#include "Engine/NodeUpgrade.h"
#include "Engine/Plugin.h"
#include "Engine/ProcessHandler.h"
#include "Engine/ProjectGuiSerialization.h"
#include "Engine/ProjectLoadReport.h"
#include "Engine/Settings.h"
#include "Engine/DiskCacheNode.h"
#include "Engine/KnobFile.h"
#include "Engine/RotoStrokeItem.h"
#include "Engine/Utils.h" // convertFromPlainText
#include "Engine/ViewIdx.h"
#include "Engine/UndoCommand.h"
#include "Engine/ViewerInstance.h"

#include "Global/QtCompat.h"
#include "Global/StrUtils.h"

#include "Gui/ActionShortcuts.h"
#include "Gui/DialogButtonBox.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/Gui.h"
#include "Gui/GuiTest.h"
#include "Gui/BackdropGui.h"
#include "Gui/NodeGraph.h"
#include "Gui/NodeGraphUndoRedo.h"
#include "Gui/NodeGui.h"
#include "Gui/KnobGuiContainerHelper.h"
#include "Gui/KnobGuiFile.h"
#include "Gui/MultiInstancePanel.h"
#include "Gui/ProgressPanel.h"
#include "Gui/ViewerTab.h"
#include "Gui/SplashScreen.h"
#include "Gui/SpinBox.h" // KnobSpinBox::endKeptEditsOfProject()
#include "Gui/ScriptEditor.h"
#include "Gui/ViewerGL.h"

NATRON_NAMESPACE_ENTER

struct RotoPaintData
{
    NodePtr rotoPaintNode;
    RotoStrokeItemPtr stroke;
    bool isPainting;
    bool turboAlreadyActiveBeforePainting;

    ///The last mouse event tick bounding box, to render the least possible
    RectD lastStrokeMovementBbox;

    ///The index of the points/stroke we have rendered
    int lastStrokeIndex, multiStrokeIndex;

    ///The last points of the mouse event
    std::list<std::pair<Point, double> > lastStrokePoints;

    ///Used for the rendering algorithm to know where we stopped along the path
    double distToNextIn, distToNextOut;

    //The image used to render the currently drawn stroke mask
    ImagePtr strokeImage;

    RotoPaintData()
        : rotoPaintNode()
        , stroke()
        , isPainting(false)
        , turboAlreadyActiveBeforePainting(false)
        , lastStrokeMovementBbox()
        , lastStrokeIndex(-1)
        , multiStrokeIndex(0)
        , lastStrokePoints()
        , distToNextIn(0)
        , distToNextOut(0)
        , strokeImage()
    {
    }
};

struct KnobDnDData
{
    KnobIWPtr source;
    int sourceDimension;
    QDrag* drag;
};

struct GuiAppInstancePrivate
{
    // ptr to the Gui interface. A QPointer, because the Gui deletes itself when its window is
    // closed (Qt::WA_DeleteOnClose), possibly before this instance quits, e.g. if the event loop
    // exits before the renders are aborted: aboutToQuit() must not use a deleted Gui.
    QPointer<Gui> _gui;
    bool _isClosing;

    //////////////
    ////This one is a little tricky:
    ////If the GUI is showing a dialog, then when the exec loop of the dialog returns, it will
    ////immediately process events that were triggered meanwhile. That means that if the dialog
    ////is popped after a request made inside a plugin action, then it may trigger another action
    ////like, say, overlay focus gain on the viewer. If this boolean is true we then don't do any
    ////check on the recursion level of actions. This is a limitation of using the main "qt" thread
    ////as the main "action" thread.
    int _showingDialog;
    mutable QMutex _showingDialogMutex;
    FileDialogPreviewProviderPtr _previewProvider;
    mutable QMutex lastTimelineViewerMutex;
    NodePtr lastTimelineViewer;
    LoadProjectSplashScreen* loadProjectSplash;
    std::string declareAppAndParamsString;
    int overlayRedrawRequests;
    mutable QMutex rotoDataMutex;
    RotoPaintData rotoData;
    std::list<SequenceTime> timelineKeyframes, timelineUserKeys;
    KnobDnDData knobDnd;
    // the report of the last project load (showPluginVersionsReport()), while it is shown
    QPointer<QDialog> loadReport;
    // the report of the last upgrade of nodes (upgradeNodes()), while it is shown
    QPointer<QDialog> upgradeReport;

    GuiAppInstancePrivate()
        : _gui(NULL)
        , _isClosing(false)
        , _showingDialog(0)
        , _showingDialogMutex()
        , _previewProvider()
        , lastTimelineViewerMutex()
        , lastTimelineViewer()
        , loadProjectSplash(0)
        , declareAppAndParamsString()
        , overlayRedrawRequests(0)
        , rotoDataMutex()
        , rotoData()
        , timelineKeyframes()
        , timelineUserKeys()
        , knobDnd()
    {
        _previewProvider = std::make_shared<FileDialogPreviewProvider>();
        rotoData.turboAlreadyActiveBeforePainting = false;
    }

};

namespace {
// A dialog shown by the app: isShowingDialog() is true while it is open. When the last one is gone, the viewers that
// lost the focus while it showed give their overlays the LoseFocus they waited for (ViewerTab::notifyOverlaysFocusLost()
// and giveFocusToNewOverlaysNow()).
class ShowingDialogScope
{
public:
    explicit ShowingDialogScope(GuiAppInstancePrivate& imp)
        : _imp(imp)
    {
        QMutexLocker l(&_imp._showingDialogMutex);
        ++_imp._showingDialog;
    }

    ~ShowingDialogScope()
    {
        bool last;
        {
            QMutexLocker l(&_imp._showingDialogMutex);
            last = (--_imp._showingDialog == 0);
        }
        Gui* gui = _imp._gui; // (a QPointer: read once)
        if ( !last || !gui ) {
            return;
        }
        if ( QThread::currentThread() == qApp->thread() ) {
            gui->giveFocusToNewOverlaysLater();
        } else {
            // a dialog from another thread (a plug-in's message during a render): queued to the main thread, and
            // dropped if the Gui is gone first
            QMetaObject::invokeMethod(gui, [gui]() { gui->giveFocusToNewOverlaysLater(); }, Qt::QueuedConnection);
        }
    }

    ShowingDialogScope(const ShowingDialogScope&) = delete;
    ShowingDialogScope& operator=(const ShowingDialogScope&) = delete;

private:
    GuiAppInstancePrivate& _imp;
};
} // anonymous namespace

GuiAppInstance::GuiAppInstance(int appID)
    : AppInstance(appID)
    , _imp(new GuiAppInstancePrivate)

{
#ifdef DEBUG
    qDebug() << "GuiAppInstance()" << (void*)(this);
#endif
}

void
GuiAppInstance::resetPreviewProvider()
{
    deletePreviewProvider();
    _imp->_previewProvider = std::make_shared<FileDialogPreviewProvider>();
}

void
GuiAppInstance::deletePreviewProvider()
{
    /**
       Kill the nodes used to make the previews in the file dialogs
     **/
    if (_imp->_previewProvider) {
        if (_imp->_previewProvider->viewerNode) {
            //_imp->_gui->removeViewerTab(_imp->_previewProvider->viewerUI, true, true);
            _imp->_previewProvider->viewerNodeInternal->destroyNode(true, false);
            _imp->_previewProvider->viewerNodeInternal.reset();
        }

        if (_imp->_previewProvider->readerNode) {
            _imp->_previewProvider->readerNode->destroyNode(true, false);
            _imp->_previewProvider->readerNode.reset();
        }

        _imp->_previewProvider.reset();
    }
}

void
GuiAppInstance::aboutToQuit()
{
#ifdef DEBUG
    qDebug() << "GuiAppInstance::aboutToQuit()" << (void*)(this);
#endif
    deletePreviewProvider();

    if (_imp->_gui) {
        ///don't show dialogs when about to close, otherwise we could enter in a deadlock situation
        _imp->_gui->setGuiAboutToClose(true);

        _imp->_gui->notifyGuiClosing();
        GuiTest::checkPanelsAtGuiClosing( _imp->_gui );
        GuiTest::holdQuitAfterGuiClosing(false);

        AppInstance::aboutToQuit();

        _imp->_isClosing = true;
        _imp->_gui->hide();
        _imp->_gui->close();
        _imp->_gui->deleteLater();
        GuiTest::holdQuitAfterGuiClosing(true);

        // Make sure all events are processed. Another quit (natron.quit(), a termination signal) waits until
        // this one is done (#1786).
        {
            AppManager::NestedEventLoopRAII nestedLoop;
            qApp->processEvents();
        }
        // Make sure all deleteLater calls are reached
        qApp->sendPostedEvents(0, QEvent::DeferredDelete);

        _imp->_gui = 0;
    }
}

GuiAppInstance::~GuiAppInstance()
{
#ifdef DEBUG
    qDebug() << "~GuiAppInstance()" << (void*)(this);
#endif
}

bool
GuiAppInstance::isClosing() const
{
    return !_imp || _imp->_isClosing;
}

void
GuiAppInstance::loadInternal(const CLArgs& cl,
                             bool makeEmptyInstance)
{
    if (getAppID() == 0) {
        appPTR->setLoadingStatus( tr("Creating user interface...") );
    }

    try {
        declareCurrentAppVariable_Python();
    } catch (const std::exception& e) {
        throw std::runtime_error( e.what() );
    }

    GuiAppInstancePtr thisShared = std::dynamic_pointer_cast<GuiAppInstance>( shared_from_this() );
    assert(thisShared);
    _imp->_gui = new Gui(thisShared);
    _imp->_gui->createGui();

    printAutoDeclaredVariable(_imp->declareAppAndParamsString);

    ///if the app is interactive, build the plugins toolbuttons from the groups we extracted off the plugins.
    _imp->_gui->createPluginsToolButtons();

    Q_EMIT pluginsPopulated();

    ///show the gui
    if ( appPTR->isDialogsDisabled() ) {
        // --no-dialogs (scripts and tests): do not steal the focus from the user's work
        _imp->_gui->setAttribute(Qt::WA_ShowWithoutActivating);
    }
    _imp->_gui->show();


    SettingsPtr nSettings = appPTR->getCurrentSettings();
    QObject::connect( getProject().get(), SIGNAL(formatChanged(Format)), this, SLOT(projectFormatChanged(Format)) );

    // no update check in test mode (--test): no network access, no question. Nor in a homemade build ("Devel"), whose
    // updates come from the sources it was built from
    const bool develBuild = QString::fromUtf8(NATRON_DEVELOPMENT_STATUS) == QString::fromUtf8(NATRON_DEVELOPMENT_DEVEL);
    if ( !appPTR->isTestMode() && !develBuild ) {
        NatronQSettings settings;
        if ( !settings.contains( QString::fromUtf8("checkForUpdates") ) ) {
            const std::string title = tr("Updates").toStdString();
            const std::string question = tr("Do you want %1 to check for updates "
                                            "on launch of the application?").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).toStdString();
            if ( appPTR->isDialogsDisabled() ) {
                // --no-dialogs: do not save an answer the user did not give, ask again on the next launch
                Dialogs::printDismissedDialog(title, question);
            } else {
                StandardButtonEnum reply = Dialogs::questionDialog(title, question, false);
                // not answered (closed by a termination signal, #1730): ask again on the next launch
                if ( (reply == eStandardButtonYes) || (reply == eStandardButtonNo) ) {
                    nSettings->setCheckUpdatesEnabled(reply == eStandardButtonYes);
                }
            }
        }

        if ( nSettings->isCheckForUpdatesEnabled() ) {
            appPTR->setLoadingStatus( tr("Checking if updates are available...") );
            checkForNewVersion();
        }
    }

    // a GUI test (--test) uses the default settings: no question about the user's appearance
    if ( !appPTR->isTestMode() && nSettings->isDefaultAppearanceOutdated() ) {
        StandardButtonEnum reply = Dialogs::questionDialog(tr("Appearance").toStdString(),
                                                           tr("The default appearance of %1 changed since last version.\n"
                                                              "Would you like to use the new default appearance?").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).toStdString(), false);
        if (reply == eStandardButtonYes) {
            nSettings->restoreDefaultAppearance();
        }
    }

    /// Create auto-save dir if it does not exists
    QDir dir = Project::autoSavesDir();
    dir.mkpath( QString::fromUtf8(".") );


    if (getAppID() == 0) {
        QString missingOpenGLError;
        if ( !appPTR->hasOpenGLForRequirements(eOpenGLRequirementsTypeViewer, &missingOpenGLError) ) {
            if ( appPTR->isTestMode() ) {
                // a GUI test cannot run without the OpenGL of the viewer: it is skipped, not failed
                std::cout << "SKIP: " << missingOpenGLError.toStdString() << std::endl;
                appPTR->requestQuit(77);
            }
            throw std::runtime_error( missingOpenGLError.toStdString() );
        }

        // Not in a GUI test (--test): the question is about the user's preferences, and the tests use the
        // default settings with the OpenColorIO configuration of the OCIO environment variable.
        if ( !appPTR->isTestMode() ) {
            appPTR->getCurrentSettings()->doOCIOStartupCheckIfNeeded();
        }

        if ( !appPTR->isShorcutVersionUpToDate() ) {
            StandardButtonEnum reply = questionDialog(tr("Shortcuts").toStdString(),
                                                      tr("Default shortcuts for %1 have changed, "
                                                         "would you like to set them to their defaults?\n"
                                                         "Clicking no will keep the old shortcuts hence if a new shortcut has been "
                                                         "set to something else than an empty shortcut you will not benefit of it.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).toStdString(),
                                                      false,
                                                      StandardButtons(eStandardButtonYes | eStandardButtonNo),
                                                      eStandardButtonNo);
            if (reply == eStandardButtonYes) {
                appPTR->restoreDefaultShortcuts();
            }
        }
    }

    if (makeEmptyInstance) {
        return;
    }

    executeCommandLinePythonCommands(cl);

    /// If this is the first instance of the software, try to load an autosave
    /// (never in test mode: the auto-saves may be the user's, and they are neither restored nor removed)
    if ( (getAppID() == 0) && cl.getScriptFilename().isEmpty() && !appPTR->isTestMode() ) {
        if ( findAndTryLoadUntitledAutoSave() ) {
            ///if we successfully loaded an autosave ignore the specified project in the launch args.
            return;
        }
    }


    QFileInfo info( cl.getScriptFilename() );

    if ( cl.getScriptFilename().isEmpty() || !info.exists() ) {
        getProject()->createViewer();
        execOnProjectCreatedCallback();

        const QString& imageFile = cl.getImageFilename();
        if ( !imageFile.isEmpty() ) {
            handleFileOpenEvent( imageFile.toStdString() );
        }
    } else {
        const bool isProject = Project::isProjectFile( info.absoluteFilePath() );
        if ( !isProject && Project::hasPythonFileExtension( info.fileName() ) ) {
            appPTR->setLoadingStatus( tr("Loading script: ") + cl.getScriptFilename() );

            ///If this is a Python script, execute it
            loadPythonScript(info);
            execOnProjectCreatedCallback();
        } else if (isProject) {
            ///Otherwise just load the project specified (a .ntp file, or a project saved as a Python script).
            QString name = info.fileName();
            QString path = info.path();
            StrUtils::ensureLastPathSeparator(path);
            appPTR->setLoadingStatus(tr("Loading project: ") + path + name);
            getProject()->loadProject(path, name);
            ///remove any file open event that might have occurred
            appPTR->setFileToOpen( QString() );
        } else {
            Dialogs::errorDialog( tr("Invalid file").toStdString(),
                                  tr("%1 only accepts python scripts or .ntp project files").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).toStdString() );
            execOnProjectCreatedCallback();
        }
    }

    const QString& extraOnProjectCreatedScript = cl.getDefaultOnProjectLoadedScript();
    if ( !extraOnProjectCreatedScript.isEmpty() ) {
        QFileInfo cbInfo(extraOnProjectCreatedScript);
        if ( cbInfo.exists() ) {
            loadPythonScript(cbInfo);
        }
    }

    if ( (getAppID() == 0) && appPTR->isTestMode() && !cl.getTestScript().isEmpty() ) {
        GuiTest::scheduleTestScript( cl.getTestScript() );
    }
} // load

bool
GuiAppInstance::findAndTryLoadUntitledAutoSave()
{
    if ( !appPTR->getCurrentSettings()->isAutoSaveEnabledForUnsavedProjects() ) {
        return false;
    }
    if ( appPTR->isDialogsDisabled() ) {
        // --no-dialogs: never touch the user's crash-recovery auto-saves. Restoring one (the
        // default answer) would load it in this session, which then deletes it when quitting
        // without saving; answering No would delete it right away.
        return false;
    }

    QDir savesDir( Project::autoSavesDir() );
    QStringList entries = savesDir.entryList(QDir::Files | QDir::NoDotAndDotDot);
    QStringList foundAutosaves;
    for (int i = 0; i < entries.size(); ++i) {
        const QString & entry = entries.at(i);
        // text auto-saves (by Natron 2.5 and earlier) and binary ones
        int suffixPos = Project::findAutoSaveSuffix(entry);
        if ( (suffixPos == -1) || entry.contains( QString::fromUtf8("RENDER_SAVE") ) ) {
            continue;
        }

        foundAutosaves << entry;
    }
    if ( foundAutosaves.empty() ) {
        return false;
    }

    QString text = tr("An auto-saved project was found with no associated project file.\n"
                      "Would you like to restore it?\n"
                      "Clicking No will remove this auto-save.");

    StandardButtonEnum ret = Dialogs::questionDialog(tr("Auto-save").toStdString(),
                                                     text.toStdString(), false, StandardButtons(eStandardButtonYes | eStandardButtonNo),
                                                     eStandardButtonYes);
    if ( (ret == eStandardButtonNo) || (ret == eStandardButtonEscape) ) {
        Project::clearAutoSavesDir();

        return false;
    }

    for (int i = 0; i < foundAutosaves.size(); ++i) {
        const QString& autoSaveFileName = foundAutosaves[i];
        if (i == 0) {
            //Load the first one into the current instance of Natron, then open-up new instances
            if ( !getProject()->loadProject(savesDir.path() + QLatin1Char('/'), autoSaveFileName, true) ) {
                return false;
            }
        } else if ( !loadProjectInNewWindow(savesDir.path() + QLatin1Char('/'), autoSaveFileName, true, true) ) {
            // this window already restored the first auto-save: it must not also create a new project
            return true;
        }
    }

    return true;
} // findAndTryLoadAutoSave

void
GuiAppInstance::createNodeGui(const NodePtr &node,
                              const NodePtr& parentMultiInstance,
                              const CreateNodeArgs& args)
{
    GuiTest::nodeCreated(node);
    NodeCollectionPtr group = node->getGroup();
    NodeGraph* graph;

    if (group) {
        NodeGraphI* graph_i = group->getNodeGraph();
        assert(graph_i);
        graph = dynamic_cast<NodeGraph*>(graph_i);
        assert(graph);
    } else {
        graph = _imp->_gui->getNodeGraph();
    }
    if (!graph) {
        throw std::logic_error("");
    }

    NodesGuiList selectedNodes = graph->getSelectedNodes();
    NodeGuiPtr nodegui = _imp->_gui->createNodeGUI(node, args);
    assert(nodegui);

    if (parentMultiInstance && nodegui) {
        nodegui->hideGui();


        NodeGuiIPtr parentNodeGui_i = parentMultiInstance->getNodeGui();
        assert(parentNodeGui_i);
        nodegui->setParentMultiInstance( std::dynamic_pointer_cast<NodeGui>(parentNodeGui_i) );
    }

    bool isViewer = node->isEffectViewer() != 0;
    if (isViewer) {
        _imp->_gui->createViewerGui(node);
    }

    // Must be done after the viewer gui has been created
    _imp->_gui->createNodeViewerInterface(nodegui);


    NodeGroup* isGroup = node->isEffectGroup();
    if ( isGroup && isGroup->isSubGraphUserVisible() ) {
        _imp->_gui->createGroupGui(node, args);
    }

    ///Don't initialize inputs if it is a multi-instance child since it is not part of  the graph
    if (!parentMultiInstance) {
        nodegui->initializeInputs();
    }

    NodeSerializationPtr serialization = args.getProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization);
    if ( !serialization && !isViewer ) {
        ///we make sure we can have a clean preview.
        node->computePreviewImage( getTimeLine()->currentFrame() );
        triggerAutoSave();
    }


    ///only move main instances
    if ( node->getParentMultiInstanceName().empty() && !serialization) {
        bool autoConnect = args.getProperty<bool>(kCreateNodeArgsPropAutoConnect);

        if ( selectedNodes.empty() || serialization) {
            autoConnect = false;
        }
        double xPosHint = serialization ? std::numeric_limits<int>::min() : args.getProperty<double>(kCreateNodeArgsPropNodeInitialPosition, 0);
        double yPosHint = serialization ? std::numeric_limits<int>::min() : args.getProperty<double>(kCreateNodeArgsPropNodeInitialPosition, 1);
        if ( (xPosHint != std::numeric_limits<int>::min()) && (yPosHint != std::numeric_limits<int>::min()) && (!autoConnect) ) {
            QPointF pos = nodegui->mapToParent( nodegui->mapFromScene( QPointF(xPosHint, yPosHint) ) );
            nodegui->refreshPosition( pos.x(), pos.y(), true );
        } else {
            BackdropGui* isBd = dynamic_cast<BackdropGui*>( nodegui.get() );
            if (!isBd) {
                NodeGuiPtr selectedNode;
                if ( !serialization && (selectedNodes.size() == 1) ) {
                    selectedNode = selectedNodes.front();
                    BackdropGui* isBackdropGui = dynamic_cast<BackdropGui*>( selectedNode.get() );
                    if (isBackdropGui) {
                        selectedNode.reset();
                    }
                }
                // a Group (a PyPlug too) is connected by onGroupCreationFinished(), once the nodes inside it give it
                // its inputs and its output PAR; not the other NodeGroups (Write, Tracker), which get no such call
                if ( isGroup && (node->getPluginID() == PLUGINID_NATRON_GROUP) && autoConnect && selectedNode &&
                     graph->setCreationSelection(nodegui, selectedNode) ) {
                    return;
                }
                nodegui->getDagGui()->moveNodesForIdealPosition(nodegui, selectedNode, autoConnect);
            }
        }
    }
    graph->endNodeCreation(nodegui);
} // createNodeGui

std::string
GuiAppInstance::openImageFileDialog()
{
    ShowingDialogScope showingDialog(*_imp);
    std::string ret = _imp->_gui->openImageSequenceDialog();

    return ret;
}

std::string
GuiAppInstance::saveImageFileDialog()
{
    ShowingDialogScope showingDialog(*_imp);
    std::string ret =  _imp->_gui->saveImageSequenceDialog();

    return ret;
}

AppInstancePtr
GuiAppInstance::loadProjectInNewWindow(const QString& path,
                                       const QString& name,
                                       bool isUntitledAutosave,
                                       bool attemptToLoadAutosave,
                                       const std::optional<MissingPluginsActionEnum>& missingPluginsAction)
{
    CLArgs cl;
    AppInstancePtr newApp = appPTR->newAppInstance(cl, true);

    // newAppInstance() returns NULL, after showing an error dialog, if the new window could not be loaded:
    // this crashed, e.g. when app.loadProject() was called after a stale traceback (#1436)
    if (!newApp) {
        return AppInstancePtr();
    }
    if ( !newApp->getProject()->loadProject(path, name, isUntitledAutosave, attemptToLoadAutosave, missingPluginsAction) ) {
        newApp->execOnProjectCreatedCallback();

        return AppInstancePtr();
    }

    return newApp;
}

Gui*
GuiAppInstance::getGui() const
{
    return _imp->_gui;
}

bool
GuiAppInstance::shouldRefreshPreview() const
{
    return !_imp->_gui->isDraftRenderEnabled();
}

void
GuiAppInstance::errorDialog(const std::string & title,
                            const std::string & message,
                            bool useHtml) const
{
    appPTR->hideSplashScreen();
    ShowingDialogScope showingDialog(*_imp);
    if (!_imp->_gui) {
        return;
    }
    _imp->_gui->errorDialog(title, message, useHtml);
}

void
GuiAppInstance::errorDialog(const std::string & title,
                            const std::string & message,
                            bool* stopAsking,
                            bool useHtml) const
{
    appPTR->hideSplashScreen();
    ShowingDialogScope showingDialog(*_imp);
    if (!_imp->_gui) {
        return;
    }
    _imp->_gui->errorDialog(title, message, stopAsking, useHtml);
}

void
GuiAppInstance::warningDialog(const std::string & title,
                              const std::string & message,
                              bool useHtml) const
{
    appPTR->hideSplashScreen();
    ShowingDialogScope showingDialog(*_imp);
    if (!_imp->_gui) {
        return;
    }
    _imp->_gui->warningDialog(title, message, useHtml);
}

void
GuiAppInstance::warningDialog(const std::string & title,
                              const std::string & message,
                              bool* stopAsking,
                              bool useHtml) const
{
    appPTR->hideSplashScreen();
    ShowingDialogScope showingDialog(*_imp);
    if (!_imp->_gui) {
        return;
    }
    _imp->_gui->warningDialog(title, message, stopAsking, useHtml);
}

void
GuiAppInstance::informationDialog(const std::string & title,
                                  const std::string & message,
                                  bool useHtml) const
{
    appPTR->hideSplashScreen();
    ShowingDialogScope showingDialog(*_imp);
    if (!_imp->_gui) {
        return;
    }
    _imp->_gui->informationDialog(title, message, useHtml);
}

void
GuiAppInstance::informationDialog(const std::string & title,
                                  const std::string & message,
                                  bool* stopAsking,
                                  bool useHtml) const
{
    appPTR->hideSplashScreen();
    ShowingDialogScope showingDialog(*_imp);
    if (!_imp->_gui) {
        return;
    }
    _imp->_gui->informationDialog(title, message, stopAsking, useHtml);
}

StandardButtonEnum
GuiAppInstance::questionDialog(const std::string & title,
                               const std::string & message,
                               bool useHtml,
                               StandardButtons buttons,
                               StandardButtonEnum defaultButton) const
{
    appPTR->hideSplashScreen();
    ShowingDialogScope showingDialog(*_imp);
    if (!_imp->_gui) {
        return eStandardButtonIgnore;
    }
    StandardButtonEnum ret =  _imp->_gui->questionDialog(title, message, useHtml, buttons, defaultButton);

    return ret;
}

StandardButtonEnum
GuiAppInstance::questionDialog(const std::string & title,
                               const std::string & message,
                               bool useHtml,
                               StandardButtons buttons,
                               StandardButtonEnum defaultButton,
                               bool* stopAsking)
{
    appPTR->hideSplashScreen();
    ShowingDialogScope showingDialog(*_imp);
    if (!_imp->_gui) {
        return eStandardButtonIgnore;
    }
    StandardButtonEnum ret =  _imp->_gui->questionDialog(title, message, useHtml, buttons, defaultButton, stopAsking);

    return ret;
}

bool
GuiAppInstance::isShowingDialog() const
{
    QMutexLocker l(&_imp->_showingDialogMutex);

    return _imp->_showingDialog > 0;
}

void
GuiAppInstance::loadProjectGui(bool isAutosave, boost::archive::xml_iarchive & archive) const
{
    _imp->_gui->loadProjectGui(isAutosave, archive);
}

void
GuiAppInstance::loadProjectGui(bool isAutosave, PortableBinaryIArchive & archive) const
{
    _imp->_gui->loadProjectGui(isAutosave, archive);
}

void
GuiAppInstance::loadProjectGui(const ProjectGuiSerialization& obj) const
{
    if (_imp->_gui) {
        _imp->_gui->loadProjectGui(obj);
    }
}

void
GuiAppInstance::saveProjectGui(boost::archive::xml_oarchive & archive)
{
    if (_imp->_gui) {
        _imp->_gui->saveProjectGui(archive);
    }
}

void
GuiAppInstance::saveProjectGui(PortableBinaryOArchive & archive)
{
    if (_imp->_gui) {
        _imp->_gui->saveProjectGui(archive);
    }
}

void
GuiAppInstance::setupViewersForViews(const std::vector<std::string>& viewNames)
{
    _imp->_gui->updateViewersViewsMenu(viewNames);
}

void
GuiAppInstance::setViewersCurrentView(ViewIdx view)
{
    _imp->_gui->setViewersCurrentView(view);
}

void
GuiAppInstance::notifyRenderStarted(const QString & sequenceName,
                                    int firstFrame,
                                    int lastFrame,
                                    int frameStep,
                                    unsigned int mipMapLevel,
                                    bool canPause,
                                    OutputEffectInstance* writer,
                                    const ProcessHandlerPtr & process)
{
    _imp->_gui->onRenderStarted(sequenceName, firstFrame, lastFrame, frameStep, mipMapLevel, canPause, writer, process);
}

void
GuiAppInstance::notifyRenderRestarted( OutputEffectInstance* writer,
                                       const ProcessHandlerPtr & process)
{
    _imp->_gui->onRenderRestarted(writer, process);
}

void
GuiAppInstance::setUndoRedoStackLimit(int limit)
{
    _imp->_gui->setUndoRedoStackLimit(limit);
}

void
GuiAppInstance::progressStart(const NodePtr& node,
                              const std::string &message,
                              const std::string &messageid,
                              bool canCancel)
{
    _imp->_gui->progressStart(node, message, messageid, canCancel);
}

void
GuiAppInstance::progressEnd(const NodePtr& node)
{
    _imp->_gui->progressEnd(node);
}

bool
GuiAppInstance::progressUpdate(const NodePtr& node,
                               double t)
{
    bool ret =  _imp->_gui->progressUpdate(node, t);

    return ret;
}

void
GuiAppInstance::onMaxPanelsOpenedChanged(int maxPanels)
{
    _imp->_gui->onMaxVisibleDockablePanelChanged(maxPanels);
}

void
GuiAppInstance::onRenderQueuingChanged(bool queueingEnabled)
{
    _imp->_gui->getProgressPanel()->onRenderQueuingSettingChanged(queueingEnabled);
}

void
GuiAppInstance::connectViewersToViewerCache()
{
    if (_imp->_gui) {
        _imp->_gui->connectViewersToViewerCache();
    }
}

void
GuiAppInstance::disconnectViewersFromViewerCache()
{
    if (_imp->_gui) {
        _imp->_gui->disconnectViewersFromViewerCache();
    }
}

FileDialogPreviewProviderPtr
GuiAppInstance::getPreviewProvider() const
{
    return _imp->_previewProvider;
}

void
GuiAppInstance::projectFormatChanged(const Format& /*f*/)
{
    if (_imp->_previewProvider && _imp->_previewProvider->viewerNode && _imp->_previewProvider->viewerUI) {
        _imp->_previewProvider->viewerUI->getInternalNode()->renderCurrentFrame(true);
    }
}

bool
GuiAppInstance::isGuiFrozen() const
{
    return _imp->_gui ? _imp->_gui->isGUIFrozen() : false;
}

void
GuiAppInstance::clearViewersLastRenderedTexture()
{
    std::list<ViewerTab*> tabs = _imp->_gui->getViewersList_mt_safe();

    for (std::list<ViewerTab * >::const_iterator it = tabs.begin(); it != tabs.end(); ++it) {
        (*it)->getViewer()->clearLastRenderedTexture();
    }
}

void
GuiAppInstance::redrawAllViewers()
{
    _imp->_gui->redrawAllViewers();
}

void
GuiAppInstance::toggleAutoHideGraphInputs()
{
    _imp->_gui->toggleAutoHideGraphInputs();
}

void
GuiAppInstance::appendToScriptEditor(const std::string& str)
{
    // There is no Gui (and no Script Editor) yet while loadInternal() declares the app variable,
    // and no longer after aboutToQuit(): print to stdout like AppInstance does.
    if (_imp->_gui) {
        _imp->_gui->appendToScriptEditor(str);
    } else {
        AppInstance::appendToScriptEditor(str);
    }
}

void
GuiAppInstance::appendPlainTextToScriptEditor(const std::string& str)
{
    if (_imp->_gui) {
        // The Script Editor output auto-detects rich text
        _imp->_gui->appendToScriptEditor( ScriptEditor::plainTextToHtml( QString::fromUtf8( str.c_str() ) ).toStdString() );
    } else {
        AppInstance::appendPlainTextToScriptEditor(str);
    }
}

void
GuiAppInstance::printAutoDeclaredVariable(const std::string& str)
{
    if (_imp->_gui) {
        _imp->_gui->printAutoDeclaredVariable(str);
    }
}

void
GuiAppInstance::setLastViewerUsingTimeline(const NodePtr& node)
{
    if (!node) {
        QMutexLocker k(&_imp->lastTimelineViewerMutex);
        _imp->lastTimelineViewer.reset();

        return;
    }
    if ( node->isEffectViewer() ) {
        QMutexLocker k(&_imp->lastTimelineViewerMutex);
        _imp->lastTimelineViewer = node;
    }
}

ViewerInstance*
GuiAppInstance::getLastViewerUsingTimeline() const
{
    QMutexLocker k(&_imp->lastTimelineViewerMutex);

    if (!_imp->lastTimelineViewer) {
        return 0;
    }

    return _imp->lastTimelineViewer->isEffectViewer();
}

void
GuiAppInstance::discardLastViewerUsingTimeline()
{
    QMutexLocker k(&_imp->lastTimelineViewerMutex);

    _imp->lastTimelineViewer.reset();
}

void
GuiAppInstance::declareCurrentAppVariable_Python()
{
#ifdef NATRON_RUN_WITHOUT_PYTHON

    return;
#endif
    std::string appIDStr = getAppIDString();
    /// define the app variable. natron.getInstance() and the other functions of the Python API that return the App of
    /// this project return the object bound here (template boundAppObject in Engine/typesystem_engine.xml)
    std::stringstream ss;

    ss << appIDStr << " = " << NATRON_GUI_PYTHON_MODULE_NAME << ".natron.getGuiInstance(" << getAppID() << ") \n";
    const KnobsVec& knobs = getProject()->getKnobs();
    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        const std::string& name = (*it)->getName();
        if ( NATRON_PYTHON_NAMESPACE::isKeyword(name) ) {
            // Report instead of throwing: this is reached from Qt slots (e.g. File > New Project) (#1436).
            appendPlainTextToScriptEditor("GuiAppInstance::declareCurrentAppVariable_Python(): " + name + " is a Python keyword");
            continue;
        }
        ss << appIDStr << "." << name << " = "  << appIDStr  << ".getProjectParam('" << name << "')\n";
    }

    std::string script = ss.str();
    std::string err;
    _imp->declareAppAndParamsString = script;
    bool ok = NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0);
    if (!ok) {
        // Report instead of throwing: this is reached from Qt slots (e.g. File > New Project), and the
        // exception would abort the creation of the project window (#1436).
        appendPlainTextToScriptEditor("GuiAppInstance::declareCurrentAppVariable_Python(): " + err);
    }
}

void
GuiAppInstance::createLoadProjectSplashScreen(const QString& projectFile)
{
    {
        AppManager::NestedEventLoopRAII nestedLoop; // a quit waits until this returns (#1786)
        QCoreApplication::processEvents();
    }
    if (_imp->loadProjectSplash) {
        return;
    }
    _imp->loadProjectSplash = new LoadProjectSplashScreen(projectFile);
    _imp->loadProjectSplash->setAttribute(Qt::WA_DeleteOnClose, 0);
}

void
GuiAppInstance::updateProjectLoadStatus(const QString& str)
{
    if (!_imp->loadProjectSplash) {
        return;
    }
    _imp->loadProjectSplash->updateText(str);
}

void
GuiAppInstance::closeLoadProjectSplashScreen()
{
    if (_imp->loadProjectSplash) {
        _imp->loadProjectSplash->hide();
        _imp->loadProjectSplash->close();
        _imp->loadProjectSplash->deleteLater();
        _imp->loadProjectSplash = 0;
    }
}

void
GuiAppInstance::renderAllViewers(bool canAbort)
{
    _imp->_gui->renderAllViewers(canAbort);
}

bool
GuiAppInstance::holdRenders(const NodePtr& node)
{
    // (a render thread may set a parameter: no overlay does)
    if ( !_imp->_gui || ( QThread::currentThread() != qApp->thread() ) ) {
        return false;
    }
    bool isPainting;
    {
        QMutexLocker k(&_imp->rotoDataMutex);
        isPainting = _imp->rotoData.isPainting;
    }

    return _imp->_gui->holdRenders(node, isPainting);
}

void
GuiAppInstance::refreshAllPreviews()
{
    getProject()->refreshPreviews();
}

void
GuiAppInstance::abortAllViewers()
{
    _imp->_gui->abortAllViewers();
}

void
GuiAppInstance::reloadStylesheet()
{
    if (_imp->_gui) {
        _imp->_gui->reloadStylesheet();
    }
}

void
GuiAppInstance::queueRedrawForAllViewers()
{
    assert( QThread::currentThread() == qApp->thread() );
    ++_imp->overlayRedrawRequests;
}

int
GuiAppInstance::getOverlayRedrawRequestsCount() const
{
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->overlayRedrawRequests;
}

void
GuiAppInstance::clearOverlayRedrawRequests()
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->overlayRedrawRequests = 0;
}

void
GuiAppInstance::onGroupCreationFinished(const NodePtr& node,
                                        const NodeSerializationPtr& serialization, bool autoConnect)
{
    NodeGuiIPtr node_gui_i = node->getNodeGui();
    if (autoConnect && !serialization && node_gui_i) {
        NodeGraph* graph = 0;
        NodeCollectionPtr collection = node->getGroup();
        assert(collection);
        NodeGroup* isGrp = dynamic_cast<NodeGroup*>( collection.get() );
        if (isGrp) {
            NodeGraphI* graph_i = isGrp->getNodeGraph();
            assert(graph_i);
            graph = dynamic_cast<NodeGraph*>(graph_i);
        } else {
            graph = _imp->_gui->getNodeGraph();
        }
        assert(graph);
        if (!graph) {
            throw std::logic_error("");
        }
        NodeGuiPtr nodeGui = std::dynamic_pointer_cast<NodeGui>(node_gui_i);
        // the node selected when the Group was created (createNodeGui()), not the current selection, which is the
        // Group itself after its creation
        NodeGuiPtr selectedNode = graph->getCreationSelection(nodeGui);
        if (!selectedNode) {
            NodesGuiList selectedNodes = graph->getSelectedNodes();
            if ( !selectedNodes.empty() ) {
                selectedNode = selectedNodes.front();
                if ( dynamic_cast<BackdropGui * >( selectedNode.get() ) ) {
                    selectedNode.reset();
                }
            }
        }
        // a Group selected after its creation was placed by createNodeGui()
        if (selectedNode != nodeGui) {
            graph->moveNodesForIdealPosition(nodeGui, selectedNode, true);
        }
        graph->endNodeCreation(nodeGui);
    }

    AppInstance::onGroupCreationFinished(node, serialization, autoConnect);

    /*std::list<ViewerInstance* > viewers = node->getConnectedViewers();
       for (std::list<ViewerInstance* >::iterator it2 = viewers.begin(); it2 != viewers.end(); ++it2) {
        (*it2)->renderCurrentFrame(false);
       }*/
}

bool
GuiAppInstance::isDraftRenderEnabled() const
{
    return _imp->_gui ? _imp->_gui->isDraftRenderEnabled() : false;
}

void
GuiAppInstance::setDraftRenderEnabled(bool b)
{
    if (_imp->_gui) {
        _imp->_gui->setDraftRenderEnabled(b);
    }
}

void
GuiAppInstance::setUserIsPainting(const NodePtr& rotopaintNode,
                                  const RotoStrokeItemPtr& stroke,
                                  bool isPainting)
{
    {
        QMutexLocker k(&_imp->rotoDataMutex);
        bool newStroke = stroke != _imp->rotoData.stroke;
        if ( isPainting && ( (rotopaintNode != _imp->rotoData.rotoPaintNode) || newStroke ) ) {
            _imp->rotoData.strokeImage.reset();
        }

        _imp->rotoData.isPainting = isPainting;
        if (isPainting) {
            _imp->rotoData.rotoPaintNode = rotopaintNode;
            _imp->rotoData.stroke = stroke;
        }

        //Reset the index if the stroke is different
        if (newStroke) {
            _imp->rotoData.lastStrokeIndex = -1;
            _imp->rotoData.multiStrokeIndex = 0;
        }

        if (rotopaintNode) {
            _imp->rotoData.turboAlreadyActiveBeforePainting = _imp->_gui->isGUIFrozen();
        }
    }
}

void
GuiAppInstance::getActiveRotoDrawingStroke(NodePtr* node,
                                           RotoStrokeItemPtr* stroke,
                                           bool *isPainting) const
{
    QMutexLocker k(&_imp->rotoDataMutex);

    *node = _imp->rotoData.rotoPaintNode;
    *stroke = _imp->rotoData.stroke;
    *isPainting = _imp->rotoData.isPainting;
}

bool
GuiAppInstance::isRenderStatsActionChecked() const
{
    return _imp->_gui->areRenderStatsEnabled();
}

bool
GuiAppInstance::saveTemp(const std::string& filename,
                         ProjectFileFormatEnum format)
{
    // the fields are the main thread's: from another thread (App.saveProjectCopy() in a render callback), the copy
    // doesn't have their kept edits
    if ( QThread::currentThread() == qApp->thread() ) {
        KnobSpinBox::endKeptEditsOfProject(this);
    }

    return AppInstance::saveTemp(filename, format);
}

bool
GuiAppInstance::save(const std::string& filename,
                     ProjectFileFormatEnum format)
{
    if ( filename.empty() ) {
        ProjectPtr project = getProject();
        if ( project->hasProjectBeenSavedByUser() ) {
            return _imp->_gui->saveProject(format);
        } else {
            // the Save As dialog: format is its default, the user's choice wins
            return _imp->_gui->saveProjectAs(format);
        }
    } else {
        return _imp->_gui->saveProjectAs(filename, format);
    }
}

bool
GuiAppInstance::saveAs(const std::string& filename,
                       ProjectFileFormatEnum format)
{
    return _imp->_gui->saveProjectAs(filename, format);
}

AppInstancePtr
GuiAppInstance::loadProject(const std::string& filename,
                            const std::optional<MissingPluginsActionEnum>& missingPluginsAction)
{
    return _imp->_gui->openProject(filename, missingPluginsAction);
}

namespace {
// The lines of a list of nodes that a dialog shows: at most kShownNodes, and a last one that says how many more there
// are, so that the dialog fits on the screen; then *details gets them all, for the dialog's details
QString
nodesForDialog(const QStringList& lines,
               QString* details)
{
    const int kShownNodes = 10;

    if (lines.size() <= kShownNodes) {
        details->clear();

        return lines.join( QLatin1Char('\n') );
    }
    *details = lines.join( QLatin1Char('\n') );
    QStringList shown = lines.mid(0, kShownNodes);
    shown.push_back( GuiAppInstance::tr("and %1 more (see the details)").arg(lines.size() - kShownNodes) );

    return shown.join( QLatin1Char('\n') );
}
} // anonymous namespace

MissingPluginsActionEnum
GuiAppInstance::chooseMissingPluginsAction(const QString& projectFile,
                                           const std::list<MissingPluginNode>& nodes,
                                           bool* listShown)
{
    *listShown = false;
    // as in background mode, the command line may say
    if ( const std::optional<MissingPluginsActionEnum> action = appPTR->getMissingPluginsAction() ) {
        return *action;
    }
    const QString title = tr("Missing plug-ins");
    const QString text = tr("%1 has nodes whose plug-in is missing or unsupported on this machine:")
                         .arg( QFileInfo(projectFile).fileName() );
    const QString list = MissingPluginNode::describe(nodes);
    const QString question = tr("Use placeholder nodes, which keep their parameters and connections so that saving the project keeps them, "
                                "and are disabled (they pass their input through)? Or delete these nodes, and load the rest of the project? "
                                "Cancel does not load the project.");
    if ( appPTR->isDialogsDisabled() || !_imp->_gui ) {
        // --no-dialogs: Cancel, which loses nothing (the load error lists the nodes again)
        Dialogs::printDismissedDialog( title.toStdString(), ( text + QLatin1Char('\n') + list + QLatin1Char('\n') + question ).toStdString() );

        return eMissingPluginsActionFail;
    }
    appPTR->hideSplashScreen();
    QString details;
    const QString shown = nodesForDialog(list.split( QLatin1Char('\n') ), &details);
    QMessageBox box(QMessageBox::Warning, title, text + QString::fromUtf8("\n\n") + shown + QString::fromUtf8("\n\n") + question,
                    QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, _imp->_gui);
    GuiTest::setMessageBoxTitle(&box, title);
    if ( !details.isEmpty() ) {
        box.setDetailedText(details);
    }
    box.button(QMessageBox::Yes)->setText( tr("Use Placeholders") );
    box.button(QMessageBox::No)->setText( tr("Delete Nodes") );
    box.setDefaultButton(QMessageBox::Yes);
    box.setEscapeButton(QMessageBox::Cancel);
    ShowingDialogScope showingDialog(*_imp);
    const int ret = GuiApplicationManager::execModalDialog(&box);
    switch (ret) {
    case QMessageBox::Yes:
        return eMissingPluginsActionPlaceholder;
    case QMessageBox::No:
        return eMissingPluginsActionDelete;
    default:
        // Cancel: the user saw the list, the load fails without another dialog
        *listShown = true;

        return eMissingPluginsActionFail;
    }
}

void
GuiAppInstance::showPluginVersionsReport(const QString& projectFile,
                                         const std::list<PyPlugVersionNode>& pyPlugVersions)
{
    if (!_imp->_gui) {
        return;
    }
    // at every load that has something to report (#3164): the nodes to upgrade or replace, which the user looks for
    // in the Node Graph
    const QStringList versions = getProject()->getPluginVersionsReport(pyPlugVersions);
    const QStringList ocio = missingOcioNamesReport( *getProject() );
    if ( versions.empty() && ocio.empty() ) {
        return;
    }
    const QString title = tr("Plug-in versions and color spaces");
    const std::list<QKeySequence> findKeys = appPTR->getKeySequenceForAction( QString::fromUtf8(kShortcutGroupNodegraph),
                                                                              QString::fromUtf8(kShortcutIDActionGraphFindNode) );
    const QString find = findKeys.empty() ? tr("Find") : tr("Find (%1)").arg( findKeys.front().toString(QKeySequence::NativeText) );
    QStringList paragraphs;
    paragraphs.push_back( tr("%1 has nodes to check. Each line starts with the name of a node, which %2 finds in the Node Graph "
                             "of the group that has it (after \"in\").")
                          .arg(QFileInfo(projectFile).fileName(), find) );
    if ( !versions.empty() ) {
        paragraphs.push_back( tr("Nodes whose plug-in or PyPlug has another version installed, or none:") + QLatin1Char('\n') +
                              versions.join( QLatin1Char('\n') ) + QLatin1Char('\n') +
                              tr("They keep the version that the project saved, so that it renders as it did, except the PyPlugs of a "
                                 "project saved by Natron 2.5 or older, which use the installed version. "
                                 "A new node gets the newest version.") );
    }
    if ( !ocio.empty() ) {
        QString used = qEnvironmentVariable(NATRON_OCIO_ENV_VAR_NAME);
        if ( !used.isEmpty() ) {
            // canonical, as the lines of the nodes give their configuration file (Project::canonicalizePath(), as the
            // plug-in reads it): one spelling of the same file
            std::string path = used.toStdString();
            getProject()->canonicalizePath(path);
            used = QString::fromUtf8( path.c_str() );
        }
        QString note = used.isEmpty() ? tr("No OpenColorIO configuration is loaded.")
                       : tr("The OpenColorIO configuration of new nodes is %1.").arg(used);
        // what the message at startup says in full (Settings::getMissingOcioConfigMessage()): only its name here
        const SettingsPtr settings = appPTR->getCurrentSettings();
        if ( settings->isMissingOcioConfigReported() ) {
            note += QLatin1Char(' ') + tr("The configuration \"%1\" selected in the Color Management preferences is not installed.")
                    .arg( QString::fromUtf8( settings->getMissingOcioConfig().c_str() ) );
        }
        note += QLatin1Char(' ') + tr("These nodes may not render, or not as they did, until another name is selected in each "
                                      "parameter, their OpenColorIO Config File is fixed, or the configuration that the "
                                      "project was made with is installed.");
        paragraphs.push_back( tr("Nodes whose OpenColorIO color space, display or view is not in their OpenColorIO configuration, "
                                 "or that have no configuration:") +
                              QLatin1Char('\n') + ocio.join( QLatin1Char('\n') ) + QLatin1Char('\n') + note );
    }
    const QString text = paragraphs.join( QString::fromUtf8("\n\n") );
    // the Script Editor keeps it, also when the dialog is closed or with --no-dialogs
    appendPlainTextToScriptEditor( ( title + QLatin1Char('\n') + text ).toStdString() );
    if ( appPTR->isTestMode() ) {
        // also in the Qt messages, which a test reads (NatronGuiTest.getMessageLog()); the dialog is not modal, and a
        // test reads it too
        qInfo().noquote() << title + QLatin1Char('\n') + text;
    } else if ( appPTR->isDialogsDisabled() ) {
        Dialogs::printDismissedDialog( title.toStdString(), text.toStdString() );

        return;
    }
    appPTR->hideSplashScreen();
    QDialog* dialog = reportDialog(_imp->loadReport, QString::fromUtf8("loadReport"));
    QPushButton* upgrade = dialog->findChild<QPushButton*>( QString::fromUtf8("loadReportUpgradeAll") );
    if (!upgrade) {
        DialogButtonBox* buttons = dialog->findChild<DialogButtonBox*>();
        assert(buttons);
        upgrade = buttons->addButton(tr("Upgrade All Nodes"), QDialogButtonBox::ActionRole);
        upgrade->setObjectName( QString::fromUtf8("loadReportUpgradeAll") );
        upgrade->setToolTip( tr("Upgrade the nodes whose plug-in or PyPlug has a newer version installed to that version, as "
                                "Edit > Upgrade to Latest Version in the right-click menu of the Node Graph does. "
                                "Edit > Undo in the Node Graph puts the old nodes back.") );
        QObject::connect( upgrade, &QPushButton::clicked, dialog, [this]() {
            upgradeAllNodesFromLoadReport();
        } );
    }
    // the nodes that can be upgraded: not a Read or Write node, whose decoder or encoder has another version
    upgrade->setVisible( hasUpgradableNodes( getProject() ) );
    upgrade->setEnabled(true);
    showReportDialog(dialog, title, text);
}

QDialog*
GuiAppInstance::reportDialog(QPointer<QDialog>& current,
                             const QString& name)
{
    // not modal, so that the user can look for the nodes in the Node Graph while it is open; its text can be selected
    // and copied
    QDialog* dialog = current.data();
    if (dialog) {
        return dialog;
    }
    dialog = new QDialog(_imp->_gui);
    dialog->setObjectName(name);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    QVBoxLayout* layout = new QVBoxLayout(dialog);
    QPlainTextEdit* edit = new QPlainTextEdit(dialog);
    edit->setObjectName( name + QString::fromUtf8("Text") );
    edit->setReadOnly(true);
    edit->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    layout->addWidget(edit);
    DialogButtonBox* buttons = new DialogButtonBox(QDialogButtonBox::Close, Qt::Horizontal, dialog);
    QPushButton* copy = buttons->addButton(tr("Copy"), QDialogButtonBox::ActionRole);
    copy->setObjectName( name + QString::fromUtf8("Copy") );
    copy->setToolTip( tr("Copy the whole text to the clipboard.") );
    QObject::connect( copy, &QPushButton::clicked, edit, [edit]() {
        QApplication::clipboard()->setText( edit->toPlainText() );
    } );
    QObject::connect( buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close );
    layout->addWidget(buttons);
    // its nodes are those of the project: closed with it, and before the next load, which may come before the
    // event loop deletes it (a load in the same window, e.g. App.loadProject()): that load makes a new one
    QPointer<QDialog>* pointer = &current;
    QObject::connect( getProject().get(), &Project::projectReset, dialog, [pointer, dialog]() {
        if (pointer->data() == dialog) {
            pointer->clear();
        }
        dialog->close();
    } );
    current = dialog;

    return dialog;
}

void
GuiAppInstance::showReportDialog(QDialog* dialog,
                                 const QString& title,
                                 const QString& text)
{
    dialog->setWindowTitle(title);
    QPlainTextEdit* edit = dialog->findChild<QPlainTextEdit*>();
    assert(edit);
    edit->setPlainText(text);
    // wide enough for a line of a node, and as high as the text, within the main window
    const QFontMetrics metrics( edit->font() );
    const int lineCount = text.count( QLatin1Char('\n') ) + 1;
    const QSize available = _imp->_gui->size();
    dialog->resize( std::min( std::max(available.width() * 2 / 3, 400), metrics.averageCharWidth() * 120 ),
                    std::min( std::max(available.height() * 2 / 3, 300), metrics.lineSpacing() * (lineCount + 4) + 80 ) );
    dialog->show();
    if ( !GuiApplicationManager::isGuiTestNoFocus() ) {
        dialog->raise();
        dialog->activateWindow();
    }
}

namespace {
QString
nodeUpgradeReportText(const std::list<NodeUpgradeResult>& reports)
{
    QStringList lines;
    for (const NodeUpgradeResult& report : reports) {
        lines.push_back( describeNodeUpgrade(report) );
    }
    if ( lines.empty() ) {
        lines.push_back( GuiAppInstance::tr("No node has a newer version of its plug-in or PyPlug installed.") );
    }

    return lines.join( QLatin1Char('\n') );
}

// The title of the report of an upgrade of nodes, which the tests read in the Qt messages
QString
nodeUpgradeReportTitle()
{
    return GuiAppInstance::tr("Upgrade to Latest Version");
}
} // anonymous namespace

void
GuiAppInstance::printNodeUpgradeReport(const QString& text)
{
    const QString title = nodeUpgradeReportTitle();
    appendPlainTextToScriptEditor( ( title + QLatin1Char('\n') + text ).toStdString() );
    if ( appPTR->isTestMode() ) {
        qInfo().noquote() << title + QLatin1Char('\n') + text;
    }
}

void
GuiAppInstance::upgradeNodes(const NodesList& nodes,
                             NodeGraph* graph)
{
    if ( !_imp->_gui || !graph || nodes.empty() ) {
        return;
    }
    std::unique_ptr<NodeUpgradeUndo> undo = std::make_unique<NodeUpgradeUndo>();
    std::list<NodeUpgradeResult> reports;
    for (const NodePtr& node : nodes) {
        // (a node of the selection may be inside another one that an upgrade replaced)
        if ( !node->isActivated() ) {
            continue;
        }
        const NodeUpgradeResult report = upgradeNodeToLatestMajor( node, undo.get() );
        // the report names the nodes that have a newer version, upgraded or not (why not), not the others
        if (report.newMajor > report.oldMajor) {
            reports.push_back(report);
        }
    }
    if ( !undo->empty() ) {
        graph->pushUndoCommand( new UpgradeNodesCommand( graph, std::move(undo) ) );
    }
    const QString text = nodeUpgradeReportText(reports);
    printNodeUpgradeReport(text);
    if ( appPTR->isDialogsDisabled() && !appPTR->isTestMode() ) {
        Dialogs::printDismissedDialog( nodeUpgradeReportTitle().toStdString(), text.toStdString() );

        return;
    }
    showReportDialog(reportDialog( _imp->upgradeReport, QString::fromUtf8("upgradeReport") ), nodeUpgradeReportTitle(), text);
}

void
GuiAppInstance::upgradeAllNodesFromLoadReport()
{
    QDialog* dialog = _imp->loadReport.data();
    if ( !_imp->_gui || !dialog ) {
        return;
    }
    NodeGraph* graph = _imp->_gui->getNodeGraph();
    std::unique_ptr<NodeUpgradeUndo> undo = std::make_unique<NodeUpgradeUndo>();
    const std::list<NodeUpgradeResult> reports = upgradeNodesToLatestMajors( getProject(), undo.get() );
    if ( graph && !undo->empty() ) {
        graph->pushUndoCommand( new UpgradeNodesCommand( graph, std::move(undo) ) );
    }
    const QString text = nodeUpgradeReportText(reports);
    printNodeUpgradeReport(text);
    // the dialog keeps the report of the load, under that of the upgrades
    QPlainTextEdit* edit = dialog->findChild<QPlainTextEdit*>();
    assert(edit);
    edit->setPlainText( nodeUpgradeReportTitle() + QLatin1Char('\n') + text + QString::fromUtf8("\n\n") +
                        tr("When the project was opened:") + QLatin1Char('\n') + edit->toPlainText() );
    if ( QPushButton * upgrade = dialog->findChild<QPushButton * >( QString::fromUtf8("loadReportUpgradeAll") ) ) {
        // (an undo gives the old nodes back: their right-click menu upgrades them again)
        upgrade->setEnabled(false);
    }
}

///Close the current project but keep the window
bool
GuiAppInstance::resetProject()
{
    return _imp->_gui->abortProject(false, true, true);
}

///Reset + close window, quit if last window
bool
GuiAppInstance::closeProject()
{
    return _imp->_gui->abortProject(true, true, true);
}

///Opens a new window
AppInstancePtr
GuiAppInstance::newProject()
{
    return _imp->_gui->createNewProject();
}

void
GuiAppInstance::handleFileOpenEvent(const std::string &filename)
{
    // the file as given: Project::isProjectFile() may read it (a .py file)
    if ( Project::isProjectFile( QString::fromUtf8( filename.c_str() ) ) ) {
        AppInstancePtr app = getGui()->openProject(filename);
        if (!app) {
            Dialogs::errorDialog(tr("Project").toStdString(), tr("Failed to open project").toStdString() + ' ' + filename);
        }
    } else {
        appPTR->handleImageFileOpenRequest(filename);
    }
}

void*
GuiAppInstance::getOfxHostOSHandle() const
{
    if (!_imp->_gui) {
        return (void*)0;
    }
    WId ret = _imp->_gui->winId();

    return (void*)ret;
}

void
GuiAppInstance::updateLastPaintStrokeData(int newAge,
                                          const std::list<std::pair<Point, double> >& points,
                                          const RectD& lastPointsBbox,
                                          int strokeIndex)
{
    {
        QMutexLocker k(&_imp->rotoDataMutex);
        _imp->rotoData.lastStrokePoints = points;
        _imp->rotoData.lastStrokeMovementBbox = lastPointsBbox;
        _imp->rotoData.lastStrokeIndex = newAge;
        _imp->rotoData.distToNextIn = _imp->rotoData.distToNextOut;
        _imp->rotoData.multiStrokeIndex = strokeIndex;
    }
}

void
GuiAppInstance::getLastPaintStrokePoints(std::list<std::list<std::pair<Point, double> > >* strokes,
                                         int* strokeIndex) const
{
    QMutexLocker k(&_imp->rotoDataMutex);

    strokes->push_back(_imp->rotoData.lastStrokePoints);
    *strokeIndex = _imp->rotoData.multiStrokeIndex;
}

int
GuiAppInstance::getStrokeLastIndex() const
{
    QMutexLocker k(&_imp->rotoDataMutex);

    return _imp->rotoData.lastStrokeIndex;
}

void
GuiAppInstance::getStrokeAndMultiStrokeIndex(RotoStrokeItemPtr* stroke,
                                             int* strokeIndex) const
{
    QMutexLocker k(&_imp->rotoDataMutex);

    *stroke = _imp->rotoData.stroke;
    *strokeIndex = _imp->rotoData.multiStrokeIndex;
}

void
GuiAppInstance::getRenderStrokeData(RectD* lastStrokeMovementBbox,
                                    std::list<std::pair<Point, double> >* lastStrokeMovementPoints,
                                    double *distNextIn,
                                    ImagePtr* strokeImage) const
{
    QMutexLocker k(&_imp->rotoDataMutex);

    *lastStrokeMovementBbox = _imp->rotoData.lastStrokeMovementBbox;
    *lastStrokeMovementPoints = _imp->rotoData.lastStrokePoints;
    *distNextIn = _imp->rotoData.distToNextIn;
    *strokeImage = _imp->rotoData.strokeImage;
}

void
GuiAppInstance::updateStrokeImage(const ImagePtr& image,
                                  double distNextOut,
                                  bool setDistNextOut)
{
    QMutexLocker k(&_imp->rotoDataMutex);

    _imp->rotoData.strokeImage = image;
    if (setDistNextOut) {
        _imp->rotoData.distToNextOut = distNextOut;
    }
}

RectD
GuiAppInstance::getLastPaintStrokeBbox() const
{
    QMutexLocker k(&_imp->rotoDataMutex);

    return _imp->rotoData.lastStrokeMovementBbox;
}

RectD
GuiAppInstance::getPaintStrokeWholeBbox() const
{
    QMutexLocker k(&_imp->rotoDataMutex);

    if (!_imp->rotoData.stroke) {
        return RectD();
    }

    return _imp->rotoData.stroke->getWholeStrokeRoDWhilePainting();
}

void
GuiAppInstance::removeAllKeyframesIndicators()
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    bool wasEmpty = _imp->timelineKeyframes.empty();
    _imp->timelineKeyframes.clear();
    if (!wasEmpty) {
        Q_EMIT keyframeIndicatorsChanged();
    }
}

void
GuiAppInstance::addKeyframeIndicator(SequenceTime time)
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    _imp->timelineKeyframes.push_back(time);
    Q_EMIT keyframeIndicatorsChanged();
}

void
GuiAppInstance::addMultipleKeyframeIndicatorsAdded(const std::list<SequenceTime> & keys,
                                                   bool emitSignal)
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    _imp->timelineKeyframes.insert( _imp->timelineKeyframes.begin(), keys.begin(), keys.end() );
    if (!keys.empty() && emitSignal) {
        Q_EMIT keyframeIndicatorsChanged();
    }
}

void
GuiAppInstance::removeKeyFrameIndicator(SequenceTime time)
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    std::list<SequenceTime>::iterator it = std::find(_imp->timelineKeyframes.begin(), _imp->timelineKeyframes.end(), time);
    if ( it != _imp->timelineKeyframes.end() ) {
        _imp->timelineKeyframes.erase(it);
        Q_EMIT keyframeIndicatorsChanged();
    }
}

void
GuiAppInstance::removeMultipleKeyframeIndicator(const std::list<SequenceTime> & keys,
                                                bool emitSignal)
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    for (std::list<SequenceTime>::const_iterator it = keys.begin(); it != keys.end(); ++it) {
        std::list<SequenceTime>::iterator it2 = std::find(_imp->timelineKeyframes.begin(), _imp->timelineKeyframes.end(), *it);
        if ( it2 != _imp->timelineKeyframes.end() ) {
            _imp->timelineKeyframes.erase(it2);
        }
    }
    if (!keys.empty() && emitSignal) {
        Q_EMIT keyframeIndicatorsChanged();
    }
}

void
GuiAppInstance::removeAllUserKeyframesIndicators()
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    bool wasEmpty = _imp->timelineUserKeys.empty();
    _imp->timelineUserKeys.clear();
    if (!wasEmpty) {
        Q_EMIT keyframeIndicatorsChanged();
    }
}

void
GuiAppInstance::addUserKeyframeIndicator(SequenceTime time)
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    _imp->timelineUserKeys.push_back(time);
    Q_EMIT keyframeIndicatorsChanged();
}

void
GuiAppInstance::addUserMultipleKeyframeIndicatorsAdded(const std::list<SequenceTime> & keys,
                                                       bool emitSignal)
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    _imp->timelineUserKeys.insert( _imp->timelineUserKeys.begin(), keys.begin(), keys.end() );
    if (!keys.empty() && emitSignal) {
        Q_EMIT keyframeIndicatorsChanged();
    }
}

void
GuiAppInstance::removeUserKeyFrameIndicator(SequenceTime time)
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    std::list<SequenceTime>::iterator it = std::find(_imp->timelineUserKeys.begin(), _imp->timelineUserKeys.end(), time);
    if ( it != _imp->timelineUserKeys.end() ) {
        _imp->timelineUserKeys.erase(it);
        Q_EMIT keyframeIndicatorsChanged();
    }
}

void
GuiAppInstance::removeUserMultipleKeyframeIndicator(const std::list<SequenceTime> & keys,
                                                    bool emitSignal)
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    for (std::list<SequenceTime>::const_iterator it = keys.begin(); it != keys.end(); ++it) {
        std::list<SequenceTime>::iterator it2 = std::find(_imp->timelineUserKeys.begin(), _imp->timelineUserKeys.end(), *it);
        if ( it2 != _imp->timelineUserKeys.end() ) {
            _imp->timelineUserKeys.erase(it2);
        }
    }
    if (!keys.empty() && emitSignal) {
        Q_EMIT keyframeIndicatorsChanged();
    }
}

void
GuiAppInstance::getUserKeyframes(std::list<SequenceTime>* keys) const
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    *keys = _imp->timelineUserKeys;
}

void
GuiAppInstance::addNodesKeyframesToTimeline(const std::list<Node*> & nodes)
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    std::list<Node*>::const_iterator next = nodes.begin();
    if ( next != nodes.end() ) {
        ++next;
    }
    for (std::list<Node * >::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        (*it)->showKeyframesOnTimeline( next == nodes.end() );

        // increment for next iteration
        if ( next != nodes.end() ) {
            ++next;
        }
    } // for()
}

void
GuiAppInstance::addNodeKeyframesToTimeline(Node* node)
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    node->showKeyframesOnTimeline(true);
}

void
GuiAppInstance::removeNodesKeyframesFromTimeline(const std::list<Node*> & nodes)
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    std::list<Node*>::const_iterator next = nodes.begin();
    if ( next != nodes.end() ) {
        ++next;
    }
    for (std::list<Node * >::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        (*it)->hideKeyframesFromTimeline( next == nodes.end() );

        // increment for next iteration
        if ( next != nodes.end() ) {
            ++next;
        }
    } // for(it)
}

void
GuiAppInstance::removeNodeKeyframesFromTimeline(Node* node)
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    node->hideKeyframesFromTimeline(true);
}

void
GuiAppInstance::getKeyframes(std::list<SequenceTime>* keys) const
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    *keys = _imp->timelineKeyframes;
}

void
GuiAppInstance::goToPreviousKeyframe()
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    _imp->timelineKeyframes.sort();
    TimeLinePtr timeline = getProject()->getTimeLine();
    SequenceTime currentFrame = timeline->currentFrame();
    std::list<SequenceTime>::iterator lowerBound = std::lower_bound(_imp->timelineKeyframes.begin(), _imp->timelineKeyframes.end(), currentFrame);
    if ( lowerBound != _imp->timelineKeyframes.begin() ) {
        --lowerBound;
        timeline->seekFrame(*lowerBound, true, NULL, eTimelineChangeReasonPlaybackSeek);
    }
}

void
GuiAppInstance::goToNextKeyframe()
{
    ///runs only in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    _imp->timelineKeyframes.sort();
    TimeLinePtr timeline = getProject()->getTimeLine();
    SequenceTime currentFrame = timeline->currentFrame();
    std::list<SequenceTime>::iterator upperBound = std::upper_bound(_imp->timelineKeyframes.begin(), _imp->timelineKeyframes.end(), currentFrame);
    if ( upperBound != _imp->timelineKeyframes.end() ) {
        timeline->seekFrame(*upperBound, true, NULL, eTimelineChangeReasonPlaybackSeek);
    }
}

void
GuiAppInstance::setKnobDnDData(QDrag* drag,
                               const KnobIPtr& knob,
                               int dimension)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->knobDnd.source = knob;
    _imp->knobDnd.sourceDimension = dimension;
    _imp->knobDnd.drag = drag;
}

void
GuiAppInstance::getKnobDnDData(QDrag** drag,
                               KnobIPtr* knob,
                               int* dimension) const
{
    assert( QThread::currentThread() == qApp->thread() );
    *knob = _imp->knobDnd.source.lock();
    *dimension = _imp->knobDnd.sourceDimension;
    *drag = _imp->knobDnd.drag;
}

bool
GuiAppInstance::checkAllReadersModificationDate(bool errorAndWarn)
{
    NodesList allNodes;
    SequenceTime time = getProject()->getCurrentTime();

    getProject()->getNodes_recursive(allNodes, true);
    bool changed =  false;
    for (NodesList::iterator it = allNodes.begin(); it != allNodes.end(); ++it) {
        if ( (*it)->getEffectInstance()->isReader() ) {
            KnobIPtr fileKnobI = (*it)->getKnobByName(kOfxImageEffectFileParamName);
            if (!fileKnobI) {
                continue;
            }
            KnobGuiIPtr knobUi_i = fileKnobI->getKnobGuiPointer();
            KnobGuiFile* isFileKnob = dynamic_cast<KnobGuiFile*>( knobUi_i.get() );

            if (!isFileKnob) {
                continue;
            }
            changed |= isFileKnob->checkFileModificationAndWarn(time, errorAndWarn);
        }
    }

    return changed;
}

void
GuiAppInstance::reloadScriptEditorFonts()
{
    _imp->_gui->getScriptEditor()->reloadFont();
}

namespace {
// An undo group of the Python API (App.beginUndoGroup()) on the undo stack of the node graph. The command
// is pushed after the edits were made: its first redo() does nothing (see PythonUndoGroupCommand::redo()).
class UndoGroupQtCommand
    : public QUndoCommand
{
    UndoCommandPtr _command;

public:

    UndoGroupQtCommand(const UndoCommandPtr& command)
        : QUndoCommand()
        , _command(command)
    {
        setText( QString::fromUtf8( command->getText().c_str() ) );
    }

    // the first redo does nothing: every undo and redo sets the parameters again
    virtual void redo() OVERRIDE FINAL
    {
        const UndoCommandRunning_RAII running;

        _command->redo();
    }

    virtual void undo() OVERRIDE FINAL
    {
        const UndoCommandRunning_RAII running;

        _command->undo();
    }
};
} // anonymous namespace

void
GuiAppInstance::pushUndoGroupCommand(const UndoCommandPtr& command)
{
    // A group that a callback made during the undo or the redo of a command is part of its effect, which makes it
    // again each time: its edits are made, and it adds no step (its first redo does nothing)
    if ( UndoCommandRunning_RAII::isRunning() ) {
        return;
    }
    // During a step that a node graph of this project pushes (a connection in a Group's graph, say), the group that a
    // callback made goes into that step, on that graph's stack (NodeGraph::UndoStep_RAII, #3172). During an edit of a
    // panel, of the Curve Editor or of the Dope Sheet, it is a step of its own on the node graph's stack, as App.undo()
    // documents: there it is undone in order with the node creations, deletions and connections that it can make.
    NodeGraph* graph = NodeGraph::getGraphPushingUndoCommand();

    if ( !graph || !_imp->_gui || (graph->getGui() != _imp->_gui) ) {
        graph = _imp->_gui ? _imp->_gui->getNodeGraph() : 0;
    }

    if (graph) {
        graph->pushUndoCommand( new UndoGroupQtCommand(command) );
    }
}

QUndoStack*
GuiAppInstance::getActiveUndoStack() const
{
    // The node graph's stack (node creation, deletion, connections, and the undo groups of the Python
    // API), not the active one (the last focused panel), which depends on the focus: a PyPlug button in a
    // panel would make App.undo() undo the panel's last change.
    NodeGraph* graph = _imp->_gui ? _imp->_gui->getNodeGraph() : 0;

    return graph ? graph->getUndoStack() : 0;
}

void
GuiAppInstance::undo()
{
    QUndoStack* stack = getActiveUndoStack();

    if (stack) {
        stack->undo();
    }
}

void
GuiAppInstance::redo()
{
    QUndoStack* stack = getActiveUndoStack();

    if (stack) {
        stack->redo();
    }
}

bool
GuiAppInstance::canUndo() const
{
    QUndoStack* stack = getActiveUndoStack();

    return stack && stack->canUndo();
}

bool
GuiAppInstance::canRedo() const
{
    QUndoStack* stack = getActiveUndoStack();

    return stack && stack->canRedo();
}

std::list<std::string>
GuiAppInstance::getUndoHistory() const
{
    std::list<std::string> ret;
    QUndoStack* stack = getActiveUndoStack();

    if (stack) {
        for (int i = 0; i < stack->count(); ++i) {
            ret.push_back( stack->text(i).toStdString() );
        }
    }

    return ret;
}

int
GuiAppInstance::getUndoIndex() const
{
    QUndoStack* stack = getActiveUndoStack();

    return stack ? stack->index() : 0;
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_GuiAppInstance.cpp"
