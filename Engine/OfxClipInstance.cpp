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

#include "OfxClipInstance.h"

#include <atomic>
#include <cfloat>
#include <limits>
#include <bitset>
#include <cassert>
#include <new> // std::bad_alloc
#include <stdexcept>
#include <sstream> // stringstream
#include <iostream>

#include <QTextStream>
#include <QDebug>
#include <QCoreApplication>

#include "Global/MathUtils.h"
#include "Engine/CacheEntry.h"
#include "Engine/DebuggerBacktrace.h"
#include "Engine/GPUContextPool.h"
#include "Engine/GPURender.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/OfxImageEffectInstance.h"
#include "Engine/Settings.h"
#include "Engine/Image.h"
#include "Engine/ImageParams.h"
#include "Engine/TimeLine.h"
#include "Engine/Hash64.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Node.h"
#include "Engine/ViewerInstance.h"
#include "Engine/RotoContext.h"
#include "Engine/Transform.h"
#include "Engine/TLSHolder.h"
#include "Engine/Project.h"
#include "Engine/ViewIdx.h"

#include <nuke/fnOfxExtensions.h>
#include <ofxOpenGLRender.h>
#include <ofxNatron.h>

NATRON_NAMESPACE_ENTER

// setClipTLS() calls on this thread that invalidateClipTLS() has not undone yet (all the clips)
static thread_local int clipTLSDepth = 0;

int
OfxClipInstance::clipTLSDepthOnThisThread()
{
    return clipTLSDepth;
}

struct OfxClipInstancePrivate
{
public:
    OfxClipInstance* _publicInterface;
    OfxEffectInstanceWPtr nodeInstance;
    OfxImageEffectInstance* const effect;
    double aspectRatio;
    bool optional;
    bool mask;
    std::shared_ptr<TLSHolder<OfxClipInstance::ClipTLSData> > tlsData;
    /// an OpenGL render of the plug-in fetched an image again after it got its texture, so the texture is copied for it.
    /// For all the renders of the node: its render clones share its clips (HostSupport's copy of an Instance)
    std::atomic<bool> fetchesAgain{false};

public:
    OfxClipInstancePrivate(OfxClipInstance* publicInterface,
                           const OfxEffectInstancePtr& nodeInstance,
                           OfxImageEffectInstance* effect)
        : _publicInterface(publicInterface)
        , nodeInstance(nodeInstance)
        , effect(effect)
        , aspectRatio(1.)
        , optional(false)
        , mask(false)
        , tlsData( new TLSHolder<OfxClipInstance::ClipTLSData>() )
    {
    }

    const std::vector<std::string>& getComponentsPresentInternal(const OfxClipInstance::ClipDataTLSPtr& tls) const;
};

OfxClipInstance::OfxClipInstance(const OfxEffectInstancePtr& nodeInstance,
                                 OfxImageEffectInstance* effect,
                                 int /*index*/,
                                 OFX::Host::ImageEffect::ClipDescriptor* desc)
    : OFX::Host::ImageEffect::ClipInstance(effect, *desc)
    , _imp( new OfxClipInstancePrivate(this, nodeInstance, effect) )
{
    assert(nodeInstance && effect);
    _imp->optional = isOptional();
    _imp->mask = isMask();
}

OfxClipInstance::~OfxClipInstance()
{
}

// callback which should update label
void
OfxClipInstance::setLabel()
{
    OfxEffectInstancePtr effect = _imp->nodeInstance.lock();
    if (effect) {
        int inputNb = getInputNb();
        if (inputNb >= 0) {
            effect->onClipLabelChanged(inputNb, getLabel());
        }
    }
}

// callback which should set secret state as appropriate
void OfxClipInstance::setSecret()
{
    OfxEffectInstancePtr effect = _imp->nodeInstance.lock();
    if (effect) {
        int inputNb = getInputNb();
        if (inputNb >= 0) {
            effect->onClipSecretChanged(inputNb, isSecret());
        }
    }
}

// callback which should update hint
void OfxClipInstance::setHint()
{
    OfxEffectInstancePtr effect = _imp->nodeInstance.lock();
    if (effect) {
        int inputNb = getInputNb();
        if (inputNb >= 0) {
            effect->onClipHintChanged(inputNb, getHint());
        }
    }
}

bool
OfxClipInstance::getIsOptional() const
{
    return _imp->optional;
}

bool
OfxClipInstance::getIsMask() const
{
    return _imp->mask;
}

// "kOfxBitDepthNone (implying a clip is unconnected, not valid for an image)" (kOfxImageClipPropUnmappedPixelDepth,
// ofxImageEffect.h) for an input clip, also an optional one, as for the components (#2473); it was the deepest depth
// that the plug-in supports
const std::string &
OfxClipInstance::getUnmappedBitDepth() const
{
    static const std::string byteStr(kOfxBitDepthByte);
    static const std::string shortStr(kOfxBitDepthShort);
    static const std::string halfStr(kOfxBitDepthHalf);
    static const std::string floatStr(kOfxBitDepthFloat);
    static const std::string noneStr(kOfxBitDepthNone);

    if ( !_isOutput && !getConnected() ) {
        return noneStr;
    }
    EffectInstancePtr inputNode = getAssociatedNode();

    if (inputNode) {
        ///Get the input node's output preferred bit depth
        ImageBitDepthEnum depth = inputNode->getBitDepth(-1);

        switch (depth) {
        case eImageBitDepthByte:

            return byteStr;
            break;
        case eImageBitDepthShort:

            return shortStr;
            break;
        case eImageBitDepthHalf:

            return halfStr;
            break;
        case eImageBitDepthFloat:

            return floatStr;
            break;
        default:
            break;
        }
    }

    ///Return the highest bit depth supported by the plugin
    EffectInstancePtr effect = getEffectHolder();
    if (effect) {
        const std::string& ret = natronsDepthToOfxDepth( effect->getNode()->getClosestSupportedBitDepth(eImageBitDepthFloat) );
        if (ret == floatStr) {
            return floatStr;
        } else if (ret == shortStr) {
            return shortStr;
        } else if (ret == byteStr) {
            return byteStr;
        }
    }

    return noneStr;
} // OfxClipInstance::getUnmappedBitDepth

// "kOfxBitDepthNone (implying a clip is unconnected, not valid for an image)" (kOfxImageEffectPropPixelDepth,
// ofxImageEffect.h), whatever the clip preferences gave the input (#2473)
const std::string &
OfxClipInstance::getPixelDepth() const
{
    if ( !_isOutput && !getConnected() ) {
        static const std::string none(kOfxBitDepthNone);

        return none;
    }

    return OFX::Host::ImageEffect::ClipInstance::getPixelDepth();
}

// "kOfxImageComponentNone (implying a clip is unconnected)" (kOfxImageClipPropUnmappedComponents, ofxImageEffect.h)
// for an input clip, also an optional one (#2302); it was given the components of another input
const std::string &
OfxClipInstance::getUnmappedComponents() const
{
    static const std::string none(kOfxImageComponentNone);

    if ( !_isOutput && !getConnected() ) {
        return none;
    }
    EffectInstancePtr effect = getAssociatedNode();
    std::string ret;
    if (effect) {
        ImagePlaneDesc metadataPlane, metadataPairedPlane;
        effect->getMetadataComponents( -1, &metadataPlane, &metadataPairedPlane);

        // Default to RGBA
        if (metadataPlane.getNumComponents() == 0) {
            metadataPlane = ImagePlaneDesc::getRGBAComponents();
        }
        ret = ImagePlaneDesc::mapPlaneToOFXComponentsTypeString(metadataPlane);
    } else {
        // the output of a node that has no effect any more (it is being destroyed)
        ret = ImagePlaneDesc::mapPlaneToOFXComponentsTypeString( ImagePlaneDesc::getRGBAComponents() );
    }
    ClipDataTLSPtr tls = _imp->tlsData->getOrCreateTLSData();
    tls->unmappedComponents = ret;
    return tls->unmappedComponents;
}

// PreMultiplication -
//
//  kOfxImageOpaque - the image is opaque and so has no premultiplication state
//  kOfxImagePreMultiplied - the image is premultiplied by it's alpha
//  kOfxImageUnPreMultiplied - the image is unpremultiplied
const std::string &
OfxClipInstance::getPremult() const
{
    EffectInstancePtr effect = getEffectHolder();

    if (!effect) {
        return natronsPremultToOfxPremult(eImagePremultiplicationPremultiplied);
    }
    if ( isOutput() ) {
        return natronsPremultToOfxPremult( effect->getPremult() );
    } else {
        EffectInstancePtr associatedNode = getAssociatedNode();

        return associatedNode ? natronsPremultToOfxPremult( associatedNode->getPremult() ) : natronsPremultToOfxPremult(eImagePremultiplicationPremultiplied);
    }
}

const std::vector<std::string>&
OfxClipInstancePrivate::getComponentsPresentInternal(const OfxClipInstance::ClipDataTLSPtr& tls) const
{
    std::vector<std::string> planes;
    EffectInstancePtr effect = _publicInterface->getEffectHolder();
    if (effect) {
        int inputNb = _publicInterface->getInputNb();
        double time = effect->getCurrentTime();
        ViewIdx view = effect->getCurrentView();
        std::list<ImagePlaneDesc> availableLayers;
        effect->getAvailableLayers(time, view, inputNb, &availableLayers);
        planes.reserve( availableLayers.size() );
        for (std::list<ImagePlaneDesc>::iterator it = availableLayers.begin(); it != availableLayers.end(); ++it) {
            planes.push_back( ImagePlaneDesc::mapPlaneToOFXPlaneString(*it) );
        }
    }

    // The values of kFnOfxImageEffectPropComponentsPresent point into these strings: replace them only when the
    // planes changed, so that the strings a plug-in got from an earlier read stay valid when it reads the property
    // again (#2183, as #2030 for kNatronOfxExtraCreatedPlanes). They are per thread, so another thread never
    // replaces them under a plug-in that reads them.
    if (tls->componentsPresent != planes) {
        tls->componentsPresent.swap(planes);
    }

    return tls->componentsPresent;
}

// overridden from OFX::Host::ImageEffect::ClipInstance
/*
 * We have to use TLS here because the OpenFX API necessitate that strings
 * live through the entire duration of the calling action. The is the only way
 * to have it thread-safe and local to a current calling time.
 */
const std::vector<std::string>&
OfxClipInstance::getComponentsPresent() const OFX_EXCEPTION_SPEC
{
    try {
        // computed on each read: a propGetString/propGetStringN may come without a propGetDimension before it (#2183)
        ClipDataTLSPtr tls = _imp->tlsData->getOrCreateTLSData();

        return _imp->getComponentsPresentInternal(tls);
    } catch (...) {
        throw OFX::Host::Property::Exception(kOfxStatErrUnknown);
    }
}

// overridden from OFX::Host::ImageEffect::ClipInstance
int
OfxClipInstance::getDimension(const std::string &name) const OFX_EXCEPTION_SPEC
{
    if (name != kFnOfxImageEffectPropComponentsPresent) {
        return OFX::Host::ImageEffect::ClipInstance::getDimension(name);
    }
    try {
        ClipDataTLSPtr tls = _imp->tlsData->getOrCreateTLSData();
        const std::vector<std::string>& components = _imp->getComponentsPresentInternal(tls);

        return (int)components.size();
    } catch (...) {
        throw OFX::Host::Property::Exception(kOfxStatErrUnknown);
    }
}

const std::string &
OfxClipInstance::getComponents() const
{
    // "kOfxImageComponentNone (implying a clip is unconnected, not valid for an image)" (kOfxImageEffectPropComponents,
    // ofxImageEffect.h), whatever the clip preferences gave the input (#2302)
    if ( !_isOutput && !getConnected() ) {
        static const std::string none(kOfxImageComponentNone);

        return none;
    }

    /*
       The property returned by the clip might differ from the one held on the image if the associated effect
       is identity or if the effect is multi-planar
     */
    return _components;
}

// overridden from OFX::Host::ImageEffect::ClipInstance
// Pixel Aspect Ratio -
//
//  The pixel aspect ratio of a clip or image.
double
OfxClipInstance::getAspectRatio() const
{
    /*
       The property returned by the clip might differ from the one held on the image if the associated effect
       is identity
     */
    return _imp->aspectRatio;
}

void
OfxClipInstance::setAspectRatio(double par)
{
    //This is protected by the clip preferences read/write lock in OfxEffectInstance
    _imp->aspectRatio = par;
}

OfxRectI
OfxClipInstance::getFormat() const
{
    EffectInstancePtr effect = getEffectHolder();

    RectI nRect;
    if ( isOutput() || (getName() == CLIP_OFX_ROTO) ) {
        nRect = effect->getOutputFormat();
    } else {
        EffectInstancePtr inputNode = getAssociatedNode();
        if (inputNode) {
            inputNode = inputNode->getNearestNonIdentity( effect->getCurrentTime() );
        }
        if (!inputNode) {
            Format f;
            effect->getApp()->getProject()->getProjectDefaultFormat(&f);
            nRect = f;
        } else {
            nRect = inputNode->getOutputFormat();
        }
    }
    OfxRectI ret = {nRect.x1, nRect.y1, nRect.x2, nRect.y2};
    return ret;
}

// Frame Rate -
double
OfxClipInstance::getFrameRate() const
{
    /*
       The frame rate property cannot be held onto images, hence return the "actual" frame rate,
       taking into account the node from which the image came from wrt the identity state
     */
    EffectInstancePtr effect = getEffectHolder();

    if ( isOutput() || (getName() == CLIP_OFX_ROTO) ) {
        return effect->getFrameRate();
    }

    EffectInstancePtr inputNode = getAssociatedNode();
    if (inputNode) {
        inputNode = inputNode->getNearestNonIdentity( effect->getCurrentTime() );
    }
    if (!inputNode) {
        return effect->getApp()->getProjectFrameRate();
    } else {
        return inputNode->getFrameRate();
    }
}

// overridden from OFX::Host::ImageEffect::ClipInstance
// Frame Range (startFrame, endFrame) -
//
//  The frame range over which a clip has images.
void
OfxClipInstance::getFrameRange(double &startFrame,
                               double &endFrame) const
{
    EffectInstancePtr n = getAssociatedNode();

    if (n) {
        U64 hash = n->getRenderHash();
        n->getFrameRange_public(hash, &startFrame, &endFrame);
    } else {
        n = getEffectHolder();
        double first, last;
        n->getApp()->getFrameRange(&first, &last);
        startFrame = first;
        endFrame = last;
    }
}

// overridden from OFX::Host::ImageEffect::ClipInstance
/// Field Order - Which spatial field occurs temporally first in a frame.
/// \returns
///  - kOfxImageFieldNone - the clip material is unfielded
///  - kOfxImageFieldLower - the clip material is fielded, with image rows 0,2,4.... occurring first in a frame
///  - kOfxImageFieldUpper - the clip material is fielded, with image rows line 1,3,5.... occurring first in a frame
const std::string &
OfxClipInstance::getFieldOrder() const
{
    EffectInstancePtr effect = getEffectHolder();

    if (!effect) {
        return natronsFieldingToOfxFielding(eImageFieldingOrderNone);
    }
    if ( isOutput() ) {
        return natronsFieldingToOfxFielding( effect->getFieldingOrder() );
    } else {
        EffectInstancePtr associatedNode = getAssociatedNode();

        return associatedNode ? natronsFieldingToOfxFielding( associatedNode->getFieldingOrder() ) : natronsFieldingToOfxFielding(eImageFieldingOrderNone);
    }
}

// overridden from OFX::Host::ImageEffect::ClipInstance
// Connected -
//
//  Says whether the clip is actually connected at the moment.
bool
OfxClipInstance::getConnected() const
{
    ///a roto brush is always connected
    EffectInstancePtr effect = getEffectHolder();

    assert(effect);
    if ( (getName() == CLIP_OFX_ROTO) && effect->getNode()->isRotoNode() ) {
        return true;
    } else {
        if (_isOutput) {
            // "Any clip that is not optional will always be connected during a render action" (ofxImageEffect.h,
            // kOfxImageClipPropConnected): the output clip is never optional, and the host renders it whether or not
            // a node reads it (the preview of a node with no output, a render from Python)
            return true;
        } else {
            int inputNb = getInputNb();
            EffectInstancePtr input;

            if ( !effect->getNode()->isMaskEnabled(inputNb) ) {
                return false;
            }
            if (!input) {
                input = effect->getInput(inputNb);
            }

            return input.get() != 0;
        }
    }
}

// overridden from OFX::Host::ImageEffect::ClipInstance
// Unmapped Frame Rate -
//
//  The unmaped frame range over which an output clip has images.
double
OfxClipInstance::getUnmappedFrameRate() const
{
    EffectInstancePtr inputNode = getAssociatedNode();

    if (inputNode) {
        ///Get the input node  preferred frame rate
        return inputNode->getFrameRate();
    } else {
        ///The node is not connected, return project frame rate
        return getEffectHolder()->getApp()->getProjectFrameRate();
    }
}

// overridden from OFX::Host::ImageEffect::ClipInstance
// Unmapped Frame Range -
//
//  The unmaped frame range over which an output clip has images.
// this is applicable only to hosts and plugins that allow a plugin to change frame rates
void
OfxClipInstance::getUnmappedFrameRange(double &unmappedStartFrame,
                                       double &unmappedEndFrame) const
{
    EffectInstancePtr inputNode = getAssociatedNode();

    if (inputNode) {
        ///Get the input node  preferred frame range
        return inputNode->getFrameRange_public(inputNode->getRenderHash(), &unmappedStartFrame, &unmappedEndFrame);
    } else {
        ///The node is not connected, return project frame range
        return getEffectHolder()->getApp()->getProject()->getFrameRange(&unmappedStartFrame, &unmappedEndFrame);
    }
}

// Continuous Samples -
//
//  0 if the images can only be sampled at discreet times (eg: the clip is a sequence of frames),
//  1 if the images can only be sampled continuously (eg: the clip is in fact an animating roto spline and can be rendered anywhen).
bool
OfxClipInstance::getContinuousSamples() const
{
    EffectInstancePtr effect = getEffectHolder();

    if (!effect) {
        return false;
    }
    if ( isOutput() ) {
        return effect->canRenderContinuously();
    } else {
        EffectInstancePtr associatedNode = getAssociatedNode();

        return associatedNode ? associatedNode->canRenderContinuously() : false;
    }
}

// see OfxClipInstance::InputRoDFailureScope
static thread_local bool tInputRoDFailed = false;

OfxClipInstance::InputRoDFailureScope::InputRoDFailureScope()
    : _outerFailed(tInputRoDFailed)
{
    tInputRoDFailed = false;
}

OfxClipInstance::InputRoDFailureScope::~InputRoDFailureScope()
{
    tInputRoDFailed = _outerFailed;
}

bool
OfxClipInstance::InputRoDFailureScope::failed() const
{
    return tInputRoDFailed;
}

bool
OfxClipInstance::getRegionOfDefinitionInternal(OfxTime time,
                                               ViewIdx view,
                                               unsigned int mipmapLevel,
                                               EffectInstance* associatedNode,
                                               OfxRectD* ret) const
{
    RotoDrawableItemPtr attachedStroke;
    EffectInstancePtr effect = getEffectHolder();

    if (effect) {
        assert( effect->getNode() );
        attachedStroke = effect->getNode()->getAttachedRotoItem();
    }

    bool inputIsMask = _imp->mask;
    RectD rod;
    if ( attachedStroke && ( inputIsMask || (getName() == CLIP_OFX_ROTO) ) ) {
        effect->getNode()->getPaintStrokeRoD(time, &rod);
        ret->x1 = rod.x1;
        ret->x2 = rod.x2;
        ret->y1 = rod.y1;
        ret->y2 = rod.y2;

        return true;
    } else if (effect) {
        RotoContextPtr rotoCtx = effect->getNode()->getRotoContext();
        if ( rotoCtx && (getName() == CLIP_OFX_ROTO) ) {
            rotoCtx->getMaskRegionOfDefinition(time, view, &rod);
            ret->x1 = rod.x1;
            ret->x2 = rod.x2;
            ret->y1 = rod.y1;
            ret->y2 = rod.y2;

            return true;
        }
    }

    if (associatedNode) {
        bool isProjectFormat;
        U64 nodeHash = associatedNode->getRenderHash();
        RectD rod;
        const RenderScale scale = RenderScale::fromMipmapLevel(mipmapLevel);
        StatusEnum st = associatedNode->getRegionOfDefinition_public(nodeHash, time, scale, view, &rod, &isProjectFormat);
        if (st == eStatusFailed) {
            tInputRoDFailed = true;
            ret->x1 = 0.;
            ret->x2 = 0.;
            ret->y1 = 0.;
            ret->y2 = 0.;

            return false;
        } else {
            ret->x1 = rod.left();
            ret->x2 = rod.right();
            ret->y1 = rod.bottom();
            ret->y2 = rod.top();
        }
    } else {
        ret->x1 = 0.;
        ret->x2 = 0.;
        ret->y1 = 0.;
        ret->y2 = 0.;
    }

    return true;
} // OfxClipInstance::getRegionOfDefinitionInternal

bool
OfxClipInstance::getRegionOfDefinitionAtView(OfxTime time,
                                             const ViewIdx* view,
                                             OfxRectD* rod) const
{
    unsigned int mipmapLevel = 0;
    ViewIdx actionView(0);
    EffectInstancePtr associatedNode = getAssociatedNode();

    /// The node might be disabled, hence we navigate upstream to find the first non disabled node.
    if (associatedNode) {
        associatedNode = associatedNode->getNearestNonDisabled();
    }
    ///We don't have to do the same kind of navigation if the effect is identity because the effect is supposed to have
    ///the same RoD as the input if it is identity.

    // without an input (not connected), the view and the mipmap level don't matter
    if (associatedNode) {
        ClipDataTLSPtr tls = _imp->tlsData->getOrCreateTLSData();
        if ( !view && !tls->view.empty() ) {
            actionView = tls->view.back();
        }
        if ( !tls->mipmapLevel.empty() ) {
            mipmapLevel = tls->mipmapLevel.back();
        }
    }

    return getRegionOfDefinitionInternal(time, view ? *view : actionView, mipmapLevel, associatedNode.get(), rod);
}

// the status of getRegionOfDefinitionStatus(): kOfxStatFailed and the empty rectangle if the RoD of the input failed or
// isn't valid, as HostSupport's default does for a RoD that isn't valid
static OfxStatus
regionOfDefinitionStatus(bool ok,
                         OfxRectD& rod)
{
    if ( !ok || !OFX::Host::ImageEffect::ClipInstance::isValidRegionOfDefinition(rod) ) {
        rod.x1 = rod.y1 = rod.x2 = rod.y2 = 0.;

        return kOfxStatFailed;
    }

    return kOfxStatOK;
}

// overridden from OFX::Host::ImageEffect::ClipInstance
OfxRectD
OfxClipInstance::getRegionOfDefinition(OfxTime time,
                                       int view) const
{
    OfxRectD rod;
    const ViewIdx v(view);

    getRegionOfDefinitionAtView(time, &v, &rod);

    return rod;
}

// overridden from OFX::Host::ImageEffect::ClipInstance
/// override this to return the rod on the clip canonical coords!
OfxRectD
OfxClipInstance::getRegionOfDefinition(OfxTime time) const
{
    OfxRectD rod;

    getRegionOfDefinitionAtView(time, nullptr, &rod);

    return rod;
}

// overridden from OFX::Host::ImageEffect::ClipInstance
OfxStatus
OfxClipInstance::getRegionOfDefinitionStatus(OfxTime time,
                                             OfxRectD &rod) const
{
    const bool ok = getRegionOfDefinitionAtView(time, nullptr, &rod);

    return regionOfDefinitionStatus(ok, rod);
}

// overridden from OFX::Host::ImageEffect::ClipInstance
OfxStatus
OfxClipInstance::getRegionOfDefinitionStatus(OfxTime time,
                                             int view,
                                             OfxRectD &rod) const
{
    const ViewIdx v(view);
    const bool ok = getRegionOfDefinitionAtView(time, &v, &rod);

    return regionOfDefinitionStatus(ok, rod);
} // getRegionOfDefinitionStatus

#ifdef OFX_SUPPORTS_OPENGLRENDER
// overridden from OFX::Host::ImageEffect::ClipInstance
/// override this to fill in the OpenGL texture at the given time.
/// The bounds of the image on the image plane should be
/// 'appropriate', typically the value returned in getRegionsOfInterest
/// on the effect instance. Outside a render call, the optionalBounds should
/// be 'appropriate' for the.
/// If bounds is not null, fetch the indicated section of the canonical image plane.
OFX::Host::ImageEffect::Texture*
OfxClipInstance::loadTexture(OfxTime time,
                             const char *format,
                             const OfxRectD *optionalBounds)
{
    // the texture of this clip in the OpenGL render on this thread (HostSupport's RenderSession): the output
    // texture, or the input image (getImage()) uploaded to a new texture. A std::bad_alloc (no OpenGL memory, or an
    // input that couldn't be rendered) is kOfxStatErrMemory.
    OpenGLRenderScope* scope = OpenGLRenderScope::current();
    if ( !scope || !scope->ok() ) {
        return nullptr; // not in an OpenGL render
    }

    return scope->loadTexture(*this, time, format, optionalBounds);
}

#endif

// overridden from OFX::Host::ImageEffect::ClipInstance
/// override this to fill in the image at the given time.
/// The bounds of the image on the image plane should be
/// 'appropriate', typically the value returned in getRegionsOfInterest
/// on the effect instance. Outside a render call, the optionalBounds should
/// be 'appropriate' for the.
/// If bounds is not null, fetch the indicated section of the canonical image plane.
OFX::Host::ImageEffect::Image*
OfxClipInstance::getImage(OfxTime time,
                          const OfxRectD *optionalBounds)
{
    OFX::Host::ImageEffect::Image* image = 0;
    // a CPU image fetched in an OpenGL render: the context is suspended while the image renders upstream
    OpenGLRenderScope::Fetch glFetch( isOutput() ? nullptr : OpenGLRenderScope::current() );

    if ( !getImagePlaneInternal(time, ViewSpec::current(), optionalBounds, 0 /*plane*/, &image) ) {
        return 0;
    }

    return image;
}

// overridden from OFX::Host::ImageEffect::ClipInstance
OFX::Host::ImageEffect::Image*
OfxClipInstance::getStereoscopicImage(OfxTime time,
                                      int view,
                                      const OfxRectD *optionalBounds)
{
    OFX::Host::ImageEffect::Image* image = 0;
    OpenGLRenderScope::Fetch glFetch( isOutput() ? nullptr : OpenGLRenderScope::current() );

    if ( !getImagePlaneInternal(time, ViewSpec(view), optionalBounds, 0 /*plane*/, &image) ) {
        return 0;
    }

    return image;
}

// overridden from OFX::Host::ImageEffect::ClipInstance
OFX::Host::ImageEffect::Image*
OfxClipInstance::getImagePlane(OfxTime time,
                               int view,
                               const std::string& plane,
                               const OfxRectD *optionalBounds)
{
    if ( !MathUtils::isFinite(time) ) {
        // time is NaN or infinite (tested with MathUtils::isFinite, which works with -ffast-math)

        return NULL;
    }

    ViewSpec spec;
    // The Foundry Furnace plug-ins pass -1 to the view parameter, we need to deal with it.
    if (view == -1) {
        spec = ViewSpec::current();
    } else {
        spec = ViewIdx(view);
    }

    OFX::Host::ImageEffect::Image* image = 0;
    OpenGLRenderScope::Fetch glFetch( isOutput() ? nullptr : OpenGLRenderScope::current() );
    if ( !getImagePlaneInternal(time, spec, optionalBounds, &plane, &image) ) {
        return 0;
    }

    return image;
}

bool
OfxClipInstance::getImagePlaneInternal(OfxTime time,
                                       ViewSpec view,
                                       const OfxRectD *optionalBounds,
                                       const std::string* ofxPlane,
                                       OFX::Host::ImageEffect::Image** image)
{
    if ( !MathUtils::isFinite(time) ) {
        // time is NaN or infinite (tested with MathUtils::isFinite, which works with -ffast-math)

        return false;
    }

    // During a render with a buffer API (OpenCL, Metal, CUDA) of this clip's instance, on this thread: the plug-in
    // gets the API's images (GPURenderSession), made from the host's CPU images
    GPURenderSession* const gpuSession = _effectInstance ? GPURenderSessionThread::find(*_effectInstance) : nullptr;
    if (gpuSession) {
        try {
            OFX::Host::ImageEffect::Image* cpuImage = nullptr;
            bool ok = false;
            {
                const GPURenderSessionThread::CPUImages cpuImages(*_effectInstance);
                ok = getImagePlaneInternal(time, view, optionalBounds, ofxPlane, &cpuImage);
            }
            if (!ok || !cpuImage) {
                return false;
            }
            // released also when the copy to the API throws (a std::bad_alloc from a staging buffer or a new image):
            // a reference left would keep the image pinned (OfxImageCommon) for good. The session takes its own
            // reference if it needs the host's pixels after the call (SessionImages::keepUntilFence()), and keeps it
            // on purpose when the session's final wait fails (SessionImages::abandonPending(): the device may still
            // read that memory): this image then stays pinned until Natron quits, which costs memory but holds no
            // lock that a render waits for.
            const ImageReference release(cpuImage);
            *image = gpuSession->getImage(*this, cpuImage);

            return *image != nullptr;
        } catch (...) {
            // The input couldn't be rendered (a std::bad_alloc from the render upstream, below) or copied to the API:
            // the session failed. The plug-in may ignore the failed fetch (HostSupport's clipGetImage returns
            // kOfxStatErrMemory) and render without this input, so its render isn't accepted (OpenGL: inputFailed()).
            // The session's flag, not only the thread-local one below: on a thread of the multi-thread suite, the
            // thread-local render args are a copy of the action thread's, which the action never reads.
            gpuSession->setInputFailed();
            throw;
        }
    }
    if ( isOutput() ) {
        return getOutputImageInternal(ofxPlane, image);
    }
    try {
        return getInputImageInternal(time, view, optionalBounds, ofxPlane, image);
    } catch (const std::bad_alloc&) {
        // During an OpenGL render, the input could not be rendered (a render upstream that would wait for another
        // render, #1998): clipLoadTexture or clipGetImage returns kOfxStatErrMemory, and the frame is rendered again
        // without OpenGL, even if the plug-in goes on without this input (#1945); the same with a buffer API. Nothing
        // is set outside a GPU render.
        getEffectHolder()->setThreadLocalGPUInputFailed();
        throw;
    }
}

bool
OfxClipInstance::getInputImageInternal(const OfxTime time,
                                       const ViewSpec viewParam,
                                       const OfxRectD *optionalBounds,
                                       const std::string* ofxPlane,
                                       OFX::Host::ImageEffect::Image** retImage)
{
    assert( !isOutput() );
    assert(retImage);

    ClipDataTLSPtr tls = _imp->tlsData->getTLSData();

    EffectInstancePtr effect = getEffectHolder();
    assert(effect);
    int inputnb = getInputNb();
    const std::string& thisClipComponents = getComponents();

    //If components param is not set (i.e: the plug-in uses regular clipGetImage call) then figure out the plane from the TLS set in OfxEffectInstance::render
    //otherwise use the param sent by the plug-in call of clipGetImagePlane

    //bool isMultiplanar = effect->isMultiPlanar();
    ImagePlaneDesc comp;
    if (!ofxPlane) {
        EffectInstance::ComponentsNeededMapPtr neededComps;
        effect->getThreadLocalNeededComponents(&neededComps);
        bool foundCompsInTLS = false;
        if (neededComps) {
            EffectInstance::ComponentsNeededMap::iterator found = neededComps->find(inputnb);
            if ( found != neededComps->end() ) {
                if ( found->second.empty() ) {
                    ///We are in the case of a multi-plane effect who did not specify correctly the needed components for an input
                    //fallback on the basic components indicated on the clip
                    //This could be the case for example for the Mask Input
                    ImagePlaneDesc pairedComp;
                    ImagePlaneDesc::mapOFXComponentsTypeStringToPlanes( thisClipComponents, &comp, &pairedComp );

                    foundCompsInTLS = true;
                    //qDebug() << _imp->nodeInstance->getScriptName_mt_safe().c_str() << " didn't specify any needed components via getClipComponents for clip " << getName().c_str();
                } else {
                    comp = found->second.front();
                    foundCompsInTLS = true;
                    if ( (found->second.size() > 1) && !effect->isMultiPlanar() ) {
                        // An effect that is not multi-planar and is asked for several planes at once (all the
                        // layers, or a paired plane: motion vectors, disparity) renders them one after the
                        // other: the plane to fetch is the one being rendered, not the first of those asked.
                        ImagePlaneDesc planeBeingRendered;
                        if ( effect->getThreadLocalPlaneBeingRendered(&planeBeingRendered) &&
                             (planeBeingRendered.getNumComponents() > 0) ) {
                            std::list<ImagePlaneDesc>::const_iterator same = ImagePlaneDesc::findEquivalentLayer( planeBeingRendered, found->second.begin(), found->second.end() );
                            if ( same != found->second.end() ) {
                                comp = *same;
                            }
                        }
                    }
                }
            }
        }

        if (!foundCompsInTLS) {
            ///We are in analysis or the effect does not have any input
            std::bitset<4> processChannels;
            bool isAll;

            std::list<ImagePlaneDesc> availableLayers;
            effect->getAvailableLayers(time, ViewIdx(0), inputnb, &availableLayers);
            const bool hasSelector = effect->getNode()->getSelectedLayer(inputnb, availableLayers, &processChannels, &isAll, &comp);
            if ( !hasSelector || isAll || (comp.getNumComponents() == 0) ) {
                // There's no selector, or it selects no single layer: with "All Planes" checked, no layer is
                // returned. Fall back on the basic components indicated on the clip, as
                // EffectInstance::getComponentsNeededDefault() does for a render.
                ImagePlaneDesc pairedComp;
                ImagePlaneDesc::mapOFXComponentsTypeStringToPlanes( thisClipComponents, &comp, &pairedComp );
            }
        }
    } else {
        if (*ofxPlane == kFnOfxImagePlaneColour) {
            ImagePlaneDesc pairedComp;
            ImagePlaneDesc::mapOFXComponentsTypeStringToPlanes( thisClipComponents, &comp, &pairedComp );
        } else {
            comp = ImagePlaneDesc::mapOFXPlaneStringToPlane(*ofxPlane);
        }
    }

    if (comp.getNumComponents() == 0) {
        return false;
    }
    if ( !MathUtils::isFinite(time) ) {
        // time is NaN or infinite (tested with MathUtils::isFinite, which works with -ffast-math)
        return false;
    }


    unsigned int mipmapLevel = 0;
    // Get mipmaplevel and view from the TLS
#ifdef DEBUG
    if ( !tls || tls->view.empty() ) {
        if ( QThread::currentThread() != qApp->thread() ) {
            qDebug() << effect->getNode()->getScriptName_mt_safe().c_str()
                     << " is trying to call clipGetImage on a thread not controlled by Natron (a thread of its own, not "
               "one of the multi-thread suite).\n If you're a developer of that plug-in, please fix it. Natron is "
               "now going to try to recover from that mistake but doing so can yield unpredictable results.";
        }
    }
#endif
    assert( !viewParam.isAll() );
    ViewIdx view;
    if (tls) {
        if ( viewParam.isCurrent() ) {
            if ( tls->view.empty() ) {
                view = ViewIdx(0);
            } else {
                view = tls->view.back();
            }
        } else {
            view = ViewIdx( viewParam.value() );
        }

        if ( tls->mipmapLevel.empty() ) {
            mipmapLevel = 0;
        } else {
            mipmapLevel = tls->mipmapLevel.back();
        }
    } else {
        if ( viewParam.isCurrent() ) {
            // no TLS
            view = ViewIdx(0);
        } else {
            view = ViewIdx( viewParam.value() );
        }
    }

    // If the plug-in is requesting the colour plane, it is expected that we return
    // an image mapped to the clip components
    const bool mapImageToClipPref = !ofxPlane || *ofxPlane == kFnOfxImagePlaneColour;

    // Each call returns a new image (OFX 1.5.1, clipGetImage: "If clipGetImage is called twice with the same
    // parameters, then two separate image handles will be returned, each of which must be release."), which
    // covers the requested region ("The returned image will be *at least* as big as this region"). The
    // images of an earlier call are not reused: they may not cover the region, and their handle must not
    // be returned twice. getImage() gets the pixels from the input images of this render or from the cache.

    const RenderScale renderScale = RenderScale::fromMipmapLevel(mipmapLevel);
    RectD bounds;
    if (optionalBounds) {
        bounds.x1 = optionalBounds->x1;
        bounds.y1 = optionalBounds->y1;
        bounds.x2 = optionalBounds->x2;
        bounds.y2 = optionalBounds->y2;
    }

    bool multiPlanar = effect->isMultiPlanar();
    RectI renderWindow;
    Transform::Matrix3x3Ptr transform;
    int transformEdges = 0;
    // Rendering the input may wait for other threads (a render lock held by another render, tiles, the
    // multi-thread suite, an image being rendered elsewhere). Those threads may need the GIL,
    // e.g. to evaluate a Python expression. This thread holds it when a Python script triggered the action
    // (param.set() calling kOfxActionInstanceChanged): release it until the image is pinned (#1653). The render
    // takes it again where it runs Python.
    PythonGILUnlocker gilUnlocker;
    ImagePtr image = effect->getImage(inputnb, time, renderScale, view,
                                      optionalBounds ? &bounds : NULL,
                                      &comp,
                                      mapImageToClipPref,
                                      false /*dontUpscale*/,
                                      nullptr,
                                      &renderWindow,
                                      &transform,
                                      &transformEdges);


    if ( !image || renderWindow.isNull() ) {
        return 0;
    }
    OpenGLRenderScope* const glScope = OpenGLRenderScope::current();
    const bool loadingTexture = glScope && glScope->isLoadingTexture(*this);
    // The texture itself, as renderRoI() made the image for this render only. If the plug-in then fetches the image again,
    // the nodes above render again, 2^n times above n such nodes: so from then on, the clip gets a copy of the texture
    OFX::Host::ImageEffect::GPUImageUse gpuUse = OFX::Host::ImageEffect::GPUImageUse::Last;
    if ( glScope && glScope->gaveTexture( *this, image->getKey() ) ) {
        _imp->fetchesAgain = true;
    }
    if (_imp->fetchesAgain) {
        gpuUse = OFX::Host::ImageEffect::GPUImageUse::Shared;
    } else if ( loadingTexture && image->getGPUImage() ) {
        glScope->setGaveTexture( *this, image->getKey() );
    }
    if (!image->isRAMValid() && !loadingTexture) {
        // the image stayed on the GPU for this OpenGL render (GPUChain.h), but the plug-in wants it in RAM
        // (clipGetImage): copied now. (A std::bad_alloc if it can't be: rendered again without OpenGL.)
        OpenGLFrameLease::ensureRAM(image);
    }

    std::string components;
    int nComps;
    if (multiPlanar) {
        components = ImagePlaneDesc::mapPlaneToOFXComponentsTypeString( image->getComponents() );
        nComps = image->getComponents().getNumComponents();
    } else {
        components = thisClipComponents;
        ImagePlaneDesc plane, pairedComp;
        ImagePlaneDesc::mapOFXComponentsTypeStringToPlanes( components, &plane, &pairedComp );
        nComps = plane.getNumComponents();
    }


#ifdef DEBUG
    // This will dump the image as seen from the plug-in
    /*QString filename;
       QTextStream ts(&filename);
       QDateTime now = QDateTime::currentDateTime();
       ts << "img_" << time << "_"  << now.toMSecsSinceEpoch() << ".png";
       appPTR->debugImage(image.get(), renderWindow, filename);*/
#endif

    double par = getAspectRatio();
    // A plug-in that needs its frames in order (kOfxImageEffectInstancePropSequentialRender = 1, e.g. WriteFFmpeg) puts
    // them in order itself when Natron renders the frames of a render on disk in parallel: its render action waits for
    // the earlier frames, with its source images. An earlier frame may have to render other pixels of one of them (a
    // cached image of a node upstream that both frames use, e.g. one that a Transform passes through, #248), or to grow
    // it: the image is only pinned (Image::BufferPin), which no render waits for (#2556), so no copy is needed.
    *retImage = new OfxImage(image, OfxImageCommon::eAccessRead, renderWindow, transform, transformEdges, components, nComps, par, gpuUse);

    return true;
} // OfxClipInstance::getInputImageInternal

bool
OfxClipInstance::getOutputImageInternal(const std::string* ofxPlane,
                                        OFX::Host::ImageEffect::Image** retImage)
{
    ClipDataTLSPtr tls = _imp->tlsData->getTLSData();
    RenderActionDataPtr renderData;

    assert(retImage);

    //If components param is not set (i.e: the plug-in uses regular clipGetImage call) then figure out the plane from the TLS set in OfxEffectInstance::render
    //otherwise use the param sent by the plug-in call of clipGetImagePlane
    if (tls) {
        if ( !tls->renderData.empty() ) {
            renderData = tls->renderData.back();
            assert(renderData);
        }
    }

    EffectInstancePtr effect = getEffectHolder();
    bool isMultiplanar = effect->isMultiPlanar();
    ImagePlaneDesc natronPlane;
    if (!ofxPlane) {
        if (renderData) {
            natronPlane = renderData->clipComponents;
        }

        /*
           If the plugin is multi-planar, we are in the situation where it called the regular clipGetImage without a plane in argument
           so the components will not have been set on the TLS hence just use regular components.
         */
        if ( (natronPlane.getNumComponents() == 0) && effect->isMultiPlanar() ) {
            ImagePlaneDesc pairedPlane;
            ImagePlaneDesc::mapOFXComponentsTypeStringToPlanes(getComponents(), &natronPlane, &pairedPlane);

        }
        assert(natronPlane.getNumComponents() > 0);
    } else {
        if (*ofxPlane == kFnOfxImagePlaneColour) {
            ImagePlaneDesc pairedComp;
            ImagePlaneDesc::mapOFXComponentsTypeStringToPlanes( getComponents(), &natronPlane, &pairedComp );
        } else {
            natronPlane = ImagePlaneDesc::mapOFXPlaneStringToPlane(*ofxPlane);
        }
    }

    if (natronPlane.getNumComponents() == 0) {
        return false;
    }


    //Look into TLS what planes are being rendered in the render action currently and the render window
    std::map<ImagePlaneDesc, EffectInstance::PlaneToRender> outputPlanes;
    RectI renderWindow;
    ImagePlaneDesc planeBeingRendered;
    bool ok = effect->getThreadLocalRenderedPlanes(&outputPlanes, &planeBeingRendered, &renderWindow);
    if (!ok) {
        return false;
    }

    ImagePtr outputImage;

    /*
       If the plugin is multiplanar return exactly what it requested.
       Otherwise, hack the clipGetImage and return the plane requested by the user via the interface instead of the colour plane.
     */
    const std::string& layerName = /*multiPlanar ?*/ natronPlane.getPlaneID(); // : planeBeingRendered.getLayerName();

    for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::iterator it = outputPlanes.begin(); it != outputPlanes.end(); ++it) {
        if (it->first.getPlaneID() == layerName) {
            outputImage = it->second.tmpImage;
            break;
        }
    }

    //The output image MAY not exist in the TLS in some cases:
    //e.g: Natron requested Motion.Forward but plug-ins only knows how to render Motion.Forward + Motion.Backward
    //We then just allocate on the fly the plane and cache it.
    if (!outputImage) {
        outputImage = effect->allocateImagePlaneAndSetInThreadLocalStorage(natronPlane);
    }

    //If we don't have it by now then something is really wrong either in TLS or in the plug-in.
    assert(outputImage);
    if (!outputImage) {
        return false;
    }


    // Each call returns a new handle to the output image (OFX 1.5.1, clipGetImage: "If clipGetImage is called twice
    // with the same parameters, then two separate image handles will be returned, each of which must be release"),
    // as for the input clips: the handles of one render share the pixels of outputImage.
    std::string ofxComponents;
    int nComps;
    if (isMultiplanar) {
        ofxComponents = ImagePlaneDesc::mapPlaneToOFXComponentsTypeString( outputImage->getComponents() );
        nComps = outputImage->getComponents().getNumComponents();
    } else {
        ofxComponents = getComponents();
        ImagePlaneDesc natronComps, pairedComps;
        ImagePlaneDesc::mapOFXComponentsTypeStringToPlanes(ofxComponents, &natronComps, &pairedComps);
        nComps = natronComps.getNumComponents();
        assert( nComps == (int)outputImage->getComponentsCount() );
        if ( nComps != (int)outputImage->getComponentsCount() ) {
            return false;
        }
    }

    if ( !outputImage->isRAMValid() ) {
        // the output of an OpenGL render, which stays on the GPU (GPUChain.h). The render takes it without pixels, for
        // OpenGLRenderScope::setOutput(); a plug-in that then asks for it with clipGetImage gets memory that it may read and
        // write, as without the chains. What it writes there is dropped: the output is the texture
        const OpenGLRenderScope* const glScope = OpenGLRenderScope::current();
        if ( !glScope || !glScope->ok() || glScope->session().output() ) {
            outputImage->allocateRAM();
        }
    }

    //The output clip doesn't have any transform matrix
    double par = getAspectRatio();
    *retImage = new OfxImage(outputImage, OfxImageCommon::eAccessWrite, renderWindow, Transform::Matrix3x3Ptr(), 0, ofxComponents, nComps, par);

    return true;
} // OfxClipInstance::getOutputImageInternal

ImageBitDepthEnum
OfxClipInstance::ofxDepthToNatronDepth(const std::string & depth, bool throwOnFailure)
{
    if (depth == kOfxBitDepthByte) {
        return eImageBitDepthByte;
    } else if (depth == kOfxBitDepthShort) {
        return eImageBitDepthShort;
    } else if (depth == kOfxBitDepthHalf) {
        return eImageBitDepthHalf;
    } else if (depth == kOfxBitDepthFloat) {
        return eImageBitDepthFloat;
    } else if (depth == kOfxBitDepthNone) {
        return eImageBitDepthNone;
    } else if (throwOnFailure) {
        throw std::runtime_error(depth + ": unsupported bitdepth");
    }
    return eImageBitDepthNone;
}

const std::string&
OfxClipInstance::natronsDepthToOfxDepth(ImageBitDepthEnum depth)
{
    static const std::string byte(kOfxBitDepthByte);
    static const std::string shrt(kOfxBitDepthShort);
    static const std::string flt(kOfxBitDepthFloat);
    static const std::string hlf(kOfxBitDepthHalf);
    static const std::string none(kOfxBitDepthNone);

    switch (depth) {
    case eImageBitDepthByte:

        return byte;
    case eImageBitDepthShort:

        return shrt;
    case eImageBitDepthHalf:

        return hlf;
    case eImageBitDepthFloat:

        return flt;
    case eImageBitDepthNone:

        return none;
    }

    return none;
}

ImagePremultiplicationEnum
OfxClipInstance::ofxPremultToNatronPremult(const std::string& str)
{
    if (str == kOfxImagePreMultiplied) {
        return eImagePremultiplicationPremultiplied;
    } else if (str == kOfxImageUnPreMultiplied) {
        return eImagePremultiplicationUnPremultiplied;
    } else if (str == kOfxImageOpaque) {
        return eImagePremultiplicationOpaque;
    } else {
        assert(false);

        return eImagePremultiplicationPremultiplied;
    }
}

const std::string&
OfxClipInstance::natronsPremultToOfxPremult(ImagePremultiplicationEnum premult)
{
    static const std::string prem(kOfxImagePreMultiplied);
    static const std::string unprem(kOfxImageUnPreMultiplied);
    static const std::string opq(kOfxImageOpaque);

    switch (premult) {
    case eImagePremultiplicationPremultiplied:

        return prem;
    case eImagePremultiplicationUnPremultiplied:

        return unprem;
    case eImagePremultiplicationOpaque:

        return opq;
    }

    return prem;
}

ImageFieldingOrderEnum
OfxClipInstance::ofxFieldingToNatronFielding(const std::string& fielding)
{
    if (fielding == kOfxImageFieldNone) {
        return eImageFieldingOrderNone;
    } else if (fielding == kOfxImageFieldLower) {
        return eImageFieldingOrderLower;
    } else if (fielding == kOfxImageFieldUpper) {
        return eImageFieldingOrderUpper;
    } else {
        assert(false);
        throw std::invalid_argument("Unknown fielding " + fielding);
    }
}

const std::string&
OfxClipInstance::natronsFieldingToOfxFielding(ImageFieldingOrderEnum fielding)
{
    static const std::string noFielding(kOfxImageFieldNone);
    static const std::string upperFielding(kOfxImageFieldUpper);
    static const std::string lowerFielding(kOfxImageFieldLower);

    switch (fielding) {
    case eImageFieldingOrderNone:

        return noFielding;
    case eImageFieldingOrderUpper:

        return upperFielding;
    case eImageFieldingOrderLower:

        return lowerFielding;
    }

    return noFielding;
}

namespace {
std::atomic<int> gLiveOfxImages(0);
}

struct OfxImageCommonPrivate
{
    OFX::Host::ImageEffect::ImageBase* ofxImageBase;
    ImagePtr natronImage;
    GenericAccessPtr access;
    std::string components;
    std::unique_ptr<RamBuffer<unsigned char> > localBuffer;

    OfxImageCommonPrivate(OFX::Host::ImageEffect::ImageBase* ofxImageBase,
                          const ImagePtr& image)
        : ofxImageBase(ofxImageBase)
        , natronImage(image)
        , access()
        , components()
        , localBuffer()
    {
        ++gLiveOfxImages;
    }

    ~OfxImageCommonPrivate()
    {
        --gLiveOfxImages;
    }

    OfxImageCommonPrivate(const OfxImageCommonPrivate&) = delete;
    OfxImageCommonPrivate& operator=(const OfxImageCommonPrivate&) = delete;
};

// static
int
OfxImageCommon::liveCount()
{
    return gLiveOfxImages;
}

ImagePtr
OfxImageCommon::getInternalImage() const
{
    return _imp->natronImage;
}

const std::string&
OfxImageCommon::getComponentsString() const
{
    return _imp->components;
}

OfxImageCommon::OfxImageCommon(OFX::Host::ImageEffect::ImageBase* ofxImageBase,
                               const NATRON_NAMESPACE::ImagePtr& internalImage,
                               AccessEnum accessMode,
                               const RectI& renderWindow,
                               const Transform::Matrix3x3Ptr& mat,
                               int transformEdges,
                               const std::string& components,
                               int nComps,
                               double par)
    : _imp( new OfxImageCommonPrivate(ofxImageBase, internalImage) )
{
    const bool isSrcImage = accessMode != eAccessWrite;
    _imp->components = components;

    assert(internalImage);

    const unsigned int mipmapLevel = internalImage->getMipmapLevel();
    const OfxPointD scale = RenderScale::fromMipmapLevel(mipmapLevel).toOfxPointD();
    ofxImageBase->setDoubleProperty(kOfxImageEffectPropRenderScale, scale.x, 0);
    ofxImageBase->setDoubleProperty(kOfxImageEffectPropRenderScale, scale.y, 1);

    const RectD & rod = internalImage->getRoD(); // Not the OFX RoD!!! Image::getRoD() is in *CANONICAL* coordinates

    // Pin the buffer of the image before reading its bounds: until then, another thread may grow it in place
    // (Image::ensureBounds()), and the plug-in would see the new buffer with the old bounds and row bytes, i.e. a
    // sheared and shifted image. The pin is held as long as this OfxImage exists. It is not a lock (#2556): the
    // plug-in holds its images across clipGetImage, which may wait for other threads, and those may render other
    // pixels of the same cached image meanwhile (mark them, write them, mark them as rendered), as this render does
    // with the pixels it owns.
    // (An image of a chain of GPU renders has no pixels in RAM: no pin and a null data pointer. HostSupport's RenderSession
    // takes its GPU image, or for an output keeps its texture: see GPUChain.h.)
    const bool inRAM = internalImage->isRAMValid();
    const NATRON_NAMESPACE::Image::BufferPinPtr pin = inRAM ? std::make_shared<NATRON_NAMESPACE::Image::BufferPin>(internalImage) : nullptr;

    // The bounds of the image at the moment we peak the rowBytes and the internal buffer pointer.
    // Note that once the pin is released, the image may be resized afterwards (only bigger)
    const RectI bounds = pin ? pin->getBounds() : internalImage->getBounds();
    const RectI pluginsSeenBounds = renderWindow.intersect(bounds);

    int dataSizeOf = getSizeOfForBitDepth( internalImage->getBitDepth() );

    if (!inRAM) {
        ofxImageBase->setIntProperty(kOfxImagePropRowBytes, bounds.width() * nComps * dataSizeOf);
        ofxImageBase->setPointerProperty(kOfxImagePropData, nullptr);
    } else if (isSrcImage) {
        // Some plug-ins need a local version of the input image because they modify it (e.g: ReMap). This is out of spec
        // and if it does so, it may modify the cached output of the node from which this input image comes from.
        // To circumvent this, we copy the source image into a local temporary buffer only used by the plug-in which is released
        // when this OfxImage is destroyed. By default this local copy is deactivated, to activate it, the user has to go
        // in the preferences and check "Use input image copy for plug-ins rendering".
        const bool copySrcToPluginLocalData = appPTR->isCopyInputImageForPluginRenderEnabled();
        const NATRON_NAMESPACE::Image::BufferPinPtr& access = pin;

        const std::size_t srcRowSize = bounds.width() * nComps  * dataSizeOf;

        // row bytes
        ofxImageBase->setIntProperty(kOfxImagePropRowBytes, srcRowSize);

        {
            if (!copySrcToPluginLocalData) {
                const unsigned char* ptr = access->pixelAt( pluginsSeenBounds.left(), pluginsSeenBounds.bottom() );
                assert(ptr);
                ofxImageBase->setPointerProperty( kOfxImagePropData, const_cast<unsigned char*>(ptr) );
                _imp->access = access;
            } else {
                std::size_t dstRowSize = pluginsSeenBounds.width() * dataSizeOf * nComps;
                std::size_t bufferSize = dstRowSize * pluginsSeenBounds.height();
                _imp->localBuffer.reset( new RamBuffer<unsigned char>() );
                _imp->localBuffer->resize(bufferSize);
                unsigned char* localBufferData = _imp->localBuffer->getData();
                assert(localBufferData);
                if (localBufferData) {
                    unsigned char* dstPixels = localBufferData;
                    const unsigned char* srcPix = access->pixelAt( pluginsSeenBounds.left(), pluginsSeenBounds.bottom() );
                    assert(srcPix);
                    for (int y = pluginsSeenBounds.y1; y < pluginsSeenBounds.y2; ++y,
                         dstPixels += dstRowSize,
                         srcPix += srcRowSize) {

                        memcpy(dstPixels, srcPix, dstRowSize);
                    }

                }
                ofxImageBase->setPointerProperty( kOfxImagePropData, localBufferData );
                // we changed row bytes
                ofxImageBase->setIntProperty(kOfxImagePropRowBytes, dstRowSize);
            }
        }
    } else {
        const std::size_t srcRowSize = bounds.width() * nComps  * dataSizeOf;

        // row bytes
        ofxImageBase->setIntProperty(kOfxImagePropRowBytes, srcRowSize);

        const NATRON_NAMESPACE::Image::BufferPinPtr& access = pin;

        unsigned char* ptr = access->pixelAt( pluginsSeenBounds.left(), pluginsSeenBounds.bottom() );
        assert(ptr);
        ofxImageBase->setPointerProperty( kOfxImagePropData, ptr);

        _imp->access = access;
    } // isSrcImage

    ///Do not activate this assert! The render window passed to renderRoI can be bigger than the actual RoD of the effect
    ///in which case it is just clipped to the RoD.
    //assert(bounds.contains(renderWindow));

    ///We set the render window that was given to the render thread instead of the actual bounds of the image
    ///so we're sure the plug-in doesn't attempt to access outside pixels.
    ofxImageBase->setIntProperty(kOfxImagePropBounds, pluginsSeenBounds.left(), 0);
    ofxImageBase->setIntProperty(kOfxImagePropBounds, pluginsSeenBounds.bottom(), 1);
    ofxImageBase->setIntProperty(kOfxImagePropBounds, pluginsSeenBounds.right(), 2);
    ofxImageBase->setIntProperty(kOfxImagePropBounds, pluginsSeenBounds.top(), 3);

    // http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxImagePropRegionOfDefinition
    // " An image's region of definition, in *PixelCoordinates,* is the full frame area of the image plane that the image covers."
    // Image::getRoD() is in *CANONICAL* coordinates
    // OFX::Image RoD is in *PIXEL* coordinates
    const RectI pixelRod = rod.toPixelEnclosing(mipmapLevel, internalImage->getPixelAspectRatio());
    ofxImageBase->setIntProperty(kOfxImagePropRegionOfDefinition, pixelRod.left(), 0);
    ofxImageBase->setIntProperty(kOfxImagePropRegionOfDefinition, pixelRod.bottom(), 1);
    ofxImageBase->setIntProperty(kOfxImagePropRegionOfDefinition, pixelRod.right(), 2);
    ofxImageBase->setIntProperty(kOfxImagePropRegionOfDefinition, pixelRod.top(), 3);

    //pluginsSeenBounds must be contained in pixelRod
    assert( pluginsSeenBounds.left() >= pixelRod.left() && pluginsSeenBounds.right() <= pixelRod.right() &&
            pluginsSeenBounds.bottom() >= pixelRod.bottom() && pluginsSeenBounds.top() <= pixelRod.top() );


    ofxImageBase->setStringProperty( kOfxImageEffectPropComponents, components);
    ofxImageBase->setStringProperty( kOfxImageEffectPropPixelDepth, OfxClipInstance::natronsDepthToOfxDepth( internalImage->getBitDepth() ) );
    ofxImageBase->setStringProperty( kOfxImageEffectPropPreMultiplication, OfxClipInstance::natronsPremultToOfxPremult( internalImage->getPremultiplication() ) );
    // Natron renders full frames (kOfxImageEffectPropFieldToRender is kOfxImageFieldNone), so an image is "an
    // unfielded frame" (ofxImageEffect.h, kOfxImagePropField), even from interlaced material: kOfxImageFieldLower and
    // kOfxImageFieldUpper mean "the image is fielded and contains a single field". The clip's
    // kOfxImageClipPropFieldOrder still gives the fielding of the material.
    ofxImageBase->setStringProperty(kOfxImagePropField, kOfxImageFieldNone);
    // "allows a plug-in to differentiate between images ... If ... the image has changed in some way then the plugin can
    // detect this via an identifier change" (ofxImageEffect.h, kOfxImagePropUniqueIdentifier). The hash of the image's
    // cache key (node, time, view, ...) is shared by the images that the cache keeps under the same key: the mipmap
    // levels, the planes, the components, the depths and the premultiplications of one render. They differ in these.
    {
        const ImagePlaneDesc& plane = internalImage->getComponents();
        std::string id = QString::number(internalImage->getHashKey(), 16).toStdString();
        id += '.';
        id += QString::number(mipmapLevel).toStdString();
        id += '.';
        id += plane.getPlaneID();
        id += '.';
        id += plane.getChannelsLabel();
        id += '.';
        id += OfxClipInstance::natronsDepthToOfxDepth( internalImage->getBitDepth() );
        id += '.';
        id += OfxClipInstance::natronsPremultToOfxPremult( internalImage->getPremultiplication() );
        ofxImageBase->setStringProperty(kOfxImagePropUniqueIdentifier, id);
    }
    ofxImageBase->setDoubleProperty( kOfxImagePropPixelAspectRatio, par );

    //Attach the transform matrix if any
    if (mat) {
        OFX::Host::Property::PropSpec propSpec[] = {
            // If the clip descriptor has kFnOfxImageEffectCanTransform set to 1,
            // this property contains a 3x3 matrix corresponding to a transform
            // in PIXEL coordinate space, going from the source image to the destination, defaults to the identity matrix.
            // A matrix filled with zeroes is considered as the identity matrix (i.e. no transform)

            { kFnOfxPropMatrix2D, OFX::Host::Property::eDouble, 9, true, "0" },
            // the edge handling of the folded transform, next to it (ofxNatron.h: Natron sets
            // kNatronOfxImageEffectHostPropSupportsTransformEdges): the value of the folded node closest to the
            // source that isn't 0, or 0 (see EffectInstance::tryConcatenateTransforms())
            { kNatronOfxImageEffectPropTransformEdges, OFX::Host::Property::eInt, 1, true, "0" },
            OFX::Host::Property::propSpecEnd
        };
        ofxImageBase->addProperties(propSpec);

        ofxImageBase->setDoubleProperty(kFnOfxPropMatrix2D, mat->a, 0);
        ofxImageBase->setDoubleProperty(kFnOfxPropMatrix2D, mat->b, 1);
        ofxImageBase->setDoubleProperty(kFnOfxPropMatrix2D, mat->c, 2);

        ofxImageBase->setDoubleProperty(kFnOfxPropMatrix2D, mat->d, 3);
        ofxImageBase->setDoubleProperty(kFnOfxPropMatrix2D, mat->e, 4);
        ofxImageBase->setDoubleProperty(kFnOfxPropMatrix2D, mat->f, 5);

        ofxImageBase->setDoubleProperty(kFnOfxPropMatrix2D, mat->g, 6);
        ofxImageBase->setDoubleProperty(kFnOfxPropMatrix2D, mat->h, 7);
        ofxImageBase->setDoubleProperty(kFnOfxPropMatrix2D, mat->i, 8);

        ofxImageBase->setIntProperty(kNatronOfxImageEffectPropTransformEdges, transformEdges);
    } else {
        for (int i = 0; i < 9; ++i) {
            ofxImageBase->setDoubleProperty(kFnOfxPropMatrix2D, 0., i);
        }
    }
}

// The image touches no render or thread state here: HostSupport may release it on another thread than the one that
// fetched it (a GPU session keeps a source image until the device has read it, and releases it on the thread that
// waits for that), so the destructor only releases the access and the pixels that it holds.
OfxImageCommon::~OfxImageCommon()
{
}

int
OfxClipInstance::getInputNb() const
{
    if (_isOutput) {
        return -1;
    }

    return _imp->nodeInstance.lock()->getClipInputNumber(this);
}

EffectInstancePtr
OfxClipInstance::getEffectHolder() const
{
    OfxEffectInstancePtr effect = _imp->nodeInstance.lock();

    if (!effect) {
        return effect;
    }
    if ( effect->isReader() ) {
        EffectInstancePtr ioContainer = effect->getNode()->getIOContainerEffect();
        if (ioContainer) {
            return ioContainer;
        }
    }

    return effect;
}

EffectInstancePtr
OfxClipInstance::getAssociatedNode() const
{
    EffectInstancePtr effect = getEffectHolder();

    assert(effect);
    if ( (getName() == CLIP_OFX_ROTO) && effect->getNode()->isRotoNode() ) {
        return effect;
    }
    if (_isOutput) {
        return effect;
    } else {
        return effect->getInput( getInputNb() );
    }
}

OfxClipInstance::ClipDataTLSPtr
OfxClipInstance::setClipTLS(ViewIdx view,
                            unsigned int mipmapLevel,
                            const ImagePlaneDesc& components)
{
    ClipDataTLSPtr tls = _imp->tlsData->getOrCreateTLSData();

    assert(tls);
    RenderActionDataPtr d( new RenderActionData() );
    d->clipComponents = components;
    const unsigned long long nativeThread = DebuggerBacktrace::nativeThreadId();
    if ( tls->view.empty() ) {
        tls->setByNativeThread = nativeThread;
    } else if (tls->setByNativeThread != nativeThread) {
        // an action of another thread is running on this storage of this thread: two threads share a QThread (#2124)
        OfxEffectInstancePtr effect = _imp->nodeInstance.lock();
        NodePtr node = effect ? effect->getNode() : NodePtr();
        std::cerr << "OfxClipInstance::setClipTLS(): the clip thread storage of " << getName() << " of "
                  << ( node ? node->getScriptName_mt_safe() : std::string("?") ) << " on " << currentThreadDescription()
                  << " is in use by an action of native thread " << tls->setByNativeThread << std::endl;
        DebuggerBacktrace::print("OfxClipInstance::setClipTLS(): a clip thread storage in use by another thread");
    }
    // all three or none: invalidateClipTLS() pops the three
    tls->view.push_back(view);
    try {
        tls->mipmapLevel.push_back(mipmapLevel);
    } catch (...) {
        tls->view.pop_back();
        throw;
    }
    try {
        tls->renderData.push_back(d);
    } catch (...) {
        tls->mipmapLevel.pop_back();
        tls->view.pop_back();
        throw;
    }
    ++clipTLSDepth;

    return tls;
}

void
OfxClipInstance::invalidateClipTLS(const ClipDataTLSPtr& tls)
{
    assert(tls);
    if (!tls) {
        return;
    }
    --clipTLSDepth;
    // The storage that setClipTLS() pushed on must still be the storage of this clip on this thread: if it was
    // removed meanwhile (#2124), the action read none after that. Say which thread and effect (the render soak test
    // fails on this line). A second lookup tells a removal (it finds the same) from a lookup that failed while the
    // storage was there (it finds it).
    const ClipDataTLSPtr current = _imp->tlsData->getTLSData();
    if (current != tls) {
        const ClipDataTLSPtr again = _imp->tlsData->getTLSData();
        OfxEffectInstancePtr effect = _imp->nodeInstance.lock();
        NodePtr node = effect ? effect->getNode() : NodePtr();
        const char* secondLookup = (again == tls) ? "a second lookup finds it: the first lookup failed, nothing was removed" :
                                   (again == current) ? "a second lookup finds the same" : "a second lookup finds yet another one";
        std::cerr << "OfxClipInstance::invalidateClipTLS(): the clip thread storage of " << getName() << " of "
                  << ( node ? node->getScriptName_mt_safe() : std::string("?") ) << " on " << currentThreadDescription()
                  << " is not the one that the action started with (set by native thread " << tls->setByNativeThread
                  << "): the thread now has " << ( current ? "another one" : "none" ) << " (" << clipTLSDepth
                  << " others still set on this thread); " << secondLookup << std::endl;
        // where the action is (the tests' NATRON_BACKTRACE_COMMAND)
        DebuggerBacktrace::print("OfxClipInstance::invalidateClipTLS(): not the clip thread storage that the action started with");
    }
    // pop what setClipTLS() pushed, from the storage it pushed it on
    assert( !tls->view.empty() );
    if ( !tls->view.empty() ) {
        tls->view.pop_back();
    }
    assert( !tls->mipmapLevel.empty() );
    if ( !tls->mipmapLevel.empty() ) {
        tls->mipmapLevel.pop_back();
    }
    assert( !tls->renderData.empty() );
    if ( !tls->renderData.empty() ) {
        tls->renderData.pop_back();
    }
}

const std::string &
OfxClipInstance::findSupportedComp(const std::string &s) const
{
    static const std::string none(kOfxImageComponentNone);
    static const std::string rgba(kOfxImageComponentRGBA);
    static const std::string rgb(kOfxImageComponentRGB);
    static const std::string alpha(kOfxImageComponentAlpha);
    static const std::string motion(kFnOfxImageComponentMotionVectors);
    static const std::string disparity(kFnOfxImageComponentStereoDisparity);
    static const std::string xy(kNatronOfxImageComponentXY);

    /// is it there
    if ( isSupportedComponent(s) ) {
        return s;
    }

    if (s == xy) {
        if ( isSupportedComponent(motion) ) {
            return motion;
        } else if ( isSupportedComponent(disparity) ) {
            return disparity;
        } else if ( isSupportedComponent(rgb) ) {
            return rgb;
        } else if ( isSupportedComponent(rgba) ) {
            return rgba;
        } else if ( isSupportedComponent(alpha) ) {
            return alpha;
        }
    } else if (s == rgba) {
        if ( isSupportedComponent(rgb) ) {
            return rgb;
        }
        if ( isSupportedComponent(alpha) ) {
            return alpha;
        }
    } else if (s == alpha) {
        if ( isSupportedComponent(rgba) ) {
            return rgba;
        }
        if ( isSupportedComponent(rgb) ) {
            return rgb;
        }
    } else if (s == rgb) {
        if ( isSupportedComponent(rgba) ) {
            return rgba;
        }
        if ( isSupportedComponent(alpha) ) {
            return alpha;
        }
    } else if (s == motion) {
        if ( isSupportedComponent(xy) ) {
            return xy;
        } else if ( isSupportedComponent(disparity) ) {
            return disparity;
        } else if ( isSupportedComponent(rgb) ) {
            return rgb;
        } else if ( isSupportedComponent(rgba) ) {
            return rgba;
        } else if ( isSupportedComponent(alpha) ) {
            return alpha;
        }
    } else if (s == disparity) {
        if ( isSupportedComponent(xy) ) {
            return xy;
        } else if ( isSupportedComponent(disparity) ) {
            return disparity;
        } else if ( isSupportedComponent(rgb) ) {
            return rgb;
        } else if ( isSupportedComponent(rgba) ) {
            return rgba;
        } else if ( isSupportedComponent(alpha) ) {
            return alpha;
        }
    }

    /// weird, must be some custom bit , if only one, choose that, otherwise no idea
    /// how to map, you need to derive to do so.
    const std::vector<std::string> &supportedComps = getSupportedComponents();
    if (supportedComps.size() == 1) {
        return supportedComps[0];
    }

    return none;
} // OfxClipInstance::findSupportedComp

NATRON_NAMESPACE_EXIT

