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

#include "OfxEffectInstance.h"

#include <algorithm>
#include <locale>
#include <limits>
#include <cassert>
#include <map>
#include <optional>
#include <set>
#include <atomic>
#include <iostream>
#include <stdexcept>

#include <QDebug>
#include <QByteArray>
#include <QDateTime>
#include <QMutex>
#include <QReadWriteLock>
#include <QPointF>
#include <QThread>
#include <QTimer>

// ofxhPropertySuite.h:565:37: warning: 'this' pointer cannot be null in well-defined C++ code; comparison may be assumed to always evaluate to true [-Wtautological-undefined-compare]
// clang-format off
CLANG_DIAG_OFF(unknown-pragmas)
CLANG_DIAG_OFF(tautological-undefined-compare) // appeared in clang 3.5
#include <ofxhPluginCache.h>
#include <ofxhPluginAPICache.h>
#include <ofxhImageEffect.h>
#include <ofxhImageEffectAPI.h>
#include <ofxOpenGLRender.h>
#include <ofxhHost.h>
CLANG_DIAG_ON(tautological-undefined-compare)
CLANG_DIAG_ON(unknown-pragmas)
// clang-format on

#include <tuttle/ofxReadWrite.h>
#include <ofxInteract.h>
#include <ofxNatron.h>
#include <nuke/fnOfxExtensions.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/GPUContextPool.h"
#include "Engine/GPURender.h"
#include "Engine/Node.h"
#include "Engine/NodeSerialization.h"
#include "Engine/NodeMetadata.h"
#include "Engine/OfxClipInstance.h"
#include "Engine/OfxHost.h"
#include "Engine/OfxImageEffectInstance.h"
#include "Engine/OfxOverlayInteract.h"
#include "Engine/OfxParamInstance.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/ReadNode.h"
#include "Engine/RotoLayer.h"
#include "Engine/TimeLine.h"
#include "Engine/Transform.h"
#include "Engine/UndoCommand.h"
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"
#include "Engine/WriteNode.h"
#ifdef DEBUG
#include "Engine/TLSHolder.h"
#endif


NATRON_NAMESPACE_ENTER

using std::cout; using std::endl; using std::string;


namespace  {
// kOfxImageEffectPluginPropSingleInstance: "only one instance can exist at any one time". The
// instances of the single-instance plug-ins (Natron makes no render clones of them), see
// OfxEffectInstance::createOfxImageEffectInstance().
QMutex gSingleInstancesMutex;
std::map<const OFX::Host::ImageEffect::ImageEffectPlugin*, std::set<OfxEffectInstance*> > gSingleInstances;
int gAllowExtraSingleInstances = 0; // see OfxEffectInstance::AllowExtraSingleInstances (main thread)

/**
 * @class This class is helpful to set thread-storage data on the clips of an effect
 * When destroyed, it is removed from the clips, ensuring they are removed.
 * It is to be instantiated right before calling the action that will need the per thread-storage
 * This way even if exceptions are thrown, clip thread-storage will be purged.
 *
 * All the info set on clip thread-storage are "cached" data that might be needed by a call of the OpenFX API which would
 * otherwise require a recursive action call, which is forbidden by the specification.
 * The more you pass parameters, the safer you are that the plug-in will not attempt recursive action calls but the more expensive
 * it is.
 **/
class ClipsThreadStorageSetter
{
public:
    ClipsThreadStorageSetter(OfxImageEffectInstance* effect,
                             ViewIdx view,
                             unsigned mipmapLevel)
        : ClipsThreadStorageSetter() // constructed: the destructor pops what was pushed if a push throws
    {
        const std::map<std::string, OFX::Host::ImageEffect::ClipInstance*>& clips = effect->getClips();

        _set.reserve( clips.size() );
        for (std::map<std::string, OFX::Host::ImageEffect::ClipInstance*>::const_iterator it = clips.begin(); it != clips.end(); ++it) {
            OfxClipInstance* clip = dynamic_cast<OfxClipInstance*>(it->second);
            assert(clip);
            if (clip) {
                push( clip, clip->setClipTLS( view, mipmapLevel, ImagePlaneDesc::getNoneComponents() ) );
            }
        }
    }

    ClipsThreadStorageSetter(const ClipsThreadStorageSetter&) = delete;
    ClipsThreadStorageSetter& operator=(const ClipsThreadStorageSetter&) = delete;

    ~ClipsThreadStorageSetter()
    {
        // what the constructor pushed, from the storages it pushed it on: a lookup could find another storage, or
        // none (#2124)
        for (std::vector<SetClip>::reverse_iterator it = _set.rbegin(); it != _set.rend(); ++it) {
            it->first->invalidateClipTLS(it->second);
        }
    }

protected:
    ClipsThreadStorageSetter() {}

    void push(OfxClipInstance* clip,
              const OfxClipInstance::ClipDataTLSPtr& tls)
    {
        _set.push_back( std::make_pair(clip, tls) ); // no allocation: reserved
    }

    typedef std::pair<OfxClipInstance*, OfxClipInstance::ClipDataTLSPtr> SetClip;
    std::vector<SetClip> _set;
};

class RenderThreadStorageSetter
    : public ClipsThreadStorageSetter
{
public:

    RenderThreadStorageSetter(OfxImageEffectInstance* effect,
                              ViewIdx view,
                              unsigned int mipmapLevel,
                              const ImagePlaneDesc& currentPlane,
                              const EffectInstance::InputImagesMap& inputImages)
    {
        const std::map<std::string, OFX::Host::ImageEffect::ClipInstance*>& clips = effect->getClips();

        _set.reserve( clips.size() );
        for (std::map<std::string, OFX::Host::ImageEffect::ClipInstance*>::const_iterator it = clips.begin(); it != clips.end(); ++it) {
            OfxClipInstance* clip = dynamic_cast<OfxClipInstance*>(it->second);
            assert(clip);
            if (clip) {
                if ( clip->isOutput() ) {
                    push( clip, clip->setClipTLS(view, mipmapLevel, currentPlane) );
                } else {
                    int inputNb = clip->getInputNb();
                    EffectInstance::InputImagesMap::const_iterator foundClip = inputImages.find(inputNb);

                    if ( ( foundClip != inputImages.end() ) && !foundClip->second.empty() ) {
                        const ImagePtr& img = foundClip->second.front();
                        assert(img);
                        push( clip, clip->setClipTLS( view, mipmapLevel, img->getComponents() ) );
                    } else {
                        push( clip, clip->setClipTLS( view, mipmapLevel, ImagePlaneDesc::getNoneComponents() ) );
                    }
                }
            }
        }
    }
};
} // anon namespace

struct OfxEffectInstancePrivate
{
    std::unique_ptr<OfxImageEffectInstance> effect;
    std::string natronPluginID; //< small cache to avoid calls to generateImageEffectClassName
    std::unique_ptr<OfxOverlayInteract> overlayInteract; // ptr to the overlay interact if any
    KnobIntWPtr selectionRectangleStateKnob;
    KnobStringWPtr undoRedoTextKnob;
    KnobBoolWPtr undoRedoStateKnob;
    // preferencesLock guards the clip preferences (components, depth, PAR of the clips) and the effect
    // preferences (frame rate, fielding, premult, continuous, frame varying) set by onMetadataRefreshed().
    // Actions read them with the lock held for reading, on any thread; onMetadataRefreshed() writes them on the
    // main thread. Lock order: preferencesLock before the Python GIL; before the OpenGL context of the effect's own
    // OpenGL render (taken in EffectInstance::renderRoI(), and taken again at once by its actions, the lock being
    // recursive); after it upstream of an OpenGL action, where the actions only try it (ActionPreferencesLocker,
    // #2701). A render action holds it for reading and may need the GIL (a Python expression); the main thread may hold
    // the GIL when it refreshes the metadata (a param.set() in a script): onMetadataRefreshed() releases the GIL before
    // it locks for writing (#1862),
    // see CP.21 (https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rconc-lock) and CP.22
    // (https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rconc-unknown).
    mutable QRecursiveReadWriteLock preferencesLock;
    mutable QReadWriteLock renderSafetyLock;
    mutable RenderSafetyEnum renderSafety;
    mutable bool wasRenderSafetySet;
    ContextEnum context;
    struct ClipsInfo
    {
        ClipsInfo()
            : optional(false)
            , mask(false)
            , rotoBrush(false)
            , clip(NULL)
            , label()
            , hint()
            , visible(true)
        {
        }

        bool optional;
        bool mask;
        bool rotoBrush;
        OfxClipInstance* clip;
        std::string label;
        std::string hint;
        bool visible;
    };

    std::vector<ClipsInfo> clipsInfos;
    OfxClipInstance* outputClip;
    int nbSourceClips;
    mutable QMutex supportsConcurrentGLRendersMutex;
    bool supportsConcurrentGLRenders;
    // the OpenGL contexts the instance is attached to (created on its first OpenGL render), protected by
    // supportsConcurrentGLRendersMutex; destroyed before the instance (which it sends Detached to)
    std::unique_ptr<OFX::Host::OpenGL::Attachment> glAttachment;
    bool isOutput; //if the OfxNode can output a file somehow
    bool penDown; // true when the overlay trapped a penDow action
    // atomic: a single-instance plug-in's instance is suspended and resumed on the main thread while
    // other threads may read them (see OfxEffectInstance::suspendSingleInstance())
    std::atomic<bool> created; // true after the call to createInstance
    std::atomic<bool> initialized; //true when the image effect instance has been created and populated

    /*
       Some OpenFX do not handle render scale properly when it comes to overlay interacts.
       We try to keep a blacklist of these and call overlay actions with render scale = 1  in that
       case
     */
    bool overlaysCanHandleRenderScale;
    bool supportsMultipleClipPARs;
    bool supportsMultipleClipDepths;
    bool doesTemporalAccess;
    bool multiplanar;
    bool outputFormatFromPlugin; // true if the last getClipPreferences action set the output format (main thread only)
    // the single-instance plug-in of which this is an instance, or NULL (see gSingleInstances)
    const OFX::Host::ImageEffect::ImageEffectPlugin* singleInstancePlugin;
    OfxEffectInstance* publicInterface; // for gSingleInstances
    // While the node of an instance of a single-instance plug-in is deactivated (deleted, kept for
    // undo), its plug-in instance is destroyed (see OfxEffectInstance::suspendSingleInstance()):
    // the plug-in, or NULL if the instance is not suspended (main thread only).
    const OFX::Host::ImageEffect::ImageEffectPlugin* suspendedSingleInstancePlugin;
    bool singleInstanceSuspendPending; // a suspension is retried later, see suspendSingleInstance() (main thread only)
    // true between kOfxActionBeginInstanceEdit and kOfxActionEndInstanceEdit (main thread only; always
    // false on render clones, which get neither action)
    bool instanceEditOpen;
    // the kOfxPropIsInteractive of the main instance, written on the main thread and read by the render
    // threads to update the render clones (see refreshRenderCloneState())
    std::atomic<int> isInteractive;

    // The kOfxActionBeginInstanceChanged/kOfxActionEndInstanceChanged brackets in progress on the main thread, innermost
    // last (see InstanceChangedBracket_RAII).
    struct InstanceChangedBracket
    {
        std::string reason;
        // A group of value changes of the effect (beginKnobsValuesChanged()/endKnobsValuesChanged()): its
        // kOfxActionInstanceChanged actions with this reason share one bracket. Otherwise, a
        // kOfxActionInstanceChanged action in progress.
        bool isGroup;
        // Group: kOfxActionBeginInstanceChanged was sent. It is sent before the first kOfxActionInstanceChanged of
        // the group, so a group without instance changes has no bracket.
        bool begun;
        // Group: the view and mipmap level of the clips thread storage of its kOfxActionBeginInstanceChanged, set again
        // for its kOfxActionEndInstanceChanged
        ViewIdx view;
        unsigned mipmapLevel;
    };
    std::vector<InstanceChangedBracket> instanceChangedBrackets;

    OfxEffectInstancePrivate()
        : effect()
        , natronPluginID()
        , overlayInteract()
        , selectionRectangleStateKnob()
        , undoRedoTextKnob()
        , undoRedoStateKnob()
        , preferencesLock()
        , renderSafetyLock()
        , renderSafety(eRenderSafetyUnsafe)
        , wasRenderSafetySet(false)
        , context(eContextNone)
        , clipsInfos()
        , outputClip(0)
        , nbSourceClips(0)
        , supportsConcurrentGLRendersMutex()
        , supportsConcurrentGLRenders(false)
        , glAttachment()
        , isOutput(false)
        , penDown(false)
        , created(false)
        , initialized(false)
        , overlaysCanHandleRenderScale(true)
        , supportsMultipleClipPARs(false)
        , supportsMultipleClipDepths(false)
        , doesTemporalAccess(false)
        , multiplanar(false)
        , outputFormatFromPlugin(false)
        , singleInstancePlugin(NULL)
        , publicInterface(NULL)
        , suspendedSingleInstancePlugin(NULL)
        , singleInstanceSuspendPending(false)
        , instanceEditOpen(false)
        , isInteractive(0)
        , instanceChangedBrackets()
    {
    }

    void registerSingleInstance(const OFX::Host::ImageEffect::ImageEffectPlugin* plugin,
                                OfxEffectInstance* instance)
    {
        QMutexLocker l(&gSingleInstancesMutex);
        gSingleInstances[plugin].insert(instance);
        singleInstancePlugin = plugin;
        publicInterface = instance;
    }

    void releaseSingleInstance()
    {
        if (singleInstancePlugin) {
            QMutexLocker l(&gSingleInstancesMutex);
            std::map<const OFX::Host::ImageEffect::ImageEffectPlugin*, std::set<OfxEffectInstance*> >::iterator found = gSingleInstances.find(singleInstancePlugin);
            if ( found != gSingleInstances.end() ) {
                found->second.erase(publicInterface);
                if ( found->second.empty() ) {
                    gSingleInstances.erase(found);
                }
            }
            singleInstancePlugin = NULL;
        }
    }

    OfxEffectInstancePrivate(const OfxEffectInstancePrivate& other)
        : effect()
        , natronPluginID(other.natronPluginID)
        , overlayInteract()
        , preferencesLock()
        , renderSafetyLock()
        , renderSafety(other.renderSafety)
        , wasRenderSafetySet(other.wasRenderSafetySet)
        , context(other.context)
        , clipsInfos(other.clipsInfos)
        , outputClip(other.outputClip)
        , nbSourceClips(other.nbSourceClips)
        , supportsConcurrentGLRendersMutex()
        , supportsConcurrentGLRenders(other.supportsConcurrentGLRenders)
        , glAttachment()
        , isOutput(other.isOutput)
        , penDown(other.penDown)
        , created( other.created.load() )
        , initialized( other.initialized.load() )
        , overlaysCanHandleRenderScale(other.overlaysCanHandleRenderScale)
        , supportsMultipleClipPARs(other.supportsMultipleClipPARs)
        , supportsMultipleClipDepths(other.supportsMultipleClipDepths)
        , doesTemporalAccess(other.doesTemporalAccess)
        , multiplanar(other.multiplanar)
        , outputFormatFromPlugin(other.outputFormatFromPlugin)
        , singleInstancePlugin(NULL) // render clones are not made for single-instance plug-ins
        , publicInterface(NULL)
        , suspendedSingleInstancePlugin(NULL)
        , singleInstanceSuspendPending(false)
        , instanceEditOpen(false)
        , isInteractive(0)
        , instanceChangedBrackets()
    {
    }
};

/**
 * @brief Brackets a kOfxActionInstanceChanged action of the effect with kOfxActionBeginInstanceChanged and
 * kOfxActionEndInstanceChanged, with the same reason ("All change actions are bracketed by a pair of
 * kOfxActionBeginInstanceChanged and kOfxActionEndInstanceChanged actions", ofxCore.h). Inside a group of value
 * changes with the same reason (OfxEffectInstance::beginKnobsValuesChanged()), the actions of the group share the
 * bracket of the group. The actions triggered by an action, e.g. the kOfxActionInstanceChanged of a parameter that the
 * plug-in sets in kOfxActionInstanceChanged, get their own bracket, nested in the one of the action.
 **/
class InstanceChangedBracket_RAII
{
    OfxEffectInstance* _effect;
    std::string _reason;
    bool _onMainThread;
    bool _sendEnd;

public:
    // view, mipmapLevel: of the clips thread storage of the action (ClipsThreadStorageSetter)
    InstanceChangedBracket_RAII(OfxEffectInstance* effect,
                                const std::string& reason,
                                ViewIdx view,
                                unsigned mipmapLevel)
        : _effect(effect)
        , _reason(reason)
        , _onMainThread( QThread::currentThread() == qApp->thread() )
        , _sendEnd(false)
    {
        // the brackets in progress are main-thread state: on another thread, each action has its own bracket
        std::vector<OfxEffectInstancePrivate::InstanceChangedBracket>* brackets = _onMainThread ? &_effect->_imp->instanceChangedBrackets : NULL;
        OfxEffectInstancePrivate::InstanceChangedBracket action = { reason, false, true, view, mipmapLevel };

        if ( brackets && !brackets->empty() && brackets->back().isGroup && (brackets->back().reason == reason) ) {
            if (!brackets->back().begun) {
                brackets->back().begun = true;
                brackets->back().view = view;
                brackets->back().mipmapLevel = mipmapLevel;
                ignore_result( _effect->effectInstance()->beginInstanceChangedAction(reason) );
            }
            action.begun = false;
        } else {
            ignore_result( _effect->effectInstance()->beginInstanceChangedAction(reason) );
            _sendEnd = true;
        }
        if (brackets) {
            brackets->push_back(action);
        }
    }

    ~InstanceChangedBracket_RAII()
    {
        if (_onMainThread) {
            std::vector<OfxEffectInstancePrivate::InstanceChangedBracket>& brackets = _effect->_imp->instanceChangedBrackets;
            assert( !brackets.empty() && !brackets.back().isGroup );
            if ( !brackets.empty() ) {
                brackets.pop_back();
            }
        }
        if (_sendEnd) {
            ignore_result( _effect->effectInstance()->endInstanceChangedAction(_reason) );
        }
    }
};

OfxEffectInstance::OfxEffectInstance(NodePtr node)
    : AbstractOfxEffectInstance(node)
    , _imp( new OfxEffectInstancePrivate() )
{
}

OfxEffectInstance::OfxEffectInstance(const OfxEffectInstance& other)
    : AbstractOfxEffectInstance(other)
    , _imp( new OfxEffectInstancePrivate(*other._imp) )
{
}

OfxImageEffectInstance*
OfxEffectInstance::effectInstance()
{
    return _imp->effect.get();
}

const OfxImageEffectInstance*
OfxEffectInstance::effectInstance() const
{
    return _imp->effect.get();
}

bool
OfxEffectInstance::isCreated() const
{
    return _imp->created;
}

bool
OfxEffectInstance::isInitialized() const
{
    return _imp->initialized;
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

// The node of another live instance of the single-instance plug-in: an active node, or a deleted one
// whose plug-in instance is not destroyed yet because it is still rendering (see
// OfxEffectInstance::suspendSingleInstance()). The other deleted nodes hold no plug-in instance.
NodePtr
findOtherActiveSingleInstance(const OFX::Host::ImageEffect::ImageEffectPlugin* plugin,
                              const OfxEffectInstance* self)
{
    QMutexLocker l(&gSingleInstancesMutex);
    std::map<const OFX::Host::ImageEffect::ImageEffectPlugin*, std::set<OfxEffectInstance*> >::const_iterator found = gSingleInstances.find(plugin);

    if ( found == gSingleInstances.end() ) {
        return NodePtr();
    }
    // an active node first: the refusal then says "is already one", not "try again in a moment"
    NodePtr pending;
    for (std::set<OfxEffectInstance*>::const_iterator it = found->second.begin(); it != found->second.end(); ++it) {
        if (*it == self) {
            continue;
        }
        NodePtr n = (*it)->getNode();
        if (!n) {
            continue;
        }
        if ( n->isActivated() ) {
            return n;
        }
        if ( !pending && (*it)->isSingleInstanceSuspendPending() ) {
            pending = n;
        }
    }

    return pending;
}

void
warnExtraSingleInstance(const OFX::Host::ImageEffect::ImageEffectPlugin* plugin,
                        const NodePtr& node,
                        const NodePtr& otherNode)
{
    const QString label = QString::fromUtf8( AbstractOfxEffectInstance::makePluginLabel( plugin->getIdentifier(), plugin->getDescriptor() ).c_str() );
    const QString other = QString::fromUtf8( otherNode->getFullyQualifiedName().c_str() );

    appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( node->getScriptName_mt_safe().c_str() ), QDateTime::currentDateTime(),
                                     OfxEffectInstance::tr("Warning: %1 allows only one instance at a time, but %2 is already one. "
                                                           "The plug-in may not work with several instances: keep only one.")
                                     .arg(label).arg(other) );
}

// records on the plug-in whether its kOfxActionCreateInstance said that it is not licensed, for the missing-plug-ins
// reason (#2290)
void
setUnlicensed(const Node& node,
              OfxStatus stat)
{
    const Plugin* plugin = node.getPlugin();
    if (!plugin) {
        return;
    }
    // (Node::getPlugin() is const: the application's plug-in list gives the same plug-in)
    Plugin* binary = 0;
    try {
        binary = appPTR->getPluginBinary(plugin->getPluginID(), plugin->getMajorVersion(), plugin->getMinorVersion(), false,
                                         false /*offeredFirst*/);
    } catch (const std::exception&) {
        binary = 0;
    }
    if (binary) {
        binary->setUnlicensed(stat == kOfxStatUnlicensed);
    }
}

// The changes of the control points of the parametric params of an effect while an action of its plug-in runs, which
// may set a curve sampled from an image, one control point per pixel: each param has one change, reported by end(),
// with its curves refreshed once (KnobI::beginCurvesChanges()), instead of one per control point, each of which
// would call the instance changed action for the param and refresh its listeners (#2465). The plug-in still reads the
// control points that it set.
class ParametricChanges_RAII
{
    std::vector<KnobParametricPtr> _knobs;

public:
    // knobs: the parametric knobs of the effect (KnobHolder::getParametricKnobs())
    explicit ParametricChanges_RAII(const std::vector<KnobParametricPtr>& knobs)
    {
        for (const KnobParametricPtr& parametric : knobs) {
            parametric->beginCurvesChanges();
            _knobs.push_back(parametric);
        }
    }

    // Ends the brackets: reports the changes, which calls the instance changed action of the plug-in and the
    // listeners. Called after the action; a bracket that an exception leaves open is ended by the next call or the
    // destructor.
    void end()
    {
        while ( !_knobs.empty() ) {
            KnobParametricPtr knob = _knobs.back();
            _knobs.pop_back();
            ignore_result( knob->endCurvesChanges() );
        }
    }

    // only when an exception left the action: the destructor must not throw (C.36, C.37)
    ~ParametricChanges_RAII()
    {
        try {
            end();
        } catch (const std::exception& e) {
            qDebug() << "ParametricChanges_RAII: exception at the end of the brackets:" << e.what();
        } catch (...) {
            qDebug() << "ParametricChanges_RAII: exception at the end of the brackets";
        }
    }

    ParametricChanges_RAII(const ParametricChanges_RAII&) = delete;
    ParametricChanges_RAII& operator=(const ParametricChanges_RAII&) = delete;
};

// The clip preferences read during an action, while it exists (EffectInstance::lockForReadInAction()): only tried in
// an OpenGL render action or upstream of one, where the thread holds an OpenGL context. A writer waiting for the lock
// (onMetadataRefreshed(), on the main thread) blocks the new readers, and it waits for a render that may wait for that
// context (#2701). In the effect's own OpenGL action the try always succeeds: renderRoI() took the lock before the
// context, and the lock is recursive.
class SCOPED_CAPABILITY ActionPreferencesLocker
{
public:
    explicit ActionPreferencesLocker(QRecursiveReadWriteLock* lock) ACQUIRE_SHARED(lock)
        : _lock(lock)
    {
        EffectInstance::lockForReadInAction(lock);
    }

    ~ActionPreferencesLocker() RELEASE()
    {
        _lock->unlock();
    }

    ActionPreferencesLocker(const ActionPreferencesLocker&) = delete;
    ActionPreferencesLocker& operator=(const ActionPreferencesLocker&) = delete;

private:
    QRecursiveReadWriteLock* const _lock;
};

NATRON_NAMESPACE_ANONYMOUS_EXIT

void
OfxEffectInstance::createOfxImageEffectInstance(OFX::Host::ImageEffect::ImageEffectPlugin* plugin,
                                                OFX::Host::ImageEffect::Descriptor* desc,
                                                ContextEnum context,
                                                const NodeSerialization* serialization,
                                                const CreateNodeArgs& args)
{
    /*Replicate of the code in OFX::Host::ImageEffect::ImageEffectPlugin::createInstance.
       We need to pass more parameters to the constructor . That means we cannot
       create it in the virtual function newInstance. Thus we create it before
       instantiating the OfxImageEffect. The problem is that calling OFX::Host::ImageEffect::ImageEffectPlugin::createInstance
       creates the OfxImageEffect and calls populate(). populate() will actually create all OfxClipInstance and OfxParamInstance.
       All these subclasses need a valid pointer to an this. Hence we need to set the pointer to this in
       OfxImageEffect BEFORE calling populate().
     */

    ///Only called from the main thread.
    assert( QThread::currentThread() == qApp->thread() );
    assert(plugin && desc && context != eContextNone);


    _imp->context = context;

    if (context == eContextWriter) {
        _imp->isOutput = true;
    }
    if (context == eContextReader) {
        // Readers don't support render scale otherwise each mipmap level would require a file decoding.
        // Writers are probed as the other effects are: a render to disk at a render scale (App.render(), NatronRenderer
        // --render-scale) writes scaled images with a writer that supports it, and fails with one that doesn't. Every
        // other render calls the actions of a writer at scale 1 (EffectInstance::supportsRenderScaleMaybe())
        setSupportsRenderScaleMaybe(eSupportsNo);
    }

    // A temporary node out of the project (e.g. to show the plug-in's documentation) is neither checked nor counted.
    if ( plugin->getDescriptor().isSingleInstance() && !args.getProperty<bool>(kCreateNodeArgsPropOutOfProject) ) {
        NodePtr activeNode = findOtherActiveSingleInstance(plugin, this);
        if (activeNode) {
            if (gAllowExtraSingleInstances > 0) {
                // Moving nodes into or out of a group creates them before it deletes the originals:
                // a second instance for a moment, which the user didn't make, so no warning.
            } else if ( getApp()->getProject()->isLoadingProject() ) {
                // An old project may already have several: keep them, and say so.
                warnExtraSingleInstance(plugin, getNode(), activeNode);
            } else {
                // Refuse it: the node is not created, and the error is reported.
                const QString label = QString::fromUtf8( AbstractOfxEffectInstance::makePluginLabel( plugin->getIdentifier(), plugin->getDescriptor() ).c_str() );
                const QString other = QString::fromUtf8( activeNode->getFullyQualifiedName().c_str() );
                if ( !activeNode->isActivated() ) {
                    // its suspension is pending (see suspendSingleInstance())
                    throw std::runtime_error( tr("%1 allows only one instance at a time, and %2 is still being deleted: try again in a moment.")
                                              .arg(label).arg(other).toStdString() );
                }
                throw std::runtime_error( tr("%1 allows only one instance at a time, and %2 is already one.")
                                          .arg(label).arg(other).toStdString() );
            }
        }
        _imp->registerSingleInstance(plugin, this);
    }

    try {
        _imp->effect.reset( new OfxImageEffectInstance(plugin, *desc, mapContextToString(context), false) );
        assert(_imp->effect);

        OfxEffectInstancePtr thisShared = std::dynamic_pointer_cast<OfxEffectInstance>( shared_from_this() );
        _imp->effect->setOfxEffectInstance(thisShared);

        _imp->natronPluginID = plugin->getIdentifier();

        OfxEffectInstance::MappedInputV clips = inputClipsCopyWithoutOutput();
        _imp->nbSourceClips = (int)clips.size();

        _imp->clipsInfos.resize( clips.size() );
        for (unsigned i = 0; i < clips.size(); ++i) {
            OfxEffectInstancePrivate::ClipsInfo info;
            info.rotoBrush = clips[i]->getName() == CLIP_OFX_ROTO && getNode()->isRotoNode();
            info.optional = clips[i]->isOptional() || info.rotoBrush;
            info.mask = clips[i]->isMask();
            info.clip = NULL;
            // label, hint, visible are set below
            _imp->clipsInfos[i] = info;
        }

        getNode()->refreshAcceptedBitDepths();
        _imp->supportsMultipleClipPARs = _imp->effect->supportsMultipleClipPARs();
        _imp->supportsMultipleClipDepths = _imp->effect->supportsMultipleClipDepths();
        _imp->doesTemporalAccess = _imp->effect->temporalAccess();
        _imp->multiplanar = _imp->effect->isMultiPlanar();

        // Not a KnobChanges_RAII: the block ends after the catch blocks below, and on an exception the instance is
        // discarded without it ending, which would evaluate the changes of an effect whose plug-in instance is gone.
        beginChanges();
        OfxStatus stat;
        {
            SET_CAN_SET_VALUE(true);

            ///Create clips & parameters
            stat = _imp->effect->populate();


            for (unsigned i = 0; i < clips.size(); ++i) {
                _imp->clipsInfos[i].clip = dynamic_cast<OfxClipInstance*>( _imp->effect->getClip( clips[i]->getName() ) );
                _imp->clipsInfos[i].label = _imp->clipsInfos[i].clip->getLabel();
                _imp->clipsInfos[i].hint = _imp->clipsInfos[i].clip->getHint();
                _imp->clipsInfos[i].visible = !_imp->clipsInfos[i].clip->isSecret();
                assert(_imp->clipsInfos[i].clip);
            }

            _imp->outputClip = dynamic_cast<OfxClipInstance*>( _imp->effect->getClip(kOfxImageEffectOutputClipName) );
            assert(_imp->outputClip);

            _imp->effect->addParamsToTheirParents();

            int nPages = _imp->effect->getDescriptor().getProps().getDimension(kOfxPluginPropParamPageOrder);
            std::list<std::string> pagesOrder;
            for (int i = 0; i < nPages; ++i) {
                const std::string& pageName = _imp->effect->getDescriptor().getProps().getStringProperty(kOfxPluginPropParamPageOrder, i);
                pagesOrder.push_back(pageName);
            }
            if ( !pagesOrder.empty() ) {
                getNode()->setPagesOrder(pagesOrder);
            }

            if (stat != kOfxStatOK) {
                throw std::runtime_error("Error while populating the Ofx image effect");
            }
            assert( _imp->effect->getPlugin() );
            assert( _imp->effect->getPlugin()->getPluginHandle() );
            assert( _imp->effect->getPlugin()->getPluginHandle()->getOfxPlugin() );
            assert(_imp->effect->getPlugin()->getPluginHandle()->getOfxPlugin()->mainEntry);

            getNode()->createRotoContextConditionnally();

            getNode()->initializeInputs();
            getNode()->initializeKnobs(serialization != 0);

            {

                // Extension 7 of ofxNatron.h: the plug-in declares an Int parameter named
                // kNatronOfxParamSelectionRectangleState. Natron used to look up the name of the
                // kNatronOfxImageEffectSelectionRectangle property instead, so also accept a
                // parameter with that name, in case a plug-in was written against that behaviour.
                KnobIntPtr selKnob = std::dynamic_pointer_cast<KnobInt>( getKnobByName(kNatronOfxParamSelectionRectangleState) );
                if (!selKnob) {
                    selKnob = std::dynamic_pointer_cast<KnobInt>( getKnobByName(kNatronOfxImageEffectSelectionRectangle) );
                }
                if (selKnob) {
                    // The state changes on every mouse move during a drag and doesn't affect the
                    // image: it must not trigger renders, be saved in the project, or be shown.
                    // Extension 7 doesn't say so (extension 11 does for the undo/redo parameters),
                    // so enforce it here, whatever the plug-in declared.
                    if ( selKnob->getEvaluateOnChange() || selKnob->getIsPersistent() || !selKnob->getIsSecret() ) {
                        qDebug() << "Warning:" << getNode()->getScriptName_mt_safe().c_str()
                                 << ": the selection rectangle state parameter should have"
                                 << "kOfxParamPropEvaluateOnChange=0, kOfxParamPropPersistant=0 and kOfxParamPropSecret=1";
                    }
                    selKnob->setEvaluateOnChange(false);
                    selKnob->setIsPersistent(false);
                    selKnob->setSecret(true);
                    _imp->selectionRectangleStateKnob = selKnob;
                }
            }
            {
                KnobIPtr foundTextKnob = getKnobByName(kNatronOfxParamUndoRedoText);
                if (foundTextKnob) {
                    KnobStringPtr isStringKnob = std::dynamic_pointer_cast<KnobString>(foundTextKnob);
                    _imp->undoRedoTextKnob = isStringKnob;
                }
            }
            {
                KnobIPtr foundUndoRedoKnob = getKnobByName(kNatronOfxParamUndoRedoState);
                if (foundUndoRedoKnob) {
                    KnobBoolPtr isBool = std::dynamic_pointer_cast<KnobBool>(foundUndoRedoKnob);
                    _imp->undoRedoStateKnob = isBool;
                }
            }
            ///before calling the createInstanceAction, load values
            if ( serialization && !serialization->isNull() ) {
                getNode()->loadKnobs(*serialization);
            }

            getNode()->setValuesFromSerialization(args);

            ///Set default metadata since the OpenFX plug-in may fetch images in its constructor
            setDefaultMetadata();

            // A node of a project that loads has its saved values and its saved age (Node::loadKnobs()): a value that
            // the plug-in changes in the action is not the saved one, and the knob changed handlers don't run while
            // the project loads (KnobHolder::endChanges()). Recorded, the changes give the node a new age and mark the
            // project modified, as those made once the inputs are restored (#2705). Within a recording (a node
            // created while the inputs are restored), that recording gets them, and gives the ages and the list
            // (recordings nest without forwarding).
            const ProjectPtr project = getApp()->getProject();
            const bool loadingSaved = serialization && !serialization->isNull() && project->isLoadingProject();
            KnobHolder::ValueChanges* const outer = KnobHolder::ValueChangesRecorder::current();
            KnobHolder::ValueChanges changesInAction;
            {
                ///Take the preferences lock so that it cannot be modified throughout the action.
                QReadLocker preferencesLocker(&_imp->preferencesLock);
                KnobHolder::ValueChangesRecorder recorder(loadingSaved ? &changesInAction : outer);
                stat = _imp->effect->createInstanceAction();
            }
            if ( loadingSaved && ( (stat == kOfxStatOK) || (stat == kOfxStatReplyDefault) ) ) {
                if (outer) {
                    outer->merge(changesInAction);
                } else {
                    project->notifyValuesChangedByCreateInstance(changesInAction);
                }
            }
            setUnlicensed(*getNode(), stat);
            _imp->created = true;
            // WriteOIIO sets the visibility of its Views parameter from the format in its constructor:
            // hide it if the file name has a view pattern.
            if ( isWriter() ) {
                getNode()->refreshViewsSelectorVisibility();
            }
        } // SET_CAN_SET_VALUE(true);


        if ( (stat != kOfxStatOK) && (stat != kOfxStatReplyDefault) ) {
            QString message;
            int type;
            NodePtr messageContainer = getNode();
            NodePtr ioContainer = messageContainer->getIOContainer();
            if (ioContainer) {
                messageContainer = ioContainer;
            }
            messageContainer->getPersistentMessage(&message, &type);
            if ( message.isEmpty() && (stat == kOfxStatUnlicensed) ) {
                throw std::runtime_error( unlicensedMessage().toStdString() );
            } else if ( message.isEmpty() ) {
                throw std::runtime_error("Could not create effect instance for plugin");
            } else {
                throw std::runtime_error(message.toStdString());
            }
        }

        OfxPointD scaleOne;
        scaleOne.x = 1.;
        scaleOne.y = 1.;
        // Try to set renderscale support at plugin creation.
        // This is not always possible (e.g. if a param has a wrong value).
        if (supportsRenderScaleMaybe() == eSupportsMaybe) {
            // does the effect support renderscale?
            // The effect is not initialized yet, so getFrameRange() returns the default range:
            // the union of the connected inputs' ranges, or these sentinels for an effect with
            // no connected input, which then probes at the current frame.
            double first = std::numeric_limits<int>::min(), last = std::numeric_limits<int>::max();
            getFrameRange(&first, &last);
            if ( (first == std::numeric_limits<int>::min()) || (last == std::numeric_limits<int>::max()) ) {
                first = last = getApp()->getTimeLine()->currentFrame();
            }
            ClipsThreadStorageSetter clipSetter(effectInstance(),
                                                ViewIdx(0),
                                                0);
            double time = first;
            OfxRectD rod;
            OfxStatus rodstat = _imp->effect->getRegionOfDefinitionAction(time, scaleOne, 0, rod);
            if ( (rodstat == kOfxStatOK) || (rodstat == kOfxStatReplyDefault) ) {
                OfxPointD scale;
                scale.x = 0.5;
                scale.y = 0.5;
                rodstat = _imp->effect->getRegionOfDefinitionAction(time, scale, 0, rod);
                if ( (rodstat == kOfxStatOK) || (rodstat == kOfxStatReplyDefault) ) {
                    setSupportsRenderScaleMaybe(eSupportsYes);
                } else {
                    setSupportsRenderScaleMaybe(eSupportsNo);
                }
            }
        }


        if ( isReader() && serialization && !serialization->isNull() ) {
            getNode()->refreshCreatedViews(true /*silent*/);
        }
    } catch (const std::exception & e) {
        qDebug() << "Error: Caught exception while creating OfxImageEffectInstance" << ": " << e.what();
        _imp->effect.reset();
        _imp->releaseSingleInstance();
        throw;
    } catch (...) {
        qDebug() << "Error: Caught exception while creating OfxImageEffectInstance";
        _imp->effect.reset();
        _imp->releaseSingleInstance();
        throw;
    }

    _imp->initialized = true;

    endChanges();
} // createOfxImageEffectInstance

OfxEffectInstance::~OfxEffectInstance()
{
    // The render clones (createRenderClone()) share the parameter and clip instances of this instance,
    // which _imp->effect owns: destroy them first. Otherwise ~EffectInstance() destroys them, after
    // this object and its parameters are gone, and their destroyInteracts() reads freed parameters (#1801).
    // (detached now, also the ones whose detach was deferred: without the GIL, which a render thread detaching them may
    // need while it holds GPUContextPool's lock)
    {
        PythonGILUnlocker gilUnlocker;
        clearRenderInstances(false);
    }

    // "kOfxActionEndInstanceEdit ... \post no user interface is open on the instance": the last editor
    // is closed before the instance is destroyed (e.g. when the project is closed with the panel open).
    // Normally the node was deactivated before (Node::deactivate() sends End), so this is a safety net.
    if (_imp->instanceEditOpen) {
        if ( qApp && ( QThread::currentThread() == qApp->thread() ) ) {
            endEditKnobs();
        } else {
            std::cerr << getScriptName_mt_safe() << ": kOfxActionEndInstanceEdit not sent: the instance is destroyed outside the main thread" << std::endl;
        }
    }

    destroyInteracts();
    // kOfxActionOpenGLContextDetached on its contexts, before the instance is destroyed
    {
        PythonGILUnlocker gilUnlocker;
        MainThreadOpenGLGuard mainThreadContext;
        _imp->glAttachment.reset();
    }
    if (_imp->effect) {
        // (nothing is sent if the instance is suspended, see suspendSingleInstance())
        _imp->effect->destroyInstanceAction();
    }
    _imp->releaseSingleInstance();
}

void
OfxEffectInstance::destroyInteracts()
{
    // The interacts must be destroyed before their effect (ofxInteracts.rst). The parameter
    // interacts are held by their knob, which outlives this object (the knobs belong to the
    // KnobHolder base, or to the Read/Write node of an embedded reader/writer), and maybe by the
    // GUI: destroy them now. Every parameter of this instance, whatever the holder of its knob; but
    // only the interacts of this instance: render clones share the knobs of the main instance, which
    // owns their interacts.
    if (_imp->effect) {
        const std::list<OFX::Host::Param::Instance*> & params = _imp->effect->getParamList();
        for (std::list<OFX::Host::Param::Instance*>::const_iterator it = params.begin(); it != params.end(); ++it) {
            OfxParamToKnob* paramToKnob = dynamic_cast<OfxParamToKnob*>(*it);
            KnobIPtr knob = paramToKnob ? paramToKnob->getKnob() : KnobIPtr();
            OfxParamOverlayInteractPtr interact = knob ? knob->getCustomInteract() : OfxParamOverlayInteractPtr();
            if ( interact && ( interact->getEffectInstance() == _imp->effect.get() ) ) {
                interact->destroyInstanceAction();
                knob->setCustomInteract( OfxParamOverlayInteractPtr() );
            }
        }
    }
    _imp->overlayInteract.reset();
    // tryInitializeOverlayInteracts() adds them again with a new overlay interact
    clearOverlaySlaveParams();
}

bool
OfxEffectInstance::isSingleInstanceSuspended() const
{
    return _imp->suspendedSingleInstancePlugin != NULL;
}

void
OfxEffectInstance::suspendSingleInstance()
{
    // kOfxImageEffectPluginPropSingleInstance: "only one instance can exist at any one time". A
    // deleted node is only deactivated, and kept for undo: destroy its plug-in instance, so that a
    // new node of the plug-in can be created, and create it again if the node is activated again
    // (resumeSingleInstance(), when the deletion is undone). The host side of the instance (its
    // parameters with their values, clips and properties) is kept, so the knobs, links and undo
    // history of the node stay valid; the plug-in sees a new instance, created with these values,
    // as when a project is loaded.
    assert( QThread::currentThread() == qApp->thread() );
    _imp->singleInstanceSuspendPending = false;
    if ( !_imp->singleInstancePlugin || !_imp->effect || !_imp->created ) {
        // not a single-instance plug-in, out of the project, already suspended, or not created
        return;
    }
    NodePtr node = getNode();
    if ( !node || node->isActivated() ) {
        // activated again before a pending suspension
        return;
    }
    // Not while the node renders (Node::deactivate() aborted its renders, but doesn't wait for them),
    // so that a render isn't cut between two of its actions, nor while the plug-in deletes its own node
    // in one of its actions. Then, "suspending" keeps any new action of another thread out of the plug-in
    // (OfxImageEffectInstance::mainEntry() counts these actions before it reads the state), and the
    // actions still in it are counted: not all the threads that call the plug-in take the node's
    // rendering counter (the preview's region of definition and the tracker don't). If one is still in
    // the plug-in, the state goes back to "none" until the next attempt: a render that started in the
    // meantime runs normally (one of its actions may fail if it starts during the attempt; harmless, the
    // renders of a deleted node are aborted anyway).
    bool busy = node->isNodeRendering() || _imp->effect->isInMainThreadAction();
    if (!busy) {
        _imp->effect->setSuspendState(OfxImageEffectInstance::eSuspendStateSuspending);
        if ( _imp->effect->hasActionsInFlightOnOtherThreads() ) {
            _imp->effect->setSuspendState(OfxImageEffectInstance::eSuspendStateNone);
            busy = true;
        }
    }
    if (busy) {
        // Retry. Meanwhile, the instance still counts as live (findOtherActiveSingleInstance()), so no new
        // node of the plug-in is created. The retry needs the event loop (a QTimer on the main thread).
        _imp->singleInstanceSuspendPending = true;
        std::weak_ptr<OfxEffectInstance> weakThis = std::dynamic_pointer_cast<OfxEffectInstance>( shared_from_this() );
        QTimer::singleShot(50, qApp, [weakThis]() {
            OfxEffectInstancePtr effect = weakThis.lock();
            if ( effect && effect->_imp->singleInstanceSuspendPending ) {
                effect->suspendSingleInstance();
            }
        });

        return;
    }

    destroyInteracts();
    // kOfxActionOpenGLContextDetached before the plug-in instance is destroyed (a new one is attached again)
    {
        std::unique_ptr<OFX::Host::OpenGL::Attachment> attachment;
        {
            QMutexLocker k(&_imp->supportsConcurrentGLRendersMutex);
            attachment.swap(_imp->glAttachment);
        }
        PythonGILUnlocker gilUnlocker;
        MainThreadOpenGLGuard mainThreadContext;
        attachment.reset();
    }
    // the host instance stays, but the plug-in gets no action until resumeSingleInstance()
    ignore_result( _imp->effect->destroyInstanceAction() );
    _imp->effect->setSuspendState(OfxImageEffectInstance::eSuspendStateSuspended);
    _imp->created = false;
    _imp->suspendedSingleInstancePlugin = _imp->singleInstancePlugin;
    _imp->releaseSingleInstance();
}

bool
OfxEffectInstance::isSingleInstanceSuspendPending() const
{
    return _imp->singleInstanceSuspendPending;
}

void
OfxEffectInstance::resumeSingleInstance()
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->singleInstanceSuspendPending = false;
    if (!_imp->suspendedSingleInstancePlugin) {
        return;
    }
    const OFX::Host::ImageEffect::ImageEffectPlugin* plugin = _imp->suspendedSingleInstancePlugin;
    _imp->suspendedSingleInstancePlugin = NULL;

    // Undoing a deletion can't be refused: this happens if another node of the plug-in was created
    // in a different node graph (each Group has its own undo history), or from Python, or if the node
    // that the same undo/redo just deactivated is still rendering (its suspension is pending, e.g.
    // undoing Group From Selection or Expand Group right after it, while the viewer renders the copy):
    // then two instances live until that render ends.
    NodePtr otherNode = findOtherActiveSingleInstance(plugin, this);
    if (otherNode) {
        warnExtraSingleInstance(plugin, getNode(), otherNode);
    }
    _imp->registerSingleInstance(plugin, this);
    // only the main thread enters the plug-in until kOfxActionCreateInstance has succeeded
    _imp->effect->setSuspendState(OfxImageEffectInstance::eSuspendStateSuspending);

    // As in createOfxImageEffectInstance(): while kOfxActionCreateInstance runs, the values the
    // plug-in sets in its constructor send no kOfxActionInstanceChanged (initialized is false, and
    // the changes are bracketed), since the plug-in's objects are not built yet. The block renders only on success: an
    // exception ends it without a render, as the failure does, since the plug-in instance isn't created.
    KnobChanges_RAII changes(this, true);
    _imp->initialized = false;
    OfxStatus stat;
    {
        SET_CAN_SET_VALUE(true);
        // Take the preferences lock so that it cannot be modified throughout the action.
        QReadLocker preferencesLocker(&_imp->preferencesLock);
        stat = _imp->effect->createInstanceAction();
    }
    setUnlicensed(*getNode(), stat);
    if ( (stat != kOfxStatOK) && (stat != kOfxStatReplyDefault) ) {
        // The node stays, without a plug-in instance, and says so. Not quite what the spec asks: after a
        // failed kOfxActionCreateInstance "the host should destroy the instance handle and not attempt to
        // proceed further" (only kOfxStatErrMemory allows a retry), but the next undo/redo of the node's
        // deletion calls kOfxActionCreateInstance again on this handle. The node shows the error meanwhile.
        _imp->effect->setSuspendState(OfxImageEffectInstance::eSuspendStateSuspended);
        _imp->suspendedSingleInstancePlugin = plugin;
        _imp->releaseSingleInstance();
        _imp->initialized = true;
        changes.end(true); // the plug-in gets nothing
        getNode()->setPersistentMessage( eMessageTypeError, tr("Could not create the instance of the plug-in again.").toStdString() );

        return;
    }
    _imp->created = true;
    _imp->initialized = true;
    _imp->effect->setSuspendState(OfxImageEffectInstance::eSuspendStateNone);
    changes.end(false);
    // the plug-in gets kOfxImageEffectActionGetClipPreferences before it renders, as after its creation
    ignore_result( refreshMetadata_public(false) );
    tryInitializeOverlayInteracts();
}

OfxEffectInstance::AllowExtraSingleInstances::AllowExtraSingleInstances()
{
    assert( QThread::currentThread() == qApp->thread() );
    ++gAllowExtraSingleInstances;
}

OfxEffectInstance::AllowExtraSingleInstances::~AllowExtraSingleInstances()
{
    --gAllowExtraSingleInstances;
}

EffectInstancePtr
OfxEffectInstance::createRenderClone()
{
    if ( _imp->effect->getPlugin()->getDescriptor().isSingleInstance() ) {
        // kOfxImageEffectPluginPropSingleInstance: a clone would be a second instance. The renders
        // then use the main instance, one at a time for an InstanceSafe plug-in (see
        // EffectInstance::getOrCreateRenderInstance()).
        return EffectInstancePtr();
    }

    // destroyed on the main thread if its last reference drops on another thread (#2240) or on a thread that holds an
    // OpenGL context (#2133)
    OfxEffectInstancePtr clone( new OfxEffectInstance(*this), GPUContextPool::EffectDeleter() );

    clone->_imp->effect.reset( new OfxImageEffectInstance(*_imp->effect) );
    assert(clone->_imp->effect);
    clone->_imp->effect->setOfxEffectInstance(clone);

    OfxStatus stat;
    {
        ///Take the preferences lock so that it cannot be modified throughout the action.
        QReadLocker preferencesLocker(&clone->_imp->preferencesLock);
        stat = clone->_imp->effect->createInstanceAction();
    }

    if ( (stat != kOfxStatOK) && (stat != kOfxStatReplyDefault) ) {
        // Failed to create clone...
        return EffectInstancePtr();
    }


    return clone;
}

bool
OfxEffectInstance::isEffectCreated() const
{
    // created: kOfxActionCreateInstance succeeded and the instance is not suspended; initialized: the host has
    // finished setting the instance up (createOfxImageEffectInstance(), resumeSingleInstance())
    return _imp->created && _imp->initialized;
}

bool
OfxEffectInstance::isPluginDescriptionInMarkdown() const
{
    assert(_imp->context != eContextNone);
    if ( effectInstance() ) {
        return effectInstance()->getProps().getIntProperty(kNatronOfxPropDescriptionIsMarkdown);
    } else {
        return false;
    }
}

std::string
OfxEffectInstance::getPluginDescription() const
{
    assert(_imp->context != eContextNone);
    if ( effectInstance() ) {
        return effectInstance()->getProps().getStringProperty(kOfxPropPluginDescription);
    } else {
        return "";
    }
}

void
OfxEffectInstance::tryInitializeOverlayInteracts()
{
    assert(_imp->context != eContextNone);
    if (_imp->overlayInteract) {
        // already created
        return;
    }

    QString pluginID = QString::fromUtf8( getPluginID().c_str() );
    /*
       Currently genarts plug-ins do not handle render scale properly for overlays
     */
    if ( pluginID.startsWith( QString::fromUtf8("com.genarts.") ) ) {
        _imp->overlaysCanHandleRenderScale = false;
    }

    /*create overlay instance if any*/
    assert(_imp->effect);
    OfxPluginEntryPoint *overlayEntryPoint = _imp->effect->getOverlayInteractMainEntry();
    if (overlayEntryPoint) {
        _imp->overlayInteract.reset( new OfxOverlayInteract(*_imp->effect, 8, true) );

        {
            ClipsThreadStorageSetter clipSetter(effectInstance(),
                                                ViewIdx(0),
                                                0);


            {
                SET_CAN_SET_VALUE(true);
                ///Take the preferences lock so that it cannot be modified throughout the action.
                QReadLocker preferencesLocker(&_imp->preferencesLock);
                _imp->overlayInteract->createInstanceAction();
            }
        }

        ///Fetch all parameters that are overlay slave
        std::vector<std::string> slaveParams;
        _imp->overlayInteract->getSlaveToParam(slaveParams);
        for (U32 i = 0; i < slaveParams.size(); ++i) {
            KnobIPtr param;
            const std::vector<KnobIPtr> & knobs = getKnobs();
            for (std::vector<KnobIPtr>::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
                if ( (*it)->getOriginalName() == slaveParams[i] ) {
                    param = *it;
                    break;
                }
            }
            if (!param) {
                qDebug() << "OfxEffectInstance::tryInitializeOverlayInteracts(): slaveToParam " << slaveParams[i].c_str() << " not available";
            } else {
                addOverlaySlaveParam(param);
            }
        }

        //For multi-instances, redraw is already taken care of by the GUI
        if ( !getNode()->getParentMultiInstance() ) {
            getApp()->redrawAllViewers();
        }
    }


    ///for each param, if it has a valid custom interact, create it
    const std::list<OFX::Host::Param::Instance*> & params = effectInstance()->getParamList();
    for (std::list<OFX::Host::Param::Instance*>::const_iterator it = params.begin(); it != params.end(); ++it) {
        OfxParamToKnob* paramToKnob = dynamic_cast<OfxParamToKnob*>(*it);
        assert(paramToKnob);
        if (!paramToKnob) {
            continue;
        }

        OfxPluginEntryPoint* interactEntryPoint = paramToKnob->getCustomOverlayInteractEntryPoint(*it);
        if (!interactEntryPoint) {
            continue;
        }
        KnobIPtr knob = paramToKnob->getKnob();
        const OFX::Host::Property::PropSpec* interactDescProps = OfxImageEffectInstance::getOfxParamOverlayInteractDescProps();
        OFX::Host::Interact::Descriptor &interactDesc = paramToKnob->getInteractDesc();
        interactDesc.getProperties().addProperties(interactDescProps);
        interactDesc.setEntryPoint(interactEntryPoint);
//#pragma message WARN("FIXME: bitdepth and hasalpha are probably wrong")
        interactDesc.describe(/*bitdepthPerComponent=*/ 8, /*hasAlpha=*/ false);
        OfxParamOverlayInteractPtr overlayInteract( new OfxParamOverlayInteract( knob.get(), interactDesc, effectInstance(), *it ) );
        knob->setCustomInteract(overlayInteract);
        if ( knob->getHolder() != this ) {
            // the knob of an embedded decoder or encoder, which its Read or Write node holds (setCustomInteract() told
            // the node): this effect lists it too
            onKnobCustomInteractChanged();
        }
        overlayInteract->createInstanceAction();
    }
} // OfxEffectInstance::tryInitializeOverlayInteracts

void
OfxEffectInstance::setInteractColourPicker(const OfxRGBAColourD& color, bool setColor, bool hasColor)
{
    if (!_imp->overlayInteract) {
        return;
    }

    if (!_imp->overlayInteract->isColorPickerRequired()) {
        return;
    }
    if (!hasColor) {
        _imp->overlayInteract->setHasColorPicker(false);
    } else {
        if (setColor) {
            _imp->overlayInteract->setLastColorPickerColor(color);
        }
        _imp->overlayInteract->setHasColorPicker(true);
    }

    ignore_result(_imp->overlayInteract->redraw());
}

bool
OfxEffectInstance::isOutput() const
{
    assert(_imp->context != eContextNone);

    return _imp->isOutput;
}

bool
OfxEffectInstance::isGenerator() const
{
    /*
     * This is to deal with effects that can be both filters and generators (e.g: like constant or S_Zap)
     * Some plug-ins unfortunately do not behave exactly the same in these 2 contexts and we want them to behave
     * as a general context. So we just look for the presence of the generator context to determine if the plug-in
     * is really a generator or not.
     */

    assert( effectInstance() );
    const std::set<std::string> & contexts = effectInstance()->getPlugin()->getContexts();
    std::set<std::string>::const_iterator foundGenerator = contexts.find(kOfxImageEffectContextGenerator);
    std::set<std::string>::const_iterator foundReader = contexts.find(kOfxImageEffectContextReader);
    if ( ( foundGenerator != contexts.end() ) || ( foundReader != contexts.end() ) ) {
        return true;
    }

    return false;
}

bool
OfxEffectInstance::isReader() const
{
    assert(_imp->context != eContextNone);

    return _imp->context == eContextReader;
}

bool
OfxEffectInstance::isOutputFormatFromFile() const
{
    assert( QThread::currentThread() == qApp->thread() );

    return isReader() && _imp->outputFormatFromPlugin;
}

bool
OfxEffectInstance::isVideoReader() const
{
    return isReader() && ReadNode::isVideoReader( getPluginID() );
}


bool
OfxEffectInstance::isVideoWriter() const
{
    return isWriter() && WriteNode::isVideoWriter( getPluginID() );
}

bool
OfxEffectInstance::isWriter() const
{
    assert(_imp->context != eContextNone);

    return _imp->context == eContextWriter;
}

bool
OfxEffectInstance::isTrackerNodePlugin() const
{
    assert(_imp->context != eContextNone);

    return _imp->context == eContextTracker;
}

bool
OfxEffectInstance::isFilter() const
{
    assert(_imp->context != eContextNone);
    const std::set<std::string> & contexts = effectInstance()->getPlugin()->getContexts();
    bool foundGeneral = contexts.find(kOfxImageEffectContextGeneral) != contexts.end();
    bool foundFilter = contexts.find(kOfxImageEffectContextFilter) != contexts.end();

    return foundFilter || (foundGeneral && getNInputs() > 0);
}

/*group is a string as such:
   Toto/Superplugins/blabla
   This functions extracts the all parts of such a grouping, e.g in this case
   it would return [Toto,Superplugins,blabla].*/
static
QStringList
ofxExtractAllPartsOfGrouping(const QString & pluginIdentifier,
                             int /*versionMajor*/,
                             int /*versionMinor*/,
                             const QString & /*pluginLabel*/,
                             const QString & str)
{
    QString s(str);
    std::string stdIdentifier = pluginIdentifier.toStdString();

    s.replace( QLatin1Char('\\'), QLatin1Char('/') );

    QStringList out;
    if ( ( pluginIdentifier.startsWith( QString::fromUtf8("com.genarts.sapphire.") ) || s.startsWith( QString::fromUtf8("Sapphire ") ) || s.startsWith( QString::fromUtf8(" Sapphire ") ) ) &&
         !s.startsWith( QString::fromUtf8("Sapphire/") ) ) {
        out.push_back( QString::fromUtf8("Sapphire") );
    } else if ( ( pluginIdentifier.startsWith( QString::fromUtf8("com.genarts.monsters.") ) || s.startsWith( QString::fromUtf8("Monsters ") ) || s.startsWith( QString::fromUtf8(" Monsters ") ) ) &&
                !s.startsWith( QString::fromUtf8("Monsters/") ) ) {
        out.push_back( QString::fromUtf8("Monsters") );
    } else if ( ( pluginIdentifier == QString::fromUtf8("uk.co.thefoundry.keylight.keylight") ) ||
                ( pluginIdentifier == QString::fromUtf8("jp.co.ise.imagica:PrimattePlugin") ) ) {
        s = QString::fromUtf8(PLUGIN_GROUP_KEYER);
    } else if ( ( pluginIdentifier == QString::fromUtf8("uk.co.thefoundry.noisetools.denoise") ) ||
                pluginIdentifier.startsWith( QString::fromUtf8("com.rubbermonkey:FilmConvert") ) ) {
        s = QString::fromUtf8(PLUGIN_GROUP_FILTER);
    } else if ( pluginIdentifier.startsWith( QString::fromUtf8("com.NewBlue.Titler") ) ) {
        s = QString::fromUtf8(PLUGIN_GROUP_PAINT);
    } else if ( pluginIdentifier.startsWith( QString::fromUtf8("com.FXHOME.HitFilm") ) ) {
        // HitFilm uses grouping such as "HitFilm - Keying - Matte Enhancement"
        s.replace( QString::fromUtf8(" - "), QString::fromUtf8("/") );
    } else if ( pluginIdentifier.startsWith( QString::fromUtf8("com.redgiantsoftware.Universe") ) && s.startsWith( QString::fromUtf8("Universe ") ) ) {
        // Red Giant Universe uses grouping such as "Universe Blur"
        out.push_back( QString::fromUtf8("Universe") );
    } else if ( pluginIdentifier.startsWith( QString::fromUtf8("com.NewBlue.") ) && s.startsWith( QString::fromUtf8("NewBlue ") ) ) {
        // NewBlueFX uses grouping such as "NewBlue Elements"
        out.push_back( QString::fromUtf8("NewBlue") );
    } else if ( (stdIdentifier == "tuttle.avreader") ||
                (stdIdentifier == "tuttle.avwriter") ||
                (stdIdentifier == "tuttle.dpxwriter") ||
                (stdIdentifier == "tuttle.exrreader") ||
                (stdIdentifier == "tuttle.exrwriter") ||
                (stdIdentifier == "tuttle.imagemagickreader") ||
                (stdIdentifier == "tuttle.jpeg2000reader") ||
                (stdIdentifier == "tuttle.jpeg2000writer") ||
                (stdIdentifier == "tuttle.jpegreader") ||
                (stdIdentifier == "tuttle.jpegwriter") ||
                (stdIdentifier == "tuttle.oiioreader") ||
                (stdIdentifier == "tuttle.oiiowriter") ||
                (stdIdentifier == "tuttle.pngreader") ||
                (stdIdentifier == "tuttle.pngwriter") ||
                (stdIdentifier == "tuttle.rawreader") ||
                (stdIdentifier == "tuttle.turbojpegreader") ||
                (stdIdentifier == "tuttle.turbojpegwriter") ) {
        out.push_back( QString::fromUtf8(PLUGIN_GROUP_IMAGE) );
        if ( pluginIdentifier.endsWith( QString::fromUtf8("reader") ) ) {
            s = QString::fromUtf8(PLUGIN_GROUP_IMAGE_READERS);
        } else {
            s = QString::fromUtf8(PLUGIN_GROUP_IMAGE_WRITERS);
        }
    } else if ( (stdIdentifier == "tuttle.checkerboard") ||
                (stdIdentifier == "tuttle.colorbars") ||
                (stdIdentifier == "tuttle.colorcube") || // TuttleColorCube
                (stdIdentifier == "tuttle.colorgradient") ||
                (stdIdentifier == "tuttle.colorwheel") ||
                (stdIdentifier == "tuttle.constant") ||
                (stdIdentifier == "tuttle.inputbuffer") ||
                (stdIdentifier == "tuttle.outputbuffer") ||
                (stdIdentifier == "tuttle.ramp") ||
                (stdIdentifier == "tuttle.seexpr") ) {
        s = QString::fromUtf8(PLUGIN_GROUP_IMAGE);
    } else if ( (stdIdentifier == "tuttle.bitdepth") ||
                (stdIdentifier == "tuttle.colorgradation") ||
                (stdIdentifier == "tuttle.colorspace") ||
                (stdIdentifier == "tuttle.colorsuppress") ||
                (stdIdentifier == "tuttle.colortransfer") ||
                (stdIdentifier == "tuttle.colortransform") ||
                (stdIdentifier == "tuttle.ctl") ||
                (stdIdentifier == "tuttle.invert") ||
                (stdIdentifier == "tuttle.lut") ||
                (stdIdentifier == "tuttle.normalize") ) {
        s = QString::fromUtf8(PLUGIN_GROUP_COLOR);
    } else if ( (stdIdentifier == "tuttle.ocio.colorspace") ||
                (stdIdentifier == "tuttle.ocio.lut") ) {
        out.push_back( QString::fromUtf8(PLUGIN_GROUP_COLOR) );
        s = QString::fromUtf8("OCIO");
    } else if ( (stdIdentifier == "tuttle.gamma") ||
                (stdIdentifier == "tuttle.mathoperator") ) {
        out.push_back( QString::fromUtf8(PLUGIN_GROUP_COLOR) );
        s = QString::fromUtf8("Math");
    } else if ( (stdIdentifier == "tuttle.channelshuffle") ) {
        s = QString::fromUtf8(PLUGIN_GROUP_CHANNEL);
    } else if ( (stdIdentifier == "tuttle.component") ||
                (stdIdentifier == "tuttle.fade") ||
                (stdIdentifier == "tuttle.merge") ) {
        s = QString::fromUtf8(PLUGIN_GROUP_MERGE);
    } else if ( (stdIdentifier == "tuttle.anisotropicdiffusion") ||
                (stdIdentifier == "tuttle.anisotropictensors") ||
                (stdIdentifier == "tuttle.blur") ||
                (stdIdentifier == "tuttle.convolution") ||
                (stdIdentifier == "tuttle.floodfill") ||
                (stdIdentifier == "tuttle.localmaxima") ||
                (stdIdentifier == "tuttle.nlmdenoiser") ||
                (stdIdentifier == "tuttle.sobel") ||
                (stdIdentifier == "tuttle.thinning") ) {
        s = QString::fromUtf8(PLUGIN_GROUP_FILTER);
    } else if ( (stdIdentifier == "tuttle.crop") ||
                (stdIdentifier == "tuttle.flip") ||
                (stdIdentifier == "tuttle.lensdistort") ||
                (stdIdentifier == "tuttle.move2d") ||
                (stdIdentifier == "tuttle.pinning") ||
                (stdIdentifier == "tuttle.pushpixel") ||
                (stdIdentifier == "tuttle.resize") ||
                (stdIdentifier == "tuttle.swscale") ||
                (stdIdentifier == "tuttle.warp") ) {
        s = QString::fromUtf8(PLUGIN_GROUP_TRANSFORM);
    } else if ( (stdIdentifier == "tuttle.timeshift") ) {
        s = QString::fromUtf8(PLUGIN_GROUP_TIME);
    } else if ( (stdIdentifier == "tuttle.text") ) {
        s = QString::fromUtf8(PLUGIN_GROUP_PAINT);
    } else if ( (stdIdentifier == "tuttle.basickeyer") ||
                (stdIdentifier == "tuttle.colorspacekeyer") ||
                (stdIdentifier == "tuttle.histogramkeyer") ||
                (stdIdentifier == "tuttle.idkeyer") ) {
        s = QString::fromUtf8(PLUGIN_GROUP_KEYER);
    } else if ( (stdIdentifier == "tuttle.colorCube") || // TuttleColorCubeViewer
                (stdIdentifier == "tuttle.colorcubeviewer") ||
                (stdIdentifier == "tuttle.diff") ||
                (stdIdentifier == "tuttle.dummy") ||
                (stdIdentifier == "tuttle.histogram") ||
                (stdIdentifier == "tuttle.imagestatistics") ) {
        s = QString::fromUtf8(PLUGIN_GROUP_OTHER);
    } else if ( (stdIdentifier == "tuttle.debugimageeffectapi") ) {
        out.push_back( QString::fromUtf8(PLUGIN_GROUP_OTHER) );
        s = QString::fromUtf8("Test");
    }

    // The following plugins are pretty much useless for use within Natron, keep them in the Tuttle group:

    /*
       (stdIdentifier == "tuttle.print") ||
       (stdIdentifier == "tuttle.viewer") ||
     */
    return out + s.split( QLatin1Char('/') );
} // ofxExtractAllPartsOfGrouping

QStringList
AbstractOfxEffectInstance::makePluginGrouping(const std::string & pluginIdentifier,
                                              int versionMajor,
                                              int versionMinor,
                                              const std::string & pluginLabel,
                                              const std::string & grouping)
{
    //printf("%s,%s\n",pluginLabel.c_str(),grouping.c_str());
    return ofxExtractAllPartsOfGrouping( QString::fromUtf8( pluginIdentifier.c_str() ), versionMajor, versionMinor, QString::fromUtf8( pluginLabel.c_str() ), QString::fromUtf8( grouping.c_str() ) );
}

std::string
AbstractOfxEffectInstance::makePluginLabel(const std::string & pluginIdentifier,
                                           const OFX::Host::ImageEffect::Base & effect)
{
    // HostSupport gives the three labels of an effect descriptor the plug-in identifier as their default (ofxCore.h,
    // kOfxPropLabel: "Default - the kOfxPropName the object was created with"; openfx#384). A label equal to the
    // identifier is one the plug-in didn't set: a plug-in that sets only its short (or long) label shows it.
    // (getShortLabel() and getLongLabel() give the label if they are empty.)
    const std::string* const labels[] = { &effect.getLabel(), &effect.getShortLabel(), &effect.getLongLabel() };
    for (const std::string* l : labels) {
        if ( !l->empty() && (*l != pluginIdentifier) ) {
            return *l;
        }
    }

    return pluginIdentifier;
}

std::string
OfxEffectInstance::getPluginID() const
{
    assert(_imp->context != eContextNone);

    return _imp->natronPluginID;
}

std::string
OfxEffectInstance::getPluginLabel() const
{
    assert(_imp->context != eContextNone);
    assert(_imp->effect);

    return makePluginLabel( _imp->effect->getPlugin()->getIdentifier(), _imp->effect->getDescriptor() );
}

void
OfxEffectInstance::getPluginGrouping(std::list<std::string>* grouping) const
{
    assert(_imp->context != eContextNone);
    std::string groupStr = effectInstance()->getPluginGrouping();
    std::string label = getPluginLabel();
    const OFX::Host::ImageEffect::ImageEffectPlugin *p = effectInstance()->getPlugin();
    QStringList groups = ofxExtractAllPartsOfGrouping( QString::fromUtf8( p->getIdentifier().c_str() ), p->getVersionMajor(), p->getVersionMinor(), QString::fromUtf8( label.c_str() ), QString::fromUtf8( groupStr.c_str() ) );
    Q_FOREACH(const QString &group, groups) {
        grouping->push_back( group.toStdString() );
    }
}

void
OfxEffectInstance::onClipLabelChanged(int inputNb, const std::string& label)
{
    assert(inputNb >= 0 && inputNb < (int)_imp->clipsInfos.size());
    _imp->clipsInfos[inputNb].label = label;
    getNode()->setInputLabel(inputNb, label);
}

void
OfxEffectInstance::onClipHintChanged(int inputNb, const std::string& hint)
{
    assert(inputNb >= 0 && inputNb < (int)_imp->clipsInfos.size());
    _imp->clipsInfos[inputNb].hint = hint;
    getNode()->setInputHint(inputNb, hint);
}

void
OfxEffectInstance::onClipSecretChanged(int inputNb, bool isSecret)
{
    assert(inputNb >= 0 && inputNb < (int)_imp->clipsInfos.size());
    _imp->clipsInfos[inputNb].visible = !isSecret;
    getNode()->setInputVisible(inputNb, !isSecret);
}

std::string
OfxEffectInstance::getInputLabel(int inputNb) const
{
    assert(_imp->context != eContextNone);
    assert( inputNb >= 0 &&  inputNb < (int)_imp->clipsInfos.size() );
    if (_imp->context != eContextReader) {
        return _imp->clipsInfos[inputNb].clip->getShortLabel();
    } else {
        return NATRON_READER_INPUT_NAME;
    }
}

std::string
OfxEffectInstance::getInputHint(int inputNb) const
{
    assert(_imp->context != eContextNone);
    assert( inputNb >= 0 &&  inputNb < (int)_imp->clipsInfos.size() );
    if (_imp->context != eContextReader) {
        return _imp->clipsInfos[inputNb].clip->getHint();
    } else {
        return NATRON_READER_INPUT_NAME;
    }
}

OfxEffectInstance::MappedInputV
OfxEffectInstance::inputClipsCopyWithoutOutput() const
{
    assert(_imp->context != eContextNone);
    assert( effectInstance() );
    const std::vector<OFX::Host::ImageEffect::ClipDescriptor*> & clips = effectInstance()->getDescriptor().getClipsByOrder();
    MappedInputV copy;
    for (U32 i = 0; i < clips.size(); ++i) {
        assert(clips[i]);
        if ( !clips[i]->isOutput() ) {
            copy.push_back(clips[i]);
        }
    }

    return copy;
}

OfxClipInstance*
OfxEffectInstance::getClipCorrespondingToInput(int inputNo) const
{
    assert(_imp->context != eContextNone);
    // e.g. the input of a Read node, which it hands to its decoder, and a reader has no Source clip (#1826)
    if ( (inputNo < 0) || ( inputNo >= (int)_imp->clipsInfos.size() ) ) {
        return NULL;
    }

    return _imp->clipsInfos[inputNo].clip;
}

int
OfxEffectInstance::getNInputs() const
{
    assert(_imp->context != eContextNone);

    //const std::string & context = effectInstance()->getContext();
    return _imp->nbSourceClips;
}

bool
OfxEffectInstance::isInputOptional(int inputNb) const
{
    assert(_imp->context != eContextNone);
    assert( inputNb >= 0 && inputNb < (int)_imp->clipsInfos.size() );

    return _imp->clipsInfos[inputNb].optional;
}

bool
OfxEffectInstance::isInputMask(int inputNb) const
{
    assert(_imp->context != eContextNone);
    assert( inputNb >= 0 && inputNb < (int)_imp->clipsInfos.size() );

    return _imp->clipsInfos[inputNb].mask;
}

bool
OfxEffectInstance::isInputRotoBrush(int inputNb) const
{
    assert(_imp->context != eContextNone);
    assert( inputNb >= 0 && inputNb < (int)_imp->clipsInfos.size() );

    return _imp->clipsInfos[inputNb].rotoBrush;
}

int
OfxEffectInstance::getRotoBrushInputIndex() const
{
    assert(_imp->context != eContextNone);
    for (std::size_t i = 0; i < _imp->clipsInfos.size(); ++i) {
        if (_imp->clipsInfos[i].rotoBrush) {
            return (int)i;
        }
    }

    return -1;
}

// The contexts other than General tie the components of Output to those of their mandated inputs
// (ofxImageEffectContexts.rst): Filter "a plugin cannot change the component type of the *Output* clip, it will
// always be the same as the *Source* clip", Paint "the component type of *Source* and *Output* will always be the
// same", Transition "the component types of the "SourceFrom", "SourceTo" and *Output* clips will always be the
// same", Retimer "the component type of *Source* and *Output* will always be the same". The other inputs of these
// contexts "must all be optional" and don't count. (Natron doesn't instantiate the Retimer context: OfxHost.cpp.)
std::vector<int>
OfxEffectInstance::getInputsWithOutputComponents() const
{
    std::vector<std::string> clipNames;
    switch (_imp->context) {
    case eContextFilter:
    case eContextPaint:
    case eContextRetimer:
        clipNames.push_back(kOfxImageEffectSimpleSourceClipName);
        break;
    case eContextTransition:
        clipNames.push_back(kOfxImageEffectTransitionSourceFromClipName);
        clipNames.push_back(kOfxImageEffectTransitionSourceToClipName);
        break;
    default:
        break;
    }
    std::vector<int> inputs;
    for (std::size_t i = 0; i < _imp->clipsInfos.size(); ++i) {
        const OfxClipInstance* clip = _imp->clipsInfos[i].clip;
        if ( clip && ( std::find( clipNames.begin(), clipNames.end(), clip->getName() ) != clipNames.end() ) ) {
            inputs.push_back( static_cast<int>(i) );
        }
    }

    return inputs;
}

// The holder of the knobs of the parameters of effect: the Read or Write node of a decoder or encoder (see
// OfxParamToKnob::getKnobHolder()), else effect.
static KnobHolder*
knobsHolderOf(OfxEffectInstance* effect)
{
    const EffectInstancePtr container = effect->getNode()->getIOContainerEffect();
    if (container) {
        return container.get();
    }

    return effect;
}

// Paint: "the pixel depths of the *Source*, *Brush* and *Output* clips will always be the same"; Transition: "the pixel
// depths of the "SourceFrom", "SourceTo" and *Output* clips will always be the same"; Retimer: "the pixel depths of the
// *Source* and *Output* clips will always be the same" (ofxImageEffectContexts.rst), even if the plug-in supports
// multiple clip depths (#2471). The other inputs of these contexts "must all be optional".
bool
OfxEffectInstance::mandatedClipsHaveTheSameDepth() const
{
    return (_imp->context == eContextPaint) || (_imp->context == eContextTransition) || (_imp->context == eContextRetimer);
}

void
OfxEffectInstance::onInputChanged(int inputNo)
{
    assert(_imp->context != eContextNone);
    OfxClipInstance* clip = getClipCorrespondingToInput(inputNo);
    if (!clip) {
        return; // no such input clip (#1826)
    }
    double time = getApp()->getTimeLine()->currentFrame();
    const OfxPointD scale = {1., 1.};


    {
        RECURSIVE_ACTION();
        REPORT_CURRENT_THREAD_ACTION( kOfxActionInstanceChanged, getNode() );
        SET_CAN_SET_VALUE(true);
        ClipsThreadStorageSetter clipSetter(effectInstance(),
                                            ViewIdx(0),
                                            0);
        assert(_imp->effect);

        // The input edition of Node::onInputChanged() keeps this node from being evaluated during the action, but the
        // knobs of an encoder (decoder) are those of its Write (Read) node, which it doesn't cover: what the plug-in
        // sets there is evaluated once the action has returned, as in the other actions (#2102, #2479)
        KnobHolder* const container = knobsHolderOf(this);
        const KnobChanges_RAII changes( (container != this) ? container : nullptr );
        InstanceChangedBracket_RAII bracket(this, kOfxChangeUserEdited, ViewIdx(0), 0);
        _imp->effect->clipInstanceChangedAction(clip->getName(), kOfxChangeUserEdited, time, scale);
    }
    // a plug-in may set the options of a menu from the new input here, after the refresh of its metadata
    selectOptionsAtKeptValues();
}

// The kOfxPropChangeReason of the kOfxActionInstanceChanged actions after a project load, and after a paste, a clone, a
// PyPlug instance or a Python project (onInputsRestoredAfterProjectLoad(),
// AppInstance::notifyInputsConnectedInNodeTree()). Plug-ins set parameters from an input clip when the user connects it
// (kOfxChangeUserEdited), so kOfxChangePluginEdited keeps the values loaded from the project or the clipboard (see the
// plug-in audit in #1447).
// Conformant with openfx main (after 1.5.1): the kOfxActionInstanceChanged doc (ofxCore.h) asks for
// kOfxChangePluginEdited since upstream ae64194a, although the kOfxActionCreateInstance doc still says
// kOfxChangeUserEdited (https://github.com/AcademySoftwareFoundation/openfx/issues/294). OFX 1.5.1 has no such rule.
// The paste, clone, PyPlug and Python project cases are Natron's extension of the "loads a plugin instance from a
// saved project" rule (#1100).
static const char* const kProjectLoadChangeReason = kOfxChangePluginEdited;

bool
OfxEffectInstance::wantsInputsRestoredAfterProjectLoad() const
{
    // an input clip has an input node (see onInputsRestoredAfterProjectLoad())
    NodePtr node = getNode();
    for (int i = 0; i < (int)_imp->clipsInfos.size(); ++i) {
        if ( node->getInput(i) ) {
            return true;
        }
    }

    return false;
}

void
OfxEffectInstance::onInputsRestoredAfterProjectLoad()
{
    // openfx main, after 1.5.1 (#184/#191, ofxCore.h, kOfxActionInstanceChanged): "when a host loads a plugin instance
    // from a saved project, if the input clips are not connected at that time, the host must call `instanceChanged`
    // after kOfxActionCreateInstance and after the host has hooked up all clips, with property kOfxPropType =
    // kOfxTypeClip and kOfxPropChangeReason = kOfxChangePluginEdited, and ensure that
    // OfxImageEffectSuiteV1::clipGetRegionOfDefinition works in this action" (see kProjectLoadChangeReason).
    // Natron creates the instances of a project before it connects their inputs (ProjectPrivate::restoreFromSerialization()),
    // and does not call onInputChanged() while it connects them: one kOfxActionInstanceChanged per input clip with an
    // input node (which may be a Dot or a GroupInput with nothing upstream), in one bracket (#1107).
    assert(_imp->context != eContextNone);
    NodePtr node = getNode();
    std::vector<std::string> clips;
    for (int i = 0; i < (int)_imp->clipsInfos.size(); ++i) {
        if ( node->getInput(i) ) {
            OfxClipInstance* clip = getClipCorrespondingToInput(i);
            assert(clip);
            if (clip) {
                clips.push_back( clip->getName() );
            }
        }
    }
    if ( clips.empty() ) {
        return;
    }
    double time = getApp()->getTimeLine()->currentFrame();
    const OfxPointD scale = {1., 1.};

    {
        RECURSIVE_ACTION();
        REPORT_CURRENT_THREAD_ACTION( kOfxActionInstanceChanged, node );
        SET_CAN_SET_VALUE(true);
        ClipsThreadStorageSetter clipSetter(effectInstance(),
                                            ViewIdx(0),
                                            0);
        assert(_imp->effect);

        // the parameters that the plug-in sets are evaluated once the action has returned (see
        // EffectInstance::onKnobValueChanged_public(), #2102)
        KnobChanges_RAII changes( knobsHolderOf(this) );
        InstanceChangedBracket_RAII bracket(this, kProjectLoadChangeReason, ViewIdx(0), 0);
        for (std::vector<std::string>::const_iterator it = clips.begin(); it != clips.end(); ++it) {
            ignore_result( _imp->effect->clipInstanceChangedAction(*it, kProjectLoadChangeReason, time, scale) );
        }
    }
}

/** @brief map a std::string to a context */
ContextEnum
OfxEffectInstance::mapToContextEnum(const std::string &s)
{
    if (s == kOfxImageEffectContextGenerator) {
        return eContextGenerator;
    }
    if (s == kOfxImageEffectContextFilter) {
        return eContextFilter;
    }
    if (s == kOfxImageEffectContextTransition) {
        return eContextTransition;
    }
    if (s == kOfxImageEffectContextPaint) {
        return eContextPaint;
    }
    if (s == kOfxImageEffectContextGeneral) {
        return eContextGeneral;
    }
    if (s == kOfxImageEffectContextRetimer) {
        return eContextRetimer;
    }
    if (s == kOfxImageEffectContextReader) {
        return eContextReader;
    }
    if (s == kOfxImageEffectContextWriter) {
        return eContextWriter;
    }
    if (s == kNatronOfxImageEffectContextTracker) {
        return eContextTracker;
    }
    qDebug() << "OfxEffectInstance::mapToContextEnum: Unknown image effect context '" << s.c_str() << "'";
    throw std::invalid_argument(s);
}

std::string
OfxEffectInstance::mapContextToString(ContextEnum ctx)
{
    switch (ctx) {
    case eContextGenerator:

        return kOfxImageEffectContextGenerator;
    case eContextFilter:

        return kOfxImageEffectContextFilter;
    case eContextTransition:

        return kOfxImageEffectContextTransition;
    case eContextPaint:

        return kOfxImageEffectContextPaint;
    case eContextGeneral:

        return kOfxImageEffectContextGeneral;
    case eContextRetimer:

        return kOfxImageEffectContextRetimer;
    case eContextReader:

        return kOfxImageEffectContextReader;
    case eContextWriter:

        return kOfxImageEffectContextWriter;
    case eContextTracker:

        return kNatronOfxImageEffectContextTracker;
    case eContextNone:
    default:
        break;
    }

    return std::string();
}

void
OfxEffectInstance::onMetadataRefreshed(const NodeMetadata& metadata)
{
    //////////////// Actually push to the clips the preferences and set the flags on the effect, protected by a write lock.

    {
        // The write lock waits for the actions that hold preferencesLock for reading, which may need the GIL (a
        // render evaluating a Python expression): don't hold the GIL while waiting (#1862). Nothing below runs
        // Python. Declared before the lock, so that the GIL is taken again after the lock is released.
        PythonGILUnlocker gilUnlocker; // if this thread holds the GIL
        QWriteLocker l(&_imp->preferencesLock);
        if (!_imp->effect) {
            return;
        }
        const std::map<std::string, OFX::Host::ImageEffect::ClipInstance*>& clips = _imp->effect->getClips();
        for (std::map<std::string, OFX::Host::ImageEffect::ClipInstance*>::const_iterator it = clips.begin()
             ; it != clips.end(); ++it) {
            OfxClipInstance* clip = dynamic_cast<OfxClipInstance*>(it->second);
            assert(clip);
            if (!clip) {
                continue;
            }
            int inputNb = clip->getInputNb();

            std::string ofxClipComponentStr;
            std::string componentsType = metadata.getComponentsType(inputNb);
            int nComps = metadata.getNComps(inputNb);
            ImagePlaneDesc natronPlane = ImagePlaneDesc::mapNCompsToColorPlane(nComps);
            if (componentsType == kNatronColorPlaneID) {
                ofxClipComponentStr = ImagePlaneDesc::mapPlaneToOFXComponentsTypeString(natronPlane);
            } else if (componentsType == kNatronDisparityComponentsLabel) {
                ofxClipComponentStr = kFnOfxImageComponentStereoDisparity;
            } else if (componentsType == kNatronMotionComponentsLabel) {
                ofxClipComponentStr = kFnOfxImageComponentMotionVectors;
            } else {
                ofxClipComponentStr = ImagePlaneDesc::mapPlaneToOFXComponentsTypeString(natronPlane);
            }


            clip->setComponents(ofxClipComponentStr);
            clip->setPixelDepth( OfxClipInstance::natronsDepthToOfxDepth( metadata.getBitDepth(inputNb) ) );
            clip->setAspectRatio( metadata.getPixelAspectRatio(inputNb) );
        }

        effectInstance()->updatePreferences_safe( metadata.getOutputFrameRate(),
                                                  OfxClipInstance::natronsFieldingToOfxFielding( metadata.getOutputFielding() ),
                                                  OfxClipInstance::natronsPremultToOfxPremult( metadata.getOutputPremult() ),
                                                  metadata.getIsContinuous(),
                                                  metadata.getIsFrameVarying() );
    }
}

StatusEnum
OfxEffectInstance::getPreferredMetadata(NodeMetadata& metadata)
{
    _imp->outputFormatFromPlugin = false;
    if (!_imp->created || !_imp->effect) {
        return eStatusFailed;
    }
    assert(_imp->context != eContextNone);
    assert( QThread::currentThread() == qApp->thread() );

    StatusEnum stat;
    ////////////////////////////////////////////////////////////////
    ///////////////////////////////////
    ////////////////  Get plug-in render preferences
    {
        RECURSIVE_ACTION();
        /*
           We allow parameters values changes within the getClipPreference action because some parameters may only be updated
           reliably in this action. For example a choice parameter tracking all available components upstream in each clip needs
           to be refreshed in getClipPreferences since it may change due to a param change in a plug-in upstream.
           It is then up to the plug-in to avoid infinite recursions in getClipPreference.
         */
        SET_CAN_SET_VALUE(true);

        ///First push the "default" meta-datas to the clips so that they get proper values
        onMetadataRefreshed(metadata);

        ///It has been overridden and no data is actually set on the clip, everything will be set into the
        ///metadata object
        stat = _imp->effect->getClipPreferences_safe(metadata, &_imp->outputFormatFromPlugin);
    }
    selectOptionsAtKeptValues();

    return stat;
}

void
OfxEffectInstance::selectOptionsAtKeptValues()
{
    if ( getApp()->getProject()->isLoadingProject() ) {
        // the load does it when it has finished (Node::forgetSavedChoiceOptions())
        return;
    }
    // once the plug-in has set the options of its connected inputs (in its getClipPreferences action, or when it is
    // told of an input, onInputChanged()): a menu of an older project that kept its value selects the option at it,
    // and the keyframes whose index was kept follow their options again
    const KnobsVec& knobs = getKnobs();
    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        KnobChoice* choice = dynamic_cast<KnobChoice*>( it->get() );
        if (choice) {
            choice->selectOptionAtKeptValue(true);
        }
    }
}

StatusEnum
OfxEffectInstance::getRegionOfDefinition(U64 /*hash*/,
                                         double time,
                                         const RenderScale & scale,
                                         ViewIdx view,
                                         RectD* rod)
{
    if (!_imp->initialized) {
        return eStatusFailed;
    }
    assert(_imp->context != eContextNone);

    assert(_imp->effect);

    unsigned int mipmapLevel = scale.toMipmapLevel();

    // getRegionOfDefinition may be the first action with renderscale called on any effect.
    // it may have to check for render scale support.
    SupportsEnum supportsRS = supportsRenderScaleMaybe();
    bool scaleIsOne = scale == RenderScale::identity;
    if ( (supportsRS == eSupportsNo) && !scaleIsOne ) {
        qDebug() << "getRegionOfDefinition called with render scale != 1, but effect does not support render scale!";

        return eStatusFailed;
    }

    OfxRectD ofxRod;
    OfxStatus stat;

    {
        // an input whose RoD failed makes this RoD fail (#1602)
        OfxClipInstance::InputRoDFailureScope inputRoDFailure;
        ClipsThreadStorageSetter clipSetter(effectInstance(),
                                            view,
                                            mipmapLevel);

        assert(_imp->effect);
        // the RoD action at actionScale. HostSupport sets the RoD only on kOfxStatOK or kOfxStatReplyDefault.
        struct RoDResult
        {
            OfxStatus status;
            OfxRectD rod;
        };
        auto callRoDAction = [&](const OfxPointD& actionScale) {
            RoDResult result = { kOfxStatFailed, { 0., 0., 0., 0. } };
            if (getRecursionLevel() > 1) {
                result.status = _imp->effect->getRegionOfDefinitionAction(time, actionScale, view, result.rod);
            } else {
                ///Take the preferences lock so that it cannot be modified throughout the action.
                const ActionPreferencesLocker preferencesLocker(&_imp->preferencesLock);
                result.status = _imp->effect->getRegionOfDefinitionAction(time, actionScale, view, result.rod);
            }

            return result;
        };
        auto succeeded = [](OfxStatus s) {
            return (s == kOfxStatOK) || (s == kOfxStatReplyDefault);
        };
        {
            const RoDResult result = callRoDAction( scale.toOfxPointD() );
            stat = result.status;
            ofxRod = result.rod;
        }
        if (supportsRS == eSupportsMaybe) {
            // Natron's render-scale probe (the OFX specification doesn't define it, but the host may call
            // the RoD action again). A probe sets the render-scale support only: the result of this call
            // stays stat and ofxRod (#2063).
            if ( succeeded(stat) ) {
                if (!scaleIsOne) {
                    // we got at least one success with RS != 1
                    setSupportsRenderScaleMaybe(eSupportsYes);
                } else {
                    // maybe the effect does not support renderscale: try with scale != 1
                    OfxPointD halfScale;
                    halfScale.x = halfScale.y = .5;
                    OfxStatus probeStat;
                    {
                        SET_CAN_SET_VALUE(false);
                        probeStat = callRoDAction(halfScale).status;
                    }
                    setSupportsRenderScaleMaybe( succeeded(probeStat) ? eSupportsYes : eSupportsNo );
                }
            } else if (stat == kOfxStatFailed) {
                if (scaleIsOne) {
                    //scale one failed, we can't say anything
                    return eStatusFailed;
                }
                // maybe the effect does not support renderscale: try again with scale one
                OfxPointD scaleOne;
                scaleOne.x = scaleOne.y = 1.;
                RoDResult probe = { kOfxStatFailed, { 0., 0., 0., 0. } };
                {
                    SET_CAN_SET_VALUE(false);
                    probe = callRoDAction(scaleOne);
                }
                stat = probe.status;
                if ( !succeeded(stat) ) {
                    // if both actions failed, we can't say anything
                    return eStatusFailed;
                }
                // we got success with scale = 1, which means it doesn't support renderscale after all. The
                // RoD is "in Canonical Coordinates" (kOfxImageEffectPropRegionOfDefinition, ofxImageEffect.h):
                // the one at scale 1 is the RoD at any scale. ofxRod, from the failed call, is unset.
                setSupportsRenderScaleMaybe(eSupportsNo);
                ofxRod = probe.rod;
            }
        }
        if (stat == kOfxStatReplyDefault) {
            // the RoD is the default RoD: its inputs count (see OfxImageEffectInstance::calcDefaultRegionOfDefinition())
            try {
                ignore_result( _imp->effect->OFX::Host::ImageEffect::Instance::calcDefaultRegionOfDefinition( time, scale.toOfxPointD(), view ) );
            } catch (const OFX::Host::Property::Exception&) {
                return eStatusFailed;
            }
        }
        if ( !succeeded(stat) || inputRoDFailure.failed() ) {
            return eStatusFailed;
        }
    }


    ///If the rod is 1 pixel, determine if it was because one clip was unconnected or this is really a
    ///1 pixel large image
    if ( (ofxRod.x2 == 1.) && (ofxRod.y2 == 1.) && (ofxRod.x1 == 0.) && (ofxRod.y1 == 0.) && unconnectedRequiredClip() ) {
        return eStatusFailed;
    }

    RectD::ofxRectDToRectD(ofxRod, rod);

    return eStatusOK;

    // OFX::Host::ImageEffect::ClipInstance* clip = effectInstance()->getClip(kOfxImageEffectOutputClipName);
    //assert(clip);
    //double pa = clip->getAspectRatio();
} // getRegionOfDefinition

void
OfxEffectInstance::calcDefaultRegionOfDefinition(U64 /*hash*/,
                                                 double time,
                                                 const RenderScale & scale,
                                                 ViewIdx view,
                                                 RectD *rod)
{
    if (!_imp->initialized) {
        throw std::runtime_error("OfxEffectInstance not initialized");
    }
    assert(_imp->context != eContextNone);

    unsigned int mipmapLevel = scale.toMipmapLevel();
    OfxRectD ofxRod;

    {
        SET_CAN_SET_VALUE(false);
        assert(_imp->effect);

        ///Take the preferences lock so that it cannot be modified throughout the action.
        if (getRecursionLevel() == 0) {
            ClipsThreadStorageSetter clipSetter(effectInstance(),
                                                view,
                                                mipmapLevel);


            // from kOfxImageEffectActionGetRegionOfDefinition in libs/OpenFX/include/ofxImageEffect.h:
            // generator context - defaults to the project window (the project size at the project offset),
            // filter and paint contexts - defaults to the RoD of the 'Source' input clip at the given time,
            // transition context - defaults to the union of the RoDs of the 'SourceFrom' and 'SourceTo' input clips at the given time,
            // general context - defaults to the union of the RoDs of all the connected non optional input clips and the 'Source' input clip (if it exists and it is connected) at the given time; if none is connected, then it is the project window
            // retimer context - defaults to the union of the RoD of the 'Source' input clip at the frame directly preceding the value of the 'SourceTime' double parameter and the frame directly after it

            // the following ofxh function does the job
            const ActionPreferencesLocker preferencesLocker(&_imp->preferencesLock);
            ofxRod = _imp->effect->calcDefaultRegionOfDefinition(time, scale.toOfxPointD(), view);
        } else {
            ofxRod = _imp->effect->calcDefaultRegionOfDefinition(time, scale.toOfxPointD(), view);
        }
    }
    rod->x1 = ofxRod.x1;
    rod->x2 = ofxRod.x2;
    rod->y1 = ofxRod.y1;
    rod->y2 = ofxRod.y2;
}

static void
rectToOfxRectD(const RectD & b,
               OfxRectD *out)
{
    out->x1 = b.left();
    out->x2 = b.right();
    out->y1 = b.bottom();
    out->y2 = b.top();
}

void
OfxEffectInstance::getRegionsOfInterest(double time,
                                        const RenderScale & scale,
                                        const RectD & outputRoD,
                                        const RectD & renderWindow, //!< the region to be rendered in the output image, in Canonical Coordinates
                                        ViewIdx view,
                                        RoIMap* ret)
{
    std::map<OFX::Host::ImageEffect::ClipInstance*, OfxRectD> inputRois;
    if (!_imp->initialized) {
        return;
    }
    assert(_imp->context != eContextNone);
    assert(outputRoD.x2 >= outputRoD.x1 && outputRoD.y2 >= outputRoD.y1);
    Q_UNUSED(outputRoD);
    assert(renderWindow.x2 >= renderWindow.x1 && renderWindow.y2 >= renderWindow.y1);

    assert(isSupportedRenderScale(supportsRenderScaleMaybe(), scale));

    OfxStatus stat;
    bool inputRoDFailed = false;

    ///before calling getRoIaction set the relevant info on the clips
    unsigned int mipmapLevel = scale.toMipmapLevel();
    {
        SET_CAN_SET_VALUE(false);

        // an input whose RoD failed is visited by the request pass (#1656), see below
        OfxClipInstance::InputRoDFailureScope inputRoDFailure;
        ClipsThreadStorageSetter clipSetter(effectInstance(),
                                            view,
                                            mipmapLevel);
        OfxRectD roi;
        rectToOfxRectD(renderWindow, &roi);

        ///Take the preferences lock so that it cannot be modified throughout the action.
        const ActionPreferencesLocker preferencesLocker(&_imp->preferencesLock);
        assert(_imp->effect);
        stat = _imp->effect->getRegionOfInterestAction( (OfxTime)time, scale.toOfxPointD(), view,
                                                        roi, inputRois );
        inputRoDFailed = inputRoDFailure.failed();
    }


    if ( (stat != kOfxStatOK) && (stat != kOfxStatReplyDefault) ) {
        throw std::runtime_error("getRegionsOfInterest action failed");
    }

    //Default behaviour already handled in getRegionOfInterestAction

    for (std::map<OFX::Host::ImageEffect::ClipInstance*, OfxRectD>::iterator it = inputRois.begin(); it != inputRois.end(); ++it) {
        OfxClipInstance* clip = dynamic_cast<OfxClipInstance*>(it->first);
        assert(clip);
        if (clip) {
            EffectInstancePtr inputNode = clip->getAssociatedNode();
            RectD inputRoi; // input RoI in canonical coordinates
            inputRoi.x1 = it->second.x1;
            inputRoi.x2 = it->second.x2;
            inputRoi.y1 = it->second.y1;
            inputRoi.y2 = it->second.y2;

            if ( inputRoi.isNull() ) {
                if ( !inputRoDFailed || !inputNode ) {
                    continue;
                }
                // The plug-in, or the default RoI of a clip without tiles support, got an empty RoD for an input
                // whose RoD failed, and may have asked for nothing from it because of it: ask for the render
                // window, so that the request pass visits the failing input and the render fails (#1602), instead
                // of rendering with a black input (#1656)
                inputRoi = renderWindow;
            }

            ///The RoI might be infinite if the getRoI action of the plug-in doesn't do anything and the input effect has an
            ///infinite rod.
            ifInfiniteclipRectToProjectDefault(&inputRoi);
            // two clips may read the same node (A and B of a Merge, Source and Mask): merge their regions
            mergeRoI(ret, inputNode, inputRoi);
        }
    }
} // getRegionsOfInterest

FramesNeededMap
OfxEffectInstance::getFramesNeeded(double time,
                                   ViewIdx view)
{
    FramesNeededMap ret;
    if (!_imp->initialized) {
        return ret;
    }
    assert(_imp->context != eContextNone);
    assert(_imp->effect);
    OfxStatus stat;

    if ( isViewAware() ) {
        OFX::Host::ImageEffect::ViewsRangeMap inputRanges;
        {
            SET_CAN_SET_VALUE(false);
            assert(_imp->effect);

            ///Take the preferences lock so that it cannot be modified throughout the action.
            const ActionPreferencesLocker preferencesLocker(&_imp->preferencesLock);
            stat = _imp->effect->getFrameViewsNeeded( (OfxTime)time, view, inputRanges );
        }

        if ( (stat != kOfxStatOK) && (stat != kOfxStatReplyDefault) ) {
            throw std::runtime_error("getFrameViewsNeeded action failed");
        } else {
            for (OFX::Host::ImageEffect::ViewsRangeMap::iterator it = inputRanges.begin(); it != inputRanges.end(); ++it) {
                OfxClipInstance* clip = dynamic_cast<OfxClipInstance*>(it->first);
                assert(clip);
                if (clip) {
                    int inputNb = clip->getInputNb();
                    if (inputNb != -1) {
                        // convert HostSupport's std::map<int, std::vector<OfxRangeD> > to  Natron's FrameRangesMap
                        FrameRangesMap frameRanges;
                        const std::map<int, std::vector<OfxRangeD> >& ofxRanges = it->second;
                        for (std::map<int, std::vector<OfxRangeD> >::const_iterator itr = ofxRanges.begin(); itr != ofxRanges.end(); ++itr) {
                            frameRanges[ViewIdx(itr->first)] = itr->second;
                        }
                        ret.insert( std::make_pair(inputNb, frameRanges) );
                    }
                }
            }
        }
    } else {
        OFX::Host::ImageEffect::RangeMap inputRanges;
        {
            SET_CAN_SET_VALUE(false);
            assert(_imp->effect);

            ///Take the preferences lock so that it cannot be modified throughout the action.
            const ActionPreferencesLocker preferencesLocker(&_imp->preferencesLock);
            stat = _imp->effect->getFrameNeededAction( (OfxTime)time, inputRanges );
        }
        if ( (stat != kOfxStatOK) && (stat != kOfxStatReplyDefault) ) {
            throw std::runtime_error("getFramesNeeded action failed");
        } else {
            for (OFX::Host::ImageEffect::RangeMap::iterator it = inputRanges.begin(); it != inputRanges.end(); ++it) {
                OfxClipInstance* clip = dynamic_cast<OfxClipInstance*>(it->first);
                assert(clip);
                if (clip) {
                    int inputNb = clip->getInputNb();
                    if (inputNb != -1) {
                        FrameRangesMap viewRangeMap;
                        viewRangeMap.insert( std::make_pair(view, it->second) );
                        ret.insert( std::make_pair(inputNb, viewRangeMap) );
                    }
                }
            }
        }
    }

    //Default is already handled by HostSupport
//    if (stat == kOfxStatReplyDefault) {
//        return EffectInstance::getFramesNeeded(time,view);

//    }
    return ret;
} // OfxEffectInstance::getFramesNeeded

void
OfxEffectInstance::getFrameRange(double *first,
                                 double *last)
{
    if ( !isEffectCreated() ) {
        // no time domain action yet (or any more): the default, which getFrameRange_public() doesn't cache (#2439)
        if (_imp->context == eContextNone) {
            // not set up yet (Node::setEffect() published it before createOfxImageEffectInstance()): no input clip, and
            // getNInputs() can't be asked yet
            *first = std::numeric_limits<int>::min();
            *last = std::numeric_limits<int>::max();
        } else {
            EffectInstance::getFrameRange(first, last);
        }

        return;
    }
    assert(_imp->context != eContextNone);
    OfxRangeD range;
    // kOfxImageEffectActionGetTimeDomain (ofxImageEffect.h, https://openfx.readthedocs.io): "Only effects instantiated
    // in the General Context can have this called on them". Natron also calls it in the reader, writer and generator
    // contexts, for the frame range to read, write or generate; the other contexts get the default below.
    OfxStatus st = kOfxStatReplyDefault;
    if ( (_imp->context == eContextGeneral) ||
         ( _imp->context == eContextReader) ||
         ( _imp->context == eContextWriter) ||
         ( _imp->context == eContextGenerator) ) {
        SET_CAN_SET_VALUE(false);
        assert(_imp->effect);

        ///Take the preferences lock so that it cannot be modified throughout the action.
        const ActionPreferencesLocker preferencesLocker(&_imp->preferencesLock);
        st = _imp->effect->getTimeDomainAction(range);
    }
    if (st == kOfxStatOK) {
        *first = range.min;
        *last = range.max;
    } else {
        // kOfxStatReplyDefault, or a failure (kOfxStatFailed, kOfxStatErrMemory, or invalid values in outArgs, which
        // HostSupport reports as kOfxStatFailed): the action gave no frame range, so the effect gets the default, never
        // uninitialised values (which getFrameRange_public() would cache, and the clips would show to plug-ins).
        // The default, in ofxImageEffect.h: "the union of all the frame ranges of the non optional input clips, -
        // infinite if there are no non optional input clips", for the General context, the only one where the action
        // is defined; Natron reads it as the connected ones, and optional inputs (e.g. Mask) don't count. "In all other the host is in strict control over the
        // temporal duration of the effect": there, every connected input counts, optional ones included.
        getUnionOfInputFrameRanges( (_imp->context == eContextGeneral) ? eFrameRangeInputsNotOptional : eFrameRangeInputsAll,
                                    first, last );
    }
} // getFrameRange

bool
OfxEffectInstance::isIdentity(double time,
                              const RenderScale & scale,
                              const RectI & renderWindow,
                              ViewIdx view,
                              double* inputTime,
                              ViewIdx* inputView,
                              int* inputNb)
{
    *inputView = view;
    if (!_imp->created) {
        *inputNb = -1;
        *inputTime = 0;

        return false;
    }

    assert(_imp->context != eContextNone);
    const std::string field = kOfxImageFieldNone; // TODO: support interlaced data
    std::string inputclip;
    OfxTime inputTimeOfx = time;


    // isIdentity may be the first action with renderscale called on any effect.
    // it may have to check for render scale support.
    SupportsEnum supportsRS = supportsRenderScaleMaybe();
    if (!isSupportedRenderScale(supportsRS, scale) ) {
        qDebug() << "isIdentity called with an unsupported RenderScale!";
        assert(false);
        throw std::logic_error("isIdentity called with an unsupported RenderScale");
    }

    unsigned int mipmapLevel = scale.toMipmapLevel();
    OfxStatus stat;
    bool inputRoDFailed = false;

    {
        SET_CAN_SET_VALUE(false);

        // an input whose RoD failed makes this effect not an identity (#1656)
        OfxClipInstance::InputRoDFailureScope inputRoDFailure;
        ClipsThreadStorageSetter clipSetter(effectInstance(),
                                            view,
                                            mipmapLevel);
        OfxRectI ofxRoI;
        ofxRoI.x1 = renderWindow.left();
        ofxRoI.x2 = renderWindow.right();
        ofxRoI.y1 = renderWindow.bottom();
        ofxRoI.y2 = renderWindow.top();

        assert(_imp->effect);

        int identityView = view;
        string identityPlane = kFnOfxImagePlaneColour;
        if (getRecursionLevel() > 1) {
            stat = _imp->effect->isIdentityAction(inputTimeOfx, field, ofxRoI, scale.toOfxPointD(), identityView, identityPlane, inputclip);
        } else {
            ///Take the preferences lock so that it cannot be modified throughout the action.
            const ActionPreferencesLocker preferencesLocker(&_imp->preferencesLock);
            stat = _imp->effect->isIdentityAction(inputTimeOfx, field, ofxRoI, scale.toOfxPointD(), identityView, identityPlane, inputclip);
        }
        if (identityView != view || identityPlane != kFnOfxImagePlaneColour) {
//#pragma message WARN("can Natron RB2-multiplane2 handle isIdentity across views and planes?")
            // Natron 2 cannot handle isIdentity across planes
            stat = kOfxStatOK;
        }
        inputRoDFailed = inputRoDFailure.failed();
    }

    assert(_imp->effect);
    if ( (stat == kOfxStatOK) && inputRoDFailed ) {
        // The plug-in got an empty RoD for an input whose RoD failed (e.g. a Read node whose file is missing, on the mask
        // of a Merge), and may be the identity of another input because of it. Not being an identity makes the request
        // pass visit the inputs in their regions of interest (see getRegionsOfInterest()), where the failing input fails
        // the render (#1602) instead of being taken as black. Not an exception: the callers of isIdentity_public() in the
        // GUI don't expect one.
        return false;
    }
    if (stat == kOfxStatOK) {
        OFX::Host::ImageEffect::ClipInstance* clip = _imp->effect->getClip(inputclip);
        if (!clip) {
            // this is a plugin-side error, don't crash
            qDebug() << "Error in OfxEffectInstance::render(): kOfxImageEffectActionIsIdentity returned an unknown clip: " << inputclip.c_str();

            return false;
        }
        OfxClipInstance* natronClip = dynamic_cast<OfxClipInstance*>(clip);
        assert(natronClip);
        if (!natronClip) {
            // coverity[dead_error_line]
            qDebug() << "Error in OfxEffectInstance::render(): kOfxImageEffectActionIsIdentity returned an unknown clip: " << inputclip.c_str();

            return false;
        }
        *inputTime = inputTimeOfx;

        if ( natronClip->isOutput() ) {
            *inputNb = -2;
        } else {
            *inputNb = natronClip->getInputNb();
        }

        return true;
    } else if (stat == kOfxStatReplyDefault) {
        return false;
    }

    return false; //< may fail if getRegionOfDefinition has failed in the plug-in code
    //throw std::runtime_error("isIdentity failed");
} // isIdentity

// OFX after 1.5.1 (openfx main, ofxCore.h): "kOfxStatUnlicensed: OfxStatus returned indicating that the plug-in is
// unlicensed". kOfxActionCreateInstance that returns it failed, and so did a render action with kOfxUnlicensedFail
// (acceptUnlicensedRender()): say why, instead of a generic error (#1142).
QString
OfxEffectInstance::unlicensedMessage() const
{
    return tr("The plug-in %1 is not licensed.").arg( QString::fromUtf8( getPluginLabel().c_str() ) );
}

namespace {
// The value of kOfxImageEffectPropBehaviourWhenUnlicensed of the render action that runs on this thread (1:
// kOfxUnlicensedContinue, 0: kOfxUnlicensedFail), -1 outside: set by UnlicensedBehaviourScope. A render action may
// render other nodes on its thread (the images it fetches), whose actions have their own scopes.
thread_local int tUnlicensedRenderContinued = -1;

// Sets tUnlicensedRenderContinued for the duration of a render action, and restores the outer value
class UnlicensedBehaviourScope
{
public:
    explicit UnlicensedBehaviourScope(bool continued)
        : _outer(tUnlicensedRenderContinued)
    {
        tUnlicensedRenderContinued = continued ? 1 : 0;
    }

    ~UnlicensedBehaviourScope()
    {
        tUnlicensedRenderContinued = _outer;
    }

    UnlicensedBehaviourScope(const UnlicensedBehaviourScope&) = delete;
    UnlicensedBehaviourScope& operator=(const UnlicensedBehaviourScope&) = delete;

private:
    const int _outer;
};
} // anonymous namespace

bool
OfxEffectInstance::isUnlicensedRenderContinuedInAction() const
{
    return (tUnlicensedRenderContinued >= 0) ? (tUnlicensedRenderContinued == 1) : isUnlicensedRenderContinuedOfRender();
}

// Natron sets kOfxImageEffectPropBehaviourWhenUnlicensed in the inArgs of kOfxImageEffectActionBeginSequenceRender
// and kOfxImageEffectActionRender (OfxImageEffectInstance::getBehaviourWhenUnlicensed()) to continued, the value that
// the action read once before it ran (isUnlicensedRenderContinuedInAction(): the preference when the render of the
// frame started, or for the BeginSequenceRender of a sequential render, when it is called), so that a change of the
// preference during the action doesn't change how its status is read. With
// kOfxUnlicensedContinue (the default), "plug-in should render an image (typically watermarked or a placeholder) and
// return kOfxStatUnlicensed, which allows the host to (for example) warn the user, or fail an offline render"
// (ofxImageEffect.h, OFX after 1.5.1): the action rendered, kOfxStatUnlicensed becomes kOfxStatOK, and the node
// remembers it, so that a render to disk downstream warns (Node::setRenderedUnlicensed(),
// DefaultScheduler::onRenderStopped()) (#1142). With kOfxUnlicensedFail, the plug-in "should return
// kOfxStatUnlicensed and may do this without any rendering, because it knows the host will fail the render": it is
// returned unchanged, a failure (unlicensedMessage()). Other statuses are returned unchanged.
static OfxStatus
acceptUnlicensedRender(OfxStatus stat,
                       Node& node,
                       bool continued)
{
    if ( (stat != kOfxStatUnlicensed) || !continued ) {
        return stat;
    }
    node.setRenderedUnlicensed();

    return kOfxStatOK;
}

StatusEnum
OfxEffectInstance::beginSequenceRender(double first,
                                       double last,
                                       double step,
                                       bool interactive,
                                       const RenderScale & scale,
                                       bool isSequentialRender,
                                       bool isRenderResponseToUserInteraction,
                                       bool draftMode,
                                       ViewIdx view,
                                       bool isOpenGLRender,
                                       void* glContextData)
{
    assert( isOpenGLRender || isSupportedRenderScale(supportsRenderScaleMaybe(), scale) );

    OfxStatus stat;
    unsigned int mipmapLevel = scale.toMipmapLevel();
    // read once: told to the plug-in, and used to read its status (acceptUnlicensedRender())
    const bool continued = isUnlicensedRenderContinuedOfRender();
    {
        ClipsThreadStorageSetter clipSetter(effectInstance(),
                                            view,
                                            mipmapLevel);

        SET_CAN_SET_VALUE(false);

        void* oglData = glContextData;

        ///Take the preferences lock so that it cannot be modified throughout the action.
        const ActionPreferencesLocker preferencesLocker(&_imp->preferencesLock);
        const UnlicensedBehaviourScope unlicensedScope(continued);
        stat = effectInstance()->beginRenderAction(first, last, step,
                                                   interactive, scale.toOfxPointD(),
                                                   isSequentialRender, isRenderResponseToUserInteraction,
                                                   isOpenGLRender, oglData, draftMode, view);
    }

    stat = acceptUnlicensedRender(stat, *getNode(), continued);
    if ( (stat != kOfxStatOK) && (stat != kOfxStatReplyDefault) ) {
        if ( (stat == kOfxStatUnlicensed) && !getNode()->hasPersistentMessage() ) {
            setPersistentMessage( eMessageTypeError, unlicensedMessage().toStdString() );
        }

        return eStatusFailed;
    }

    return eStatusOK;
}

StatusEnum
OfxEffectInstance::endSequenceRender(double first,
                                     double last,
                                     double step,
                                     bool interactive,
                                     const RenderScale & scale,
                                     bool isSequentialRender,
                                     bool isRenderResponseToUserInteraction,
                                     bool draftMode,
                                     ViewIdx view,
                                     bool isOpenGLRender,
                                     void* glContextData)
{
    assert( isOpenGLRender || isSupportedRenderScale(supportsRenderScaleMaybe(), scale) );

    OfxStatus stat;
    unsigned int mipmapLevel = scale.toMipmapLevel();
    {
        ClipsThreadStorageSetter clipSetter(effectInstance(),
                                            view,
                                            mipmapLevel);
        SET_CAN_SET_VALUE(false);

        void* oglData = glContextData;

        ///Take the preferences lock so that it cannot be modified throughout the action.
        const ActionPreferencesLocker preferencesLocker(&_imp->preferencesLock);
        stat = effectInstance()->endRenderAction(first, last, step,
                                                 interactive, scale.toOfxPointD(),
                                                 isSequentialRender, isRenderResponseToUserInteraction,
                                                 isOpenGLRender, oglData, draftMode, view);
    }

    if ( (stat != kOfxStatOK) && (stat != kOfxStatReplyDefault) ) {
        return eStatusFailed;
    }

    return eStatusOK;
}

const OfxClipInstance*
OfxEffectInstance::unconnectedRequiredClip() const
{
    const int maxInputs = getNInputs();

    for (int i = 0; i < maxInputs; ++i) {
        const OfxClipInstance* clip = getClipCorrespondingToInput(i);
        // a mask too: a mask that is not optional is required, and its checkbox can't turn it off (Node::isMaskEnabled())
        if ( clip && !clip->getConnected() && !clip->getIsOptional() ) {
            return clip;
        }
    }

    return nullptr;
}

namespace {
/// The copies of one OpenGL render action, counted by HostSupport's session: added to the total of the frame and logged
/// (NATRON_GPU_RENDER_LOG=1) when the action ends, however it does
class OpenGLTransfersLog
{
public:
    OpenGLTransfersLog(const OpenGLRenderScope& scope,
                       const std::string& node,
                       const EffectInstance::RenderActionArgs& args,
                       const OfxRectI& window)
        : _session( scope.session() )
        , _before( _session.transferCounts() )
        , _node(node)
        , _args(args)
        , _window(window)
    {
    }

    ~OpenGLTransfersLog()
    {
        const OpenGLFrameLease* const lease = OpenGLFrameLease::current();
        if (!lease) {
            return;
        }
        // (a session has several actions when several rectangles are rendered)
        OFX::Host::ImageEffect::GPUTransferCounts counts = _session.transferCounts();
        counts.uploads -= _before.uploads;
        counts.readbacks -= _before.readbacks;
        counts.reused -= _before.reused;
        counts.kept -= _before.kept;
        counts.copies -= _before.copies;
        lease->addTransfers(counts);
        try {
            logGPUTransfers( GPUApi::OpenGL, _node, _args.time, counts, lease->renderID(), _args.gpuAttempt, _ok, _window,
                             _args.mappedScale.toOfxPointD().x, _args.view );
        } catch (const std::exception&) {
            // no memory for the line
        }
    }

    void setOK() { _ok = true; }

    OpenGLTransfersLog(const OpenGLTransfersLog&) = delete;
    OpenGLTransfersLog& operator=(const OpenGLTransfersLog&) = delete;

private:
    const OFX::Host::OpenGL::RenderSession& _session;
    const OFX::Host::ImageEffect::GPUTransferCounts _before;
    const std::string _node;
    const EffectInstance::RenderActionArgs& _args;
    const OfxRectI _window;
    bool _ok = false;
};
} // anonymous namespace

StatusEnum
OfxEffectInstance::render(const RenderActionArgs& args)
{
    if (!_imp->initialized) {
        return eStatusFailed;
    }
    // "Any clip that is not optional will always be connected during a render action" (ofxImageEffect.h,
    // kOfxImageClipPropConnected). The viewer doesn't render such a tree (checkTreeCanRender()); the other renders
    // (Write nodes, previews, Python) fail here instead of calling the plug-in. Its region of definition may still be
    // the project window: the default for a general-context effect with no connected input. The failure gets an error
    // message, as the other failures of this function (#2062).
    const OfxClipInstance* unconnected = unconnectedRequiredClip();
    if (unconnected) {
        if ( !getNode()->hasPersistentMessage() ) {
            const QString label = QString::fromUtf8( unconnected->getLabel().c_str() );
            // a required mask that is connected reads unconnected when its channel is None (Node::isMaskEnabled())
            const bool maskOnNone = unconnected->getIsMask() && getInput( unconnected->getInputNb() );
            setPersistentMessage( eMessageTypeError, ( maskOnNone ?
                                                       tr("Cannot render: the required mask %1 is connected, but its channel is None.") :
                                                       tr("Cannot render: the required input %1 is not connected.") )
                                  .arg(label).toStdString() );
        }

        return eStatusFailed;
    }

    assert( !args.outputPlanes.empty() );

    const std::pair<ImagePlaneDesc, ImagePtr>& firstPlane = args.outputPlanes.front();
    OfxRectI ofxRoI;
    ofxRoI.x1 = args.roi.left();
    ofxRoI.x2 = args.roi.right();
    ofxRoI.y1 = args.roi.bottom();
    ofxRoI.y2 = args.roi.top();
    int viewsCount = getApp()->getProject()->getProjectViewsCount();
    OfxStatus stat;
    const std::string field = kOfxImageFieldNone; // TODO: support interlaced data
    bool multiPlanar = isMultiPlanar();
    std::list<std::string> ofxPlanes;
    for (std::list<std::pair<ImagePlaneDesc, ImagePtr> >::const_iterator it = args.outputPlanes.begin();
         it != args.outputPlanes.end(); ++it) {
        if (!multiPlanar) {
            // When not multi-planar, the components of the image will be the colorplane
            ofxPlanes.push_back(ImagePlaneDesc::mapPlaneToOFXPlaneString(it->second->getComponents()));
        } else {
            ofxPlanes.push_back(ImagePlaneDesc::mapPlaneToOFXPlaneString(it->first));
        }
    }

    ///before calling render, set the render scale thread storage for each clip
# ifdef DEBUG
    {
        // check the dimensions of output images
        const RectI & dstBounds = firstPlane.second->getBounds();
        const RectD & dstRodCanonical = firstPlane.second->getRoD();
        const RectI dstRod = dstRodCanonical.toPixelEnclosing( args.mappedScale, firstPlane.second->getPixelAspectRatio() );

        if ( !supportsTiles() && !isDuringPaintStrokeCreationThreadLocal() ) {
            // http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxImageEffectPropSupportsTiles
            //  If a clip or plugin does not support tiled images, then the host should supply full RoD images to the effect whenever it fetches one.
            assert(dstRod.x1 == dstBounds.x1);
            assert(dstRod.x2 == dstBounds.x2);
            assert(dstRod.y1 == dstBounds.y1);
            assert(dstRod.y2 == dstBounds.y2);
        }
        if ( !supportsMultiResolution() ) {
            // http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxImageEffectPropSupportsMultiResolution
            //   Multiple resolution images mean...
            //    input and output images can be of any size
            //    input and output images can be offset from the origin
            // Commented-out: Some Furnace plug-ins from The Foundry (e.g F_Steadiness) are not supporting multi-resolution but actually produce an output
            // with a RoD different from the input
            /* assert(dstRod.x1 == 0);
               assert(dstRod.y1 == 0);*/
        }
    }
# endif // DEBUG
    {
        SET_CAN_SET_VALUE(false);
        assert(_imp->effect);

        RenderThreadStorageSetter clipSetter(effectInstance(),
                                             args.view,
                                             args.originalScale.toMipmapLevel(),
                                             firstPlane.first,
                                             args.inputImages);
        void* oglData = args.glContextData;

        // Take the preferences lock so that they can't be modified throughout the action, from before the first fetch
        // of the output image (the OpenGL and buffer API renders below); only tried upstream of an OpenGL action
        // (ActionPreferencesLocker).
        const ActionPreferencesLocker preferencesLocker(&_imp->preferencesLock);
        // renderRoI() allocated the output planes with the clip preferences of that time, before it rendered the
        // inputs; the main thread may have refreshed them since (onMetadataRefreshed(): a Read node whose file was
        // set while a preview of it was being rendered). The plug-in would then fetch an output image whose
        // components are not those of the output clip (OfxClipInstance::getOutputImageInternal()): fail the
        // action without calling the plug-in. The refresh of the preferences changed the node, which renders again.
        if (!multiPlanar) {
            ImagePlaneDesc clipPlane, pairedPlane;
            ImagePlaneDesc::mapOFXComponentsTypeStringToPlanes(_imp->outputClip->getComponents(),
                                                               &clipPlane, &pairedPlane);
            for (std::list<std::pair<ImagePlaneDesc, ImagePtr> >::const_iterator it = args.outputPlanes.begin();
                 it != args.outputPlanes.end(); ++it) {
                if ( clipPlane.getNumComponents() != (int)it->second->getComponentsCount() ) {
                    qDebug() << getScriptName_mt_safe().c_str()
                             << "render: the output clip preferences changed after the render was planned ("
                             << it->second->getComponentsCount() << "components instead of"
                             << clipPlane.getNumComponents() << ")";

                    return eStatusFailed;
                }
            }
        }

        // An OpenGL render: the output image of this action is HostSupport's render target, read back after the
        // action (RenderSession), and the inputs are uploaded by clipLoadTexture (OfxClipInstance::loadTexture())
        OpenGLRenderScope* glScope = args.useOpenGL ? OpenGLRenderScope::current() : nullptr;
        // the output image of an OpenGL render, released when the action ends, also on an exception
        ImageReference glOutput;
        bool keepGLOutput = false; // it stays on the GPU (GPUChain.h)
        std::optional<OpenGLTransfersLog> glTransfers;
        if (args.useOpenGL) {
            assert( glScope && glScope->ok() );
            glOutput.reset( ( glScope && glScope->ok() ) ? _imp->outputClip->getImage( (OfxTime)args.time, nullptr ) : nullptr );
            if (!glOutput) {
                return eStatusFailed;
            }
            glTransfers.emplace( *glScope, getNode()->getFullyQualifiedName(), args, ofxRoI );
            try {
                glScope->setOutput( *glOutput, ofxRoI, getNode()->isGLFinishRequiredBeforeRender() );
                if ( !firstPlane.second->isRAMValid() && !glScope->session().canKeepOutput() ) {
                    // renderRoI() wants the output to stay on the GPU (GPUChain.h), but the plug-in renders in a texture of
                    // another depth (kOfxOpenGLPropPixelDepth): read back to RAM
                    firstPlane.second->allocateRAM();
                    ImageReference inRAM( _imp->outputClip->getImage( (OfxTime)args.time, nullptr ) );
                    if (!inRAM) {
                        return eStatusFailed;
                    }
                    glScope->setOutput(*inRAM, ofxRoI, false);
                    glOutput = std::move(inRAM);
                }
                keepGLOutput = !firstPlane.second->isRAMValid();
            } catch (const std::exception& e) {
                // the output texture can't be created (out of OpenGL memory, even without the context's idle
                // textures, or no texture format for the output image, e.g. two components): render again without
                // OpenGL (#1945)
                qDebug() << getScriptName_mt_safe().c_str() << "OpenGL render:" << e.what() << "- rendering on the CPU";

                return eStatusOutOfMemory;
            }
        }

        // A render with a buffer API (OpenCL, Metal, CUDA): the session of this action (opened by renderRoI(), see
        // GPURenderSession) takes the host's output image, gives the plug-in the API's images, and copies the render
        // window back after the action
        GPURenderSession* gpuSession = args.useOpenGL ? nullptr : GPURenderSessionThread::find(*_imp->effect);
        if (gpuSession) {
            OFX::Host::ImageEffect::Image* cpuOutput = nullptr;
            {
                // the host's image, not the session's
                const GPURenderSessionThread::CPUImages cpuImages(*_imp->effect);
                cpuOutput = _imp->outputClip->getImage( (OfxTime)args.time, nullptr );
            }
            if (!cpuOutput) {
                return eStatusFailed;
            }
            // (the session takes the reference to cpuOutput, also when it throws: GPURenderSession::setOutputKept())
            QString why = QString::fromUtf8("no output image");
            try {
                if ( gpuSession->setOutput(*_imp->outputClip, cpuOutput, ofxRoI) ) {
                    why.clear();
                }
            } catch (const std::exception& e) {
                // no host memory for its copy (a std::bad_alloc), as OpenGL's setOutput() above
                why = QString::fromUtf8( e.what() );
            }
            if ( !why.isEmpty() ) {
                // out of GPU or host memory, or no API image for the output: render again without the API
                qDebug() << getScriptName_mt_safe().c_str() << gpuApiName( gpuSession->api() ) << "render:"
                         << qUtf8Printable(why) << "- rendering without it";

                return eStatusOutOfMemory;
            }
        }

        // read once: told to the plug-in, and used to read its status (acceptUnlicensedRender())
        const bool continued = isUnlicensedRenderContinuedOfRender();
        const UnlicensedBehaviourScope unlicensedScope(continued);
        stat = _imp->effect->renderAction( (OfxTime)args.time,
                                           field,
                                           ofxRoI,
                                           args.mappedScale.toOfxPointD(),
                                           args.isSequentialRender,
                                           args.isRenderResponseToUserInteraction,
                                           args.useOpenGL,
                                           oglData,
                                           args.draftMode,
                                           args.view,
                                           viewsCount,
                                           ofxPlanes );
        stat = acceptUnlicensedRender(stat, *getNode(), continued);
        if ( keepGLOutput && firstPlane.second->isRAMValid() ) {
            // the plug-in asked for it with clipGetImage (OfxClipInstance::getOutputImageInternal())
            firstPlane.second->releaseRAM();
        }
        if (glOutput) {
            if ( glScope->session().inputFailed() || glScope->contextLost() ) {
                // An input couldn't be given as a texture (#1945), or the context was lost after a fetch: render again
                // without OpenGL, whatever the action returned (the plug-in rendered with a black input)
                setThreadLocalGPUInputFailed();
            } else if (stat == kOfxStatOK) {
                try {
                    if (!keepGLOutput) {
                        glScope->session().readOutput();
                    } else {
                        // the next node reads it on the GPU
                        const Image::GPUImagePtr kept = glScope->session().keepOutput();
                        if (!kept) {
                            throw std::runtime_error( glScope->session().failure() );
                        }
                        firstPlane.second->setGPUImage( kept, getNode()->getEffectInstance(), args.fixNaNs );
                        OpenGLFrameLease::current()->imageKept(kept);
                    }
                    glTransfers->setOK();
                    // NATRON_GPU_RENDER_LOG=1 or NATRON_OPENGL_RENDER_LOG=1: a line per OpenGL render action, to check
                    // that a render used OpenGL (e.g. NatronRenderer on Natron-Tests' GPU projects)
                    logGPURender( GPUApi::OpenGL, getScriptName_mt_safe(), args.time, glScope->session().context().info().renderer );
                } catch (const std::exception& e) {
                    qDebug() << getScriptName_mt_safe().c_str() << "OpenGL render:" << e.what() << "- rendering on the CPU";
                    stat = kOfxStatErrMemory;
                }
            }
        }
        if (gpuSession) {
            if ( gpuSession->failed() ) {
                // an image couldn't be copied to or from the API: render again without it, whatever the action
                // returned
                setThreadLocalGPUInputFailed();
            } else if (stat == kOfxStatOK) {
                if ( gpuSession->readOutput() ) {
                    logGPURender( gpuSession->api(), getScriptName_mt_safe(), args.time, gpuSession->deviceName() );
                } else {
                    stat = kOfxStatErrMemory;
                }
            }
        }
        if ( gpuSession && ( (stat == kOfxStatGPURenderFailed) || (stat == kOfxStatGPUOutOfMemory) || (stat == kOfxStatErrMemory) ) ) {
            // the buffer APIs' failures, as OpenGL's below (HostSupport's <API>::gpuFailed()): render again without the
            // API (the next one, or the CPU); out of memory, the device's idle memory is given back too
            if (stat != kOfxStatGPURenderFailed) {
                gpuSession->setOutOfMemory();
            }

            return eStatusOutOfMemory;
        }
    }

    if ( args.useOpenGL && ( (stat == kOfxStatGPURenderFailed) || (stat == kOfxStatGPUOutOfMemory) || (stat == kOfxStatErrMemory) ) ) {
        // ofxGPURender.h: "If a plug-in returns kOfxStatGLRenderFailed, the host should retry the render with
        // OpenGL rendering disabled. If a plug-in returns kOfxStatGLOutOfMemory, the host may choose to free
        // resources on the GPU and retry the OpenGL render, rather than immediately falling back to CPU
        // rendering." kOfxStatErrMemory is what a plug-in returns when clipLoadTexture runs out of OpenGL
        // memory: "The plug-in should abort the GL render and return kOfxStatErrMemory, after which the host
        // can decide to retry the operation with CPU based processing" (#1945). eStatusOutOfMemory makes
        // renderRoI() render again on the CPU, if the plug-in can. Out of memory, the idle textures of the render's
        // context are given back too, when its session has given back its own (OpenGLRenderScope::setOutOfMemory()),
        // as the buffer APIs' idle memory (GPURenderSession::setOutOfMemory()).
        if (stat != kOfxStatGPURenderFailed) {
            if ( OpenGLRenderScope * scope = OpenGLRenderScope::current() ) {
                scope->setOutOfMemory();
            }
        }

        return eStatusOutOfMemory;
    }
    if (stat == kOfxStatOK) {
        return eStatusOK;
    }
    // A failed render gets an error message, unless the plug-in posted one ("kOfxStatFailed, something
    // wrong, but no error code appropriate, plugin to post message", ofxImageEffect.h) (#2062). In
    // background mode (NatronRenderer), nodes store no persistent message (Node::setPersistentMessage()
    // only prints it), and the plug-in may also have used the non-persistent message(): the generic line
    // may then follow the plug-in's own message. A fetch refused upstream of a GPU render action (#1998), or an input
    // that needs OpenGL and got no context for this render (#1984), is not this plug-in's failure: no message then.
    if ( !getNode()->hasPersistentMessage() && !isUpstreamOfRefusedGPUWait() &&
         !OpenGLFrameLease::neededRenderGotNoContext() ) {
        QString err;
        if (stat == kOfxStatErrImageFormat) {
            err = tr("Bad image format was supplied by %1.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) );
        } else if (stat == kOfxStatUnlicensed) {
            // with kOfxUnlicensedFail (acceptUnlicensedRender())
            err = unlicensedMessage();
        } else if (stat == kOfxStatErrMemory) {
            err = tr("Out of memory!");
        } else if ( !aborted() ) {
            // A plug-in may stop a render that the host aborted (abort() returns "1 if the effect should
            // abort whatever processing it is doing", ofxImageEffect.h) with kOfxStatFailed: not an error.
            err = tr("Unknown failure reason.");
        }
        if ( !err.isEmpty() ) {
            setPersistentMessage( eMessageTypeError, err.toStdString() );
        }
    }

    return eStatusFailed;
} // render

bool
OfxEffectInstance::supportsMultipleClipPARs() const
{
    return _imp->supportsMultipleClipPARs;
}

bool
OfxEffectInstance::supportsMultipleClipDepths() const
{
    return _imp->supportsMultipleClipDepths;
}

RenderSafetyEnum
OfxEffectInstance::renderThreadSafety() const
{
    if (!_imp->effect) {
        return eRenderSafetyUnsafe;
    }
    {
        QReadLocker readL(&_imp->renderSafetyLock);
        if (_imp->wasRenderSafetySet) {
            return _imp->renderSafety;
        }
    }
    {
        QWriteLocker writeL(&_imp->renderSafetyLock);
        assert(_imp->effect);

        const std::string & safety = _imp->effect->getRenderThreadSafety();
        if (safety == kOfxImageEffectRenderUnsafe) {
            _imp->renderSafety =  eRenderSafetyUnsafe;
        } else if (safety == kOfxImageEffectRenderInstanceSafe) {
            _imp->renderSafety = eRenderSafetyInstanceSafe;
        } else if (safety == kOfxImageEffectRenderFullySafe) {
            if ( _imp->effect->getHostFrameThreading() ) {
                _imp->renderSafety =  eRenderSafetyFullySafeFrame;
            } else {
                _imp->renderSafety =  eRenderSafetyFullySafe;
            }
        } else {
            qDebug() << "Unknown thread safety level: " << safety.c_str();
            _imp->renderSafety =  eRenderSafetyUnsafe;
        }
        _imp->wasRenderSafetySet = true;

        return _imp->renderSafety;
    }
}

const std::string &
OfxEffectInstance::getShortLabel() const
{
    return effectInstance()->getShortLabel();
}

void
OfxEffectInstance::initializeOverlayInteract()
{
    tryInitializeOverlayInteracts();
}

bool
OfxEffectInstance::canHandleRenderScaleForOverlays() const
{
    return _imp->overlaysCanHandleRenderScale;
}

void
OfxEffectInstance::drawOverlay(double time,
                               const RenderScale & renderScale,
                               ViewIdx view)
{
    if (!_imp->initialized) {
        return;
    }
    if (_imp->overlayInteract) {
        SET_CAN_SET_VALUE(false);
        _imp->overlayInteract->setKeyModifiersFromViewport();
        _imp->overlayInteract->drawAction(time, renderScale.toOfxPointD(), view, _imp->overlayInteract->hasColorPicker() ? &_imp->overlayInteract->getLastColorPickerColor() : /*colourPicker=*/0);
    }
}

void
OfxEffectInstance::setCurrentViewportForOverlays(OverlaySupport* viewport)
{
    if (_imp->overlayInteract) {
        _imp->overlayInteract->setCallingViewport(viewport);
    }
}

void
OfxEffectInstance::redrawOverlayInteractIfNeeded()
{
    // The redraw that parameter changes asked for (EffectInstance::onKnobValueChanged_public()). Its status is not the
    // action's, which tells whether the interact trapped the event (OFX: kOfxStatReplyDefault, "the action was not
    // trapped and the host can deal with it if it wants"): a key that is not trapped, e.g. K in the viewer just after a
    // parameter change, must still reach the viewer (#2435).
    if ( (getRecursionLevel() == 1) && checkIfOverlayRedrawNeeded() ) {
        OfxStatus stat = _imp->overlayInteract->redraw();
        assert(stat == kOfxStatOK || stat == kOfxStatReplyDefault);
        Q_UNUSED(stat);
    }
}

bool
OfxEffectInstance::onOverlayPenDown(double time,
                                    const RenderScale & renderScale,
                                    ViewIdx view,
                                    const QPointF & viewportPos,
                                    const QPointF & pos,
                                    double pressure,
                                    double /*timestamp*/,
                                    PenType /*pen*/,
                                    KeyboardModifiers modifiers)
{
    if (!_imp->initialized) {
        return false;
    }
    if (_imp->overlayInteract) {
        OfxPointD penPos;
        penPos.x = pos.x();
        penPos.y = pos.y();
        // the viewer gives widget coordinates: kOfxInteractPropPenViewportPosition has its origin at the
        // bottom left
        OfxPointI penPosViewport = _imp->overlayInteract->toPenViewportPosition(viewportPos);

        SET_CAN_SET_VALUE(true);

        _imp->overlayInteract->setKeyModifiers(modifiers);
        OfxStatus stat;
        {
            // the parameters that the plug-in sets are evaluated once the action has returned, as in the
            // instance-changed actions (see EffectInstance::onKnobValueChanged_public(), #2102, #2479)
            const KnobChanges_RAII changes( knobsHolderOf(this) );
            stat = _imp->overlayInteract->penDownAction(time, renderScale.toOfxPointD(), view, _imp->overlayInteract->hasColorPicker() ? &_imp->overlayInteract->getLastColorPickerColor() : /*colourPicker=*/0, penPos, penPosViewport, pressure);
        }


        redrawOverlayInteractIfNeeded();

        if (stat == kOfxStatOK) {
            _imp->penDown = true;

            return true;
        }
    }

    return false;
}

bool
OfxEffectInstance::onOverlayPenMotion(double time,
                                      const RenderScale & renderScale,
                                      ViewIdx view,
                                      const QPointF & viewportPos,
                                      const QPointF & pos,
                                      double pressure,
                                      double /*timestamp*/,
                                      KeyboardModifiers modifiers)
{
    if (!_imp->initialized) {
        return false;
    }
    if (_imp->overlayInteract) {
        OfxPointD penPos;
        penPos.x = pos.x();
        penPos.y = pos.y();
        // the viewer gives widget coordinates: kOfxInteractPropPenViewportPosition has its origin at the
        // bottom left
        OfxPointI penPosViewport = _imp->overlayInteract->toPenViewportPosition(viewportPos);
        OfxStatus stat;

        SET_CAN_SET_VALUE(true);
        _imp->overlayInteract->setKeyModifiers(modifiers);
        {
            // what the plug-in sets is evaluated once the action has returned (see onOverlayPenDown())
            const KnobChanges_RAII changes( knobsHolderOf(this) );
            stat = _imp->overlayInteract->penMotionAction(time, renderScale.toOfxPointD(), view, _imp->overlayInteract->hasColorPicker() ? &_imp->overlayInteract->getLastColorPickerColor() : /*colourPicker=*/0, penPos, penPosViewport, pressure);
        }

        redrawOverlayInteractIfNeeded();

        if (stat == kOfxStatOK) {
            return true;
        }
    }

    return false;
}

bool
OfxEffectInstance::onOverlayPenUp(double time,
                                  const RenderScale & renderScale,
                                  ViewIdx view,
                                  const QPointF & viewportPos,
                                  const QPointF & pos,
                                  double pressure,
                                  double /*timestamp*/,
                                  KeyboardModifiers modifiers)
{
    if (!_imp->initialized) {
        return false;
    }
    if (_imp->overlayInteract) {
        OfxPointD penPos;
        penPos.x = pos.x();
        penPos.y = pos.y();
        // the viewer gives widget coordinates: kOfxInteractPropPenViewportPosition has its origin at the
        // bottom left
        OfxPointI penPosViewport = _imp->overlayInteract->toPenViewportPosition(viewportPos);

        SET_CAN_SET_VALUE(true);
        _imp->overlayInteract->setKeyModifiers(modifiers);
        OfxStatus stat;
        {
            // what the plug-in sets is evaluated once the action has returned (see onOverlayPenDown())
            const KnobChanges_RAII changes( knobsHolderOf(this) );
            stat = _imp->overlayInteract->penUpAction(time, renderScale.toOfxPointD(), view, _imp->overlayInteract->hasColorPicker() ? &_imp->overlayInteract->getLastColorPickerColor() : /*colourPicker=*/0, penPos, penPosViewport, pressure);
        }

        redrawOverlayInteractIfNeeded();

        if (stat == kOfxStatOK) {
            _imp->penDown = false;

            return true;
        }
    }

    return false;
}

// keyModifiersAfterKeyEvent() (OfxOverlayInteract.cpp): in the key actions of a modifier key,
// kOfxInteractPropKeyModifiers holds the state after the event (proposed OFX 1.6, ofxInteract.h).
bool
OfxEffectInstance::onOverlayKeyDown(double time,
                                    const RenderScale & renderScale,
                                    ViewIdx view,
                                    Key key,
                                    KeyboardModifiers modifiers,
                                    const QString& keyText)
{
    if (!_imp->initialized) {
        return false;;
    }
    if (_imp->overlayInteract) {
        QByteArray keyStr = OfxOverlayInteract::keyStringFromText(keyText);
        SET_CAN_SET_VALUE(true);
        _imp->overlayInteract->setKeyModifiers( keyModifiersAfterKeyEvent(key, modifiers, true) );
        OfxStatus stat;
        {
            // what the plug-in sets is evaluated once the action has returned (see onOverlayPenDown())
            const KnobChanges_RAII changes( knobsHolderOf(this) );
            stat = _imp->overlayInteract->keyDownAction( time, renderScale.toOfxPointD(), view, _imp->overlayInteract->hasColorPicker() ? &_imp->overlayInteract->getLastColorPickerColor() : /*colourPicker=*/0, (int)key, keyStr.data() );
        }

        redrawOverlayInteractIfNeeded();

        if (stat == kOfxStatOK) {
            return true;
        }
    }

    return false;
}

bool
OfxEffectInstance::onOverlayKeyUp(double time,
                                  const RenderScale & renderScale,
                                  ViewIdx view,
                                  Key key,
                                  KeyboardModifiers modifiers,
                                  const QString& keyText)
{
    if (!_imp->initialized) {
        return false;
    }
    if (_imp->overlayInteract) {
        QByteArray keyStr = OfxOverlayInteract::keyStringFromText(keyText);
        SET_CAN_SET_VALUE(true);
        _imp->overlayInteract->setKeyModifiers( keyModifiersAfterKeyEvent(key, modifiers, false) );
        OfxStatus stat;
        {
            // what the plug-in sets is evaluated once the action has returned (see onOverlayPenDown())
            const KnobChanges_RAII changes( knobsHolderOf(this) );
            stat = _imp->overlayInteract->keyUpAction( time, renderScale.toOfxPointD(), view, _imp->overlayInteract->hasColorPicker() ? &_imp->overlayInteract->getLastColorPickerColor() : /*colourPicker=*/0, (int)key, keyStr.data() );
        }

        redrawOverlayInteractIfNeeded();

        //assert(stat == kOfxStatOK || stat == kOfxStatReplyDefault);
        if (stat == kOfxStatOK) {
            return true;
        }
        ;
    }

    return false;
}

bool
OfxEffectInstance::onOverlayKeyRepeat(double time,
                                      const RenderScale & renderScale,
                                      ViewIdx view,
                                      Key key,
                                      KeyboardModifiers modifiers,
                                      const QString& keyText)
{
    if (!_imp->initialized) {
        return false;
    }
    if (_imp->overlayInteract) {
        QByteArray keyStr = OfxOverlayInteract::keyStringFromText(keyText);

        SET_CAN_SET_VALUE(true);
        _imp->overlayInteract->setKeyModifiers( keyModifiersAfterKeyEvent(key, modifiers, true) );
        OfxStatus stat;
        {
            // what the plug-in sets is evaluated once the action has returned (see onOverlayPenDown())
            const KnobChanges_RAII changes( knobsHolderOf(this) );
            stat = _imp->overlayInteract->keyRepeatAction( time, renderScale.toOfxPointD(), view, _imp->overlayInteract->hasColorPicker() ? &_imp->overlayInteract->getLastColorPickerColor() : /*colourPicker=*/0, (int)key, keyStr.data() );
        }

        redrawOverlayInteractIfNeeded();

        if (stat == kOfxStatOK) {
            return true;
        }
    }

    return false;
}

bool
OfxEffectInstance::onOverlayFocusGained(double time,
                                        const RenderScale & renderScale,
                                        ViewIdx view)
{
    if (!_imp->initialized) {
        return false;
    }
    if (_imp->overlayInteract) {
        OfxStatus stat;
        SET_CAN_SET_VALUE(true);
        _imp->overlayInteract->setKeyModifiersFromViewport();
        {
            // what the plug-in sets is evaluated once the action has returned (see onOverlayPenDown())
            const KnobChanges_RAII changes( knobsHolderOf(this) );
            stat = _imp->overlayInteract->gainFocusAction(time, renderScale.toOfxPointD(), view, _imp->overlayInteract->hasColorPicker() ? &_imp->overlayInteract->getLastColorPickerColor() : /*colourPicker=*/0);
        }
        if (stat == kOfxStatOK) {
            return true;
        }
    }

    return false;
}

bool
OfxEffectInstance::onOverlayFocusLost(double time,
                                      const RenderScale & renderScale,
                                      ViewIdx view)
{
    if (!_imp->initialized) {
        return false;
    }
    if (_imp->overlayInteract) {
        OfxStatus stat;
        SET_CAN_SET_VALUE(true);
        _imp->overlayInteract->setKeyModifiersFromViewport();
        {
            // what the plug-in sets is evaluated once the action has returned (see onOverlayPenDown())
            const KnobChanges_RAII changes( knobsHolderOf(this) );
            stat = _imp->overlayInteract->loseFocusAction(time, renderScale.toOfxPointD(), view, _imp->overlayInteract->hasColorPicker() ? &_imp->overlayInteract->getLastColorPickerColor() : /*colourPicker=*/0);
        }
        if (stat == kOfxStatOK) {
            return true;
        }
    }

    return false;
}

bool
OfxEffectInstance::hasOverlay() const
{
    return _imp->overlayInteract != NULL;
}

bool
OfxEffectInstance::getOverlayCursor(CursorEnum* cursor,
                                    std::string* customImage,
                                    int* hotSpotX,
                                    int* hotSpotY) const
{
#ifdef OFX_EXTENSIONS_NATRON
    if (!_imp->overlayInteract) {
        return false;
    }
    std::string ofxCursor, image;
    int hx = 0, hy = 0;
    _imp->overlayInteract->getCursor(ofxCursor, image, hx, hy);
    if (ofxCursor == kOfxInteractCursorCustom) {
        if ( image.empty() ) {
            return false;
        }
        *cursor = eCursorDefault;
        *customImage = image;
        *hotSpotX = hx;
        *hotSpotY = hy;

        return true;
    }
    CursorEnum c;
    // "An unsupported value should be displayed as kOfxInteractCursorDefault"
    if ( !OfxImageEffectInstance::ofxCursorToNatronCursor(ofxCursor, &c) || (c == eCursorDefault) ) {
        return false;
    }
    *cursor = c;
    customImage->clear();
    *hotSpotX = *hotSpotY = 0;

    return true;
#else
    Q_UNUSED(cursor);
    Q_UNUSED(customImage);
    Q_UNUSED(hotSpotX);
    Q_UNUSED(hotSpotY);

    return false;
#endif
}

void
OfxEffectInstance::redrawOverlayInteract()
{
    assert(_imp->overlayInteract);
    OfxStatus st = _imp->overlayInteract->redraw();
    Q_UNUSED(st);
}

std::string
OfxEffectInstance::natronValueChangedReasonToOfxValueChangedReason(ValueChangedReasonEnum reason)
{
    switch (reason) {
    case eValueChangedReasonUserEdited:
    case eValueChangedReasonNatronGuiEdited:
    case eValueChangedReasonSlaveRefresh:
    case eValueChangedReasonRestoreDefault:
    case eValueChangedReasonNatronInternalEdited:

        return kOfxChangeUserEdited;
    case eValueChangedReasonPluginEdited:

        return kOfxChangePluginEdited;
    case eValueChangedReasonTimeChanged:

        return kOfxChangeTime;
    default:
        assert(false);         // all Natron reasons should be processed
        return "";
    }
}

class OfxUndoCommand : public UndoCommand
{
    KnobStringWPtr _textKnob;
    KnobBoolWPtr _stateKnob;
public:

    OfxUndoCommand(const KnobStringPtr& textKnob, const KnobBoolPtr &stateKnob)
    : _textKnob(textKnob)
    , _stateKnob(stateKnob)
    {
        setText(textKnob->getValue());
        stateKnob->blockValueChanges();
        stateKnob->setValue(true);
        stateKnob->unblockValueChanges();
    }

    virtual ~OfxUndoCommand()
    {

    }

    /**
     * @brief Called to redo the action
     **/
    virtual void redo() OVERRIDE FINAL
    {
        KnobBoolPtr state = _stateKnob.lock();
        bool currentValue = state->getValue();
        assert(!currentValue);
        state->setValue(true);
        if (currentValue) {
            state->evaluateValueChange(0, 0, ViewSpec(0), eValueChangedReasonUserEdited);
        }
    }

    /**
     * @brief Called to undo the action
     **/
    virtual void undo() OVERRIDE FINAL
    {
        KnobBoolPtr state = _stateKnob.lock();
        bool currentValue = state->getValue();
        assert(currentValue);
        state->setValue(false);
        if (!currentValue) {
            state->evaluateValueChange(0, 0, ViewSpec(0), eValueChangedReasonUserEdited);
        }
    }
    

};

bool
OfxEffectInstance::knobChanged(KnobI* k,
                               ValueChangedReasonEnum reason,
                               ViewSpec view,
                               double time,
                               bool /*originatedFromMainThread*/)
{
    assert(k);
    if (!k) {
        throw std::logic_error(__func__);
    }
    if (!_imp->initialized) {
        return false;
    }

    {
        KnobStringPtr undoRedoText = _imp->undoRedoTextKnob.lock();
        if (k == undoRedoText.get()) {
            KnobBoolPtr undoRedoState = _imp->undoRedoStateKnob.lock();
            assert(undoRedoState);

            if (undoRedoState && reason == eValueChangedReasonPluginEdited) {
                UndoCommandPtr cmd = std::make_shared<OfxUndoCommand>(undoRedoText, undoRedoState);
                pushUndoCommand(cmd);
                return true;
            }
        }

    }
    std::string ofxReason = natronValueChangedReasonToOfxValueChangedReason(reason);
    assert( !ofxReason.empty() ); // crashes when resetting to defaults
    RenderScale renderScale  = getOverlayInteractRenderScale();
    OfxStatus stat = kOfxStatOK;
    int recursionLevel = getRecursionLevel();

    OfxImageEffectInstance* effect = effectInstance();
    assert(effect);
    if (!effect) {
        throw std::logic_error(__func__);
    }
    // assert(!view.isAll() && !view.isCurrent());
    const ViewIdx v = ( view.isAll() || view.isCurrent() ) ? ViewIdx(0) : ViewIdx(view);
    // paramInstanceChangedAction() fails without calling the plug-in if the parameter doesn't exist or the time is NaN: no
    // bracket then (a bracket has at least one kOfxActionInstanceChanged)
    const bool callsPlugin = effect->getParam( k->getOriginalName() ) && !OFX::IsNaN(time);
    // the control points that the action sets: one change of each parametric param, after the action
    std::unique_ptr<ParametricChanges_RAII> parametricChanges;
    if (callsPlugin) {
        parametricChanges = std::make_unique<ParametricChanges_RAII>( getParametricKnobs() );
    }
    if (recursionLevel == 1) {
        SET_CAN_SET_VALUE(true);
        ClipsThreadStorageSetter clipSetter( effect,
                                             v,
                                             renderScale.toMipmapLevel() );

        ///This action as all the overlay interacts actions can trigger recursive actions, such as
        ///getClipPreferences() so we don't take the clips preferences lock for read here otherwise we would
        ///create a deadlock. This code then assumes that the instance changed action of the plug-in doesn't require
        ///the clip preferences to stay the same throughout the action.
        std::unique_ptr<InstanceChangedBracket_RAII> bracket;
        if (callsPlugin) {
            bracket.reset( new InstanceChangedBracket_RAII( this, ofxReason, v, renderScale.toMipmapLevel() ) );
        }
        stat = effect->paramInstanceChangedAction(k->getOriginalName(), ofxReason, (OfxTime)time, renderScale.toOfxPointD());
    } else {
        ///This action as all the overlay interacts actions can trigger recursive actions, such as
        ///getClipPreferences() so we don't take the clips preferences lock for read here otherwise we would
        ///create a deadlock. This code then assumes that the instance changed action of the plug-in doesn't require
        ///the clip preferences to stay the same throughout the action.
        std::unique_ptr<InstanceChangedBracket_RAII> bracket;
        if (callsPlugin) {
            bracket.reset( new InstanceChangedBracket_RAII( this, ofxReason, v, renderScale.toMipmapLevel() ) );
        }
        stat = effect->paramInstanceChangedAction(k->getOriginalName(), ofxReason, (OfxTime)time, renderScale.toOfxPointD());
    }
    // the changes of the parametric params during the action, reported after it
    if (parametricChanges) {
        parametricChanges->end();
    }

    if ( (stat != kOfxStatOK) && (stat != kOfxStatReplyDefault) ) {
        return false;
    }
    Q_UNUSED(stat);

    return true;
} // knobChanged

void
OfxEffectInstance::beginKnobsValuesChanged(ValueChangedReasonEnum reason)
{
    // A group of value changes (see KnobHolder::endChanges()): kOfxActionBeginInstanceChanged is only sent before the
    // first kOfxActionInstanceChanged of the group, if there is one (see InstanceChangedBracket_RAII).
    assert( QThread::currentThread() == qApp->thread() );
    OfxEffectInstancePrivate::InstanceChangedBracket group = { natronValueChangedReasonToOfxValueChangedReason(reason), true, false, ViewIdx(0), 0 };
    _imp->instanceChangedBrackets.push_back(group);
}

void
OfxEffectInstance::endKnobsValuesChanged(ValueChangedReasonEnum /*reason*/)
{
    assert( QThread::currentThread() == qApp->thread() );
    std::vector<OfxEffectInstancePrivate::InstanceChangedBracket>& brackets = _imp->instanceChangedBrackets;
    assert( !brackets.empty() && brackets.back().isGroup );
    if ( brackets.empty() || !brackets.back().isGroup ) {
        return;
    }
    OfxEffectInstancePrivate::InstanceChangedBracket group = brackets.back();
    brackets.pop_back();
    if (group.begun) {
        SET_CAN_SET_VALUE(true);
        // the clips thread storage of the actions of the group
        ClipsThreadStorageSetter clipSetter(effectInstance(), group.view, group.mipmapLevel);
        ///This action as all the overlay interacts actions can trigger recursive actions, such as
        ///getClipPreferences() so we don't take the clips preferences lock for read here otherwise we would
        ///create a deadlock. This code then assumes that the instance changed action of the plug-in doesn't require
        ///the clip preferences to stay the same throughout the action.
        ignore_result( effectInstance()->endInstanceChangedAction(group.reason) );
    }
}

void
OfxEffectInstance::purgeCaches()
{
    // The kOfxActionPurgeCaches is an action that may be passed to a plug-in instance from time to time in low memory situations. Instances receiving this action should destroy any data structures they may have and release the associated memory, they can later reconstruct this from the effect's parameter set and associated information. http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxActionPurgeCaches
    OfxStatus stat;
    {
        SET_CAN_SET_VALUE(false);
        assert(_imp->effect);

        ///Take the preferences lock so that it cannot be modified throughout the action.
        QReadLocker preferencesLocker(&_imp->preferencesLock);
        assert(_imp->effect);
        // "kOfxStatOK, kOfxStatReplyDefault, kOfxStatErrFatal, kOfxStatFailed" (ofxCore.h, kOfxActionPurgeCaches):
        // all four are legal, and there is nothing to undo after a failure ("the plugin should post a message").
        stat =  _imp->effect->purgeCachesAction();
    }
    // The kOfxActionSyncPrivateData action is called when a plugin should synchronise any private data structures to its parameter set. This generally occurs when an effect is about to be saved or copied, but it could occur in other situations as well. http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxActionSyncPrivateData

    {
        RECURSIVE_ACTION();
        SET_CAN_SET_VALUE(true);
        assert(_imp->effect);
        // what the plug-in sets is evaluated once the action has returned (see onSyncPrivateDataRequested())
        KnobChanges_RAII changes( knobsHolderOf(this) );

        ///This action as all the overlay interacts actions can trigger recursive actions, such as
        ///getClipPreferences() so we don't take the clips preferences lock for read here otherwise we would
        ///create a deadlock. This code then assumes that the instance changed action of the plug-in doesn't require
        ///the clip preferences to stay the same throughout the action.
        // the same four statuses are legal for kOfxActionSyncPrivateData (ofxCore.h)
        stat =  _imp->effect->syncPrivateDataAction();
    }

    Q_UNUSED(stat);
}


int
OfxEffectInstance::getMajorVersion() const
{
    return effectInstance()->getPlugin()->getVersionMajor();
}

int
OfxEffectInstance::getMinorVersion() const
{
    return effectInstance()->getPlugin()->getVersionMinor();
}

bool
OfxEffectInstance::supportsRenderQuality() const
{
    return effectInstance()->supportsRenderQuality();
}

bool
OfxEffectInstance::supportsTiles() const
{
    // first, check the descriptor, then the instance
    if (!effectInstance()) {
        return false;
    }
    // This is a dynamic property since OFX 1.4, so get the prop from the instance, not the descriptor.
    // The descriptor may have it set to false for backward compatibility with hosts that do not support
    // this dynamic property.
    if ( !effectInstance()->supportsTiles() ) {
        return false;
    }

    OFX::Host::ImageEffect::ClipInstance* outputClip =  effectInstance()->getClip(kOfxImageEffectOutputClipName);

    return outputClip->supportsTiles();
}

PluginOpenGLRenderSupport
OfxEffectInstance::supportsOpenGLRender() const
{
    const OFX::Host::Property::Set& props = effectInstance()->getProps();
    const std::string& str = props.getStringProperty(kOfxImageEffectPropOpenGLRenderSupported);

    if (str == "false") {
        return ePluginOpenGLRenderSupportNone;
    } else if (str == "true") {
        return OfxHost::applyCPURenderSupport(ePluginOpenGLRenderSupportYes, props);
    } else {
        assert(str == "needed");

        return ePluginOpenGLRenderSupportNeeded;
    }
}

GPUSupport
OfxEffectInstance::supportsGPURender(GPUApi api) const
{
    if ( (api == GPUApi::OpenGL) || !effectInstance() ) {
        return GPUSupport::None;
    }
    // the instance's properties, which kOfxActionInstanceChanged may change
    return appPTR->getGPUBackend(api) ? bufferApiSupport( api, effectInstance()->getProps() ) : GPUSupport::None;
}

bool
OfxEffectInstance::canRenderOnCPU() const
{
    if ( !effectInstance() ) {
        return true;
    }
    // openfx HostSupport's rule (ImageEffect::canRenderOnCPU()): the CPU unless kOfxImageEffectPropCPURenderSupported
    // is "false", or OpenGL is "needed" and the plug-in didn't set kOfxImageEffectPropCPURenderSupported to "true"
    // itself (then it may render on the CPU, and retry there after a failed OpenGL render). OpenCL, Metal and CUDA
    // have no "needed": "A host treats a plug-in's "needed" as "true"" (ofxGPURender.h, bufferApiSupport()).
    return OFX::Host::ImageEffect::canRenderOnCPU( *effectInstance() );
}

bool
OfxEffectInstance::isGPUOnlyInChain() const
{
    // the instance's property, which kOfxActionInstanceChanged may change
    return effectInstance() && effectInstance()->isGPUOnlyInChain();
}

bool
OfxEffectInstance::supportsMultiResolution() const
{
    // first, check the descriptor, then the instance
    if (!effectInstance()) {
        return false;
    }
    return effectInstance()->getDescriptor().supportsMultiResolution() && effectInstance()->supportsMultiResolution();
}

void
OfxEffectInstance::beginEditKnobs()
{
    assert( QThread::currentThread() == qApp->thread() );
    // kOfxActionBeginInstanceEdit "is called when an instance is first actively edited by a user": once
    // per editing session, until kOfxActionEndInstanceEdit.
    if ( _imp->instanceEditOpen || !effectInstance() ) {
        return;
    }
    _imp->instanceEditOpen = true;
    // kOfxPropIsInteractive: "Indicates if a host is actively editing the effect with some GUI."
    _imp->isInteractive = 1;
    effectInstance()->getProps().setIntProperty(kOfxPropIsInteractive, 1);

    ///Take the preferences lock so that it cannot be modified throughout the action.
    QReadLocker preferencesLocker(&_imp->preferencesLock);

    effectInstance()->beginInstanceEditAction();
}

void
OfxEffectInstance::endEditKnobs()
{
    // kOfxActionEndInstanceEdit "is called when the last user interface on an instance closed", with
    // "\pre kOfxActionBeginInstanceEdit has been called on the instance handle".
    if ( !_imp->instanceEditOpen || !effectInstance() ) {
        return;
    }
    assert( QThread::currentThread() == qApp->thread() );
    _imp->instanceEditOpen = false;

    {
        ///Take the preferences lock so that it cannot be modified throughout the action.
        QReadLocker preferencesLocker(&_imp->preferencesLock);

        effectInstance()->endInstanceEditAction();
    }
    _imp->isInteractive = 0;
    effectInstance()->getProps().setIntProperty(kOfxPropIsInteractive, 0);
}

bool
OfxEffectInstance::isEditingKnobs() const
{
    return _imp->instanceEditOpen;
}

void
OfxEffectInstance::refreshRenderCloneState(const EffectInstancePtr& clone)
{
    OfxEffectInstance* ofxClone = dynamic_cast<OfxEffectInstance*>( clone.get() );

    if ( !ofxClone || !ofxClone->effectInstance() || !effectInstance() ) {
        return;
    }
    // kOfxPropIsInteractive of the render clones follows the main instance (read from the atomic copy:
    // the property set of the main instance is written on the main thread)
    ofxClone->effectInstance()->getProps().setIntProperty( kOfxPropIsInteractive, _imp->isInteractive.load() );
}

void
OfxEffectInstance::syncPrivateDataForSerialization()
{
    if ( QThread::currentThread() != qApp->thread() ) {
        // Requesting the sync from the main thread (as this did before) only made it happen after
        // this serialization, while the parameters were being read.
        return;
    }
    if ( getApp()->isShowingDialog() ) {
        /*
           We may enter a situation where a plug-in called EffectInstance::message to show a dialog
           and would block the main thread until the user would click OK but Qt would request a paintGL() on the viewer
           because of focus changes. This would end-up in the interact draw action being called whilst the message() function
           did not yet return and may in some plug-ins cause deadlocks (happens in all Genarts Sapphire plug-ins).
         */
        return;
    }
    onSyncPrivateDataRequested();
}

void
OfxEffectInstance::onSyncPrivateDataRequested()
{
    ///Can only be called in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    RECURSIVE_ACTION();

    ///This action as all the overlay interacts actions can trigger recursive actions, such as
    ///getClipPreferences() so we don't take the clips preferences lock for read here otherwise we would
    ///create a deadlock. This code then assumes that the instance changed action of the plug-in doesn't require
    ///the clip preferences to stay the same throughout the action.
    SET_CAN_SET_VALUE(true);
    // A plug-in may set parameters in kOfxActionSyncPrivateData (ofxParameter.rst, "Setting Parameters"): they are
    // evaluated once the action has returned, as in the instance-changed actions (see
    // EffectInstance::onKnobValueChanged_public(), #2102)
    KnobChanges_RAII changes( knobsHolderOf(this) );
    effectInstance()->syncPrivateDataAction();
}

void
OfxEffectInstance::addAcceptedComponents(int inputNb,
                                         std::list<ImagePlaneDesc>* comps)
{
    if (inputNb >= 0) {
        OfxClipInstance* clip = getClipCorrespondingToInput(inputNb);
        if (!clip) {
            return; // no such input clip (#1826)
        }
        const std::vector<std::string> & supportedComps = clip->getSupportedComponents();
        for (U32 i = 0; i < supportedComps.size(); ++i) {
            try {
                ImagePlaneDesc comp, pairedComp;
                ImagePlaneDesc::mapOFXComponentsTypeStringToPlanes(supportedComps[i], &comp, &pairedComp);
                comps->push_back(ImagePlaneDesc::mapNCompsToColorPlane(comp.getNumComponents()));
            } catch (const std::runtime_error &e) {
                // ignore unsupported components
            }
        }
    } else {
        assert(inputNb == -1);
        OfxClipInstance* clip = dynamic_cast<OfxClipInstance*>( effectInstance()->getClip(kOfxImageEffectOutputClipName) );
        assert(clip);
        const std::vector<std::string> & supportedComps = clip->getSupportedComponents();
        for (U32 i = 0; i < supportedComps.size(); ++i) {
            try {
                ImagePlaneDesc comp, pairedComp;
                ImagePlaneDesc::mapOFXComponentsTypeStringToPlanes(supportedComps[i], &comp, &pairedComp);
                comps->push_back(ImagePlaneDesc::mapNCompsToColorPlane(comp.getNumComponents()));
            } catch (const std::runtime_error &e) {
                // ignore unsupported components
            }
        }
    }
}

void
OfxEffectInstance::addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const
{
    const OFX::Host::Property::Set & prop = effectInstance()->getPlugin()->getDescriptor().getParamSetProps();
    int dim = prop.getDimension(kOfxImageEffectPropSupportedPixelDepths);

    for (int i = 0; i < dim; ++i) {
        const std::string & depth = prop.getStringProperty(kOfxImageEffectPropSupportedPixelDepths, i);
        // ignore unsupported bitdepth
        ImageBitDepthEnum bitDepth = OfxClipInstance::ofxDepthToNatronDepth(depth, false);
        if (bitDepth != eImageBitDepthNone) {
            depths->push_back(bitDepth);
        }
    }
}

EffectInstance::ComponentsNeededStatusEnum
OfxEffectInstance::getComponentsNeededAndProduced(double time,
                                                  ViewIdx view,
                                                  EffectInstance::ComponentsNeededMap* comps,
                                                  double* passThroughTime,
                                                  int* passThroughView,
                                                  int* passThroughInputNb)
{
    {
        SET_CAN_SET_VALUE(false);


        ClipsThreadStorageSetter clipSetter(effectInstance(),
                                            view,
                                            0);
        OFX::Host::ImageEffect::ComponentsMap compMap;
        OFX::Host::ImageEffect::ClipInstance* ptClip = 0;
        // HostSupport sets the planes and the pass-through clip, time and view only on kOfxStatOK. Otherwise
        // they are the defaults: no planes, no pass-through input, and the time and view of the action.
        OfxTime ptTime = time;
        int ptView = view;
        const OfxStatus stat = effectInstance()->getClipComponentsAction( (OfxTime)time, view, compMap, ptClip, ptTime, ptView );
        // kFnOfxImageEffectActionGetClipComponents (nuke/fnOfxExtensions.h) lists no statuses: "The OfxStatus
        // value returned is dependent upon the action being called; however the value kOfxStatReplyDefault is
        // returned if the plug-in does not trap the action" (OFX 1.5.1, ofxCoreAPI.rst) (#2063).
        // kOfxStatFailed gives the defaults, as kOfxStatReplyDefault does, but they aren't cached: the
        // Support library sends kOfxStatReplyDefault when the plug-in fails before it sets anything, and the
        // MultiPlane plug-ins of openfx-misc fail when a channel they may not render is missing from their
        // input; their render posts the error if they need it. The other error statuses fail.
        if (stat == kOfxStatErrMemory) {
            return eComponentsNeededStatusOutOfMemory;
        } else if ( (stat != kOfxStatOK) && (stat != kOfxStatReplyDefault) && (stat != kOfxStatFailed) ) {
            return eComponentsNeededStatusFailed;
        }
        *passThroughView = ptView;
        *passThroughInputNb = -1;
        if (ptClip) {
            OfxClipInstance* clip = dynamic_cast<OfxClipInstance*>(ptClip);
            if (clip) {
                *passThroughInputNb = clip->getInputNb();
            }
        }
        *passThroughTime = (SequenceTime)ptTime;

        for (OFX::Host::ImageEffect::ComponentsMap::iterator it = compMap.begin(); it != compMap.end(); ++it) {
            OfxClipInstance* clip = dynamic_cast<OfxClipInstance*>(it->first);
            assert(clip);
            if (clip) {
                int index = clip->getInputNb();
                std::list<ImagePlaneDesc>& compNeeded = (*comps)[index];
                for (std::list<std::string>::iterator it2 = it->second.begin(); it2 != it->second.end(); ++it2) {

                    ImagePlaneDesc plane;
                    if ((*it2) == kFnOfxImagePlaneColour) {
                        plane = ImagePlaneDesc::mapNCompsToColorPlane(getMetadataNComps(index));
                    } else {
                        plane = ImagePlaneDesc::mapOFXPlaneStringToPlane(*it2);
                    }
                    if (plane.getNumComponents() > 0) {
                        compNeeded.push_back(plane);
                    }
                }
            }
        }

        return (stat == kOfxStatFailed) ? eComponentsNeededStatusDefault : eComponentsNeededStatusOK;
    } // ClipsThreadStorageSetter
}

bool
OfxEffectInstance::isMultiPlanar() const
{
    return _imp->multiplanar;
}

EffectInstance::PassThroughEnum
OfxEffectInstance::isPassThroughForNonRenderedPlanes() const
{
    OFX::Host::ImageEffect::Base::OfxPassThroughLevelEnum pt = effectInstance()->getPassThroughForNonRenderedPlanes();

    switch (pt) {
    case OFX::Host::ImageEffect::Base::ePassThroughLevelEnumBlockAllNonRenderedPlanes:

        return EffectInstance::ePassThroughBlockNonRenderedPlanes;
    case OFX::Host::ImageEffect::Base::ePassThroughLevelEnumPassThroughAllNonRenderedPlanes:

        return EffectInstance::ePassThroughPassThroughNonRenderedPlanes;
    case OFX::Host::ImageEffect::Base::ePassThroughLevelEnumRenderAllRequestedPlanes:

        return EffectInstance::ePassThroughRenderAllRequestedPlanes;
    }

    return EffectInstance::ePassThroughBlockNonRenderedPlanes;
}

bool
OfxEffectInstance::isViewAware() const
{
    return effectInstance() ? effectInstance()->isViewAware() : false;
}

EffectInstance::ViewInvarianceLevel
OfxEffectInstance::isViewInvariant() const
{
    int inv = effectInstance() ? effectInstance()->getViewInvariance() : 0;

    if (inv == 0) {
        return eViewInvarianceAllViewsVariant;
    } else if (inv == 1) {
        return eViewInvarianceOnlyPassThroughPlanesVariant;
    } else {
        assert(inv == 2);

        return eViewInvarianceAllViewsInvariant;
    }
}

SequentialPreferenceEnum
OfxEffectInstance::getSequentialPreference() const
{
    if (!_imp->effect) {
        return eSequentialPreferenceNotSequential;
    }
    // kOfxImageEffectInstancePropSequentialRender is read/write on the instance: it starts from the descriptor's
    // value, and the plug-in may change it (e.g. in kOfxActionInstanceChanged), so read it every time. The read isn't
    // locked, as for the other properties that the host reads while the plug-in may set them: an int is read.
    switch ( _imp->effect->getProps().getIntProperty(kOfxImageEffectInstancePropSequentialRender) ) {
    case 1:

        return eSequentialPreferenceOnlySequential;
    case 2:

        return eSequentialPreferencePreferSequential;
    case 0:
    default:

        return eSequentialPreferenceNotSequential;
    }
}

const std::string &
OfxEffectInstance::ofxGetOutputPremultiplication() const
{
    return OfxClipInstance::natronsPremultToOfxPremult( getPremult() );
}

bool
OfxEffectInstance::getCanTransform() const
{   //use OFX_EXTENSIONS_NUKE
    if (!effectInstance()) {
        return false;
    }
    return effectInstance()->canTransform();
}

bool
OfxEffectInstance::getInputsHoldingTransform(std::list<int>* inputs) const
{
    return effectInstance()->getInputsHoldingTransform(inputs);
}

StatusEnum
OfxEffectInstance::getTransform(double time,
                                const RenderScale & renderScale, //< the plug-in accepted scale
                                bool draftRender,
                                ViewIdx view,
                                EffectInstancePtr* inputToTransform,
                                Transform::Matrix3x3* transform,
                                int* transformEdges)
{
    const std::string field = kOfxImageFieldNone; // TODO: support interlaced data
    std::string clipName;
    // HostSupport sets the clip name and the matrix only on kOfxStatOK
    double tmpTransform[9] = { 1., 0., 0., 0., 1., 0., 0., 0., 1. };
    // the plug-in's kNatronOfxImageEffectPropTransformEdges, which HostSupport reads as 0 unless it is 1 or 2
    int tmpTransformEdges = kNatronOfxImageEffectPropTransformEdgesNone;
    OfxStatus stat;
    {
        SET_CAN_SET_VALUE(false);


        ClipsThreadStorageSetter clipSetter( effectInstance(),
                                             view,
                                             renderScale.toMipmapLevel() );

        try {
            stat = effectInstance()->getTransformAction( (OfxTime)time, field, renderScale.toOfxPointD(), draftRender, view, clipName, tmpTransform, &tmpTransformEdges );
        } catch (...) {
            return eStatusFailed;
        }
    }
    // kFnOfxImageEffectActionGetTransform (nuke/fnOfxExtensions.h) returns "kOfxStatDefault - don't attempt
    // to use the transform matrix, but render the image as per normal" or "kOfxStatOK - the transfrom and
    // clip name were set". Any other status is a failure: the Support library also returns kOfxStatErrMemory,
    // kOfxStatErrMissingHostFeature or the status of a suite exception (#2063).
    if (stat == kOfxStatReplyDefault) {
        return eStatusReplyDefault;
    } else if (stat != kOfxStatOK) {
        return eStatusFailed;
    }

    // the clip that the plug-in named, which may not exist
    OfxClipInstance* natronClip = dynamic_cast<OfxClipInstance*>( effectInstance()->getClip(clipName) );
    if (!natronClip) {
        return eStatusFailed;
    }
    EffectInstancePtr input = natronClip->getAssociatedNode();
    if (!input) {
        return eStatusFailed;
    }
    *inputToTransform = input;
    transform->a = tmpTransform[0]; transform->b = tmpTransform[1]; transform->c = tmpTransform[2];
    transform->d = tmpTransform[3]; transform->e = tmpTransform[4]; transform->f = tmpTransform[5];
    transform->g = tmpTransform[6]; transform->h = tmpTransform[7]; transform->i = tmpTransform[8];
    *transformEdges = tmpTransformEdges;

    return eStatusOK;
}

bool
OfxEffectInstance::doesTemporalClipAccess() const
{
    // first, check the descriptor, then the instance
    return _imp->doesTemporalAccess;
}

bool
OfxEffectInstance::isHostChannelSelectorSupported(bool* defaultR,
                                                  bool* defaultG,
                                                  bool* defaultB,
                                                  bool* defaultA) const
{
    std::string defaultChannels = effectInstance()->getProps().getStringProperty(kNatronOfxImageEffectPropChannelSelector);

    if (defaultChannels == kOfxImageComponentNone) {
        return false;
    }
    if (defaultChannels == kOfxImageComponentRGBA) {
        *defaultR = *defaultG = *defaultB = *defaultA = true;
    } else if (defaultChannels == kOfxImageComponentRGB) {
        *defaultR = *defaultG = *defaultB = true;
        *defaultA = false;
    } else if (defaultChannels == kOfxImageComponentAlpha) {
        *defaultR = *defaultG = *defaultB = false;
        *defaultA = true;
    } else {
        qDebug() << getScriptName_mt_safe().c_str() << "Invalid value given to property" << kNatronOfxImageEffectPropChannelSelector << "defaulting to RGBA checked";
        *defaultR = *defaultG = *defaultB = *defaultA = true;
    }

    return true;
}

bool
OfxEffectInstance::isHostMaskingEnabled() const
{
    return effectInstance()->isHostMaskingEnabled();
}

bool
OfxEffectInstance::isHostMixingEnabled() const
{
    return effectInstance()->isHostMixingEnabled();
}

int
OfxEffectInstance::getClipInputNumber(const OfxClipInstance* clip) const
{
    for (std::size_t i = 0; i < _imp->clipsInfos.size(); ++i) {
        if (_imp->clipsInfos[i].clip == clip) {
            return (int)i;
        }
    }
    if (clip == _imp->outputClip) {
        return -1;
    }

    return 0;
}

void
OfxEffectInstance::onScriptNameChanged(const std::string& fullyQualifiedName)
{
    if (!_imp->effect) {
        return;
    }
    std::size_t foundLastDot = fullyQualifiedName.find_last_of('.');
    std::string scriptname, groupprefix, appID;
    if (foundLastDot == std::string::npos) {
        // No prefix
        scriptname = fullyQualifiedName;
    } else {
        if ( (foundLastDot + 1) < fullyQualifiedName.size() ) {
            scriptname = fullyQualifiedName.substr(foundLastDot + 1);
        }
        groupprefix = fullyQualifiedName.substr(0, foundLastDot);
    }
    appID = getApp()->getAppIDString();
    assert(_imp->effect);
    if ( NATRON_PYTHON_NAMESPACE::isKeyword(scriptname) ) {
        throw std::runtime_error(scriptname + " is a Python keyword");
    }

    _imp->effect->getProps().setStringProperty(kNatronOfxImageEffectPropProjectId, appID);
    _imp->effect->getProps().setStringProperty(kNatronOfxImageEffectPropGroupId, groupprefix);
    _imp->effect->getProps().setStringProperty(kNatronOfxImageEffectPropInstanceId, scriptname);
}

QRecursiveReadWriteLock*
OfxEffectInstance::getClipPreferencesLock() const
{
    return &_imp->preferencesLock;
}

bool
OfxEffectInstance::supportsConcurrentOpenGLRenders() const
{
    // By default OpenFX OpenGL render suite does not support concurrent OpenGL renders.
    QMutexLocker k(&_imp->supportsConcurrentGLRendersMutex);

    return _imp->supportsConcurrentGLRenders;
}

void
OfxEffectInstance::setSupportsConcurrentOpenGLRenders()
{
    QMutexLocker k(&_imp->supportsConcurrentGLRendersMutex);

    _imp->supportsConcurrentGLRenders = true;
}

OFX::Host::OpenGL::Attachment*
OfxEffectInstance::getOpenGLAttachment()
{
    QMutexLocker k(&_imp->supportsConcurrentGLRendersMutex);

    if ( !_imp->glAttachment && _imp->effect ) {
        _imp->glAttachment = std::make_unique<OFX::Host::OpenGL::Attachment>(*_imp->effect);
    }

    return _imp->glAttachment.get();
}

const OFX::Host::OpenGL::Context*
OfxEffectInstance::getAttachedOpenGLContext() const
{
    QMutexLocker k(&_imp->supportsConcurrentGLRendersMutex);

    return _imp->glAttachment ? _imp->glAttachment->context() : nullptr;
}

void
OfxEffectInstance::dettachAllOpenGLContexts()
{
    OFX::Host::OpenGL::Attachment* attachment;
    {
        QMutexLocker k(&_imp->supportsConcurrentGLRendersMutex);
        attachment = _imp->glAttachment.get();
    }
    if (attachment) {
        // kOfxActionOpenGLContextDetached on each context, made current on this thread (which holds none). It waits
        // while a render holds the context: without the GIL, which that render may need (a Python expression).
        PythonGILUnlocker gilUnlocker;
        MainThreadOpenGLGuard mainThreadContext;
        attachment->detach();
    }
}

void
OfxEffectInstance::onInteractViewportSelectionCleared(KeyboardModifiers /*modifiers*/)
{
    KnobIntPtr k = _imp->selectionRectangleStateKnob.lock();
    // Unlike updates (see onInteractViewportSelectionUpdated), a clear is sent to every node, as
    // in RotoPaint: a selection made while the panel was open must not survive a click on empty
    // space made after the panel was closed.
    if (!k) {
        return;
    }
    double propV[4] = {0, 0, 0, 0};
    effectInstance()->getProps().setDoublePropertyN(kNatronOfxImageEffectSelectionRectangle, propV, 4);
    // The instanceChanged action gives no keyboard modifiers (ofxNatron.h extensions 7 and 13):
    // the plug-in uses those of the last action of its overlay. The pen down that starts the
    // selection rectangle (ViewerGL::mousePressEvent) and the Escape key down
    // (ViewerTab::keyPressEvent) reach the overlays before this clear.

    // The state is already 0 at creation and after every clear: force the notification
    // (hasChanged = true), so that the plug-in always hears that the selection was cleared.
    k->setValue(0, ViewSpec::all(), 0, eValueChangedReasonNatronInternalEdited, NULL, true);
}


void
OfxEffectInstance::onInteractViewportSelectionUpdated(const RectD& rectangle,
                                                      bool onRelease,
                                                      KeyboardModifiers /*modifiers*/)
{
    KnobIntPtr k = _imp->selectionRectangleStateKnob.lock();
    // Every node with a viewer context gets the viewer's selection signals: only the node whose
    // settings panel is open (so whose overlay is drawn) uses the rectangle, as in RotoPaint.
    // The reader/writer embedded in a Read/Write node has no panel: use the one of that node.
    NodePtr panelNode = getNode();
    NodePtr ioContainer = panelNode->getIOContainer();
    if (ioContainer) {
        panelNode = ioContainer;
    }
    if ( !k || !panelNode->isSettingsPanelVisible() ) {
        return;
    }
    double propV[4] = {rectangle.x1, rectangle.y1, rectangle.x2, rectangle.y2};
    effectInstance()->getProps().setDoublePropertyN(kNatronOfxImageEffectSelectionRectangle, propV, 4);
    // no keyboard modifiers here either: the plug-in uses those of the last action of its overlay
    // During a drag the state stays 1 while the rectangle changes: force the notification
    // (hasChanged = true), so that the plug-in gets instanceChanged on every update.
    k->setValue(onRelease ? 2 : 1, ViewSpec::all(), 0, eValueChangedReasonNatronInternalEdited, NULL, true);
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_OfxEffectInstance.cpp"
