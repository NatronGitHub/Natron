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

#ifndef Engine_AppManagerPrivate_h
#define Engine_AppManagerPrivate_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include <atomic>

#include "Global/Macros.h"

#include <list>
#include <string>
#include <vector>
#include <map>
#include <set>

#include <condition_variable>
#include <mutex>
#include <thread>

#include <QtGlobal> // for Q_OS_*
#include <QMutex>
#include <QString>
#include <QAtomicInt>
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>



#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppManager.h"
#include "Engine/Cache.h"
#include "Engine/FrameEntry.h"
#include "Engine/Image.h"
#include "Engine/GPUContextPool.h"
#include "Engine/GPURender.h"
#include "Engine/GenericSchedulerThreadWatcher.h"
#include "Engine/MemoryPressure.h"
#include "Engine/TLSHolder.h"

#include "Engine/EngineFwd.h"
#include "Global/FloatingPointExceptions.h"

NATRON_NAMESPACE_ENTER

struct AppManagerPrivate
{
    Q_DECLARE_TR_FUNCTIONS(AppManagerPrivate)

public:
    typedef Cache<Image> ImageCache;
    typedef std::shared_ptr<ImageCache> ImageCachePtr;
    typedef Cache<FrameEntry> FrameEntryCache;
    typedef std::shared_ptr<FrameEntryCache> FrameEntryCachePtr;

#ifdef DEBUG
    // Test mode, debug builds: no trapped floating point exception, in the main thread (which main()
    // enables) or in the threads that trap them (trapping_disabled()). Mesa llvmpipe's threads inherit
    // the floating point environment of the thread that starts them (a context creation, the first draw
    // or shader compilation), and their JIT-compiled shaders raise exceptions (SIGFPE). The first
    // member, so that it is destroyed last.
    std::unique_ptr<boost_adaptbx::floating_point::no_exception_trapping> testModeNoTrap;
#endif
    AppTLS globalTLS;
    AppManager::AppTypeEnum _appType; //< the type of app
    // protects _appInstances, _topLevelInstanceID and _internalInstanceIDs (_availableID is main thread only)
    mutable QMutex _appInstancesMutex;
    std::vector<AppInstancePtr> _appInstances GUARDED_BY(_appInstancesMutex); //< the instances mapped against their ID
    int _availableID; //< the ID for the next instance
    int _topLevelInstanceID GUARDED_BY(_appInstancesMutex); //< the top level app ID
    std::set<int> _internalInstanceIDs GUARDED_BY(_appInstancesMutex); //< internal instances (a Precomp node's, see newBackgroundInstance()), never top-level
    SettingsPtr _settings; //< app settings
    std::vector<Format> _formats; //<a list of the "base" formats available in the application
    PluginsMap _plugins; //< list of the plugins
    // The plug-ins of an ID and version that are not in _plugins (AppManager::registerPlugin()): those that a
    // registration replaced, whose nodes may still use them, and those registered after the one that is kept. Deleted
    // with the others.
    std::list<Plugin*> _unusedPlugins;
    IOPluginsMap readerPlugins; // for all reader plug-ins which are best suited for each format
    IOPluginsMap writerPlugins; // for all writer plug-ins which are best suited for each format
    std::unique_ptr<OfxHost> ofxHost; //< OpenFX host
    std::unique_ptr<KnobFactory> _knobFactory; //< knob maker
    ImageCachePtr _nodeCache; //< Images cache
    ImageCachePtr _diskCache; //< Images disk cache (used by DiskCache nodes)
    FrameEntryCachePtr _viewerCache; //< Viewer textures cache
    std::unique_ptr<MemoryPressureMonitor> memoryPressureMonitor; //< trims _nodeCache when the system is short of memory
    // The cache IDs of the live nodes of all the projects, and those of the destroyed nodes that no node may get,
    // protected by cacheIDsMutex (see AppManager::reserveCacheID())
    QMutex cacheIDsMutex;
    std::set<std::string> liveCacheIDs GUARDED_BY(cacheIDsMutex);
    std::set<std::string> retiredCacheIDs GUARDED_BY(cacheIDsMutex);
    // protects diskCachesLocation and diskCachesInstanceFile
    mutable QMutex diskCachesLocationMutex;
    QString diskCachesLocation GUARDED_BY(diskCachesLocationMutex);
    // --cache-dir (#2276): set before the first refreshDiskCacheLocation()
    QString cacheDirOption;
    // The file that tells the other Natron processes that this one uses the disk caches in diskCachesLocation
    // (see AppManager::isDiskCacheUsedByAnotherProcess()), protected by diskCachesLocationMutex
    std::unique_ptr<QFile> diskCachesInstanceFile GUARDED_BY(diskCachesLocationMutex);
    // A thread touches diskCachesInstanceFile every diskCachesInstanceFileTouchMs: on a network file system, the other
    // hosts consider it stale if it is not touched. It is a thread because NatronRenderer and the background renders
    // never run an event loop (the main thread blocks while rendering), so a QTimer would never fire there.
    std::thread diskCachesInstanceFileToucher;
    // protects the two members below (diskCachesInstanceFileToucherCond); released while the thread touches the file
    std::mutex diskCachesInstanceFileToucherMutex;
    std::condition_variable diskCachesInstanceFileToucherCond;
    bool diskCachesInstanceFileToucherMustQuit; // protected by diskCachesInstanceFileToucherMutex
    int diskCachesInstanceFileTouchMs; // protected by diskCachesInstanceFileToucherMutex

    void startDiskCachesInstanceFileToucher();
    void touchDiskCachesInstanceFile();
    std::unique_ptr<ProcessInputChannel> _backgroundIPC; //< object used to communicate with the main app
    //if this app is background, see the ProcessInputChannel def
    bool _loaded; //< true when the first instance is completely loaded.
    bool dialogsDisabled; //< --no-dialogs was given
    std::optional<MissingPluginsActionEnum> missingPluginsAction; //< --missing-plugins
    std::atomic<bool> quitRequested; //< natron.quit() was called
    std::atomic<int> requestedExitCode; //< the exit code given to natron.quit()
    std::atomic<bool> backgroundRenderFailed; //< a render failed in background mode
    bool interpreterScriptFailed; //< the script of the -t option is missing or raised an exception
    std::atomic<int> nestedEventLoops; //< see AppManager::NestedEventLoopRAII
    bool pythonInterpreterRunning; //< Py_Main() of the -t option is running
    QString _binaryPath; //< the path to the application's binary
    U64 _nodesGlobalMemoryUse; //< how much memory all the nodes are using (besides the cache)
    mutable QMutex errorLogMutex; //< protects errorLog
    std::list<LogEntry> errorLog GUARDED_BY(errorLogMutex);
    size_t maxCacheFiles; //< the maximum number of files the application can open for caching. This is the hard limit * 0.9
    size_t currentCacheFilesCount GUARDED_BY(currentCacheFilesCountMutex); //< the number of cache files currently opened in the application
    mutable QMutex currentCacheFilesCountMutex; //< protects currentCacheFilesCount
    std::string currentOCIOConfigPath; //< the currentOCIO config path
    bool ocioConfigUsedByPlugins GUARDED_BY(ocioConfigOfPluginsMutex) = false; //< see AppManager::isOCIOConfigUsedByPlugins()
    QString ocioConfigOfPlugins GUARDED_BY(ocioConfigOfPluginsMutex); //< see AppManager::isOCIOConfigUsedByPlugins()
    mutable QMutex ocioConfigOfPluginsMutex; //< protects ocioConfigUsedByPlugins and ocioConfigOfPlugins
    int idealThreadCount; // return value of QThread::idealThreadCount() cached here
    int nThreadsToRender GUARDED_BY(nThreadsMutex); // the value held by the corresponding Knob in the Settings, stored here for faster access (3 RW lock vs 1 mutex here)
    int nThreadsPerEffect GUARDED_BY(nThreadsMutex); // the value held by the corresponding Knob in the Settings, stored here for faster access (3 RW lock vs 1 mutex here)
    bool useThreadPool GUARDED_BY(nThreadsMutex); // whether the multi-thread suite should use the global thread pool (of QtConcurrent) or not
    mutable QMutex nThreadsMutex; // protects nThreadsToRender & nThreadsPerEffect & useThreadPool

    //The idea here is to keep track of the number of threads launched by Natron (except the ones of the global thread pool of QtConcurrent)
    //So that we can properly have an estimation of how much the cores of the CPU are used.
    //This method has advantages and drawbacks:
    // Advantages:
    // - This is quick and fast
    // - This very well describes the render activity of Natron
    //
    // Disadvantages:
    // - This only takes into account the current Natron process and disregard completely CPU activity.
    // - We might count a thread that is actually waiting in a mutex as a running thread
    // Another method could be to analyse all cores running, but this is way more expensive and would impair performances.
    QAtomicInt runningThreadsCount;

    // ~AppManager runs: it does what AppManager::cleanUpAtPythonExit() would do itself, in its own order (#1557)
    bool destroying;

    // GUI test mode (--test)
    bool testMode;
    std::unique_ptr<QTemporaryDir> testSettingsDir; // test mode: the settings of this run (removed at exit)

    ///Python needs wide strings as from Python 3.x onwards everything is unicode based
#if PY_MAJOR_VERSION >= 3
    // Python 3
    std::vector<wchar_t*> commandLineArgsWideOriginal; // must be free'd on exit
    std::vector<wchar_t*> commandLineArgsWide; // a copy of the above, may be modified
#endif
    std::vector<char*> commandLineArgsUtf8Original; // must be free'd on exit
    std::vector<char*> commandLineArgsUtf8; // a copy of the above, may be modified

    //  QCoreApplication will hold a reference to that int until QCoreApplication destructor is invoked.
    //  Thus ensure that the QCoreApplication is destroyed before AppManager itself
    int nArgs;

    PyObject* mainModule;
    PyThreadState* mainThreadState;

#ifdef Q_OS_WIN32
    //On Windows only, track the UNC path we came across because the WIN32 API does not provide any function to map
    //from UNC path to path with drive letter.
    std::map<QChar, QString> uncPathMapping;
#endif

    // Copy of the setting knob for faster access from OfxImage constructor
    bool pluginsUseInputImageCopyToRender;

    // The directories added by natron.appendToNatronPath() (e.g. in init.py): searched for PyPlugs in this session
    // only, after the "PyPlugs search path" of the preferences (#1271)
    QStringList sessionPyPlugsPaths GUARDED_BY(sessionPyPlugsPathsMutex);
    QStringList pyPlugsPathsAddedAfterStartup GUARDED_BY(sessionPyPlugsPathsMutex); // those of sessionPyPlugsPaths that the next start won't have
    bool pyPlugsSearched GUARDED_BY(sessionPyPlugsPathsMutex) = false; // loadPythonGroups() has collected the PyPlugs (guarded by sessionPyPlugsPathsMutex)
    // protects sessionPyPlugsPaths, pyPlugsPathsAddedAfterStartup and pyPlugsSearched
    mutable QMutex sessionPyPlugsPathsMutex;

    // True if we can use OpenGL
    struct OpenGLRequirementsData
    {
        QString error;
        bool hasRequirements;

        OpenGLRequirementsData()
        : error()
        , hasRequirements(false)
        {

        }
    };
    std::map<OpenGLRequirementsTypeEnum, OpenGLRequirementsData> glRequirements GUARDED_BY(openGLFunctionsMutex);
    bool glHasTextureFloat GUARDED_BY(openGLFunctionsMutex);
    bool hasInitializedOpenGLFunctions GUARDED_BY(openGLFunctionsMutex);
    // protects hasInitializedOpenGLFunctions, glRequirements and glHasTextureFloat (initGl() runs under it)
    mutable QMutex openGLFunctionsMutex;

    AppManager::OpenGLFunctionLoader openGLFunctionLoader;
    AppManager::OpenGLContextSaver openGLContextSaver;

    std::unique_ptr<GPUContextPool> renderingContextPool;
    /// reports the renders that still run after their abort; stopped first in ~AppManager
    std::unique_ptr<AbortedRenderWatchdog> abortedRenderWatchdog;
    /// the GPU APIs of this build (GPURender.h), by GPUApi; OpenGL's is renderingContextPool's
    std::array<std::unique_ptr<GPUApiBackend>, 4> gpuBackends;
    std::unique_ptr<QCoreApplication> _qApp;

public:
    AppManagerPrivate();

    ~AppManagerPrivate();

    void initProcessInputChannel(const QString & mainProcessServerName);

    void loadBuiltinFormats();

    void saveCaches();

    void restoreCaches();

    static void addOpenGLRequirementsString(QString& str, OpenGLRequirementsTypeEnum type);

    /**
     * @brief The Windows advice of the viewer's OpenGL requirements message: how to turn on the software OpenGL
     * renderer of the Natron folder natronDir (the parent of bin), from what that folder contains: the renderer's
     * DLLs in bin\mesa, if the package has one, the ones already copied to bin, and Setup.exe's uninstaller
     * unins000.exe, which tells a Setup.exe installation from the portable zip.
     **/
    static QString softwareOpenGLAdvice(const QString& natronDir);

    bool checkForCacheDiskStructure(const QString & cachePath, bool isTiled);

    void cleanUpCacheDiskStructure(const QString & cachePath, bool isTiled);

    /**
     * @brief Called on startup to initialize the max opened files
     **/
    void setMaxCacheFiles();

    Plugin* findPluginById(const QString& oldId, int major, int minor) const;

    void declareSettingsToPython();

    /// loads glad from the current context (the viewer's OpenGL), and checks the viewer's requirements
    void initGl() REQUIRES(openGLFunctionsMutex);

    /// lists the OpenGL renderers and checks the rendering requirements (once, at startup, before the plug-in scan)
    void probeOpenGLRendering();
    void probeGPUApis();

    void tearDownGL();

    void setViewerCacheTileSize();

    // creates memoryPressureMonitor, once _nodeCache exists, and starts its thread
    void startMemoryPressureMonitor();

    void handleCommandLineArgs(int argc, char** argv);
    void handleCommandLineArgsW(int argc, wchar_t** argv);

    void copyUtf8ArgsToMembers(const std::vector<std::string>& utf8Args);
};

NATRON_NAMESPACE_EXIT

#endif // Engine_AppManagerPrivate_h

