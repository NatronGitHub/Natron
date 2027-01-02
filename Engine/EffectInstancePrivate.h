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

#ifndef Engine_EffectInstancePrivate_h
#define Engine_EffectInstancePrivate_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include "EffectInstance.h"

#include <atomic>
#include <map>
#include <list>
#include <string>

#include <QCoreApplication>
#include <QWaitCondition>
#include <QMutex>
#include <QRecursiveMutex>

#include "Global/GlobalDefines.h"

#include "Engine/Image.h"
#include "Engine/TLSHolder.h"
#include "Engine/NodeMetadata.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER

struct ActionKey
{
    double time;
    ViewIdx view;
    unsigned int mipmapLevel;
};

struct IdentityResults
{
    int inputIdentityNb;
    double inputIdentityTime;
    ViewIdx inputView;
};

struct ComponentsNeededResults
{
    EffectInstance::ComponentsNeededMap neededComps;
    std::bitset<4> processChannels;
    bool processAll;
    std::list<ImagePlaneDesc> passThroughPlanes;
    int passThroughInputNb;
    double passThroughTime;
    ViewIdx passThroughView;
};

struct CompareActionsCacheKeys
{
    bool operator() (const ActionKey & lhs,
                     const ActionKey & rhs) const
    {
        if (lhs.time < rhs.time) {
            return true;
        } else if (lhs.time == rhs.time) {
            if (lhs.mipmapLevel < rhs.mipmapLevel) {
                return true;
            } else if (lhs.mipmapLevel == rhs.mipmapLevel) {
                if (lhs.view < rhs.view) {
                    return true;
                } else {
                    return false;
                }
            } else {
                return false;
            }
        } else {
            return false;
        }
    }
};

typedef std::map<ActionKey, IdentityResults, CompareActionsCacheKeys> IdentityCacheMap;
typedef std::map<ActionKey, RectD, CompareActionsCacheKeys> RoDCacheMap;
typedef std::map<ActionKey, FramesNeededMap, CompareActionsCacheKeys> FramesNeededCacheMap;
typedef std::map<ActionKey, ComponentsNeededResults, CompareActionsCacheKeys> ComponentsNeededCacheMap;

/**
 * @brief This class stores all results of the following actions:
   - getRegionOfDefinition (invalidated on hash change, mapped across time + scale)
   - getTimeDomain (invalidated on hash change, only 1 value possible
   - isIdentity (invalidated on hash change,mapped across time + scale)
 * The reason we store them is that the OFX Clip API can potentially call these actions recursively
 * but this is forbidden by the spec:
 * http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#id475585
 **/
class ActionsCache
{
public:
    ActionsCache(int maxAvailableHashes);

    void clearAll();

    void invalidateAll(U64 newHash);

    bool getIdentityResult(U64 hash, double time, ViewIdx view, int* inputNbIdentity, ViewIdx *inputView, double* identityTime);

    void setIdentityResult(U64 hash, double time, ViewIdx view, int inputNbIdentity, ViewIdx inputView, double identityTime);

    bool getComponentsNeededResults(U64 hash, double time, ViewIdx view, EffectInstance::ComponentsNeededMap* neededComps, std::bitset<4> *processChannels, bool *processAll,
                                    std::list<ImagePlaneDesc> *passThroughPlanes, int* passThroughInputNb, ViewIdx *passThroughView, double* passThroughTime);

    void setComponentsNeededResults(U64 hash, double time, ViewIdx view, const EffectInstance::ComponentsNeededMap& neededComps, std::bitset<4> processChannels,  bool processAll,
                                    const std::list<ImagePlaneDesc>& passThroughPlanes,int passThroughInputNb, ViewIdx passThroughView, double passThroughTime);

    bool getRoDResult(U64 hash, double time, ViewIdx view, unsigned int mipmapLevel, RectD* rod);

    void setRoDResult(U64 hash, double time, ViewIdx view, unsigned int mipmapLevel, const RectD & rod);

    bool getFramesNeededResult(U64 hash, double time, ViewIdx view, unsigned int mipmapLevel, FramesNeededMap* framesNeeded);

    void setFramesNeededResult(U64 hash, double time, ViewIdx view, unsigned int mipmapLevel, const FramesNeededMap & framesNeeded);

    bool getTimeDomainResult(U64 hash, double *first, double* last);

    void setTimeDomainResult(U64 hash, double first, double last);

private:
    mutable QMutex _cacheMutex; //< protects everything in the cache
    struct ActionsCacheInstance
    {
        U64 _hash;
        OfxRangeD _timeDomain;
        bool _timeDomainSet;
        IdentityCacheMap _identityCache;
        RoDCacheMap _rodCache;
        FramesNeededCacheMap _framesNeededCache;
        ComponentsNeededCacheMap _componentsNeededCache;

        ActionsCacheInstance();
    };

    //In  a list to track the LRU
    std::list<ActionsCacheInstance> _instances;
    std::size_t _maxInstances;
    std::list<ActionsCacheInstance>::iterator createActionCacheInternal(U64 newHash);
    ActionsCacheInstance & getOrCreateActionCache(U64 newHash);
};


class EffectInstance::Implementation
{
    Q_DECLARE_TR_FUNCTIONS(EffectInstance)

public:
    Implementation(EffectInstance* publicInterface);

    Implementation(const Implementation& other);

public:
    EffectInstance* _publicInterface;

private:
    ///Thread-local storage living through the render_public action and used by getImage to retrieve all parameters,
    ///through getTLSData(), getOrCreateTLSData() and peekTLSData() only
    std::shared_ptr<TLSHolder<EffectInstance::EffectTLSData> > tlsData;

public:
    /// The thread-local storage of this thread, or nullptr. Like getOrCreateTLSData(), sets up the tree of a
    /// ParallelRenderArgsSetter of this thread first if it is pending (ParallelRenderArgsSetter::useTLSOf()).
    EffectTLSDataPtr getTLSData() const;

    /// The thread-local storage of this thread, created if there is none
    EffectTLSDataPtr getOrCreateTLSData() const;

    /// The thread-local storage of this thread, or nullptr, without setting up a pending tree first: only for the
    /// render args that a ParallelRenderArgsSetter gives its root at once (ParallelRenderArgs::isThumbnailRender), read
    /// where setting up the tree would cost what eTreeSetupWhenUsed saves (every RoD, identity and frames needed)
    EffectTLSDataPtr peekTLSData() const;

    mutable QReadWriteLock duringInteractActionMutex; //< protects duringInteractAction
    bool duringInteractAction; //< true when we're running inside an interact action

    // a render to disk of this node, or of the writer that it contains, is going on (setDiskRenderInProgress())
    std::atomic<bool> diskRenderInProgress{false};
    // this node's render to disk is counted in KnobHelper::countDiskRender()
    std::atomic<bool> diskRenderCounted{false};

    // the node of this effect, kept by keepNodeAlive() until this effect is destroyed (main thread)
    NodePtr keptNode;

    ///Current chunks of memory held by the plug-in
    mutable QMutex pluginMemoryChunksMutex; //< protects pluginMemoryChunks
    std::list<PluginMemoryWPtr> pluginMemoryChunks;

    ///Does this plug-in supports render scale ?
    QMutex supportsRenderScaleMutex; //< protects supportsRenderScale
    SupportsEnum supportsRenderScale;

    /// Mt-Safe actions cache
    ActionsCachePtr actionsCache;

    /// the error log says that a frame of this OpenGL-only plug-in was not rendered because an input was busy: once,
    /// until one of its frames renders (renderRoI())
    std::atomic<bool> openGLBusyLogged{false};

#if NATRON_ENABLE_TRIMAP
    /**
     * Store all images being rendered to avoid 2 threads rendering the same portion of an image.
     * Locking rules (#1127): refCount is only changed, and the entry only erased, under imagesBeingRenderedMutex.
     * lock serializes the threads that look for the pixels left to render and mark them as being rendered,
     * and is the mutex of cond. Never block on lock while holding imagesBeingRenderedMutex.
     **/
    struct ImageBeingRendered
    {
        QWaitCondition cond;
        QMutex lock; // see above: imagesBeingRenderedMutex may be taken under it, never the reverse
        std::atomic<int> refCount; // written under imagesBeingRenderedMutex, read anywhere

        ImageBeingRendered()
            : cond(), lock(), refCount(0)
        {
        }
    };

    // protects imagesBeingRendered and the refCount of its entries; may be taken while an ImageBeingRendered::lock is
    // held, and before an image's _replacementsMutex (Image.h)
    QMutex imagesBeingRenderedMutex;
    typedef std::shared_ptr<ImageBeingRendered> ImageBeingRenderedPtr;
    typedef std::map<ImagePtr, ImageBeingRenderedPtr> ImageBeingRenderedMap;
    ImageBeingRenderedMap imagesBeingRendered;
#endif

    ///A cache for components available
    std::list<KnobIWPtr> overlaySlaves;
    mutable QMutex metadataMutex; //< protects metadata
    NodeMetadata metadata;
    bool runningClipPreferences; //only used on main thread

    // set during interact actions on main-thread
    OverlaySupport* overlaysViewport;
    // Render clones are very small copies holding just pointers to Knobs that are used to render plug-ins that are only
    // eRenderSafetyInstanceSafe or lower
    EffectInstance* mainInstance; // pointer to the main-instance if this instance is a clone
    bool isDoingInstanceSafeRender; // true if this instance is rendering
    // protects renderClonesPool, and isDoingInstanceSafeRender of this instance and of its clones (the main
    // instance's mutex). Held while a clone is created (createRenderClone(), which calls the plug-in), never while one
    // is destroyed or detached from its OpenGL context (clearRenderInstances())
    mutable QMutex renderClonesMutex;
    std::list<EffectInstancePtr> renderClonesPool;
    bool mustSyncPrivateData; //!< true if the effect's knobs were changed but instanceChanged could not be called (e.g. when loading a PyPlug), so that syncPrivateData should be called in getPreferredMetadata_public before calling getPreferredMetadata
    mutable QMutex mustSyncPrivateDataMutex; //!< protects mustSyncPrivateData

public:
    // nameOnly: KnobString::isCallbackNameOnly() of the callback's knob
    void runChangedParamCallback(KnobI* k, bool userEdited, const std::string & callback, bool nameOnly);

    void setDuringInteractAction(bool b);

#if NATRON_ENABLE_TRIMAP
    /**
     * @brief Take a reference on img for this thread, and mark as being rendered (PIXEL_UNAVAILABLE) the
     * portions of roi that are neither rendered nor being rendered by another thread. They are returned in
     * restToRender, and must be released with releaseImageRects(), then the reference dropped with
     * unmarkImageAsBeingRendered(). knownReplacements is the number of copies that had replaced img in the cache
     * then (Image::markForRenderingCountingReplacements()), for releaseImageRects().
     **/
    void markImageAsBeingRendered(const ImagePtr & img, const RectI& roi, std::list<RectI>* restToRender, bool *renderedElsewhere,
                                  std::size_t* knownReplacements);

    /**
     * @brief Mark as rendered (if rendered is true) or as not rendered the rectangles of img that this thread
     * marked with markImageAsBeingRendered(), and wake up the threads waiting for them.
     * When the rectangles were rendered, this must be called before waitForImageBeingRenderedElsewhere():
     * otherwise they are still PIXEL_UNAVAILABLE, and the thread would wait for its own pixels (#811).
     * The copies that replaced img in the cache after the rectangles were marked (growPinnedImage(), from
     * knownReplacements on) have them as being rendered too: they get them, rendered or not, and their waiting
     * threads are woken up (Image::forwardRenderedPixels()).
     **/
    void releaseImageRects(const ImagePtr & img, const std::list<RectI>& rects, bool rendered, std::size_t knownReplacements);

    /**
     * @brief Wait while other threads are rendering portions of roi in img.
     * Returns true if all of roi (within the bounds of img) is rendered. It returns false if the render was
     * aborted, or if another thread released pixels without rendering them (its render was aborted or failed):
     * the caller must then render them itself.
     **/
    bool waitForImageBeingRenderedElsewhere(const RectI & roi, const ImagePtr & img);

    /// true if a thread renders into img, or into an image that img replaced in the cache (Image::getReplacedImages()),
    /// which gives img its pixels (other than the calling thread, which holds one reference on img)
    bool othersRender(const ImagePtr & img);

    /// unless othersRender(img), atomically with respect to the renders that mark pixels of img (ibr is its entry), sets
    /// the pixels of roi still being rendered to "not rendered" (waitForImageBeingRenderedElsewhere()); returns
    /// othersRender(img)
    bool clearPixelsThatNoRenderOwns(const ImagePtr & img, const ImageBeingRenderedPtr & ibr, const RectI & roi);

    /// wake up the threads that wait for pixels of img (waitForImageBeingRenderedElsewhere())
    void wakeWaitingRenders(const ImagePtr & img);

    /// Drop the reference taken by markImageAsBeingRendered()
    void unmarkImageAsBeingRendered(const ImagePtr & img);
#endif

    /**
     * @brief This function sets on the thread storage given in parameter all the arguments which
     * are used to render an image.
     * This is used exclusively on the render thread in the renderRoI function or renderRoIInternal function.
     * The reason we use thread-storage is because the OpenFX API doesn't give all the parameters to the
     * ImageEffect suite functions except the desired time. That is the Host has to maintain an internal state to "guess" what are the
     * expected parameters in order to respond correctly to the function call. This state is maintained throughout the render thread work
     * for all these actions:
     *
       - getRegionsOfInterest
       - getFrameRange
       - render
       - beginRender
       - endRender
       - isIdentity
     *
     * The object that will need to know these datas is OfxClipInstance, more precisely in the following functions:
       - OfxClipInstance::getRegionOfDefinition
       - OfxClipInstance::getImage
     *
     * We don't provide these datas for the getRegionOfDefinition with these render args because this action can be called way
     * prior we have all the other parameters. getRegionOfDefinition only needs the current render view and mipmapLevel if it is
     * called on a render thread or during an analysis. We provide it by setting those 2 parameters directly on a thread-storage
     * object local to the clip.
     *
     * For getImage, all the ScopedRenderArgs are active (except for analysis). The view and mipmapLevel parameters will be retrieved
     * on the clip that needs the image. All the other parameters will be retrieved in EffectInstance::getImage on the ScopedRenderArgs.
     *
     * During an analysis effect we don't set any ScopedRenderArgs and call some actions recursively if needed.
     * WARNING: analysis effect's are set the current view and mipmapLevel to 0 in the OfxEffectInstance::knobChanged function
     * If we were to have analysis that perform on different views we would have to change that.
     **/
    class ScopedRenderArgs
    {
        EffectTLSDataPtr tlsData;

public:
        ScopedRenderArgs(const EffectTLSDataPtr& tlsData,
                         const RectD & rod,
                         const RectI & renderWindow,
                         double time,
                         ViewIdx view,
                         bool isIdentity,
                         double identityTime,
                         const EffectInstancePtr& identityInput,
                         const ComponentsNeededMapPtr& compsNeeded,
                         const EffectInstance::InputImagesMap& inputImages,
                         const RoIMap & roiMap,
                         int firstFrame,
                         int lastFrame,
                         bool isDoingGPURender,
                         bool isDoingOpenGLRender);

        ScopedRenderArgs(const EffectTLSDataPtr& tlsData,
                         const EffectTLSDataPtr& otherThreadData);

        ~ScopedRenderArgs();
    };

    /**
     * @brief Sets the render args of a frame on the thread-local storage of the effect for its lifetime, as
     * ParallelRenderArgsSetter does for each node of the tree of a render: renderRoI() sets its own if it is called
     * without them (#1846).
     **/
    class ScopedFrameArgs
    {
public:
        ScopedFrameArgs(const EffectTLSDataPtr& tlsData,
                        const ParallelRenderArgsPtr& frameArgs);

        ScopedFrameArgs(const ScopedFrameArgs&) = delete;
        ScopedFrameArgs& operator=(const ScopedFrameArgs&) = delete;

        ~ScopedFrameArgs();

private:
        const EffectTLSDataPtr _tlsData;
        const ParallelRenderArgsPtr _frameArgs;
    };

    void addInputImageTempPointer(int inputNb, const ImagePtr & img);

    void clearInputImagePointers();


    struct TiledRenderingFunctorArgs
    {
        bool renderFullScaleThenDownscale;
        bool isSequentialRender;
        bool isRenderResponseToUserInteraction;
        int firstFrame;
        int lastFrame;
        int preferredInput;
        unsigned int mipmapLevel;
        unsigned int renderMappedMipmapLevel;
        RectD rod;
        double time;
        ViewIdx view;
        double par;
        ImageBitDepthEnum outputClipPrefDepth;
        ComponentsNeededMapPtr  compsNeeded;
        ImagePlaneDesc outputClipPrefsComps;
        bool byPassCache;
        std::bitset<4> processChannels;
        ImagePlanesToRenderPtr planes;
    };

    RenderingFunctorRetEnum tiledRenderingFunctor(TiledRenderingFunctorArgs & args,  const RectToRender & specificData,
                                                  QThread* callingThread);

    RenderingFunctorRetEnum tiledRenderingFunctor(const RectToRender & rectToRender,
                                                  const bool renderFullScaleThenDownscale,
                                                  const bool isSequentialRender,
                                                  const bool isRenderResponseToUserInteraction,
                                                  const int firstFrame, const int lastFrame,
                                                  const int preferredInput,
                                                  const unsigned int mipmapLevel,
                                                  const unsigned int renderMappedMipmapLevel,
                                                  const RectD & rod,
                                                  const double time,
                                                  const ViewIdx view,
                                                  const double par,
                                                  const bool byPassCache,
                                                  const ImageBitDepthEnum outputClipPrefDepth,
                                                  const ImagePlaneDesc & outputClipPrefsComps,
                                                  const ComponentsNeededMapPtr & compsNeeded,
                                                  const std::bitset<4>& processChannels,
                                                  const ImagePlanesToRenderPtr & planes);


    ///These are the image passed to the plug-in to render
    /// - fullscaleMappedImage is the fullscale image remapped to what the plugin can support (components/bitdepth)
    /// - downscaledMappedImage is the downscaled image remapped to what the plugin can support (components/bitdepth wise)
    /// - fullscaleMappedImage is pointing to "image" if the plug-in does support the renderscale, meaning we don't use it.
    /// - Similarly downscaledMappedImage is pointing to "downscaledImage" if the plug-in doesn't support the render scale.
    ///
    /// - renderMappedImage is what is given to the plug-in to render the image into,it is mapped to an image that the plug-in
    ///can render onto (good scale, good components, good bitdepth)
    ///
    /// These are the possible scenarios:
    /// - 1) Plugin doesn't need remapping and doesn't need downscaling
    ///    * We render in downscaledImage always, all image pointers point to it.
    /// - 2) Plugin doesn't need remapping but needs downscaling (doesn't support the renderscale)
    ///    * We render in fullScaleImage, fullscaleMappedImage points to it and then we downscale into downscaledImage.
    ///    * renderMappedImage points to fullScaleImage
    /// - 3) Plugin needs remapping (doesn't support requested components or bitdepth) but doesn't need downscaling
    ///    * renderMappedImage points to downscaledMappedImage
    ///    * We render in downscaledMappedImage and then convert back to downscaledImage with requested comps/bitdepth
    /// - 4) Plugin needs remapping and downscaling
    ///    * renderMappedImage points to fullScaleMappedImage
    ///    * We render in fullScaledMappedImage, then convert into "image" and then downscale into downscaledImage.
    RenderingFunctorRetEnum renderHandler(const EffectTLSDataPtr& tls,
                                          const unsigned int mipmapLevel,
                                          const bool renderFullScaleThenDownscale,
                                          const bool isSequentialRender,
                                          const bool isRenderResponseToUserInteraction,
                                          const RectI & renderMappedRectToRender,
                                          const RectI & downscaledRectToRender,
                                          const bool byPassCache,
                                          const ImageBitDepthEnum outputClipPrefDepth,
                                          const ImagePlaneDesc & outputClipPrefsComps,
                                          const std::bitset<4>& processChannels,
                                          const ImagePtr & originalInputImage,
                                          const ImagePtr & maskImage,
                                          const ImagePremultiplicationEnum originalImagePremultiplication,
                                          ImagePlanesToRender & planes);

    static bool aborted(bool isRenderResponseToUserInteraction,
                        const AbortableRenderInfoPtr& abortInfo,
                        const EffectInstancePtr& treeRoot)  WARN_UNUSED_RETURN;

    /*
     * @brief Gives some nodes whose output is RGBA their alpha-only color inputs as RGBA, as Merge 2 asked for its
     * inputs, whatever components the plug-in asks for (openfx-misc's Merge 3, KeyMix 2 and AddMix ask for their own),
     * so that they render as in Natron 2.5; Natron converts them as the project does (Project::getAlphaToColor()). Not
     * the Roto and RotoPaint nodes themselves, which copy the channels that they don't draw from their Bg as it is.
     * - In a project with "Natron 2.5 Alpha to Color": Merge, KeyMix and AddMix (readsAlphaOnlyInputsItself()),
     *   (a, a, a, a) (#3059), also the nodes that the project didn't save, the new ones and those inside the bundled
     *   PyPlugs. The other plug-ins get what they ask for, as in Natron 2.5.
     * - Inside the trees of the Roto and RotoPaint nodes (the nodes that Node::usesAlpha0ToConvertFromRGBToRGBA()
     *   marks, the OpenFX Roto nodes included): (a, a, a, a) with the setting (#3053), (0, 0, 0, a), as Merge 3 reads
     *   it, otherwise; and their RGB inputs, which Natron converts with alpha 0 (the marker), so that a Roto over an RGB
     *   image draws its alpha.
     * checkMetadata() then maps them to the components that the plug-in supports on that input.
     */
    void mapColorInputsToRGBA(NodeMetadata &metadata);

    void checkMetadata(NodeMetadata &metadata);
};


/**
 * @brief Replaces image by replacement in the image cache (Cache::swapOrInsert()), if image is in one. Returns the image
 * that the cache holds for it: replacement, or the one that another thread put there first (#2556), or replacement if
 * image is in no cache.
 **/
ImagePtr replaceCachedImage(const ImagePtr& image, const ImagePtr& replacement);

/**
 * @brief Grows image, which an OfxImage holds (Image::BufferPin), to contain bounds: a grown copy replaces it in the
 * cache (#2556). Returns the image of the cache that replaces it, grown: the copy, or the image that another thread put
 * there first, grown in place, or copied again if it is pinned too.
 **/
ImagePtr growPinnedImage(const ImagePtr& image, const RectI& bounds, bool fillWithBlackAndTransparent, bool setBitmapTo1);

NATRON_NAMESPACE_EXIT

#endif // Engine_EffectInstancePrivate_h
