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

#include "Project.h"

#include <fstream>
#include <algorithm> // min, max, sort
#include <functional>
#include <mutex>
#include <optional>
#include <ios>
#include <limits>
#include <ostream>
#include <set>
#include <sstream>
#include <utility>
#include <streambuf>
#include <vector>
#include <cstdlib> // strtoul
#include <cerrno> // errno
#include <cassert>
#include <cmath> // isfinite
#include <cctype> // isalpha, isalnum
#include <cstring> // memcmp
#include <stdexcept>

#ifdef __NATRON_WIN32__
#include <stdio.h> //for _snprintf
#include <windows.h> //for GetUserName
#include <Lmcons.h> //for UNLEN
#define snprintf _snprintf
#elif defined(__NATRON_UNIX__)
#include <pwd.h> //for getpwuid
#include <unistd.h> //for getuid
#endif


#include <QCoreApplication>
#include <QDateTime>
#include <QTimer>
#include <QTimeZone>
#include <QThread>
#include <QDir>
#include <QDirIterator>
#include <QSaveFile>
#include <QFileInfo>
#include <QDebug>
#include <QTextStream>
#include <QHostInfo>
#include <QRegularExpression>
#include <QtConcurrentRun> // QtConcurrent

#include <ofxhXml.h> // OFX::XML::escape

#include "Global/StrUtils.h"
#include "Global/FStreamsSupport.h"
#ifdef DEBUG
#include "Global/FloatingPointExceptions.h"
#endif

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/BezierCPSerialization.h"
#include "Engine/EffectInstance.h"
#include "Engine/FormatSerialization.h"
#include "Engine/Hash64.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/LogEntry.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeGroupSerialization.h"
#include "Engine/NodeGuiSerialization.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/OutputSchedulerThread.h"
#include "Engine/Plugin.h"
#include "Engine/PortableBinaryArchive.h"
#include "Engine/ProjectGuiSerialization.h"
#include "Engine/ProjectLoadReport.h"
#include "Engine/ProjectPrivate.h"
#include "Engine/ProjectSerialization.h"
#include "Engine/ReadNode.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoDrawableItem.h"
#include "Engine/WriteNode.h"
#include "Engine/RectDSerialization.h"
#include "Engine/RectISerialization.h"
#include "Engine/RotoLayer.h"
#include "Engine/SavedPaths.h"
#include "Engine/Settings.h"
#include "Engine/StandardPaths.h"
#include "Engine/ViewerInstance.h"
#include "Engine/ViewIdx.h"

NATRON_NAMESPACE_ENTER

using std::cout; using std::endl;
using std::make_pair;


static std::string
getUserName()
{
#ifdef __NATRON_WIN32__
    wchar_t user_name[UNLEN + 1];
    DWORD user_name_size = UNLEN + 1; // a count of characters, not bytes
    std::string accountName;
    if ( GetUserNameW(user_name, &user_name_size) ) {
        accountName = StrUtils::utf16_to_utf8( std::wstring(user_name) );
    }

    // in UTF-16, as the account name: getenv() would give the ANSI code page
    const wchar_t* envUserName = _wgetenv(L"USERNAME");
    const std::string envName = envUserName ? StrUtils::utf16_to_utf8( std::wstring(envUserName) ) : std::string();

    return Project::chooseUserName( { accountName.c_str(), envName.c_str() }, "unknown" );
#elif defined(__NATRON_UNIX__)
    const uid_t uid = getuid();
    const struct passwd* passwd = getpwuid(uid); // null when uid has no entry in the password database

    return Project::chooseUserName( { passwd ? passwd->pw_name : nullptr, std::getenv("USER"), std::getenv("LOGNAME") },
                                    std::to_string( static_cast<unsigned long>(uid) ) );
#endif
}

static std::string
generateGUIUserName()
{
    return getUserName() + '@' + QHostInfo::localHostName().toStdString();
}

static std::string
generateUserFriendlyNatronVersionName()
{
    std::string ret(NATRON_APPLICATION_NAME);

    ret.append(" v");
    ret.append(NATRON_VERSION_STRING);
    const std::string status(NATRON_DEVELOPMENT_STATUS);
    ret.append(" " NATRON_DEVELOPMENT_STATUS);
    if (status == NATRON_DEVELOPMENT_RELEASE_CANDIDATE) {
        ret.append( QString::number(NATRON_BUILD_NUMBER).toStdString() );
    }

    return ret;
}


Project::Project(const AppInstancePtr& appInstance)
    : KnobHolder(appInstance)
    , NodeCollection(appInstance)
    , _imp( new ProjectPrivate(this) )
{
    QObject::connect( _imp->autoSaveTimer.get(), SIGNAL(timeout()), this, SLOT(onAutoSaveTimerTriggered()) );
}


// make_shared enabler (because make_shared needs access to the private constructor)
// see https://stackoverflow.com/a/20961251/2607517
struct Project::MakeSharedEnabler: public Project
{
    MakeSharedEnabler(const AppInstancePtr& appInstance) : Project(appInstance) {
    }
};


ProjectPtr
Project::create(const AppInstancePtr& appInstance)
{
    return std::make_shared<Project::MakeSharedEnabler>(appInstance);
}


Project::~Project()
{
    ///wait for all autosaves to finish
    for (std::list<std::shared_ptr<QFutureWatcher<void> > >::iterator it = _imp->autoSaveFutures.begin(); it != _imp->autoSaveFutures.end(); ++it) {
        (*it)->waitForFinished();
    }

    ///Don't clear autosaves if the program is shutting down by user request.
    ///Even if the user replied she/he didn't want to save the current work, we keep an autosave of it.
    //removeAutoSaves();
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

class LoadProjectSplashScreen_RAII
{
    AppInstanceWPtr app;

public:

    LoadProjectSplashScreen_RAII(const AppInstancePtr& app,
                                 const QString& filename)
        : app(app)
    {
        if (app) {
            app->createLoadProjectSplashScreen(filename);
        }
    }

    ~LoadProjectSplashScreen_RAII()
    {
        AppInstancePtr a = app.lock();

        if (a) {
            a->closeLoadProjectSplashScreen();
        }
    }
};

NATRON_NAMESPACE_ANONYMOUS_EXIT

NATRON_NAMESPACE_ANONYMOUS_ENTER
// A binary project of a more recent layout (NATRON_PROJECT_BINARY_VERSION): reported as is, not as a damaged file.
class ProjectTooRecentError
    : public std::runtime_error
{
public:
    explicit ProjectTooRecentError(const std::string& what)
        : std::runtime_error(what)
    {
    }
};
NATRON_NAMESPACE_ANONYMOUS_EXIT

// The number of bytes read by detectFileFormat(): enough for a byte order mark, some white space and "<?xml".
#define kProjectFileFormatHeaderSize 64

// The layout of a binary project file. Version 1: the Boost archive header, this version, the format of the
// project (different from binary for an auto-save, see ProjectFileFormatEnum), then the same contents as a
// text project: Background_project, Project and, unless Background_project is true, ProjectGui.
#define NATRON_PROJECT_BINARY_VERSION 1

ProjectFileFormatEnum
Project::detectFileFormat(const char* data,
                          std::size_t size)
{
    // portable binary archive (see PortableBinaryOArchive::init())
    if ( (size >= NATRON_PORTABLE_BINARY_ARCHIVE_MAGIC_SIZE) &&
         (std::memcmp(data, NATRON_PORTABLE_BINARY_ARCHIVE_MAGIC, NATRON_PORTABLE_BINARY_ARCHIVE_MAGIC_SIZE) == 0) ) {
        return eProjectFileFormatBinary;
    }
    // XML: optional UTF-8 byte order mark, optional white space, then "<?xml"
    std::size_t i = 0;
    if ( (size >= 3) && ( (unsigned char)data[0] == 0xEF ) && ( (unsigned char)data[1] == 0xBB ) && ( (unsigned char)data[2] == 0xBF ) ) {
        i = 3;
    }
    while ( i < size && (data[i] == ' ' || data[i] == '\t' || data[i] == '\r' || data[i] == '\n') ) {
        ++i;
    }
    if ( (size - i >= 5) && (std::memcmp(data + i, "<?xml", 5) == 0) ) {
        return eProjectFileFormatText;
    }

    return eProjectFileFormatNone;
}

ProjectFileFormatEnum
Project::detectFileFormat(const QString& filePath)
{
    QFile f(filePath);

    if ( !f.open(QIODevice::ReadOnly) ) {
        return eProjectFileFormatNone;
    }
    const QByteArray header = f.read(kProjectFileFormatHeaderSize);

    return detectFileFormat( header.constData(), (std::size_t)header.size() );
}

bool
Project::isPythonProjectFile(const QString& filePath)
{
    QFile f(filePath);

    if ( !f.open(QIODevice::ReadOnly) ) {
        return false;
    }
    // exportToPython() writes the magic line after the coding line, which must be the first or the second line
    // (PEP 263). A PyPlug has NATRON_PYPLUG_MAGIC instead.
    for (int i = 0; i < 2 && !f.atEnd(); ++i) {
        if ( f.readLine(256).trimmed() == QByteArray(NATRON_PROJECT_PYTHON_MAGIC) ) {
            return true;
        }
    }

    return false;
}

std::string
Project::chooseUserName(const std::vector<const char*>& candidates,
                        const std::string& lastResort)
{
    for (const char * name : candidates) {
        if (name && name[0] != '\0') {
            return name;
        }
    }

    return lastResort;
}

bool
Project::hasPythonFileExtension(const QString& filePath)
{
    return QFileInfo(filePath).suffix().compare(QString::fromUtf8(NATRON_PYTHON_FILE_EXT), Qt::CaseInsensitive) == 0;
}

bool
Project::hasProjectFileExtension(const QString& filePath)
{
    return QFileInfo(filePath).suffix().compare(QString::fromUtf8(NATRON_PROJECT_FILE_EXT), Qt::CaseInsensitive) == 0;
}

bool
Project::isProjectFile(const QString& filePath)
{
    return hasProjectFileExtension(filePath) || ( hasPythonFileExtension(filePath) && isPythonProjectFile(filePath) );
}

// The suffix of the auto-saves, after ".ntp". Binary auto-saves don't use the ".autosave" suffix of
// Natron 2.5 and earlier, which would offer to restore them and fail to load them (see findAutoSaveSuffix()).
#define kAutoSaveSuffixText ".autosave"
#define kAutoSaveSuffixBinary ".binautosave"

int
Project::findAutoSaveSuffix(const QString& fileName,
                            int* suffixSize,
                            int* projectNameSize)
{
    // a Python project (eProjectFileFormatPython) is a .py file, and only has binary auto-saves
    const QString pyExt = QString::fromUtf8("." NATRON_PYTHON_FILE_EXT);
    const QString ntpExt = QLatin1Char('.') + QString::fromUtf8(NATRON_PROJECT_FILE_EXT);
    const std::pair<QString, const char*> patterns[] = {
        { ntpExt, kAutoSaveSuffixBinary }, { ntpExt, kAutoSaveSuffixText }, { pyExt, kAutoSaveSuffixBinary }
    };

    for (const std::pair<QString, const char * >& pattern : patterns) {
        const QString& ext = pattern.first;
        const QString suffixStr = QString::fromUtf8(pattern.second);
        int pos = fileName.indexOf(ext + suffixStr);
        if (pos != -1) {
            // The suffix ends the name, or is followed by the time hash of an untitled project (".<digits>").
            // Not, for example, by the ".XXXXXX" of the temporary file QSaveFile writes next to the auto-save
            // (see saveProjectInternal()): one left by a crash must not be offered for restoration.
            const int end = pos + ext.size() + suffixStr.size();
            if ( end < fileName.size() ) {
                bool isTimeHash = ( fileName.at(end) == QLatin1Char('.') ) && (end + 1 < fileName.size());
                for (int i = end + 1; isTimeHash && i < fileName.size(); ++i) {
                    isTimeHash = ( fileName.at(i) >= QLatin1Char('0') ) && ( fileName.at(i) <= QLatin1Char('9') );
                }
                if (!isTimeHash) {
                    continue;
                }
            }
            if (suffixSize) {
                *suffixSize = suffixStr.size();
            }
            if (projectNameSize) {
                *projectNameSize = pos + ext.size();
            }

            return pos;
        }
    }

    return -1;
}

ProjectFileFormatEnum
Project::getFileFormat() const
{
    QMutexLocker l(&_imp->projectLock);

    return _imp->fileFormat;
}

ProjectFileFormatEnum
Project::getFileFormatForSave() const
{
    ProjectFileFormatEnum format = getFileFormat();

    if (format == eProjectFileFormatNone) {
        format = appPTR->getCurrentSettings()->saveAsBinary() ? eProjectFileFormatBinary : eProjectFileFormatText;
    }

    return format;
}

ProjectFileFormatEnum
Project::getFileFormatForSave(const QString& fileName,
                              ProjectFileFormatEnum format) const
{
    if (format != eProjectFileFormatNone) {
        return format;
    }
    if ( hasPythonFileExtension(fileName) ) {
        return eProjectFileFormatPython;
    }
    if ( hasProjectFileExtension(fileName) ) {
        const ProjectFileFormatEnum current = getFileFormat();
        if ( (current == eProjectFileFormatText) || (current == eProjectFileFormatBinary) ) {
            return current;
        }

        return appPTR->getCurrentSettings()->saveAsBinary() ? eProjectFileFormatBinary : eProjectFileFormatText;
    }

    return getFileFormatForSave();
}

void
Project::setFileFormat(ProjectFileFormatEnum format)
{
    QMutexLocker l(&_imp->projectLock);

    _imp->fileFormat = format;
}

bool
Project::fileHasGuiData() const
{
    QMutexLocker l(&_imp->projectLock);

    return _imp->fileHasGuiData;
}

void
Project::onGuiDataSet()
{
    if (_imp->runningPythonProjectScript) {
        _imp->pythonProjectSetGuiData = true;
    }
}

bool
Project::hasGuiDataFromCode() const
{
    return _imp->guiDataLoadedFromCode;
}

void
Project::loadGuiData(const std::shared_ptr<ProjectGuiSerialization>& obj)
{
    assert(obj);
    // once per project (see hasGuiDataFromCode()): a second restore would add its histograms and Python panels again
    assert(!_imp->guiDataLoadedFromCode);
    _imp->guiDataLoadedFromCode = true;
    onGuiDataSet();
    if ( getApp()->isBackground() ) {
        // the nodes keep their own GUI data (a Python project sets them with the nodes)
        assert( obj->getSerializedNodesGui().empty() );
        _imp->guiDataWithoutGui = obj;
    } else {
        getApp()->loadProjectGui(*obj);
    }
}

NATRON_NAMESPACE_ANONYMOUS_ENTER
// In background mode, gives the GUI data of the nodes of a project file (the entries of its ProjectGui part, see
// ProjectGui::load()) to the nodes, or to the groups that keep the Viewers. The entries of the nodes that weren't
// created are dropped, as the GUI does.
void
restoreNodesGuiDataWithoutGui(Project& project,
                              const std::list<NodeGuiSerializationPtr>& nodesGui)
{
    for (std::list<NodeGuiSerializationPtr>::const_iterator it = nodesGui.begin(); it != nodesGui.end(); ++it) {
        const std::string& name = (*it)->getFullySpecifiedName();
        NodePtr node = project.getNodeByFullySpecifiedName(name);
        if (node) {
            node->setGuiDataWithoutGui(**it);
        } else {
            // a Viewer, kept by its group (see NodeCollection::addViewerWithoutGui())
            const std::size_t dot = name.rfind('.');
            NodeCollection* collection = &project;
            if (dot != std::string::npos) {
                NodePtr groupNode = project.getNodeByFullySpecifiedName( name.substr(0, dot) );
                collection = groupNode ? groupNode->isEffectGroup() : 0;
            }
            if (collection) {
                collection->setViewerWithoutGuiData( (dot == std::string::npos) ? name : name.substr(dot + 1), **it );
            }
        }
        restoreNodesGuiDataWithoutGui( project, (*it)->getChildren() );
    }
}

// The GUI data of the nodes of collection, for a save in background mode: the inverse of
// restoreNodesGuiDataWithoutGui(), with the names the nodes have now, as ProjectGuiSerialization::initialize() saves them.
std::list<NodeGuiSerializationPtr>
getNodesGuiDataWithoutGui(const NodeCollection& collection)
{
    std::list<NodeGuiSerializationPtr> ret;
    NodesList nodes;

    collection.getActiveNodes(&nodes);
    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        // the nodes that the project file has (see NodeCollectionSerialization::initialize())
        if ( (*it)->getParentMultiInstance() || !(*it)->isPartOfProject() ) {
            continue;
        }
        std::list<NodeGuiSerializationPtr> children;
        const NodeGroup* isGroup = (*it)->isEffectGroup();
        // the nodes of every Group, those of a PyPlug made by its installed script included, as the GUI saves them
        // (NodeGuiSerialization::initialize()): a Python project, which makes every PyPlug node from its saved Group,
        // sets their positions, and saves them (#3036)
        if (isGroup) {
            children = getNodesGuiDataWithoutGui(*isGroup);
        }
        NodeGuiSerializationPtr data = (*it)->getGuiDataWithoutGui();
        if (data) {
            data->setFullySpecifiedName( (*it)->getFullyQualifiedName() );
            // the GUI saves the current state (NodeGuiSerialization::initialize()), and sets it from the file
            data->setPreviewEnabled( (*it)->isPreviewEnabled() );
            if ( !data->colorWasFound() ) {
                // the file always has a colour, which the GUI sets if it isn't the default one
                double r, g, b;
                (*it)->getDefaultColor(&r, &g, &b);
                data->setColor( static_cast<float>(r), static_cast<float>(g), static_cast<float>(b) );
            }
            data->setChildren(children);
            ret.push_back(data);
        } else {
            // the GUI finds the nodes by their fully qualified name, also outside of their group's entry
            ret.insert( ret.end(), children.begin(), children.end() );
        }
    }
    const std::list<NodeGuiSerializationPtr> viewers = collection.getViewersWithoutGuiData();
    ret.insert( ret.end(), viewers.begin(), viewers.end() );

    return ret;
}
NATRON_NAMESPACE_ANONYMOUS_EXIT

bool
Project::fileLoadedWithErrors() const
{
    QMutexLocker l(&_imp->projectLock);

    return _imp->fileLoadedWithErrors;
}

void
Project::setFileLoadedWithErrors()
{
    QMutexLocker l(&_imp->projectLock);

    _imp->fileLoadedWithErrors = true;
}

void
Project::forgetLoadedAutoSave()
{
    QMutexLocker k(&_imp->projectLock);

    // the auto-save that the failed load used (loadProjectImpl()) is not this project's: removeLastAutosave() (the
    // next auto-save, quitting, discarding) must not delete it, it may be the user's crash recovery
    if ( !_imp->lastAutoSaveFilePath.isEmpty() ) {
        _imp->autoSavesWrittenBySession.erase( QDir::cleanPath(_imp->lastAutoSaveFilePath) );
    }
    _imp->lastAutoSaveFilePath.clear();
}

// message, followed by setAside on a line of its own if it isn't empty
static QString
withSetAside(const QString& message,
             const QString& setAside)
{
    return setAside.isEmpty() ? message : message + QLatin1Char('\n') + setAside;
}

// An auto-save that failed to restore is renamed <name>.failed (or <name>.failed<n> if that exists), which
// findAutoSaveSuffix() doesn't recognise: it is no longer offered at every start (#1744), and the user can still
// rename it back, e.g. after installing the plug-ins it needs. Returns the message for the user, or "" if
// autoSavePath is empty or doesn't exist.
static QString
setAsideFailedAutoSave(const QString& autoSavePath)
{
    if ( autoSavePath.isEmpty() || !QFile::exists(autoSavePath) ) {
        return QString();
    }
    QString target = autoSavePath + QString::fromUtf8(".failed");
    for (int i = 2; QFile::exists(target); ++i) {
        target = autoSavePath + QString::fromUtf8(".failed%1").arg(i);
    }
    if ( !QFile::rename(autoSavePath, target) ) {
        return Project::tr("The auto-save %1 could not be renamed: it will be offered again.").arg(autoSavePath);
    }

    return Project::tr("The auto-save %1 was renamed to %2: it is no longer offered for restoration.").arg(autoSavePath, target);
}

NATRON_NAMESPACE_ANONYMOUS_ENTER
// The folder of a project file given by a relative path (App.saveProjectAs("shots/p.ntp")), made absolute and clean,
// with its trailing separator: it is relative to the working directory, which may change, and it becomes the project's
// path and [Project]. No folder (App.saveProjectAs("p.ntp")) is the working directory if emptyIsWorkingDirectory
// (a save that is not an auto-save, which has no folder when the project has none).
QString
absoluteProjectFolder(const QString& path,
                      bool emptyIsWorkingDirectory)
{
    if ( path.isEmpty() ? !emptyIsWorkingDirectory : !QDir::isRelativePath(path) ) {
        return path;
    }
    // as written if it has ".." (hasParentFolderName()), which removing "name/.." as text could make another folder
    QString folder = QDir::current().absoluteFilePath(path);
    if ( !Project::hasParentFolderName( path.toStdString() ) ) {
        folder = QDir::cleanPath(folder);
    }
    if ( !folder.endsWith( QLatin1Char('/') ) ) {
        folder += QLatin1Char('/');
    }

    return folder;
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

bool
Project::loadProject(const QString & path,
                     const QString & name,
                     bool isUntitledAutosave,
                     bool attemptToLoadAutosave,
                     const std::optional<MissingPluginsActionEnum>& missingPluginsAction)
{
    return loadProjectImpl(path, name, isUntitledAutosave, attemptToLoadAutosave, false, missingPluginsAction);
}

bool
Project::restoreAutoSave(const QString & path,
                         const QString & autoSaveName)
{
    return loadProjectImpl(path, autoSaveName, false, false, true, std::nullopt);
}

bool
Project::loadProjectImpl(const QString & pathArg,
                         const QString & name,
                         bool isUntitledAutosave,
                         bool attemptToLoadAutosave,
                         bool isNamedAutoSave,
                         const std::optional<MissingPluginsActionEnum>& missingPluginsAction)
{
    const QString path = absoluteProjectFolder(pathArg, /*emptyIsWorkingDirectory=*/ false);

    reset(false, true);
    _imp->autoSaveDisabled = false;
    // read by ProjectPrivate::restoreFromSerialization()
    _imp->missingPluginsAction = missingPluginsAction;
    // the auto-save being restored, set aside if its load fails (setAsideFailedAutoSave())
    QString restoredAutoSave;
    // A load that failed with the error what (null if unknown). With keepLoaded, the project loaded so far stays
    // open, as after a load that succeeds (finishLoad()), without the keyframes that the PyPlugs of the load set on
    // other nodes (loadProjectInternal()); else nothing of it is kept. With failed, the error is shown and the
    // auto-save that was restored is set aside; else (the user cancelled the load) the error is only printed. A Viewer
    // is created in the GUI. Returns false, the result of the load.
    const auto loadFailed = [&](const char* what, bool keepLoaded, bool failed) {
        if (!keepLoaded) {
            reset(false, true);
        }
        forgetLoadedAutoSave();
        setFileLoadedWithErrors();
        if (keepLoaded) {
            _imp->showNatron25AlphaToColorIfOn();
            applyOcioConfigOfLoadedProject();
            dropKeyFramesOfNonAnimatingKnobs();
        }
        if (failed) {
            const QString message = what ? tr("Error while loading project: %1").arg( QString::fromUtf8(what) ) : tr("Unknown error while loading project.");
            Dialogs::errorDialog( tr("Project loader").toStdString(), withSetAside( message, setAsideFailedAutoSave(restoredAutoSave) ).toStdString() );
        } else {
            std::cerr << tr("Project loader").toStdString() << ": " << (what ? what : "") << std::endl;
        }
        if ( !getApp()->isBackground() ) {
            CreateNodeArgs args(PLUGINID_NATRON_VIEWER, shared_from_this() );
            args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
            args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
            getApp()->createNode(args);
        }

        return false;
    };

    try {
        QString realPath = path;
        StrUtils::ensureLastPathSeparator(realPath);
        QString realName = name;
        bool isAutoSave = isUntitledAutosave || isNamedAutoSave;
        if (isNamedAutoSave) {
            // as when the user chose to use the auto-save below
            QMutexLocker k(&_imp->projectLock);
            _imp->lastAutoSaveFilePath = realPath + realName;
        } else if ( !getApp()->isBackground() && !isUntitledAutosave && !appPTR->isTestMode() ) {
            // In test mode (--test), auto-saves are neither restored nor removed: they may be the user's.
            // In Gui mode, attempt to load an auto-save for this project if there's one.
            QString autosaveFileName;
            QStringList otherAutoSaves;
            // --no-dialogs: also an auto-save older than the project, which must not be overwritten either
            bool hasAutoSave = findAutoSaveForProject(realPath, name, &autosaveFileName, appPTR->isDialogsDisabled(), &otherAutoSaves);
            if ( hasAutoSave && appPTR->isDialogsDisabled() ) {
                // --no-dialogs: load the project itself, and keep its auto-save, which may be
                // the user's crash recovery: using it would delete it when quitting
                Dialogs::printDismissedDialog( tr("Auto-save").toStdString(),
                                               tr("A recent auto-save of %1 was found. It is not used, and kept.").arg(name).toStdString() );
                hasAutoSave = false;
                // The auto-saves of this project would overwrite it (<dir>/<name>.binautosave):
                // do not auto-save it in this session (see refreshAutoSaveDisabled())
                _imp->autoSaveDisabled = true;
            }
            if (hasAutoSave) {
                StandardButtonEnum ret = eStandardButtonNo;
                if (attemptToLoadAutosave) {
                    QString text = tr("A recent auto-save of %1 was found.\n"
                                      "Would you like to use it instead? "
                                      "Clicking No will remove this auto-save.").arg(name);
                    ret = Dialogs::questionDialog(tr("Auto-save").toStdString(),
                                                  text.toStdString(), false, StandardButtons(eStandardButtonYes | eStandardButtonNo),
                                                  eStandardButtonYes);
                }
                if ( (ret == eStandardButtonNo) || (ret == eStandardButtonEscape) ) {
                    QFile::remove(realPath + autosaveFileName);
                    // also an older auto-save in the other format (by 2.5, or by 2.6), more recent than the project
                    Q_FOREACH (const QString& other, otherAutoSaves) {
                        QFile::remove(realPath + other);
                    }
                } else {
                    realName = autosaveFileName;
                    isAutoSave = true;
                    {
                        QMutexLocker k(&_imp->projectLock);
                        _imp->lastAutoSaveFilePath = realPath + realName;
                        // the user chose to use it: this session owns it now
                        if ( appPTR->isDialogsDisabled() ) {
                            _imp->autoSavesWrittenBySession.insert( QDir::cleanPath(realPath + realName) );
                        }
                    }
                }
            }
        }

        if (isAutoSave) {
            restoredAutoSave = realPath + realName;
        }

        // A load that fails before the inputs are restored leaves the values that the plug-ins of the nodes made by
        // PyPlug scripts saw in their create instance action (Node::recordKnobsSeenByCreateInstance()): forgotten
        // when the load ends, whether it succeeds or fails, before the error handlers below run.
        struct ForgetKnobsSeenByCreateInstance
        {
            const Project* project;
            ~ForgetKnobsSeenByCreateInstance()
            {
                NodesList nodes;
                project->getNodes_recursive(nodes, false);
                for (const NodePtr& node : nodes) {
                    node->forgetKnobsSeenByCreateInstance();
                }
            }
        } forgetKnobsSeen{this};
        NodesRestoreStatus status;
        // the messages of the load, also those that don't set showErrorLog, e.g. a menu option that a plug-in no
        // longer has (#2072): the log is shown when the load wrote one (#2210). In background mode, every entry is
        // printed when it is written, and showErrorLog() prints only the entries not printed yet (none).
        std::list<LogEntry> log;
        appPTR->getErrorLog_mt_safe(&log);
        const std::size_t logSize = log.size();
        // A Python project runs its code: only a .py file, whose name says that it is a script, is run (#3061)
        const bool pythonContent = isPythonProjectFile(realPath + realName);
        if ( hasPythonFileExtension(realName) ) {
            if (!pythonContent) {
                // e.g. a script chosen in File > Open, which offers the Python projects
                throw std::invalid_argument( tr("%1 is not a %2 project file: it doesn't start with the \"%3\" header.")
                                             .arg( realPath + realName, QString::fromUtf8(NATRON_APPLICATION_NAME), QString::fromUtf8(NATRON_PROJECT_PYTHON_MAGIC) ).toStdString() );
            }
            // a project saved in eProjectFileFormatPython (its auto-saves are binary)
            status.pyPlugVersions = loadPythonProjectInternal(realPath, realName);
        } else if (pythonContent) {
            // e.g. a .ntp file that is a Python script: it is not run
            throw std::invalid_argument( tr("%1 is a Python script: it is not run, since a project saved as a Python script must have the .%2 extension.")
                                         .arg( realPath + realName, QString::fromUtf8(NATRON_PYTHON_FILE_EXT) ).toStdString() );
        } else {
            status = loadProjectInternal(realPath, realName, isAutoSave, isUntitledAutosave);
        }
        // Once the project is loaded and no longer counts as loading, for both formats: the plug-ins are told of the
        // values that the callback sets, which get new ages and render, it may save the project, and the nodes that
        // it creates are new nodes, not nodes of the file (#2703)
        _imp->runOnProjectLoadCallback();
        log.clear();
        appPTR->getErrorLog_mt_safe(&log);
        if ( status.showErrorLog || (log.size() > logSize) ) {
            appPTR->showErrorLog();
        }
        // the nodes that keep an older major of their plug-in than the newest installed one, and the PyPlugs of
        // another version than the installed one (#2951): named by the project, not by its auto-save
        getApp()->showPluginVersionsReport(realPath + name, status.pyPlugVersions);
    } catch (const MissingPluginsError & e) {
        // the project does not load: nothing of it is kept. If the user cancelled the load in the dialog that lists the
        // nodes, the auto-save didn't fail: it stays where it is and is offered again (e.g. after the user installs the
        // plug-ins).
        return loadFailed( e.what(), /*keepLoaded=*/false, /*failed=*/!e.isListShown() );
    } catch (const std::exception & e) {
        return loadFailed(e.what(), /*keepLoaded=*/true, /*failed=*/true);
    } catch (...) {
        return loadFailed(nullptr, /*keepLoaded=*/true, /*failed=*/true);
    }

    refreshViewersAndPreviews();

    return true;
} // loadProject

NodesRestoreStatus
Project::loadProjectInternal(const QString & path,
                             const QString & name,
                             bool isAutoSave,
                             bool isUntitledAutosave)
{
    // until finishLoad() has returned: the afterProjectLoad callback runs after it (loadProjectImpl())
    FlagSetter loadingProjectRAII(true, &_imp->isLoadingProject, &_imp->isLoadingProjectMutex);
    // the version of the project is read from the file, if it has one: otherwise it is unknown, hence older than 2.6
    // (isLoadingProjectOlderThan26()), not the version of the project loaded before in this instance
    getApp()->setProjectBeingLoadedInfo( ProjectBeingLoadedInfo() );
    QString filePath = path + name;
    std::cout << tr("Loading project: %1").arg(filePath).toStdString() << std::endl;

    if ( !QFile::exists(filePath) ) {
        throw std::invalid_argument( QString( filePath + QString::fromUtf8(" : no such file.") ).toStdString() );
    }

    NodesRestoreStatus ret;

    LoadProjectSplashScreen_RAII __raii_splashscreen__(getApp(), name);

    // Detect the format from the content of the file, then use only the matching archive:
    // a damaged text project must be reported as such, not as an unreadable binary project.
    ProjectFileFormatEnum fileFormat;
    {
        QFile f(filePath);
        if ( !f.open(QIODevice::ReadOnly) ) {
            throw std::runtime_error( tr("Failed to open %1").arg(filePath).toStdString() );
        }
        const QByteArray header = f.read(kProjectFileFormatHeaderSize);
        fileFormat = detectFileFormat( header.constData(), (std::size_t)header.size() );
    }
    if (fileFormat == eProjectFileFormatNone) {
        throw std::runtime_error( tr("%1 is not a %2 project file: it is neither a text (XML) nor a binary project.").arg( filePath, QString::fromUtf8(NATRON_APPLICATION_NAME) ).toStdString() );
    }
    // the file is a project: its configuration replaces the one of the open project (applyOcioConfigOfLoadedProject())
    _imp->beginOcioConfigLoad();
    // The format of the project file this file is, or was an auto-save of.
    ProjectFileFormatEnum projectFormat = fileFormat;

    // Whether the file has a ProjectGui part (see fileHasGuiData())
    bool hasGuiData = false;

    // Same contents for both formats, so that they go through the same serialize() functions and versions.
    // guiPartFollows: whether the ProjectGui part follows the Project part (see below)
    auto loadFromArchive = [&](auto & iArchive, const std::function<bool()>& guiPartFollows) {
        bool bgProject;
        {
            FlagSetter __raii_loadingProjectInternal__(true, &_imp->isLoadingProjectInternal, &_imp->isLoadingProjectMutex);

            iArchive >> boost::serialization::make_nvp("Background_project", bgProject);
            ProjectSerialization projectSerializationObj( getApp() );
            iArchive >> boost::serialization::make_nvp("Project", projectSerializationObj);
            // an untitled project has no folder yet: [Project] keeps its saved value instead of becoming the
            // auto-saves folder (#1900)
            ret = load(projectSerializationObj, name, isUntitledAutosave ? QString() : path);
            // the keyframes that the PyPlugs created by the load set on other nodes (AppInstance::createNodeFromPythonModule())
            dropKeyFramesOfNonAnimatingKnobs();
        } // __raii_loadingProjectInternal__

        hasGuiData = !bgProject;
        std::shared_ptr<ProjectGuiSerialization> guiDataWithoutGui;
        if ( !bgProject && getApp()->isBackground() ) {
            // Without a GUI, keep the GUI data, to save them with the project. A file flagged as saved by the GUI
            // but without a ProjectGui part loaded in background mode before (which didn't read that part): it
            // still loads, but saving would lose the GUI data. A damaged ProjectGui part is a damaged file, as
            // with the GUI.
            if ( guiPartFollows() ) {
                guiDataWithoutGui = std::make_shared<ProjectGuiSerialization>();
                iArchive >> boost::serialization::make_nvp("ProjectGui", *guiDataWithoutGui);
            } else {
                std::cerr << tr("Warning: %1 has no GUI data (node positions, viewer settings, window layout), but it is flagged as saved by the GUI.").arg(filePath).toStdString() << std::endl;
                ret.dataLost = true;
            }
            if (guiDataWithoutGui) {
                std::list<NodeGuiSerializationPtr> nodesGui;
                const std::list<NodeGuiSerialization>& serializedNodesGui = guiDataWithoutGui->getSerializedNodesGui();
                for (std::list<NodeGuiSerialization>::const_iterator it = serializedNodesGui.begin(); it != serializedNodesGui.end(); ++it) {
                    nodesGui.push_back( std::make_shared<NodeGuiSerialization>(*it) );
                }
                restoreNodesGuiDataWithoutGui(*this, nodesGui);
                // the nodes keep them
                guiDataWithoutGui->setSerializedNodesGui( std::list<NodeGuiSerialization>() );
            }
        } else if (!bgProject) {
            getApp()->loadProjectGui(isAutoSave, iArchive);
        }
        _imp->guiDataWithoutGui = guiDataWithoutGui;
        _imp->guiDataLoadedFromCode = false;
    };

    try {
        if (fileFormat == eProjectFileFormatText) {
            // Parse a copy in memory: the look-ahead below needs tellg()/seekg(), which don't work on a
            // text-mode file stream with libc++ on Windows (MSYS2 CLANGARM64, #1494): its filebuf seeks
            // the C stream back by the number of buffered characters, which is wrong when the CRT has
            // translated CRLF line endings. The file is still read in text mode, so line endings are
            // translated as before.
            std::stringstream text;
            {
                FStreamsSupport::ifstream ifile;
                FStreamsSupport::open( &ifile, filePath.toStdString() );
                if (!ifile) {
                    throw std::runtime_error( tr("Failed to open %1").arg(filePath).toStdString() );
                }
                text << ifile.rdbuf();
            } // the file is closed here, before the project is loaded
            boost::archive::xml_iarchive iArchive(text);
            loadFromArchive(iArchive, [&text]() {
                // the next element, after white space, which the archive skips too (reading it from an archive
                // that doesn't have it would leave the archive in a state that its destructor can't close)
                text >> std::ws;
                const std::streampos pos = text.tellg();
                char tag[sizeof("<ProjectGui") - 1];
                const bool found = text.read( tag, sizeof(tag) ) && ( std::memcmp( tag, "<ProjectGui", sizeof(tag) ) == 0 );
                text.clear();
                text.seekg(pos);

                return found;
            });
            if (isUntitledAutosave) {
                // an auto-save of a new project, by Natron 2.5 or earlier: the format will be chosen when it is saved
                projectFormat = eProjectFileFormatNone;
            }
        } else {
            FStreamsSupport::ifstream ifile;
            FStreamsSupport::open( &ifile, filePath.toStdString(), std::ios_base::in | std::ios_base::binary );
            if (!ifile) {
                throw std::runtime_error( tr("Failed to open %1").arg(filePath).toStdString() );
            }
            PortableBinaryIArchive iArchive(ifile);
            unsigned int binaryVersion;
            iArchive >> boost::serialization::make_nvp("Binary_project_version", binaryVersion);
            if (binaryVersion > NATRON_PROJECT_BINARY_VERSION) {
                throw ProjectTooRecentError( tr("This binary project was saved with a more recent version of %1, and cannot be opened by this version.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).toStdString() );
            }
            int originalFormat;
            iArchive >> boost::serialization::make_nvp("Project_file_format", originalFormat);
            // a binary file ends with the ProjectGui part: if it is missing, reading it fails
            loadFromArchive(iArchive, [&ifile]() {
                return ifile.peek() != std::char_traits<char>::eof();
            });
            if (isAutoSave) {
                // auto-saves are always binary, but "Save" must write the format of the original project
                projectFormat = ( (originalFormat == eProjectFileFormatText) ? eProjectFileFormatText :
                                  (originalFormat == eProjectFileFormatBinary) ? eProjectFileFormatBinary :
                                  (originalFormat == eProjectFileFormatPython) ? eProjectFileFormatPython : eProjectFileFormatNone );
            }
        }
    } catch (const ProjectTooRecentError &) {
        // not a damaged file
        throw;
    } catch (const MissingPluginsError &) {
        // nor this
        throw;
    } catch (const std::exception &e) {
        const ProjectBeingLoadedInfo& pInfo = getApp()->getProjectBeingLoadedInfo();
        if (pInfo.vMajor > NATRON_VERSION_MAJOR ||
            (pInfo.vMajor == NATRON_VERSION_MAJOR && pInfo.vMinor > NATRON_VERSION_MINOR) ||
            (pInfo.vMajor == NATRON_VERSION_MAJOR && pInfo.vMinor == NATRON_VERSION_MINOR && pInfo.vRev > NATRON_VERSION_REVISION)) {
            QString message = tr("This project was saved with a more recent version (%1.%2.%3) of %4. Projects are not forward compatible and may only be opened in a version of %4 equal or more recent than the version that saved it.").arg(pInfo.vMajor).arg(pInfo.vMinor).arg(pInfo.vRev).arg(QString::fromUtf8(NATRON_APPLICATION_NAME));
            throw std::runtime_error(message.toStdString());
        }
        if (fileFormat == eProjectFileFormatText) {
            throw std::runtime_error( tr("Unrecognized or damaged text (XML) project file:").toStdString() + ' ' + e.what() );
        } else {
            throw std::runtime_error( tr("Unrecognized or damaged binary project file:").toStdString() + ' ' + e.what() );
        }
    } catch (...) {
        const ProjectBeingLoadedInfo& pInfo = getApp()->getProjectBeingLoadedInfo();
        if (pInfo.vMajor > NATRON_VERSION_MAJOR ||
            (pInfo.vMajor == NATRON_VERSION_MAJOR && pInfo.vMinor > NATRON_VERSION_MINOR) ||
            (pInfo.vMajor == NATRON_VERSION_MAJOR && pInfo.vMinor == NATRON_VERSION_MINOR && pInfo.vRev > NATRON_VERSION_REVISION)) {
            QString message = tr("This project was saved with a more recent version (%1.%2.%3) of %4. Projects are not forward compatible and may only be opened in a version of %4 equal or more recent than the version that saved it.").arg(pInfo.vMajor).arg(pInfo.vMinor).arg(pInfo.vRev).arg(QString::fromUtf8(NATRON_APPLICATION_NAME));
            throw std::runtime_error(message.toStdString());
        }
        if (fileFormat == eProjectFileFormatText) {
            throw std::runtime_error( tr("Unrecognized or damaged text (XML) project file").toStdString() );
        } else {
            throw std::runtime_error( tr("Unrecognized or damaged binary project file").toStdString() );
        }
    }

    // before the afterProjectLoad callback (runOnProjectLoadCallback(), after this function), which may read them
    {
        QMutexLocker l(&_imp->projectLock);
        _imp->fileFormat = projectFormat;
        _imp->fileHasGuiData = hasGuiData;
        _imp->fileLoadedWithErrors = ret.dataLost;
    }

    Format f;
    getProjectDefaultFormat(&f);
    Q_EMIT formatChanged(f);

    _imp->natronVersion->setValue( generateUserFriendlyNatronVersionName() );
    if (isAutoSave) {
        setAutoSetProjectFormatEnabled(false);
        if (!isUntitledAutosave) {
            QString projectFilename = QString::fromUtf8( _imp->getProjectFilename().c_str() );
            int projectNameSize;
            if (findAutoSaveSuffix(projectFilename, 0, &projectNameSize) != -1) {
                // keep the .ntp (or .py) extension
                _imp->setProjectFilename( projectFilename.left(projectNameSize).toStdString() );
            }
        } else {
            _imp->setProjectFilename(NATRON_PROJECT_UNTITLED);
            _imp->setProjectPath("");
        }
        {
            QMutexLocker l(&_imp->projectLock);
            _imp->hasProjectBeenSavedByUser = !isUntitledAutosave;
            _imp->lastAutoSave = QDateTime::currentDateTime();
            _imp->ageSinceLastSave = QDateTime();
            _imp->lastAutoSaveFilePath = filePath;
        }

        QString projectPath = QString::fromUtf8( _imp->getProjectPath().c_str() );
        QString projectFilename = QString::fromUtf8( _imp->getProjectFilename().c_str() );
        Q_EMIT projectNameChanged(projectPath + projectFilename, true);
    } else {
        // modified if plug-ins changed values while it was loading (see ProjectPrivate::restoreFromSerialization())
        Q_EMIT projectNameChanged( path + name, !isSaveUpToDate() );
    }

    finishLoad(isAutoSave);

    return ret;
} // Project::loadProjectInternal

void
Project::finishLoad(bool isAutoSave)
{
    if ( !isAutoSave && !QFile::exists( getLockAbsoluteFilePath() ) ) {
        createLockFile();
    }

    _imp->showNatron25AlphaToColorIfOn(); // which the afterProjectLoad callback may read
    applyOcioConfigOfLoadedProject(); // a project without nodes
    _imp->reportOcioConfigOfLoadedProject();

    ///Process all events before flagging that we're no longer loading the project
    ///to avoid multiple renders being called because of reshape events of viewers
    {
#ifdef DEBUG
        boost_adaptbx::floating_point::exception_trapping trap(0);
#endif
        AppManager::NestedEventLoopRAII nestedLoop; // a quit waits until the load is done (#1786)
        QCoreApplication::processEvents();
    }
}

void
Project::notePyPlugVersionOfPythonProject(const NodePtr& node,
                                          int askedVersion)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->pythonProjectPyPlugVersions.push_back( std::make_pair(NodeWPtr(node), askedVersion) );
}

void
Project::noteCacheKeysOfPythonProject(const NodePtr& node,
                                      const std::string& cacheID,
                                      U64 knobsAge,
                                      U64 valuesDigest)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->pythonProjectCacheKeys.push_back( {NodeWPtr(node), cacheID, knobsAge, valuesDigest} );
}

void
Project::setCacheKeysSettingsDigest(U64 settingsDigest)
{
    assert( QThread::currentThread() == qApp->thread() );
    if ( isRunningPythonProjectScript() ) {
        // at the end of the load (restoreCacheKeysOfPythonProject()), once the script has set the settings
        _imp->pythonProjectSettingsDigest = settingsDigest;

        return;
    }
    if ( settingsDigest != getCacheKeysSettingsDigest() ) {
        for (const NodePtr& node : getNodesReadingKnobs()) {
            node->incrementKnobsAge();
        }
    }
}

NodesList
Project::getNodesReadingKnobs() const
{
    return Node::getNodesReadingKnobs( getKnobs() );
}

namespace {
// The PyPlug nodes of collection (and of the Groups inside it) that the script of a Python project made from their
// Groups (Effect.setSavedGroupPyPlug()) and whose version is not the installed one, or that are not installed, as a
// .ntp load lists them (NodeCollectionSerialization::restoreFromSerialization())
void
appendSavedGroupPyPlugVersions(const NodeCollection& collection,
                               std::list<PyPlugVersionNode>& versions)
{
    for (const NodePtr& node : collection.getNodes()) {
        if ( !node->isActivated() ) {
            continue;
        }
        if ( node->isPyPlugFromSavedGroup() ) {
            const int installed = NodeCollectionSerialization::getInstalledPyPlugVersion( node->getPluginPythonModule(), node->getPluginID() );
            if ( installed != node->getMajorVersion() ) {
                PyPlugVersionNode version;
                version.name = node->getFullyQualifiedName();
                version.pyPlugID = node->getPluginID();
                version.savedVersion = node->getMajorVersion();
                version.installedVersion = installed;
                version.loadedFromProject = true;
                versions.push_back(version);
            }
        }
        if ( const NodeGroup * group = node->isEffectGroup() ) {
            appendSavedGroupPyPlugVersions(*group, versions);
        }
    }
}
} // anonymous namespace

// The end of a Python project load: the cache keys that its script restored (noteCacheKeysOfPythonProject()), while
// isRunningPythonProjectScript() keeps the hash changes from removing cached images, which they would remove by the
// cache IDs that the nodes have then: those of other nodes, before the IDs are restored, and the images of the saved
// hashes of the nodes downstream, before all the ages are (#2004).
void
Project::restoreCacheKeysOfPythonProject()
{
    assert( QThread::currentThread() == qApp->thread() );
    assert( isRunningPythonProjectScript() );
    std::list<std::pair<NodePtr, const ProjectPrivate::NodeCacheKeys*> > nodes;
    for (const ProjectPrivate::NodeCacheKeys& keys : _imp->pythonProjectCacheKeys) {
        if ( const NodePtr node = keys.node.lock() ) {
            nodes.push_back( std::make_pair(node, &keys) );
        }
    }
    // the IDs, all at once; also those without the prefix of the project, which the nodes made before the script set
    // the creation time have (App.setProjectCreationTime()), and which a .ntp load would replace (initNodeScriptName())
    NodesList otherProjectIDs;
    NodesList all;
    getNodes_recursive(all, false);
    for (const NodePtr& node : all) {
        const std::string cacheID = node->getCacheID();
        if ( !cacheID.empty() && !isCacheIDOfProject(cacheID) ) {
            node->releaseCacheIDForPythonProject();
            otherProjectIDs.push_back(node);
        }
    }
    for (const auto& node : nodes) {
        if ( !node.second->cacheID.empty() && (node.first->getCacheID() != node.second->cacheID) ) {
            node.first->releaseCacheIDForPythonProject();
        }
    }
    for (const auto& node : nodes) {
        node.first->reserveCacheIDForPythonProject(node.second->cacheID);
    }
    for (const NodePtr& node : otherProjectIDs) {
        node->reserveCacheIDForPythonProject( std::string() ); // nothing for those that just took theirs
    }
    // the ages of the nodes that have the saved values: the others (a script edited by hand, a plug-in that changed a
    // value after the script, a value that the script can't give back) get a new one, unique to the session, so that
    // they don't get the images of the saved values (as a .ntp load gives one to a node whose values a plug-in changes).
    // So do the nodes that read a value of such a node, or of a node of the project without saved keys, by an
    // expression or a link, and those that read theirs, and so on: they are not always downstream of it, and its
    // new hash doesn't reach them, as a value change in a session does (evaluateValueChange())
    std::set<NodePtr> withKeys;
    for (const auto& node : nodes) {
        withKeys.insert(node.first);
    }
    std::set<NodePtr> newAges;
    for (const NodePtr& node : all) {
        if ( node->isActivated() && node->isPartOfProject() && !withKeys.count(node) ) {
            newAges.insert(node);
        }
    }
    for (const auto& node : nodes) {
        if ( node.first->getCacheKeysValuesDigest() != node.second->valuesDigest ) {
            newAges.insert(node.first);
        }
    }
    // the nodes that read a project setting that is not the saved one
    if ( _imp->pythonProjectSettingsDigest && (*_imp->pythonProjectSettingsDigest != getCacheKeysSettingsDigest()) ) {
        for (const NodePtr& node : getNodesReadingKnobs()) {
            newAges.insert(node);
        }
    }
    for (std::list<NodePtr> pending( newAges.begin(), newAges.end() ); !pending.empty(); pending.pop_front()) {
        for (const NodePtr& reader : pending.front()->getNodesReadingKnobs()) {
            if ( newAges.insert(reader).second ) {
                pending.push_back(reader);
            }
        }
    }
    for (const auto& node : nodes) {
        if ( newAges.count(node.first) ) {
            node.first->incrementKnobsAge();
        } else {
            node.first->setKnobsAge(node.second->knobsAge);
        }
    }
}

std::list<PyPlugVersionNode>
Project::loadPythonProjectInternal(const QString & path,
                                   const QString & name)
{
    const QString filePath = path + name;

    std::cout << tr("Loading project: %1").arg(filePath).toStdString() << std::endl;
    LoadProjectSplashScreen_RAII __raii_splashscreen__(getApp(), name);

    // Before the script creates the nodes, as ProjectPrivate::restoreFromSerialization() does before it restores
    // them: the project format is the one the script sets, not the one of its first Read, and [Project] is the
    // folder of the file (the script keeps it, see exportToPython()), so that the Reads find their files.
    setAutoSetProjectFormatEnabled(false);
    _imp->setProjectFilename( name.toStdString() );
    _imp->setProjectPath( path.toStdString() );
    if (appPTR->getAppType() != AppManager::eAppTypeBackgroundAutoRunLaunchedFromGui) {
        _imp->autoSetProjectDirectory(path);
    }
    onOCIOConfigPathChanged(appPTR->getOCIOConfigPath(), false);
    // the script sets the configuration before it makes its first node (AppInstance::createNodeInternal())
    _imp->beginOcioConfigLoad();

    _imp->guiDataWithoutGui.reset();
    _imp->guiDataLoadedFromCode = false;
    // the script sets the GUI data of the nodes (see onGuiDataSet())
    _imp->pythonProjectSetGuiData = false;
    std::string error;
    bool scriptOk;
    _imp->pythonProjectPyPlugVersions.clear();
    _imp->pythonProjectCacheKeys.clear();
    _imp->pythonProjectSettingsDigest.reset();
    {
        // raised while the script runs, also if it throws: createNodeInternal() exempts its nodes, and no hash change
        // removes cached images (isRunningPythonProjectScript())
        struct RunningScript
        {
            std::atomic<bool>& flag;
            explicit RunningScript(std::atomic<bool>& f) : flag(f) { flag = true; }
            ~RunningScript() { flag = false; }
        } running(_imp->runningPythonProjectScript);
        scriptOk = getApp()->runPythonProjectScript(filePath, &error);
        if (scriptOk) {
            restoreCacheKeysOfPythonProject();
        }
    }
    _imp->pythonProjectCacheKeys.clear();
    _imp->pythonProjectSettingsDigest.reset();
    const bool hasGuiData = _imp->pythonProjectSetGuiData;
    // the PyPlugs of another version than the script asked for, named as the script left them (a script that Natron
    // wrote before it wrote every PyPlug node as its Group, or that another program wrote), then those made from
    // their Groups whose version is not installed, as a .ntp load lists them (ProjectPrivate::restoreFromSerialization())
    std::list<PyPlugVersionNode> pyPlugVersions;
    for (const std::pair<NodeWPtr, int>& noted : _imp->pythonProjectPyPlugVersions) {
        const NodePtr node = noted.first.lock();
        if ( node && node->isActivated() ) {
            PyPlugVersionNode version;
            version.name = node->getFullyQualifiedName();
            version.pyPlugID = node->getPluginID();
            version.savedVersion = noted.second;
            version.installedVersion = node->getMajorVersion();
            version.askedByPythonScript = true;
            pyPlugVersions.push_back(version);
        }
    }
    _imp->pythonProjectPyPlugVersions.clear();
    if (scriptOk) {
        appendSavedGroupPyPlugVersions(*this, pyPlugVersions);
    }
    if ( scriptOk && !pyPlugVersions.empty() && getApp()->isBackground() ) {
        // (the GUI lists them in the report of the load, see ProjectPrivate::restoreFromSerialization())
        getApp()->appendPlainTextToScriptEditor( PyPlugVersionNode::scriptEditorReport(pyPlugVersions).toStdString() );
    }
    if (!scriptOk) {
        // the script stopped at the first error: the project is incomplete (loadProjectImpl() sets fileLoadedWithErrors())
        throw std::runtime_error( tr("%1: the Python script failed: %2").arg( filePath, QString::fromUtf8( error.c_str() ) ).toStdString() );
    }

    _imp->natronVersion->setValue( generateUserFriendlyNatronVersionName() );
    {
        // as at the end of ProjectPrivate::restoreFromSerialization() and loadProjectInternal(): "Save" writes the
        // script again
        const QDateTime time = QDateTime::currentDateTime();
        QMutexLocker l(&_imp->projectLock);
        _imp->hasProjectBeenSavedByUser = true;
        _imp->fileFormat = eProjectFileFormatPython;
        _imp->fileHasGuiData = hasGuiData;
        _imp->fileLoadedWithErrors = false;
        _imp->ageSinceLastSave = time;
        _imp->lastAutoSave = time;
    }
    // The decoders of the Reads read their file after the script (see AppInstance::runPythonProjectScript()),
    // which started the auto-save timer, as a change of the project: it is not one.
    if ( QThread::currentThread() == qApp->thread() ) {
        _imp->autoSaveTimer->stop();
    }

    Format f;
    getProjectDefaultFormat(&f);
    Q_EMIT formatChanged(f);
    Q_EMIT projectNameChanged(filePath, false);

    finishLoad(false);

    return pyPlugVersions;
} // Project::loadPythonProjectInternal

bool
Project::saveProject(const QString & path,
                     const QString & name,
                     QString* newFilePath,
                     ProjectFileFormatEnum format)
{
    return saveProject_imp(path, name, false, true, newFilePath, 0, format);
}

NATRON_NAMESPACE_ANONYMOUS_ENTER
// Reports a save error or warning. A dialog shown from another thread waits for the main thread,
// which may itself be waiting for this save (see Project::saveProject_imp()): only log it there.
void
reportSaveProblem(const QString& title,
                  const QString& message,
                  bool isError)
{
    if ( QThread::currentThread() == qApp->thread() ) {
        if (isError) {
            Dialogs::errorDialog( title.toStdString(), message.toStdString() );
        } else {
            Dialogs::warningDialog( title.toStdString(), message.toStdString() );
        }
    } else {
        std::cerr << (isError ? "ERROR: " : "WARNING: ") << title.toStdString() << ": " << message.toStdString() << std::endl;
        if (appPTR) {
            appPTR->writeToErrorLog_mt_safe( title, QDateTime::currentDateTime(), message, false, LogEntry::LogEntryColor(), true /*printed*/ );
        }
    }
}

// Clears isSavingProject and wakes the saves waiting for it, also if the save throws.
class SavingProjectFlagResetter
{
    ProjectPrivate* _imp;

public:
    explicit SavingProjectFlagResetter(ProjectPrivate* imp)
        : _imp(imp)
    {
    }

    ~SavingProjectFlagResetter()
    {
        QMutexLocker l(&_imp->isSavingProjectMutex);
        _imp->isSavingProject = false;
        _imp->savingProjectThread = 0;
        _imp->isSavingProjectCond.wakeAll();
    }
};
NATRON_NAMESPACE_ANONYMOUS_EXIT

bool
Project::isSaveInProgress() const
{
    QMutexLocker l(&_imp->isSavingProjectMutex);

    return _imp->isSavingProject || _imp->waitingSaves > 0;
}

bool
Project::saveProject_imp(const QString & pathArg,
                         const QString & name,
                         bool autoS,
                         bool updateProjectProperties,
                         QString* newFilePath,
                         QString* errorMessage,
                         ProjectFileFormatEnum format,
                         bool onlyIfModified)
{
    // A background auto-save (see autoSave()) may be dropped: the project will be saved again later.
    // Any other save (user save, Save As, saveTemp, render save) must not be dropped silently (#825).
    const bool isBackgroundAutoSave = autoS && updateProjectProperties;
    const QString path = absoluteProjectFolder(pathArg, !autoS);
    const bool isMainThread = ( QThread::currentThread() == qApp->thread() );

    if (errorMessage) {
        errorMessage->clear();
    }

    {
        QMutexLocker l(&_imp->isLoadingProjectMutex);
        if (_imp->isLoadingProject) {
            l.unlock();
            QString message = tr("The project cannot be saved while it is being loaded.");
            if (!autoS) {
                reportSaveProblem(tr("Save"), message, true);
            }
            if (errorMessage) {
                *errorMessage = message;
            }

            return false;
        }
    }

    // A scheduled auto-save stays scheduled: it is needed if this save fails or is a copy (saveTemp()), and does nothing
    // if the project has no change since it was saved (onlyIfModified, see autoSave()).

    bool aborted = false;
    {
        QMutexLocker l(&_imp->isSavingProjectMutex);
        if ( _imp->isSavingProject && !isBackgroundAutoSave && (_imp->savingProjectThread != QThread::currentThread()) ) {
            // Another save is running in another thread, usually the background auto-save
            // started by onAutoSaveTimerTriggered(). Wait for it to finish, then save (#825).
            // That save may run Python (the beforeProjectSave callback, expressions), so release
            // the Python GIL if this thread holds it, e.g. if called from app.saveProject().
            // The main thread processes events while waiting, which could reset or close the project:
            // then this save must not save the new project to this path.
            ++_imp->waitingSaves;
            const unsigned int resetCount = _imp->resetCount;
            l.unlock();
            std::optional<PythonGILUnlocker> gilUnlocker;
            gilUnlocker.emplace(); // if this thread holds the GIL; reset() below
            l.relock();
            while (_imp->isSavingProject) {
                if ( !_imp->isSavingProjectCond.wait(&_imp->isSavingProjectMutex, 50) && isMainThread ) {
                    // The running save may need the main thread, e.g. if the beforeProjectSave callback
                    // shows a dialog. Serve it, but not user input, which could edit the project or close it.
                    // A save started from these events (a Python timer...) waits here too, then saves.
                    l.unlock();
                    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 50);
                    l.relock();
                }
            }
            _imp->isSavingProject = true;
            _imp->savingProjectThread = QThread::currentThread();
            --_imp->waitingSaves;
            l.unlock();
            gilUnlocker.reset(); // take the GIL back, after isSavingProjectMutex was released
            if (_imp->resetCount != resetCount) {
                SavingProjectFlagResetter savingFlagResetter( _imp.get() );
                aborted = true;
            }
        } else if (_imp->isSavingProject) {
            // A background auto-save while another save is running, which started since onAutoSaveTimerTriggered()
            // tested for one: if that save fails or is a copy, the changes are auto-saved only after the next change.
            // Or a save from within a save on the same thread (e.g. from the beforeProjectSave callback).
            l.unlock();
            QString message = tr("The project cannot be saved while it is being saved.");
            if (!autoS) {
                reportSaveProblem(tr("Save"), message, true);
            }
            if (errorMessage) {
                *errorMessage = message;
            }

            return false;
        } else {
            _imp->isSavingProject = true;
            _imp->savingProjectThread = QThread::currentThread();
        }
    }

    if (aborted) {
        QString message = tr("The project was closed while this save was waiting for the auto-save to finish: it was not saved.");
        if (!autoS) {
            reportSaveProblem(tr("Save"), message, true);
        }
        if (errorMessage) {
            *errorMessage = message;
        }

        return false;
    }

    if ( onlyIfModified && isSaveUpToDate() ) {
        SavingProjectFlagResetter savingFlagResetter( _imp.get() );

        return false;
    }

    QString ret;
    QString error;
    QStringList warnings;
    bool ok = false;

    {
        SavingProjectFlagResetter savingFlagResetter( _imp.get() );
        try {
            if (!autoS) {
                ret = saveProjectInternal(path, name, false, updateProjectProperties, &warnings, format);

                if (updateProjectProperties) {
                    // We just saved the project, the last auto-save is now obsolete. A copy (saveTemp())
                    // doesn't save the project: its auto-save keeps the unsaved changes (#1751).
                    removeLastAutosave();
                }
            } else {
                if (updateProjectProperties) {
                    ///Replace the last auto-save with a more recent one
                    removeLastAutosave();
                }

                ret = saveProjectInternal(path, name, true, updateProjectProperties, &warnings, eProjectFileFormatBinary);
            }
            ok = true;
        } catch (const std::exception & e) {
            error = QString::fromUtf8( e.what() );
        } catch (...) {
            error = tr("Unknown error while saving the project.");
        }
    } // savingFlagResetter

    if ( !warnings.isEmpty() ) {
        // shown after isSavingProject was cleared, like errors: the dialog runs an event loop
        reportSaveProblem( tr("Save"), warnings.join( QLatin1Char('\n') ), false );
    }
    if (!ok) {
        if (!autoS) {
            reportSaveProblem(tr("Save"), error, true);
        } else {
            qDebug() << "Save failure: " << error;
        }
        if (errorMessage) {
            *errorMessage = error;
        }
    }

    ///Save caches ToC
    appPTR->saveCaches();

    if (newFilePath) {
        *newFilePath = ret;
    }

    return ok;
} // Project::saveProject_imp

NATRON_NAMESPACE_ANONYMOUS_ENTER
// A std::streambuf that writes to a QIODevice: the Boost archives write to a std::ostream, and the
// project is written to a QSaveFile (see saveProjectInternal()).
class QIODeviceStreamBuf
    : public std::streambuf
{
public:
    explicit QIODeviceStreamBuf(QIODevice* device)
        : _device(device)
        , _buffer(1 << 16)
    {
        setp( _buffer.data(), _buffer.data() + _buffer.size() );
    }

protected:
    virtual int_type overflow(int_type ch) OVERRIDE FINAL
    {
        if ( !writeBuffer() ) {
            return traits_type::eof();
        }
        if ( !traits_type::eq_int_type( ch, traits_type::eof() ) ) {
            *pptr() = traits_type::to_char_type(ch);
            pbump(1);
        }

        return traits_type::not_eof(ch);
    }

    virtual int sync() OVERRIDE FINAL
    {
        return writeBuffer() ? 0 : -1;
    }

private:
    bool writeBuffer()
    {
        const qint64 n = pptr() - pbase();
        if ( (n > 0) && (_device->write(pbase(), n) != n) ) {
            return false;
        }
        setp( _buffer.data(), _buffer.data() + _buffer.size() );

        return true;
    }

    QIODevice* _device;
    std::vector<char> _buffer;
};
NATRON_NAMESPACE_ANONYMOUS_EXIT

// The file itself if it exists, then its backups (filePath.~N~) by increasing N (not in alphabetical
// order, where .~10~ comes before .~2~).
static QStringList
findBackups(const QString & filePath)
{
    std::vector<std::pair<qulonglong, QString> > found;
    // find files matching filePath.~[0-9]+~
    QRegularExpression rx( QString::fromUtf8("\\.~(\\d+)~\\z"), QRegularExpression::UseUnicodePropertiesOption );
    QFileInfo fileInfo(filePath);
    QString fileName = fileInfo.fileName();
    QDirIterator it(fileInfo.dir());
    while (it.hasNext()) {
        QString filename = it.next();
        QFileInfo file(filename);

        if (file.isDir()) { // Check if it's a dir
            continue;
        }

        // If the filename contains target string - put it in the hitlist
        QString fn = file.fileName();
        // The pattern ends with \z (PCRE's $ would also match before a final
        // newline), so there is at most one match and lastIndexIn() is just
        // that match.
        QRegularExpressionMatch backupMatch = rx.match(fn);
        if ( fn.startsWith(fileName) && backupMatch.hasMatch() &&
             ( backupMatch.capturedStart() == fileName.size() ) ) {
            found.push_back( std::make_pair( backupMatch.captured(1).toULongLong(), file.filePath() ) );
        }
    }
    std::sort( found.begin(), found.end() );

    QStringList ret;
    if ( QFile::exists(filePath) ) {
        ret.append(filePath);
    }
    for (std::size_t i = 0; i < found.size(); ++i) {
        ret.append(found[i].second);
    }

    return ret;
}

// if filePath matches .*\.~[0-9]+~, increment the backup number
// else append .~1~
static QString
nextBackup(const QString & filePath)
{
    QRegularExpression rx( QString::fromUtf8("\\.~(\\d+)~\\z"), QRegularExpression::UseUnicodePropertiesOption );
    QRegularExpressionMatch match = rx.match(filePath);
    if ( match.hasMatch() ) {
        int i = match.captured(1).toInt();
        return filePath.left( match.capturedStart() ) + QString::fromUtf8(".~%1~").arg(i + 1);
    } else {
        return filePath + QString::fromUtf8(".~1~");
    }
}

// Before the new file replaces filePath: renames filePath.~1~ to filePath.~2~... and filePath to filePath.~1~,
// if backups are kept (saveVersions > 0). The renames are appended to renamed, so that they can be undone if the
// new file can't replace filePath. The extra backups are removed by removeExtraBackups(), once it did.
// If filePath can't be renamed (on Windows, another process has it open), it is copied to filePath.~1~
// (*copiedBackup), so that the previous version is kept.
static void
rotateBackups(const QString & filePath,
              int saveVersions,
              std::vector<std::pair<QString, QString> >* renamed,
              QString* copiedBackup,
              QStringList* errors)
{
    if (saveVersions <= 0) {
        return;
    }
    const QStringList backups = findBackups(filePath);
    for (int i = backups.size() - 1; i >= 0; --i) {
        const QString next = nextBackup( backups.at(i) );
        if ( QFile::rename( backups.at(i), next ) ) {
            renamed->push_back( std::make_pair(backups.at(i), next) );
        } else if ( (backups.at(i) == filePath) && QFile::copy(filePath, next) ) {
            *copiedBackup = next;
        } else {
            errors->append( Project::tr("Could not rename %1 to %2.").arg(backups.at(i), next) );
        }
    }
}

// After the new file replaced filePath: keeps its first saveVersions backups, removes the others.
static void
removeExtraBackups(const QString & filePath,
                   int saveVersions,
                   QStringList* errors)
{
    QStringList backups = findBackups(filePath);
    const int keep = std::max(saveVersions, 0) + ( ( !backups.isEmpty() && (backups.first() == filePath) ) ? 1 : 0 );

    while (backups.size() > keep) {
        if ( QFile::exists( backups.last() ) && !QFile::remove( backups.last() ) ) {
            errors->append( Project::tr("Could not remove %1.").arg( backups.last() ) );
        }
        backups.removeLast();
    }
}

// See Project::setSaveCommitHookForTesting()
static std::mutex saveCommitHookMutex;
static std::function<bool()> saveCommitHook;

void
Project::setSaveCommitHookForTesting(const std::function<bool()>& hook)
{
    std::lock_guard<std::mutex> lock(saveCommitHookMutex);
    saveCommitHook = hook;
}

// false if the test hook simulates a failure of the commit
static bool
callSaveCommitHookForTesting()
{
    std::function<bool()> hook;
    {
        std::lock_guard<std::mutex> lock(saveCommitHookMutex);
        hook = saveCommitHook;
    }

    return !hook || hook();
}

QString
Project::saveProjectInternal(const QString & path,
                             const QString & name,
                             bool autoSave,
                             bool updateProjectProperties,
                             QStringList* warnings,
                             ProjectFileFormatEnum format)
{
    bool isRenderSave = name.contains( QString::fromUtf8("RENDER_SAVE") );
    QDateTime time = QDateTime::currentDateTime();
    QString timeStr = time.toString();
    // a background auto-save of a project that was closed meanwhile doesn't stamp the new project (see the end)
    const unsigned int resetCount = _imp->resetCount;
    QString filePath;

    if (autoSave) {
        bool appendTimeHash = false;
        if ( path.isEmpty() ) {
            filePath = autoSavesDir();

            //If the auto-save is saved in the AutoSaves directory, there will be other autosaves for other opened
            //projects. We uniquely identity it with the time hash of the current time
            appendTimeHash = true;
        } else {
            filePath = path;
        }
        filePath.append( QLatin1Char('/') );
        filePath.append(name);
        if (!isRenderSave) {
            // auto-saves are always binary
            filePath.append( QString::fromUtf8(kAutoSaveSuffixBinary) );
        }
        if (!isRenderSave) {
            if (appendTimeHash) {
                Hash64 timeHash;

                Q_FOREACH (QChar ch, timeStr) {
                    timeHash.append<unsigned short>( ch.unicode() );
                }
                timeHash.computeHash();
                QString timeHashStr = QString::number( timeHash.value() );
                filePath.append(QLatin1Char('.') + timeHashStr);
            }
        }

        {
            QMutexLocker l(&_imp->projectLock);
            if (updateProjectProperties) {
                _imp->lastAutoSaveFilePath = filePath;
            }
            if ( !isRenderSave && appPTR->keepsOtherSessionsAutoSaves() ) {
                _imp->autoSavesWrittenBySession.insert( QDir::cleanPath(filePath) );
            }
        }
    } else {
        filePath = path + name;
    }

    std::string newFilePath = _imp->runOnProjectSaveCallback(filePath.toStdString(), autoSave);
    filePath = QString::fromUtf8( newFilePath.c_str() );
    if ( autoSave && !isRenderSave && appPTR->keepsOtherSessionsAutoSaves() ) {
        // the onProjectSave callback may have changed the file name
        QMutexLocker l(&_imp->projectLock);
        _imp->autoSavesWrittenBySession.insert( QDir::cleanPath(filePath) );
    }

    // Auto-saves are always binary (faster, smaller); they record the format of the project.
    // The format is an argument, not set on the project before the save: this save may wait for a running
    // auto-save, which must record the format the project has until this save succeeds.
    const ProjectFileFormatEnum projectFormat = autoSave ? getFileFormatForSave() : getFileFormatForSave(name, format);
    const ProjectFileFormatEnum fileFormat = autoSave ? eProjectFileFormatBinary : projectFormat;
    // a Python project is loaded by running it, which loadProject() does only for a .py file (#3061)
    if ( (fileFormat == eProjectFileFormatPython) && !hasPythonFileExtension(filePath) ) {
        throw std::invalid_argument( tr("Cannot save the project to %1 as a Python script: its name must have the .%2 extension.")
                                     .arg( filePath, QString::fromUtf8(NATRON_PYTHON_FILE_EXT) ).toStdString() );
    }
    // exportToPython() writes the script through globals of the main thread (NodeGroup.cpp): a save from another
    // thread (App.saveProject() in a render callback) fails, the file untouched. The other formats save from any thread.
    if ( (fileFormat == eProjectFileFormatPython) && ( QThread::currentThread() != qApp->thread() ) ) {
        throw std::runtime_error( tr("Cannot save the project to %1 as a Python script outside the main thread.").arg(filePath).toStdString() );
    }

    // The file to write. If filePath is a symbolic link (latest.ntp -> v012.ntp), the link is kept: its target
    // is written, and its backups are next to it, as QSaveFile does.
    QString targetPath = filePath;
    {
        QFileInfo targetInfo(targetPath);
        int links = 0;
        while ( targetInfo.isSymLink() ) {
            if (++links > 40) {
                throw std::runtime_error( tr("Cannot save the project to %1: too many levels of symbolic links.").arg(filePath).toStdString() );
            }
            targetPath = targetInfo.symLinkTarget();
            targetInfo.setFile(targetPath);
        }
        // clearer errors than QSaveFile's
        if ( targetInfo.exists() && !targetInfo.isWritable() ) {
            throw std::runtime_error( tr("Cannot save the project to %1: the file is read-only. Use Save As to save it under another name.").arg(filePath).toStdString() );
        }
#ifndef __NATRON_WIN32__
        // (not on Windows, where the read-only attribute of a folder, set on Documents or Desktop, means nothing)
        const QFileInfo dirInfo( targetInfo.absolutePath() );
        if ( dirInfo.isDir() && !dirInfo.isWritable() ) {
            throw std::runtime_error( tr("Cannot save the project to %1: the folder %2 is not writable. Use Save As to save it elsewhere.").arg( filePath, QDir::toNativeSeparators( dirInfo.absoluteFilePath() ) ).toStdString() );
        }
#endif
    }

    ///Fix file paths before saving.
    const QString oldProjectPath = QString::fromUtf8( _imp->getProjectPath().c_str() );
    // [Project] of the file, which its load sets: also for a copy, saved in another folder without changing the project
    // (AppInstance::saveTemp()); the values of the file parameters are saved through it (filePathToSave())
    const std::string savedProjectFolder = QFileInfo(filePath).absolutePath().toStdString();
    if (!autoSave && updateProjectProperties) {
        _imp->autoSetProjectDirectory(path);
        // the time of SOURCE_DATE_EPOCH, if set, in UTC (getSourceDateEpoch())
        qint64 sourceDateEpoch;
        const QString saveDate = getSourceDateEpoch(&sourceDateEpoch) ?
                                 QDateTime::fromSecsSinceEpoch( sourceDateEpoch, QTimeZone::utc() ).toString() : timeStr;
        _imp->saveDate->setValue( saveDate.toStdString() );
        _imp->lastAuthorName->setValue( generateGUIUserName() );
        _imp->natronVersion->setValue( generateUserFriendlyNatronVersionName() );
    }

    // A change of the project from now on may not be in the file
    unsigned int savedChangesCount;
    {
        QMutexLocker l(&_imp->projectLock);
        savedChangesCount = _imp->changesCount;
    }

    // Same contents for both formats (see loadProjectInternal())
    auto saveToArchive = [&](auto & oArchive) {
        bool bgProject = getApp()->isBackground();
        // in background mode, the GUI data that the project file or a script gave (see loadProjectInternal())
        std::shared_ptr<ProjectGuiSerialization> guiDataWithoutGui;
        if (bgProject) {
            const std::list<NodeGuiSerializationPtr> nodesGui = getNodesGuiDataWithoutGui(*this);
            if ( _imp->guiDataWithoutGui || !nodesGui.empty() ) {
                guiDataWithoutGui = _imp->guiDataWithoutGui ? _imp->guiDataWithoutGui : std::make_shared<ProjectGuiSerialization>();
                std::list<NodeGuiSerialization> serializedNodesGui;
                for (std::list<NodeGuiSerializationPtr>::const_iterator it = nodesGui.begin(); it != nodesGui.end(); ++it) {
                    serializedNodesGui.push_back(**it);
                }
                guiDataWithoutGui->setSerializedNodesGui(serializedNodesGui);
                bgProject = false;
            }
        }
        oArchive << boost::serialization::make_nvp("Background_project", bgProject);
        ProjectSerialization projectSerializationObj( getApp() );
        projectSerializationObj.initialize(this, autoSave, savedProjectFolder);
        oArchive << boost::serialization::make_nvp("Project", projectSerializationObj);
        if (guiDataWithoutGui) {
            // as ProjectGui::save()
            oArchive << boost::serialization::make_nvp("ProjectGui", *guiDataWithoutGui);
            guiDataWithoutGui->setSerializedNodesGui( std::list<NodeGuiSerialization>() );
        } else if (!bgProject) {
            AppInstancePtr app = getApp();
            if (app) {
                app->saveProjectGui(oArchive);
            }
        }
    };

    // Write to a uniquely named temporary file in the directory of the project (an unnamed one on Linux), which
    // replaces the project file atomically, only once it was completely written (QSaveFile::commit()): a crash or
    // a failed save never corrupts it. The temporary file was named after the time in ms, in the temporary
    // directory, so two saves in the same millisecond (two projects, two processes) wrote to the same file (#1590).
    // QSaveFile keeps the permissions of an existing file (but not its owner, ACLs, extended attributes or hard links).
    // Replacing the file fails on Windows while another process has it open without FILE_SHARE_DELETE (a render,
    // an antivirus): try again a few times.
    QStringList backupErrors;
    const int maxAttempts = 3;
    for (int attempt = 1; ; ++attempt) {
        QSaveFile saveFile(targetPath);
        try {
            // text mode: the text format has the end of lines of the platform (CRLF on Windows)
            QIODevice::OpenMode mode = QIODevice::WriteOnly;
            if (fileFormat == eProjectFileFormatText) {
                mode |= QIODevice::Text;
            }
            if ( !saveFile.open(mode) ) {
                throw std::runtime_error( tr("Cannot save the project to %1: %2").arg( filePath, saveFile.errorString() ).toStdString() );
            }
            QIODeviceStreamBuf streamBuf(&saveFile);
            std::ostream ofile(&streamBuf);
            if (fileFormat == eProjectFileFormatPython) {
                // a script that rebuilds the project (see exportToPython()), in UTF-8, the same on every system
                const QByteArray utf8 = exportToPython(savedProjectFolder).toUtf8();
                ofile.write( utf8.constData(), utf8.size() );
            } else if (fileFormat == eProjectFileFormatText) {
                boost::archive::xml_oarchive oArchive(ofile);
                saveToArchive(oArchive);
            } else {
                PortableBinaryOArchive oArchive(ofile);
                unsigned int binaryVersion = NATRON_PROJECT_BINARY_VERSION;
                oArchive << boost::serialization::make_nvp("Binary_project_version", binaryVersion);
                // the format of the project, which may differ from the format of this file if it is an auto-save
                int originalFormat = autoSave ? (int)getFileFormat() : (int)eProjectFileFormatBinary;
                oArchive << boost::serialization::make_nvp("Project_file_format", originalFormat);
                saveToArchive(oArchive);
            } // the archive is closed (the XML end tags are written)
            // The archives write to the stream buffer, and QSaveFile has its own buffer: write both before the
            // backups are rotated, so that a write error (a full disk, a network share) leaves the project file
            // as it was. commit() checks the rest (closing the file).
            if ( (ofile.rdbuf()->pubsync() == -1) || !ofile || !saveFile.flush() ) {
                throw std::runtime_error( tr("Failed to save the project to %1: %2").arg( filePath, saveFile.errorString() ).toStdString() );
            }
        } catch (...) {
            saveFile.cancelWriting(); // the temporary file is removed, the project file is untouched
            if (!autoSave && updateProjectProperties) {
                ///Reset the old project path in case of failure.
                _imp->autoSetProjectDirectory(oldProjectPath);
            }
            throw;
        }

        backupErrors.clear();
        std::vector<std::pair<QString, QString> > renamed;
        QString copiedBackup;
        const int saveVersions = appPTR->getCurrentSettings()->saveVersions();
        if (!autoSave) {
            rotateBackups(targetPath, saveVersions, &renamed, &copiedBackup, &backupErrors);
        }

        // Rename the temporary file to the project file, replacing it (also on Windows). Both are in the same
        // directory: this never copies the file.
        bool committed;
        QString commitError;
        if ( !callSaveCommitHookForTesting() ) {
            saveFile.cancelWriting();
            committed = false;
            commitError = QString::fromUtf8("simulated failure (Project::setSaveCommitHookForTesting())");
        } else {
            committed = saveFile.commit();
            commitError = saveFile.errorString();
        }
        if (committed) {
            if (!autoSave) {
                removeExtraBackups(targetPath, saveVersions, &backupErrors);
            }
            break;
        }
        // the project file was not replaced: put it back with its backups
        QStringList rollbackErrors;
        if ( !copiedBackup.isEmpty() && !QFile::remove(copiedBackup) ) {
            rollbackErrors.append( tr("Could not remove %1.").arg(copiedBackup) );
        }
        for (std::vector<std::pair<QString, QString> >::reverse_iterator it = renamed.rbegin(); it != renamed.rend(); ++it) {
            if ( !QFile::rename(it->second, it->first) ) {
                if (it->first == targetPath) {
                    rollbackErrors.append( tr("The previous version of the project is in %1.").arg(it->second) );
                } else {
                    rollbackErrors.append( tr("Could not rename %1 back to %2.").arg(it->second, it->first) );
                }
            }
        }
        // after a failed rollback, another attempt would rotate the backups again: stop
        if ( (attempt >= maxAttempts) || !rollbackErrors.isEmpty() ) {
            if (!autoSave && updateProjectProperties) {
                ///Reset the old project path in case of failure.
                _imp->autoSetProjectDirectory(oldProjectPath);
            }
            QStringList messages;
            messages << tr("Failed to save the project to %1: %2").arg(filePath, commitError);
            messages += backupErrors;
            messages += rollbackErrors;
            throw std::runtime_error( messages.join( QLatin1Char('\n') ).toStdString() );
        }
        QThread::msleep(200 * attempt);
    }

    if (fileFormat == eProjectFileFormatPython) {
        // The Python format has no window layout and no viewer settings: say that the file lacks them (#1937), in the
        // GUI, which has them, and in background mode if the loaded file had them (it keeps them for the .ntp saves)
        const std::shared_ptr<ProjectGuiSerialization> kept = _imp->guiDataWithoutGui;
        const bool hasDroppedGuiData = !getApp()->isBackground() ||
                                       ( kept && ( !kept->getViewersProjections().empty() || !kept->getGuiLayout()._windows.empty() ||
                                                   !kept->getGuiLayout()._layout.empty() ) );
        if (hasDroppedGuiData) {
            getApp()->appendPlainTextToScriptEditor( tr("%1: the Python project format doesn't keep the window layout and the viewer settings: "
                                                        "they are not saved in this file (save a .%2 project to keep them).")
                                                     .arg( filePath, QString::fromUtf8(NATRON_PROJECT_FILE_EXT) ).toStdString() );
        }
    }

    if ( !backupErrors.isEmpty() && warnings ) {
        // The project was saved, but its previous versions may not have been kept
        warnings->append( tr("The project was saved to %1, but its backups could not be updated:").arg(filePath) );
        *warnings += backupErrors;
    }

    if (!autoSave && updateProjectProperties) {
        QString lockFilePath = getLockAbsoluteFilePath();
        if ( QFile::exists(lockFilePath) ) {
            ///Remove the previous lock file if there was any
            removeLockFile();
        }
        {
            _imp->setProjectFilename( name.toStdString() );
            _imp->setProjectPath( path.toStdString() );
            QMutexLocker l(&_imp->projectLock);
            _imp->hasProjectBeenSavedByUser = true;
            _imp->ageSinceLastSave = time;
            // a project saved by the user keeps its format, also if it came from the preference
            _imp->fileFormat = projectFormat;
            if (_imp->resetCount == resetCount) {
                // Modified if it changed while another thread saved it. The main thread handles the changes: those that
                // it handles during its own save are of the save itself (e.g. the private data of a plug-in).
                const bool changed = ( QThread::currentThread() != qApp->thread() ) && (_imp->changesCount != savedChangesCount);
                _imp->lastAutoSave = changed ? QDateTime() : time;
            }
        }
        // notify the gui so it can update the title; on the main thread, which may mark a change before it gets there
        QMetaObject::invokeMethod(this, [this, path, name]() {
            Q_EMIT projectNameChanged( path + name, !isSaveUpToDate() );
        });

        //Create the lock file corresponding to the project
        createLockFile();

        // --no-dialogs: the name changed (Save As), check for an auto-save of another session
        refreshAutoSaveDisabled();
    } else if (updateProjectProperties) {
        // A background auto-save runs in another thread: onAutoSaveFutureFinished() marks the
        // project as modified, in the main thread. A signal emitted here would be queued, and could
        // arrive after the one of a user save that waited for this auto-save, marking the saved
        // project as modified (#825).
        if ( !isRenderSave && ( QThread::currentThread() == qApp->thread() ) ) {
            QString projectPath = QString::fromUtf8( _imp->getProjectPath().c_str() );
            QString projectFilename = QString::fromUtf8( _imp->getProjectFilename().c_str() );
            Q_EMIT projectNameChanged(projectPath + projectFilename, true);
        }
        // (the auto-save runs in another thread, and the main thread marks changes: ProjectPrivate::markModified());
        // not if the project was reset since the save started: the auto-save was of the closed project, and the
        // stamp would make the new project count as modified
        QMutexLocker l(&_imp->projectLock);
        if (_imp->resetCount == resetCount) {
            _imp->lastAutoSave = time;
        }
    }

    return filePath;
} // saveProjectInternal

void
Project::autoSave()
{
    ///don't autosave in background mode...
    if ( getApp()->isBackground() || _imp->autoSaveDisabled ) {
        return;
    }
    // nor while the project is closed (Project::reset(), which may wait for the renders in the event loop): the
    // auto-save would be of the closed project, and could finish after the new project is there (this runs in the
    // auto-save thread: an auto-save that started before the reset doesn't stamp the new project, see
    // saveProjectInternal())
    if ( isProjectClosing() ) {
        return;
    }

    QString path = QString::fromUtf8( _imp->getProjectPath().c_str() );
    QString name = QString::fromUtf8( _imp->getProjectFilename().c_str() );
    // not if the project was saved since the auto-save was scheduled: it would mark the saved project as modified
    saveProject_imp(path, name, true, true, 0, 0, eProjectFileFormatNone, true /*onlyIfModified*/);
}

void
Project::triggerAutoSave()
{
    ///Should only be called in the main-thread, that is upon user interaction.
    assert( QThread::currentThread() == qApp->thread() );

    if ( getApp()->isBackground() || !appPTR->isLoaded() || isProjectClosing() ) {
        return;
    }
    {
        QMutexLocker l(&_imp->isLoadingProjectMutex);
        if (_imp->isLoadingProject) {
            return;
        }
    }

    // The project is modified now, not when the auto-save runs: a project closed, reloaded or quit before the
    // auto-save delay, during a playback (which delays the auto-save), or without auto-saves (test mode, a project
    // never saved) didn't ask whether to save the change.
    if ( _imp->markModified() ) {
        QString projectPath = QString::fromUtf8( _imp->getProjectPath().c_str() );
        QString projectFilename = QString::fromUtf8( _imp->getProjectFilename().c_str() );
        Q_EMIT projectNameChanged(projectPath + projectFilename, true); // the title shows the change
    }

    // no auto-saves in test mode (--test): a crash would leave one for the user's next session
    if ( _imp->autoSaveDisabled || appPTR->isTestMode() ) {
        return;
    }

    if ( !hasProjectBeenSavedByUser() && !appPTR->getCurrentSettings()->isAutoSaveEnabledForUnsavedProjects() ) {
        return;
    }

    _imp->autoSaveTimer->start( appPTR->getCurrentSettings()->getAutoSaveDelayMS() );
}

void
Project::onAutoSaveTimerTriggered()
{
    assert( !getApp()->isBackground() );

    if ( !getApp() ) {
        return;
    }
    // no auto-save of a project being closed, or without changes since its last save (see autoSave())
    if ( _imp->resetting || isProjectClosing() || isSaveUpToDate() ) {
        return;
    }

    ///check that all schedulers are not working, and that no save is running, which may fail.
    ///If so launch an auto-save, otherwise, restart the timer.
    bool canAutoSave = !hasNodeRendering() && !getApp()->isShowingDialog() && !isSaveInProgress();

    if (canAutoSave) {
        // "SyncPrivateData ... generally occurs when an effect is about to be saved or copied"
        // (ofxCore.h): the autosave thread can't do it.
        syncOpenFXPrivateData();
        std::shared_ptr<QFutureWatcher<void> > watcher = std::make_shared<QFutureWatcher<void> >();
        QObject::connect( watcher.get(), SIGNAL(finished()), this, SLOT(onAutoSaveFutureFinished()) );
        // Qt6 dropped the run(object, memberFunction) overload; a lambda is the
        // one spelling both versions accept.
        watcher->setFuture( QtConcurrent::run( [this]() { autoSave(); } ) );
        _imp->autoSaveFutures.push_back(watcher);
    } else {
        ///If the auto-save failed because a render or a save is in progress, try every 2 seconds to auto-save.
        ///We don't use the user-provided timeout interval here because it could be an inapropriate value.
        _imp->autoSaveTimer->start(2000);
    }
}

void
Project::syncOpenFXPrivateData()
{
    assert( QThread::currentThread() == qApp->thread() );

    NodesList nodes;
    getNodes_recursive(nodes, true /*onlyActive*/);
    for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( (*it)->isOpenFXNode() ) {
            OfxEffectInstance* effect = dynamic_cast<OfxEffectInstance*>( (*it)->getEffectInstance().get() );
            if (effect) {
                effect->syncPrivateDataForSerialization();
            }
        }
    }
}

void
Project::onAutoSaveFutureFinished()
{
    QFutureWatcherBase* future = qobject_cast<QFutureWatcherBase*>( sender() );

    assert(future);
    for (std::list<std::shared_ptr<QFutureWatcher<void> > >::iterator it = _imp->autoSaveFutures.begin(); it != _imp->autoSaveFutures.end(); ++it) {
        if (it->get() == future) {
            _imp->autoSaveFutures.erase(it);
            break;
        }
    }

    // Mark the project as modified, unless it was saved since (see saveProjectInternal())
    if ( !isSaveUpToDate() ) {
        QString projectPath = QString::fromUtf8( _imp->getProjectPath().c_str() );
        QString projectFilename = QString::fromUtf8( _imp->getProjectFilename().c_str() );
        Q_EMIT projectNameChanged(projectPath + projectFilename, true);
    }
}

bool
Project::findAutoSaveForProject(const QString& projectPath,
                                const QString& projectName,
                                QString* autoSaveFileName,
                                bool includeOlderThanProject,
                                QStringList* otherAutoSaves)
{
    QString projectAbsFilePath = projectPath + projectName;
    QFileInfo projectInfo(projectAbsFilePath);
    if ( !projectInfo.exists() ) {
        return false;
    }
    QDir savesDir(projectPath);
    QStringList entries = savesDir.entryList(QDir::Files | QDir::NoDotAndDotDot);
    QString best;
    QDateTime bestTime;
    QStringList candidates;

    Q_FOREACH (const QString &entry, entries) {
        int projectNameSize;
        if ( (findAutoSaveSuffix(entry, 0, &projectNameSize) == -1) || entry.contains( QString::fromUtf8("RENDER_SAVE") ) ) {
            continue;
        }
        QString filename = projectPath + entry.left(projectNameSize);
        if (filename != projectAbsFilePath) {
            continue;
        }
        const QDateTime time = QFileInfo(projectPath + entry).lastModified();
        if ( !includeOlderThanProject && (time < projectInfo.lastModified()) ) {
            // qDebug() is silenced by QT_NO_DEBUG_OUTPUT: the error log and stderr are always shown
            const QString message = tr("The auto-save %1 is older than the project file: it is not offered.").arg(projectPath + entry);
            std::cerr << message.toStdString() << std::endl;
            appPTR->writeToErrorLog_mt_safe( tr("Auto-save"), QDateTime::currentDateTime(), message, false, LogEntry::LogEntryColor(), true /*printed*/ );
            continue;
        }
        candidates.append(entry);
        if ( best.isEmpty() || (time > bestTime) ) {
            best = entry;
            bestTime = time;
        }
    }
    if ( best.isEmpty() ) {
        return false;
    }
    *autoSaveFileName = best;
    if (otherAutoSaves) {
        candidates.removeAll(best);
        *otherAutoSaves = candidates;
    }

    return true;
}

void
Project::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Settings") );

    _imp->envVars = AppManager::createKnob<KnobPath>( this, tr("Project Paths") );
    _imp->envVars->setName("projectPaths");
    _imp->envVars->setHintToolTip( tr("Specify here project paths. Any path can be used "
                                      "in file paths and can be used between brackets, for example: \n"
                                      "[%1]MyProject.ntp \n"
                                      "You can add as many project paths as you want and can name them as you want. This way it "
                                      "makes it easy to share your projects and move files around."
                                      " You can chain up paths, like so:\n "
                                      "[%1] = <PathToProject> \n"
                                      "[Scene1] = [%1]/Rush/S_01 \n"
                                      "[Shot1] = [Scene1]/Shot001 \n"
                                      "By default if a file-path is NOT absolute (i.e: not starting with '/' "
                                      " on Unix or a drive name on Windows) "
                                      "then it will be expanded using the [%1] path. "
                                      "Absolute paths are treated as normal."
                                      " The [%1] path will be set automatically to "
                                      " the location of the project file when saving and loading a project."
                                      " The [%2] path will also be set automatically for better sharing of projects with reader nodes.").arg( QString::fromUtf8(NATRON_PROJECT_ENV_VAR_NAME) ).arg( QString::fromUtf8(NATRON_OCIO_ENV_VAR_NAME) ) );
    _imp->envVars->setSecret(false);
    _imp->envVars->setMultiPath(true);


    ///Initialize the OCIO Config
    onOCIOConfigPathChanged(appPTR->getOCIOConfigPath(), false);

    page->addKnob(_imp->envVars);

    _imp->formatKnob = AppManager::createKnob<KnobChoice>( this, tr("Project Format") );
    _imp->formatKnob->setHintToolTip( tr("The project format is used as the default workspace size for viewers, the default format for generators, and the default output format for writers.  In most cases this should match your plate resolution.") );
    _imp->formatKnob->setName("outputFormat");

    const std::vector<Format> & appFormats = appPTR->getFormats();
    std::vector<ChoiceOption> entries;
    for (U32 i = 0; i < appFormats.size(); ++i) {
        const Format& f = appFormats[i];
        QString formatStr = ProjectPrivate::generateStringFromFormat(f);
        if ( (f.width() == 1920) && (f.height() == 1080) && (f.getPixelAspectRatio() == 1) ) {
            _imp->formatKnob->setDefaultValue(i, 0);
        }
        if ( !f.getName().empty() ) {
            entries.push_back( ChoiceOption(f.getName(), formatStr.toStdString(), "") );
        } else {
            entries.push_back( ChoiceOption( formatStr.toStdString() ) );
        }

        _imp->builtinFormats.push_back(f);
    }
    _imp->formatKnob->setAddNewLine(false);

    _imp->formatKnob->populateChoices(entries);
    _imp->formatKnob->setAnimationEnabled(false);
    page->addKnob(_imp->formatKnob);

    QObject::connect( _imp->formatKnob.get(), SIGNAL(populated()), this, SLOT(onProjectFormatPopulated()) );

    _imp->addFormatKnob = AppManager::createKnob<KnobButton>( this, tr("New Format...") );
    _imp->addFormatKnob->setName("newFormat");
    page->addKnob(_imp->addFormatKnob);

    _imp->previewMode = AppManager::createKnob<KnobBool>( this, tr("Auto Previews") );
    _imp->previewMode->setName("autoPreviews");
    _imp->previewMode->setHintToolTip( tr("When checked, preview images in the node graph will be "
                                          "refreshed automatically. Disabling this will improve performance.") );
    _imp->previewMode->setAnimationEnabled(false);
    _imp->previewMode->setEvaluateOnChange(false);
    page->addKnob(_imp->previewMode);
    bool autoPreviewEnabled = appPTR->getCurrentSettings()->isAutoPreviewOnForNewProjects();
    _imp->previewMode->setDefaultValue(autoPreviewEnabled, 0);


    _imp->frameRange = AppManager::createKnob<KnobInt>(this, tr("Frame Range"), 2);
    _imp->frameRange->setDefaultValue(1, 0);
    _imp->frameRange->setDefaultValue(250, 1);
    _imp->frameRange->setDimensionName(0, "first");
    _imp->frameRange->setDimensionName(1, "last");
    _imp->frameRange->setEvaluateOnChange(false);
    _imp->frameRange->setName(kProjectParamFrameRange);
    _imp->frameRange->setHintToolTip( tr("The frame range of the project as seen by plug-ins. New viewers are created automatically "
                                         "with this frame-range. By default when the first Read node is created, this range "
                                         "will be set to the "
                                         "sequence legnth, unless the Lock Range parameter is checked.") );
    _imp->frameRange->setAnimationEnabled(false);
    _imp->frameRange->setAddNewLine(false);
    page->addKnob(_imp->frameRange);

    _imp->lockFrameRange = AppManager::createKnob<KnobBool>( this, tr("Lock Range") );
    _imp->lockFrameRange->setName("lockRange");
    _imp->lockFrameRange->setDefaultValue(false);
    _imp->lockFrameRange->setAnimationEnabled(false);
    _imp->lockFrameRange->setHintToolTip( tr("By default when the first Read node is created, this range will be set to the "
                                             "sequence length, unless this parameter is checked.") );
    _imp->lockFrameRange->setEvaluateOnChange(false);
    page->addKnob(_imp->lockFrameRange);

    _imp->frameRate = AppManager::createKnob<KnobDouble>( this, tr("Frame Rate") );
    _imp->frameRate->setName("frameRate");
    _imp->frameRate->setHintToolTip( tr("The frame rate of the project. This will serve as a default value for all effects that don't produce "
                                        "special frame rates.") );
    _imp->frameRate->setAnimationEnabled(false);
    _imp->frameRate->setDefaultValue(24);
    _imp->frameRate->setMinimum(0.);
    _imp->frameRate->setMaximum(std::numeric_limits<int>::max());
    _imp->frameRate->setDisplayMinimum(0.);
    _imp->frameRate->setDisplayMaximum(120.);
    page->addKnob(_imp->frameRate);

    _imp->gpuSupport = AppManager::createKnob<KnobChoice>( this, tr("GPU Rendering") );
    _imp->gpuSupport->setName("gpuRendering");
    {
        std::vector<ChoiceOption> entries;
        entries.push_back(ChoiceOption("Enabled", "", tr("Enable GPU rendering if required resources are available and the plugin supports it.").toStdString()));
        entries.push_back(ChoiceOption("Disabled", "", tr("Disable GPU rendering for all plug-ins.").toStdString()));
        entries.push_back(ChoiceOption("Disabled if background", "", tr("Disable GPU rendering when rendering with NatronRenderer but not in GUI mode.").toStdString()));
        _imp->gpuSupport->populateChoices(entries);
    }
    _imp->gpuSupport->setAnimationEnabled(false);
    _imp->gpuSupport->setHintToolTip( tr("Select when to activate GPU rendering for plug-ins. Note that a GPU API (Metal, CUDA, OpenCL, OpenGL) whose rendering is disabled in Preferences/GPU Rendering is not used, regardless of that value.") );
    _imp->gpuSupport->setEvaluateOnChange(false);
    // enabled by the GPU rendering preferences (any API), by default: the state isn't project data, which an .ntp would save
    // as a change (KnobHelper::hasModificationsForSerialization()) (#2005)
    _imp->gpuSupport->setDefaultEnabled(0, appPTR->getCurrentSettings()->isAnyGPURenderingEnabled());
    page->addKnob(_imp->gpuSupport);

    _imp->natron25AlphaToColor = AppManager::createKnob<KnobBool>( this, tr("Natron 2.5 Alpha to Color") );
    _imp->natron25AlphaToColor->setName("natron25AlphaToColor");
    _imp->natron25AlphaToColor->setDefaultValue(false);
    _imp->natron25AlphaToColor->setAnimationEnabled(false);
    _imp->natron25AlphaToColor->setEvaluateOnChange(false);
    // shown in a project that comes from Natron 2.5, where the user turns it off and on to compare: its edits are undone
    // (a knob that doesn't evaluate on change is not undoable by default, KnobHelper::getCanUndo()) (#2792)
    _imp->natron25AlphaToColor->setCanUndo(true);
    _imp->natron25AlphaToColor->setHintToolTip( tr("Converts alpha-only images to color as Natron 2.5 and earlier did: "
                                                   "an alpha-only image (a matte) that a node gets or renders where it "
                                                   "needs color (RGB or RGBA) has its alpha in red, green and blue, "
                                                   "instead of black. A one-channel layer that is not an alpha (a depth "
                                                   "pass) has its value in red, green, blue and alpha either way. "
                                                   "Natron turns it on when it opens a project saved by Natron 2.5 or "
                                                   "earlier, and the project saves it while it is on; it is off in new "
                                                   "projects.") );
    // hidden from the panel (a compatibility setting, set by the project load; Python sets it by its name), except in a
    // project that comes from Natron 2.5 (ProjectPrivate::showNatron25AlphaToColorIfOn()); secret by default: hidden in
    // a new project, and Restore Defaults keeps it (DockablePanel::onRestoreDefaultsButtonClicked())
    _imp->natron25AlphaToColor->setSecretByDefault(true);
    page->addKnob(_imp->natron25AlphaToColor);

    KnobPagePtr viewsPage = AppManager::createKnob<KnobPage>( this, tr("Views") );

    _imp->viewsList = AppManager::createKnob<KnobPath>( this, tr("Views List") );
    _imp->viewsList->setName("viewsList");
    _imp->viewsList->setHintToolTip( tr("The list of the views in the project") );
    _imp->viewsList->setAnimationEnabled(false);
    _imp->viewsList->setEvaluateOnChange(false);
    // a knob that doesn't evaluate on change is not undoable by default (KnobHelper::getCanUndo()): the rows added,
    // removed and edited in the panel are its undo steps
    _imp->viewsList->setCanUndo(true);
    _imp->viewsList->setAsStringList(true);
    std::list<std::string> defaultViews;
    defaultViews.push_back("Main");
    std::string encodedDefaultViews = _imp->viewsList->encodeToKnobTableFormatSingleCol(defaultViews);
    _imp->viewsList->setDefaultValue(encodedDefaultViews);
    viewsPage->addKnob(_imp->viewsList);

    _imp->setupForStereoButton = AppManager::createKnob<KnobButton>( this, tr("Setup views for stereo") );
    _imp->setupForStereoButton->setName("setupForStereo");
    _imp->setupForStereoButton->setHintToolTip( tr("Quickly setup the views list for stereo") );
    _imp->setupForStereoButton->setEvaluateOnChange(false);
    viewsPage->addKnob(_imp->setupForStereoButton);


    KnobPagePtr LayersPage = AppManager::createKnob<KnobPage>( this, tr("Layers") );

    _imp->defaultLayersList = AppManager::createKnob<KnobLayers>( this, tr("Default Layers") );
    _imp->defaultLayersList->setName("defaultLayers");
    _imp->defaultLayersList->setHintToolTip( tr("The list of the default layers available in layers menus on nodes.") );
    _imp->defaultLayersList->setAnimationEnabled(false);
    _imp->defaultLayersList->setEvaluateOnChange(false);
    // a knob that doesn't evaluate on change is not undoable by default (KnobHelper::getCanUndo()): the rows added,
    // removed and edited in the panel are its undo steps
    _imp->defaultLayersList->setCanUndo(true);
    std::list<std::vector<std::string> > defaultLayers;
    {
        std::vector<ImagePlaneDesc> defaultComponents;
        defaultComponents.push_back(ImagePlaneDesc::getRGBAComponents());
        defaultComponents.push_back(ImagePlaneDesc::getDisparityLeftComponents());
        defaultComponents.push_back(ImagePlaneDesc::getDisparityRightComponents());
        defaultComponents.push_back(ImagePlaneDesc::getBackwardMotionComponents());
        defaultComponents.push_back(ImagePlaneDesc::getForwardMotionComponents());


        for (std::size_t i = 0; i < defaultComponents.size(); ++i) {
            const ImagePlaneDesc& comps = defaultComponents[i];
            std::vector<std::string> row(3);
            row[0] = comps.getPlaneLabel();
            std::string channelsStr;
            const std::vector<std::string>& channels = comps.getChannels();
            for (std::size_t c = 0; c < channels.size(); ++c) {
                if (c > 0) {
                    channelsStr += ' ';
                }
                channelsStr += channels[c];
            }
            row[1] = channelsStr;
            row[2] = comps.getChannelsLabel();
            defaultLayers.push_back(row);
        }
    }
    std::string encodedDefaultLayers = _imp->defaultLayersList->encodeToKnobTableFormat(defaultLayers);
    _imp->defaultLayersList->setDefaultValue(encodedDefaultLayers);
    LayersPage->addKnob(_imp->defaultLayersList);

    KnobPagePtr lutPages = AppManager::createKnob<KnobPage>( this, tr("LUT") );
    std::vector<ChoiceOption> colorSpaces;
    // Keep it in sync with colorspaceParamIndexToEnum(): the choice index is not a ViewerColorSpaceEnum value
    colorSpaces.push_back(ChoiceOption("Linear", "", ""));
    colorSpaces.push_back(ChoiceOption("sRGB", "", ""));
    colorSpaces.push_back(ChoiceOption("Rec.709", "", ""));
    colorSpaces.push_back(ChoiceOption("BT1886", "", ""));

    _imp->colorSpace8u = AppManager::createKnob<KnobChoice>( this, tr("8-Bit LUT") );
    _imp->colorSpace8u->setName("defaultColorSpace8u");
    _imp->colorSpace8u->setHintToolTip( tr("Defines the 1D LUT used to convert to 8-bit image data if an effect cannot process floating-point images.") );
    _imp->colorSpace8u->setAnimationEnabled(false);
    _imp->colorSpace8u->populateChoices(colorSpaces);
    _imp->colorSpace8u->setDefaultValue(1);
    lutPages->addKnob(_imp->colorSpace8u);

    _imp->colorSpace16u = AppManager::createKnob<KnobChoice>( this, tr("16-Bit LUT") );
    _imp->colorSpace16u->setName("defaultColorSpace16u");
    _imp->colorSpace16u->setHintToolTip( tr("Defines the 1D LUT used to convert to 16-bit image data if an effect cannot process floating-point images.") );
    _imp->colorSpace16u->setAnimationEnabled(false);
    _imp->colorSpace16u->populateChoices(colorSpaces);
    _imp->colorSpace16u->setDefaultValue(2);
    lutPages->addKnob(_imp->colorSpace16u);

    _imp->colorSpace32f = AppManager::createKnob<KnobChoice>( this, tr("32-Bit Floating Point LUT ") );
    _imp->colorSpace32f->setName("defaultColorSpace32f");
    _imp->colorSpace32f->setHintToolTip( tr("Defines the 1D LUT used to convert from 32-bit floating-point image data if an effect cannot process floating-point images.") );
    _imp->colorSpace32f->setAnimationEnabled(false);
    _imp->colorSpace32f->populateChoices(colorSpaces);
    _imp->colorSpace32f->setDefaultValue(0);
    lutPages->addKnob(_imp->colorSpace32f);

    // The OpenColorIO configuration, which the project saves (Project::useOcioConfig(), getOcioConfigToSave()); empty
    // in a project saved without one (by Natron 2.5 or earlier, under the OCIO environment variable, or by a script),
    // which gets the one of new projects (applyOcioConfigOfLoadedProject())
    const QString ocioEnvAtStartup = appPTR->getCurrentSettings()->getOcioEnvAtStartup();
    _imp->ocioConfig = AppManager::createKnob<KnobFile>( this, tr("OpenColorIO Configuration") );
    _imp->ocioConfig->setName("ocioConfig");
    _imp->ocioConfig->setHintToolTip( tr("The OpenColorIO configuration of the project, which it saves and uses when it "
                                         "is opened again, on this computer or another: the name of a configuration bundled "
                                         "with %1 (such as natron or nuke-default), the path of a config.ocio file (it may "
                                         "start with a project path, such as [Project]/; a file in the folder of the project "
                                         "is saved as [Project]/...), or the URI of a configuration "
                                         "built into OpenColorIO, by its versioned name (such as "
                                         "ocio://studio-config-v5.0.0_aces-v2.1_ocio-v2.6). A new project gets the "
                                         "configuration of the preferences (Color Management), or none while the OCIO "
                                         "environment variable overrides it: the project then saves the variable only if "
                                         "it names a file in the folder of the project. The OpenColorIO plug-ins read the configuration "
                                         "when the first OpenColorIO node of the session is made: after a "
                                         "change, or to open a project with another configuration once OpenColorIO nodes have "
                                         "been made in this session, restart %1 and open the project first. If the OCIO environment variable was set when %1 started, it "
                                         "overrides this parameter, which is then read-only.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _imp->ocioConfig->setAnimationEnabled(false);
    _imp->ocioConfig->setEvaluateOnChange(false);
    _imp->ocioConfig->setDefaultEnabled( 0, ocioEnvAtStartup.isEmpty() );
    lutPages->addKnob(_imp->ocioConfig);

    _imp->ocioConfigOverride = AppManager::createKnob<KnobString>( this, tr("OCIO Environment Variable") );
    _imp->ocioConfigOverride->setName("ocioConfigOverride");
    _imp->ocioConfigOverride->setHintToolTip( tr("The OCIO environment variable, set when %1 started: it overrides the "
                                                 "OpenColorIO configuration of the project, which saves it only if it names a "
                                                 "file in the folder of the project, as [Project]/...").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _imp->ocioConfigOverride->setIsPersistent(false);
    _imp->ocioConfigOverride->setAnimationEnabled(false);
    _imp->ocioConfigOverride->setEvaluateOnChange(false);
    _imp->ocioConfigOverride->setDefaultEnabled(0, false);
    _imp->ocioConfigOverride->setDefaultValue( ocioEnvAtStartup.toStdString() );
    _imp->ocioConfigOverride->setSecretByDefault( ocioEnvAtStartup.isEmpty() );
    lutPages->addKnob(_imp->ocioConfigOverride);

    KnobPagePtr infoPage = AppManager::createKnob<KnobPage>( this, tr("Info").toStdString() );

    _imp->projectName = AppManager::createKnob<KnobString>( this, tr("Project Name") );
    _imp->projectName->setName("projectName");
    _imp->projectName->setIsPersistent(false);
//    _imp->projectName->setAsLabel();
    _imp->projectName->setDefaultEnabled(0, false);
    _imp->projectName->setAnimationEnabled(false);
    _imp->projectName->setDefaultValue(NATRON_PROJECT_UNTITLED);
    infoPage->addKnob(_imp->projectName);

    _imp->projectPath = AppManager::createKnob<KnobString>( this, tr("Project path") );
    _imp->projectPath->setName("projectPath");
    _imp->projectPath->setIsPersistent(false);
    _imp->projectPath->setAnimationEnabled(false);
    _imp->projectPath->setDefaultEnabled(0, false);
    // _imp->projectPath->setAsLabel();
    infoPage->addKnob(_imp->projectPath);

    _imp->natronVersion = AppManager::createKnob<KnobString>( this, tr("Saved With") );
    _imp->natronVersion->setName(kProjectParamSoftwareVersion);
    _imp->natronVersion->setHintToolTip( tr("The version of %1 that saved this project for the last time.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    // _imp->natronVersion->setAsLabel();
    _imp->natronVersion->setDefaultEnabled(0, false);
    _imp->natronVersion->setEvaluateOnChange(false);
    _imp->natronVersion->setAnimationEnabled(false);

    _imp->natronVersion->setDefaultValue( generateUserFriendlyNatronVersionName() );
    infoPage->addKnob(_imp->natronVersion);

    _imp->originalAuthorName = AppManager::createKnob<KnobString>( this, tr("Original Author") );
    _imp->originalAuthorName->setName("originalAuthor");
    _imp->originalAuthorName->setHintToolTip( tr("The user name and host name of the original author of the project.") );
    //_imp->originalAuthorName->setAsLabel();
    _imp->originalAuthorName->setDefaultEnabled(0, false);
    _imp->originalAuthorName->setEvaluateOnChange(false);
    _imp->originalAuthorName->setAnimationEnabled(false);
    std::string authorName = generateGUIUserName();
    _imp->originalAuthorName->setDefaultValue(authorName);
    infoPage->addKnob(_imp->originalAuthorName);

    _imp->lastAuthorName = AppManager::createKnob<KnobString>( this, tr("Last Author") );
    _imp->lastAuthorName->setName(kProjectParamLastAuthor);
    _imp->lastAuthorName->setHintToolTip( tr("The user name and host name of the last author of the project.") );
    // _imp->lastAuthorName->setAsLabel();
    _imp->lastAuthorName->setDefaultEnabled(0, false);
    _imp->lastAuthorName->setEvaluateOnChange(false);
    _imp->lastAuthorName->setAnimationEnabled(false);
    _imp->lastAuthorName->setDefaultValue(authorName);
    infoPage->addKnob(_imp->lastAuthorName);


    _imp->projectCreationDate = AppManager::createKnob<KnobString>( this, tr("Created On") );
    _imp->projectCreationDate->setName("creationDate");
    _imp->projectCreationDate->setHintToolTip( tr("The creation date of the project.") );
    //_imp->projectCreationDate->setAsLabel();
    _imp->projectCreationDate->setDefaultEnabled(0, false);
    _imp->projectCreationDate->setEvaluateOnChange(false);
    _imp->projectCreationDate->setAnimationEnabled(false);
    _imp->projectCreationDate->setDefaultValue( QDateTime::currentDateTime().toString().toStdString() );
    infoPage->addKnob(_imp->projectCreationDate);

    _imp->saveDate = AppManager::createKnob<KnobString>( this, tr("Last Saved On") );
    _imp->saveDate->setName(kProjectParamLastSaveDate);
    _imp->saveDate->setHintToolTip( tr("The date this project was last saved.") );
    //_imp->saveDate->setAsLabel();
    _imp->saveDate->setDefaultEnabled(0, false);
    _imp->saveDate->setEvaluateOnChange(false);
    _imp->saveDate->setAnimationEnabled(false);
    infoPage->addKnob(_imp->saveDate);

    KnobStringPtr comments = AppManager::createKnob<KnobString>( this, tr("Comments") );
    comments->setName("comments");
    comments->setHintToolTip( tr("This area is a good place to write some information about the project such as its authors, license "
                                 "and anything worth mentioning about it.") );
    comments->setAsMultiLine();
    comments->setAnimationEnabled(false);
    infoPage->addKnob(comments);

    KnobPagePtr pythonPage = AppManager::createKnob<KnobPage>( this, tr("Python") );
    _imp->onProjectLoadCB = AppManager::createKnob<KnobString>( this, tr("After Project Loaded") );
    _imp->onProjectLoadCB->setName("afterProjectLoad");
    _imp->onProjectLoadCB->setHintToolTip( tr("Add here the name of a Python-defined function that will be called each time this project "
                                              "is loaded either from an auto-save or by a user action. It will be called immediately after all "
                                              "nodes are re-created. This callback will not be called when creating new projects.\n "
                                              "The signature of the callback is: callback(app) where:\n"
                                              "- app: points to the current application instance.") );
    _imp->onProjectLoadCB->setAnimationEnabled(false);
    std::string onProjectLoad = appPTR->getCurrentSettings()->getDefaultOnProjectLoadedCB();
    _imp->onProjectLoadCB->setDefaultValue(onProjectLoad);
    pythonPage->addKnob(_imp->onProjectLoadCB);


    _imp->onProjectSaveCB = AppManager::createKnob<KnobString>( this, tr("Before Project Save") );
    _imp->onProjectSaveCB->setName("beforeProjectSave");
    _imp->onProjectSaveCB->setHintToolTip( tr("Add here the name of a Python-defined function that will be called each time this project "
                                              "is saved by the user. This will be called prior to actually saving the project and can be used "
                                              "to change the filename of the file.\n"
                                              "The signature of the callback is: callback(filename,app,autoSave) where:\n"
                                              "- filename: points to the filename under which the project will be saved"
                                              "- app: points to the current application instance\n"
                                              "- autoSave: True if the save was called due to an auto-save, False otherwise\n"
                                              "You should return the new filename under which the project should be saved.") );
    _imp->onProjectSaveCB->setAnimationEnabled(false);
    std::string onProjectSave = appPTR->getCurrentSettings()->getDefaultOnProjectSaveCB();
    _imp->onProjectSaveCB->setDefaultValue(onProjectSave);
    pythonPage->addKnob(_imp->onProjectSaveCB);

    _imp->onProjectCloseCB = AppManager::createKnob<KnobString>( this, tr("Before Project Close") );
    _imp->onProjectCloseCB->setName("beforeProjectClose");
    _imp->onProjectCloseCB->setHintToolTip( tr("Add here the name of a Python-defined function that will be called each time this project "
                                               "is closed or if the user closes the application while this project is opened. This is called "
                                               "prior to removing anything from the project.\n"
                                               "The signature of the callback is: callback(app) where:\n"
                                               "- app: points to the current application instance.") );
    _imp->onProjectCloseCB->setAnimationEnabled(false);
    std::string onProjectClose = appPTR->getCurrentSettings()->getDefaultOnProjectCloseCB();
    _imp->onProjectCloseCB->setValue(onProjectClose);
    pythonPage->addKnob(_imp->onProjectCloseCB);

    _imp->onNodeCreated = AppManager::createKnob<KnobString>( this, tr("After Node Created") );
    _imp->onNodeCreated->setName("afterNodeCreated");
    _imp->onNodeCreated->setHintToolTip( tr("Add here the name of a Python-defined function that will be called each time a node "
                                            "is created. The boolean variable userEdited will be set to True if the node was created "
                                            "by the user or False otherwise (such as when loading a project, or pasting a node).\n"
                                            "The signature of the callback is: callback(thisNode, app, userEdited) where:\n"
                                            "- thisNode: the node which has just been created\n"
                                            "- userEdited: a boolean indicating whether the node was created by user interaction or from "
                                            "a script/project load/copy-paste\n"
                                            "- app: points to the current application instance.") );
    _imp->onNodeCreated->setAnimationEnabled(false);
    std::string onNodeCreated = appPTR->getCurrentSettings()->getDefaultOnNodeCreatedCB();
    _imp->onNodeCreated->setDefaultValue(onNodeCreated);
    pythonPage->addKnob(_imp->onNodeCreated);

    _imp->onNodeDeleted = AppManager::createKnob<KnobString>( this, tr("Before Node Removal") );
    _imp->onNodeDeleted->setName("beforeNodeRemoval");
    _imp->onNodeDeleted->setHintToolTip( tr("Add here the name of a Python-defined function that will be called each time a node "
                                            "is about to be deleted. This function will not be called when the project is closing.\n"
                                            "The signature of the callback is: callback(thisNode, app) where:\n"
                                            "- thisNode: the node about to be deleted\n"
                                            "- app: points to the current application instance.") );
    _imp->onNodeDeleted->setAnimationEnabled(false);
    std::string onNodeDelete = appPTR->getCurrentSettings()->getDefaultOnNodeDeleteCB();
    _imp->onNodeDeleted->setDefaultValue(onNodeDelete);
    pythonPage->addKnob(_imp->onNodeDeleted);


    comments->setAsMultiLine();
    comments->setAnimationEnabled(false);
    infoPage->addKnob(comments);

    setOcioConfigOfNewProject();

    Q_EMIT knobsInitialized();
} // initializeKnobs

// A format spec, "name widthxheight [pixel aspect ratio]": what App.addFormat() reads, and the label of the formats
// in the outputFormat menu (ProjectPrivate::generateStringFromFormat()), which the Python project exporter writes.
// Spaces are allowed around the x, and in the name, which is kept exactly (the New Format dialog allows any name).
struct ParsedFormatSpec
{
    Format format;
    QString error; // why the spec is invalid; empty if it is valid
};

static ParsedFormatSpec
parseFormatSpec(const QString& spec)
{
    ParsedFormatSpec ret;
    const QString str = spec.trimmed();

    if ( str.isEmpty() ) {
        ret.error = QString::fromUtf8("the spec is empty");

        return ret;
    }
    const int foundX = str.lastIndexOf( QLatin1Char('x') );
    if (foundX == -1) {
        ret.error = QString::fromUtf8("no \"x\" between the width and the height");

        return ret;
    }
    // the width is the word before the x (spaces allowed between them), the name is what comes before it
    int widthEnd = foundX;
    while ( widthEnd > 0 && str[widthEnd - 1].isSpace() ) {
        --widthEnd;
    }
    int widthStart = widthEnd;
    while ( widthStart > 0 && !str[widthStart - 1].isSpace() ) {
        --widthStart;
    }
    const QString widthStr = str.mid(widthStart, widthEnd - widthStart);
    const QString name = str.left(widthStart).trimmed();
    static const QRegularExpression spaces( QString::fromUtf8("\\s+") );
    const QStringList right = str.mid(foundX + 1).split(spaces, Qt::SkipEmptyParts);
    bool widthOk = false;
    const int width = widthStr.toInt(&widthOk);
    static const QRegularExpression digit( QString::fromUtf8("\\d") );
    if ( !widthOk && !str.mid(foundX + 1).contains(digit) ) {
        // e.g. "Box" or "Max HD": the x is in the name, there is no size
        ret.error = QString::fromUtf8("no size \"widthxheight\"");

        return ret;
    }
    if ( widthStr.isEmpty() ) {
        ret.error = QString::fromUtf8("no width before the x");

        return ret;
    }
    if ( right.isEmpty() ) {
        ret.error = QString::fromUtf8("no height after the x");

        return ret;
    }
    if ( !widthOk || (width <= 0) ) {
        ret.error = QString::fromUtf8("the width \"%1\" is not a positive integer").arg(widthStr);

        return ret;
    }
    bool ok = false;
    const int height = right.first().toInt(&ok);
    if ( !ok || (height <= 0) ) {
        ret.error = QString::fromUtf8("the height \"%1\" is not a positive integer").arg( right.first() );

        return ret;
    }
    double par = 1.;
    if (right.size() > 1) {
        par = right[1].toDouble(&ok);
        if ( !ok || !(par > 0.) || !std::isfinite(par) ) {
            ret.error = QString::fromUtf8("the pixel aspect ratio \"%1\" is not a positive number").arg(right[1]);

            return ret;
        }
    }
    if (right.size() > 2) {
        ret.error = QString::fromUtf8("unexpected \"%1\" after the pixel aspect ratio").arg( right.mid(2).join( QLatin1Char(' ') ) );

        return ret;
    }
    ret.format = Format(0, 0, width, height, name.toStdString(), par);

    return ret;
} // parseFormatSpec

// don't return a reference to a mutex-protected object!
void
Project::getProjectDefaultFormat(Format *f) const
{
    assert(f);
    QMutexLocker l(&_imp->formatMutex);
    ChoiceOption formatSpec = _imp->formatKnob->getActiveEntry();
    // use the label here, because the id does not contain the format specifications.
    // see ProjectPrivate::generateStringFromFormat()
//#pragma message WARN("TODO: can't we store the format somewhere instead of parsing the label???")
    const ParsedFormatSpec parsed = parseFormatSpec( QString::fromUtf8( formatSpec.label.c_str() ) );
    if ( parsed.error.isEmpty() ) {
        *f = parsed.format;
    } else {
        _imp->findFormat(_imp->formatKnob->getValue(), f);
    }
}

bool
Project::getProjectFormatAtIndex(int index,
                                 Format* f) const
{
    assert(f);
    QMutexLocker l(&_imp->formatMutex);

    return _imp->findFormat(index, f);
}

int
Project::currentFrame() const
{
    return _imp->timeline->currentFrame();
}

int
Project::tryAddProjectFormat(const Format & f, bool* existed)
{
    QMutexLocker l(&_imp->formatMutex); // recursive: the callers hold it too
    if ( ( f.left() >= f.right() ) || ( f.bottom() >= f.top() ) ) {
        return -1;
    }

    std::list<Format>::iterator foundFormat = std::find(_imp->builtinFormats.begin(), _imp->builtinFormats.end(), f);
    if ( foundFormat != _imp->builtinFormats.end() ) {
        *existed = true;
        return std::distance(_imp->builtinFormats.begin(), foundFormat);
    } else {
        foundFormat = std::find(_imp->additionalFormats.begin(), _imp->additionalFormats.end(), f);
        if ( foundFormat != _imp->additionalFormats.end() ) {
            *existed = true;
            return std::distance(_imp->additionalFormats.begin(), foundFormat) + _imp->builtinFormats.size();
        }
    }

    std::vector<ChoiceOption> entries;
    for (std::list<Format>::iterator it = _imp->builtinFormats.begin(); it != _imp->builtinFormats.end(); ++it) {
        const Format & f = *it;
        QString formatStr = ProjectPrivate::generateStringFromFormat(f);
        if ( !f.getName().empty() ) {
            entries.push_back( ChoiceOption(f.getName(), formatStr.toStdString(), "") );
        } else {
            entries.push_back( ChoiceOption( formatStr.toStdString() ) );
        }
    }
    for (std::list<Format>::iterator it = _imp->additionalFormats.begin(); it != _imp->additionalFormats.end(); ++it) {
        const Format & f = *it;
        QString formatStr = ProjectPrivate::generateStringFromFormat(f);
        if ( !f.getName().empty() ) {
            entries.push_back( ChoiceOption(f.getName(), formatStr.toStdString(), "") );
        } else {
            entries.push_back( ChoiceOption( formatStr.toStdString() ) );
        }
    }
    QString formatStr = ProjectPrivate::generateStringFromFormat(f);
    _imp->additionalFormats.push_back(f);
    if ( !f.getName().empty() ) {
        _imp->formatKnob->appendChoice( ChoiceOption(f.getName(), formatStr.toStdString(), "") );
    } else {
        _imp->formatKnob->appendChoice( ChoiceOption( formatStr.toStdString() ) );
    }

    return ( _imp->builtinFormats.size() + _imp->additionalFormats.size() ) - 1;
}

void
Project::setProjectDefaultFormat(const Format & f)
{
    QMutexLocker l(&_imp->formatMutex); // recursive: the callers hold it too
    bool existed;
    int index = tryAddProjectFormat(f, &existed);

    // with formatMutex held, which comes before the format menu's lock: what responds to the change on this thread
    // may read the project format again (the mutex is recursive)
    _imp->formatKnob->setValue(index);
}

void
Project::getProjectFormatEntries(std::vector<ChoiceOption>* formatStrings,
                                 int* currentValue) const
{
    *formatStrings = _imp->formatKnob->getEntries_mt_safe();
    *currentValue = _imp->formatKnob->getValue();
}

bool
Project::getFormatNameFromRect(const RectI& rect, double par, std::string* name) const
{
    // First try to find the format in the project formats, they have a good chance to be named
    bool foundFormat = false;
    Format f;
    {
        QMutexLocker k(&_imp->formatMutex);

        for (std::list<Format>::const_iterator it = _imp->builtinFormats.begin(); it != _imp->builtinFormats.end(); ++it) {
            if (it->x1 == rect.x1 && it->y1 == rect.y1 && it->x2 == rect.x2 && it->y2 == rect.y2 && par == it->getPixelAspectRatio()) {
                f = *it;
                foundFormat = true;
                break;
            }
        }
        if (!foundFormat) {
            for (std::list<Format>::const_iterator it = _imp->additionalFormats.begin(); it != _imp->additionalFormats.end(); ++it) {
                if (it->x1 == rect.x1 && it->y1 == rect.y1 && it->x2 == rect.x2 && it->y2 == rect.y2 && par == it->getPixelAspectRatio()) {
                    f = *it;
                    foundFormat = true;
                    break;
                }
            }
        }
    }
    name->clear();
    if (foundFormat) {
        *name = f.getName();
    }
    return !name->empty();
}

int
Project::getProjectViewsCount() const
{
    std::list<std::vector<std::string> > pairs;

    _imp->viewsList->getTable(&pairs);

    return (int)pairs.size();
}

bool
Project::isGPURenderingEnabledInProject() const
{
    if (!appPTR->getCurrentSettings()->isAnyGPURenderingEnabled()) {
        return false;
    }
    int index = _imp->gpuSupport->getValue();

    if (index == 0) {
        return true;
    } else if (index == 1) {
        return false;
    } else if (index == 2) {
        return !getApp()->isBackground();
    }
    assert(false);

    return false;
}

std::list<ImagePlaneDesc>
Project::getProjectDefaultLayers() const
{
    // This is called several times per node each time the layer menus of the nodes are refreshed (e.g. on
    // all the nodes downstream of a parameter that changes the metadata): decode the table only when the
    // value of the parameter is not the one decoded last.
    const std::string encodedTable = _imp->defaultLayersList->getValue();
    {
        QMutexLocker k(&_imp->defaultLayersCacheMutex);
        // the initial entry is right too: the empty value decodes to no layers
        if (_imp->defaultLayersCacheKey == encodedTable) {
            return _imp->defaultLayersCache;
        }
    }

    std::list<ImagePlaneDesc> ret;
    std::list<std::vector<std::string> > table;

    ++_imp->defaultLayersDecodeCount;
    _imp->defaultLayersList->decodeFromKnobTableFormat(encodedTable, &table);
    for (std::list<std::vector<std::string> >::iterator it = table.begin();
         it != table.end(); ++it) {

        const std::string& planeLabel = (*it)[0];
        std::string planeID = planeLabel;
        std::string componentsLabel;

        // The layers knob only propose the user to display the label of the plane desc,
        // but we need to recover the ID for the built-in planes to ensure compatibility
        // with the old Nuke multi-plane suite.
        if (planeID == kNatronColorPlaneLabel) {
            planeID = kNatronColorPlaneID;
        } else if (planeID == kNatronBackwardMotionVectorsPlaneLabel) {
            planeID = kNatronBackwardMotionVectorsPlaneID;
            componentsLabel = kNatronMotionComponentsLabel;
        } else if (planeID == kNatronForwardMotionVectorsPlaneLabel) {
            planeID = kNatronForwardMotionVectorsPlaneID;
            componentsLabel = kNatronMotionComponentsLabel;
        } else if (planeID == kNatronDisparityLeftPlaneLabel) {
            planeID = kNatronDisparityLeftPlaneID;
            componentsLabel = kNatronDisparityComponentsLabel;
        } else if (planeID == kNatronDisparityRightPlaneLabel) {
            planeID = kNatronDisparityRightPlaneID;
            componentsLabel = kNatronDisparityComponentsLabel;
        }

        bool found = false;
        for (std::list<ImagePlaneDesc>::const_iterator it2 = ret.begin(); it2 != ret.end(); ++it2) {
            if (it2->getPlaneID() == planeID) {
                found = true;
                break;
            }
        }
        if (!found) {
            std::vector<std::string> componentsName;
            QString str = QString::fromUtf8( (*it)[1].c_str() );
            QStringList channels = str.split( QLatin1Char(' ') );
            componentsName.resize( channels.size() );
            for (int i = 0; i < channels.size(); ++i) {
                componentsName[i] = channels[i].toStdString();
            }
            ImagePlaneDesc c( planeID, planeLabel, componentsLabel, componentsName );
            ret.push_back(c);
        }
    }

    {
        QMutexLocker k(&_imp->defaultLayersCacheMutex);
        _imp->defaultLayersCacheKey = encodedTable;
        _imp->defaultLayersCache = ret;
    }

    return ret;
}

unsigned int
Project::takeDefaultLayersDecodeCountForTesting() const
{
    return _imp->defaultLayersDecodeCount.exchange(0);
}

void
Project::addProjectDefaultLayer(const ImagePlaneDesc& comps)
{
    const std::vector<std::string>& channels = comps.getChannels();
    std::vector<std::string> row(2);

    row[0] = comps.getPlaneLabel();
    std::string channelsStr;
    for (std::size_t i = 0; i < channels.size(); ++i) {
        channelsStr += channels[i];
        if ( i < (channels.size() - 1) ) {
            channelsStr += ' ';
        }
    }
    row[1] = channelsStr;
    _imp->defaultLayersList->appendRow(row);
}

std::vector<std::string>
Project::getProjectDefaultLayerNames() const
{
    std::vector<std::string> ret;
    std::list<std::vector<std::string> > pairs;

    _imp->defaultLayersList->getTable(&pairs);
    for (std::list<std::vector<std::string> >::iterator it = pairs.begin();
         it != pairs.end(); ++it) {
        bool found = false;
        for (std::size_t i = 0; i < ret.size(); ++i) {
            if (ret[i] == (*it)[0]) {
                found = true;
                break;
            }
        }
        if (!found) {
            ret.push_back( (*it)[0] );
        }
    }

    return ret;
}

const std::vector<std::string>&
Project::getProjectViewNames() const
{
    ///Tls is needed to implement getViewName in the multi-plane suite
    std::vector<std::string>& tls = _imp->tlsData->getOrCreateTLSData()->viewNames;

    tls.clear();

    std::list<std::vector<std::string> > pairs;
    _imp->viewsList->getTable(&pairs);
    for (std::list<std::vector<std::string> >::iterator it = pairs.begin();
         it != pairs.end(); ++it) {
        tls.push_back( (*it)[0] );
    }

    return tls;
}

void
Project::setupProjectForStereo()
{
    std::list<std::string> views;

    views.push_back("Left");
    views.push_back("Right");
    std::string encoded = _imp->viewsList->encodeToKnobTableFormatSingleCol(views);
    _imp->viewsList->setValue(encoded);
}

void
Project::createProjectViews(const std::vector<std::string>& views)
{
    std::list<std::string> pairs;

    _imp->viewsList->getTableSingleCol(&pairs);

    for (std::size_t i = 0; i < views.size(); ++i) {
        bool found = false;
        for (std::list<std::string>::iterator it = pairs.begin(); it != pairs.end(); ++it) {
            if ( StrUtils::iequals(*it, views[i]) ) {
                found = true;
                break;
            }
        }
        if ( found || views[i].empty() ) {
            continue;
        }
        std::string view = views[i];
        view[0] = std::toupper(view[0]);
        pairs.push_back(view);
    }
    std::string encoded = _imp->viewsList->encodeToKnobTableFormatSingleCol(pairs);
    _imp->viewsList->setValue(encoded);
}

QString
Project::getProjectFilename() const
{
    return QString::fromUtf8( _imp->getProjectFilename().c_str() );
}

QString
Project::getLastAutoSaveFilePath() const
{
    QMutexLocker l(&_imp->projectLock);

    return _imp->lastAutoSaveFilePath;
}

bool
Project::hasEverAutoSaved() const
{
    return !getLastAutoSaveFilePath().isEmpty();
}

QString
Project::getProjectPath() const
{
    return QString::fromUtf8( _imp->getProjectPath().c_str() );
}

bool
Project::hasProjectBeenSavedByUser() const
{
    QMutexLocker l(&_imp->projectLock);

    return _imp->hasProjectBeenSavedByUser;
}

bool
Project::isAutoPreviewEnabled() const
{
    return _imp->previewMode->getValue();
}

void
Project::toggleAutoPreview()
{
    _imp->previewMode->setValue( !_imp->previewMode->getValue() );
}

TimeLinePtr Project::getTimeLine() const
{
    return _imp->timeline;
}

void
Project::getAdditionalFormats(std::list<Format> *formats) const
{
    assert(formats);
    QMutexLocker l(&_imp->formatMutex);
    *formats = _imp->additionalFormats;
}

bool
Project::isSaveUpToDate() const
{
    QMutexLocker l(&_imp->projectLock);

    return _imp->ageSinceLastSave == _imp->lastAutoSave;
}

NodesRestoreStatus
Project::load(const ProjectSerialization & obj,
              const QString& name,
              const QString& path)
{
    const NodesRestoreStatus status = _imp->restoreFromSerialization(obj, name, path);

    // the state that the file has, which an older Natron saved, came from the preferences of the computer that saved
    // it (#2005)
    _imp->gpuSupport->setDefaultEnabled(0, appPTR->getCurrentSettings()->isAnyGPURenderingEnabled());

    return status;
}

void
Project::beginKnobsValuesChanged(ValueChangedReasonEnum /*reason*/)
{
}

void
Project::endKnobsValuesChanged(ValueChangedReasonEnum /*reason*/)
{
}

///this function is only called on the main thread
bool
Project::onKnobValueChanged(KnobI* knob,
                            ValueChangedReasonEnum reason,
                            double /*time*/,
                            ViewSpec /*view*/,
                            bool /*originatedFromMainThread*/)
{
    bool ret = true;
    bool shouldAutoSave = false;

    if ( knob == _imp->viewsList.get() ) {
        /**
         * All cache entries are linked to a view index which may no longer be correct since the user changed the project settings.
         * The only way to overcome this is to wipe the cache.
         **/
        appPTR->clearAllCaches();

        std::vector<std::string> viewNames = getProjectViewNames();
        getApp()->setupViewersForViews(viewNames);
        // the views changed: the nodes get them in their clip preferences, also after a change that is not a user
        // edit, Restore Defaults (#2788)
        if ( !isLoadingProject() ) {
            forceComputeInputDependentDataOnAllTrees();
        }
        Q_EMIT projectViewsChanged();
        shouldAutoSave = true;
    } else if  ( knob == _imp->defaultLayersList.get() ) {
        // the nodes rebuild their layer menus, also after a change that is not a user edit: Restore Defaults,
        // app.addProjectLayer() (#2787)
        if ( !isLoadingProject() ) {
            forceComputeInputDependentDataOnAllTrees();
        }
        shouldAutoSave = true;
    } else if ( knob == _imp->setupForStereoButton.get() ) {
        setupProjectForStereo();
        shouldAutoSave = true;
    } else if ( knob == _imp->formatKnob.get() ) {
        int index = _imp->formatKnob->getValue();
        Format frmt;
        bool found;
        {
            QMutexLocker l(&_imp->formatMutex);
            found = _imp->findFormat(index, &frmt);
        }
        NodesList nodes;
        getNodes_recursive(nodes, true);

        // Refresh nodes with a format parameter
        std::vector<ChoiceOption> entries = _imp->formatKnob->getEntries_mt_safe();
        for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
            (*it)->refreshFormatParamChoice(entries, index, false);
            // a value left at a normalised default of the former format is now a change, which the project saves:
            // the next load would give it the default of this format (#3160)
            const KnobsVec& knobs = (*it)->getKnobs();
            for (KnobsVec::const_iterator k = knobs.begin(); k != knobs.end(); ++k) {
                KnobDouble* isDouble = dynamic_cast<KnobDouble*>( k->get() );
                if ( isDouble && isDouble->getDefaultValuesAreNormalized() ) {
                    isDouble->computeHasModifications();
                }
            }
        }
        if (found) {
            if (reason == eValueChangedReasonUserEdited) {
                ///Increase all nodes age in the project so all cache is invalidated: some effects images might rely on the project format
                for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
                    (*it)->incrementKnobsAge();
                }


            }
            ///Format change, hence probably the PAR so run getClipPreferences again
            forceComputeInputDependentDataOnAllTrees();
            Q_EMIT formatChanged(frmt);
            shouldAutoSave = true;
        }
    } else if ( knob == _imp->addFormatKnob.get() ) {
        Q_EMIT mustCreateFormat();
    } else if ( knob == _imp->colorSpace8u.get() ||
                knob == _imp->colorSpace16u.get() ||
                knob == _imp->colorSpace32f.get() ) {
        if ( !isLoadingProject() ) {
            // These LUTs are used to convert images between bit depths, in the nodes and in the viewers, but they
            // are neither in the node hash nor in the viewer cache key: change the hash of all the nodes, so that
            // the images and textures computed with the previous LUTs are not used (#1116), and render again.
            NodesList nodes;
            getNodes_recursive(nodes, true);
            for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
                (*it)->incrementKnobsAge();
            }
            getApp()->renderAllViewers(true);
        }
    } else if ( knob == _imp->natron25AlphaToColor.get() ) {
        if ( !isLoadingProject() ) {
            // The conversion is in the hash of every node (Node::computeHashInternal()), and a Roto that draws only A
            // outputs RGBA with it (RotoPaint::getPreferredMetadata()): new hashes, new metadata, render again.
            NodesList nodes;
            getNodes_recursive(nodes, true);
            for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
                (*it)->incrementKnobsAge();
            }
            forceComputeInputDependentDataOnAllTrees();
            getApp()->renderAllViewers(true);
        }
        shouldAutoSave = true;
    } else if ( knob == _imp->previewMode.get() ) {
        Q_EMIT autoPreviewChanged( _imp->previewMode->getValue() );
        shouldAutoSave = true;
    }  else if ( knob == _imp->frameRate.get() ) {
        forceComputeInputDependentDataOnAllTrees();
        shouldAutoSave = true;
    } else if ( knob == _imp->frameRange.get() ) {
        // The frame range of a node may follow the project's (e.g. a DiskCache node set to "Project frame range"),
        // but the node hash, under which the frame range and the other action results are cached, doesn't depend
        // on it (#1812)
        NodesList nodes;
        getNodes_recursive(nodes, false);
        for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
            EffectInstancePtr effect = (*it)->getEffectInstance();
            // A node is in its group before load() creates its effect, and loading a Read node may change the project range
            if (effect) {
                effect->clearActionsCache();
            }
        }
        int first = _imp->frameRange->getValue(0);
        int last = _imp->frameRange->getValue(1);
        Q_EMIT frameRangeChanged(first, last);
        shouldAutoSave = true;
    } else if ( knob == _imp->gpuSupport.get() ) {

        refreshOpenGLRenderingFlagOnNodes();
        shouldAutoSave = true;
    } else if ( ( knob == _imp->ocioConfig.get() ) && (reason != eValueChangedReasonTimeChanged) ) {
        const std::string config = _imp->ocioConfig->getValue();
        if (!_imp->ocioConfigApplied) {
            // a project loads: applyOcioConfigOfLoadedProject() uses it
        } else if ( config.empty() ) {
            // Restore Defaults: the configuration of new projects
            setOcioConfigOfNewProject();
        } else if ( isRunningPythonProjectScript() ) {
            // a Python project that sets its configuration after its first node: it is the configuration that the
            // project was saved with, which the note at the end of the load tells about if its nodes don't use it
            _imp->ocioConfigSavedWithProject = true;
            useOcioConfig(config, &_imp->ocioConfigFailure);
        } else {
            QString reason;
            if ( !useOcioConfig(config, &reason) ) {
                // the project keeps it, and uses it when it is opened again
                _imp->ocioConfigNote = tr("The project's OpenColorIO configuration is now %1, but its nodes keep using %2: %3")
                                       .arg( QString::fromUtf8( config.c_str() ), qEnvironmentVariable(NATRON_OCIO_ENV_VAR_NAME), reason );
                Dialogs::warningDialog( "OpenColorIO", _imp->ocioConfigNote.toStdString() );
            }
        }
        shouldAutoSave = true;
    } else {
        ret = false;
    }

    // others knobs that should trigger auto save
    if ( knob == _imp->colorSpace8u.get() ||
         knob == _imp->colorSpace16u.get() ||
         knob == _imp->colorSpace32f.get() ||
         knob == _imp->lockFrameRange.get() ||
         knob == _imp->onProjectLoadCB.get() ||
         knob == _imp->onProjectSaveCB.get() ||
         knob == _imp->onProjectCloseCB.get() ||
         knob == _imp->onNodeCreated.get() ||
         knob == _imp->onNodeDeleted.get() ||
         knob == _imp->envVars.get() )
    {
        shouldAutoSave = true;
    }

    // a change of the project's settings: modified (triggerAutoSave() shows it in the title), and auto-saved
    if ( shouldAutoSave && !UnchangedValuesScope::contains(knob) ) {
        if ( QThread::currentThread() == qApp->thread() ) {
            triggerAutoSave();
        }
        // also where triggerAutoSave() doesn't mark it (in background mode); not while the project closes: the reset of
        // its settings (doResetEnd()) is no edit of the new project
        if ( !isProjectClosing() ) {
            _imp->markModified();
        }
    }

    return ret;
} // Project::onKnobValueChanged

void
Project::refreshOpenGLRenderingFlagOnNodes()
{
    _imp->gpuSupport->setDefaultEnabled(0, appPTR->getCurrentSettings()->isAnyGPURenderingEnabled());

    const bool activated = isGPURenderingEnabledInProject();
    NodesList allNodes;
    getNodes_recursive(allNodes, false);
    for (NodesList::iterator it = allNodes.begin(); it != allNodes.end(); ++it) {
        (*it)->onOpenGLEnabledKnobChangedOnProject(activated);
    }
}

bool
Project::isLoadingProject() const
{
    QMutexLocker l(&_imp->isLoadingProjectMutex);

    return _imp->isLoadingProject;
}

bool
Project::isRunningPythonProjectScript() const
{
    return _imp->runningPythonProjectScript;
}

AlphaToColorEnum
Project::getAlphaToColor() const
{
    return _imp->natron25AlphaToColor->getValue() ? eAlphaToColorCopyAlpha : eAlphaToColorBlack;
}

namespace {
// The newest major of the plug-in pluginID that is activated and not deprecated, -1 if none
int
newestInstalledMajor(const std::string& pluginID)
{
    const std::vector<int> majors = appPTR->getPluginMajorVersions(pluginID);

    return majors.empty() ? -1 : majors.back();
}

// If a newer major of the plug-in of node is installed: node, named name, in nodes
void
appendIfNewerMajor(const Node& node,
                   const std::string& name,
                   std::list<NewerMajorNode>* nodes)
{
    const std::string pluginID = node.getPluginID();
    const int newest = newestInstalledMajor(pluginID);

    if ( newest > node.getMajorVersion() ) {
        NewerMajorNode older;
        older.name = name;
        older.pluginID = pluginID;
        older.major = node.getMajorVersion();
        older.newestMajor = newest;
        nodes->push_back(older);
    }
}

void
appendNodesWithNewerMajors(const NodeCollection& collection,
                           std::list<NewerMajorNode>* nodes)
{
    for (const NodePtr& node : collection.getNodes()) {
        if ( !node->isPartOfProject() ) {
            // e.g. the decoder of a Read node, listed with it (the group of a node out of the project has it too)
            continue;
        }
        const std::string name = node->getFullyQualifiedName();
        appendIfNewerMajor(*node, name, nodes);
        // the decoder (encoder) of a Read (Write), which keeps its major too (not one of the nodes of the project)
        if ( const NodePtr embedded = embeddedReaderOrWriter(*node) ) {
            appendIfNewerMajor(*embedded, name, nodes);
        }
        // the nodes of a PyPlug are its own, and those of a Write node its encoder and decoder (see above)
        const NodeGroup* group = node->isEffectGroup();
        if ( group && !node->isPyPlug() && group->isSubGraphUserVisible() ) {
            appendNodesWithNewerMajors(*group, nodes);
        }
    }
}
} // anonymous namespace

std::list<NewerMajorNode>
Project::getNodesWithNewerMajors() const
{
    std::list<NewerMajorNode> nodes;

    appendNodesWithNewerMajors(*this, &nodes);

    return nodes;
}

QStringList
Project::getPluginVersionsReport(const std::list<PyPlugVersionNode>& pyPlugVersions) const
{
    // a PyPlug line that records a change of version at load (a Python project's script asked for another one, or a
    // project saved by Natron 2.5 was updated) names its node instead of the newer-major line, which would hide it
    std::set<std::string> changed;
    for (const PyPlugVersionNode& node : pyPlugVersions) {
        if (node.askedByPythonScript || !node.loadedFromProject) {
            changed.insert(node.name);
        }
    }
    std::list<NewerMajorNode> newer = getNodesWithNewerMajors();
    newer.remove_if([&changed](const NewerMajorNode & node) { return changed.count(node.name) != 0; });
    std::set<std::string> named;
    for (const NewerMajorNode& node : newer) {
        named.insert(node.name);
    }
    std::list<PyPlugVersionNode> others;
    for (const PyPlugVersionNode& node : pyPlugVersions) {
        if ( named.find(node.name) == named.end() ) {
            others.push_back(node);
        }
    }
    QStringList lines;
    // named as Find in the Node Graph finds them, with the label of their plug-in (#3164)
    for (const NewerMajorNode& node : newer) {
        lines.push_back( describeNewerMajorNode( node, searchableNodeName(*this, node.name), pluginForUser(node.pluginID, node.major) ) );
    }
    for (const PyPlugVersionNode& node : others) {
        lines.push_back( describePyPlugVersionNode( node, searchableNodeName(*this, node.name), pluginForUser(node.pyPlugID, -1) ) );
    }

    return lines;
}

bool
Project::isLoadingProjectOlderThan26() const
{
    const AppInstancePtr app = getApp();

    if ( !app || !isLoadingProject() ) {
        return false;
    }
    const ProjectBeingLoadedInfo& project = app->getProjectBeingLoadedInfo();

    return NATRON_VERSION_ENCODE(project.vMajor, project.vMinor, 0) < NATRON_VERSION_ENCODE(2, 6, 0);
}

bool
Project::restoreNatron25OcioColorSpace(const std::string& param,
                                       std::string* value)
{
    if ( !value || !isLoadingProjectOlderThan26() || !_imp->natron25SavedUnderBlender ||
         !Natron25OcioRoles::blenderRoleColorSpace(*value) ) {
        return false;
    }
    assert( QThread::currentThread() == qApp->thread() );
    if (!_imp->natron25OcioRoles) {
        // The configuration of the nodes: the OCIO environment variable, which the plug-ins read. Before the nodes are
        // made, the project set it to its configuration (applyOcioConfigOfLoadedProject()): a project saved by Natron
        // 2.5 saves none and gets the configuration of new projects, unless the variable was set before Natron started
        // or the plug-ins already use another one (useOcioConfig() then leaves it as it is).
        _imp->natron25OcioRoles.reset( new Natron25OcioRoles( qEnvironmentVariable(NATRON_OCIO_ENV_VAR_NAME) ) );
    }
    const std::optional<Natron25OcioRoles::Rewrite> rewrite = _imp->natron25OcioRoles->rewrite(*value);
    if (!rewrite) {
        return false;
    }
    _imp->natron25OcioRoleChanges.push_back( { param, *value, rewrite->colorspace, rewrite->inConfig } );
    *value = rewrite->colorspace;

    return true;
}

void
Project::noteLoadedOcioColorSpace(const NodePtr& node,
                                  const std::string& value)
{
    if ( !isLoadingProject() || value.empty() ) {
        return;
    }
    assert( QThread::currentThread() == qApp->thread() );
    _imp->loadedOcioColorSpaces.push_back( { node, value } );
}

void
Project::notifyValuesChangedByCreateInstance(const KnobHolder::ValueChanges& changes)
{
    assert( QThread::currentThread() == qApp->thread() );
    const AppInstancePtr app = getApp();
    // the node of a holder of this project (the changes may reach the knobs of another app through links)
    const auto nodeOf = [&app](KnobHolder * holder) {
        const EffectInstance* effect = dynamic_cast<const EffectInstance*>(holder);
        NodePtr node = effect ? effect->getNode() : NodePtr();

        return ( node && (node->getApp() == app) ) ? node : NodePtr();
    };

    for (const auto holder : changes.significant) {
        if ( const NodePtr node = nodeOf(holder) ) {
            node->incrementKnobsAge();
        }
    }
    // listed at the end of the load (ProjectPrivate::restoreFromSerialization())
    const auto append = [&nodeOf](const std::set<KnobHolder*>& holders,
    std::vector<NodeWPtr>* nodes) {
        for (const auto holder : holders) {
            if ( const NodePtr node = nodeOf(holder) ) {
                nodes->push_back(node);
            }
        }
    };
    append(changes.persistent, &_imp->createInstanceChangedNodes);
    append(changes.animatedNotSet, &_imp->createInstanceAnimatedNotSetNodes);
}

// The knobs of the Roto items of a node, which have no holder: they are not the node's. RotoContext::getLayers() lists
// every layer, sub-layers included, whatever its activation (getCurvesByRenderOrder() skips the deactivated layers):
// the drawable items of each layer are its direct children.
static void
dropKeyFramesOfNonAnimatingRotoItemKnobs(const NodePtr& node)
{
    const RotoContextPtr roto = node->getRotoContext();
    if (!roto) {
        return;
    }
    const std::list<RotoLayerPtr> layers = roto->getLayers();
    for (std::list<RotoLayerPtr>::const_iterator layer = layers.begin(); layer != layers.end(); ++layer) {
        const std::list<RotoItemPtr> items = (*layer)->getItems_mt_safe();
        for (std::list<RotoItemPtr>::const_iterator it = items.begin(); it != items.end(); ++it) {
            const RotoDrawableItemPtr isDrawable = std::dynamic_pointer_cast<RotoDrawableItem>(*it);
            if (isDrawable) {
                const std::list<KnobIPtr>& knobs = isDrawable->getKnobs();
                for (std::list<KnobIPtr>::const_iterator k = knobs.begin(); k != knobs.end(); ++k) {
                    (*k)->dropKeyFramesIfNotAnimating();
                }
            }
        }
    }
}

// the windows of all the projects (Project::anyProjectKeepsKeysOfNonAnimatingKnobs())
static std::atomic<int> gKeepingKeysOfNonAnimatingKnobs{0};

bool
Project::keepsKeysOfNonAnimatingKnobs() const
{
    return _imp->keepingKeysOfNonAnimatingKnobs > 0;
}

bool
Project::anyProjectKeepsKeysOfNonAnimatingKnobs()
{
    return gKeepingKeysOfNonAnimatingKnobs > 0;
}

Project::KeepKeysOfNonAnimatingKnobs_RAII::KeepKeysOfNonAnimatingKnobs_RAII(const ProjectPtr& project)
    : _project(project)
{
    if (_project) {
        ++_project->_imp->keepingKeysOfNonAnimatingKnobs;
        ++gKeepingKeysOfNonAnimatingKnobs;
    }
}

Project::KeepKeysOfNonAnimatingKnobs_RAII::~KeepKeysOfNonAnimatingKnobs_RAII()
{
    if (!_project) {
        return;
    }
    --_project->_imp->keepingKeysOfNonAnimatingKnobs;
    if (--gKeepingKeysOfNonAnimatingKnobs > 0) {
        return;
    }
    // The last window closed. The knobs without a holder (the Roto items') used any project's window: a script that
    // set those of another app's project kept their keyframes, which that project's loader doesn't drop, also on the
    // Roto node's knobs to which a selected item's knobs are linked: drop every project, except one whose .ntp nodes
    // are being restored (isLoadingProjectInternal()), which loadProjectInternal() drops right after load() returns (a
    // PyPlug created by that restoration drops only its own nodes, see AppInstance::createNodeFromPythonModule()). The
    // rest of an .ntp load, e.g. its afterProjectLoad callback, is not covered by that drop. A copy of the list of
    // apps, which keeps them alive and stays valid if one is created or removed meanwhile. A destructor must not throw
    // (C.36, C.37).
    try {
        const AppInstanceVec apps = appPTR->getAppInstances();
        for (AppInstanceVec::const_iterator app = apps.begin(); app != apps.end(); ++app) {
            const ProjectPtr project = (*app)->getProject();
            if ( !project->isLoadingProjectInternal() ) {
                project->dropKeyFramesOfNonAnimatingKnobs();
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "Dropping the keyframes of the Roto items that don't animate: " << e.what() << std::endl;
    } catch (...) {
        std::cerr << "Dropping the keyframes of the Roto items that don't animate: unknown error" << std::endl;
    }
}

static void
dropKeyFramesOfNonAnimatingKnobs(const KnobsVec& knobs)
{
    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        (*it)->dropKeyFramesIfNotAnimating();
    }
}

void
Project::dropKeyFramesOfNonAnimatingKnobs(const NodesList& nodes)
{
    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        NATRON_NAMESPACE::dropKeyFramesOfNonAnimatingKnobs( (*it)->getKnobs() );
        const EffectInstancePtr effect = (*it)->getEffectInstance();
        ReadNode* isRead = dynamic_cast<ReadNode*>( effect.get() );
        WriteNode* isWrite = dynamic_cast<WriteNode*>( effect.get() );
        const NodePtr embedded = isRead ? isRead->getEmbeddedReader() : ( isWrite ? isWrite->getEmbeddedWriter() : NodePtr() );
        if (embedded) {
            NATRON_NAMESPACE::dropKeyFramesOfNonAnimatingKnobs( embedded->getKnobs() );
        }
        dropKeyFramesOfNonAnimatingRotoItemKnobs(*it);
    }
}

void
Project::dropKeyFramesOfNonAnimatingKnobs()
{
    NodesList nodes;
    getNodes_recursive(nodes, false);
    dropKeyFramesOfNonAnimatingKnobs(nodes);
    NATRON_NAMESPACE::dropKeyFramesOfNonAnimatingKnobs( getKnobs() );
}

bool
Project::isLoadingProjectInternal() const
{
    QMutexLocker l(&_imp->isLoadingProjectMutex);

    return _imp->isLoadingProjectInternal;
}

bool
Project::isGraphWorthLess() const
{
    /*
       bool worthLess = true;
       for (U32 i = 0; i < _imp->currentNodes.size(); ++i) {
        if (!_imp->currentNodes[i]->isOutputNode() && _imp->currentNodes[i]->isActivated()) {
            worthLess = false;
            break;
        }
       }
       return worthLess;
     */

    ///If it has never auto-saved, then the user didn't do anything, hence the project is worthless.
    return ( !hasEverAutoSaved() && !hasProjectBeenSavedByUser() ) || !hasNodes();
}

QString
Project::getLockAbsoluteFilePath() const
{
    QString projectPath = QString::fromUtf8( _imp->getProjectPath().c_str() );
    QString projectFilename = QString::fromUtf8( _imp->getProjectFilename().c_str() );

    if ( projectPath.isEmpty() ) {
        return QString();
    }
    if ( !projectPath.endsWith( QLatin1Char('/') ) ) {
        projectPath.append( QLatin1Char('/') );
    }
    QString lockFilePath = projectPath + projectFilename + QString::fromUtf8(".lock");

    return lockFilePath;
}

void
Project::createLockFile()
{
    QString lastAuthor = QString::fromUtf8( _imp->lastAuthorName->getValue().c_str() );
    QDateTime now = QDateTime::currentDateTime();
    QString lockFilePath = getLockAbsoluteFilePath();

    if ( lockFilePath.isEmpty() ) {
        return;
    }
    QFile f(lockFilePath);
    if ( !f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate) ) {
        return;
    }
    QTextStream ts(&f);
    QString curDateStr = now.toString();
    ts << curDateStr << '\n'
       << lastAuthor << '\n'
       << (qint64)QCoreApplication::applicationPid() << '\n'
       << QHostInfo::localHostName();
}

void
Project::removeLockFile()
{
    QString lockFilePath = getLockAbsoluteFilePath();

    if ( QFile::exists(lockFilePath) ) {
        QFile::remove(lockFilePath);
    }
}

void
Project::removeOwnLockFile()
{
    const QString lockFilePath = getLockAbsoluteFilePath();

    if ( lockFilePath.isEmpty() || !QFile::exists(lockFilePath) ) {
        return;
    }
    QString author;
    QString lastsave;
    QString host;
    qint64 pid = 0;
    // written by this process (createLockFile()): its PID on this host. A process of another host, which shares the
    // project's folder, can have the same PID.
    if ( getLockFileInfos(QString::fromUtf8( _imp->getProjectPath().c_str() ), QString::fromUtf8( _imp->getProjectFilename().c_str() ),
                          &author, &lastsave, &host, &pid) &&
         ( pid == QCoreApplication::applicationPid() ) && ( host == QHostInfo::localHostName() ) ) {
        QFile::remove(lockFilePath);
    }
}

bool
Project::getLockFileInfos(const QString& projectPath,
                          const QString& projectName,
                          QString* authorName,
                          QString* lastSaveDate,
                          QString* host,
                          qint64* appPID) const
{
    QString realPath = projectPath;
    StrUtils::ensureLastPathSeparator(realPath);
    QString lockFilePath = realPath + projectName + QString::fromUtf8(".lock");
    QFile f(lockFilePath);

    if ( !f.open(QIODevice::ReadOnly) ) {
        return false;
    }
    QTextStream ts(&f);
    if ( !ts.atEnd() ) {
        *lastSaveDate = ts.readLine();
    } else {
        return false;
    }
    if ( !ts.atEnd() ) {
        *authorName = ts.readLine();
    } else {
        return false;
    }
    if ( !ts.atEnd() ) {
        QString pidstr = ts.readLine();
        *appPID = pidstr.toLongLong();
    } else {
        return false;
    }
    // host is optional and was added later
    if ( !ts.atEnd() ) {
        *host = ts.readLine();
    } else {
        *host = tr("unknown host");
    }

    return true;
}

void
Project::stopAutoSave()
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->autoSaveTimer->stop();
    // A copy: onAutoSaveFutureFinished() removes the finished ones from the list while the events are processed.
    const std::list<std::shared_ptr<QFutureWatcher<void> > > futures = _imp->autoSaveFutures;
    if ( futures.empty() ) {
        return;
    }
    // As saveProject_imp() waits for an auto-save (#825): the auto-save may need the main thread (e.g. its
    // beforeProjectSave or onProjectSave callback shows a dialog) and the Python lock. Serve the events,
    // but not user input.
    PythonGILUnlocker gilUnlocker; // if this thread holds the GIL
    for (std::list<std::shared_ptr<QFutureWatcher<void> > >::const_iterator it = futures.begin(); it != futures.end(); ++it) {
        while ( !(*it)->isFinished() ) {
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 50);
            if ( !(*it)->isFinished() ) {
                QThread::msleep(10); // processEvents() returns at once when there is no event
            }
        }
    }
}

void
Project::removeLastAutosave()
{
    /*
     * First remove the last auto-save registered for this project.
     */
    QString filepath = getLastAutoSaveFilePath();

    if ( !filepath.isEmpty() && canRemoveAutoSave(filepath) ) {
        QFile::remove(filepath);
        forgetAutoSave(filepath);
    }

    /*
     * Since we may have saved the project to an old project, overwriting the existing file, there might be
     * a oldProject.ntp.autosave file next to it that belonged to the old project, make sure it gets removed too
     */
    QString projectPath = QString::fromUtf8( _imp->getProjectPath().c_str() );
    QString projectFilename = QString::fromUtf8( _imp->getProjectFilename().c_str() );
    StrUtils::ensureLastPathSeparator(projectPath);
    const char* suffixes[] = { kAutoSaveSuffixBinary, kAutoSaveSuffixText };
    for (const char * suffix : suffixes) {
        QString autoSaveFilePath = projectPath + projectFilename + QString::fromUtf8(suffix);
        if ( QFile::exists(autoSaveFilePath) && canRemoveAutoSave(autoSaveFilePath) ) {
            QFile::remove(autoSaveFilePath);
            forgetAutoSave(autoSaveFilePath);
        }
    }
}

void
Project::forgetAutoSave(const QString& filePath)
{
    QMutexLocker l(&_imp->projectLock);

    _imp->autoSavesWrittenBySession.erase( QDir::cleanPath(filePath) );
}

void
Project::refreshAutoSaveDisabled()
{
    _imp->autoSaveDisabled = false;
    if ( !appPTR->keepsOtherSessionsAutoSaves() || getApp()->isBackground() || !hasProjectBeenSavedByUser() ) {
        return;
    }
    // --no-dialogs: an auto-save of this project written by another session (the user's crash
    // recovery) would be overwritten by the auto-saves of this session (<dir>/<name>.binautosave)
    QString path = QString::fromUtf8( _imp->getProjectPath().c_str() );
    StrUtils::ensureLastPathSeparator(path);
    const QString name = QString::fromUtf8( _imp->getProjectFilename().c_str() );
    QString autoSaveFileName;
    QStringList others;
    if ( !findAutoSaveForProject(path, name, &autoSaveFileName, true /*includeOlderThanProject*/, &others) ) {
        return;
    }
    others.append(autoSaveFileName);
    bool foreign = false;
    Q_FOREACH (const QString& f, others) {
        if ( !wroteAutoSave(path + f) ) {
            foreign = true;
        }
    }
    if (foreign) {
        Dialogs::printDismissedDialog( tr("Auto-save").toStdString(),
                                       tr("An auto-save of %1 exists: it is kept, and %1 is not auto-saved in this session.").arg(name).toStdString() );
        _imp->autoSaveDisabled = true;
    }
}

bool
Project::canRemoveAutoSave(const QString& filePath) const
{
    if ( !appPTR->keepsOtherSessionsAutoSaves() ) {
        return true;
    }
    // --no-dialogs: only remove the auto-saves this session wrote (or chose to use), never
    // an auto-save that may be the user's crash recovery
    return wroteAutoSave(filePath);
}

void
Project::clearAutoSavesDir()
{
    clearAutoSaves( autoSavesDir() );
}

void
Project::clearAutoSaves(const QString& dirPath)
{
    QDir savesDir(dirPath);
    QStringList entries = savesDir.entryList(QDir::Files | QDir::NoDotAndDotDot);

    Q_FOREACH (const QString &entry, entries) {
        ///Do not remove the RENDER_SAVE used by the background processes to render because otherwise they may fail to start rendering.
        /// @see AppInstance::startWritersRendering
        if ( entry.contains( QString::fromUtf8("RENDER_SAVE") ) ) {
            continue;
        }
        // Only the auto-saves (those that findAutoSaveSuffix() recognises and that the question about them offered)
        // and the temporary files that QSaveFile leaves next to them after a crash (<auto-save>.XXXXXX). Not the
        // auto-saves that failed to restore (<auto-save>.failed<N>, setAsideFailedAutoSave()): the user keeps them
        // until they rename or delete them.
        static const QRegularExpression setAside( QString::fromUtf8("\\.failed[0-9]*$") );
        if ( setAside.match(entry).hasMatch() ) {
            continue;
        }
        const int lastDot = entry.lastIndexOf( QLatin1Char('.') );
        const bool isSaveFileTemporary = (lastDot != -1) && (entry.size() - lastDot - 1 == 6) &&
                                         (findAutoSaveSuffix( entry.left(lastDot) ) != -1);
        if ( (findAutoSaveSuffix(entry) == -1) && !isSaveFileTemporary ) {
            continue;
        }
        const QString filePath = savesDir.filePath(entry);
        if ( appPTR->keepsOtherSessionsAutoSaves() && !isAutoSaveOfThisSession(filePath) ) {
            // --no-dialogs: keep the auto-saves of other sessions (the user's crash recovery)
            continue;
        }
        QFile::remove(filePath);
    }
}

bool
Project::isAutoSaveOfThisSession(const QString& filePath)
{
    const AppInstanceVec instances = appPTR->getAppInstances();
    for (AppInstanceVec::const_iterator it = instances.begin(); it != instances.end(); ++it) {
        ProjectPtr project = (*it)->getProject();
        if ( project && project->wroteAutoSave(filePath) ) {
            return true;
        }
    }

    return false;
}

bool
Project::wroteAutoSave(const QString& filePath) const
{
    QMutexLocker l(&_imp->projectLock);

    return _imp->autoSavesWrittenBySession.count( QDir::cleanPath(filePath) ) > 0;
}

QString
Project::autoSavesDir()
{
    QString str = StandardPaths::writableLocation(StandardPaths::eStandardLocationData);
    StrUtils::ensureLastPathSeparator(str);

    str += QString::fromUtf8("Autosaves");

    return str;
}

void
Project::resetProject()
{
    reset(false, true);
    if ( !getApp()->isBackground() ) {
        createViewer();
    }
}

class ResetWatcherArgs
    : public GenericWatcherCallerArgs
{
public:

    bool aboutToQuit;

    ResetWatcherArgs()
        : GenericWatcherCallerArgs()
        , aboutToQuit(false)
    {
    }

    virtual ~ResetWatcherArgs()
    {
    }
};

typedef std::shared_ptr<ResetWatcherArgs> ResetWatcherArgsPtr;

void
Project::reset(bool aboutToQuit, bool blocking)
{
    assert( QThread::currentThread() == qApp->thread() );
    // An onProjectClose callback that resets the project (app.resetProject()) would recurse forever.
    if (_imp->resetting) {
        return;
    }
    struct ResettingGuard
    {
        bool& flag;
        ResettingGuard(bool& f) : flag(f) { flag = true; }
        ~ResettingGuard() { flag = false; }
    } resettingGuard(_imp->resetting);
    // the undo groups of a script that did not end them: the edits of this project are not undoable any more
    if ( getApp() ) {
        getApp()->closeUndoGroups("the project is closed", false);
        // the nodes of the closed project need no instanceChanged any more (#1100)
        getApp()->discardInputsConnectedInNodeTree();
    }
    // a save waiting for the auto-save (see saveProject_imp()) must not save the new project
    ++_imp->resetCount;
    {
        QMutexLocker k(&_imp->projectClosingMutex);
        _imp->projectClosing = true;
    }
    // a new project: it may auto-save, and it wrote no auto-save yet
    _imp->autoSaveDisabled = false;
    {
        QMutexLocker l(&_imp->projectLock);
        _imp->autoSavesWrittenBySession.clear();
    }

    if (!blocking) {
        ResetWatcherArgsPtr args = std::make_shared<ResetWatcherArgs>();
        args->aboutToQuit = aboutToQuit;
        if ( !quitAnyProcessingForAllNodes(this, args) ) {
            doResetEnd(aboutToQuit);
        }
    } else {
        quitAnyProcessingForAllNodes_blocking();
        doResetEnd(aboutToQuit);
    }
} // Project::reset

void
Project::quitAnyProcessingForAllNodes_blocking()
{
    NodesList nodesToWatch;
    getNodes_recursive(nodesToWatch, false);
    if ( !nodesToWatch.empty() ) {
        // The renders, previews and trackers run Python on their threads (render callbacks, expressions):
        // release the Python GIL while waiting for them if this thread holds it, e.g. app.resetProject() or
        // app.closeProject() called from a script (#1575), as in saveProject_imp(). Nothing below touches Python
        // state: the threads take the GIL with PythonGILLocker. The callers run the onProjectClose callback
        // afterwards, with the GIL held again.
        PythonGILUnlocker gilUnlocker; // if this thread holds the GIL
        for (NodesList::const_iterator it = nodesToWatch.begin(); it != nodesToWatch.end(); ++it) {
            (*it)->quitAnyProcessing_blocking(false);
        }
    }
    // also without nodes: a render may still be queued for a writer deleted from the graph, which the undo stack
    // keeps alive until the project is reset
    AppInstancePtr app = getApp();
    if (app) {
        app->removeRendersOfClosedProject();
    }
}

void
Project::closeProject_blocking(bool aboutToQuit)
{
    assert( QThread::currentThread() == qApp->thread() );
    {
        QMutexLocker k(&_imp->projectClosingMutex);
        _imp->projectClosing = true;
    }
    quitAnyProcessingForAllNodes_blocking();

    doResetEnd(aboutToQuit);
}

void
Project::doResetEnd(bool aboutToQuit)
{
    _imp->runOnProjectCloseCallback();

    removeOwnLockFile();


    if (aboutToQuit) {
        clearNodesBlocking();
    } else {
        clearNodesNonBlocking();
    }


    if (!aboutToQuit) {
        setAutoSetProjectFormatEnabled( appPTR->getCurrentSettings()->isAutoProjectFormatEnabled() );
        {
            QMutexLocker l(&_imp->projectLock);
            _imp->autoSetProjectFormatPendingReaders.clear();
            _imp->hasProjectBeenSavedByUser = false;
            _imp->fileFormat = eProjectFileFormatNone;
            _imp->fileHasGuiData = false;
            _imp->fileLoadedWithErrors = false;
            _imp->guiDataWithoutGui.reset();
            _imp->guiDataLoadedFromCode = false;
            _imp->projectCreationTime = QDateTime::fromMSecsSinceEpoch( ProjectPrivate::newCreationTime() );
            _imp->cacheIDTag = ProjectPrivate::processCacheIDTag();
            // the new project is up to date until its first change, which marks it (markModified()) and shows it in
            // the window title: the closed project's stamps (modified, or never saved) are not the new one's
            _imp->ageSinceLastSave = _imp->projectCreationTime;
            _imp->lastAutoSave = _imp->projectCreationTime;
            _imp->setProjectFilename(NATRON_PROJECT_UNTITLED);
            _imp->setProjectPath("");
            _imp->autoSaveTimer->stop();
        }
        {
            // The format choices must match builtinFormats + additionalFormats: remove the formats that were added
            // to the closed project, otherwise the indices of the formats added afterwards point to the wrong entries.
            std::vector<ChoiceOption> entries;
            {
                QMutexLocker l(&_imp->formatMutex);
                _imp->additionalFormats.clear();
                for (std::list<Format>::const_iterator it = _imp->builtinFormats.begin(); it != _imp->builtinFormats.end(); ++it) {
                    QString formatStr = ProjectPrivate::generateStringFromFormat(*it);
                    if ( !it->getName().empty() ) {
                        entries.push_back( ChoiceOption(it->getName(), formatStr.toStdString(), "") );
                    } else {
                        entries.push_back( ChoiceOption( formatStr.toStdString() ) );
                    }
                }
            }
            _imp->formatKnob->populateChoices(entries);
        }
        getApp()->removeAllKeyframesIndicators();

        Q_EMIT projectNameChanged(QString::fromUtf8(NATRON_PROJECT_UNTITLED), false);
        const KnobsVec & knobs = getKnobs();
        // the reset of ocioConfig below is not an edit (onKnobValueChanged()): the new project gets the configuration of
        // new projects (setOcioConfigOfNewProject()), also after a load that failed before it applied one
        _imp->ocioConfigApplied = false;

        KnobChanges_RAII changes(this, true);
        for (U32 i = 0; i < knobs.size(); ++i) {
            for (int j = 0; j < knobs[i]->getDimension(); ++j) {
                knobs[i]->resetToDefaultValue(j);
            }
            // which the reset of a project parameter keeps (Knob<T>::resetToDefaultValue()): "Natron 2.5 Alpha to
            // Color", shown in a project that came from Natron 2.5, is hidden in the new project (#2792)
            knobs[i]->setSecret( knobs[i]->getDefaultIsSecret() );
        }


        onOCIOConfigPathChanged(appPTR->getOCIOConfigPath(), true);
        setOcioConfigOfNewProject();

        changes.end();
        _imp->endOcioConfigLoad();

        // A new project starts at its first frame, not at the frame where the closed project left the timeline
        // (#2355). A project being loaded then goes to the frame saved with it (restoreFromSerialization(), the
        // app.timelineSetTime() line of a Python project).
        _imp->timeline->seekFrame(_imp->frameRange->getValue(0), false, nullptr, eTimelineChangeReasonOtherSeek);

        Q_EMIT projectReset();
    }

    {
        QMutexLocker k(&_imp->projectClosingMutex);
        _imp->projectClosing = false;
    }
} // Project::doResetEnd

bool
Project::quitAnyProcessingForAllNodes(AfterQuitProcessingI* receiver,
                                      const GenericWatcherCallerArgsPtr& args)
{
    NodesList nodesToWatch;

    getNodes_recursive(nodesToWatch, false);
    if ( nodesToWatch.empty() ) {
        return false;
    }
    NodeRenderWatcherPtr renderWatcher = std::make_shared<NodeRenderWatcher>(nodesToWatch);
    QObject::connect(renderWatcher.get(), SIGNAL(taskFinished(int,GenericWatcherCallerArgsPtr)), this, SLOT(onQuitAnyProcessingWatcherTaskFinished(int,GenericWatcherCallerArgsPtr)), Qt::UniqueConnection);
    ProjectPrivate::RenderWatcher p;
    p.receiver = receiver;
    p.watcher = renderWatcher;
    _imp->renderWatchers.push_back(p);
    renderWatcher->scheduleBlockingTask(NodeRenderWatcher::eBlockingTaskQuitAnyProcessing, args);

    return true;
}

void
Project::onQuitAnyProcessingWatcherTaskFinished(int taskID,
                                                const GenericWatcherCallerArgsPtr& args)
{
    NodeRenderWatcher* watcher = dynamic_cast<NodeRenderWatcher*>( sender() );

    assert(watcher);
    if (!watcher) {
        return;
    }
    assert(taskID == (int)NodeRenderWatcher::eBlockingTaskQuitAnyProcessing);
    Q_UNUSED(taskID);

    std::list<ProjectPrivate::RenderWatcher>::iterator found = _imp->renderWatchers.end();
    for (std::list<ProjectPrivate::RenderWatcher>::iterator it = _imp->renderWatchers.begin(); it != _imp->renderWatchers.end(); ++it) {
        if (it->watcher.get() == watcher) {
            found = it;
            break;
        }
    }
    assert( found != _imp->renderWatchers.end() );

    if ( found != _imp->renderWatchers.end() ) {
        AfterQuitProcessingI* receiver = found->receiver;
        assert(receiver);
        // Erase before calling the callback, because the callback might destroy this object
        _imp->renderWatchers.erase(found);
        receiver->afterQuitProcessingCallback(args);
    }
}

void
Project::afterQuitProcessingCallback(const GenericWatcherCallerArgsPtr& args)
{
    ResetWatcherArgs* inArgs = dynamic_cast<ResetWatcherArgs*>( args.get() );

    if (inArgs) {
        doResetEnd(inArgs->aboutToQuit);
    }
}

bool
Project::isAutoSetProjectFormatEnabled() const
{
    QMutexLocker l(&_imp->formatMutex);

    return _imp->autoSetProjectFormat;
}

void
Project::setAutoSetProjectFormatEnabled(bool enabled)
{
    QMutexLocker l(&_imp->formatMutex);

    _imp->autoSetProjectFormat = enabled;
}

// Returns true if a Reader can auto-set the project format, i.e. it has a decodable file.
static bool
canAutoSetProjectFormatFromReader(const NodePtr& reader)
{
    // a deleted Reader may still be referenced (e.g. by a pending list), but must be ignored
    if ( !reader || !reader->isActivated() ) {
        return false;
    }
    EffectInstancePtr effect = reader->getEffectInstance();

    // A Reader without a decodable file (no file name, no decoder, unreadable file) reports the
    // project rectangle as its default output format: it must not set the format nor disable the auto-set.
    return effect && effect->isReader() && effect->isOutputFormatFromFile();
}

bool
Project::isSequenceRenderRunning(const QObject* ignoredEngine)
{
    bool renderRunning = false;
    NodesList nodes;

    getNodes_recursive(nodes, true);
    for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        OutputEffectInstance* output = dynamic_cast<OutputEffectInstance*>( (*it)->getEffectInstance().get() );
        if ( !output || !output->isDoingSequentialRender() ) {
            continue;
        }
        RenderEnginePtr engine = output->getRenderEngine();
        if ( engine && (engine.get() == ignoredEngine) ) {
            // this engine emitted renderFinished, but it only becomes idle a bit later
            continue;
        }
        renderRunning = true;
        if (engine) {
            QObject::connect( engine.get(), SIGNAL(renderFinished(int)), this, SLOT(onSequenceRenderFinishedAutoSetProjectFormat()), Qt::UniqueConnection );
        }
    }

    return renderRunning;
}

void
Project::autoSetProjectFormatFromReader(const NodePtr& reader)
{
    assert( QThread::currentThread() == qApp->thread() );
    if ( !isAutoSetProjectFormatEnabled() || !canAutoSetProjectFormatFromReader(reader) ) {
        return;
    }

    // Never change the project format while a sequence render is running: wait for it to finish.
    if ( isSequenceRenderRunning(NULL) ) {
        for (std::list<NodeWPtr>::const_iterator it = _imp->autoSetProjectFormatPendingReaders.begin(); it != _imp->autoSetProjectFormatPendingReaders.end(); ++it) {
            if (it->lock() == reader) {
                return;
            }
        }
        _imp->autoSetProjectFormatPendingReaders.push_back(reader);
        // The render may already have emitted renderFinished before we connected to it (it is still
        // seen as running until its engine becomes idle): also poll until no render is running.
        scheduleAutoSetProjectFormatRetry();

        return;
    }
    _imp->autoSetProjectFormatPendingReaders.clear();
    setProjectFormatFromReader(reader);
}

void
Project::setProjectFormatFromReader(const NodePtr& reader)
{
    EffectInstancePtr effect = reader->getEffectInstance();
    Format frmt;

    frmt.set( effect->getOutputFormat() );
    frmt.setPixelAspectRatio( effect->getAspectRatio(-1) );
    setOrAddProjectFormat(frmt);
}

void
Project::applyPendingAutoSetProjectFormat(const QObject* ignoredEngine)
{
    assert( QThread::currentThread() == qApp->thread() );
    if ( !isAutoSetProjectFormatEnabled() ) {
        _imp->autoSetProjectFormatPendingReaders.clear();

        return;
    }
    if ( _imp->autoSetProjectFormatPendingReaders.empty() ) {
        return;
    }
    if ( isSequenceRenderRunning(ignoredEngine) ) {
        // Another render is running, or the engine that finished is not idle yet: check again soon.
        // (A running render also triggers this check when it finishes.)
        scheduleAutoSetProjectFormatRetry();

        return;
    }
    // The first pending Reader that still exists and can still decode its file sets the format.
    std::list<NodeWPtr> pending;
    pending.swap(_imp->autoSetProjectFormatPendingReaders);
    for (std::list<NodeWPtr>::const_iterator it = pending.begin(); it != pending.end(); ++it) {
        NodePtr reader = it->lock();
        if ( canAutoSetProjectFormatFromReader(reader) ) {
            // don't call autoSetProjectFormatFromReader(): it would see the engine that just finished as running
            setProjectFormatFromReader(reader);

            return;
        }
    }
}

void
Project::scheduleAutoSetProjectFormatRetry()
{
    if (!_imp->autoSetProjectFormatRetryScheduled) {
        _imp->autoSetProjectFormatRetryScheduled = true;
        QTimer::singleShot( 100, this, SLOT(onAutoSetProjectFormatRetry()) );
    }
}

void
Project::onSequenceRenderFinishedAutoSetProjectFormat()
{
    // renderFinished is emitted by the scheduler thread before its engine becomes idle: ignore that engine.
    applyPendingAutoSetProjectFormat( sender() );
}

void
Project::onAutoSetProjectFormatRetry()
{
    _imp->autoSetProjectFormatRetryScheduled = false;
    applyPendingAutoSetProjectFormat(NULL);
}

void
Project::setOrAddProjectFormat(const Format & frmt,
                               bool skipAdd,
                               bool mayChangeFormat)
{
    if ( frmt.isNull() ) {
        return;
    }

    bool mustRefreshNodeFormats = false;
    Format dispW;
    {
        QMutexLocker l(&_imp->formatMutex);

        bool autoSet = _imp->autoSetProjectFormat;
        if (autoSet && !mayChangeFormat) {
            Format current;
            getProjectDefaultFormat(&current);
            autoSet = (frmt == current);
        }
        if (autoSet) {
            _imp->autoSetProjectFormat = false;
            dispW = frmt;

            Format df = appPTR->findExistingFormat( dispW.width(), dispW.height(), dispW.getPixelAspectRatio() );
            if ( !df.isNull() ) {
                dispW.setName( df.getName() );
                setProjectDefaultFormat(dispW);
            } else {
                setProjectDefaultFormat(dispW);
            }
        } else if (!skipAdd) {
            dispW = frmt;
            bool existed = false;
            tryAddProjectFormat(dispW, &existed);
            if (!existed) {
                mustRefreshNodeFormats = true;
            }
        }
    }
    if (mustRefreshNodeFormats) {
        // Refresh nodes with a format parameter
        NodesList nodes;
        getNodes_recursive(nodes, true);
        int index = _imp->formatKnob->getValue();
        std::vector<ChoiceOption> entries = _imp->formatKnob->getEntries_mt_safe();
        for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
            (*it)->refreshFormatParamChoice(entries, index, false);
        }

    }
}

// The project lock, held by the caller between tryLock() and unlock(): not analysed
bool
Project::tryLock() const NO_THREAD_SAFETY_ANALYSIS
{
    return _imp->projectLock.tryLock();
}

void
Project::unlock() const NO_THREAD_SAFETY_ANALYSIS
{
    assert( !_imp->projectLock.tryLock() );
    _imp->projectLock.unlock();
}

void
Project::setProjectCreationTime(qint64 msecsSinceEpoch,
                                quint32 cacheIDTag)
{
    assert( QThread::currentThread() == qApp->thread() );
    {
        QMutexLocker l(&_imp->projectLock);
        _imp->projectCreationTime = QDateTime::fromMSecsSinceEpoch(msecsSinceEpoch);
        _imp->cacheIDTag = cacheIDTag;
    }
    // The creation time and the tag are in the hash of every node: new hashes, as when the project's alpha to color changes
    // (onKnobValueChanged()). A Python project then restores the saved ages (Effect.setCacheKeys()).
    NodesList nodes;
    getNodes_recursive(nodes, false);
    for (const NodePtr& node : nodes) {
        node->incrementKnobsAge();
    }
}

qint64
Project::getProjectCreationTime() const
{
    QMutexLocker l(&_imp->projectLock);

    return _imp->projectCreationTime.toMSecsSinceEpoch();
}

quint32
Project::getCacheIDTag() const
{
    QMutexLocker l(&_imp->projectLock);

    return _imp->cacheIDTag;
}

std::string
Project::getCacheIDPrefix() const
{
    qint64 creationTime;
    quint32 tag;
    {
        QMutexLocker l(&_imp->projectLock);
        creationTime = _imp->projectCreationTime.toMSecsSinceEpoch();
        tag = _imp->cacheIDTag;
    }

    return cacheIDPrefix(creationTime, tag);
}

// static
std::string
Project::cacheIDPrefix(qint64 creationTime,
                       quint32 tag)
{
    // Script names have no '/'
    return QString::number(creationTime, 16).toStdString() + '-' + QString::number(tag, 16).toStdString() + '/';
}

bool
Project::isCacheIDOfProject(const std::string& cacheID) const
{
    const std::string prefix = getCacheIDPrefix();

    return cacheID.compare(0, prefix.size(), prefix) == 0;
}

inline ViewerColorSpaceEnum colorspaceParamIndexToEnum(int index)
{
    switch (index) {
    case 0:
        return eViewerColorSpaceLinear;
    case 1:
        return eViewerColorSpaceSRGB;
    case 2:
        return eViewerColorSpaceRec709;
    case 3:
        return eViewerColorSpaceBT1886;
    default:
        return eViewerColorSpaceLinear;
    }
}

ViewerColorSpaceEnum
Project::getDefaultColorSpaceForBitDepth(ImageBitDepthEnum bitdepth) const
{
    switch (bitdepth) {
    case eImageBitDepthByte:

        return colorspaceParamIndexToEnum(_imp->colorSpace8u->getValue());
    case eImageBitDepthShort:

        return colorspaceParamIndexToEnum(_imp->colorSpace16u->getValue());
    case eImageBitDepthHalf: // same colorspace as float
    case eImageBitDepthFloat:

        return colorspaceParamIndexToEnum(_imp->colorSpace32f->getValue());
    case eImageBitDepthNone:
        assert(false);
        break;
    }

    return eViewerColorSpaceLinear;
}

// Functions to escape / unescape characters from UTF-8 XML strings.
// Note that the unescape function matches the escape function,
// and cannot decode any HTML entity (such as Unicode chars).
// A far more complete decoding function can be found at:
// https://bitbucket.org/cggaertner/cstuff/src/master/entities.c
std::string
Project::escapeXML(const std::string &istr)
{
    // Same escaping as OFX HostSupport (UTF-8 aware, '\t' '\n' '\r' kept as character references,
    // characters that are illegal in XML 1.0 replaced by U+FFFD)
    return OFX::XML::escape(istr);
} // Project::escapeXML

std::string
Project::unescapeXML(const std::string &istr)
{
    std::string str = istr;

    for (size_t i = 0; i < str.size(); ++i) {
        unsigned char c = (unsigned char)(str[i]);
        if (0xC0 <= c && c < 0xE0) { // 2-byte UTF-8
            i += 1;
        } else if (0xE0 <= c && c < 0xF0) { // 3-byte UTF-8
            i += 2;
        } else if (0xF0 <= c && c < 0xF8) { // 4-byte UTF-8
            i += 3;
        } else if (str[i] == '&') {
            if ( !str.compare(i + 1, 3, "lt;") ) {
                str.replace(i, 4, 1, '<');
            } else if ( !str.compare(i + 1, 3, "gt;") ) {
                str.replace(i, 4, 1, '>');
            } else if ( !str.compare(i + 1, 4, "amp;") ) {
                str.replace(i, 5, 1, '&');
            } else if ( !str.compare(i + 1, 5, "apos;") ) {
                str.replace(i, 6, 1, '\'');
            } else if ( !str.compare(i + 1, 5, "quot;") ) {
                str.replace(i, 6, 1, '"');
            } else if ( !str.compare(i + 1, 1, "#") ) {
                size_t end = str.find_first_of(";", i + 2);
                if (end == std::string::npos) {
                    // malformed XML: keep the rest as is
                    return str;
                }
                char *tail = NULL;
                int errno_save = errno;
                bool hex = str[i + 2] == 'x' || str[i + 2] == 'X';
                int prefix = hex ? 3 : 2; // prefix length: "&#" or "&#x"
                char *head = &str[i + prefix];

                errno = 0;
                unsigned long cp = std::strtoul(head, &tail, hex ? 16 : 10);
                bool fail = errno || (tail - &str[0]) != (long)end || cp > 0x10ffff;
                errno = errno_save;
                if (fail) {
                    // not a valid character reference: leave it, and go on with the rest of the string
                    continue;
                }
                if (cp <= 0xff) {
                    // 0x01-0xff: the byte itself (how Natron wrote these, see escapeXML)
                    // replace from '&' to ';' (thus the +1)
                    str.replace(i, tail - head + 1 + prefix, 1, (char)cp);
                } else {
                    // e.g. &#xFFFD; written by OFX::XML::escape: UTF-8 encode the code point
                    std::string utf8;
                    if (cp < 0x800) {
                        utf8 += (char)(0xC0 | (cp >> 6));
                    } else if (cp < 0x10000) {
                        utf8 += (char)(0xE0 | (cp >> 12));
                        utf8 += (char)(0x80 | ( (cp >> 6) & 0x3F ));
                    } else {
                        utf8 += (char)(0xF0 | (cp >> 18));
                        utf8 += (char)(0x80 | ( (cp >> 12) & 0x3F ));
                        utf8 += (char)(0x80 | ( (cp >> 6) & 0x3F ));
                    }
                    utf8 += (char)(0x80 | (cp & 0x3F));
                    str.replace(i, tail - head + 1 + prefix, utf8);
                    i += utf8.size() - 1; // the loop's ++i skips the last byte
                }
            }
        }
    }

    return str;
}

void
Project::getEnvironmentVariables(std::map<std::string, std::string>& env) const
{
    std::list<std::vector<std::string> > table;

    _imp->envVars->getTable(&table);
    for (std::list<std::vector<std::string> >::iterator it = table.begin(); it != table.end(); ++it) {
        assert(it->size() == 2);
        env[(*it)[0]] = (*it)[1];
    }
}

void
Project::expandVariable(const std::map<std::string, std::string>& env,
                        std::string& str)
{
    ///Loop while we can still expand variables, up to NATRON_PROJECT_ENV_VAR_MAX_RECURSION recursions
    for (int i = 0; i < NATRON_PROJECT_ENV_VAR_MAX_RECURSION; ++i) {
        for (std::map<std::string, std::string>::const_iterator it = env.begin(); it != env.end(); ++it) {
            if ( expandVariable(it->first, it->second, str) ) {
                break;
            }
        }
    }
}

bool
Project::expandVariable(const std::string& varName,
                        const std::string& varValue,
                        std::string& str)
{
    // str is "[varName]" or "[varName]..." ("[Project]" alone is the project's folder)
    if ( ( str.size() >= (varName.size() + 2) ) && ///can contain the environment variable name
         ( str[0] == '[') && /// env var name is bracketed
         ( str.substr( 1, varName.size() ) == varName) && /// starts with the environment variable name
         ( str[varName.size() + 1] == ']') ) { /// env var name is bracketed
        str.erase(str.begin() + varName.size() + 1);
        str.erase( str.begin() );
        str.replace(0, varName.size(), varValue);
        // a root value has its separator ("/", "D:/"): [Project]/a.exr is /a.exr, not //a.exr, also in a project
        // saved by 2.5, whose [Project] was "D:" for a project in the root of drive D, and through a path defined as
        // "[Project]/" ([Disk]/a.exr gives [Project]//a.exr, which is D:/a.exr too); no path is made relative to a
        // root with a separator after it (makeRelativeToVariable(), findReplaceVariable()), so none is lost here
        if ( StrUtils::isRootFolder(varValue) ) {
            while ( ( str.size() > varValue.size() ) && StrUtils::isPathSeparator(str[varValue.size()]) ) {
                str.erase(varValue.size(), 1);
            }
        }

        return true;
    }

    return false;
}

// true if the path str is the folder dir or a path in it: "/a/bc" is not in "/a/b"
static bool
isInFolder(const std::string& str,
           const std::string& dir)
{
    if ( dir.empty() || ( str.compare(0, dir.size(), dir) != 0 ) ) {
        return false;
    }
    if ( str.size() == dir.size() ) {
        return true;
    }
    const char last = dir[dir.size() - 1];
    const char next = str[dir.size()];

    return last == '/' || last == '\\' || next == '/' || next == '\\';
}

// The length of the root of the path (with "/" separators): 3 for "C:/", 1 for "/", the length of "//server/share"
// for a share; the walks up the path stop there (on Windows, "/" is the root of the current drive).
static int
rootLength(const QString& path)
{
    if ( path.startsWith( QString::fromUtf8("//") ) ) {
        const int server = path.indexOf(QLatin1Char('/'), 2);
        const int share = (server < 0) ? -1 : path.indexOf(QLatin1Char('/'), server + 1);

        return (share < 0) ? path.size() : share;
    }
    if ( (path.size() >= 3) && (path[1] == QLatin1Char(':')) && (path[2] == QLatin1Char('/')) ) {
        return 3;
    }

    return 1;
}

// The file (absolute, without "..") through the first of its folders as written, from its root (the file itself last),
// that is one of the folders (absolute, with their symbolic links resolved) or in one once its own links are resolved
// (QFileInfo::canonicalFilePath()): that folder resolved, then the rest of the file as written, so that a link after
// it stays as written ([Project]/latest/a.exr, not [Project]/v002/a.exr; [Project]/plates/a.exr for a link out of the
// folder); empty if there is none. A file to write in folders that don't exist yet goes through its deepest existing
// folder: the walk stops at the first folder that doesn't exist, in which no existing folder can be. Each folder of
// the file is resolved once, whatever the number of folders. A file with ".." is not resolved: the save keeps it as
// written, and after a link ".." is the parent of the link's target on macOS and Linux, but removed as text on
// Windows.
static QString
resolvedIntoFolders(const QString& file,
                    const std::vector<std::string>& canonicalFolders)
{
    if ( canonicalFolders.empty() || !QDir::isAbsolutePath(file) || Project::hasParentFolderName( file.toStdString() ) ) {
        return QString();
    }
    const QString written = QDir::fromNativeSeparators(file);
    const int root = rootLength(written);
    for (int end = written.indexOf(QLatin1Char('/'), root); ; end = written.indexOf(QLatin1Char('/'), end + 1) ) {
        const QString ancestor = (end < 0) ? written : written.left(end);
        const QString resolved = QFileInfo(ancestor).canonicalFilePath();
        if ( resolved.isEmpty() ) {
            return QString();
        }
        const std::string resolvedAncestor = resolved.toStdString();
        for (std::vector<std::string>::const_iterator it = canonicalFolders.begin(); it != canonicalFolders.end(); ++it) {
            if ( isInFolder(resolvedAncestor, *it) ) {
                const QString after = (end < 0) ? QString() : written.mid(end + 1);

                return ( after.isEmpty() || resolved.endsWith( QLatin1Char('/') ) ) ? resolved + after : resolved + QLatin1Char('/') + after;
            }
        }
        if (end < 0) {
            return QString();
        }
    }
}

#ifndef __NATRON_WIN32__
// The file (absolute) with its folders up to its last ".." resolved (QFileInfo::canonicalFilePath()), as the
// system finds them (after a symbolic link to a folder, ".." is the parent of its target), and the rest as written
// (a file not written yet, a sequence's pattern, a link after the ".."); unchanged if those folders don't exist
static QString
withParentFolderNamesResolved(const QString& file)
{
    const QString written = QDir::fromNativeSeparators(file);
    int end = -1;
    const QString parent = QString::fromUtf8("..");
    for (int dots = written.indexOf(parent); dots >= 0; dots = written.indexOf(parent, dots + 1) ) {
        const bool starts = (dots == 0) || (written[dots - 1] == QLatin1Char('/'));
        const bool ends = (dots + 2 == written.size()) || (written[dots + 2] == QLatin1Char('/'));
        if (starts && ends) {
            end = dots + 2;
        }
    }
    if (end < 0) {
        return file;
    }
    const QString resolved = QFileInfo( written.left(end) ).canonicalFilePath();
    if ( resolved.isEmpty() ) {
        return file;
    }

    return resolved + written.mid(end); // the rest starts with its separator, or is empty
}
#endif

// The folder (absolute) with its symbolic links resolved, empty if it is relative or doesn't exist
static std::string
canonicalFolderOf(const std::string& folder)
{
    const QString path = QString::fromUtf8( folder.c_str() );

    return QDir::isAbsolutePath(path) ? QFileInfo(path).canonicalFilePath().toStdString() : std::string();
}

#ifndef __NATRON_WIN32__
// A folder (absolute, without "..") that doesn't exist yet, through its deepest existing folder with its symbolic
// links resolved, then the rest as written; empty if no folder of it exists
static std::string
canonicalMissingFolderOf(const std::string& folder)
{
    const QString written = QDir::fromNativeSeparators( QString::fromUtf8( folder.c_str() ) );
    if ( !QDir::isAbsolutePath(written) || Project::hasParentFolderName( written.toStdString() ) ) {
        return std::string();
    }
    const int root = rootLength(written);
    for (int slash = written.lastIndexOf( QLatin1Char('/') ); slash >= root - 1 && slash > 0;
         slash = written.lastIndexOf(QLatin1Char('/'), slash - 1) ) {
        const QString resolved = QFileInfo( written.left( std::max(slash, root) ) ).canonicalFilePath();
        if ( !resolved.isEmpty() ) {
            const QString rest = written.mid(slash + 1);

            return ( resolved.endsWith( QLatin1Char('/') ) ? resolved + rest : resolved + QLatin1Char('/') + rest ).toStdString();
        }
    }

    return std::string();
}

// The file (absolute, '/' separators) from its longest folder shared with the folder (absolute, matched on whole
// folder names, as written), resolved (QFileInfo::canonicalFilePath(), or canonicalMissingFolderOf()), then the rest
// of the file as written; empty if that folder resolves to nothing. The shared folder is a prefix of the file, so
// resolving it names the same file.
static QString
fromSharedFolderResolved(const QString& folder,
                         const QString& file)
{
    const QStringList folderNames = folder.split( QLatin1Char('/') );
    const QStringList fileNames = file.split( QLatin1Char('/') );
    int shared = 0;
    while ( (shared < folderNames.size()) && (shared < fileNames.size() - 1) && (folderNames[shared] == fileNames[shared]) ) {
        ++shared;
    }
    if (shared == 0) {
        return QString();
    }
    QString sharedFolder = QStringList( folderNames.mid(0, shared) ).join( QLatin1Char('/') );
    if ( sharedFolder.isEmpty() ) {
        sharedFolder = QString::fromUtf8("/");
    }
    QString resolved = QFileInfo(sharedFolder).canonicalFilePath();
    if ( resolved.isEmpty() ) {
        resolved = QString::fromStdString( canonicalMissingFolderOf( sharedFolder.toStdString() ) );
    }
    if ( resolved.isEmpty() ) {
        return QString();
    }
    const QString rest = QStringList( fileNames.mid(shared) ).join( QLatin1Char('/') );

    return resolved.endsWith( QLatin1Char('/') ) ? resolved + rest : resolved + QLatin1Char('/') + rest;
}
#endif

// Whether a path through the project path of value has a separator after the variable: when value doesn't end with
// one ([Project]/a.exr), or is a root, whose separator is its own ([Project]/a.exr for "/" or "D:/", which
// expandVariable() reads as /a.exr or D:/a.exr, as a project saved by 2.5 has it); not [Shots]a.exr for "/p/shots/"
static bool
takesSeparatorAfterVariable(const std::string& value)
{
    const char last = value.empty() ? 0 : value[value.size() - 1];

    return ( (last != '/') && (last != '\\') ) || StrUtils::isRootFolder(value);
}

// The rest of path (in folder, both in the same form) after folder, without its first separator (empty for the folder)
static std::string
pathAfterFolder(const std::string& path,
                const std::string& folder)
{
    std::string rest = path.substr( folder.size() );
    if ( !rest.empty() && ( (rest[0] == '/') || (rest[0] == '\\') ) ) {
        rest.erase(0, 1);
    }

    return rest;
}

void
Project::findReplaceVariable(const std::map<std::string, std::string>& env,
                             std::string& str)
{
    std::string longestName;
    std::string longestVar;

    for (std::map<std::string, std::string>::const_iterator it = env.begin(); it != env.end(); ++it) {
        if ( ( it->second.size() > longestVar.size() ) && isInFolder(str, it->second) ) {
            longestName = it->first;
            longestVar = it->second;
        }
    }
    if ( !longestName.empty() && !longestVar.empty() ) {
        std::string replaceStr;
        replaceStr += '[';
        replaceStr += longestName;
        replaceStr += ']';
        // (the separator of a root stays after the variable; a path with another separator after the root, such as
        // "//server/share" in "/" or "D://a.exr" in "D:/", stays as it is: expandVariable() would drop it)
        const bool keepSeparator = StrUtils::isRootFolder(longestVar) && ( str.size() > longestVar.size() );
        if ( keepSeparator && StrUtils::isPathSeparator(str[longestVar.size()]) ) {
            return;
        }
        str.replace(0, longestVar.size() - (keepSeparator ? 1 : 0), replaceStr);

        return;
    }
    // in no folder as written: the folders and str with their symbolic links resolved (a project saved through a
    // relative path, whose folder is made absolute from the working directory, which the system gives with its links
    // resolved, and a file typed through a link to it); str through its first folder that is in one of them once
    // resolved, then the same match: the longest folder
    const QString file = QString::fromUtf8( str.c_str() );
    if ( !QDir::isAbsolutePath(file) || hasParentFolderName(str) ) {
        return; // a relative path or a URI is in no folder; a path with ".." is matched only as written
    }
    std::vector<std::string> names, values, canonicalFolders;
    for (std::map<std::string, std::string>::const_iterator it = env.begin(); it != env.end(); ++it) {
        const std::string canonicalFolder = canonicalFolderOf(it->second);
        if ( !canonicalFolder.empty() ) {
            names.push_back(it->first);
            values.push_back(it->second);
            canonicalFolders.push_back(canonicalFolder);
        }
    }
    const std::string resolved = resolvedIntoFolders(file, canonicalFolders).toStdString();
    if ( resolved.empty() ) {
        return;
    }
    std::size_t longest = canonicalFolders.size();
    for (std::size_t i = 0; i < canonicalFolders.size(); ++i) {
        if ( ( (longest == canonicalFolders.size()) || ( canonicalFolders[i].size() > canonicalFolders[longest].size() ) ) &&
             isInFolder(resolved, canonicalFolders[i]) ) {
            longest = i;
        }
    }
    if ( longest == canonicalFolders.size() ) {
        return;
    }
    const std::string rest = pathAfterFolder(resolved, canonicalFolders[longest]);
    const std::string& value = values[longest];
    str = '[' + names[longest] + ']';
    if ( !rest.empty() ) {
        if ( takesSeparatorAfterVariable(value) ) {
            str += '/'; // unless the folder as written ends with the separator ([Shots]a.exr)
        }
        str += rest;
    }
}

void
Project::makeRelativeToVariable(const std::string& varName,
                                const std::string& varValue,
                                std::string& str)
{
    if ( varValue.empty() ) {
        return; // no folder: QDir would take the working directory
    }
    bool hasTrailingSep = varValue[varValue.size() - 1] == '/' || varValue[varValue.size() - 1] == '\\';
    std::string relative;

    if ( isInFolder(str, varValue) ) {
        relative = str.substr( varValue.size() );
        if ( !hasTrailingSep && !relative.empty() ) {
            relative.erase(0, 1); // the separator
        } else if ( StrUtils::isRootFolder(varValue) && !relative.empty() && StrUtils::isPathSeparator(relative[0]) ) {
            return; // another separator after the root stays as it is (see findReplaceVariable())
        }
    } else {
        QString folder = QString::fromUtf8( varValue.c_str() );
        QString file = QString::fromUtf8( str.c_str() );
        const std::string canonicalFolder = canonicalFolderOf(varValue);
        const std::string resolved = canonicalFolder.empty() ? std::string() :
                                     resolvedIntoFolders( file, std::vector<std::string>(1, canonicalFolder) ).toStdString();
        if ( !resolved.empty() ) {
            relative = pathAfterFolder(resolved, canonicalFolder);
        } else {
#ifndef __NATRON_WIN32__
            // both resolved: on macOS and Linux, after a link to a folder, ".." is the parent of its target, so the
            // path from the folder as written named another file when the link and its target are at another depth
            // (link2/p for link2 -> real gave [Project]/../../../store/a.exr for store/a.exr, the parent of the root),
            // and the path from the folder resolved to the file as written went through the root when a link is in
            // the folders they share (/tmp/a.exr from /tmp/p, /tmp -> /private/tmp). So the path goes from the
            // folder resolved (a folder that doesn't exist yet through its deepest existing folder) to the file
            // through the folder that both share as written, resolved, then the rest of the file as written, which
            // keeps its own links. A file with "..", which QDir::relativeFilePath() would remove as text, first has
            // its folders up to its last ".." resolved, as the system finds them ([Project]/../a.exr through the
            // link cur -> real/p is real/a.exr, also for a file not written yet or a sequence's pattern); when those
            // folders don't exist, its ".." is read as text. Windows removes "name\.." as text, so there the path
            // from the folder as written names the file.
            const std::string resolvedFolder = canonicalFolder.empty() ? canonicalMissingFolderOf(varValue) : canonicalFolder;
            if ( !resolvedFolder.empty() ) {
                const QString writtenFolder = QDir::fromNativeSeparators(folder);
                folder = QString::fromStdString(resolvedFolder);
                if ( hasParentFolderName(str) ) {
                    file = withParentFolderNamesResolved(file);
                }
                const QString through = fromSharedFolderResolved( writtenFolder, QDir::fromNativeSeparators(file) );
                if ( !through.isEmpty() ) {
                    file = through;
                }
            }
#endif
            const QString relativePath = QDir(folder).relativeFilePath(file);
            if ( QDir::isAbsolutePath(relativePath) ) {
                return; // another drive or share (Windows): there is no path from the folder
            }
            relative = relativePath.toStdString();
            if (relative == ".") {
                relative.clear();
            }
        }
    }
    // the folder itself is the bare variable
    str = '[' + varName + ']';
    if ( !relative.empty() ) {
        if ( takesSeparatorAfterVariable(varValue) ) {
            str += '/';
        }
        str += relative;
    }
}

bool
Project::fixFilePath(const std::string& projectPathName,
                     const std::string& newProjectPath,
                     std::string& filePath)
{
    if ( ( filePath.size() < (projectPathName.size() + 2) ) //< filepath doesn't have enough space to  contain the variable
         || ( filePath[0] != '[')
         || ( filePath[projectPathName.size() + 1] != ']')
         || ( filePath.substr( 1, projectPathName.size() ) != projectPathName) ) {
        return false;
    }

    // the file as the user sees it, its symbolic links not resolved (makeRelativeToVariable() resolves them only if
    // the file is not in the folder as written): resolved, a file through a link in the project's folder
    // ([Project]/latest/a.exr, latest -> v002) was saved through the link's target ([Project]/v002/a.exr, or
    // [Project]/../store/a.exr for a link out of the folder), and a file in a folder reached through a link through
    // the root ([Project]/../../real/p/a.exr)
    makeAbsolute(filePath);

    if ( newProjectPath.empty() ) {
        return true; //keep it absolute if the variables points to nothing
    } else {
        QDir dir( QString::fromUtf8( newProjectPath.c_str() ) );
        if ( !dir.exists() ) {
            return false;
        }

        makeRelativeToVariable(projectPathName, newProjectPath, filePath);

        return true;
    }
}

// A URI ("scheme://...", e.g. a built-in OpenColorIO config, ocio://default, #1261) is not a path
static bool
isUri(const std::string& str)
{
    // the scheme: a letter, then letters, digits, '+', '-' or '.' (RFC 3986), at least two characters, so that a
    // Windows drive ("C://dir") is not a scheme
    if ( str.empty() || !std::isalpha( static_cast<unsigned char>(str[0]) ) ) {
        return false;
    }
    std::size_t i = 1;
    while ( i < str.size() && ( std::isalnum( static_cast<unsigned char>(str[i]) ) || str[i] == '+' || str[i] == '-' || str[i] == '.' ) ) {
        ++i;
    }

    return i >= 2 && str.compare(i, 3, "://") == 0;
}

bool
Project::isRelative(const std::string& str)
{
    if ( isUri(str) ) {
        return false;
    }
#ifdef __NATRON_WIN32__

    return ( str.empty() || ( !str.empty() && (str[0] != '/')
                              && ( !(str.size() >= 2 && str[1] == ':') ) ) );
#else  //Unix
    return ( str.empty() || (str[0] != '/') );
#endif
}

// str with the project paths of env expanded, and, if it is then relative, after the folder of [Project]. Returns
// false if str is a relative path and [Project] has no value (an unsaved project), leaving it relative.
static bool
expandAndMakeAbsolute(const std::map<std::string, std::string>& envvar,
                      std::string& str)
{
    Project::expandVariable(envvar, str);
    if ( str.empty() || isUri(str) || !Project::isRelative(str) ) {
        return true;
    }
    ///If it doesn't start with an env var but is relative, prepend the project env var
    std::map<std::string, std::string>::const_iterator foundProject = envvar.find(NATRON_PROJECT_ENV_VAR_NAME);
    if ( foundProject != envvar.end() ) {
        if ( foundProject->second.empty() ) {
            return false;
        }
        const char& c = foundProject->second[foundProject->second.size() - 1];
        bool addTrailingSlash = c != '/' && c != '\\';
        std::string copy = foundProject->second;
        if (addTrailingSlash) {
            copy += '/';
        }
        copy += str;
        str = copy;
    }

    return true;
}

void
Project::expandFilePath(std::string& str) const
{
    std::map<std::string, std::string> envvar;

    getEnvironmentVariables(envvar);
    expandAndMakeAbsolute(envvar, str);
}

void
Project::makeAbsolute(std::string& str) const
{
    expandFilePath(str);
    // cleaned: with [Project] = "/p/." (a project saved through "/p/./a.ntp"), "[Project]/b.exr" is "/p/b.exr", not
    // "/p/./b.exr", which would be saved as "[Project]/./b.exr"; but not a path with "..", which the system resolves
    // after a symbolic link, as 2.5 left it
    const QString expanded = QString::fromUtf8( str.c_str() );
    if ( QDir::isAbsolutePath(expanded) && !hasParentFolderName(str) ) {
        str = QDir::cleanPath(expanded).toStdString();
    }
}

bool
Project::hasParentFolderName(const std::string& path)
{
    std::size_t start = 0;

    while (start <= path.size()) {
#ifdef __NATRON_WIN32__
        std::size_t end = path.find_first_of("/\\", start);
#else
        std::size_t end = path.find('/', start);
#endif
        if (end == std::string::npos) {
            end = path.size();
        }
        if ( path.compare(start, end - start, "..") == 0 ) {
            return true;
        }
        start = end + 1;
    }

    return false;
}

void
Project::canonicalizePath(std::string& str)
{
    std::map<std::string, std::string> envvar;

    getEnvironmentVariables(envvar);

    if ( !expandAndMakeAbsolute(envvar, str) ) {
        return;
    }

    if ( !str.empty() && !isUri(str) ) {
        ///Canonicalize
        QFileInfo info( QString::fromUtf8( str.c_str() ) );
        QString canonical =  info.canonicalFilePath();
        if ( canonical.isEmpty() ) {
            return;
        } else {
            str = canonical.toStdString();
        }
    }
}

void
Project::getProjectPathFolders(std::map<std::string, std::string>& folders) const
{
    std::map<std::string, std::string> envvar;

    getEnvironmentVariables(envvar);
    for (std::map<std::string, std::string>::const_iterator it = envvar.begin(); it != envvar.end(); ++it) {
        if ( usesUnsetProjectPath('[' + it->first + ']') ) {
            continue;
        }
        std::string folder = it->second;
        expandVariable(envvar, folder);
        folders[it->first] = folder;
    }
}

void
Project::simplifyPath(std::string& str)
{
    std::map<std::string, std::string> folders;

    getProjectPathFolders(folders);
    // a value through a project path, such as [Project]/shots/a.exr, is simplified as the file it names ([Shots]/a.exr);
    // it keeps its form when no project path contains that file
    std::string simplified = str;
    if ( !usesUnsetProjectPath(str) ) {
        std::map<std::string, std::string> envvar;
        getEnvironmentVariables(envvar);
        expandVariable(envvar, simplified);
    }
    const std::string expanded = simplified;
    Project::findReplaceVariable(folders, simplified);
    if (simplified == expanded) {
        return;
    }
    // a value through a project path keeps it when the one found has a folder no longer than its own (the same
    // folder: [Shots] = [Project] stays [Shots], which the user may point elsewhere later)
    const std::string::size_type ownEnd = str.find(']');
    const std::string::size_type foundEnd = simplified.find(']');
    if ( !str.empty() && (str[0] == '[') && (ownEnd != std::string::npos) && (foundEnd != std::string::npos) ) {
        std::map<std::string, std::string>::const_iterator own = folders.find( str.substr(1, ownEnd - 1) );
        std::map<std::string, std::string>::const_iterator found = folders.find( simplified.substr(1, foundEnd - 1) );
        if ( (own != folders.end()) && (found != folders.end()) && (own->second.size() >= found->second.size()) ) {
            return;
        }
    }
    str = simplified;
}

void
Project::makeRelativeToProject(std::string& str)
{
    if ( isUri(str) ) {
        return; // not a path
    }
    std::map<std::string, std::string> envvar;

    getEnvironmentVariables(envvar);

    std::map<std::string, std::string>::iterator found = envvar.find(NATRON_PROJECT_ENV_VAR_NAME);
    if ( ( found != envvar.end() ) && !found->second.empty() ) {
        makeRelativeToVariable(found->first, found->second, str);
    }
}

bool
Project::usesUnsetProjectPath(const std::string& filePath) const
{
    std::map<std::string, std::string> envvar;

    getEnvironmentVariables(envvar);
    std::map<std::string, std::string>::iterator found = envvar.find(NATRON_PROJECT_ENV_VAR_NAME);
    if ( found != envvar.end() ) {
        if ( !found->second.empty() ) {
            return false;
        }
        envvar.erase(found);
    }
    // Expand the other project paths first: one of them may start with [Project]
    std::string path = filePath;
    expandVariable(envvar, path);

    return expandVariable(NATRON_PROJECT_ENV_VAR_NAME, std::string(), path);
}

QString
Project::unsetProjectPathMessage(const std::string& filePath)
{
    return tr("The file path \"%1\" uses the [%2] path, the folder of the project file, which has no value until "
              "the project is saved. Save the project first, then set the file path again.")
           .arg( QString::fromUtf8( filePath.c_str() ), QString::fromUtf8(NATRON_PROJECT_ENV_VAR_NAME) );
}

void
Project::onOCIOConfigPathChanged(const std::string& path,
                                 bool block)
{
    // ended also when the table can't be decoded (a std::logic_error, ignored below): the block used to stay open
    const KnobChanges_RAII changes(this, block);

    try {
        std::string oldEnv;
        try {
            oldEnv = _imp->envVars->getValue();
        } catch (...) {
            // ignore
        }
        std::list<std::vector<std::string> > table;
        _imp->envVars->decodeFromKnobTableFormat(oldEnv, &table);

        ///If there was already a OCIO variable, update it, otherwise create it
        bool found = false;
        for (std::list<std::vector<std::string> >::iterator it = table.begin(); it != table.end(); ++it) {
            if ( (*it)[0] == NATRON_OCIO_ENV_VAR_NAME ) {
                // An empty path: the config has no folder (a built-in OpenColorIO config, ocio://..., #1261), or none
                // was loaded. Keep the project's own folder, which its [OCIO]/... paths need.
                if ( !path.empty() ) {
                    (*it)[1] = path;
                }
                found = true;
                break;
            }
        }
        if (!found) {
            std::vector<std::string> vec(2);
            vec[0] = NATRON_OCIO_ENV_VAR_NAME;
            vec[1] = path;
            table.push_back(vec);
        }

        std::string newEnv = _imp->envVars->encodeToKnobTableFormat(table);

        if (oldEnv != newEnv) {
            if ( appPTR->getCurrentSettings()->isAutoFixRelativeFilePathEnabled() ) {
                fixRelativeFilePaths(NATRON_OCIO_ENV_VAR_NAME, path, block);
            }
            _imp->envVars->setValue(newEnv);
        }
    } catch (std::logic_error&) {
        // ignore
    }
}

// The OpenColorIO configuration of a project: the project saves it, by name (a bundled configuration), path or URI
// (Settings::resolveOcioConfig()), and uses it when it is loaded. The plug-ins read the configuration from the OCIO
// environment variable when they describe their parameters, once per process (AppManager::isOCIOConfigUsedByPlugins()):
// after that, a project with another configuration gets a note that tells to restart Natron.
bool
Project::useOcioConfig(const std::string& config,
                       QString* reason)
{
    assert(reason);
    reason->clear();
    const SettingsPtr settings = appPTR->getCurrentSettings();
    if ( !settings->getOcioEnvAtStartup().isEmpty() ) {
        // the OCIO environment variable at startup overrides the project's configuration (reportOcioConfigOfLoadedProject())
        return true;
    }
    QString error;
    const QString file = settings->resolveOcioConfig(config, this, &error);
    if ( file.isEmpty() ) {
        *reason = error.isEmpty() ? tr("the OpenColorIO configurations bundled with %1 are not installed.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) : error;

        return false;
    }
    const QString current = qEnvironmentVariable(NATRON_OCIO_ENV_VAR_NAME);
    if ( Settings::isSameOcioConfig(file, current) ) {
        return true;
    }
    QString ofPlugins;
    if ( appPTR->isOCIOConfigUsedByPlugins(&ofPlugins) && !Settings::isSameOcioConfig(file, ofPlugins) ) {
        *reason = tr("the OpenColorIO nodes of this session already use %1, which they read when the first of them was made; "
                     "to use %2, restart %3 and open this project first.")
                  .arg( ofPlugins.isEmpty() ? tr("no configuration") : ofPlugins, file, QString::fromUtf8(NATRON_APPLICATION_NAME) );

        return false;
    }
    settings->setCurrentOcioConfig(file);

    return true;
}

void
Project::setOcioConfigOfNewProject()
{
    const SettingsPtr settings = appPTR->getCurrentSettings();
    if ( !settings->getOcioEnvAtStartup().isEmpty() ) {
        // The OCIO environment variable at startup overrides the configuration (useOcioConfig()), and the project
        // saves it only if it names a file in the project's folder (getOcioConfigToSave()): otherwise a project saves
        // a configuration only if it was saved with one or one is set in it, so that a project opened and saved again
        // is the same file, without a path that may not exist on another computer
        // (a value only after a script set one in the new, empty project, before a change of the preference:
        // Settings::onOcioConfigPreferenceChanged())
        if ( !_imp->ocioConfig->getValue().empty() ) {
            _imp->ocioConfig->setValue( std::string() );
        }

        return;
    }
    std::string config = settings->getOcioConfigForNewProjects();
    QString reason;
    if ( !useOcioConfig(config, &reason) ) {
        // the configuration that its nodes will use
        config = settings->ocioConfigName( qEnvironmentVariable(NATRON_OCIO_ENV_VAR_NAME) );
    }
    _imp->ocioConfig->setValue(config);
}

void
Project::applyOcioConfigOfLoadedProject()
{
    if (_imp->ocioConfigApplied) {
        return;
    }
    _imp->ocioConfigApplied = true;
    const std::string saved = _imp->ocioConfig->getValue();
    _imp->ocioConfigFailure.clear();
    if ( saved.empty() ) {
        // saved without a configuration (by Natron 2.5 or earlier, under the OCIO environment variable, or by a
        // script): it gets the configuration of new projects, which it saves from now on, unless the OCIO environment
        // variable at startup overrides it (after it, since a Python project's handler of the value takes it for one
        // that the script set)
        setOcioConfigOfNewProject();
        _imp->ocioConfigSavedWithProject = false;
        // (a Python project raises no loading flag: Natron 2.5 saved none)
        _imp->ocioConfigMissingInNatron25Project = isLoadingProjectOlderThan26();
    } else {
        _imp->ocioConfigSavedWithProject = true;
        useOcioConfig(saved, &_imp->ocioConfigFailure);
    }
}

QString
Project::getOcioConfigNote() const
{
    return _imp->ocioConfigNote;
}

std::string
Project::getOcioConfigToSave(const std::string& fileFolder) const
{
    // as the file parameters of the nodes are saved (filePathToSave()): a file in the folder of a project path, such as
    // [Project], through that project path, also for a copy saved in another folder
    const SavedPathFolders folders = savedPathFolders(*this, fileFolder);
    const std::string config = _imp->ocioConfig->getValue();
    if ( !config.empty() ) {
        return filePathToSave(folders, config);
    }
    // empty while the OCIO environment variable at startup overrides the configuration (setOcioConfigOfNewProject()):
    // the project saves the variable only if its file is in the folder of the file, as [Project]/..., where the project
    // finds it again without the variable, on any computer
    SavedPathFolders projectFolder = folders;
    projectFolder.folders.clear();
    const std::map<std::string, std::string>::const_iterator inProject = folders.folders.find(NATRON_PROJECT_ENV_VAR_NAME);
    if ( inProject == folders.folders.end() ) {
        return std::string();
    }
    projectFolder.folders.insert(*inProject);
    const std::string saved = filePathToSave( projectFolder, appPTR->getCurrentSettings()->getOcioEnvAtStartup().toStdString() );

    return ( saved.compare(0, sizeof("[" NATRON_PROJECT_ENV_VAR_NAME "]") - 1, "[" NATRON_PROJECT_ENV_VAR_NAME "]") == 0 ) ? saved : std::string();
}

KnobFilePtr
Project::getOcioConfigKnob() const
{
    return _imp->ocioConfig;
}

bool
Project::isNewAndEmpty() const
{
    if ( isLoadingProject() || isRunningPythonProjectScript() || hasProjectBeenSavedByUser() ) {
        return false;
    }
    // the Viewer that a new project of the GUI has (resetProject()) doesn't count
    const NodesList nodes = getNodes();
    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( !(*it)->isEffectViewer() ) {
            return false;
        }
    }

    return true;
}

double
Project::getProjectFrameRate() const
{
    return _imp->frameRate->getValue();
}

KnobPathPtr
Project::getEnvVarKnob() const
{
    return _imp->envVars;
}

std::string
Project::getOnProjectLoadCB(bool* nameOnly) const
{
    return _imp->onProjectLoadCB->getCallback(nameOnly);
}

std::string
Project::getOnProjectSaveCB(bool* nameOnly) const
{
    return _imp->onProjectSaveCB->getCallback(nameOnly);
}

std::string
Project::getOnProjectCloseCB(bool* nameOnly) const
{
    return _imp->onProjectCloseCB->getCallback(nameOnly);
}

std::string
Project::getOnNodeCreatedCB(bool* nameOnly) const
{
    return _imp->onNodeCreated->getCallback(nameOnly);
}

std::string
Project::getOnNodeDeleteCB(bool* nameOnly) const
{
    return _imp->onNodeDeleted->getCallback(nameOnly);
}

bool
Project::isProjectClosing() const
{
    QMutexLocker k(&_imp->projectClosingMutex);

    return _imp->projectClosing;
}

bool
Project::isFrameRangeLocked() const
{
    return _imp->lockFrameRange->getValue();
}

void
Project::getFrameRange(double* first,
                       double* last) const
{
    *first = _imp->frameRange->getValue(0);
    *last = _imp->frameRange->getValue(1);
}

void
Project::unionFrameRangeWith(int first,
                             int last)
{
    int curFirst, curLast;
    bool mustSet = !_imp->frameRange->hasModifications() && first != last;

    curFirst = _imp->frameRange->getValue(0);
    curLast = _imp->frameRange->getValue(1);
    curFirst = !mustSet ? std::min(first, curFirst) : first;
    curLast = !mustSet ? std::max(last, curLast) : last;
    setFrameRange(curFirst, curLast);
}

void
Project::setFrameRange(int first,
                       int last)
{
    const KnobChanges_RAII changes(this);
    KnobDimensionsChange_RAII change(_imp->frameRange); // one change of the range: its handler sees both ends
    _imp->frameRange->setValue(first, ViewSpec::all(), 0);
    _imp->frameRange->setValue(last, ViewSpec::all(), 1);
    change.end();
}

void
Project::recomputeFrameRangeFromReaders()
{
    int first = 1, last = 1;

    recomputeFrameRangeForAllReaders(&first, &last);
    setFrameRange(first, last);
}

void
Project::createViewer()
{
    if ( getApp()->isBackground() ) {
        return;
    }

    CreateNodeArgs args( PLUGINID_NATRON_VIEWER, shared_from_this() );
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    getApp()->createNode(args);
}

static bool
hasNodeOutputsInList(const NodesList& nodes,
                     const NodePtr& node)
{
    const NodesWList& outputs = node->getGuiOutputs();
    bool foundOutput = false;

    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if (*it != node) {
            for (NodesWList::const_iterator it2 = outputs.begin(); it2 != outputs.end(); ++it2) {
                if (it2->lock() == *it) {
                    foundOutput = true;
                    break;
                }
            }
            if (foundOutput) {
                break;
            }
        }
    }

    return foundOutput;
}

static bool
hasNodeInputsInList(const NodesList& nodes,
                    const NodePtr& node)
{
    const std::vector<NodeWPtr>& inputs = node->getGuiInputs();
    bool foundInput = false;

    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if (*it != node) {
            for (std::size_t i = 0; i < inputs.size(); ++i) {
                NodePtr input = inputs[i].lock();
                if (input == *it) {
                    foundInput = true;
                    break;
                }
            }
            if (foundInput) {
                break;
            }
        }
    }

    return foundInput;
}

// Adds node and the nodes of nodes upstream of it to tree, in the order of the former recursion
//     void add(n) {
//         if (n is marked || n is not in nodes) return;
//         if (no input of n is in nodes) { add n to tree.inputs; mark n; }
//         else { add n to tree.inbetweenNodes; mark n; for (input : GUI inputs of n, in order) add(input); }
//     }
// without its stack frame per node, which overflowed the stack on project load in deep graphs (#1628)
static void
addTreeInputs(const NodesList& nodes,
              const NodePtr& node,
              Project::NodesTree& tree,
              std::set<const Node*>& markedNodes)
{
    std::vector<NodePtr> toVisit(1, node); // the nodes to visit, last first

    while ( !toVisit.empty() ) {
        const NodePtr current = std::move( toVisit.back() );
        toVisit.pop_back();
        if ( markedNodes.count( current.get() ) || ( std::find(nodes.begin(), nodes.end(), current) == nodes.end() ) ) {
            continue;
        }
        markedNodes.insert( current.get() );
        const std::vector<NodeWPtr>& inputs = current->getGuiInputs();
        if ( !hasNodeInputsInList(nodes, current) ) {
            Project::TreeInput input;
            input.node = current;
            input.inputs.resize( inputs.size() );
            for (std::size_t i = 0; i < inputs.size(); ++i) {
                input.inputs[i] = inputs[i].lock();
            }
            tree.inputs.push_back(input);
        } else {
            tree.inbetweenNodes.push_back(current);
            for (std::vector<NodeWPtr>::const_reverse_iterator it = inputs.rbegin(); it != inputs.rend(); ++it) {
                NodePtr input = it->lock();
                if (input) {
                    toVisit.push_back( std::move(input) );
                }
            }
        }
    }
}

void
Project::extractTreesFromNodes(const NodesList& nodes,
                               std::list<Project::NodesTree>& trees)
{
    std::set<const Node*> markedNodes;

    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        bool isOutput = !hasNodeOutputsInList(nodes, *it);
        if (isOutput) {
            NodesTree tree;
            tree.output.node = *it;
            for ( const std::pair<NodePtr, int>& link : (*it)->getGuiOutputLinks() ) {
                tree.output.outputs.push_back( std::make_pair(link.second, link.first) );
            }

            const std::vector<NodeWPtr>& inputs = (*it)->getGuiInputs();
            for (U32 i = 0; i < inputs.size(); ++i) {
                NodePtr input = inputs[i].lock();
                if (input) {
                    addTreeInputs(nodes, input, tree, markedNodes);
                }
            }

            if ( tree.inputs.empty() ) {
                TreeInput input;
                input.node = *it;

                const std::vector<NodeWPtr>& inputs = (*it)->getGuiInputs();
                input.inputs.resize( inputs.size() );
                for (std::size_t i = 0; i < inputs.size(); ++i) {
                    input.inputs[i] = inputs[i].lock();
                }
                tree.inputs.push_back(input);
            }

            trees.push_back(tree);
        }
    }
}


bool
Project::addFormat(const std::string& formatSpec,
                   std::string* error)
{
    const QString spec = QString::fromUtf8( formatSpec.c_str() );
    const ParsedFormatSpec parsed = parseFormatSpec(spec);

    if ( !parsed.error.isEmpty() ) {
        if (error) {
            *error = QString::fromUtf8("invalid format spec \"%1\": %2; expected \"name widthxheight [pixel aspect ratio]\", "
                                       "e.g. \"HD 1920x1080 1\"").arg(spec, parsed.error).toStdString();
        }

        return false;
    }
    QMutexLocker k(&_imp->formatMutex);
    bool existed;
    tryAddProjectFormat(parsed.format, &existed);

    return true;
}

void
Project::onProjectFormatPopulated()
{
    int index = _imp->formatKnob->getValue();
    NodesList nodes;

    getNodes_recursive(nodes, true);
    std::vector<ChoiceOption> entries = _imp->formatKnob->getEntries_mt_safe();
    for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        (*it)->refreshFormatParamChoice(entries, index, false);
    }
}

void
Project::setTimeLine(const TimeLinePtr& timeline)
{
    _imp->timeline = timeline;
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_Project.cpp"
