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

#ifndef NATRON_ENGINE_IMAGE_H
#define NATRON_ENGINE_IMAGE_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <memory>
#include <vector>
#include <map>
#include <algorithm> // min, max
#include <atomic>
#include <bitset>

#include "Global/GlobalDefines.h"

CLANG_DIAG_OFF(deprecated)
#include <QHash>
CLANG_DIAG_ON(deprecated)
#include <QMutex>
#include <QReadWriteLock>

#include "Engine/ImageKey.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/ImageParams.h"
#include "Engine/CacheEntry.h"
#include "Engine/OutputSchedulerThread.h"
#include "Engine/RectD.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"

namespace OFX { namespace Host { namespace ImageEffect { class GPUImage; } } } // ofxhGPUImage.h


NATRON_NAMESPACE_ENTER


class GenericAccess
{
public:

    GenericAccess() {}

    virtual ~GenericAccess()
    {
    }
};

class Bitmap
{
public:
    Bitmap(const RectI & bounds)
        : _bounds(bounds)
        , _map( bounds.area() )
        , _dirtyZone()
        , _dirtyZoneSet(false)
    {
        //Do not assert !rod.isNull() : An empty image can be created for entries that correspond to
        // "identities" images (i.e: images that are just a link to another image). See EffectInstance :
        // "!!!Note that if isIdentity is true it will allocate an empty image object with 0 bytes of data."
        //assert(!rod.isNull());
        std::fill(_map.begin(), _map.end(), 0);
    }

    Bitmap()
        : _bounds()
        , _map()
        , _dirtyZone()
        , _dirtyZoneSet(false)
    {
    }

    void initialize(const RectI & bounds)
    {
        _bounds = bounds;
        _map.resize( _bounds.area() );

        std::fill(_map.begin(), _map.end(), 0);
    }

    ~Bitmap()
    {
    }

    void setTo1()
    {
        std::fill(_map.begin(), _map.end(), 1);
    }

    const RectI & getBounds() const
    {
        return _bounds;
    }

#if NATRON_ENABLE_TRIMAP
    void minimalNonMarkedRects_trimap(const RectI & roi, std::list<RectI>& ret, bool* isBeingRenderedElsewhere) const;
    RectI minimalNonMarkedBbox_trimap(const RectI & roi, bool* isBeingRenderedElsewhere) const;
#endif

    void minimalNonMarkedRects(const RectI & roi, std::list<RectI>& ret) const;
    RectI minimalNonMarkedBbox(const RectI & roi) const;

    // returns true if the roi only contains 0s
    bool isNonMarked(const RectI & roi) const;

    ///Fill with 1 the roi
    void markForRendered(const RectI & roi) { markFor(roi, 1); }

#if NATRON_ENABLE_TRIMAP
    ///Fill with 2 the roi
    void markForRendering(const RectI & roi);

    ///Set to 0 the pixels marked as being rendered (2), and return how many there were
    std::size_t clearPixelsBeingRendered();
#endif

    void clear(const RectI& roi) { markFor(roi, 0); }

    void swap(Bitmap& other);

    const char* getBitmap() const
    {
        return &_map.front();
    }

    char* getBitmap()
    {
        return &_map.front();
    }

    const char* getBitmapAt(int x, int y) const;
    char* getBitmapAt(int x, int y);

    void copyRowPortion(int x1, int x2, int y, const Bitmap& other);

    void copyBitmapPortion(const RectI& roi, const Bitmap& other);

    void setDirtyZone(const RectI& zone)
    {
        _dirtyZone = zone;
        _dirtyZoneSet = true;
    }

private:
    void markFor(const RectI & roi, char value);

private:
    RectI _bounds;
    std::vector<char> _map;

    /**
     * This represents the zone that has potentially something to render. In minimalNonMarkedRects
     * we intersect the region of interest with the dirty zone. This is useful to optimize the bitmap checking
     * when we are sure multiple threads are not using the image and we have a very small RoI to render.
     * For now it's only used for the rotopaint while painting.
     **/
    RectI _dirtyZone;
    bool _dirtyZoneSet;
};

class Image
    : public CacheEntryHelper<unsigned char, ImageKey, ImageParams>, public BufferableObject
{
public:

    Image(const ImageKey & key,
          const ImageParamsPtr &  params,
          const CacheAPI* cache);


    /*This constructor can be used to allocate a local Image. The deallocation should
       then be handled by the user. Note that no view number is passed in parameter
       as it is not needed.*/
    Image(const ImagePlaneDesc& components,
          const RectD & regionOfDefinition,    //!< rod in canonical coordinates
          const RectI & bounds,    //!< bounds in pixel coordinates
          unsigned int mipmapLevel,
          double par,
          ImageBitDepthEnum bitdepth,
          ImagePremultiplicationEnum premult,
          ImageFieldingOrderEnum fielding,
          bool useBitmap = false,
          StorageModeEnum storage = eStorageModeRAM,
          U32 textureTarget = GL_TEXTURE_2D);

    //Same as above but parameters are in the ImageParams object
    Image(const ImageKey & key,
          const ImageParamsPtr& params);

    struct OnGPU {};
    /// The output of a GPU render that stays on the GPU for the next node (GPUChain.h): no pixels in RAM (isRAMValid()
    /// is false) until allocateRAM(), and no bitmap. The render then gives it its GPU image: setGPUImage().
    Image(const ImageKey & key,
          const ImageParamsPtr& params,
          OnGPU);

    virtual ~Image();

    bool usesBitMap() const { return _useBitmap; }

    typedef std::shared_ptr<OFX::Host::ImageEffect::GPUImage> GPUImagePtr;

    /**
     * @brief The pixels are in RAM, as for every image but those of a chain of GPU renders, whose pixels are only in
     * getGPUImage(). The accesses to the pixels (ReadAccess, WriteAccess, BufferPin) and the methods that read or write
     * them throw std::runtime_error then: call OpenGLFrameLease::ensureRAM() first. Such an image belongs to one render of a frame: only the thread of the frame
     * uses it, and it is never in the cache.
     **/
    bool isRAMValid() const { return _ramValid; }

    /// the pixels are in RAM, or still on the GPU (the OpenGL render that read the image last took its texture)
    bool hasPixels() const;

    /// the copy of the pixels on a GPU, or null: ordered in its context (or queue), maybe not finished yet, which whoever
    /// reads it back waits for. producer rendered it; fixNaNs: its NaNs are to be converted when the
    /// pixels are copied to RAM (EffectInstance::convertNaNs()), as they would have been after the render
    void setGPUImage(const GPUImagePtr& image, const EffectInstancePtr& producer, bool fixNaNs);
    const GPUImagePtr& getGPUImage() const { return _gpuImage; }
    EffectInstancePtr getGPUProducer() const { return _gpuProducer.lock(); }
    bool mustFixGPUNaNs() const { return _gpuFixNaNs; }

    /// allocates the RAM of an OnGPU image, which must then be written (may throw std::bad_alloc), or gives it back
    void allocateRAM();
    void releaseRAM();

    /**
     * @brief Whether every pixel of the image is rendered (always if it uses no bitmap)
     **/
    virtual bool isComplete() const OVERRIDE FINAL
    {
        std::list<RectI> rest;
        // the bounds and the bitmap under one lock (it is recursive), so that the image doesn't grow between the two
        QReadLocker k(&_entryLock);
        getRestToRender(_bounds, rest);

        return rest.empty();
    }

    StorageModeEnum getStorageMode() const
    {
        return _params->getStorageInfo().mode;
    }

    virtual void onMemoryAllocated(bool diskRestoration) OVERRIDE FINAL;
    // the key of an image of an ordinary render, not of a thumbnail render (ImageKey::_thumbnail)
    static ImageKey makeKey(const CacheEntryHolder* holder,
                            U64 nodeHashKey,
                            bool frameVaryingOrAnimated,
                            double time,
                            ViewIdx view,
                            bool draftMode,
                            bool fullScaleWithDownscaleInputs);
    static ImageParamsPtr makeParams(const RectD & rod,    // the image rod in canonical coordinates
                                                     const double par,
                                                     unsigned int mipmapLevel,
                                                     bool isRoDProjectFormat,
                                                     const ImagePlaneDesc& components,
                                                     ImageBitDepthEnum bitdepth,
                                                     ImagePremultiplicationEnum premult,
                                                     ImageFieldingOrderEnum fielding,
                                                     StorageModeEnum storage = eStorageModeRAM,
                                                     U32 textureTarget = GL_TEXTURE_2D);
    static ImageParamsPtr makeParams(const RectD & rod,    // the image rod in canonical coordinates
                                                     const RectI& bounds,
                                                     const double par,
                                                     unsigned int mipmapLevel,
                                                     bool isRoDProjectFormat,
                                                     const ImagePlaneDesc& components,
                                                     ImageBitDepthEnum bitdepth,
                                                     ImagePremultiplicationEnum premult,
                                                     ImageFieldingOrderEnum fielding,
                                                     StorageModeEnum storage = eStorageModeRAM,
                                                     U32 textureTarget = GL_TEXTURE_2D);

    // ImageParamsPtr getParams() const WARN_UNUSED_RETURN;

    /**
     * @brief Resizes this image so it contains newBounds, copying all the content of the current bounds of the image into
     * a new buffer. This is not thread-safe and should be called only while under an ImageLocker.
     * The buffer of an image that a BufferPin holds can't change: the image is then left as it is, and *pinned is set
     * to true (the caller resizes a copy instead, copyAndResizeIfNeeded()). pinned may be NULL only for an image that
     * no BufferPin holds: one that no OfxImage was given, or one whose lock the caller holds for writing (no BufferPin
     * is made meanwhile), after it checked isPinned().
     **/
    bool ensureBounds(const RectI& newBounds, bool fillWithBlackAndTransparent = false, bool setBitmapTo1 = false,
                      bool* pinned = nullptr);

    /**
     * @brief Same as ensureBounds() except that if a resize is needed, it will do the resize in the output image instead to avoid taking the
     * write lock from this image.
     **/
    bool copyAndResizeIfNeeded(const RectI& newBounds, bool fillWithBlackAndTransparent, bool setBitmapTo1, ImagePtr* output);

    /**
     * @brief The same, always: *output is a copy of this image, whose bounds contain newBounds and those of the image.
     **/
    void copyAndResize(const RectI& newBounds, bool fillWithBlackAndTransparent, bool setBitmapTo1, ImagePtr* output);

#if NATRON_ENABLE_TRIMAP
    /**
     * @brief Like copyAndResizeIfNeeded(), except that the pixels that renders of this image are rendering
     * (PIXEL_UNAVAILABLE) stay so in the copy, for a copy that replaces this image in the cache while a BufferPin holds
     * it (growPinnedImage()): those renders give their pixels to the copy when they end (forwardRenderedPixels()),
     * nothing that they render is rendered again in the copy, and the renders of the copy wait for those pixels. The
     * copy is recorded as a replacement of this image together with the copy of the bitmap, under the lock that
     * markForRenderingCountingReplacements() takes. The caller then calls setReplacedImage(), before any other thread
     * can see the copy.
     **/
    bool copyAndResizeForReplacementIfNeeded(const RectI& newBounds, bool fillWithBlackAndTransparent, bool setBitmapTo1,
                                             ImagePtr* output);

    /**
     * @brief Reads the pixels of roi left to render, as getRestToRender_trimap(), marks them as being rendered, and
     * returns how many copies have replaced this image so far, all under the lock that a copy takes
     * (copyAndResizeForReplacementIfNeeded()): the copies made later have those pixels as being rendered, and get them
     * from forwardRenderedPixels() with that number as firstReplacement; the earlier ones have them as not rendered
     * (their renders render them).
     **/
    std::size_t markForRenderingCountingReplacements(const RectI& roi, std::list<RectI>* restToRender, bool* isBeingRenderedElsewhere);

    /**
     * @brief Once a render of rects into this image has ended and marked them, as rendered or not, gives them to the
     * copies that replaced this image from firstReplacement on, and to the copies of those copies (each copy is a
     * replacement of all the images that it replaced, setReplacedImage()), where they are still being rendered:
     * rendered, with the pixels of this image, or not rendered. Appends each copy given pixels to forwardedTo, whose
     * waiting renders the caller wakes up.
     **/
    void forwardRenderedPixels(const std::list<RectI>& rects, bool rendered, std::size_t firstReplacement,
                               std::list<ImagePtr>* forwardedTo) const;

    /// the images that this copy replaced in the cache, directly or through other copies, that are still alive
    std::vector<ImagePtr> getReplacedImages() const;

    /**
     * @brief Records that copy (copyAndResizeForReplacementIfNeeded() on replaced) replaces replaced and the images
     * that replaced replaced, and makes it a replacement of those too: their renders give it their pixels even when
     * replaced is gone (no link keeps an image alive). Before the copy is in the cache.
     **/
    static void setReplacedImage(const ImagePtr& copy, const ImagePtr& replaced);

    /**
     * @brief Sets the pixels of roi still being rendered (PIXEL_UNAVAILABLE) to "not rendered", and returns how many
     * there were: for pixels that no render owns any more (EffectInstance::Implementation::waitForImageBeingRenderedElsewhere())
     **/
    std::size_t clearPixelsBeingRendered(const RectI& roi);
#endif

    /**
     * @brief true if a BufferPin holds the image (an OfxImage). Exact under the lock of the image for writing, which a
     * new BufferPin waits for; a BufferPin that goes away may still count (it doesn't take the lock).
     **/
    bool isPinned() const
    {
        return _bufferPins.load() > 0;
    }

private:

    static void resizeInternal(const Image* srcImg,
                               const RectI& srcBounds,
                               const RectI& merge,
                               bool fillWithBlackAndTransparent,
                               bool setBitmapTo1,
                               bool createInCache,
                               ImagePtr* outputImage);

public:

    /**
     * @brief Returns the region of definition of the image in canonical coordinates. It doesn't have any
     * scale applied to it. In order to return the true pixel data window you must call getBounds()
     * WARNING: this is NOT the same definition as in OpenFX, where the Image RoD is always in pixels.
     **/
    const RectD & getRoD() const
    {
        return _rod;
    };

    /**
     * @brief Do not use this. This is used only to circumvent a situation where 2 images of the same hash could have a different RoD
     * to prevent an assert from triggering.
     **/
    void setRoD(const RectD& rod);

    /**
     * @brief Returns the bounds where data is in the image.
     * This is equivalent to calling getRoD().mipmapLevel(getMipmapLevel());
     * but slightly faster since it is stored as a member of the image.
     **/
    RectI getBounds() const
    {
        QReadLocker k(&_entryLock);

        return _bounds;
    };
    virtual size_t size() const OVERRIDE FINAL
    {
        return dataSize() + _bitmapSize.load();
    }

    ///Overridden from BufferableObject
    virtual std::size_t sizeInRAM() const OVERRIDE FINAL
    {
        return size();
    }

    unsigned int getMipmapLevel() const
    {
        return this->_params->getMipmapLevel();
    }

    unsigned int getComponentsCount() const;
    const ImagePlaneDesc& getComponents() const
    {
        return this->_params->getComponents();
    }

    void setBitmapDirtyZone(const RectI& zone);

    /**
     * @brief This function returns true if the components 'from' have enough components to
     * convert to the 'to' components.
     * e.g: RGBA to RGB would return true , the opposite would return false.
     **/
    static bool hasEnoughDataToConvert(ImagePlaneDescEnum from, ImagePlaneDescEnum to);
    static std::string getFormatString(const ImagePlaneDesc& comps, ImageBitDepthEnum depth);
    static std::string getDepthString(ImageBitDepthEnum depth);
    static bool isBitDepthConversionLossy(ImageBitDepthEnum from, ImageBitDepthEnum to);
    ImageBitDepthEnum getBitDepth() const
    {
        return this->_bitDepth;
    }

    ImageFieldingOrderEnum getFieldingOrder() const;

    ImagePremultiplicationEnum getPremultiplication() const;

    double getPixelAspectRatio() const;


    /**
     * @brief Same as getElementsCount(getComponents()) * getBounds().width()
     **/
    unsigned int getRowElements() const;


    /**
     * @brief Lock the image for reading, while this object is living, the image buffer can't be written to.
     * You must ensure that the image will live as long as this object lives otherwise the pointer will be invalidated.
     * You may no longer use the pointer returned by pixelAt once this object dies.
     **/
    class ReadAccess
        : public GenericAccess
    {
        const Image* img;

public:

        ReadAccess(const Image* img)
            : GenericAccess()
            , img(img)
        {
            if (img) {
                img->requireRAM();
                img->lockForRead();
            }
        }

        ReadAccess(const ReadAccess& other)
            : GenericAccess()
            , img(other.img)
        {
            //This is a recursive lock so it doesn't matter if we take it twice
            if (img) {
                img->lockForRead();
            }
        }

        virtual ~ReadAccess()
        {
            if (img) {
                img->unlock();
            }
        }

        /**
         * @brief Access pixels. The pointer must be cast to the appropriate type afterwards.
         **/
        const unsigned char* pixelAt(int x,
                                     int y) const
        {
            assert(img);

            return img->pixelAt(x, y);
        }

        const char* bitmapAt(int x,
                             int y) const
        {
            assert(img);

            return img->getBitmapAt(x, y);
        }

        /// The bounds of the image, which can't change while this object lives
        const RectI& getBounds() const
        {
            assert(img);

            return img->_bounds;
        }
    };

    typedef std::shared_ptr<ReadAccess> ReadAccessPtr;

    /**
     * @brief Lock the image for writing, while this object is living, the image buffer can't be read.
     * You must ensure that the image will live as long as this object lives otherwise the pointer will be invalidated.
     * You may no longer use the pointer returned by pixelAt once this object dies.
     **/
    class WriteAccess
        : public GenericAccess
    {
        Image* img;

public:

        WriteAccess(Image* img)
            : GenericAccess()
            , img(img)
        {
            img->requireRAM();
            img->lockForWrite();
        }

        WriteAccess(const WriteAccess& other)
            : GenericAccess()
            , img(other.img)
        {
            //This is a recursive lock so it doesn't matter if we take it twice
            img->lockForWrite();
        }

        virtual ~WriteAccess()
        {
            img->unlock();
        }

        /**
         * @brief Access pixels. The pointer must be cast to the appropriate type afterwards.
         **/
        unsigned char* pixelAt(int x,
                               int y)
        {
            return img->pixelAt(x, y);
        }

        char* bitmapAt(int x,
                       int y) const
        {
            assert(img);

            return img->getBitmapAt(x, y);
        }

        /// The bounds of the image, which can't change while this object lives
        const RectI& getBounds() const
        {
            assert(img);

            return img->_bounds;
        }
    };

    typedef std::shared_ptr<WriteAccess> WriteAccessPtr;

    /**
     * @brief While it lives, the buffer and the bounds of the image don't change (ensureBounds() doesn't resize it in
     * place), but the image is not locked: other threads may read and write the other pixels of the image, mark them for
     * rendering and mark them as rendered (#2556). What an OfxImage holds while the plug-in uses the image: a plug-in
     * keeps its images across clipGetImage, which may wait for other threads, and a lock held there made the threads
     * that render other parts of the same cached image wait for it. The pixels it may read or write are those that its
     * render owns: rendered ones, or ones that it marked for rendering (the bitmap of the image, NATRON_ENABLE_TRIMAP).
     **/
    class BufferPin
        : public GenericAccess
    {
        const ImagePtr img; // the pin keeps the image alive
        RectI bounds;

    public:

        explicit BufferPin(const ImagePtr& img);
        virtual ~BufferPin();
        BufferPin(const BufferPin&) = delete;
        BufferPin& operator=(const BufferPin&) = delete;

        /// The bounds of the image, which can't change while this object lives
        const RectI& getBounds() const
        {
            return bounds;
        }

        /// Access pixels: the pointer must be cast to the appropriate type
        unsigned char* pixelAt(int x,
                               int y) const
        {
            return img->pixelAt(x, y);
        }
    };

    typedef std::shared_ptr<BufferPin> BufferPinPtr;

    ReadAccess getReadRights() const
    {
        return ReadAccess(this);
    }

    WriteAccess getWriteRights()
    {
        return WriteAccess(this);
    }

    static unsigned char* pixelAtStatic(int x, int y, const RectI& bounds, int nComps, int dataSizeOf, unsigned char* buf);

private:

    friend class ReadAccess;
    friend class WriteAccess;
    friend class BufferPin;

    /// throws std::runtime_error if the pixels are only on the GPU (an error of the caller: see isRAMValid())
    void requireRAM() const;

    /**
     * These are private accessors to the buffer. They may only exclusively called while under the lock
     * of an image.
     **/

    const char* getBitmapAt(int x,
                            int y) const
    {
        return this->_bitmap.getBitmapAt(x, y);
    }

    char* getBitmapAt(int x,
                      int y)
    {
        return this->_bitmap.getBitmapAt(x, y);
    }

    /**
     * @brief Access pixels. The pointer must be cast to the appropriate type afterwards.
     **/
    unsigned char* pixelAt(int x, int y);
    const unsigned char* pixelAt(int x, int y) const;

    /**
     * @brief Locks the image for read/write access, for a short time: never while waiting for another thread. What a
     * plug-in holds across clipGetImage, which may wait for other threads, is a BufferPin, not a lock (#2556): a thread
     * that held an image locked there made the threads that render other pixels of it wait (to mark them for
     * rendering, write them, mark them as rendered), and the thread could be waiting for them.
     **/
    void lockForRead() const ACQUIRE_SHARED(_entryLock)
    {
        _entryLock.lockForRead();
    }

    void lockForWrite() const ACQUIRE(_entryLock)
    {
        _entryLock.lockForWrite();
    }

    void unlock() const RELEASE_GENERIC(_entryLock)
    {
        _entryLock.unlock();
    }

    template <typename SRCPIX, typename DSTPIX, int srcMaxValue, int dstMaxValue>
    static void convertToFormatInternal_sameComps(const RectI & renderWindow,
                                                  const Image & srcImg,
                                                  Image & dstImg,
                                                  ViewerColorSpaceEnum srcColorSpace,
                                                  ViewerColorSpaceEnum dstColorSpace,
                                                  bool copyBitmap);

    template <typename SRCPIX, typename DSTPIX, int srcMaxValue, int dstMaxValue, int srcNComps, int dstNComps>
    static void convertToFormatInternal(const RectI & renderWindow,
                                        const Image & srcImg,
                                        Image & dstImg,
                                        ViewerColorSpaceEnum srcColorSpace,
                                        ViewerColorSpaceEnum dstColorSpace,
                                        int channelForAlpha,
                                        bool useAlpha0,
                                        AlphaToColorEnum alphaToColor,
                                        bool copyBitmap,
                                        bool requiresUnpremult);


    template <typename SRCPIX, typename DSTPIX, int srcMaxValue, int dstMaxValue, int srcNComps, int dstNComps,
              bool requiresUnpremult>
    static void convertToFormatInternalForUnpremult(const RectI & renderWindow,
                                                    const Image & srcImg,
                                                    Image & dstImg,
                                                    ViewerColorSpaceEnum srcColorSpace,
                                                    ViewerColorSpaceEnum dstColorSpace,
                                                    bool useAlpha0,
                                                    AlphaToColorEnum alphaToColor,
                                                    bool copyBitmap,
                                                    int channelForAlpha);


    template <typename SRCPIX, typename DSTPIX, int srcMaxValue, int dstMaxValue, int srcNComps, int dstNComps,
              bool requiresUnpremult, bool useColorspaces>
    static void convertToFormatInternalForColorSpace(const RectI & renderWindow,
                                                     const Image & srcImg,
                                                     Image & dstImg,
                                                     bool copyBitmap,
                                                     bool useAlpha0,
                                                     AlphaToColorEnum alphaToColor,
                                                     ViewerColorSpaceEnum srcColorSpace,
                                                     ViewerColorSpaceEnum dstColorSpace,
                                                     int channelForAlpha);


    template <typename SRCPIX, typename DSTPIX, int srcMaxValue, int dstMaxValue>
    static void convertToFormatInternalForDepth(const RectI & renderWindow,
                                                const Image & srcImg,
                                                Image & dstImg,
                                                ViewerColorSpaceEnum srcColorSpace,
                                                ViewerColorSpaceEnum dstColorSpace,
                                                int channelForAlpha,
                                                bool useAlpha0,
                                                AlphaToColorEnum alphaToColor,
                                                bool copyBitmap,
                                                bool requiresUnpremult);

public:


    /**
     * @brief Returns a list of portions of image that are not yet rendered within the
     * region of interest given. This internally uses the bitmap to know what portion
     * are already rendered in the image. It aims to return the minimal
     * area to render. Since this problem is quite hard to solve,the different portions
     * of image returned may contain already rendered pixels.
     *
     * Note that if the RoI is larger than the bounds of the image, the out of bounds portions
     * will be added to the resulting list of rectangles.
     **/
#if NATRON_ENABLE_TRIMAP
    void getRestToRender_trimap(const RectI & regionOfInterest,
                                std::list<RectI>& ret,
                                bool* isBeingRenderedElsewhere) const
    {
        if (!_useBitmap) {
            return;
        }
        QReadLocker locker(&_entryLock);
        _bitmap.minimalNonMarkedRects_trimap(regionOfInterest, ret, isBeingRenderedElsewhere);
    }

#endif
    void getRestToRender(const RectI & regionOfInterest,
                         std::list<RectI>& ret) const
    {
        if (!_useBitmap) {
            return;
        }
        QReadLocker locker(&_entryLock);
        _bitmap.minimalNonMarkedRects(regionOfInterest, ret);
    }

#if NATRON_ENABLE_TRIMAP
    RectI getMinimalRect_trimap(const RectI & regionOfInterest,
                                bool* isBeingRenderedElsewhere) const
    {
        if (!_useBitmap) {
            return regionOfInterest;
        }
        QReadLocker locker(&_entryLock);

        return _bitmap.minimalNonMarkedBbox_trimap(regionOfInterest, isBeingRenderedElsewhere);
    }

#endif
    RectI getMinimalRect(const RectI & regionOfInterest) const
    {
        if (!_useBitmap) {
            return regionOfInterest;
        }
        QReadLocker locker(&_entryLock);

        return _bitmap.minimalNonMarkedBbox(regionOfInterest);
    }

#if NATRON_ENABLE_TRIMAP
    RectI getMinimalRectAndMarkForRendering_trimap(const RectI & regionOfInterest,
                                                   bool* isBeingRenderedElsewhere)
    {
        if (!_useBitmap) {
            return regionOfInterest;
        }
        RectI ret;
        {
            QReadLocker locker(&_entryLock);
            ret = _bitmap.minimalNonMarkedBbox_trimap(regionOfInterest, isBeingRenderedElsewhere);
        }
        markForRendering(ret);

        return ret;
    }

#endif

    void markForRendered(const RectI & roi)
    {
        if (!_useBitmap) {
            return;
        }
        QWriteLocker locker(&_entryLock);
        const RectI intersection = _bounds.intersect(roi);
        _bitmap.markForRendered(intersection);
    }

#if NATRON_ENABLE_TRIMAP
    ///Fill with 2 the roi
    void markForRendering(const RectI & roi)
    {
        if (!_useBitmap) {
            return;
        }
        QWriteLocker locker(&_entryLock);
        const RectI intersection = _bounds.intersect(roi);
        _bitmap.markForRendering(intersection);
    }

#endif

    void clearBitmap(const RectI& roi)
    {
        if (!_useBitmap) {
            return;
        }
        QWriteLocker locker(&_entryLock);
        const RectI intersection = _bounds.intersect(roi);
        _bitmap.clear(intersection);
    }

#ifdef DEBUG
    void printUnrenderedPixels(const RectI& roi) const;
#endif

    /**
     * @brief Fills the image with the given colour. If the image components
     * are not RGBA it will ignore the unsupported components.
     * For example if the image comps is eImageComponentAlpha, then only the alpha value 'a' will
     * be used.
     **/
    void fill( const RectI & roi, float r, float g, float b, float a );

    void fillZero( const RectI& roi );

    /**
     * @brief Same as fill(const RectI&,float,float,float,float) but fills the R,G and B
     * components with the same value.
     **/
    void fill( const RectI & rect,
               float colorValue = 0.f,
               float alphaValue = 1.f )
    {
        fill(rect, colorValue, colorValue, colorValue, alphaValue);
    }

    /**
     * @brief Copies the content of the portion defined by roi of the other image pixels into this image.
     * The internal bitmap will be copied as well
     **/
    void pasteFrom( const Image & src, const RectI & srcRoi, bool copyBitmap = true );

    /**
     * @brief Copies into this image, over roi, the pixels of src that src has rendered and this image has not:
     * the pixels of this image that are rendered, or being rendered by another render (PIXEL_UNAVAILABLE), are
     * left as they are. The pixels copied are marked rendered. Both images have the same components and depth.
     **/
    void fillUnrenderedFrom(const Image & src, const RectI & roi);

    /**
     * @brief Downscales a portion of this image into output, by halving it level by level (a box filter).
     * Only the largest enclosed rectangle of roi at the given mipmap level is computed, and marked rendered if
     * copyBitMap is true, except on the sides where roi reaches the RoD (rod, in canonical coordinates): there the
     * pixels that straddle the edge of the RoD are computed too, as the average of their source pixels inside the
     * RoD. The image is not defined outside its RoD, so these pixels are neither darkened by black nor made
     * transparent (an opaque image stays opaque, and a RoD that is the project format behaves as if the image
     * extended beyond it). Where roi stops inside the RoD, the pixels across that side are not marked rendered (they
     * would need source pixels that this image does not have): they are not computed, or, across the short side of a
     * single row, column or pixel, computed from the source pixels that this image has.
     * This is not exactly the image rendered at the coarser level, even inside the RoD. Two differences are known at
     * its edges:
     * - each level averages the pixels of the level before, so from an odd size, at two or more levels below, the
     *   source pixels of a pixel along the edge do not have equal weights (e.g. 3 source pixels weighted 1/4, 1/4
     *   and 1/2 instead of 1/3 each);
     * - a premultiplied shape whose hard edge is exactly on the RoD edge gets the full coverage of its pixels inside
     *   the RoD, where a render at the coarser level may give a partial coverage.
     **/
    void downscaleMipmap(const RectD& rod,
                         const RectI & roi,
                         unsigned int fromLevel, unsigned int toLevel,
                         bool copyBitMap,
                         Image* output) const;

    /**
     * @brief Upscales a portion of this image into output.
     * roi is clamped to the bounds of this image. The upscaled roi is then clipped to the RoD
     * and to output's bounds. The pixels of output outside of that rectangle are not written.
     **/
    void upscaleMipmap(const RectI & roi, unsigned int fromLevel, unsigned int toLevel, Image* output) const;


    static unsigned int getLevelFromScale(double s);

    /**
     * @brief This function can be used to do the following conversion:
     * 1) RGBA to RGB
     * 2) RGBA to alpha
     * 3) RGB to RGBA
     * 4) RGB to alpha
     * 5) alpha to RGB or RGBA: an alpha-only image has no color channel, so R, G and B are 0 (RGBA gets the alpha), or
     *    the alpha with eAlphaToColorCopyAlpha, as in Natron 2.5 and earlier (see Project::getAlphaToColor())
     * 6) a one-channel plane that isn't alpha-only (depth.Z, ImagePlaneDesc::isAlphaOnly()) to RGB or RGBA: its value
     *    in every channel, R, G and B converted like those of an RGB image (colour spaces, dithering), as in Natron 2.5
     *    and the reference host; with eAlphaToColorCopyAlpha, copied as in case 5)
     *
     * Also this function converts to the output bit depth.
     *
     * This function only works for images with the same region of definition and mipmaplevel.
     *
     *
     * @param renderWindow The rectangle to convert
     *
     * @param srcColorSpace Input data will be taken to be in this color-space
     *
     * @param dstColorSpace Output data will be converted to this color-space.
     *
     * @param channelForAlpha is used in cases 2) and 4) to determine from which channel we should
     * fill the alpha. If it is -1 it indicates you want to clear the mask.
     *
     * @param copyBitMap The bitmap will also be copied.
     *
     * @param requiresUnpremult If true, if a component conversion from RGBA to RGB happens
     * the RGB channels will be divided by the alpha channel when copied to the output image.
     *
     * @param alphaToColor The R, G and B of case 5), and the conversion of case 6).
     *
     * Note that this function is mainly used for the following conversion:
     * RGBA --> Alpha
     * or bit depth conversion
     * Implementation should tend to optimize these cases.
     **/
    void convertToFormat(const RectI & renderWindow,
                         ViewerColorSpaceEnum srcColorSpace,
                         ViewerColorSpaceEnum dstColorSpace,
                         int channelForAlpha,
                         bool copyBitMap,
                         bool requiresUnpremult,
                         AlphaToColorEnum alphaToColor,
                         Image* dstImg) const;

    void convertToFormatAlpha0(const RectI & renderWindow,
                               ViewerColorSpaceEnum srcColorSpace,
                               ViewerColorSpaceEnum dstColorSpace,
                               int channelForAlpha,
                               bool copyBitMap,
                               bool requiresUnpremult,
                               AlphaToColorEnum alphaToColor,
                               Image* dstImg) const;

private:


    void convertToFormatCommon(const RectI & renderWindow,
                               ViewerColorSpaceEnum srcColorSpace,
                               ViewerColorSpaceEnum dstColorSpace,
                               int channelForAlpha,
                               bool useAlpha0,
                               AlphaToColorEnum alphaToColor,
                               bool copyBitMap,
                               bool requiresUnpremult,
                               Image* dstImg) const;

    template <typename PIX, bool doPremult>
    void premultInternal(const RectI& roi);
    template <bool doPremult>
    void premultForDepth(const RectI& roi);

public:

    /**
     * @brief Premultiply the image by its alpha channel on the given RoI.
     * Currently there is no implementation for OpenGL textures.
     **/
    void premultImage(const RectI& roi);

    /**
     * @brief Unpremultiply the image by its alpha channel on the given RoI.
     * Currently there is no implementation for OpenGL textures.
     **/
    void unpremultImage(const RectI& roi);

    /// copyUnProcessedChannels() copies some channels to an image of nComps components
    static bool hasUnProcessedChannels(int nComps, std::bitset<4> processChannels);
    bool canCallCopyUnProcessedChannels(std::bitset<4> processChannels) const;

    /**
     * @brief Given the channels to process, this function copies from the originalImage the channels
     * that are not marked to true in processChannels. The colour channels copied from an alpha-only originalImage are
     * 0, except red with eAlphaToColorCopyAlpha (the projects of Natron 2.5, Project::getAlphaToColor()), which
     * gets the alpha, as Natron 2.5 copied it.
     **/
    void copyUnProcessedChannels( const RectI& roi,
                                  ImagePremultiplicationEnum outputPremult,
                                  ImagePremultiplicationEnum originalImagePremult,
                                  std::bitset<4> processChannels,
                                  const ImagePtr& originalImage,
                                  bool ignorePremult,
                                  AlphaToColorEnum alphaToColor );

    /**
     * @brief Mask the image by the given mask and also disolves it to the originalImg with the given mix.
     **/
    void applyMaskMix( const RectI& roi,
                       const Image* maskImg,
                       const Image* originalImg,
                       bool masked,
                       bool maskInvert,
                       float mix );

    /**
     * @brief Eeturns true if image contains NaNs or infinite values, and fix them.
     * Currently, no OpenGL implementation is provided.
     */
    bool checkForNaNsAndFix(const RectI& roi) WARN_UNUSED_RETURN;

    void copyBitmapRowPortion(int x1, int x2, int y, const Image& other);

    void copyBitmapPortion(const RectI& roi, const Image& other);

    template <typename PIX>
    static PIX clamp(PIX x, PIX minval, PIX maxval);


    template<typename PIX>
    static PIX clampIfInt(float v);

    template <typename SRCPIX, typename DSTPIX>
    static DSTPIX convertPixelDepth(SRCPIX pix);

private:

    template<int srcNComps, int dstNComps, typename PIX, int maxValue, bool masked, bool maskInvert>
    void applyMaskMixForMaskInvert(const RectI& roi,
                                   const Image* maskImg,
                                   const Image* originalImg,
                                   float mix);


    template<int srcNComps, int dstNComps, typename PIX, int maxValue, bool masked>
    void applyMaskMixForMasked(const RectI& roi,
                               const Image* maskImg,
                               const Image* originalImg,
                               bool maskInvert,
                               float mix);

    template<int srcNComps, int dstNComps, typename PIX, int maxValue>
    void applyMaskMixForDepth(const RectI& roi,
                              const Image* maskImg,
                              const Image* originalImg,
                              bool masked,
                              bool maskInvert,
                              float mix);


    template<int srcNComps, int dstNComps>
    void applyMaskMixForDstComponents(const RectI& roi,
                                      const Image* maskImg,
                                      const Image* originalImg,
                                      bool masked,
                                      bool maskInvert,
                                      float mix);

    template<int srcNComps>
    void applyMaskMixForSrcComponents(const RectI& roi,
                                      const Image* maskImg,
                                      const Image* originalImg,
                                      bool masked,
                                      bool maskInvert,
                                      float mix);

    template <typename PIX, int maxValue, int srcNComps, int dstNComps, bool doR, bool doG, bool doB, bool doA, bool premult, bool originalPremult, bool ignorePremult>
    void copyUnProcessedChannelsForPremult(std::bitset<4> processChannels,
                                           const RectI& roi,
                                           const ImagePtr& originalImage);

    template <typename PIX, int maxValue, int srcNComps, int dstNComps, bool ignorePremult>
    void copyUnProcessedChannelsForPremult(bool premult, bool originalPremult,
                                           std::bitset<4> processChannels,
                                           const RectI& roi,
                                           const ImagePtr& originalImage);

    template <typename PIX, int maxValue, int srcNComps, int dstNComps, bool doR, bool doG, bool doB, bool doA>
    void copyUnProcessedChannelsForChannels(const std::bitset<4> processChannels,
                                            const bool premult,
                                            const RectI& roi,
                                            const ImagePtr& originalImage,
                                            const bool originalPremult,
                                            const bool ignorePremult);

    template <typename PIX, int maxValue, int srcNComps, int dstNComps>
    void copyUnProcessedChannelsForChannels(const std::bitset<4> processChannels,
                                            const bool premult,
                                            const RectI& roi,
                                            const ImagePtr& originalImage,
                                            const bool originalPremult,
                                            const bool ignorePremult);


    template <typename PIX, int maxValue, int srcNComps, int dstNComps>
    void copyUnProcessedChannelsForComponents(bool premult,
                                              const RectI& roi,
                                              const std::bitset<4> processChannels,
                                              const ImagePtr& originalImage,
                                              const bool originalPremult,
                                              const bool ignorePremult);

    // the red of this image: the alpha of alphaImage, an alpha-only image (0 where it has no pixels)
    template <typename PIX>
    void copyAlphaToRed(const RectI& roi, const Image& alphaImage);

    template <typename PIX, int maxValue>
    void copyUnProcessedChannelsForDepth(bool premult,
                                         const RectI& roi,
                                         std::bitset<4> processChannels,
                                         const ImagePtr& originalImage,
                                         bool originalPremult,
                                         bool ignorePremult);


    /**
     * @brief Given the output buffer,the region of interest and the mip map level, this
     * function computes the mip map of this image in the given roi, level levels below fromLevel, the mipmap level
     * of the pixels of this image (which decides which of them are inside the RoD, dstRoD).
     * If roi is NOT a power of 2, then it will be rounded to the closest power of 2.
     **/
    void buildMipmapLevel(const RectD& dstRoD, const RectI & roiCanonical, unsigned int fromLevel, unsigned int level,
                          bool copyBitMap, Image* output) const;


    /**
     * @brief Halve the given roi of this image into output: each pixel of output is the average of the pixels of
     * roi that it covers, inside rodPixels (the RoD at the mipmap level of this image).
     * Only the largest enclosed rectangle of the halved roi is computed, except that on a side where roi reaches
     * the RoD, the pixels that straddle its edge are computed too (see downscaleMipmap()). With an empty rodPixels,
     * only the largest enclosed rectangle is computed.
     **/
    void halveRoI(const RectI & roi, const RectI & rodPixels, bool copyBitMap,
                  Image* output) const;


    template <typename PIX, int maxValue>
    void halveRoIForDepth(const RectI & roi,
                          const RectI & rodPixels,
                          bool copyBitMap,
                          Image* output) const;

    /**
     * @brief Same as halveRoI but for 1D only (either width == 1 or height == 1)
     **/
    void halve1DImage(const RectI & roi, const RectI & rodPixels, bool copyBitMap, Image* output) const;

    template <typename PIX, int maxValue>
    void halve1DImageForDepth(const RectI & roi, const RectI & rodPixels, bool copyBitMap, Image* output) const;

    template <typename PIX, int maxValue>
    void upscaleMipmapForDepth(const RectI & roi, unsigned int fromLevel, unsigned int toLevel, Image* output) const;

    template<typename PIX>
    void pasteFromForDepth(const Image & src, const RectI & srcRoi, bool copyBitmap = true, bool takeSrcLock = true);

    template<typename PIX>
    void fillUnrenderedFromForDepth(const Image & src, const RectI & roi);

    template <typename PIX, int maxValue>
    void fillForDepth(const RectI & roi, float r, float g, float b, float a);

    template <typename PIX, int maxValue, int nComps>
    void fillForDepthForComponents(const RectI & roi_,  float r, float g, float b, float a);

    template<typename PIX>
    void scaleBoxForDepth(const RectI & roi, Image* output) const;

    bool checkForNaNsNoLock(const RectI& roi) const WARN_UNUSED_RETURN;

private:
    ImageBitDepthEnum _bitDepth;
    int _depthBytesSize;
    Bitmap _bitmap;
    // the size of _bitmap (the area of its bounds), set under the write lock wherever _bitmap changes, so that size()
    // reads it without a lock (see CacheEntryHelper::_dataSize)
    std::atomic<std::size_t> _bitmapSize{0};
    // the BufferPin objects that hold this image: changed under the lock for reading, read under the lock for writing
    std::atomic<int> _bufferPins{0};
    /// see isRAMValid(), setGPUImage()
    bool _ramValid = true;
    bool _gpuFixNaNs = false;
    GPUImagePtr _gpuImage;
    EffectInstanceWPtr _gpuProducer;
#if NATRON_ENABLE_TRIMAP
    // the copies that replaced this image in the cache while it was pinned, directly or through other copies, in order
    // (copyAndResizeForReplacementIfNeeded(), setReplacedImage(), forwardRenderedPixels()), and the images that this one
    // replaced (setReplacedImage()); weak: they keep no image alive. Under _replacementsMutex, which is taken before the
    // lock of an image, and never with another _replacementsMutex
    mutable QMutex _replacementsMutex;
    std::vector<std::weak_ptr<Image> > _replacements;
    std::vector<std::weak_ptr<Image> > _replacedImages;

    // the live copies in _replacements from first on
    std::vector<ImagePtr> getReplacements(std::size_t first) const;

    // Copies into this image the pixels of rects that src rendered and that are still being rendered in this image,
    // inherited from src (forwardRenderedPixels()), and marks them rendered, or not rendered
    void takeForwardedPixels(const Image& src, const std::list<RectI>& rects, bool rendered, bool* taken);
#endif
    RectD _rod;     // rod in canonical coordinates (not the same as the OFX::Image RoD, which is in pixel coordinates)
    RectI _bounds;
    double _par;
    ImageFieldingOrderEnum _fielding;
    ImagePremultiplicationEnum _premult;
    bool _useBitmap;
    int _nbComponents;
};

//template <> inline unsigned char clamp(unsigned char v) { return v; }
//template <> inline unsigned short clamp(unsigned short v) { return v; }
template <>
inline float
Image::clamp(float x,
             float minval,
             float maxval)
{
    return std::min(std::max(minval, x), maxval);
}

template <>
inline double
Image::clamp(double x,
             double minval,
             double maxval)
{
    return std::min(std::max(minval, x), maxval);
}

template<>
inline unsigned char
Image::clampIfInt(float v) { return (unsigned char)clamp<float>(v, 0, 255); }

template<>
inline unsigned short
Image::clampIfInt(float v) { return (unsigned short)clamp<float>(v, 0, 65535); }

template<>
inline float
Image::clampIfInt(float v) { return v; }

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_IMAGE_H
