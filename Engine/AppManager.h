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

#ifndef Engine_AppManager_h
#define Engine_AppManager_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <functional>
#include <list>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Global/GlobalDefines.h"

CLANG_DIAG_OFF(deprecated)
#include <QtGlobal> // for Q_OS_*
// /usr/include/qt5/QtCore/qgenericatomic.h:177:13: warning: 'register' storage class specifier is deprecated [-Wdeprecated]
#include <QObject>
CLANG_DIAG_ON(deprecated)
#include <QStringList>
#include <QString>
#include <QProcess>
#include <QMap>

#include "Engine/AfterQuitProcessingI.h"
#include "Engine/Plugin.h"
#include "Engine/KnobFactory.h"
#include "Engine/ImageLocker.h"
#include "Engine/LogEntry.h"
#include "Engine/EngineFwd.h"

/*macro to get the unique pointer to the controller*/
#define appPTR AppManager::instance()


#define TO_DPI(x, y) ( appPTR->adjustSizeToDPI(x, y) )
#define TO_DPIX(x) ( appPTR->adjustSizeToDPIX(x) )
#define TO_DPIY(y) ( appPTR->adjustSizeToDPIY(y) )

class QDir;

NATRON_NAMESPACE_ENTER

enum AppInstanceStatusEnum
{
    eAppInstanceStatusInactive = 0,     //< the app has not been loaded yet or has been closed already
    eAppInstanceStatusActive     //< the app is active and can be used
};

class GlobalOFXTLS
{
public:
    OfxImageEffectInstance* lastEffectCallingMainEntry;

    ///Stored as int, because we need -1; list because we need it recursive for the multiThread func
    std::list<int> threadIndexes;

    GlobalOFXTLS()
        : lastEffectCallingMainEntry(0)
        , threadIndexes()
    {
    }
};

typedef std::vector<AppInstancePtr> AppInstanceVec;

struct AppManagerPrivate;
class AppManager
    : public QObject, public AfterQuitProcessingI
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:

    enum AppTypeEnum
    {
        eAppTypeBackground = 0, //< a background AppInstance which will not do anything but instantiate the class making it ready for use.
        //this is used by the unit tests

        eAppTypeBackgroundAutoRun, //< a background AppInstance that will launch a project and render it. If projectName is empty or
                                   //writers is empty, it doesn't make sense to call AppInstance with this parameter.

        eAppTypeBackgroundAutoRunLaunchedFromGui, //same as eAppTypeBackgroundAutoRun but a bg process launched by GUI of a main process

        eAppTypeInterpreter, //< running in Python interpreter mode

        eAppTypeGui //< a GUI AppInstance, the end-user can interact with it.
    };


    AppManager();

    /**
     * @brief This function initializes the QCoreApplication (or QApplication) object and the AppManager object (load plugins etc...)
     * It must be called right away after the constructor. It cannot be put in the constructor as this function relies on RTTI info.
     * @param argc The number of arguments passed to the main function.
     * @param argv An array of strings passed to the main function.
     * @param cl The parsed arguments passed to the command line
     * main process.
     **/
    bool load( int argc, char **argv, const CLArgs& cl);
    bool loadW( int argc, wchar_t **argv, const CLArgs& cl);

private:

    AppManager(const AppManager&) = delete;

    AppManager& operator=(const AppManager&) = delete;

    bool loadFromArgs(const CLArgs& cl);

public:

    virtual ~AppManager();

    static AppManager* instance()
    {
        return _instance;
    }

    virtual bool isBackground() const
    {
        return true;
    }

    AppManager::AppTypeEnum getAppType() const;

    bool isLoaded() const;

    /**
     * @brief True when a GUI test script was given with --test: auto-saves are neither written nor
     * restored, and the GUI test module answers the dialogs that the test expects.
     **/
    bool isTestMode() const;

    /**
     * @brief With --no-dialogs and in test mode (--test), the auto-saves that other sessions wrote (the
     * user's crash recovery) are never overwritten nor removed (see Project::canRemoveAutoSave()).
     **/
    bool keepsOtherSessionsAutoSaves() const;


    /**
     * @brief True if a render of any project is running or queued (see AppInstance::hasRenderInProgress()).
     **/
    bool hasRenderInProgress() const;

    AppInstancePtr newAppInstance(const CLArgs& cl, bool makeEmptyInstance);
    AppInstancePtr newBackgroundInstance(const CLArgs& cl, bool makeEmptyInstance);

private:

    AppInstancePtr newAppInstanceInternal(const CLArgs& cl, bool alwaysBackground, bool makeEmptyInstance);

public:


    virtual void hideSplashScreen()
    {
    }

    EffectInstancePtr createOFXEffect(NodePtr node,
                                      const CreateNodeArgs& args) const;

    AppInstancePtr getAppInstance(int appID) const WARN_UNUSED_RETURN;

    int getNumInstances() const WARN_UNUSED_RETURN;

    void removeInstance(int appID);

    void setAsTopLevelInstance(int appID);

    const AppInstanceVec& getAppInstances() const WARN_UNUSED_RETURN;
    AppInstancePtr getTopLevelInstance () const WARN_UNUSED_RETURN;
    const PluginsMap & getPluginsList() const WARN_UNUSED_RETURN;
    /// the version of pluginId for majorVersion (-1: the highest) that choosePluginVersion() picks; throws if pluginId
    /// isn't found
    Plugin* getPluginBinary(const QString & pluginId,
                            int majorVersion,
                            int minorVersion,
                            bool convertToLowerCase,
                            bool offeredFirst = true) const WARN_UNUSED_RETURN;

    /// The best compatible version among versions (those offered only if offeredOnly; NULL if there is none): the
    /// highest minor of majorVersion, else of the closest major above, else the highest version (-1: the highest).
    static Plugin* findBestPluginVersion(const PluginVersionsOrdered& versions, int majorVersion, bool offeredOnly) WARN_UNUSED_RETURN;
    /// The version of a new node (offeredFirst) or of a project's node (!offeredFirst): an offered version
    /// (Plugin::isOffered()) first, except that a major version that exists is kept; a project's node keeps its
    /// highest minor, offered or not, a new node gets its highest offered minor, if one is.
    static Plugin* choosePluginVersion(const PluginVersionsOrdered& versions, int majorVersion, bool offeredFirst) WARN_UNUSED_RETURN;
    Plugin* getPluginBinaryFromOldID(const QString & pluginId, int majorVersion, int minorVersion) const WARN_UNUSED_RETURN;
    /// Sets the label without suffix (Plugin::getLabelWithoutSuffix()) of every version of plugins: its own label for
    /// a version that is not listed (isListedPlugin()); for the listed versions of a plug-in, the label of its highest
    /// version (listed or not) without its suffix (Plugin::makeLabelWithoutSuffix()), or with it if another listed
    /// plug-in has the same label without suffix and the same grouping
    static void makePluginLabelsWithoutSuffix(const PluginsMap& plugins);

    /*Find a builtin format with the same resolution and aspect ratio*/
    Format findExistingFormat(int w, int h, double par = 1.0) const WARN_UNUSED_RETURN;
    const std::vector<Format> & getFormats() const WARN_UNUSED_RETURN;

    /**
     * @brief Attempts to load an image from cache, returns true if it could find a matching image, false otherwise.
     **/
    bool getImage(const ImageKey & key, std::list<ImagePtr>* returnValue) const;

    /**
     * @brief Same as getImage, but if it couldn't find a matching image in the cache, it will create one with the given parameters.
     **/
    bool getImageOrCreate(const ImageKey & key, const ImageParamsPtr& params,
                          ImagePtr* returnValue) const;

    bool getImage_diskCache(const ImageKey & key, std::list<ImagePtr>* returnValue) const;

    bool getImageOrCreate_diskCache(const ImageKey & key, const ImageParamsPtr& params,
                                    ImagePtr* returnValue) const;

    bool getTexture(const FrameKey & key,
                    std::list<FrameEntryPtr>* returnValue) const;

    bool getTextureOrCreate(const FrameKey & key, const FrameParamsPtr& params,
                            FrameEntryLocker* locker,
                            FrameEntryPtr* returnValue) const;


    U64 getCachesTotalMemorySize() const;
    U64 getCachesTotalDiskSize() const;
    CacheSignalEmitterPtr getOrActivateViewerCacheSignalEmitter() const;

    void setApplicationsCachesMaximumMemoryPercent(double p);

    void setApplicationsCachesMaximumViewerDiskSpace(unsigned long long size);

    void setApplicationsCachesMaximumDiskSpace(unsigned long long size);

    void removeFromNodeCache(const ImagePtr & image);
    void removeFromViewerCache(const FrameEntryPtr & texture);

    void removeFromNodeCache(U64 hash);
    void removeFromViewerCache(U64 hash);
    /**
     * @brief Given the following tree version, removes all images from the node cache with a matching
     * tree version. This is useful to wipe the cache for one particular node.
     **/
    void  removeAllImagesFromCacheWithMatchingIDAndDifferentKey(const CacheEntryHolder* holder, U64 treeVersion);
    void  removeAllImagesFromDiskCacheWithMatchingIDAndDifferentKey(const CacheEntryHolder* holder, U64 treeVersion);
    void  removeAllTexturesFromCacheWithMatchingIDAndDifferentKey(const CacheEntryHolder* holder, U64 treeVersion);

    // Synchronously removes from the viewer cache the textures of the viewer at the given time
    void removeAllTexturesFromCacheForHolderAtTime(const CacheEntryHolder* holder, double time);

    void removeAllCacheEntriesForHolder(const CacheEntryHolder* holder, bool blocking);

    /**
     * @brief Waits until the cleaner and deleter threads of the caches have processed all their requests (they start
     * again at the next request). Only call it when no other thread uses the caches: at exit, or in the tests.
     **/
    void waitForCacheThreads();

    /**
     * @brief Gives this cache ID to a node, if no live node of this process (in any group or project) has it and
     * it was not retired (see releaseCacheID()). Returns false if the cache ID is taken. The cache entries
     * of a node are removed by its cache ID: two nodes with the same cache ID would remove each other's (#1855).
     **/
    bool reserveCacheID(const std::string& cacheID) WARN_UNUSED_RETURN;

    /**
     * @brief Releases the cache ID of a destroyed node, given by reserveCacheID(). If retire is true, no other node
     * of this process gets it: the removal of the cache entries of the destroyed node is asynchronous, it would also
     * remove those of the new node (#1848). Else (the project closes, its cache entries stay), the next node that
     * asks for it, e.g. the same node when the project is opened again, gets it.
     **/
    void releaseCacheID(const std::string& cacheID, bool retire);

    SettingsPtr getCurrentSettings() const WARN_UNUSED_RETURN;
    const KnobFactory & getKnobFactory() const WARN_UNUSED_RETURN;

    template <class K>
    static
    std::shared_ptr<K> createKnob(KnobHolder*  holder,
                                    const std::string &label,
                                    int dimension = 1,
                                    bool declaredByPlugin = true)
    {
        return appPTR->getKnobFactory().createKnob<K>(holder, label, dimension, declaredByPlugin);
    }

    template <class K>
    static
    std::shared_ptr<K> createKnob(KnobHolder*  holder,
                                    const QString &label,
                                    int dimension = 1,
                                    bool declaredByPlugin = true)
    {
        return createKnob<K>(holder, label.toStdString(), dimension, declaredByPlugin);
    }

    /**
     * @brief If the current process is a background process, then it will right the output pipe the
     * short message. Otherwise the longMessage is printed to stdout
     **/
    bool writeToOutputPipe(const QString & longMessage, const QString & shortMessage, bool printIfNoChannel);

    /**
     * @brief Abort any processing on all AppInstance. It is called in some very rare cases
     * such as when changing the number of threads used by the application or when a background render
     * receives a message from the GUI application.
     **/
    void abortAnyProcessing();

    virtual void setLoadingStatus(const QString & str);
    const QString & getApplicationBinaryPath() const;
    static bool parseCmdLineArgs(int argc, char* argv[],
                                 bool* isBackground,
                                 QString & projectFilename,
                                 QStringList & writers,
                                 std::list<std::pair<int, int> >& frameRanges,
                                 QString & mainProcessServerName);

    /**
     * @brief Called when the instance is exited
     **/
    void quit(const AppInstancePtr& instance);

    /**
     * @brief Same as quit except that it blocks until all processing is done instead of doing it in a separate thread.
     **/
    void quitNow(const AppInstancePtr& instance);

    /**
     * @brief Starts the event loop and doesn't return until
     * quit() is called on all AppInstance's
     **/
    int exec();

    /**
     * @brief True if --no-dialogs was given on the command line: message and question
     * dialogs are then not shown, see Dialogs::getDismissedDialogAnswer().
     * This is never saved in the settings.
     **/
    bool isDialogsDisabled() const;
    void setDialogsDisabled(bool disabled);

    /**
     * @brief The choice of --missing-plugins on the command line, none if it wasn't given (see
     * AppInstance::chooseMissingPluginsAction()).
     **/
    std::optional<MissingPluginsActionEnum> getMissingPluginsAction() const;

    /**
     * @brief Implements natron.quit(exitCode): closes all projects without asking to save
     * them, stops any processing, and makes the process exit with exitCode.
     * In GUI mode, this is done at the end of the current event-loop iteration, so that it
     * may be called from a Python callback. In background mode, the renders that were not
     * started yet are skipped and the Python interpreter (-t) is not started.
     **/
    virtual void requestQuit(int exitCode);

    /// True once requestQuit() was called
    bool isQuitRequested() const;

    /// The exit code given to requestQuit(), or 0
    int getRequestedExitCode() const;

    /// Records that the render of a writer failed in background mode: see exitStatus().
    /// The record is kept until the process exits. May be called from any thread.
    void setBackgroundRenderFailed();

    /// Records that the script of the -t option (or its --onload script) is missing or raised an exception: see
    /// exitStatus(). The interpreter still starts, so that the error can be inspected.
    void setInterpreterScriptFailed();

    /// The exit status of a background process whose load() succeeded: getRequestedExitCode() if
    /// requestQuit() was called or if it is not 0, else 1 if setBackgroundRenderFailed() or
    /// setInterpreterScriptFailed() was called, else 0.
    int exitStatus() const;

    /// True while the interactive Python interpreter of the -t option is running
    bool isPythonInterpreterRunning() const;

    /**
     * @brief Declares a nested event loop (e.g. the QEventLoop of checkForNewVersion()) for its
     * lifetime. natron.quit() and the main window's close requests wait until there is none to
     * close the projects, because the code that runs the nested loop would use the deleted objects
     * afterwards. A loop that Python runs (QCoreApplication.processEvents() from PySide) is not
     * declared.
     **/
    class NestedEventLoopRAII
    {
    public:
        NestedEventLoopRAII();
        ~NestedEventLoopRAII();
        NestedEventLoopRAII(const NestedEventLoopRAII&) = delete;
        NestedEventLoopRAII& operator=(const NestedEventLoopRAII&) = delete;
    };

    /// The number of nested event loops currently running, see NestedEventLoopRAII
    int getNestedEventLoopsCount() const;

    virtual void setUndoRedoStackLimit(int /*limit*/)
    {
    }

    void getErrorLog_mt_safe(std::list<LogEntry>* entries) const;

    /// Appends an entry to the error log. In background mode (e.g. NatronRenderer), where nothing shows the log, it
    /// is also printed on stderr now, as "context: str" (as plain text), unless printed: the caller printed the
    /// message already. Either way, showErrorLog() doesn't print it again (LogEntry::printed).
    void writeToErrorLog_mt_safe(const QString& context, const QDateTime& date, const QString & str, bool isHtml = false, const LogEntry::LogEntryColor& color = LogEntry::LogEntryColor(), bool printed = false);

    /// The entries of the error log not printed yet (LogEntry::printed), which are then marked as printed: for the
    /// showErrorLog() overrides that print the log
    void takeUnprintedErrorLog_mt_safe(std::list<LogEntry>* entries);

    void clearErrorLog_mt_safe();

    virtual void showErrorLog();

    virtual void debugImage(const Image* /*image*/,
                            const RectI& /*roi*/,
                            const QString & /*filename = QString()*/) const
    {
    }

    // Registers a plug-in and returns it. If a plug-in of the same ID and version (major and minor) is registered,
    // the first one is kept and the returned one is not used, unless replaceSameVersion: then the returned one replaces
    // it (the old one stays valid for the nodes that use it), e.g. a PyPlug registered again after its script changed.
    Plugin* registerPlugin(const QString& resourcesPath,
                           const QStringList & groups,
                           const QString & pluginID,
                           const QString & pluginLabel,
                           const QString & pluginIconPath,
                           const QStringList & groupIconPath,
                           bool isReader,
                           bool isWriter,
                           LibraryBinary* binary,
                           bool mustCreateMutex,
                           int major,
                           int minor,
                           bool isDeprecated,
                           bool replaceSameVersion = false);

    bool isNCacheFilesOpenedCapped() const;
    size_t getNCacheFilesOpened() const;
    void increaseNCacheFilesOpened();
    void decreaseNCacheFilesOpened();

    /**
     * @brief Replaces the source of the memory pressure monitor, which trims the node cache when the system is short of
     * memory (the tests use a fake source), and returns the previous one (none before the caches are created).
     **/
    std::unique_ptr<MemoryPressureSource> setMemoryPressureSource(std::unique_ptr<MemoryPressureSource> source);

    // trims the node cache to keepFraction of its size, the least recently used images first (see
    // Cache::trimInMemoryPortion())
    void trimNodeCache(double keepFraction);

    // removes the cap of trimNodeCache(): the node cache may grow again
    void allowNodeCacheGrowth();

    void onCheckerboardSettingsChanged() { Q_EMIT checkerboardSettingsChanged(); }

    void onOCIOConfigPathChanged(const std::string& path);
    ///Non MT-safe!
    const std::string& getOCIOConfigPath() const;


    int getHardwareIdealThreadCount();
    int getMaxThreadCount(); //!<  actual number of threads in the thread pool (depends on application settings)


    /**
     * @brief Toggle on/off multi-threading globally in Natron
     **/
    void setNumberOfThreads(int threadsNb);

    /**
     * @brief Applies the value held by the Number of render threads setting.
     * It is stored for faster access (1 mutex instead of 3 read/write locks), and the
     * global thread pool is sized from it: 1 thread for -1 (no multi-threading),
     * min(hardware threads, RAM / 3.5 GiB), at least 1, for 0, and the value itself otherwise.
     *
     * WARNING: This has nothing to do with the setNumberOfThreads function!
     * This function is just called by the Settings, when they are restored and when the
     * setting changes, so that the getNThreadsSettings function is cheap (no need to pass
     * by the Knob API), whereas the setNumberOfThreads function actually set the value of
     * the Knob in the settings!
     **/
    void setNThreadsToRender(int nThreads);
    void setNThreadsPerEffect(int nThreadsPerEffect);
    void setUseThreadPool(bool useThreadPool);

    void getNThreadsSettings(int* nThreadsToRender, int* nThreadsPerEffect) const;
    bool getUseThreadPool() const;

    /**
     * @brief Updates the global runningThreadsCount maintained across the whole application
     **/
    void fetchAndAddNRunningThreads(int nThreads);

    /**
     * @brief Returns the number of threads that were launched by Natron for rendering.
     * This sums up threads launched by the multi-thread suite and threads launched for
     * parallel rendering.
     **/
    int getNRunningThreads() const;

    void setThreadAsActionCaller(OfxImageEffectInstance* instance, bool actionCaller);

    /**
     * @brief Returns a list of IDs of all the plug-ins currently loaded.
     * Each ID can be passed to the AppInstance::createNode function to instantiate a node
     * with a plug-in.
     **/
    std::list<std::string> getPluginIDs() const;

    /**
     * @brief Returns all plugin-ids containing the given filter string. This function compares without case sensitivity.
     **/
    std::list<std::string> getPluginIDs(const std::string& filter);
    virtual QString getAppFont() const { return QString(); }

    virtual int getAppFontSize() const { return 11; }

    virtual void setCurrentLogicalDPI(double /*dpiX*/,
                                      double /*dpiY*/) {}

    virtual double getLogicalDPIXRATIO() const
    {
        return 72;
    }

    virtual double getLogicalDPIYRATIO() const
    {
        return 72;
    }

    template <typename T>
    void adjustSizeToDPI(T &x,
                         T &y) const
    {
        x *= getLogicalDPIXRATIO();
        y *= getLogicalDPIYRATIO();
    }

    template <typename T>
    T adjustSizeToDPIX(T x) const
    {
        return x * getLogicalDPIXRATIO();
    }

    template <typename T>
    T adjustSizeToDPIY(T y) const
    {
        return y * getLogicalDPIYRATIO();
    }

    bool isNodeCacheAlmostFull() const;

    bool isAggressiveCachingEnabled() const;

    void refreshDiskCacheLocation();
    const QString& getDiskCacheLocation() const;

    /**
     * @brief The folder of the disk caches: the --cache-dir option if it is given (loadFromArgs() fails if its folder
     * can't be created), else the first of the NATRON_DISK_CACHE_PATH environment variable and the "Disk cache path"
     * preference that is not empty and exists or can be created, else defaultLocation (#1265, #2276).
     **/
    static QString chooseDiskCacheLocation(const QString& cacheDirOption, const QString& environmentVariable,
                                           const QString& preference, const QString& defaultLocation);

    /**
     * @brief True if the disk caches are in the default folder, whose cache version is in the preferences (shared
     * with the installed Natron versions); the other folders keep theirs in a file (see exchangeCacheVersionInFolder()).
     **/
    bool isDefaultDiskCacheLocation() const;

    /// True if a and b are the same folder, also through a symbolic link or with another case where the file system
    /// ignores it
    static bool isSameFolder(const QString& a, const QString& b);

    /**
     * @brief Returns the cache version recorded in the file kNatronCacheVersionFileName of folder, and records
     * NATRON_CACHE_VERSION there (#2276). Without the file, NATRON_CACHE_VERSION (the caches are kept: each restore
     * file has its version); with an unreadable one, 0.
     **/
    static int exchangeCacheVersionInFolder(const QString& folder);

    /**
     * @brief Returns true if another Natron process (Natron, NatronRenderer, a background render...) uses the disk caches
     * in the same location. The cache files that are not known to this process must then not be deleted.
     **/
    bool isDiskCacheUsedByAnotherProcess() const;

    // For the tests: how often the file of this process in <disk cache location>/Instances is touched (default: 10 minutes)
    void setDiskCacheInstanceFileTouchInterval(int milliseconds);

    void saveCaches() const;

    PyObject* getMainModule();

    // The PyPlugs search path; without withPathsAddedAfterStartup, that of the next start: without the directories
    // that natron.appendToNatronPath() added after startup (see appendToNatronPath())
    QStringList getAllNonOFXPluginsPaths(bool withPathsAddedAfterStartup = true) const;

    QString getPyPlugsGlobalPath() const;

    void registerCloseProjectsAtPythonExit();

    /**
     * @brief Called on the main thread at Python exit in the background modes that run scripts, once the projects
     * are closed (see registerCloseProjectsAtPythonExit()): sys.exit() leaves through exit(), so ~AppManager never
     * runs. Waits for the tasks of the global thread pool, saves the disk caches and unloads the OFX plug-ins
     * (kOfxActionUnload), as ~AppManager does (#1557). Does nothing in ~AppManager.
     **/
    void cleanUpAtPythonExit();

    /// Whether the OFX plug-ins were unloaded by cleanUpAtPythonExit(): no OFX effect may be created any more
    bool areOFXPluginsUnloaded() const;

    void launchPythonInterpreter();

    int isProjectAlreadyOpened(const std::string& projectFilePath) const;

    // A change of an appearance preference (Settings::onKnobValueChanged()). The GUI applies it at the next pass of
    // the event loop, once for all the changes made until then: the colour selector makes one per mouse move, and
    // restyling every widget of the application takes much longer than that.
    // the colours of the application stylesheet and palette, and the stylesheet file
    virtual void reloadStylesheets() {}

    // the colours of the syntax highlighting of the Script Editor
    virtual void reloadScriptEditorColors() {}

    // the colours that the widgets read when they paint (timeline, curve editor, dope sheet, sliders)
    virtual void repaintAllWidgets() {}

#ifdef __NATRON_WIN32__
    void registerUNCPath(const QString& path, const QChar& driveLetter);
    QString mapUNCPathToPathWithDriveLetter(const QString& uncPath) const;
#endif

#ifdef Q_OS_UNIX
    static QString qt_tildeExpansion(const QString &path, bool *expanded = 0);
#endif

    void getMemoryStatsForCacheEntryHolder(const CacheEntryHolder* holder,
                                           std::size_t* ramOccupied,
                                           std::size_t* diskOccupied) const;

    void setOFXHostHandle(void* handle);

    OFX::Host::ImageEffect::Descriptor* getPluginContextAndDescribe(OFX::Host::ImageEffect::ImageEffectPlugin* plugin,
                                                                    Natron::ContextEnum* ctx);
    AppTLS* getAppTLS() const;
    const OfxHost* getOFXHost() const;
    GPUContextPool* getGPUContextPool() const;
    /// reports the renders that still run NATRON_ABORT_TIMEOUT_MS after their abort (AbortableRenderInfo.h)
    AbortedRenderWatchdog* getAbortedRenderWatchdog() const;
    /// the backend of a GPU API (GPURender.h), nullptr if this build or OS doesn't have the API
    GPUApiBackend* getGPUBackend(GPUApi api) const;
    /// Lists the devices of api again (the tests, e.g. with a fake driver) and updates the host properties of the API
    /// and the plug-ins offered (refreshOfferedPlugins()); false if none. Main thread. Precondition: no render runs,
    /// and none starts until it returns (GPUApiBackend::probe()); only the tests call it.
    bool reprobeGPUApi(GPUApi api, std::string* why = nullptr);


    /**
     * @brief Return the concatenation of all search paths of Natron, i.e:
       - The bundled plug-ins path: ../Plugin relative to the binary
       - The system wide data for Natron (architecture dependent), this is the same location as autosaves
       - The content of the NATRON_PLUGIN_PATH environment variable
       - The content of the search paths defined in the Preferences-->Plugins--> Group plugins search path
     *
     * This does not apply for OpenFX plug-ins which have their own search path.
     **/
    std::list<std::string> getNatronPath();

    /**
     * @brief Add a new path to the Natron search path, for this session (natron.appendToNatronPath()). It is not
     * saved in the preferences. Called from init.py, its PyPlugs are loaded at startup.
     **/
    void appendToNatronPath(const std::string& path);

    virtual void addCommand(const QString& /*grouping*/,
                            const std::string& /*pythonFunction*/,
                            Qt::Key /*key*/,
                            const Qt::KeyboardModifiers& /*modifiers*/) {}


    void setOnProjectLoadedCallback(const std::string& pythonFunc);
    void setOnProjectCreatedCallback(const std::string& pythonFunc);

    /// Calls the effect's kOfxActionDialog on the main thread: at once on the main thread, else queued.
    /// The queued call holds only a weak reference: it does nothing if the effect was destroyed meanwhile.
    void requestOFXDIalogOnMainThread(const OfxEffectInstancePtr& effect, void* instanceData);


    ///Closes the application not saving any projects.
    virtual void exitApp(bool warnUserForSave);

    virtual void reloadScriptEditorFonts() {}

    void setPluginsUseInputImageCopyToRender(bool b);
    bool isCopyInputImageForPluginRenderEnabled() const;

    QString getBoostVersion() const;

    QString getQtVersion() const;

    QString getCairoVersion() const;

    QString getMd4cVersion() const;

    QString getCeresVersion() const;

    QString getQHTTPServerVersion() const;

    QString getPySideVersion() const;

    /// the loader of the OpenGL functions of the viewer's contexts (Qt's: QOpenGLContext::getProcAddress()),
    /// given by the GUI before any viewer is created; glad's own loader if none
    typedef void* (*OpenGLFunctionLoader)(const char* name);
    void setOpenGLFunctionLoader(OpenGLFunctionLoader loader);

    /**
     * @brief Loads glad's OpenGL functions, used by the viewer and the other OpenGL widgets, from the context current on
     * this thread (a context of Qt's, see setOpenGLFunctionLoader()), once, and checks the viewer's OpenGL requirements.
     * The renders don't use glad: their contexts are HostSupport's (GPUContextPool).
     **/
    bool initializeOpenGLFunctionsOnce();

    /// No OpenGL context for the viewer could be made current: the viewer's requirements are not met, with error
    void setViewerOpenGLUnavailable(const QString& error);

    /// Saves the OpenGL context current on the main thread for Qt (the GUI's), and returns what makes it current
    /// again; the GUI gives it (QOpenGLContext). Used around the main thread's use of HostSupport's contexts
    /// (MainThreadOpenGLGuard).
    typedef std::function<std::function<void()>()> OpenGLContextSaver;
    void setOpenGLContextSaver(const OpenGLContextSaver& saver);
    std::function<void()> saveOpenGLContext() const;

    /// the OpenGL renderers that can render (GPUContextPool::renderers()), listed at startup
    const std::vector<OpenGLRendererInfo>& getOpenGLRenderers() const;

    void refreshOpenGLRenderingFlagOnAllInstances();

    /**
     * @brief Returns true if we could correctly fetch needed OpenGL functions and extensions
     **/
    bool isOpenGLLoaded() const;

    bool isTextureFloatSupported() const;

    bool hasOpenGLForRequirements(Natron::OpenGLRequirementsTypeEnum type, QString* missingOpenGLError = 0) const;

    virtual void updateAboutWindowLibrariesVersion() {}


    const IOPluginsMap& getFileFormatsForReadingAndReader() const;
    const IOPluginsMap& getFileFormatsForWritingAndWriter() const;

    void getSupportedReaderFileFormats(std::vector<std::string>* formats) const;

    void getSupportedWriterFileFormats(std::vector<std::string>* formats) const;

    /// the readers of format that are offered (Plugin::isOffered(); the map has them all)
    void getReadersForFormat(const std::string& format, IOPluginSetForFormat* decoders) const;

    void getWritersForFormat(const std::string& format, IOPluginSetForFormat* encoders) const;

    /// the readers and writers that are offered (Plugin::isOffered()), of the highest evaluation first
    std::string getReaderPluginIDForFileType(const std::string & extension) const;
    std::string getWriterPluginIDForFileType(const std::string & extension) const;

    static void setApplicationLocale();

    // Releases the textures displayed by the viewers, and the images they hold for the color picker
    virtual void clearLastRenderedTextures() {}

public Q_SLOTS:

    void exitAppWithSaveWarning()
    {
        exitApp(true);
    }

    void onViewerTileCacheSizeChanged();

    void toggleAutoHideGraphInputs();

    void clearPlaybackCache();

    void clearViewerCache();

    void clearDiskCache();

    void clearNodeCache();

    void clearExceedingEntriesFromNodeCache();

    void clearPluginsLoadedCache();

    void clearAllCaches();

    /**
     * @brief Clears all the caches and deletes the cache folders. Returns false if another Natron process uses the
     * disk caches (see isDiskCacheUsedByAnotherProcess()): the caches are then only cleared, and the files of the
     * other process are kept.
     **/
    bool wipeAndCreateDiskCacheStructure();

    void onNodeMemoryRegistered(qint64 mem);

    qint64 getTotalNodesMemoryRegistered() const;

    void onMaxPanelsOpenedChanged(int maxPanels);

    void onQueueRendersChanged(bool queuingEnabled);

    void onShutDownSignalReceived();

Q_SIGNALS:


    void checkerboardSettingsChanged();

protected:

    /// GUI: closes the active popup (menu) or modal dialog, one per call, as Cancel does; returns false if there is none
    virtual bool closeModalWindows() { return false; }

    /// Whether quitting now would delete the projects under code that uses them: Natron is loading, a nested event
    /// loop runs (a modal dialog, a menu, a GUI test's waitIdle()), or a project is being saved
    bool mustDeferQuit() const;

    virtual bool initGui(const CLArgs& cl);
    virtual void loadBuiltinNodePlugins(IOPluginsMap* readersMap,
                                        IOPluginsMap* writersMap);

    template <typename PLUGIN>
    void registerBuiltInPlugin(const QString& iconPath, bool isDeprecated, bool internalUseOnly);

    virtual AppInstancePtr makeNewInstance(int appID) const;
    virtual void registerGuiMetaTypes() const
    {
    }

    virtual void initializeQApp(int &argc, char** argv);
    virtual void onLoadCompleted()
    {
    }

    /// a plug-in that is not for internal use only, and that the Preferences don't deactivate, after all the plug-ins
    /// are loaded (onAllPluginsLoaded()), and again for each after onOfferedPluginsChanged(): its shortcuts, and its
    /// entry in the plug-in menus if it is user-creatable (Plugin::getIsUserCreatable(): offered too)
    virtual void onPluginLoaded(Plugin* /*plugin*/) {}

    /// the plug-ins offered changed (refreshOfferedPlugins()): the plug-in menus are made again
    virtual void onOfferedPluginsChanged() {}

    virtual void onAllPluginsLoaded();

    /// not for internal use only, and not deactivated in the Preferences: onPluginLoaded() gets it, whether it is
    /// offered or not
    static bool isListedPlugin(const Plugin& plugin);

    virtual void initBuiltinPythonModules();

    bool loadInternalAfterInitGui(const CLArgs& cl);

private:

    // The PyPlug candidates (the .py files other than init.py and initGui.py) of directory and its sub-directories,
    // after running their init.py, and initGui.py with a GUI. Without foundInit, the init scripts are not run.
    void findAllScriptsRecursive(const QDir& directory,
                            QStringList& allPlugins,
                            QStringList *foundInit,
                            QStringList *foundInitGui);

    bool findAndRunScriptFile(const QString& path,
                         const QStringList& files,
                         const QString& script);


    virtual void afterQuitProcessingCallback(const GenericWatcherCallerArgsPtr& args) OVERRIDE FINAL;

    /// Quits the instance of args (QuitInstanceArgs), once its processing is over
    void quitInstanceNow(const GenericWatcherCallerArgsPtr& args);

    /// GUI mode: calls quitInstanceNow() from the event loop, not from a nested one
    void queueAfterQuitProcessingCallback(const GenericWatcherCallerArgsPtr& args);

    /// Termination signal: quits the application from the main event loop, once the modal windows are closed
    void quitOnShutDownSignal();

    bool loadInternal(const CLArgs& cl);

    /// one of the versions of the reader or writer is offered (Plugin::isOffered()); true if it isn't registered
    bool isIOPluginOffered(const std::string& pluginID) const;
    /// the readers or writers of format in map (readerPlugins or writerPlugins) that are offered
    void getOfferedIOPlugins(const IOPluginsMap& map, const std::string& format, IOPluginSetForFormat* plugins) const;

    /**
     * @brief Recomputes which OpenFX plug-ins are offered for new nodes (Plugin::isOffered(), OfxHost::canOfferPlugin())
     * from the GPU properties that the host descriptor has now, on the main thread while no render runs
     * (reprobeGPUApi()). When that changes, it says so in the error log and rebuilds the plug-in menus
     * (onOfferedPluginsChanged()). The nodes of a plug-in that is no longer offered stay, and render as before: a
     * plug-in that can't render on the CPU fails its renders with an error until a device is found again.
     **/
    void refreshOfferedPlugins();

    void setUpShutDownSignalNotifier();

    void loadPythonGroups();

    void registerEngineMetaTypes() const;

    void loadAllPlugins();

    void initPython();

    void tearDownPython();

    static AppManager *_instance;
    std::unique_ptr<AppManagerPrivate> _imp;
};

// AppManager

namespace StrUtils {

    // Ensure that path ends with a '/' character
    void ensureLastPathSeparator(QString& path);

}

struct PyCallback
{
    std::string expression; //< the one modified by Natron
    std::string originalExpression; //< the one input by the user
    PyObject* code;

    PyCallback()
        : expression(), originalExpression(),  code(0) {}
};

// put global functions in a namespace, see https://google.github.io/styleguide/cppguide.html#Nonmember,_Static_Member,_and_Global_Functions
namespace Dialogs {
void errorDialog(const std::string & title, const std::string & message, bool useHtml = false);
void errorDialog(const std::string & title, const std::string & message, bool* stopAsking, bool useHtml = false);

void warningDialog(const std::string & title, const std::string & message, bool useHtml = false);
void warningDialog(const std::string & title, const std::string & message, bool* stopAsking, bool useHtml = false);

void informationDialog(const std::string & title, const std::string & message, bool useHtml = false);
void informationDialog(const std::string & title, const std::string & message, bool* stopAsking, bool useHtml = false);

Natron::StandardButtonEnum questionDialog(const std::string & title, const std::string & message, bool useHtml,
                                  Natron::StandardButtons buttons =
                                      Natron::StandardButtons(Natron::StandardButtonEnum::eStandardButtonYes | Natron::StandardButtonEnum::eStandardButtonNo),
                                  Natron::StandardButtonEnum defaultButton = Natron::StandardButtonEnum::eStandardButtonNoButton);

Natron::StandardButtonEnum questionDialog(const std::string & title, const std::string & message, bool useHtml,
                                  Natron::StandardButtons buttons,
                                  Natron::StandardButtonEnum defaultButton,
                                  bool* stopAsking);

/**
 * @brief The answer of a question dialog that is not shown because of --no-dialogs: the
 * default button, as if Enter was pressed, or, if there is no default button, the button
 * Escape would pick (Cancel, Close, Abort, No or NoToAll, in that order). Returns
 * eStandardButtonEscape if there is none of these.
 **/
Natron::StandardButtonEnum getDismissedDialogAnswer(Natron::StandardButtons buttons,
                                                    Natron::StandardButtonEnum defaultButton);

/**
 * @brief Prints "[dialog dismissed] <title>: <message>" to stderr. Called instead of
 * showing a dialog when --no-dialogs was given.
 **/
void printDismissedDialog(const std::string & title, const std::string & message);
} // namespace Dialogs

// put global functions in a namespace, see https://google.github.io/styleguide/cppguide.html#Nonmember,_Static_Member,_and_Global_Functions
namespace NATRON_PYTHON_NAMESPACE {
/**
 * @brief Return a handle to the __main__ Python module, containing all global definitions.
 **/
PyObject* getMainModule();

/**
 * @brief Evaluates the given python script*
 * @param error[out] If an error occurs, this will be set to the error printed by the Python interpreter. This argument may be passed NULL,
 * however in Gui sessions, the error will not be printed in the console so it will just ignore any Python error.
 * @param output[out] The string will contain any result printed by the script on stdout. This argument may be passed NULL
 * @param globals The dictionary of the global variables of the script. If NULL, the dictionary of the __main__ module.
 * @param locals The dictionary of the local variables of the script, where it stores the variables it assigns.
 * If NULL, the same as globals. Pass a new dictionary to run a script that must not write into globals.
 * @returns True on success, false on failure.
 **/
bool interpretPythonScript(const std::string& script, std::string* error, std::string* output,
                           PyObject* globals = NULL, PyObject* locals = NULL);

/**
 * @brief Runs the content of a Python script file (e.g. init.py, or a script given on the command line) in the
 * __main__ module, as interpretPythonScript() does: the success depends on the result of the script, not on what
 * it or other code wrote to sys.stderr. Unlike interpretPythonScript(), sys.exit() in the script exits the
 * process with its status (as PyRun_SimpleString() does), and error does not contain the script.
 **/
bool runPythonScriptFile(const std::string& script, std::string* error, std::string* output);

/**
 * @brief Returns the message and traceback of the pending Python exception, and clears it.
 * The GIL must be held.
 **/
std::string takePythonException();

std::string makeNameScriptFriendlyWithDots(const std::string& str);
std::string makeNameScriptFriendly(const std::string& str);

bool isKeyword(const std::string& str);

/**
 * @brief The Python code of the attribute name of the object that the expression object gives, to read it:
 * "object.name", or "getattr(object, "name")" when name is a keyword, which "object.name" can't be written with (a
 * SyntaxError), or __debug__, which "object.__debug__ = value" can't set. A track, a Roto item or a user parameter
 * may have such a script name, as in Natron 2.5.
 * name is a script name: an identifier or a keyword.
 **/
std::string pythonGetAttr(const std::string& object, const std::string& name);

/**
 * @brief The Python statement that sets the attribute name of object to the expression value: "object.name = value",
 * or "setattr(object, "name", value)" when name is a keyword or __debug__ (see pythonGetAttr()).
 **/
std::string pythonSetAttr(const std::string& object, const std::string& name, const std::string& value);

/**
 * @brief The Python statement that deletes the attribute name of object: "del object.name", or
 * "delattr(object, "name")" when name is a keyword or __debug__ (see pythonGetAttr()).
 **/
std::string pythonDelAttr(const std::string& object, const std::string& name);

/**
 * @brief Whether str is one Python identifier that is not a keyword (the rules of str.isidentifier()), e.g. a name
 * that is written into Python code as a variable or an attribute. Nothing is run. Takes the GIL; false if Python is
 * not initialized.
 **/
bool isPythonIdentifier(const std::string& str);

/**
 * @brief Whether str names a Python function: identifiers that are not keywords, joined with dots (e.g. "myCallback",
 * "myModule.myCallback"), with spaces or tabs around them at most. A text that is written into Python code as the
 * function of a call must pass it: anything else (an expression) would run. Nothing is run. Takes the GIL.
 **/
bool isPythonFunctionName(const std::string& str);

/**
 * @brief Returns str as a Python string literal, in double quotes, with its quotes, backslashes and non-printable
 * characters escaped, so that the literal evaluates to str. Use it to write a value, such as a file or directory
 * name, into Python source.
 **/
QString pythonStringLiteral(const QString& str);

/**
 * @brief The objects of the Python API (Effect, Param, ItemBase, Track...) refuse every use once their node is deleted
 * (Node::isDeleted(): kept only for undo): this sets RuntimeError("Node <name> was deleted") and returns true if node is
 * deleted, or if it is null and nullIsDestroyed (the Effect of a destroyed node). The caller returns a dummy value,
 * which the binding drops, as for a deleted parameter (see knobOrRaise() in PyParameter.cpp). The node of a running
 * callback (Node::CallbackUsesNode_RAII: its beforeNodeRemoval callback), or the deleted Group being removed that
 * contains it, and every node inside it, are not checked, so that the callback can read them. The GIL must be held.
 **/
bool raiseIfNodeDeleted(const Node* node, bool nullIsDestroyed = false);

/**
 * @brief The functions of the Python API that edit the graph (create, delete, connect or rename nodes, edit their user
 * parameters...) or the project run on the main thread only, since other threads (the renders) use the graph: this
 * sets RuntimeError("<function> must be called from the main thread") and returns true on another thread (e.g. in a
 * render callback). later: the function that queues the edit to the main thread instead (e.g. "Effect.destroyLater()"),
 * named in the message, or null. The GIL must be held.
 **/
bool raiseIfNotMainThread(const char* function, const char* later = nullptr);

bool getGroupInfos(const std::string& modulePath,
                   const std::string& pythonModule,
                   std::string* pluginID,
                   std::string* pluginLabel,
                   std::string* iconFilePath,
                   std::string* grouping,
                   std::string* description,
                   bool* isToolset,
                   unsigned int* version);

// Does not work for functions with var args. With nameOnly (a callback read from a file that Natron 2.6 or later saved,
// KnobString::isCallbackNameOnly()), pyFunc must be a function name (isPythonFunctionName()), or nothing runs. Otherwise
// it is evaluated as Natron 2.5 did, and may be any expression that gives a function, such as handlers['cb'].
void getFunctionArguments(const std::string& pyFunc, std::string* error, std::vector<std::string>* args, bool nameOnly);

// The text of a Python script file: UTF-8, whatever the locale, without the byte order mark that some editors
// (Windows Notepad) write, which Python would refuse in the middle of a script
QString decodeScriptFile(const QByteArray& contents);

// getAttrRecursive() is declared in Engine/PythonObjectRef.h
} // namespace NATRON_PYTHON_NAMESPACE

// #define DEBUG_PYTHON_GIL // to debug Python GIL issues

/**
 * @brief Small helper class to use as RAII to hold the GIL (Global Interpreter Lock) before calling ANY Python code.
 **/
class PythonGILLocker
{
    // Follow https://web.archive.org/web/20150918224620/http://wiki.blender.org/index.php/Dev:2.4/Source/Python/API/Threads
    PyGILState_STATE state;
    bool locked; // false if Python was not initialized
#ifdef DEBUG_PYTHON_GIL
    static QMap<QString, int> pythonCount;
#endif
public:
    PythonGILLocker();

    ~PythonGILLocker();

    PythonGILLocker(const PythonGILLocker&) = delete;
    PythonGILLocker& operator=(const PythonGILLocker&) = delete;
};

/**
 * @brief Small helper class to use as RAII to temporarily release the GIL (Global Interpreter Lock)
 * while this thread waits for other threads that may run Python (renders, previews, trackers...).
 * If this thread holds the GIL, it is released with PyEval_SaveThread() and taken again with
 * PyEval_RestoreThread(). Otherwise (no Python, or a thread without the GIL), this does nothing.
 * No Python API may be called while it exists, except through a PythonGILLocker.
 **/
class PythonGILUnlocker
{
    PyThreadState* _state = nullptr; // nullptr if the GIL was not released
public:
    PythonGILUnlocker();

    ~PythonGILUnlocker();

    PythonGILUnlocker(const PythonGILUnlocker&) = delete;
    PythonGILUnlocker& operator=(const PythonGILUnlocker&) = delete;
};

NATRON_NAMESPACE_EXIT


#endif // Engine_AppManager_h

