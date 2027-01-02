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

#ifndef PLUGIN_H
#define PLUGIN_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <atomic>
#include <cassert>
#include <vector>
#include <set>
#include <map>
#include <condition_variable>
#include <mutex>
#include <string>
#include <array>
#include <list>
#include <QString>
#include <QStringList>
#include <QRecursiveMutex>

#include "Global/Enums.h"
#include "Engine/EngineFwd.h"
#include "Engine/PluginActionShortcut.h"

#ifdef SBK_RUN
NATRON_NAMESPACE_USING
#endif

NATRON_NAMESPACE_ENTER

/**
 * @brief The render lock of an Unsafe plug-in (kOfxImageEffectRenderUnsafe: "only a single 'render' call can be made
 * at any time among all instances", ofxImageEffect.h), shared by all its instances (Plugin::getPluginLock()). It is
 * held by a render action (its owner, see RenderLock in EffectInstanceRenderRoI.cpp), on the thread that runs the
 * action and on the threads of the multi-thread suite that the action starts (#2697): each of them holds it once
 * while it runs code of the action, and releases it while it renders upstream. The lock is free when no thread holds
 * it for its owner: another render action may then take it. A thread of the owner never waits for it while the owner
 * holds it, and a lock that is free or held by the owner is taken at once.
 **/
class PluginRenderLock
{
public:
    /// The render action that holds the lock (the RenderLock of the action's thread)
    typedef const void* Owner;

    PluginRenderLock() = default;
    PluginRenderLock(const PluginRenderLock&) = delete;
    PluginRenderLock& operator=(const PluginRenderLock&) = delete;

    /// Waits until the lock is free or held by owner, then holds it once more for owner
    void lock(Owner owner)
    {
        std::unique_lock<std::mutex> l(_mutex);
        _released.wait(l, [this, owner]() { return !_owner || (_owner == owner); });
        _owner = owner;
        ++_holds;
    }

    /// The same without waiting: false if another owner holds the lock
    bool tryLock(Owner owner)
    {
        std::lock_guard<std::mutex> l(_mutex);
        if ( _owner && (_owner != owner) ) {
            return false;
        }
        _owner = owner;
        ++_holds;

        return true;
    }

    /// One hold less for owner, which holds it: the lock is free when its owner holds it no more
    void unlock(Owner owner)
    {
        {
            std::lock_guard<std::mutex> l(_mutex);
            assert( (_owner == owner) && (_holds > 0) );
            (void)owner;
            if (--_holds > 0) {
                return;
            }
            _owner = nullptr;
        }
        _released.notify_all();
    }

private:
    std::mutex _mutex; // a leaf: guards the two members below, never held while waiting for anything else
    std::condition_variable _released;
    Owner _owner = nullptr; // NULL when free
    int _holds = 0; // the holds of _owner
};


class PluginGroupNode
{
    QString _id;
    QString _label;
    QString _iconPath;
    int _major, _minor;
    std::list<PluginGroupNodePtr> _children;
    PluginGroupNodeWPtr _parent;
    bool _notHighestMajorVersion;
    bool _isUserCreatable;

public:
    PluginGroupNode(const QString & pluginID,
                    const QString & pluginLabel,
                    const QString & iconPath,
                    int major,
                    int minor,
                    bool isUserCreatable)
        : _id(pluginID)
        , _label(pluginLabel)
        , _iconPath(iconPath)
        , _major(major)
        , _minor(minor)
        , _children()
        , _parent()
        , _notHighestMajorVersion(false)
        , _isUserCreatable(isUserCreatable)
    {
    }

    bool getIsUserCreatable() const
    {
        return _isUserCreatable;
    }

    const QString & getID() const
    {
        return _id;
    }

    const QString & getLabel() const
    {
        return _label;
    }

    const QString getLabelVersionMajorEncoded() const
    {
        return _label + QString::fromUtf8(" ") + QString::number(_major);
    }

    void setLabel(const QString & label)
    {
        _label = label;
    }

    const QString & getIconPath() const
    {
        return _iconPath;
    }

    void setIconPath(const QString & iconPath)
    {
        _iconPath = iconPath;
    }

    const std::list<PluginGroupNodePtr> & getChildren() const
    {
        return _children;
    }

    void tryAddChild(const PluginGroupNodePtr& plugin);
    void tryRemoveChild(PluginGroupNode* plugin);

    PluginGroupNodePtr getParent() const
    {
        return _parent.lock();
    }

    void setParent(const PluginGroupNodePtr& parent)
    {
        _parent = parent;
    }

    bool hasParent() const
    {
        return _parent.lock().get() != NULL;
    }

    int getMajorVersion() const
    {
        return _major;
    }

    int getMinorVersion() const
    {
        return _minor;
    }

    bool getNotHighestMajorVersion() const
    {
        return _notHighestMajorVersion;
    }

    void setNotHighestMajorVersion(bool v)
    {
        _notHighestMajorVersion = v;
    }
};


class Plugin
{
    LibraryBinary* _binary;
    QString _resourcesPath; // Path to the resources (images etc..) of the plug-in, or empty if statically linked  (expected to be found in resources)
    QString _id;
    QString _label;
    QString _iconFilePath;
    QStringList _groupIconFilePath;
    QStringList _grouping;
    QString _labelWithoutSuffix;
    QString _pythonModule;
    OFX::Host::ImageEffect::ImageEffectPlugin* _ofxPlugin;
    OFX::Host::ImageEffect::Descriptor* _ofxDescriptor;
    // the render lock shared by the instances of the plug-in (getPluginLock()), taken by the renders of an Unsafe one
    // after the node's render lock (the threading chapter of the Maintainer Guide); null if the plug-in has none
    PluginRenderLock* _lock;

    int _majorVersion;
    int _minorVersion;
    Natron::ContextEnum _ofxContext;
    mutable bool _hasShortcutSet; //< to speed up the keypress event of Nodegraph, this is used to find out quickly whether it has a shortcut or not.
    bool _isReader, _isWriter;

    // Deprecated plug-ins (for OFX plug-ins: kOfxImageEffectPluginPropObsolete, see
    // OfxHost::isPluginObsolete()) are disabled by default, so that they are not offered for new
    // nodes (getIsUserCreatable()), but the user may enable them in the Preferences (#171). They
    // still load in existing projects. Even enabled, they are never registered as readers or writers
    // of file formats (OfxHost).
    bool _isDeprecated;

    //Is not visible by the user, just for internal use
    bool _isInternalOnly;

    // The last kOfxActionCreateInstance of this OFX plug-in returned kOfxStatUnlicensed: the missing-plug-ins reason
    // says so (PlaceholderNode::getMissingPluginReason(), #2290). Atomic: a node may be created on a Python thread.
    std::atomic<bool> _unlicensed;

    // The host offers the OFX plug-in for new nodes (AppManager::refreshOfferedPlugins()): false when it can't render
    // on this host, which "SHOULD NOT offer" it (OFX::Host::ImageEffect::canRenderOnHost()). Its nodes that exist stay.
    // Both under one mutex, so that they agree: a node may be created on a Python thread.
    mutable std::mutex _offeredMutex;
    bool _offered = true;
    std::string _notOfferedReason;

    //When the plug-in is a PyPlug, if this is set to true, the script will not be embedded into a group
    bool _toolSetScript;
    mutable bool _activated;

    /*
       These are shortcuts that the plug-in registered
     */
    std::list<PluginActionShortcut> _shortcuts;
    /// the Preferences > Plug-ins switches, written on the main thread and read by the render threads: render scale
    /// (EffectInstance) and multi-threading (Node::getCurrentRenderThreadSafety()). Its GPU API order is in
    /// Settings::getPluginGPUApiOrder().
    std::atomic<bool> _renderScaleEnabled;
    std::atomic<bool> _multiThreadingEnabled;

    Natron::PluginOpenGLRenderSupport _openglRenderSupport;
    /// the descriptor's support of the buffer APIs (OpenCL, Metal, CUDA), by GPUApi (GPUSupport values)
    std::array<int, 4> _gpuSupport;
    /// the buffer APIs that the descriptor declares, whether this build has them or not (a GPUApiSet)
    unsigned int _declaredGPUApis = 0;
    /// kOfxImageEffectPropCPURenderSupported isn't "false"
    bool _cpuRenderSupported;

public:

    Plugin()
        : _binary(NULL)
        , _resourcesPath()
        , _id()
        , _label()
        , _iconFilePath()
        , _groupIconFilePath()
        , _grouping()
        , _labelWithoutSuffix()
        , _pythonModule()
        , _ofxPlugin(0)
        , _ofxDescriptor(0)
        , _lock()
        , _majorVersion(0)
        , _minorVersion(0)
        , _ofxContext(eContextNone)
        , _hasShortcutSet(false)
        , _isReader(false)
        , _isWriter(false)
        , _isDeprecated(false)
        , _isInternalOnly(false)
        , _unlicensed(false)
        , _toolSetScript(false)
        , _openglRenderSupport(ePluginOpenGLRenderSupportNone)
        , _gpuSupport{ {0, 0, 0, 0} }
        , _cpuRenderSupported(true)
    {
        restoreDefaultFlags();
    }

    Plugin(LibraryBinary* binary,
           const QString& resourcesPath,
           const QString & id,
           const QString & label,
           const QString & iconFilePath,
           const QStringList & groupIconFilePath,
           const QStringList & grouping,
           PluginRenderLock* lock,

           int majorVersion,
           int minorVersion,
           bool isReader,
           bool isWriter,
           bool isDeprecated)
        : _binary(binary)
        , _resourcesPath(resourcesPath)
        , _id(id)
        , _label(label)
        , _iconFilePath(iconFilePath)
        , _groupIconFilePath(groupIconFilePath)
        , _grouping(grouping)
        , _labelWithoutSuffix()
        , _pythonModule()
        , _ofxPlugin(0)
        , _ofxDescriptor(0)
        , _lock(lock)
        , _majorVersion(majorVersion)
        , _minorVersion(minorVersion)
        , _ofxContext(eContextNone)
        , _hasShortcutSet(false)
        , _isReader(isReader)
        , _isWriter(isWriter)
        , _isDeprecated(isDeprecated)
        , _isInternalOnly(false)
        , _unlicensed(false)
        , _toolSetScript(false)
        , _openglRenderSupport(ePluginOpenGLRenderSupportNone)
        , _gpuSupport{ {0, 0, 0, 0} }
        , _cpuRenderSupported(true)
    {
        restoreDefaultFlags();
        if ( _resourcesPath.isEmpty() ) {
            _resourcesPath = QLatin1String(":/Resources/");
        }
    }

    ~Plugin();

    void setShorcuts(const std::list<PluginActionShortcut>& shortcuts)
    {
        _shortcuts = shortcuts;
    }

    const std::list<PluginActionShortcut>& getShortcuts() const
    {
        return _shortcuts;
    }

    const QString& getResourcesPath() const
    {
        return _resourcesPath;
    }

    QString getPluginShortcutGroup() const;

    bool getIsForInternalUseOnly() const { return _isInternalOnly; }

    void setForInternalUseOnly(bool b) { _isInternalOnly = b; }

    bool isUnlicensed() const { return _unlicensed.load(); }

    void setUnlicensed(bool unlicensed) { _unlicensed.store(unlicensed); }

    /// whether the host offers the plug-in for new nodes (getIsUserCreatable() is false if not); if not, *reason
    /// (if not null) says why, in English, for the messages
    bool isOffered(std::string* reason = nullptr) const;
    /// false if offered didn't change
    bool setOffered(bool offered, const std::string& reason);

    bool getIsDeprecated() const { return _isDeprecated; }

    bool getIsUserCreatable() const;

    void setPluginID(const QString & id);


    const QString & getPluginID() const;

    bool isReader() const;

    bool isWriter() const;

    void setPluginLabel(const QString & label);

    const QString & getPluginLabel() const;
    const QString getLabelVersionMajorMinorEncoded() const;
    static QString makeLabelWithoutSuffix(const QString& label);

    /**
     * @brief A safe slug for a grouping path, used in file names and URLs:
     * in each level, ASCII letters and digits are kept, other ASCII characters (punctuation, spaces)
     * are dropped, and non-ASCII characters are encoded as xHHHH. Levels are joined by '_'.
     * For example, "G'MIC/Colors" and "GMIC/Colors" both give "GMIC_Colors", and "Façade" gives "Fax00E7ade".
     * The result never contains '-', which callers may use to make ids unique.
     **/
    static QString makeGroupingId(const QStringList& grouping);
    const QString& getLabelWithoutSuffix() const;
    void setLabelWithoutSuffix(const QString& label);

    const QString getLabelVersionMajorEncoded() const;

    QString generateUserFriendlyPluginID() const;

    QString generateUserFriendlyPluginIDMajorEncoded() const;

    const QString & getIconFilePath() const;

    void setIconFilePath(const QString& filePath);

    const QStringList & getGroupIconFilePath() const;
    const QStringList & getGrouping() const;

    void setToolsetScript(bool isToolset);

    bool getToolsetScript() const;

    PluginRenderLock* getPluginLock() const;

    LibraryBinary* getLibraryBinary() const;

    int getMajorVersion() const;

    int getMinorVersion() const;

    void setHasShortcut(bool has) const;

    bool getHasShortcut() const;

    void setPythonModule(const QString& module);

    const QString& getPythonModule() const;

    void getPythonModuleNameAndPath(QString* moduleName, QString* modulePath) const;

    void setOfxPlugin(OFX::Host::ImageEffect::ImageEffectPlugin* p);

    OFX::Host::ImageEffect::ImageEffectPlugin* getOfxPlugin() const;
    OFX::Host::ImageEffect::Descriptor* getOfxDesc(Natron::ContextEnum* ctx) const;

    void setOfxDesc(OFX::Host::ImageEffect::Descriptor* desc, Natron::ContextEnum ctx);

    bool isRenderScaleEnabled() const;
    void setRenderScaleEnabled(bool b);

    bool isMultiThreadingEnabled() const;
    void setMultiThreadingEnabled(bool b);

    bool isActivated() const;
    void setActivated(bool b);

    // Resets the user-settable flags above (activated, render scale, multi-threading)
    // to their defaults: everything enabled, except that deprecated plug-ins are deactivated (#171).
    void restoreDefaultFlags();

    void setOpenGLRenderSupport(Natron::PluginOpenGLRenderSupport support);
    Natron::PluginOpenGLRenderSupport getPluginOpenGLRenderSupport() const;

    /// the descriptor's support of a GPU API (OpenGL's from getPluginOpenGLRenderSupport())
    void setGPUSupport(GPUApi api, GPUSupport support);
    GPUSupport getGPUSupport(GPUApi api) const;
    /// the plug-in supports at least one GPU API
    bool supportsAnyGPUApi() const;
    /// The buffer APIs (OpenCL, Metal, CUDA) that the descriptor declares (bufferApiSupport()), also those that this
    /// build doesn't have (getGPUSupport() is None for them): the node has their checkboxes on every OS, so that a
    /// project keeps them. declaresGPUApi(OpenGL) is getGPUSupport(OpenGL) != None.
    void setDeclaredGPUApis(unsigned int apis) { _declaredGPUApis = apis; } ///< a GPUApiSet
    bool declaresGPUApi(GPUApi api) const;
    bool declaresAnyGPUApi() const;
    /// kOfxImageEffectPropCPURenderSupported of the descriptor isn't "false"
    void setCPURenderSupported(bool b) { _cpuRenderSupported = b; }
    bool isCPURenderSupported() const { return _cpuRenderSupported; }
    /// Whether its nodes can render on the CPU, as far as the descriptor tells (the Preferences): an instance may differ,
    /// and decides for the renders (EffectInstance::canRenderOnCPU()). A plug-in whose OpenGL is "needed" can't, even if
    /// it set the CPU to "true" itself: a descriptor read from the plug-in cache doesn't tell who set it.
    bool canRenderOnCPU() const;
};

struct Plugin_compare_version
{
    bool operator() (const Plugin* const lhs,
                     const Plugin* const rhs) const
    {
        // see also OFX::Host::Plugin::trumps()
        return ( ( lhs->getMajorVersion() < rhs->getMajorVersion() ) ||
                ( ( lhs->getMajorVersion() == rhs->getMajorVersion() ) &&
                  ( lhs->getMinorVersion() < rhs->getMinorVersion() ) ) );
    }
};

typedef std::set<Plugin*, Plugin_compare_version> PluginVersionsOrdered;
typedef std::map<std::string, PluginVersionsOrdered> PluginsMap;

struct IOPluginEvaluation
{
    std::string pluginID;
    double evaluation;

    IOPluginEvaluation()
        : pluginID()
        , evaluation(0)
    {
    }

    IOPluginEvaluation(const std::string& p,
                       double e)
        : pluginID(p)
        , evaluation(e)
    {}
};

struct IOPluginEvaluation_CompareLess
{
    bool operator() (const IOPluginEvaluation& lhs,
                     const IOPluginEvaluation& rhs) const
    {
        return lhs.evaluation < rhs.evaluation;
    }
};

struct FormatExtensionCompareCaseInsensitive
{
    bool operator() (const std::string& lhs, const std::string& rhs) const;
};

typedef std::set<IOPluginEvaluation, IOPluginEvaluation_CompareLess> IOPluginSetForFormat;
// For each extension format (lower case) a set of plug-in IDs sorted by increasing evaluation order.
// The best plug-in for a format is the set.rbegin()
typedef std::map<std::string, IOPluginSetForFormat, FormatExtensionCompareCaseInsensitive> IOPluginsMap;

NATRON_NAMESPACE_EXIT

#endif // PLUGIN_H
