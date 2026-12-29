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

#include "PyAppInstance.h"

#include <cassert>
#include <stdexcept>
#include <sstream> // stringstream

#include <climits>
#include <optional>

#include <QCoreApplication>
#include <QDebug>
#include <QThread>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Project.h"
#include "Engine/RenderScale.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeUpgrade.h"
#include "Engine/EffectInstance.h"
#include "Engine/Settings.h"

#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER
NATRON_PYTHON_NAMESPACE_ENTER

App::App(const AppInstancePtr& instance)
    : Group()
    , _instance(instance)
{
    if ( instance->getProject() ) {
        init( instance->getProject() );
    }
}

int
App::getAppID() const
{
    return getInternalApp()->getAppID();
}

AppInstancePtr
App::getInternalApp() const
{
    return _instance.lock();
}

NodeCollectionPtr
App::getCollectionFromGroup(Group* group) const
{
    NodeCollectionPtr collection;

    if (group) {
        App* isApp = dynamic_cast<App*>(group);
        Effect* isEffect = dynamic_cast<Effect*>(group);
        if (isApp) {
            collection = std::dynamic_pointer_cast<NodeCollection>( isApp->getInternalApp()->getProject() );
        } else if (isEffect) {
            NodePtr node = isEffect->getInternalNode();
            // no node can be created in a deleted group: RuntimeError, as for every use of a deleted node
            if ( raiseIfNodeDeleted(node.get(), true) ) {
                return NodeCollectionPtr();
            }
            NodeGroupPtr isGrp = std::dynamic_pointer_cast<NodeGroup>( node->getEffectInstance()->shared_from_this() );
            if (!isGrp) {
                qDebug() << "The group passed to createNode() is not a group, defaulting to the project root.";
            } else {
                collection = std::dynamic_pointer_cast<NodeCollection>(isGrp);
                assert(collection);
            }
        }
    }

    if (!collection) {
        collection = std::dynamic_pointer_cast<NodeCollection>( getInternalApp()->getProject() );
    }

    return collection;
}

static void makeCreateNodeArgs(const AppInstancePtr& app,
                               const QString& pluginID,
                               int majorVersion,
                               const NodeCollectionPtr& collection,
                               const NodeCreationPropertyMap& props,
                               CreateNodeArgs* args)
{

    args->setProperty<std::string>(kCreateNodeArgsPropPluginID, pluginID.toStdString());
    args->setProperty<NodeCollectionPtr>(kCreateNodeArgsPropGroupContainer, collection);
    args->setProperty<int>(kCreateNodeArgsPropPluginVersion, majorVersion, 0);

    args->setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args->setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    args->setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args->setProperty<bool>(kCreateNodeArgsPropSilent, true);
    args->setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true); // also load deprecated plugins

    bool skipNoNodeGuiProp = false;
    for (NodeCreationPropertyMap::const_iterator it = props.begin(); it!=props.end(); ++it) {
        IntNodeCreationProperty* isInt = dynamic_cast<IntNodeCreationProperty*>(it->second);
        BoolNodeCreationProperty* isBool = dynamic_cast<BoolNodeCreationProperty*>(it->second);
        FloatNodeCreationProperty* isDouble = dynamic_cast<FloatNodeCreationProperty*>(it->second);
        StringNodeCreationProperty* isString = dynamic_cast<StringNodeCreationProperty*>(it->second);

        bool fail = true;
        if (it->first.startsWith(QString::fromUtf8(kCreateNodeArgsPropParamValue))) {
            fail = false;
        }
        std::string prop = it->first.toStdString();
        try {
            if (isInt) {
                args->setPropertyN<int>(prop, isInt->getValues(), fail);
            } else if (isBool) {
                if (prop == kCreateNodeArgsPropOutOfProject) {
                    args->setProperty(kCreateNodeArgsPropNoNodeGUI, true);
                    skipNoNodeGuiProp = true;
                } else if (skipNoNodeGuiProp && prop == kCreateNodeArgsPropNoNodeGUI) {
                    continue;
                }
                args->setPropertyN<bool>(prop, isBool->getValues(), fail);
            } else if (isDouble) {
                args->setPropertyN<double>(prop, isDouble->getValues(), fail);
            } else if (isString) {
                args->setPropertyN<std::string>(prop, isString->getValues(), fail);
            }
        } catch (const std::exception& e) {
            std::stringstream ss;
            ss << ("Error while setting property ");
            ss << it->first.toStdString();
            ss << ": " << e.what();
            app->appendPlainTextToScriptEditor(ss.str());
        }
    }


}


Effect*
App::createNode(const QString& pluginID,
                int majorVersion,
                Group* group,
                const NodeCreationPropertyMap& props) const
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("App.createNode()") ) {
        return NULL;
    }
    NodeCollectionPtr collection = getCollectionFromGroup(group);

    if (!collection) {
        return NULL; // RuntimeError: the group was deleted
    }
    CreateNodeArgs args;
    makeCreateNodeArgs(getInternalApp(), pluginID, majorVersion, collection, props, &args);

    NodePtr node = getInternalApp()->createNode(args);
    if (node) {
        // undoable in an undo group (App.beginUndoGroup())
        getInternalApp()->recordNodeCreatedForUndoGroup(node);
        return new Effect(node);
    } else {
        return NULL;
    }
}

// App.createReader() and App.createWriter() refuse a file name that uses [Project] before the project is saved, as
// FileParam.setValue() does (#1539): ValueError, and no node is created.
static bool
checkProjectPathIsSet(const AppInstancePtr& app,
                      const QString& filename)
{
    const std::string path = filename.toStdString();

    if ( app->isCreatingPythonGroup() || app->getProject()->isLoadingProject() || !app->getProject()->usesUnsetProjectPath(path) ) {
        return true;
    }
    PyErr_SetString( PyExc_ValueError, Project::unsetProjectPathMessage(path).toStdString().c_str() );

    return false;
}

Effect*
App::createReader(const QString& filename,
                  Group* group,
                  const NodeCreationPropertyMap& props) const
{
    if ( raiseIfNotMainThread("App.createReader()") ) {
        return NULL;
    }
    if ( !checkProjectPathIsSet(getInternalApp(), filename) ) {
        return NULL;
    }
    NodeCollectionPtr collection = getCollectionFromGroup(group);

    if (!collection) {
        return NULL; // RuntimeError: the group was deleted
    }

    CreateNodeArgs args;
    makeCreateNodeArgs(getInternalApp(),  QString::fromUtf8(PLUGINID_NATRON_READ), -1, collection, props, &args);

    NodePtr node = getInternalApp()->createReader(filename.toStdString(), args);
    if (node) {
        // undoable in an undo group (App.beginUndoGroup())
        getInternalApp()->recordNodeCreatedForUndoGroup(node);
        return new Effect(node);
    } else {
        return NULL;
    }
}

Effect*
App::createWriter(const QString& filename,
                  Group* group,
                  const NodeCreationPropertyMap& props) const
{
    if ( raiseIfNotMainThread("App.createWriter()") ) {
        return NULL;
    }
    if ( !checkProjectPathIsSet(getInternalApp(), filename) ) {
        return NULL;
    }
    NodeCollectionPtr collection = getCollectionFromGroup(group);

    if (!collection) {
        return NULL; // RuntimeError: the group was deleted
    }
    CreateNodeArgs args;
    makeCreateNodeArgs(getInternalApp(), QString::fromUtf8(PLUGINID_NATRON_WRITE), -1, collection, props, &args);
    NodePtr node = getInternalApp()->createWriter(filename.toStdString(), args);
    if (node) {
        // undoable in an undo group (App.beginUndoGroup())
        getInternalApp()->recordNodeCreatedForUndoGroup(node);
        return new Effect(node);
    } else {
        return NULL;
    }
}

std::list<NodeUpgradeReport>
App::upgradeAllNodes(Group* group)
{
    std::list<NodeUpgradeReport> reports;
    // it replaces nodes in the graph, which the renders read
    if ( raiseIfNotMainThread("App.upgradeAllNodes()") ) {
        return reports;
    }
    // the upgrades destroy nodes, which an undo group would have to bring back
    if (getInternalApp()->getUndoGroupDepth() > 0) {
        PyErr_SetString(PyExc_RuntimeError, "App.upgradeAllNodes(): an undo group is open, and the upgrades can't be undone");

        return reports;
    }
    const NodeCollectionPtr collection = group ? getCollectionFromGroup(group) : getCollectionFromGroup(this);
    if (!collection) {
        return reports;
    }
    for (const NodeUpgradeResult& result : upgradeNodesToLatestMajors(collection)) {
        reports.push_back( NodeUpgradeReport(result) );
    }

    return reports;
}

int
App::timelineGetTime() const
{
    return getInternalApp()->getTimeLine()->currentFrame();
}

void
App::timelineSetTime(int frame)
{
    getInternalApp()->getTimeLine()->seekFrame(frame, false, NULL, eTimelineChangeReasonOtherSeek);
}

int
App::timelineGetLeftBound() const
{
    double left, right;

    getInternalApp()->getFrameRange(&left, &right);

    return left;
}

int
App::timelineGetRightBound() const
{
    double left, right;

    getInternalApp()->getFrameRange(&left, &right);

    return right;
}

AppSettings::AppSettings(const SettingsPtr& settings)
    : _settings(settings)
{
}

Param*
AppSettings::getParam(const QString& scriptName) const
{
    KnobIPtr knob = _settings->getKnobByName( scriptName.toStdString() );

    if (!knob) {
        return 0;
    }

    return Effect::createParamWrapperForKnob(knob);
}

std::list<Param*>
AppSettings::getParams() const
{
    std::list<Param*> ret;
    // a copy made under the mutex of the settings, as in Effect::getParams()
    const KnobsVec knobs = _settings->getKnobs_mt_safe();

    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        Param* p = Effect::createParamWrapperForKnob(*it);
        if (p) {
            ret.push_back(p);
        }
    }

    return ret;
}

void
AppSettings::saveSettings()
{
    _settings->saveAllSettings();
}

void
AppSettings::restoreDefaultSettings()
{
    _settings->removeSettingsFile();
    _settings->restoreDefault();
}

// Effect.destroyLater() was called on node from another thread: the main thread deletes it soon, and no render of it
// starts until then
static bool
raiseIfDestroyPending(const NodePtr& node)
{
    if ( !node->isDestroyPending() ) {
        return false;
    }
    PyErr_Format( PyExc_RuntimeError, "Node %s is being destroyed: it cannot render anything",
                  node->getFullyQualifiedName().c_str() );

    return true;
}

// The render scale of App.render(): one of the scales of the viewer's proxy mode, else ValueError is raised
static std::optional<unsigned int>
mipmapLevelOrRaise(double renderScale)
{
    const std::optional<RenderScale> scale = RenderScale::fromProxyScale(renderScale);
    if (!scale) {
        // (PyErr_Format() has no %g)
        std::ostringstream message;
        message << "Invalid render scale " << renderScale << ": it must be " << RenderScale::proxyScalesText();
        PyErr_SetString( PyExc_ValueError, message.str().c_str() );

        return std::nullopt;
    }

    return scale->toMipmapLevel();
}

void
App::render(Effect* writeNode,
            int firstFrame,
            int lastFrame,
            int frameStep,
            double renderScale)
{
    // one task of render(tasks), whose checks it gets: a node that is not an output node renders nothing
    renderInternal( false, std::list<Effect*>(1, writeNode), std::list<int>(1, firstFrame), std::list<int>(1, lastFrame),
                    std::list<int>(1, frameStep), std::list<double>(1, renderScale) );
}

void
App::render(const std::list<Effect*>& effects,
            const std::list<int>& firstFrames,
            const std::list<int>& lastFrames,
            const std::list<int>& frameSteps,
            const std::list<double>& renderScales)
{
    renderInternal(false, effects, firstFrames, lastFrames, frameSteps, renderScales);
}

void
App::renderInternal(bool forceBlocking,
                    const std::list<Effect*>& effects,
                    const std::list<int>& firstFrames,
                    const std::list<int>& lastFrames,
                    const std::list<int>& frameSteps,
                    const std::list<double>& renderScales)
{
    std::list<AppInstance::RenderWork> l;

    assert( effects.size() == firstFrames.size() && effects.size() == lastFrames.size() && frameSteps.size() == effects.size() &&
            renderScales.size() == effects.size() );
    std::list<Effect*>::const_iterator itE = effects.begin();
    std::list<int>::const_iterator itF = firstFrames.begin();
    std::list<int>::const_iterator itL = lastFrames.begin();
    std::list<int>::const_iterator itS = frameSteps.begin();
    std::list<double>::const_iterator itR = renderScales.begin();
    for (; itE != effects.end(); ++itE, ++itF, ++itL, ++itS, ++itR) {
        if (!*itE) {
            std::cerr << tr("Invalid write node").toStdString() << std::endl;

            return;
        }
        AppInstance::RenderWork w;
        NodePtr node =  (*itE)->getInternalNode();
        // a destroyed or deleted node can't be rendered, nor one that Effect.destroyLater() is about to delete
        if ( raiseIfNodeDeleted(node.get(), true) || raiseIfDestroyPending(node) ) {
            return;
        }
        // a writer or a DiskCache node: another output node (a Viewer, the Output node of a group) renders nothing
        w.writer = dynamic_cast<OutputEffectInstance*>( node->getEffectInstance().get() );
        if ( !w.writer || !w.writer->isDiskRenderNode() ) {
            std::cerr << tr("Invalid write node").toStdString() << std::endl;

            return;
        }

        // no render starts if a scale is invalid
        const std::optional<unsigned int> mipmapLevel = mipmapLevelOrRaise(*itR);
        if (!mipmapLevel) {
            return;
        }

        w.firstFrame = (*itF);
        w.lastFrame = (*itL);
        w.frameStep = (*itS);
        w.useRenderStats = false;
        w.mipMapLevel = *mipmapLevel;

        l.push_back(w);
    }

    PythonGILUnlocker pgl;

    getInternalApp()->startWritersRendering(forceBlocking, l);
}

Param*
App::getProjectParam(const QString& name) const
{
    KnobIPtr knob =  getInternalApp()->getProject()->getKnobByName( name.toStdString() );

    if (!knob) {
        return 0;
    }

    return Effect::createParamWrapperForKnob(knob);
}

void
App::writeToScriptEditor(const QString& message)
{
    // as written, as the output of print() (appendPlainTextToScriptEditor()): never taken for HTML
    getInternalApp()->appendPlainTextToScriptEditor( message.toStdString() );
}

void
App::addFormat(const QString& formatSpec)
{
    std::string error;

    // an invalid spec adds no format: say why, as a script can't tell otherwise (addFormat returns nothing)
    if ( !getInternalApp()->getProject()->addFormat(formatSpec.toStdString(), &error) ) {
        getInternalApp()->appendPlainTextToScriptEditor("app.addFormat(): " + error);
    }
}

// filename with its project variables, such as [Project], expanded: all the save functions do it
std::string
App::expandedFileName(const QString& filename) const
{
    std::string outFile = filename.toStdString();
    std::map<std::string, std::string> env;

    getInternalApp()->getProject()->getEnvironmentVariables(env);
    Project::expandVariable(env, outFile);

    return outFile;
}

bool
App::saveProjectCopy(const QString& filename,
                     ProjectFileFormatEnum format)
{
    return getInternalApp()->saveTemp(expandedFileName(filename), format);
}

bool
App::saveTempProject(const QString& filename,
                     ProjectFileFormatEnum format)
{
    return saveProjectCopy(filename, format);
}

bool
App::saveProject(const QString& filename,
                 ProjectFileFormatEnum format)
{
    return getInternalApp()->save(expandedFileName(filename), format);
}

bool
App::saveProjectAs(const QString& filename,
                   ProjectFileFormatEnum format)
{
    return getInternalApp()->saveAs(expandedFileName(filename), format);
}

bool
App::saveProjectAsPython(const QString& filename)
{
    return saveProjectCopy(filename, eProjectFileFormatPython);
}

ProjectFileFormatEnum
App::getProjectFormat() const
{
    return getInternalApp()->getProject()->getFileFormat();
}

void
App::setProjectFormat(ProjectFileFormatEnum format)
{
    getInternalApp()->getProject()->setFileFormat(format);
}

bool
App::projectFileHasGuiData() const
{
    return getInternalApp()->getProject()->fileHasGuiData();
}

bool
App::projectLoadedWithErrors() const
{
    return getInternalApp()->getProject()->fileLoadedWithErrors();
}

long long
App::getProjectCreationTime() const
{
    return getInternalApp()->getProject()->getProjectCreationTime();
}

void
App::setProjectCreationTime(long long msecsSinceEpoch,
                            unsigned int cacheIDTag)
{
    // the renders read the hashes (#2515)
    if ( raiseIfNotMainThread("App.setProjectCreationTime()") ) {
        return;
    }
    getInternalApp()->getProject()->setProjectCreationTime(msecsSinceEpoch, cacheIDTag);
}

void
App::setProjectSettingsDigest(unsigned long long settingsDigest)
{
    // the renders read the hashes (#2515)
    if ( raiseIfNotMainThread("App.setProjectSettingsDigest()") ) {
        return;
    }
    getInternalApp()->getProject()->setCacheKeysSettingsDigest( static_cast<U64>(settingsDigest) );
}

// The project, undo/redo and wait functions work with the GUI, on the main thread, and the project functions free
// the nodes that other threads may be rendering: raises RuntimeError otherwise (e.g. from a render callback, #2495).
static bool
checkMainThread(const char* function)
{
    return !raiseIfNotMainThread(function);
}

App*
App::loadProject(const QString& filename)
{
    if ( !checkMainThread("App.loadProject()") ) {
        return 0;
    }
    AppInstancePtr app  = getInternalApp()->loadProject( filename.toStdString() );

    if (!app) {
        return 0;
    }

    return new App(app);
}

App*
App::loadProject(const QString& filename,
                 MissingPluginsActionEnum missingPlugins)
{
    if ( !checkMainThread("App.loadProject()") ) {
        return 0;
    }
    AppInstancePtr app  = getInternalApp()->loadProject(filename.toStdString(), missingPlugins);

    if (!app) {
        return 0;
    }

    return new App(app);
}

///Close the current project but keep the window
bool
App::resetProject()
{
    return checkMainThread("App.resetProject()") && getInternalApp()->resetProject();
}

///Reset + close window, quit if last window
bool
App::closeProject()
{
    return checkMainThread("App.closeProject()") && getInternalApp()->closeProject();
}

///Opens a new window
App*
App::newProject()
{
    if ( !checkMainThread("App.newProject()") ) {
        return 0;
    }
    AppInstancePtr app  = getInternalApp()->newProject();

    if (!app) {
        return 0;
    }

    return new App(app);
}

// App.undo() and App.redo(): only on the main thread, outside an undo group (the group would record the state
// of what the undo or redo changes, and its step would undo it)
static bool
checkUndoRedoAllowed(const AppInstancePtr& app,
                     const char* function)
{
    if ( !checkMainThread(function) ) {
        return false;
    }
    if (app->getUndoGroupDepth() > 0) {
        PyErr_Format(PyExc_RuntimeError, "%s cannot be called in an open undo group", function);

        return false;
    }

    return true;
}

void
App::undo()
{
    if ( checkUndoRedoAllowed(getInternalApp(), "App.undo()") ) {
        getInternalApp()->undo();
    }
}

void
App::redo()
{
    if ( checkUndoRedoAllowed(getInternalApp(), "App.redo()") ) {
        getInternalApp()->redo();
    }
}

bool
App::canUndo() const
{
    return checkMainThread("App.canUndo()") && getInternalApp()->canUndo();
}

bool
App::canRedo() const
{
    return checkMainThread("App.canRedo()") && getInternalApp()->canRedo();
}

std::list<QString>
App::getUndoHistory() const
{
    std::list<QString> ret;
    if ( !checkMainThread("App.getUndoHistory()") ) {
        return ret;
    }
    const std::list<std::string> history = getInternalApp()->getUndoHistory();

    for (std::list<std::string>::const_iterator it = history.begin(); it != history.end(); ++it) {
        ret.push_back( QString::fromUtf8( it->c_str() ) );
    }

    return ret;
}

int
App::getUndoIndex() const
{
    return checkMainThread("App.getUndoIndex()") ? getInternalApp()->getUndoIndex() : 0;
}

void
App::beginUndoGroup(const QString& text)
{
    if ( checkMainThread("App.beginUndoGroup()") ) {
        getInternalApp()->beginUndoGroup( text.toStdString() );
    }
}

void
App::endUndoGroup()
{
    if ( checkMainThread("App.endUndoGroup()") && !getInternalApp()->endUndoGroup() ) {
        PyErr_SetString(PyExc_RuntimeError, "App.endUndoGroup(): no undo group is open");
    }
}

UndoGroup*
App::undoGroup(const QString& text)
{
    return new UndoGroup(getInternalApp(), text);
}

UndoGroup::UndoGroup(const AppInstancePtr& app,
                     const QString& text)
    : _app(app)
    , _text(text)
    , _open(false)
{
}

UndoGroup::~UndoGroup()
{
    // a context manager entered and never exited (e.g. __enter__() called by hand) ends its group
    end();
}

void
UndoGroup::begin()
{
    AppInstancePtr app = _app.lock();

    if ( app && !_open && checkMainThread("App.undoGroup()") ) {
        _open = app->beginUndoGroup( _text.toStdString() );
    }
}

void
UndoGroup::end()
{
    AppInstancePtr app = _app.lock();

    if (app && _open) {
        _open = false;
        app->endUndoGroup();
    }
}

bool
App::waitForRenders(double timeout)
{
    AppInstancePtr app = getInternalApp();

    if ( !checkMainThread("App.waitForRenders()") ) {
        return false;
    }
    // In the GUI, wait until the events posted by the renders (e.g. viewer textures) are processed:
    // no render for a little while. In background mode, nothing is displayed.
    const int settleMs = app->isBackground() ? 0 : 200;
    // no overflow: a timeout of more than about 24 days is no timeout
    const int timeoutMs = ( (timeout < 0.) || (timeout * 1000. >= (double)INT_MAX) ) ? -1 : (int)(timeout * 1000.);
    bool ok;
    // the renders may need the Python lock (expressions, callbacks)
    Py_BEGIN_ALLOW_THREADS
    ok = app->waitForRenders(timeoutMs, settleMs);
    Py_END_ALLOW_THREADS

    return ok;
}

std::list<QString>
App::getViewNames() const
{
    std::list<QString> ret;
    const std::vector<std::string>& v = getInternalApp()->getProject()->getProjectViewNames();

    for (std::size_t i = 0; i < v.size(); ++i) {
        ret.push_back( QString::fromUtf8( v[i].c_str() ) );
    }

    return ret;
}

void
App::addProjectLayer(const ImageLayer& layer)
{
    getInternalApp()->getProject()->addProjectDefaultLayer( layer.getInternalComps() );
}

NATRON_PYTHON_NAMESPACE_EXIT
NATRON_NAMESPACE_EXIT
