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

#ifndef Engine_AppInstanceWrapper_h
#define Engine_AppInstanceWrapper_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

/**
 * @brief Simple wrap for the AppInstance class that is the API we want to expose to the Python
 * Engine module.
 **/

#include <map>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QCoreApplication>
#include <QString>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/PyNode.h"
#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER;
NATRON_PYTHON_NAMESPACE_ENTER;

class AppSettings
{
public:

    AppSettings(const SettingsPtr& settings);

    Param* getParam(const QString& scriptName) const;
    std::list<Param*> getParams() const;

    void saveSettings();

    void restoreDefaultSettings();

private:

    SettingsPtr _settings;
};


class NodeCreationProperty
{


public:

    NodeCreationProperty()
    {

    }

    virtual ~NodeCreationProperty()
    {

    }

};

// C++ only: the declarations that Shiboken reads (the Python API) must not use it, but spell out the std::map, which
// Shiboken2 5.15.19 with libclang 23 (MSYS2) doesn't resolve otherwise (see App::createNode()).
typedef std::map<QString, NodeCreationProperty*> NodeCreationPropertyMap;

class IntNodeCreationProperty : public NodeCreationProperty
{
    std::vector<int> values;

public:

    IntNodeCreationProperty(int value)
    : NodeCreationProperty()
    , values()
    {
        values.push_back(value);
    }

    IntNodeCreationProperty(const std::vector<int>& values = std::vector<int>())
    : NodeCreationProperty()
    , values(values)
    {

    }

    void setValue(int value, int index = 0)
    {
        if (index < 0) {
            return;
        }
        if (index >= (int)values.size()) {
            values.resize(index + 1);
        }
        values[index] = value;
    }

    const std::vector<int>& getValues() const
    {
        return values;
    }

    virtual ~IntNodeCreationProperty()
    {
    }
};

class BoolNodeCreationProperty : public NodeCreationProperty
{
    std::vector<bool> values;

public:

    BoolNodeCreationProperty(bool value)
    : NodeCreationProperty()
    , values()
    {
        values.push_back(value);
    }

    BoolNodeCreationProperty(const std::vector<bool>& values = std::vector<bool>())
    : NodeCreationProperty()
    , values(values)
    {

    }

    void setValue(bool value, int index = 0)
    {
        if (index < 0) {
            return;
        }
        if (index >= (int)values.size()) {
            values.resize(index + 1);
        }
        values[index] = value;
    }

    const std::vector<bool>& getValues() const
    {
        return values;
    }


    virtual ~BoolNodeCreationProperty()
    {
    }
};

class FloatNodeCreationProperty : public NodeCreationProperty
{
    std::vector<double> values;

public:

    FloatNodeCreationProperty(double value)
    : NodeCreationProperty()
    , values()
    {
        values.push_back(value);
    }

    FloatNodeCreationProperty(const std::vector<double>& values = std::vector<double>())
    : NodeCreationProperty()
    , values(values)
    {

    }

    void setValue(double value, int index = 0)
    {
        if (index < 0) {
            return;
        }
        if (index >= (int)values.size()) {
            values.resize(index + 1);
        }
        values[index] = value;
    }

    const std::vector<double>& getValues() const
    {
        return values;
    }


    virtual ~FloatNodeCreationProperty()
    {
    }
};

class StringNodeCreationProperty : public NodeCreationProperty
{
    std::vector<std::string> values;

public:

    StringNodeCreationProperty(const std::string& value)
    : NodeCreationProperty()
    , values()
    {
        values.push_back(value);
    }

    StringNodeCreationProperty(const std::vector<std::string>& values = std::vector<std::string>())
    : NodeCreationProperty()
    , values(values)
    {

    }

    void setValue(const std::string& value, int index = 0)
    {
        if (index < 0) {
            return;
        }
        if (index >= (int)values.size()) {
            values.resize(index + 1);
        }
        values[index] = value;
    }

    const std::vector<std::string>& getValues() const
    {
        return values;
    }


    virtual ~StringNodeCreationProperty()
    {
    }
};


/**
 * @brief The context manager returned by App.undoGroup(text): "with app.undoGroup(text):" calls
 * App.beginUndoGroup(text) on entry and App.endUndoGroup() on exit, also when an exception is raised.
 * The Python __enter__ and __exit__ functions are added in the typesystem.
 **/
class UndoGroup
{
    AppInstanceWPtr _app;
    QString _text;
    bool _open;

public:

    UndoGroup(const AppInstancePtr& app, const QString& text);

    ~UndoGroup();

    void begin();

    void end();
};

class App
    : public Group
{
    Q_DECLARE_TR_FUNCTIONS(App)

private:
    AppInstanceWPtr _instance;

    std::string expandedFileName(const QString& filename) const;

public:


    App(const AppInstancePtr& instance);

    virtual ~App() {}

    int getAppID() const;

    AppInstancePtr getInternalApp() const;

    // createNode(), createReader() and createWriter(): props is spelled out, not NodeCreationPropertyMap, which
    // Shiboken2 5.15.19 with libclang 23 (MSYS2) doesn't resolve: it dropped the parameter, and a call with
    // properties failed with "too many arguments" (#1827).
    /**
     * @brief Creates a new instance of the plugin identified by the given pluginID.
     * @param majorVersion If different than -1, it will try to load a specific major version
     * of the plug-in, otherwise it will default to the greatest major version found for that plug-in.
     * @param group If not NULL, this should be a pointer to a group node where-in to insert the newly created effect.
     * If NULL, the newly created node will be inserted in the project's root.
     **/
    Effect* createNode(const QString& pluginID,
                       int majorVersion = -1,
                       Group* group = 0,
                       const std::map<QString, NodeCreationProperty*>& props = std::map<QString, NodeCreationProperty*>()) const;
    Effect* createReader(const QString& filename,
                         Group* group = 0,
                         const std::map<QString, NodeCreationProperty*>& props = std::map<QString, NodeCreationProperty*>()) const;
    Effect* createWriter(const QString& filename,
                         Group* group = 0,
                         const std::map<QString, NodeCreationProperty*>& props = std::map<QString, NodeCreationProperty*>()) const;

    /**
     * @brief Upgrades the nodes of group (the project if None), and of the Groups in it, whose plug-in has a newer
     * major version installed (Effect.upgradeToLatestVersion()): one report per such node, in the order of the nodes,
     * those that can't be upgraded included (the report says why). Main thread only; it can't be undone.
     **/
    std::list<NodeUpgradeReport> upgradeAllNodes(Group* group = 0);

    int timelineGetTime() const;

    /**
     * @brief Moves the current frame of the timeline to frame, as a seek in the timeline does.
     **/
    void timelineSetTime(int frame);

    int timelineGetLeftBound() const;

    int timelineGetRightBound() const;

    void addFormat(const QString& formatSpec);

    // renderScale: one of the scales of the viewer's proxy mode (1, 0.5, ... 0.03125), ValueError for another one.
    // writeNode must be a writer or a DiskCache node (EffectInstance::isDiskRenderNode()): another node, a Viewer or
    // the Output node of a group included, prints "Invalid write node", as in a task of render(tasks), and renders
    // nothing.
    void render(Effect* writeNode, int firstFrame, int lastFrame, int frameStep = 1, double renderScale = 1.);
    // the Python render(tasks): renderTasksFromPyList (typesystem_engine.xml) converts the tasks to the five lists
    void render(const std::list<Effect*>& effects, const std::list<int>& firstFrames, const std::list<int>& lastFrames, const std::list<int>& frameSteps,
                const std::list<double>& renderScales);

    Param* getProjectParam(const QString& name) const;

    void writeToScriptEditor(const QString& message);

    // format: the format of the file (see ProjectFileFormatEnum). eProjectFileFormatNone uses the format of the
    // project, or the "Save projects as binary by default" preference for a project that was never saved.
    // For saveProject() and saveProjectAs(), a format other than eProjectFileFormatNone becomes the format of the project.
    // The save functions expand the project variables, such as [Project], in filename.
    bool saveProject(const QString& filename, Natron::ProjectFileFormatEnum format = Natron::ProjectFileFormatEnum::eProjectFileFormatNone);
    bool saveProjectAs(const QString& filename, Natron::ProjectFileFormatEnum format = Natron::ProjectFileFormatEnum::eProjectFileFormatNone);
    // Saves a copy of the project to filename, without changing the project's file name, path or format.
    bool saveProjectCopy(const QString& filename, Natron::ProjectFileFormatEnum format = Natron::ProjectFileFormatEnum::eProjectFileFormatNone);
    // Same as saveProjectCopy(), kept for compatibility (Natron 2.5 Python API).
    bool saveTempProject(const QString& filename, Natron::ProjectFileFormatEnum format = Natron::ProjectFileFormatEnum::eProjectFileFormatNone);

    // saveProjectCopy(filename, eProjectFileFormatPython): a copy of the project as a Python script, which
    // loadProject() loads (see Project::exportToPython()). It doesn't change the project.
    bool saveProjectAsPython(const QString& filename);

    // The format of the project file: the format of the file it was loaded from or last saved to,
    // eProjectFileFormatNone for a project that was never saved.
    Natron::ProjectFileFormatEnum getProjectFormat() const;

    // Sets the format of the next saves of the project ("Save", auto-saves record it).
    void setProjectFormat(Natron::ProjectFileFormatEnum format);

    // See Project::fileHasGuiData() and App.rst.
    bool projectFileHasGuiData() const;

    // See Project::fileLoadedWithErrors() and App.rst.
    bool projectLoadedWithErrors() const;

    // The creation time of the project, in ms since the epoch, which a Python project sets as a .ntp load does, with
    // the cache ID tag of the project: the keys of the cached images of its nodes include both (see
    // Project::setProjectCreationTime(), #2004)
    long long getProjectCreationTime() const;
    void setProjectCreationTime(long long msecsSinceEpoch, unsigned int cacheIDTag = 0);

    // The digest of the project settings that the nodes read, with which a Python project gives new ages to the nodes
    // that read a setting that is not the saved one (see Project::setCacheKeysSettingsDigest(), #2004)
    void setProjectSettingsDigest(unsigned long long settingsDigest);

    // Without missingPlugins: as the --missing-plugins option of the command line says (the load fails without it)
    // in background mode; with a GUI, the user is asked. See Project::loadProject().
    App* loadProject(const QString& filename);
    App* loadProject(const QString& filename, Natron::MissingPluginsActionEnum missingPlugins);

    ///Close the current project but keep the window
    bool resetProject();

    ///Reset + close window, quit if last window
    bool closeProject();

    ///Opens a new window
    App* newProject();
    std::list<QString> getViewNames() const;

    void addProjectLayer(const ImageLayer& layer);

    /**
     * @brief Undo / redo on the node graph's undo stack (node creation, deletion, connections, moves,
     * and the undo groups), whatever widget has the focus. They do nothing in background mode, where
     * there is no undo stack.
     **/
    void undo();
    void redo();
    bool canUndo() const;
    bool canRedo() const;

    /// The texts of the commands of the node graph's undo stack, oldest first ([] in background mode)
    std::list<QString> getUndoHistory() const;

    /// The number of commands of getUndoHistory() that are done (the next redo is at this index)
    int getUndoIndex() const;

    /**
     * @brief Returns when no render of this project runs or is queued (viewer, Write, previews), and,
     * in the GUI, the events they posted (viewer texture uploads) are processed. Returns false if
     * timeout seconds elapsed first (no limit if timeout < 0). Must be called from the main thread.
     **/
    bool waitForRenders(double timeout = -1.);

    /**
     * @brief Undo groups: the edits made from Python between beginUndoGroup() and endUndoGroup() (parameter
     * changes, node creations, deletions and connections) are one undo step named text, on the undo stack of
     * the node graph. Groups nest: only the outermost one makes an undo step. In background mode, they do
     * nothing. endUndoGroup() raises RuntimeError if no group is open.
     **/
    void beginUndoGroup(const QString& text);
    void endUndoGroup();

    /// "with app.undoGroup(text):": a context manager that calls beginUndoGroup() and endUndoGroup()
    UndoGroup* undoGroup(const QString& text);

protected:

    void renderInternal(bool forceBlocking, const std::list<Effect*>& effects, const std::list<int>& firstFrames, const std::list<int>& lastFrames,
                        const std::list<int>& frameSteps, const std::list<double>& renderScales);

    NodeCollectionPtr getCollectionFromGroup(Group* group) const;
};

NATRON_PYTHON_NAMESPACE_EXIT;
NATRON_NAMESPACE_EXIT;

#endif // Engine_AppInstanceWrapper_h
