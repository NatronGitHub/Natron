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

#ifndef Natron_Engine_ViewerInstancePrivate_h
#define Natron_Engine_ViewerInstancePrivate_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include "ViewerInstance.h"

#include <map>
#include <memory>
#include <set>
#include <vector>
#include <cmath>
#include <cassert>
#include <algorithm> // min, max
#include <limits>

#include <QMutex>
#include <QWaitCondition>
#include <QReadWriteLock>
#include <QThread>
#include <QCoreApplication>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/OutputSchedulerThread.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/FrameEntry.h"
#include "Engine/Settings.h"
#include "Engine/Image.h"
#include "Engine/TextureRect.h"
#include "Engine/UpdateViewerParams.h"
#include "Engine/EngineFwd.h"

#define GAMMA_LUT_NB_VALUES 1023

NATRON_NAMESPACE_ENTER

/**
 * @brief The lookup table of x^(1/gamma) used to convert images to 8-bit viewer textures.
 * It is immutable, so that a render keeps using the table of the gamma of its cache key while the user
 * changes the gamma (#1114).
 **/
class GammaLut
{
public:
    explicit GammaLut(double gamma)
        : _gamma(gamma)
        , _lut(GAMMA_LUT_NB_VALUES + 1)
    {
        if (gamma <= 0) {
            // gamma = 0: everything is zero, except gamma(1)=1
            std::fill(_lut.begin(), _lut.begin() + GAMMA_LUT_NB_VALUES, 0.f);
            _lut[GAMMA_LUT_NB_VALUES] = 1.f;

            return;
        }
        for (int position = 0; position <= GAMMA_LUT_NB_VALUES; ++position) {
            double parametricPos = double(position) / GAMMA_LUT_NB_VALUES;
            double value = std::pow(parametricPos, 1. / gamma);
            // set that in the lut
            _lut[position] = (float)std::max( 0., std::min(1., value) );
        }
    }

    double getGamma() const
    {
        return _gamma;
    }

    float lookup(float value) const
    {
        if (value < 0.) {
            return 0.;
        } else if (value > 1.) {
            return 1.;
        } else {
            int i = (int)(value * GAMMA_LUT_NB_VALUES);
            assert(0 <= i && i <= GAMMA_LUT_NB_VALUES);
            float alpha = std::max( 0.f, std::min(value * GAMMA_LUT_NB_VALUES - i, 1.f) );
            float a = _lut[i];
            float b = (i  < GAMMA_LUT_NB_VALUES) ? _lut[i + 1] : 0.f;

            return a * (1.f - alpha) + b * alpha;
        }
    }

private:
    const double _gamma;
    std::vector<float> _lut;
};

typedef std::shared_ptr<const GammaLut> GammaLutConstPtr;

struct AbortableRenderInfo_CompareAge
{
    bool operator() (const AbortableRenderInfoPtr & lhs,
                     const AbortableRenderInfoPtr & rhs) const
    {
        return lhs->getRenderAge() < rhs->getRenderAge();
    }
};

typedef std::set<AbortableRenderInfoPtr, AbortableRenderInfo_CompareAge> OnGoingRenders;


struct RenderViewerArgs
{
    RenderViewerArgs(const ImageConstPtr &inputImage_,
                     const ImageConstPtr &matteImage_,
                     DisplayChannelsEnum channels_,
                     ImagePremultiplicationEnum srcPremult_,
                     int bitDepth_,
                     double gain_,
                     double gamma_,
                     const GammaLutConstPtr& gammaLut_,
                     double offset_,
                     const Color::Lut* srcColorSpace_,
                     const Color::Lut* colorSpace_,
                     int alphaChannelIndex_,
                     bool renderOnlyRoI_,
                     std::size_t tileRowElements_)
        : inputImage(inputImage_)
        , matteImage(matteImage_)
        , channels(channels_)
        , srcPremult(srcPremult_)
        , bitDepth(bitDepth_)
        , gain(gain_)
        , gamma(gamma_)
        , gammaLut(gammaLut_)
        , offset(offset_)
        , srcColorSpace(srcColorSpace_)
        , colorSpace(colorSpace_)
        , alphaChannelIndex(alphaChannelIndex_)
        , renderOnlyRoI(renderOnlyRoI_)
        , tileRowElements(tileRowElements_)
    {
    }

    ImageConstPtr inputImage;
    ImageConstPtr matteImage;
    DisplayChannelsEnum channels;
    ImagePremultiplicationEnum srcPremult;
    int bitDepth;
    double gain;
    double gamma;
    GammaLutConstPtr gammaLut; // the table for gamma, used by the 8-bit conversion
    double offset;
    const Color::Lut* srcColorSpace;
    const Color::Lut* colorSpace;
    int alphaChannelIndex;
    bool renderOnlyRoI;
    std::size_t tileRowElements;
};

struct MinMaxVal
{
    MinMaxVal(double min_,
              double max_)
        : min(min_)
        , max(max_)
    {
    }

    MinMaxVal()
        : min( std::numeric_limits<double>::max() )
        , max( std::numeric_limits<double>::lowest() )
    {
    }

    double min;
    double max;
};

// The conversion of an image tile to a viewer texture, and the autocontrast range, declared here
// (and not static in ViewerInstance.cpp) so that the unit tests can call them (Tests/ViewerTexture_Test.cpp).

/// Converts the tile of args.inputImage to an 8-bit RGBA texture (BGRA U32 pixels). viewer is unused.
/// Unless args.renderOnlyRoI, the part of the tile buffer that roi does not cover is cleared to transparent black.
void scaleToTexture8bits(const RectI& roi,
                         const RenderViewerArgs & args,
                         ViewerInstance* viewer,
                         const UpdateViewerParams::CachedTile& tile,
                         U32* output);

/// Converts the tile of args.inputImage to a 32-bit float RGBA texture.
/// Unless args.renderOnlyRoI, the part of the tile buffer that roi does not cover is cleared to transparent black.
void scaleToTexture32bits(const RectI& roi,
                          const RenderViewerArgs & args,
                          const UpdateViewerParams::CachedTile& tile,
                          float *output);

/// The range of the values shown by the viewer in the given display channels, before the gain and offset are
/// applied, as the texture paths compute them: 8/16-bit values in [0,1], the colour channels converted to linear
/// with srcColorSpace, and alpha (A display: channel alphaChannelIndex) never converted with a LUT.
/// Only the finite values count: a NaN or infinite channel is left out of the range.
/// If rect is empty or has no finite value, min > max on return.
MinMaxVal findAutoContrastVminVmax(const ImagePtr inputImage,
                                   const Color::Lut* srcColorSpace,
                                   DisplayChannelsEnum channels,
                                   int alphaChannelIndex,
                                   const RectI & rect);

/// Auto contrast: the gain and offset (value * gain + offset) that show range, the result of
/// findAutoContrastVminVmax(), in [0, 1], whatever its sign. A constant image (min == max) is shown white if it is
/// positive, black otherwise; an empty range (min > max) gets gain 1 and offset 0.
struct AutoContrastGainOffset
{
    double gain;
    double offset;
};

AutoContrastGainOffset autoContrastGainOffset(const MinMaxVal& range);

/// While painting, the viewer draws over the texture of its last render (last) and redraws only the bounding box of
/// the stroke: true if that texture can be reused for the render of params, whose texture covers rect.
bool canReuseLastPaintTexture(const UpdateViewerParams& last,
                              const UpdateViewerParams& params,
                              const TextureRect& rect);

/// When the texture of the last render is reused while painting: a copy of its buffer (srcBuf, which covers srcRect)
/// in a new buffer of dstBytesCount bytes for dstRect, which contains srcRect (the rest is transparent black), or null
/// if the allocation failed. The render draws into its copy: the main thread may still be uploading the buffer of the
/// last render to the GPU (#2209).
unsigned char* copyLastPaintTexture(const TextureRect& srcRect,
                                    const unsigned char* srcBuf,
                                    const TextureRect& dstRect,
                                    std::size_t dstBytesCount,
                                    ImageBitDepthEnum bitdepth);

/// While painting: the texture buffer of the render of params, whose tile covers tile->rect. A copy of the buffer of
/// the last render (last, null if none) if its texture can be reused (canReuseLastPaintTexture(), copyLastPaintTexture()),
/// else a new transparent black buffer. Either way params own it (mustFreeRamBuffer), never the buffer of last, which
/// the main thread may still be uploading (#2209). Returns true if the texture of last was reused; tile->ramBuffer is
/// null if the allocation failed.
bool allocatePaintTexture(const UpdateViewerParams* last,
                          UpdateViewerParams* params,
                          UpdateViewerParams::CachedTile* tile);

struct ViewerInstance::ViewerInstancePrivate
    : public QObject, public LockManagerI<FrameEntry>
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:

    ViewerInstancePrivate(const ViewerInstance* parent)
        : instance(parent)
        , uiContext(NULL)
        , forceRenderMutex()
        , forceRender()
        , isViewerPausedMutex()
        , isViewerPaused()
        , viewerParamsMutex()
        , viewerParamsGain(1.)
        , viewerParamsGamma(1.)
        , viewerParamsLut(eViewerColorSpaceSRGB)
        , viewerParamsAutoContrast(false)
        , viewerParamsChannels()
        , viewerParamsLayer( ImagePlaneDesc::getRGBAComponents() )
        , viewerParamsAlphaLayer( ImagePlaneDesc::getRGBAComponents() )
        , viewerParamsAlphaChannelName("a")
        , viewerMipmapLevel(0)
        , fullFrameProcessingEnabled(false)
        , activateInputChangedFromViewer(false)
        , gammaLookupMutex()
        , gammaLookup()
        , lastRenderParamsMutex()
        , lastRenderParams()
        , partialUpdateRects()
        , viewportCenter()
        , viewportCenterSet(false)
        , isDoingPartialUpdates(false)
        , renderAgeMutex()
        , renderAge()
        , displayAge()
    {
        for (int i = 0; i < 2; ++i) {
            forceRender[i] = false;
            renderAge[i] = 1;
            displayAge[i] = 0;
            isViewerPaused[i] = false;
            viewerParamsChannels[i] = eDisplayChannelsRGB;
        }
    }

    void redrawViewer()
    {
        Q_EMIT mustRedrawViewer();
    }

public:

    virtual void lock(const FrameEntryPtr& entry) OVERRIDE FINAL
    {
        QMutexLocker l(&textureBeingRenderedMutex);
        std::list<FrameEntryPtr>::iterator it =
            std::find(textureBeingRendered.begin(), textureBeingRendered.end(), entry);

        while ( it != textureBeingRendered.end() ) {
            textureBeingRenderedCond.wait(l.mutex());
            it = std::find(textureBeingRendered.begin(), textureBeingRendered.end(), entry);
        }
        ///Okay the image is not used by any other thread, claim that we want to use it
        assert( it == textureBeingRendered.end() );
        textureBeingRendered.push_back(entry);
    }

    virtual bool tryLock(const FrameEntryPtr& entry) OVERRIDE FINAL
    {
        QMutexLocker l(&textureBeingRenderedMutex);
        std::list<FrameEntryPtr>::iterator it =
            std::find(textureBeingRendered.begin(), textureBeingRendered.end(), entry);

        if ( it != textureBeingRendered.end() ) {
            return false;
        }
        ///Okay the image is not used by any other thread, claim that we want to use it
        assert( it == textureBeingRendered.end() );
        textureBeingRendered.push_back(entry);

        return true;
    }

    virtual void unlock(const FrameEntryPtr& entry) OVERRIDE FINAL
    {
        QMutexLocker l(&textureBeingRenderedMutex);
        std::list<FrameEntryPtr>::iterator it =
            std::find(textureBeingRendered.begin(), textureBeingRendered.end(), entry);

        ///The image must exist, otherwise this is a bug
        assert( it != textureBeingRendered.end() );
        textureBeingRendered.erase(it);
        ///Notify all waiting threads that we're finished
        textureBeingRenderedCond.wakeAll();
    }

    /**
     * @brief Returns the current render age of the viewer (a simple counter incrementing at each request).
     * The age is then incremented so the next call to getRenderAge will return the current value plus one.
     **/
    AbortableRenderInfoPtr createNewRenderRequest(int texIndex,
                                                  bool canAbort)
    {
        QMutexLocker k(&renderAgeMutex);
        U64 ret = renderAge[texIndex];

        if ( renderAge[texIndex] == std::numeric_limits<U64>::max() ) {
            renderAge[texIndex] = 0;
        } else {
            ++renderAge[texIndex];
        }

        // interactive: the current frame, playback and paint strokes, whose stall is reported in a dialog in GUI mode
        AbortableRenderInfoPtr info = AbortableRenderInfo::create(canAbort, ret, true /*isInteractive*/);

        return info;
    }

    /**
     * @brief We keep track of ongoing renders internally. This function is called only by non
     * abortable renders to determine if we should abort anyway because the render is no longer interesting.
     **/
    bool isLatestRender(int texIndex,
                        U64 age) const
    {
        QMutexLocker k(&renderAgeMutex);

        return !currentRenderAges[texIndex].empty() && ( *currentRenderAges[texIndex].rbegin() )->getRenderAge() == age;
    }

    /**
     * @brief Whether the render of this age is at least as recent as what the viewer displays (true), or a more recent
     * request is already displayed, or failed (false).
     **/
    bool checkAgeNoUpdate(int texIndex,
                          U64 age) const
    {
        QMutexLocker k(&renderAgeMutex);

        assert(age <= renderAge[texIndex]);
        if (age >= displayAge[texIndex]) {
            return true;
        } else {
            return false;
        }
    }

    /**
     * @brief To be called when a render is about to end (either because of a failure or of success).
     * If there was already a more recent render that had finished rendering, we return false meaning
     * it should not continue further for the current render and not redraw the viewer.
     * On the other hand, if we're the most recent render request, we return true and update the last
     * render age, meaning we should redraw the viewer.
     **/
    bool checkAndUpdateDisplayAge(int texIndex,
                                  U64 age)
    {
        QMutexLocker k(&renderAgeMutex);

        assert(age <= renderAge[texIndex]);
        if (age <= displayAge[texIndex]) {
            return false;
        }
        displayAge[texIndex] = age;

        return true;
    }

    bool addOngoingRender(int texIndex,
                          const AbortableRenderInfoPtr& abortInfo)
    {
        QMutexLocker k(&renderAgeMutex);

        if ( !currentRenderAges[texIndex].empty() && ( ( *currentRenderAges[texIndex].rbegin() )->getRenderAge() >= abortInfo->getRenderAge() ) ) {
            return false;
        }
        currentRenderAges[texIndex].insert(abortInfo);

        return true;
    }

    bool removeOngoingRender(int texIndex,
                             U64 age)
    {
        QMutexLocker k(&renderAgeMutex);

        for (OnGoingRenders::iterator it = currentRenderAges[texIndex].begin(); it != currentRenderAges[texIndex].end(); ++it) {
            if ( (*it)->getRenderAge() == age ) {
                currentRenderAges[texIndex].erase(it);

                return true;
            }
        }

        return false;
    }

    /**
     * @brief addOngoingRender(), then removeOngoingRender() however the render ends. A render that stayed in the list
     * after an exception would be the oldest one for good, and an abort that keeps the oldest one would abort all the
     * renders to come.
     **/
    class OngoingRender_RAII
    {
        ViewerInstancePrivate* _imp;
        const int _texIndex;
        const U64 _age;
        const bool _added;

    public:

        OngoingRender_RAII(ViewerInstancePrivate* imp,
                           int texIndex,
                           const AbortableRenderInfoPtr& abortInfo)
            : _imp(imp)
            , _texIndex(texIndex)
            , _age( abortInfo->getRenderAge() )
            , _added( imp->addOngoingRender(texIndex, abortInfo) )
        {
        }

        OngoingRender_RAII(const OngoingRender_RAII&) = delete;
        OngoingRender_RAII& operator=(const OngoingRender_RAII&) = delete;

        ~OngoingRender_RAII()
        {
            if (_added) {
                _imp->removeOngoingRender(_texIndex, _age);
            }
        }

        // false if a more recent render is already in progress
        bool isAdded() const
        {
            return _added;
        }
    };

    /**
     * @brief Returns the gamma LUT for the given gamma. The last one is kept, so that renders with the same gamma
     * share it. Each render gets the LUT of the gamma of its cache key (#1114): the gamma may change during the render.
     **/
    GammaLutConstPtr getGammaLut(double gamma) const
    {
        QMutexLocker k(&gammaLookupMutex);
        if ( !gammaLookup || (gammaLookup->getGamma() != gamma) ) {
            gammaLookup = std::make_shared<const GammaLut>(gamma);
        }

        return gammaLookup;
    }

public Q_SLOTS:

    /**
     * @brief Slot called internally by the renderViewer() function when it wants to refresh the OpenGL viewer.
     * Do not call this yourself.
     **/
    void updateViewer(UpdateViewerParamsPtr params);

Q_SIGNALS:

    void mustRedrawViewer();

public:
    const ViewerInstance* const instance;
    OpenGLViewerI* uiContext; // written in the main thread before render thread creation, accessed from render thread
    mutable QMutex forceRenderMutex; //< protects forceRender
    bool forceRender[2]; /*!< true when we want to by-pass the cache*/
    mutable QMutex isViewerPausedMutex; //< protects isViewerPaused
    bool isViewerPaused[2]; /*!< When true we should no longer refresh the viewer */

    // updateViewer: stuff for handling the execution of updateViewer() in the main thread, @see UpdateViewerParams
    //is always called on the main thread, but the thread running renderViewer MUST
    //wait the entire time. This flag is here to make the renderViewer() thread wait
    //until the texture upload is finished by the main thread.


    // viewerParams: The viewer parameters that may be accessed from the GUI
    // protects the viewerParams* members, viewerMipmapLevel, fullFrameProcessingEnabled, partialUpdateRects,
    // viewportCenter(Set) and isDoingPartialUpdates; taken before gammaLookupMutex
    mutable QMutex viewerParamsMutex;
    double viewerParamsGain;           /*!< Current gain setting in the GUI. Not affected by autoContrast. */
    double viewerParamsGamma;          /*!< Current gamma setting in the GUI. Not affected by autoContrast. */
    ViewerColorSpaceEnum viewerParamsLut; /*!< a value coding the current color-space used to render.
                                                 0 = sRGB ,  1 = linear , 2 = Rec 709*/
    bool viewerParamsAutoContrast;
    DisplayChannelsEnum viewerParamsChannels[2];
    ImagePlaneDesc viewerParamsLayer;
    ImagePlaneDesc viewerParamsAlphaLayer;
    std::string viewerParamsAlphaChannelName;
    unsigned int viewerMipmapLevel; //< the mipmap level the viewer should render at (0 == no downscaling)
    bool fullFrameProcessingEnabled;

    ///Only accessed from MT
    bool activateInputChangedFromViewer;
    // protects textureBeingRendered: a texture is rendered by one thread at a time, the others wait on
    // textureBeingRenderedCond (lock(), unlock())
    mutable QMutex textureBeingRenderedMutex;
    QWaitCondition textureBeingRenderedCond;
    std::list<FrameEntryPtr> textureBeingRendered; ///< a list of all the texture being rendered simultaneously
    mutable QMutex gammaLookupMutex; //< a leaf, taken after viewerParamsMutex
    mutable GammaLutConstPtr gammaLookup; // protected by gammaLookupMutex

    //When painting, this is the last texture we've drawn onto so that we can update only the specific portion needed
    mutable QMutex lastRenderParamsMutex; //< protects lastRenderParams
    UpdateViewerParamsPtr lastRenderParams[2];

    /*
     * @brief If this list is not empty, this is the list of canonical rectangles we should update on the viewer, completely
     * disregarding the RoI. This is protected by viewerParamsMutex
     */
    std::list<RectD> partialUpdateRects;

    /*
     * @brief If set, the viewport center will be updated to this point upon the next update of the texture, this is protected by
     * viewerParamsMutex
     */
    Point viewportCenter;
    bool viewportCenterSet;

    //True if during tracking
    bool isDoingPartialUpdates;
    mutable QMutex renderAgeMutex; // protects renderAge lastRenderAge currentRenderAges
    U64 renderAge[2];
    U64 displayAge[2];

    //A priority list recording the ongoing renders. This is used for abortable renders (i.e: when moving a slider or scrubbing the timeline)
    //The purpose of this is to always at least keep 1 active render (non abortable) and abort more recent renders that do no longer make sense
    OnGoingRenders currentRenderAges[2];
};

NATRON_NAMESPACE_EXIT


#endif // ifndef Natron_Engine_ViewerInstancePrivate_h
