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

#ifndef NATRON_ENGINE_OFXHOST_H
#define NATRON_ENGINE_OFXHOST_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <set>
#include <optional>
#include <string>
#include <vector>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QCoreApplication>
#include <QStringList>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

// ofxhPropertySuite.h:565:37: warning: 'this' pointer cannot be null in well-defined C++ code; comparison may be assumed to always evaluate to true [-Wtautological-undefined-compare]
// clang-format off
CLANG_DIAG_OFF(unknown-pragmas)
CLANG_DIAG_OFF(tautological-undefined-compare) // appeared in clang 3.5
#include <ofxhImageEffect.h>
CLANG_DIAG_ON(tautological-undefined-compare)
CLANG_DIAG_ON(unknown-pragmas)
// clang-format on

#include "Global/Enums.h"
#include "Engine/EngineFwd.h"
#include "Engine/Plugin.h"


NATRON_NAMESPACE_ENTER

struct OfxHostPrivate;
class OfxHost
    : public OFX::Host::ImageEffect::Host
      , private OFX::Host::Property::GetHook
{
    Q_DECLARE_TR_FUNCTIONS(OfxHost)

public:

    OfxHost();

    virtual ~OfxHost();

    void setProperties();

    void setOfxHostOSHandle(void* handle);

    /// The OpenGL render support of a plug-in descriptor or instance, given the support read from its
    /// kOfxImageEffectPropOpenGLRenderSupported: a plug-in that supports OpenGL render ("true") but
    /// sets kOfxImageEffectPropCPURenderSupported (OFX 1.5.1) to "false" can't render on the CPU, so it
    /// needs OpenGL, like a plug-in that sets kOfxImageEffectPropOpenGLRenderSupported to "needed".
    static PluginOpenGLRenderSupport applyCPURenderSupport(PluginOpenGLRenderSupport openGLSupport,
                                                           const OFX::Host::Property::Set& effectProps);

    /// Is a plug-in with this descriptor obsolete, i.e. only kept to load old projects and not offered
    /// to users for new nodes? True if it sets kOfxImageEffectPluginPropObsolete (OFX, after 1.5.1).
    /// The spec means a plug-in "made obsolete by a different version of the same plugin contained in
    /// the same bundle", at least one version of which is not obsolete. Natron is more lenient: it hides
    /// any plug-in that sets the property, even when no version of it is left offered (e.g. openfx-misc's
    /// JoinViews, OneView, Roto and TrackerPM, which are obsolete only in Natron, where none of their
    /// versions is left offered).
    /// The Natron extension kNatronOfxImageEffectPropDeprecated, which had the same meaning, is not
    /// read any more (#1491): the plug-ins that ship with Natron 2.6 set the standard property.
    static bool isPluginObsolete(const OFX::Host::Property::Set& descriptorProps);

    /// The contexts of a plug-in that Natron supports, by order of preference: a node is created in
    /// the first one whose kOfxImageEffectActionDescribeInContext succeeds. Empty if the plug-in
    /// supports none of them, in which case it is not loaded.
    static std::vector<std::string> getSupportedContexts(const std::set<std::string> & pluginContexts);

    /// Create a new instance of an image effect plug-in.
    ///
    /// It is called by ImageEffectPlugin::createInstance which the
    /// client code calls when it wants to make a new instance.
    ///
    ///   \arg clientData - the clientData passed into the ImageEffectPlugin::createInstance
    ///   \arg plugin - the plugin being created
    ///   \arg desc - the descriptor for that plugin
    ///   \arg context - the context to be created in
    virtual OFX::Host::ImageEffect::Instance* newInstance(void* clientData,
                                                          OFX::Host::ImageEffect::ImageEffectPlugin* plugin,
                                                          OFX::Host::ImageEffect::Descriptor & desc,
                                                          const std::string & context) OVERRIDE;

    /// Override this to create a descriptor, this makes the 'root' descriptor
    virtual OFX::Host::ImageEffect::Descriptor * makeDescriptor(OFX::Host::ImageEffect::ImageEffectPlugin* plugin) OVERRIDE;

    /// used to construct a context description, rootContext is the main context
    virtual OFX::Host::ImageEffect::Descriptor * makeDescriptor(const OFX::Host::ImageEffect::Descriptor &rootContext,
                                                                OFX::Host::ImageEffect::ImageEffectPlugin *plug) OVERRIDE;

    /// used to construct populate the cache
    virtual OFX::Host::ImageEffect::Descriptor * makeDescriptor(const std::string &bundlePath,
                                                                OFX::Host::ImageEffect::ImageEffectPlugin *plug) OVERRIDE;

    /// vmessage
    virtual OfxStatus vmessage(const char* type,
                               const char* id,
                               const char* format,
                               va_list args) OVERRIDE;

    /// setPersistentMessage
    virtual OfxStatus setPersistentMessage(const char* type,
                                           const char* id,
                                           const char* format,
                                           va_list args) OVERRIDE;
    /// clearPersistentMessage
    virtual OfxStatus clearPersistentMessage() OVERRIDE;
    virtual void loadingStatus(bool loading, const std::string & pluginId, int versionMajor, int versionMinor) OVERRIDE;

    /// Called by HostSupport just before it calls the OfxSetHost entry point (OFX 1.5) of a plug-in
    /// binary, once per load of the binary, before any of its plug-ins is known: the host name that
    /// OfxSetHost sees (kOfxPropName, see getStringProperty()) is chosen from the binary's bundle
    /// identifier, not from the plug-in that was loaded before, at the scan and when a binary known
    /// from the plug-in cache is loaded (getPluginContextAndDescribe()) alike.
    virtual void loadingBinary(const std::string& filePath) OVERRIDE;

    /// The CFBundleIdentifier in the Info.plist of the OFX bundle that contains a plug-in binary
    /// (e.g. ".../Foo.ofx.bundle/Contents/MacOS/Foo.ofx"), or "" if there is none.
    static std::string getBundleIdentifier(const std::string& binaryFilePath);

    /// The version of the OFX plug-in cache (PluginCache::setCacheVersion()) for a host name
    /// (kOfxPropName): only letters, digits and '-', so that it can go unescaped in the cache's XML.
    static std::string getPluginCacheVersion(const std::string& hostName);

    /// The plug-ins found by the scan stay loaded until exit (HostSupport's default since openfx #174
    /// is to unload each binary after the scan and load it again at first use). Natron keeps them: each
    /// binary gets one OfxSetHost, and each plug-in one kOfxActionLoad and kOfxActionDescribe, kept
    /// until the plug-in cache is cleared at exit, with no dlclose and no reload in between. Unloading
    /// and reloading a plug-in binary is risky: its static destructors run at dlclose (e.g. TBB's
    /// teardown, #1253), and on macOS thread-local statics can keep the image mapped or crash at the
    /// next load. It also avoids loading every new or changed binary twice at startup.
    virtual bool keepPluginsLoadedAfterScan() const OVERRIDE { return true; }

    /// All of them: the scan keeps the plug-ins that can't render on this host, which Natron doesn't offer (see
    /// canOfferPlugin())
    virtual bool pluginSupported(OFX::Host::ImageEffect::ImageEffectPlugin *plugin, std::string &reason) const OVERRIDE;

    /// Whether Natron offers the plug-in for new nodes (Plugin::isOffered()): HostSupport's rule of the plug-in scan,
    /// ImageEffect::canRenderOnHost(), with the GPU properties that the host descriptor has now. False, with the reason,
    /// for a plug-in with kOfxImageEffectPropCPURenderSupported "false" that shares no GPU API with the host ("A host
    /// SHOULD NOT offer a plug-in that sets this property to "false" if none of these GPU APIs is supported by both the
    /// host (on its descriptor) and the plug-in", ofxGPURender.h), and for one whose OpenGL is "needed" when the host's
    /// isn't "true". Main thread, while the host properties don't change.
    static bool canOfferPlugin(const OFX::Host::ImageEffect::ImageEffectPlugin& plugin, std::string* reason);

    /**
     * @brief Writes the OFX plug-in cache again if it changed since the scan (PluginCache::dirty()): a binary that the
     * cache listed with plug-ins and that declined the host (OfxSetHost) when a plug-in of it was first used is then
     * written with none, so that the next scan doesn't load it. Main thread, before unloadPlugins() (nothing after).
     **/
    void writeOFXCacheIfDirty();

    /// A plug-in that the last scan found but did not register (loadOFXPlugins())
    struct LeftOutPlugin
    {
        int majorVersion = 0;
        int minorVersion = 0;
        QString reason; ///< why, translated, for the messages
        bool refused = false; ///< kOfxActionLoad or kOfxActionDescribe failed (e.g. kOfxStatErrMissingHostFeature); else none of its contexts is supported
    };

    /**
     * @brief The plug-in pluginID, major version majorVersion (-1: its highest major version), if the last scan found it
     * but did not register it. Thread-safe.
     **/
    std::optional<LeftOutPlugin> getLeftOutPlugin(const std::string& pluginID, int majorVersion) const;

    /// OFX 1.5 DrawSuite: Natron's overlay interacts implement the DrawSuite hooks (see
    /// OfxDrawSuiteGL), so fetchSuite(kOfxDrawSuite, 1) succeeds, and a plug-in that registers
    /// only a kOfxImageEffectPluginPropOverlayInteractV2 overlay gets it. A plug-in that registers
    /// both gets its V1 overlay (see preferOverlayInteractV1()).
    virtual bool supportsDrawSuite() const OVERRIDE FINAL
    {
        return true;
    }

    /// When a plug-in registers both kOfxImageEffectPluginPropOverlayInteractV1 and V2, Natron uses
    /// the V1 (OpenGL) overlay: OpenGL can draw more than the DrawSuite, and that is the overlay
    /// these plug-ins were written and tested with. Constant for the session, as HostSupport
    /// requires. Natron calls every kOfxInteractActionDraw from the paintGL() of the viewport's
    /// OpenGL widget, so the OpenGL context is current around every V1 draw.
    virtual bool preferOverlayInteractV1() const OVERRIDE FINAL
    {
        return true;
    }

#ifdef OFX_EXTENSIONS_NUKE
    /// The view params of the Nuke extension (nuke/fnOfxExtensions.h): kFnOfxParamTypeViewChooser and
    /// kFnOfxParamTypeViewPair are menus of the project's views (OfxViewChooserInstance, OfxViewPairInstance).
    virtual bool supportsNukeViewParams() const OVERRIDE FINAL
    {
        return true;
    }
#endif

    ///fetch the parametric parameters suite or returns the base class version
    virtual const void* fetchSuite(const char *suiteName, int suiteVersion) OVERRIDE;

#ifdef OFX_SUPPORTS_MULTITHREAD
    virtual OfxStatus multiThread(OfxThreadFunctionV1 func, unsigned int nThreads, void *customArg) OVERRIDE;
    virtual OfxStatus multiThreadNumCPUS(unsigned int *nCPUs) const OVERRIDE;
    virtual OfxStatus multiThreadIndex(unsigned int *threadIndex) const OVERRIDE;
    virtual int multiThreadIsSpawnedThread() const OVERRIDE;
    // The mutexes of the suite are locked and unlocked by the plug-in, in separate calls: not analysed.
    virtual OfxStatus mutexCreate(OfxMutexHandle *mutex, int lockCount) OVERRIDE NO_THREAD_SAFETY_ANALYSIS;
    virtual OfxStatus mutexDestroy(const OfxMutexHandle mutex) OVERRIDE;
    virtual OfxStatus mutexLock(const OfxMutexHandle mutex) OVERRIDE NO_THREAD_SAFETY_ANALYSIS;
    virtual OfxStatus mutexUnLock(const OfxMutexHandle mutex) OVERRIDE NO_THREAD_SAFETY_ANALYSIS;
    virtual OfxStatus mutexTryLock(const OfxMutexHandle mutex) OVERRIDE NO_THREAD_SAFETY_ANALYSIS;
#endif
#ifdef OFX_SUPPORTS_DIALOG
    // dialog suite
    // In OfxDialogSuiteV1, only the host can figure out which effect instance triggered
    // that request.

    /// @see OfxDialogSuiteV1.RequestDialog()
    virtual OfxStatus requestDialog(OfxImageEffectHandle instance, OfxPropertySetHandle inArgs, void* instanceData) OVERRIDE;

    /// @see OfxDialogSuiteV1.NotifyRedrawPending()
    virtual OfxStatus notifyRedrawPending(OfxImageEffectHandle instance, OfxPropertySetHandle inArgs) OVERRIDE;
#endif
#ifdef OFX_SUPPORTS_OPENGLRENDER
    /// @see OfxImageEffectOpenGLRenderSuiteV1.flushResources()
    virtual OfxStatus flushOpenGLResources() const OVERRIDE;
#endif
    /// OfxOpenCLProgramSuiteV1, while OpenCL can render (GPURenderOpenCL.h)
    virtual bool supportsOpenCLProgramSuite() const OVERRIDE;
    virtual OfxStatus compileOpenCLProgram(const char* pszProgramSource, int fOptional, void* pResult) OVERRIDE;

    virtual OFX::Host::Memory::Instance* newMemoryInstance(size_t nBytes) OVERRIDE FINAL WARN_UNUSED_RETURN;
    AbstractOfxEffectInstancePtr createOfxEffect(NodePtr node,
                                                 const CreateNodeArgs& args);


    /*Reads OFX plugin cache and scan plugins directories
       to load them all.*/
    void loadOFXPlugins(IOPluginsMap* readersMap,
                        IOPluginsMap* writersMap);

    /// The PyPlugs directories of the OFX plug-in bundles that loadOFXPlugins() loaded, from the scan or from the
    /// plug-in cache: <bundle>/Contents/Resources/PyPlugs, if it exists, once per bundle, in the order of the OFX
    /// plug-in search path. Empty before loadOFXPlugins(), which writes it on the main thread before the PyPlugs
    /// are loaded; read-only afterwards.
    const QStringList& getBundlesPyPlugsPaths() const;

    /// The PyPlugs directories of these bundles (absolute paths, as HostSupport gives them), as
    /// getBundlesPyPlugsPaths() returns them: those that exist, without duplicates, ordered by the first entry of
    /// pluginSearchPath that contains the bundle, then by their order in bundlePaths. Public for the tests.
    static QStringList makeBundlesPyPlugsPaths(const std::list<std::string>& pluginSearchPath,
                                               const std::list<std::string>& bundlePaths);

    void clearPluginsLoadedCache();

    /// Unloads the OFX plug-ins, as the destructor does: deletes the plug-in cache, so that each loaded plug-in
    /// gets kOfxActionUnload and its binary is unloaded. No OFX instance may be left. The plug-ins are unloaded
    /// only once: the next calls, and the destructor, find no plug-in cache to delete (#1557).
    /// The Plugin objects of AppManager keep their OFX plug-in pointers until ~AppManager: they dangle, so no OFX
    /// effect may be created after this (see arePluginsUnloaded(), checked by AppInstance::createNodeInternal()).
    void unloadPlugins();

    /// Whether unloadPlugins() was called
    bool arePluginsUnloaded() const;

    /// Whether an action of an OFX instance is running in this thread (e.g. an expression or a Python callback
    /// evaluated by Natron during the action)
    bool isActionRunningInThisThread() const;

    void setThreadAsActionCaller(OfxImageEffectInstance* instance, bool actionCaller);

    /// Load the plug-in if needed (OfxSetHost of its binary, kOfxActionLoad, kOfxActionDescribe) and
    /// describe it in its context. Serialized between threads. Throws std::exception on failure, and if
    /// called again from the thread that is in it (e.g. from a modal dialog opened by a plug-in's action).
    OFX::Host::ImageEffect::Descriptor* getPluginContextAndDescribe(OFX::Host::ImageEffect::ImageEffectPlugin* plugin,
                                                                    ContextEnum* ctx);


    /**
     * @brief A application-wide TLS struct containing all stuff needed to workaround OFX poor specs:
     * missing image effect handles etc...
     **/
    struct OfxHostTLSData
    {
        /// The effects whose action is running on this thread (OfxImageEffectInstance::mainEntry()), outermost
        /// first: an action may call an action of another effect on the same thread (e.g. a render of an
        /// upstream effect from clipGetImage). Empty outside actions, so that it never holds a pointer to an
        /// effect that may have been destroyed since its action returned (#1497).
        std::vector<OfxImageEffectInstance*> effectsCallingMainEntry;

        ///Stored as int, because we need -1; list because we need it recursive for the multiThread func
        std::list<int> threadIndexes;

        OfxHostTLSData()
            : effectsCallingMainEntry()
            , threadIndexes()
        {
        }

        /// The effect whose action is running on this thread (the innermost one), or NULL outside actions.
        OfxImageEffectInstance* effectCallingMainEntry() const
        {
            return effectsCallingMainEntry.empty() ? NULL : effectsCallingMainEntry.back();
        }
    };

    typedef std::shared_ptr<OfxHostTLSData> OfxHostDataTLSPtr;

    OfxHostDataTLSPtr getTLSData() const;

private:

    /*Writes all plugins loaded and their descriptors to
       the OFX plugin cache. (called by the destructor) */
    void writeOFXCache();

    /// the effect whose action runs on this thread has a plug-in that can't render on the CPU upstream in its frame
    /// (ParallelRenderArgs::upstreamNeedsGPU): multiThread() runs one thread function, on this thread (#1927, #2131)
    bool callerUpstreamNeedsGPU() const;

    // get the virtuals for viewport size, pixel scale, background colour
    const std::string &getStringProperty(const std::string &name, int n) const OFX_EXCEPTION_SPEC OVERRIDE;
    std::unique_ptr<OfxHostPrivate> _imp;
};

NATRON_NAMESPACE_EXIT

#endif // ifndef NATRON_ENGINE_OFXHOST_H
