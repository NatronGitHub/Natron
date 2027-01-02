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

#ifndef NATRON_ENGINE_OFXCLIPINSTANCE_H
#define NATRON_ENGINE_OFXCLIPINSTANCE_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cassert>
#include <list>

CLANG_DIAG_OFF(deprecated)
#include <QMutex>
CLANG_DIAG_ON(deprecated)

//ofx
// ofxhPropertySuite.h:565:37: warning: 'this' pointer cannot be null in well-defined C++ code; comparison may be assumed to always evaluate to true [-Wtautological-undefined-compare]
// clang-format off
CLANG_DIAG_OFF(unknown-pragmas)
CLANG_DIAG_OFF(tautological-undefined-compare) // appeared in clang 3.5
#include <ofxhImageEffect.h>
CLANG_DIAG_ON(tautological-undefined-compare)
CLANG_DIAG_ON(unknown-pragmas)
// clang-format on
#include <ofxPixels.h>

#include "Global/GlobalDefines.h"

#include "Engine/Image.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER

class OfxImageCommon;
struct OfxClipInstancePrivate;
class OfxClipInstance
    : public OFX::Host::ImageEffect::ClipInstance
{
public:
    OfxClipInstance(const OfxEffectInstancePtr& node,
                    OfxImageEffectInstance* effect,
                    int index,
                    OFX::Host::ImageEffect::ClipDescriptor* desc);

    virtual ~OfxClipInstance();

    // callback which should update label
    void setLabel() OVERRIDE FINAL;

    // callback which should set secret state as appropriate
    void setSecret() OVERRIDE FINAL;

    // callback which should update hint
    void setHint() OVERRIDE FINAL;

    bool getIsOptional() const;
    bool getIsMask() const;

    /// Get the Raw Unmapped Pixel Depth from the host
    ///
    /// \returns
    ///    - kOfxBitDepthNone (implying a clip is unconnected image)
    ///    - kOfxBitDepthByte
    ///    - kOfxBitDepthShort
    ///    - kOfxBitDepthHalf
    ///    - kOfxBitDepthFloat
    const std::string &getUnmappedBitDepth() const OVERRIDE FINAL WARN_UNUSED_RETURN;

    /// The depth that the clip preferences gave the clip, kOfxBitDepthNone for an unconnected input clip
    virtual const std::string &getPixelDepth() const OVERRIDE FINAL WARN_UNUSED_RETURN;

    /// Get the Raw Unmapped Components from the host
    ///
    /// \returns
    ///     - kOfxImageComponentNone (implying a clip is unconnected, not valid for an image)
    ///     - kOfxImageComponentRGBA
    ///     - kOfxImageComponentAlpha
    virtual const std::string &getUnmappedComponents() const OVERRIDE FINAL WARN_UNUSED_RETURN;

    // PreMultiplication -
    //
    //  kOfxImageOpaque - the image is opaque and so has no premultiplication state
    //  kOfxImagePreMultiplied - the image is premultiplied by it's alpha
    //  kOfxImageUnPreMultiplied - the image is unpremultiplied
    virtual const std::string &getPremult() const OVERRIDE FINAL WARN_UNUSED_RETURN;

    // Pixel Aspect Ratio -
    //
    //  The pixel aspect ratio of a clip or image.
    virtual double getAspectRatio() const OVERRIDE FINAL WARN_UNUSED_RETURN;

    void setAspectRatio(double par);

    // Frame Rate -
    //
    //  The frame rate of a clip or instance's project.
    virtual double getFrameRate() const OVERRIDE FINAL WARN_UNUSED_RETURN;

    // Frame Range (startFrame, endFrame) -
    //
    //  The frame range over which a clip has images.
    virtual void getFrameRange(double &startFrame, double &endFrame) const OVERRIDE FINAL;

    // Format -
    // The format of the clip or image (in pixel coordinates)
    virtual OfxRectI getFormat() const OVERRIDE FINAL;

    /// Field Order - Which spatial field occurs temporally first in a frame.
    /// \returns
    ///  - kOfxImageFieldNone - the clip material is unfielded
    ///  - kOfxImageFieldLower - the clip material is fielded, with image rows 0,2,4.... occurring first in a frame
    ///  - kOfxImageFieldUpper - the clip material is fielded, with image rows line 1,3,5.... occurring first in a frame
    virtual const std::string &getFieldOrder() const OVERRIDE FINAL WARN_UNUSED_RETURN;

    // Connected -
    //
    //  Says whether the clip is actually connected at the moment.
    virtual bool getConnected() const OVERRIDE FINAL WARN_UNUSED_RETURN;

    // Unmapped Frame Rate -
    //
    //  The unmaped frame range over which an output clip has images.
    virtual double getUnmappedFrameRate() const OVERRIDE FINAL WARN_UNUSED_RETURN;

    // Unmapped Frame Range -
    //
    //  The unmaped frame range over which an output clip has images.
    virtual void getUnmappedFrameRange(double &unmappedStartFrame, double &unmappedEndFrame) const OVERRIDE FINAL;

    // Continuous Samples -
    //
    //  0 if the images can only be sampled at discreet times (eg: the clip is a sequence of frames),
    //  1 if the images can only be sampled continuously (eg: the clip is in fact an animating roto spline and can be rendered anywhen).
    virtual bool getContinuousSamples() const OVERRIDE FINAL WARN_UNUSED_RETURN;

    /// Returns the components present on the effect. Much like getComponents() it can also
    /// return components from other planes.
    /// Returns a vector since the function getStringPropertyN does not exist. Only getStringProperty
    /// with an index exists.
    virtual const std::vector<std::string>& getComponentsPresent() const OFX_EXCEPTION_SPEC OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getDimension(const std::string &name) const OFX_EXCEPTION_SPEC OVERRIDE FINAL WARN_UNUSED_RETURN;


    /// override this to fill in the image at the given time.
    /// The bounds of the image on the image plane should be
    /// 'appropriate', typically the value returned in getRegionsOfInterest
    /// on the effect instance. Outside a render call, the optionalBounds should
    /// be 'appropriate' for the.
    /// If bounds is not null, fetch the indicated section of the canonical image plane.
    virtual OFX::Host::ImageEffect::Image* getImage(OfxTime time, const OfxRectD *optionalBounds) OVERRIDE FINAL WARN_UNUSED_RETURN;

    /// override this to return the rod on the clip
    virtual OfxRectD getRegionOfDefinition(OfxTime time) const OVERRIDE FINAL WARN_UNUSED_RETURN;

    /// the RoD that clipGetRegionOfDefinition gives the plug-in, and its status: kOfxStatFailed ("the region could not
    /// be determined", ofxImageEffect.h) and the empty rectangle when the RoD of the input failed (see
    /// InputRoDFailureScope) or isn't valid, kOfxStatOK otherwise
    virtual OfxStatus getRegionOfDefinitionStatus(OfxTime time, OfxRectD &rod) const OVERRIDE FINAL WARN_UNUSED_RETURN;

    /// override this to fill in the image at the given time from a specific view
    /// (using the standard callback gets you the current view being rendered, @see getImage).
    /// The bounds of the image on the image plane should be
    /// 'appropriate', typically the value returned in getRegionsOfInterest
    /// on the effect instance. Outside a render call, the optionalBounds should
    /// be 'appropriate' for the.
    /// If bounds is not null, fetch the indicated section of the canonical image plane.
    /// If view is -1, guess it (e.g. from the last renderargs)
    virtual OFX::Host::ImageEffect::Image* getStereoscopicImage(OfxTime time, int view, const OfxRectD *optionalBounds) OVERRIDE FINAL WARN_UNUSED_RETURN;
#     ifdef OFX_SUPPORTS_OPENGLRENDER
    /// override this to fill in the OpenGL texture at the given time.
    /// The bounds of the image on the image plane should be
    /// 'appropriate', typically the value returned in getRegionsOfInterest
    /// on the effect instance. Outside a render call, the optionalBounds should
    /// be 'appropriate' for the.
    /// If bounds is not null, fetch the indicated section of the canonical image plane.
    virtual OFX::Host::ImageEffect::Texture* loadTexture(OfxTime time, const char *format, const OfxRectD *optionalBounds) OVERRIDE FINAL;
#     endif

    virtual OFX::Host::ImageEffect::Image* getImagePlane(OfxTime time, int view, const std::string& plane, const OfxRectD *optionalBounds) OVERRIDE FINAL WARN_UNUSED_RETURN;

    /// override this to return the rod on the clip for the given view
    virtual OfxRectD getRegionOfDefinition(OfxTime time, int view) const OVERRIDE FINAL WARN_UNUSED_RETURN;

    /// the same, for the given view (FnOfxImageEffectPlaneSuiteV2)
    virtual OfxStatus getRegionOfDefinitionStatus(OfxTime time, int view, OfxRectD &rod) const OVERRIDE FINAL WARN_UNUSED_RETURN;

    /// given the colour component, find the nearest set of supported colour components
    /// override this for extra weird custom component depths
    virtual const std::string &findSupportedComp(const std::string &s) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual const std::string &getComponents() const OVERRIDE FINAL WARN_UNUSED_RETURN;

    /// override this to set the view to be returned by getImage()
    /// This is called by Instance::renderAction() for each clip, before calling
    /// kOfxImageEffectActionRender on the Instance.
    /// The view number has to be stored in the Clip, so this is typically not thread-safe,
    /// except if thread-local storage is used
    //// EDIT: We don't use this function anymore, instead we handle thread storage ourselves in OfxEffectInstance
    //// via the ClipsThreadStorageSetter, this way we can be sure actions are not called recursively and do other checks.
    virtual void setView(int /*view*/) OVERRIDE
    {
    }

    struct ClipTLSData;
    typedef std::shared_ptr<ClipTLSData> ClipDataTLSPtr;

    /**
     * @brief Pushes the view, mipmap level and components of an action on the clip thread storage of this thread.
     * Returns that storage: invalidateClipTLS() pops them from it.
     **/
    ClipDataTLSPtr setClipTLS(ViewIdx view,
                              unsigned int mipmapLevel,
                              const ImagePlaneDesc& components);
    void invalidateClipTLS(const ClipDataTLSPtr& tls);

    /**
     * @brief The number of setClipTLS() calls made on this thread, for all the clips, that invalidateClipTLS() has
     * not undone yet: the clip thread storages that the actions running on this thread use.
     **/
    static int clipTLSDepthOnThisThread() WARN_UNUSED_RETURN;

    //returns the index of this clip if it is an input clip, otherwise -1.
    int getInputNb() const WARN_UNUSED_RETURN;

    EffectInstancePtr getAssociatedNode() const WARN_UNUSED_RETURN;


    /**
     * @brief Converts Natron components to OpenFX components.
     **/
    static ImageBitDepthEnum ofxDepthToNatronDepth(const std::string & depth, bool throwOnFailure = true);
    static const std::string& natronsDepthToOfxDepth(ImageBitDepthEnum depth);
    static ImagePremultiplicationEnum ofxPremultToNatronPremult(const std::string& premult);
    static const std::string& natronsPremultToOfxPremult(ImagePremultiplicationEnum premult);
    static ImageFieldingOrderEnum ofxFieldingToNatronFielding(const std::string& fielding);
    static const std::string& natronsFieldingToOfxFielding(ImageFieldingOrderEnum fielding);

    /**
     * @brief While an InputRoDFailureScope exists, failed() tells whether the plug-in asked, on this thread, for the
     * RoD of an input clip whose RoD failed (e.g. a Read node whose file is missing). The plug-in gets an empty RoD for
     * that clip, and may then ignore the input: the action that asked for it should fail too, as
     * EffectInstance::getRegionOfDefinition() does for the inputs of the built-in effects (#1602), or, for the identity
     * and regions of interest actions, make the request pass visit the input (#1656). Scopes may be nested
     * (the RoD of an input may run the RoD action of the input).
     **/
    class InputRoDFailureScope
    {
    public:
        InputRoDFailureScope();
        ~InputRoDFailureScope();
        InputRoDFailureScope(const InputRoDFailureScope&) = delete;
        InputRoDFailureScope& operator=(const InputRoDFailureScope&) = delete;

        bool failed() const;

    private:
        bool _outerFailed;
    };

    struct RenderActionData
    {
        //Used to determine the plane to render in a call to getOutputImageInternal()
        ImagePlaneDesc clipComponents;

        RenderActionData()
            : clipComponents()
        {
        }
    };

    typedef std::shared_ptr<RenderActionData> RenderActionDataPtr;

    //These are per-clip thread-local data
    struct ClipTLSData
    {
        //////////////////////////////////////////////////////////////
        //////////////////////////////////////////////////////////////
        ///////These data are valid only throughout a recursive action

        //View may be involved in a recursive action
        std::list<ViewIdx> view;
        //mipmaplevel may be involved in a recursive action
        std::list<unsigned int> mipmapLevel;

        //////////////////////////////////////////////////////////////
        //////////////////////////////////////////////////////////////
        /// Valid only throughought a render action
        std::list<RenderActionDataPtr> renderData;
        // the native thread (DebuggerBacktrace::nativeThreadId()) that pushed the first level of the stacks above: an
        // action of another one on this storage means that two threads share it (#2124)
        unsigned long long setByNativeThread = 0;
        //////////////////////////////////////////////////////////////
        //////////////////////////////////////////////////////////////


        //////////////////////////////////////////////////////////////
        //////////////////////////////////////////////////////////////
        //The following data are always valid and do not necessitate a valid flag
        std::vector<std::string> componentsPresent;
        std::string unmappedComponents;

        ClipTLSData()
            : view()
            , mipmapLevel()
            , componentsPresent()
            , unmappedComponents()
        {
        }

        ClipTLSData(const ClipTLSData& other)
            : view(other.view)
            , mipmapLevel(other.mipmapLevel)
            , renderData()
            , setByNativeThread(other.setByNativeThread)
            , componentsPresent(other.componentsPresent)
            , unmappedComponents(other.unmappedComponents)
        {
            for (std::list<RenderActionDataPtr>::const_iterator it = other.renderData.begin();
                 it != other.renderData.end(); ++it) {
                RenderActionDataPtr d = std::make_shared<RenderActionData>(**it);
                renderData.push_back(d);
            }
        }
    };

private:
    EffectInstancePtr getEffectHolder() const;

    /// false if the RoD of associatedNode failed (then *rod is empty)
    bool getRegionOfDefinitionInternal(OfxTime time, ViewIdx view, unsigned int mipmapLevel, EffectInstance* associatedNode,
                                       OfxRectD* rod) const WARN_UNUSED_RETURN;
    /// the RoD of the clip at view, or, if view is null, at the view of the action (from the thread-local data); false
    /// if the RoD of the input failed (then *rod is empty; getRegionOfDefinition() ignores it)
    bool getRegionOfDefinitionAtView(OfxTime time, const ViewIdx* view, OfxRectD* rod) const;

    bool getInputImageInternal(const OfxTime time, const ViewSpec view, const OfxRectD *optionalBounds, const std::string* ofxPlane, OFX::Host::ImageEffect::Image** image);
    bool getOutputImageInternal(const std::string* ofxPlane, OFX::Host::ImageEffect::Image** image);
    bool getImagePlaneInternal(OfxTime time, ViewSpec view, const OfxRectD *optionalBounds, const std::string* ofxPlane, OFX::Host::ImageEffect::Image** image);

private:
    friend struct OfxClipInstancePrivate;
    std::unique_ptr<OfxClipInstancePrivate> _imp;
};

struct OfxImageCommonPrivate;
class OfxImageCommon
{
public:
    // How the plug-in gets the pixels of internalImage
    enum AccessEnum
    {
        // an output image: the plug-in writes into internalImage, pinned (Image::BufferPin) while this object lives
        eAccessWrite,
        // a source image: the plug-in reads internalImage, pinned while this object lives
        eAccessRead,
    };

    explicit OfxImageCommon(OFX::Host::ImageEffect::ImageBase* ofxImageBase,
                            const NATRON_NAMESPACE::ImagePtr& internalImage,
                            AccessEnum accessMode,
                            const RectI& renderWindow,
                            const Transform::Matrix3x3Ptr& mat,
                            int transformEdges, // kNatronOfxImageEffectPropTransformEdges, with mat
                            const std::string& components,
                            int nComps,
                            double par);

    virtual ~OfxImageCommon();

    const std::string& getComponentsString() const;
    NATRON_NAMESPACE::ImagePtr getInternalImage() const;

    /// The OfxImage and OfxTexture objects alive, in the whole process. Each one holds a pin or a lock of its image
    /// (its access), so one that outlives its render (a reference that HostSupport or a GPU session didn't release)
    /// leaves the image pinned or locked: the tests check that the count is back to its value after their renders.
    static int liveCount();

private:

    std::unique_ptr<OfxImageCommonPrivate> _imp;
};

class OfxImage
    : public OFX::Host::ImageEffect::Image
    , public OfxImageCommon
{
public:
    explicit OfxImage( const NATRON_NAMESPACE::ImagePtr& internalImage,
                       OfxImageCommon::AccessEnum accessMode,
                       const RectI& renderWindow,
                       const Transform::Matrix3x3Ptr& mat,
                       int transformEdges,
                       const std::string& components,
                       int nComps,
                       double par,
                       OFX::Host::ImageEffect::GPUImageUse gpuUse = OFX::Host::ImageEffect::GPUImageUse::Last)
        : OFX::Host::ImageEffect::Image()
        , OfxImageCommon(this, internalImage, accessMode, renderWindow, mat, transformEdges, components, nComps, par)
    {
        if (accessMode == OfxImageCommon::eAccessRead) {
            // the pixels on the GPU, if they are there (GPUChain.h)
            setGPUImage(internalImage->getGPUImage(), gpuUse);
        }
    }
};

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_OFXCLIPINSTANCE_H
