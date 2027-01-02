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

#include "ParallelRenderArgs.h"

#include <atomic>
#include <cassert>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

#include <QtCore/QDebug>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Settings.h"
#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Project.h"
#include "Engine/GPUContextPool.h"
#include "Engine/GPUOnlyInChain.h"
#include "Engine/GraphDepthGuard.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoDrawableItem.h"
#include "Engine/ViewIdx.h"

NATRON_NAMESPACE_ENTER

std::optional<GPUChainBreak>
EffectInstance::whyInputInRAM(int inputNb,
                              const std::list<ImagePlaneDesc>& planes,
                              ImageBitDepthEnum depth,
                              bool atOtherTime,
                              const std::optional<GPUChainBreak>& hostStep) const
{
    if (hostStep) {
        // the original image, and the mask
        const int preferredInput = getNode()->getPreferredInput();
        if ( ( (inputNb == preferredInput) && !isInputMask(inputNb) ) ||
             ( (*hostStep == GPUChainBreak::HostMask) && (inputNb == getNInputs() - 1) ) ) {
            return hostStep;
        }
    }
    if (atOtherTime) {
        return GPUChainBreak::OtherTime;
    }
    if (planes.size() != 1) {
        return GPUChainBreak::Planes;
    }
    // getImage() converts the image to the components and the depth of the clip
    ImagePlaneDesc clipComponents, clipPairedComponents;
    getMetadataComponents(inputNb, &clipComponents, &clipPairedComponents);
    if ( planes.front().getNumComponents() != clipComponents.getNumComponents() ) {
        return GPUChainBreak::Components;
    }
    if ( depth != getBitDepth(inputNb) ) {
        return GPUChainBreak::Depth;
    }

    return std::nullopt;
}

EffectInstance::RenderRoIRetCode
EffectInstance::treeRecurseFunctor(bool isRenderFunctor,
                                   const NodePtr& node,
                                   const FramesNeededMap& framesNeeded,
                                   const RoIMap& inputRois,
                                   const InputMatrixMapPtr& reroutesMap,
                                   bool useTransforms, // roi functor specific
                                   const std::optional<GPUTarget>& gpuTarget, // render functor specific
                                   unsigned int originalMipmapLevel, // roi functor specific
                                   double time,
                                   ViewIdx view,
                                   const NodePtr& treeRoot,
                                   FrameRequestMap* requests,  // roi functor specific
                                   FrameViewRequest* fvRequest, // roi functor specific
                                   EffectInstance::InputImagesMap* inputImages, // render functor specific
                                   const EffectInstance::ComponentsNeededMap* neededComps, // render functor specific
                                   bool useScaleOneInputs, // render functor specific
                                   bool byPassCache) // render functor specific
{
    ///For all frames/views needed, call recursively on inputs with the appropriate RoI

    EffectInstancePtr effect = node->getEffectInstance();
    if (!effect) {
        // destroyed since the caller read it (Node::destroyNode() on the main thread, during the render): its render
        // is aborted
        return eRenderRoIRetCodeAborted;
    }
    bool isRoto = node->isRotoPaintingNode();

    //Same as FramesNeededMap but we also get a pointer to EffectInstance* as key
    typedef std::map<EffectInstancePtr, std::pair</*inputNb*/ int, FrameRangesMap> > PreRenderFrames;

    PreRenderFrames framesToRender;
    std::set<EffectInstancePtr> imageInputs; // the inputs that aren't only masks (roi functor specific)
    std::set<EffectInstancePtr> severalInputs; // those connected to several inputs (roi functor specific)
    //Add frames needed to the frames to render
    for (FramesNeededMap::const_iterator it = framesNeeded.begin(); it != framesNeeded.end(); ++it) {
        int inputNb = it->first;
        bool inputIsMask = effect->isInputMask(inputNb);
        ImagePlaneDesc maskComps;
        int channelForAlphaInput;
        // if (inputIsMask) {
        if ( !effect->isMaskEnabled(inputNb) ) {
            continue;
        }

        std::list<ImagePlaneDesc> availableLayers;
        effect->getAvailableLayers(time, view, inputNb, &availableLayers);

        channelForAlphaInput = effect->getMaskChannel(inputNb, availableLayers, &maskComps);
        // } else {
        //}

        //No mask
        if ( inputIsMask && ( (channelForAlphaInput == -1) || (maskComps.getNumComponents() == 0) ) ) {
            continue;
        }

        //Redirect for transforms if needed
        EffectInstancePtr inputEffect;
        if (reroutesMap) {
            InputMatrixMap::const_iterator foundReroute = reroutesMap->find(inputNb);
            if ( foundReroute != reroutesMap->end() ) {
                inputEffect = foundReroute->second.newInputEffect->getInput(foundReroute->second.newInputNbToFetchFrom);
            }
        }

        if (!inputEffect) {
            inputEffect = effect->getInput(inputNb);
        }

        //Never pre-render the mask if we are rendering a node of the rotopaint tree
        if ( node->getAttachedRotoItem() && inputEffect && inputEffect->isRotoPaintNode() ) {
            continue;
        }

        if (inputEffect) {
            if ( !isRenderFunctor && framesToRender.count(inputEffect) ) {
                severalInputs.insert(inputEffect);
            }
            framesToRender[inputEffect] = std::make_pair(inputNb, it->second);
            if (!isRenderFunctor && !inputIsMask) {
                imageInputs.insert(inputEffect);
            }
        }
    }

    if (isRoto && !isRenderFunctor) {
        //Also add internal rotopaint tree RoIs
        NodePtr btmMerge = node->getRotoContext()->getRotoPaintBottomMergeNode();
        // (no effect: destroyed during the render, see Node::destroyNode())
        EffectInstancePtr btmMergeEffect = btmMerge ? btmMerge->getEffectInstance() : EffectInstancePtr();
        if (btmMergeEffect) {
            FrameRangesMap frames;
            std::vector<OfxRangeD> vec;
            OfxRangeD r;
            r.min = r.max = time;
            vec.push_back(r);
            frames[view] = vec;
            framesToRender[btmMergeEffect] = std::make_pair(-1, frames);
            imageInputs.insert(btmMergeEffect);
        }
    }

    for (PreRenderFrames::const_iterator it = framesToRender.begin(); it != framesToRender.end(); ++it) {
        const EffectInstancePtr& inputEffect = it->first;
        NodePtr inputNode = inputEffect->getNode();
        if (!inputNode) {
            // the input node was destroyed during the render (Node::destroyNode() on the main thread), and its render
            // is aborted: nothing to request from it
            continue;
        }

        int inputNb = it->second.first;
        if ( (inputNb == -1) && isRenderFunctor ) {
            /*
               We use inputNb=-1 for the RotoPaint node to recurse the RoI computations on the internal rotopaint tree.
               Note that when we are in the render functor, we do not pre-render the rotopaint tree, instead we wait for
               the getImage() call on the bottom Merge node from the RotoPaint::render function
             */
            continue;
        }

        ImageList* inputImagesList = 0;
        if (isRenderFunctor) {
            EffectInstance::InputImagesMap::iterator foundInputImages = inputImages->find(inputNb);
            if ( foundInputImages == inputImages->end() ) {
                std::pair<InputImagesMap::iterator, bool> ret = inputImages->insert( std::make_pair( inputNb, ImageList() ) );
                inputImagesList = &ret.first->second;
                assert(ret.second);
            }
        }

        ///What region are we interested in for this input effect ? (This is in Canonical coords)
        RectD roi;
        bool roiIsInRequestPass = false;
        ParallelRenderArgsPtr frameArgs;
        if (isRenderFunctor) {
            frameArgs = inputEffect->getParallelRenderArgsTLS();
            if (frameArgs && frameArgs->request) {
                roiIsInRequestPass = true;
            }
        }

        if (!roiIsInRequestPass) {
            RoIMap::const_iterator foundInputRoI = inputRois.find(inputEffect);
            if ( foundInputRoI == inputRois.end() ) {
                continue;
            }
            // It's OK to have an infinite RoI, since we intersect with the source RoD in the end,
            // and it actually happens quite often when composing Transforms,
            // see getInputsRoIsFunctor(),
            // which calls transformInputRois(),
            // which calls Transform::transformRegionFromRoD(),
            // which calls Transform::transformRegionFromPoints(),
            // which sets the input RoI to infinite.
            /*
            if ( foundInputRoI->second.isInfinite() ) {
                effect->setPersistentMessage( eMessageTypeError, tr("%1 asked for an infinite region of interest upstream.").arg( QString::fromUtf8( node->getScriptName_mt_safe().c_str() ) ).toStdString() );

                return EffectInstance::eRenderRoIRetCodeFailed;
            }
            */

            if ( foundInputRoI->second.isNull() ) {
                continue;
            }
            roi = foundInputRoI->second;
        }

        ///There cannot be frames needed without components needed.
        const std::list<ImagePlaneDesc>* compsNeeded = 0;

        if (neededComps) {
            EffectInstance::ComponentsNeededMap::const_iterator foundCompsNeeded = neededComps->find(inputNb);
            if ( foundCompsNeeded == neededComps->end() ) {
                continue;
            } else {
                compsNeeded = &foundCompsNeeded->second;
            }
        }


        const double inputPar = inputEffect->getAspectRatio(-1);


        {
            ///Notify the node that we're going to render something with the input
            EffectInstance::NotifyInputNRenderingStarted_RAIIPtr inputNIsRendering_RAII;
            if (isRenderFunctor) {
                assert(it->second.first != -1); //< see getInputNumber
                inputNIsRendering_RAII.reset( new EffectInstance::NotifyInputNRenderingStarted_RAII(node.get(), inputNb) );
            }

            ///For all views requested in input
            for (FrameRangesMap::const_iterator viewIt = it->second.second.begin(); viewIt != it->second.second.end(); ++viewIt) {
                ///For all frames in this view
                for (U32 range = 0; range < viewIt->second.size(); ++range) {
                    int nbFramesPreFetched = 0;

                    // if the range bounds are not ints, the fetched images will probably anywhere within this range - no need to pre-render
                    if ( (viewIt->second[range].min == (int)viewIt->second[range].min) &&
                         ( viewIt->second[range].max == (int)viewIt->second[range].max) ) {
                        for (double f = viewIt->second[range].min;
                             f <= viewIt->second[range].max  && nbFramesPreFetched < NATRON_MAX_FRAMES_NEEDED_PRE_FETCHING;
                             f += 1.) {
                            if (!isRenderFunctor) {
                                fvRequest->addInput( FrameViewInput{inputNode, f, viewIt->first, imageInputs.count(inputEffect) != 0, severalInputs.count(inputEffect) != 0} );
                                StatusEnum stat = EffectInstance::getInputsRoIsFunctor(useTransforms,
                                                                                       f,
                                                                                       viewIt->first,
                                                                                       originalMipmapLevel,
                                                                                       inputNode,
                                                                                       node,
                                                                                       treeRoot,
                                                                                       roi,
                                                                                       *requests);

                                if (stat == eStatusFailed) {
                                    return EffectInstance::eRenderRoIRetCodeFailed;
                                }

                                ///Do not count frames pre-fetched in RoI functor mode, it is harmless and may
                                ///limit calculations that will be done later on anyway.
                            } else {
                                ///Render the input image with the bit depth of its preference
                                ImageBitDepthEnum inputPrefDepth = inputEffect->getBitDepth(-1);

                                if ( !compsNeeded || compsNeeded->empty() ) {
                                    continue;
                                }

                                if (roiIsInRequestPass) {
                                    frameArgs->request->getFrameViewCanonicalRoI(f, viewIt->first, &roi);
                                }

                                const unsigned int upstreamMipmapLevel = useScaleOneInputs ? 0 : originalMipmapLevel;
                                const RenderScale upstreamScale = useScaleOneInputs ? RenderScale::identity : RenderScale::fromMipmapLevel(originalMipmapLevel);
                                const RectI inputRoIPixelCoords = roi.toPixelEnclosing(upstreamMipmapLevel, inputPar);

                                // how this render takes the image (GPUChain.h)
                                std::optional<GPUTarget> inputTarget = gpuTarget;
                                if (inputTarget && !inputTarget->broken) {
                                    inputTarget->broken = effect->whyInputInRAM(inputNb, *compsNeeded, inputPrefDepth, f != time, inputTarget->hostStep);
                                }

                                std::map<ImagePlaneDesc, ImagePtr> inputImgs;
                                {
                                    std::unique_ptr<EffectInstance::RenderRoIArgs> renderArgs;
                                    renderArgs.reset( new EffectInstance::RenderRoIArgs( f, //< time
                                                                                         upstreamScale, //< scale
                                                                                         upstreamMipmapLevel, //< mipmapLevel (redundant with the scale)
                                                                                         viewIt->first, //< view
                                                                                         byPassCache,
                                                                                         inputRoIPixelCoords, //< roi in pixel coordinates
                                                                                         RectD(), // < did we precompute any RoD to speed-up the call ?
                                                                                         *compsNeeded, //< requested comps
                                                                                         inputPrefDepth,
                                                                                         false,
                                                                                         effect.get(),
                                                                                         time /*callerRenderTime*/) );
                                    renderArgs->gpuTarget = inputTarget;

                                    EffectInstance::RenderRoIRetCode ret;
                                    ret = inputEffect->renderRoI(*renderArgs, &inputImgs); //< requested bitdepth
                                    if (ret != EffectInstance::eRenderRoIRetCodeOk) {
                                        return ret;
                                    }
                                }
                                for (std::map<ImagePlaneDesc, ImagePtr>::iterator it3 = inputImgs.begin(); it3 != inputImgs.end(); ++it3) {
                                    if (inputImagesList && it3->second) {
                                        inputImagesList->push_back(it3->second);
                                    }
                                }

                                if ( effect->aborted() ) {
                                    return EffectInstance::eRenderRoIRetCodeAborted;
                                }

                                if ( !inputImgs.empty() ) {
                                    ++nbFramesPreFetched;
                                }
                            } // if (!isRenderFunctor) {
                        } // for all frames
                    }
                } // for all ranges
            } // for all views
        } // EffectInstance::NotifyInputNRenderingStarted_RAII
    } // for all inputs
    return EffectInstance::eRenderRoIRetCodeOk;
} // EffectInstance::treeRecurseFunctor

StatusEnum
EffectInstance::getInputsRoIsFunctor(bool useTransforms,
                                     double time,
                                     ViewIdx view,
                                     unsigned originalMipmapLevel,
                                     const NodePtr& node,
                                     const NodePtr& /*callerNode*/,
                                     const NodePtr& treeRoot,
                                     const RectD& canonicalRenderWindow,
                                     FrameRequestMap& requests)
{
    NodeFrameRequestPtr nodeRequest;
    EffectInstancePtr effect = node->getEffectInstance();

    if (!effect) {
        // destroyed during the render (Node::destroyNode() on the main thread): nothing to request from it, and its
        // render is aborted, as in treeRecurseFunctor()
        return eStatusOK;
    }

    // This recurses upstream (through treeRecurseFunctor), once per node: stop before the stack
    // overflows (#1440)
    GraphDepthGuard depthGuard( eGraphTraversalRequest, effect.get() );
    if ( depthGuard.isTooDeep() ) {
        return eStatusFailed;
    }

    if (effect->supportsRenderScaleMaybe() == EffectInstance::eSupportsMaybe) {
        /*
           If this flag was not set already that means it probably failed all calls to getRegionOfDefinition.
           We safely fail here
         */
        return eStatusFailed;
    }
    assert(effect->supportsRenderScaleMaybe() == EffectInstance::eSupportsNo ||
           effect->supportsRenderScaleMaybe() == EffectInstance::eSupportsYes);
    bool supportsRs = effect->supportsRenderScale();
    unsigned int mappedLevel = supportsRs ? originalMipmapLevel : 0;
    FrameRequestMap::iterator foundNode = requests.find(node);
    if ( foundNode != requests.end() ) {
        nodeRequest = foundNode->second;
    } else {
        ///Setup global data for the node for the whole frame render

        NodeFrameRequestPtr tmp = std::make_shared<NodeFrameRequest>();
        tmp->mappedScale = RenderScale::fromMipmapLevel(mappedLevel);
        tmp->nodeHash = effect->getRenderHash();

        std::pair<FrameRequestMap::iterator, bool> ret = requests.insert( std::make_pair(node, tmp) );
        assert(ret.second);
        nodeRequest = ret.first->second;
    }
    assert(nodeRequest);

    ///Okay now we concentrate on this particular frame/view pair

    FrameViewPair frameView;
    frameView.time = time;
    frameView.view = view;

    FrameViewRequest* fvRequest = 0;
    NodeFrameViewRequestData::iterator foundFrameView = nodeRequest->frames.find(frameView);
    double par = effect->getAspectRatio(-1);
    ViewInvarianceLevel viewInvariance = effect->isViewInvariant();


    if ( foundFrameView != nodeRequest->frames.end() ) {
        fvRequest = &foundFrameView->second;
    } else {
        ///Set up global data specific for this frame view, this is the first time it has been requested so far


        fvRequest = &nodeRequest->frames[frameView];


        ///Check identity
        fvRequest->globalData.identityInputNb = -1;
        fvRequest->globalData.inputIdentityTime = 0.;
        fvRequest->globalData.identityView = view;


        const RectI identityRegionPixel = canonicalRenderWindow.toPixelEnclosing(mappedLevel, par);

        if ( (view != 0) && (viewInvariance == eViewInvarianceAllViewsInvariant) ) {
            fvRequest->globalData.isIdentity = true;
            fvRequest->globalData.identityInputNb = -2;
            fvRequest->globalData.inputIdentityTime = time;
        } else {
            try {
                fvRequest->globalData.isIdentity = effect->isIdentity_public(true, nodeRequest->nodeHash, time, nodeRequest->mappedScale, identityRegionPixel, view, &fvRequest->globalData.inputIdentityTime, &fvRequest->globalData.identityView, &fvRequest->globalData.identityInputNb);
            } catch (...) {
                return eStatusFailed;
            }
        }

        /*
           Do NOT call getRegionOfDefinition on the identity time, if the plug-in returns an identity time different from
           this time, we expect that it handles getRegionOfDefinition itself correctly.
         */
        double rodTime = time; //fvRequest->globalData.isIdentity ? fvRequest->globalData.inputIdentityTime : time;
        ViewIdx rodView = view; //fvRequest->globalData.isIdentity ? fvRequest->globalData.identityView : view;

        ///Get the RoD
        StatusEnum stat = effect->getRegionOfDefinition_public(nodeRequest->nodeHash, rodTime, nodeRequest->mappedScale, rodView, &fvRequest->globalData.rod, &fvRequest->globalData.isProjectFormat);
        // An error (e.g. a Read node whose file is missing): the render fails, instead of rendering the nodes
        // downstream with a black input (#1602). An empty RoD is not a failure.
        if (stat == eStatusFailed) {
            return stat;
        }


        ///Concatenate transforms if needed
        if (useTransforms) {
            fvRequest->globalData.transforms = std::make_shared<InputMatrixMap>();
//#pragma message WARN("TODO: can set draftRender properly here?")
            effect->tryConcatenateTransforms( time, /*draftRender=*/false, view, nodeRequest->mappedScale, fvRequest->globalData.transforms.get() );
        }

        fvRequest->globalData.ownTransformRepeatedEdgesInput = effect->getOwnTransformRepeatedEdgesInput(time, nodeRequest->mappedScale, view);

        ///Get the frame/views needed for this frame/view
        fvRequest->globalData.frameViewsNeeded = effect->getFramesNeeded_public(nodeRequest->nodeHash, time, view, mappedLevel);
    } // if (foundFrameView != nodeRequest->frames.end()) {

    assert(fvRequest);


    bool finalRoIEmpty = fvRequest->finalData.finalRoi.isNull();
    if (!finalRoIEmpty && fvRequest->finalData.finalRoi.contains(canonicalRenderWindow)) {
        // Do not recurse if the roi did not add anything new to render
        return eStatusOK;
    }
    if (finalRoIEmpty) {
        fvRequest->finalData.finalRoi = canonicalRenderWindow;
    } else {
        fvRequest->finalData.finalRoi.merge(canonicalRenderWindow);
    }

    if (fvRequest->globalData.identityInputNb == -2) {
        assert(fvRequest->globalData.inputIdentityTime != time || viewInvariance == eViewInvarianceAllViewsInvariant);
        // be safe in release mode otherwise we hit an infinite recursion
        if ( (fvRequest->globalData.inputIdentityTime != time) || (viewInvariance == eViewInvarianceAllViewsInvariant) ) {
            //fvRequest->requests.push_back( std::make_pair( canonicalRenderWindow, FrameViewPerRequestData() ) );

            ViewIdx inputView = (view != 0 && viewInvariance == eViewInvarianceAllViewsInvariant) ? ViewIdx(0) : view;
            fvRequest->addInput( FrameViewInput{node, fvRequest->globalData.inputIdentityTime, inputView, true, false} );
            StatusEnum stat = getInputsRoIsFunctor(useTransforms,
                                                   fvRequest->globalData.inputIdentityTime,
                                                   inputView,
                                                   originalMipmapLevel,
                                                   node,
                                                   node,
                                                   treeRoot,
                                                   canonicalRenderWindow,
                                                   requests);

            return stat;
        }

        //Should fail on the assert above
        return eStatusFailed;
    } else if (fvRequest->globalData.identityInputNb != -1) {
        EffectInstancePtr inputEffectIdentity = effect->getInput(fvRequest->globalData.identityInputNb);
        if (inputEffectIdentity) {
            //fvRequest->requests.push_back( std::make_pair( canonicalRenderWindow, FrameViewPerRequestData() ) );

            NodePtr inputIdentityNode = inputEffectIdentity->getNode();
            fvRequest->addInput( FrameViewInput{inputIdentityNode, fvRequest->globalData.inputIdentityTime, fvRequest->globalData.identityView, true, false} );
            StatusEnum stat = getInputsRoIsFunctor(useTransforms,
                                                   fvRequest->globalData.inputIdentityTime,
                                                   fvRequest->globalData.identityView,
                                                   originalMipmapLevel,
                                                   inputIdentityNode,
                                                   node,
                                                   treeRoot,
                                                   canonicalRenderWindow,
                                                   requests);

            return stat;
        }

        //Identity but no input, if it's optional ignore, otherwise fail
        /*if (callerNode && callerNode != node) {

            int inputIndex = callerNode->getInputIndex(node.get());
            if (callerNode->getEffectInstance()->isInputOptional(inputIndex)
         || callerNode->getEffectInstance()->isInputMask(inputIndex)) {


                return eStatusOK;
            }
           }
           return eStatusFailed;*/

        // EDIT: always accept if identity has no input, it will produce a black image in the worst case scenario.
        return eStatusOK;
    }

    ///Compute the regions of interest in input for this RoI
    FrameViewPerRequestData fvPerRequestData;
    effect->getRegionsOfInterest_public(time, nodeRequest->mappedScale, fvRequest->globalData.rod, canonicalRenderWindow, view, &fvPerRequestData.inputsRoi);

    // The effect's own transform repeats the edges of an input that isn't folded (a folded one is clamped by
    // transformInputRois() below): the host clamps its RoI to the input's edge where it misses it (#2564)
    effect->clampOwnTransformInputRoI(fvRequest->globalData.ownTransformRepeatedEdgesInput,
                                      useTransforms ? fvRequest->globalData.transforms : InputMatrixMapPtr(),
                                      time, nodeRequest->mappedScale, view, &fvPerRequestData.inputsRoi);


    ///Transform Rois and get the reroutes map
    if (useTransforms) {
        if (fvRequest->globalData.transforms) {
            fvRequest->globalData.reroutesMap.reset( new std::map<int, EffectInstancePtr>() );
            transformInputRois( effect.get(), fvRequest->globalData.transforms, par, nodeRequest->mappedScale, time, view, &fvPerRequestData.inputsRoi, fvRequest->globalData.reroutesMap.get() );
        }
    }

    /*qDebug() << node->getFullyQualifiedName().c_str() << "RoI request: x1="<<canonicalRenderWindow.x1<<"y1="<<canonicalRenderWindow.y1<<"x2="<<canonicalRenderWindow.x2<<"y2="<<canonicalRenderWindow.y2;
       qDebug() << "Input RoIs:";
       for (RoIMap::iterator it = fvPerRequestData.inputsRoi.begin(); it!=fvPerRequestData.inputsRoi.end(); ++it) {
        qDebug() << it->first->getNode()->getFullyQualifiedName().c_str()<<"x1="<<it->second.x1<<"y1="<<it->second.y1<<"x2="<<it->second.x2<<"y2"<<it->second.y2;
       }*/



    // Append the request
    //fvRequest->requests.push_back( std::make_pair(canonicalRenderWindow, fvPerRequestData) );

    EffectInstance::RenderRoIRetCode ret = treeRecurseFunctor(false,
                                                              node,
                                                              fvRequest->globalData.frameViewsNeeded,
                                                              fvPerRequestData.inputsRoi,
                                                              fvRequest->globalData.transforms,
                                                              useTransforms,
                                                              std::nullopt /*gpuTarget*/,
                                                              originalMipmapLevel,
                                                              time,
                                                              view,
                                                              treeRoot,
                                                              &requests,
                                                              fvRequest,
                                                              0,
                                                              0,
                                                              false,
                                                              false);
    if (ret == EffectInstance::eRenderRoIRetCodeFailed) {
        return eStatusFailed;
    }

    return eStatusOK;
} // EffectInstance::getInputsRoIsFunctor

StatusEnum
EffectInstance::computeRequestPass(double time,
                                   ViewIdx view,
                                   unsigned int mipmapLevel,
                                   const RectD& renderWindow,
                                   const NodePtr& treeRoot,
                                   FrameRequestMap& request)
{
    bool doTransforms = appPTR->getCurrentSettings()->isTransformConcatenationEnabled();
    StatusEnum stat = getInputsRoIsFunctor(doTransforms,
                                           time,
                                           view,
                                           mipmapLevel,
                                           treeRoot,
                                           treeRoot,
                                           treeRoot,
                                           renderWindow,
                                           request);

    if (stat == eStatusFailed) {
        return stat;
    }

    //For all frame/view pair and for each node, compute the final roi as being the bounding box of all successive requests
    /*for (FrameRequestMap::iterator it = request.begin(); it != request.end(); ++it) {
        for (NodeFrameViewRequestData::iterator it2 = it->second->frames.begin(); it2 != it->second->frames.end(); ++it2) {
            const std::list<std::pair<RectD, FrameViewPerRequestData> >& rois = it2->second.requests;
            bool finalRoISet = false;
            for (std::list<std::pair<RectD, FrameViewPerRequestData> >::const_iterator it3 = rois.begin(); it3 != rois.end(); ++it3) {
                if (finalRoISet) {
                    if ( !it3->first.isNull() ) {
                        it2->second.finalData.finalRoi.merge(it3->first);
                    }
                } else {
                    finalRoISet = true;
                    if ( !it3->first.isNull() ) {
                        it2->second.finalData.finalRoi = it3->first;
                    }
                }
            }
        }
    }*/

    return eStatusOK;
}

void
FrameViewRequest::addInput(const FrameViewInput& input)
{
    // (a region asked again, by another reader or larger, asks for the same images)
    for (FrameViewInput& i : inputs) {
        if ( (i.node == input.node) && (i.time == input.time) && (i.view == input.view) ) {
            i.isImage = i.isImage || input.isImage;
            i.severalInputs = i.severalInputs || input.severalInputs;

            return;
        }
    }
    inputs.push_back(input);
}

const FrameViewRequest*
NodeFrameRequest::getFrameViewRequest(double time,
                                      ViewIdx view) const
{
    for (NodeFrameViewRequestData::const_iterator it = frames.begin(); it != frames.end(); ++it) {
        if (it->first.time == time) {
            if ( (it->first.view == -1) || (it->first.view == view) ) {
                return &it->second;
            }
        }
    }

    return 0;
}

bool
NodeFrameRequest::getFrameViewCanonicalRoI(double time,
                                           ViewIdx view,
                                           RectD* roi) const
{
    const FrameViewRequest* fv = getFrameViewRequest(time, view);

    if (!fv) {
        return false;
    }
    *roi = fv->finalData.finalRoi;

    return true;
}

struct FindDependenciesNode
{
    bool recursed;
    int visitCounter;

    FindDependenciesNode()
        : recursed(false), visitCounter(0) {}
};


typedef std::map<NodePtr,FindDependenciesNode> FindDependenciesMap;


/**
 * @brief Adds node, reached through the inputs for the first time, to finalNodes, marked as recursed, and all its
 * dependencies through expressions (which also may be recursive). getAllUpstreamNodesWithDependencies() then visits its
 * inputs.
 *
 * The nodes that only the expressions depend on get render args, so that during the render their parameters are read at
 * the time and view of the render, but they are not marked as recursed: their inputs are not visited (an expression reads
 * parameters, not images), unless they are also upstream of the tree root, in which case they are recursed when reached
 * through the inputs.
 **/
static void
addUpstreamNodeWithDependencies(const NodePtr& node,
                                FindDependenciesMap& finalNodes)
{
    {
        //Add this node to the set, or mark it as recursed if it was only added as an expression dependency
        FindDependenciesNode& n = finalNodes[node];
        n.recursed = true;
        n.visitCounter = 1;
    }

    // Also add all expression dependencies but mark them as we did not recursed on them yet.
    // This is done even if the node was already added as an expression dependency: getAllExpressionDependenciesRecursive()
    // only followed the parameters that the expressions read, not all the parameters of the node.
    {
        std::set<NodePtr> expressionsDeps;
        EffectInstancePtr effect = node->getEffectInstance();
        if (!effect) {
            // destroyed since the tree was read (Node::destroyNode() on the main thread): no parameters to follow
            return;
        }
        effect->getAllExpressionDependenciesRecursive(expressionsDeps);

        const AppInstancePtr app = node->getApp();
        for (std::set<NodePtr>::iterator it = expressionsDeps.begin(); it != expressionsDeps.end(); ++it) {
            const NodePtr& dep = *it;
            // Skip the nodes that are not in the graph (being created, deleted or destroyed), and those of another
            // project than the node whose expression reads them (e.g. app2.Blur1 read from app1): that project has its
            // own timeline and renders. The nodes of a Precomp's project are kept when the expressions of that project
            // read them, since they are compared with the app of the node whose expressions are read.
            if ( !dep || !dep->isNodeCreated() || !dep->isActivated() || !dep->getEffectInstance() || (dep->getApp() != app) ) {
                continue;
            }
            FindDependenciesNode n;
            n.recursed = false;
            n.visitCounter = 0;
            // Does nothing if the node is already in the map (e.g. this node itself, or a node upstream of it).
            finalNodes.insert( std::make_pair(dep, n) );
        }
    }
} // addUpstreamNodeWithDependencies

/**
 * @brief Builds a list with all nodes upstream of treeRoot (including it) and all their dependencies through expressions
 * (see addUpstreamNodeWithDependencies()). The visits count of a node is the number of connections through which it is
 * reached, plus one for treeRoot.
 *
 * Not a recursion, which overflowed the stack on deep graphs before GraphDepthGuard is reached (#1611). toVisit holds
 * one entry per connection still to follow, the inputs in reverse order, so that the nodes are visited in the order of
 * the former recursion.
 **/
static void
getAllUpstreamNodesWithDependencies(const NodePtr& treeRoot,
                                    FindDependenciesMap& finalNodes)
{
    std::vector<NodePtr> toVisit(1, treeRoot);

    while ( !toVisit.empty() ) {
        const NodePtr node = std::move( toVisit.back() );
        toVisit.pop_back();
        if ( !node || !node->isNodeCreated() ) {
            continue;
        }

        FindDependenciesMap::iterator found = finalNodes.find(node);
        if ( (found != finalNodes.end()) && found->second.recursed ) {
            // its inputs are already visited
            ++found->second.visitCounter;
            continue;
        }
        addUpstreamNodeWithDependencies(node, finalNodes);

        for (int i = node->getNInputs() - 1; i >= 0; --i) {
            NodePtr inputNode = node->getInput(i);
            if (inputNode) {
                toVisit.push_back( std::move(inputNode) );
            }
        }
    }
} // getAllUpstreamNodesWithDependencies


thread_local ParallelRenderArgsSetter* ParallelRenderArgsSetter::tPendingTree = nullptr;

/**
 * @brief Whether a plug-in that can't render on the CPU is upstream of node: one that needs OpenGL, or that sets
 * kOfxImageEffectPropCPURenderSupported to "false" whatever the GPU APIs it supports (EffectInstance::canRenderOnCPU()).
 * Only the frame's thread may render it with a GPU, so node renders its tiles and its thread functions on the frame's
 * thread (OpenGLParallelWork, #1927). A node needs it if one of its inputs can't render on the CPU or has such a
 * node upstream. visited holds the result of each node already visited, so that each node is visited once, depth
 * first, without a recursion, which would overflow the stack of the render thread on a deep tree before any
 * GraphDepthGuard is reached; a node whose visit is not done yet counts as false (a graph is acyclic: only against a
 * broken one). The internal nodes of a RotoPaint node and the children of a multi-instance node are visited the same
 * way, through their inputs (#2130).
 **/
static bool
isGPUNeededUpstreamOf(const NodePtr& node,
                         std::map<const Node*, bool>* visited)
{
    {
        std::pair<std::map<const Node*, bool>::iterator, bool> root = visited->insert( std::make_pair(node.get(), false) );
        if (!root.second) {
            return root.first->second;
        }
    }
    struct Frame
    {
        NodePtr node;
        int nextInput;
    };
    std::vector<Frame> stack( 1, Frame{node, 0} );
    while ( !stack.empty() ) {
        Frame& frame = stack.back();
        bool& needs = (*visited)[frame.node.get()]; // (std::map: stays valid)
        if ( needs || ( frame.nextInput >= frame.node->getNInputs() ) ) {
            // done: the node downstream needs the GPU if this one does
            stack.pop_back();
            if ( needs && !stack.empty() ) {
                (*visited)[stack.back().node.get()] = true;
            }
            continue;
        }
        NodePtr input = frame.node->getInput(frame.nextInput++);
        if (!input) {
            continue;
        }
        const EffectInstancePtr inputEffect = input->getEffectInstance();
        if ( (input->getCurrentOpenGLRenderSupport() == ePluginOpenGLRenderSupportNeeded) ||
             ( inputEffect && !inputEffect->canRenderOnCPU() ) ) {
            needs = true;
            continue;
        }
        std::pair<std::map<const Node*, bool>::iterator, bool> inserted = visited->insert( std::make_pair(input.get(), false) );
        if (inserted.second) {
            stack.push_back( Frame{std::move(input), 0} ); // frame and needs are no longer used
        } else {
            needs = inserted.first->second;
        }
    }

    return (*visited)[node.get()];
}

namespace {
std::atomic<unsigned long long> gNodesSetUpCount(0);
}

ParallelRenderArgsSetter::ParallelRenderArgsSetter(double time,
                                                   ViewIdx view,
                                                   bool isRenderUserInteraction,
                                                   bool isSequential,
                                                   const AbortableRenderInfoPtr& abortInfo,
                                                   const NodePtr& treeRoot,
                                                   int textureIndex,
                                                   const TimeLine* timeline,
                                                   const NodePtr& activeRotoPaintNode,
                                                   bool isAnalysis,
                                                   bool draftMode,
                                                   const RenderStatsPtr& stats,
                                                   const FrameOrderRenderPtr& frameOrderRender,
                                                   bool isFrameRender,
                                                   TreeSetupEnum treeSetup)
    : _openGLLease()
    , nodes()
    , _time(time)
    , _view(view)
    , _isRenderUserInteraction(isRenderUserInteraction)
    , _isSequential(isSequential)
    , _abortInfo(abortInfo)
    , _treeRoot(treeRoot)
    , _textureIndex(textureIndex)
    , _timeline(timeline)
    , _activeRotoPaintNode(activeRotoPaintNode)
    , _isAnalysis(isAnalysis)
    , _draftMode(draftMode)
    , _stats(stats)
    , _frameOrderRender(frameOrderRender)
    , _isFrameRender(isFrameRender)
    , _doNanHandling( appPTR->getCurrentSettings()->isNaNHandlingEnabled() )
    , _alphaToColor( treeRoot->getApp()->getProject()->getAlphaToColor() )
    , _unlicensedRenderContinued( appPTR->getCurrentSettings()->isUnlicensedRenderContinued() )
    , _rootArgs()
    , _ownerThread( std::this_thread::get_id() )
    , _outerPendingTree(nullptr)
{
    assert(treeRoot);

    // getAllUpstreamNodesWithDependencies() reaches treeRoot once, and does not visit it if it is not created.
    // A root with internal nodes (Roto, RotoPaint) or children (multi-instance) gives them render args with its own,
    // which would miss the OpenGL context of the frame: set up its tree at once.
    const bool deferred = (treeSetup == TreeSetupEnum::eTreeSetupWhenUsed) && treeRoot->isNodeCreated() &&
                          !treeRoot->getRotoContext() && !treeRoot->isMultiInstance();
    ParallelRenderArgsSetter* pending = tPendingTree;
    const bool samePendingTree = deferred && pending && (pending->_treeRoot == treeRoot) && (pending->_time == time) &&
                                 (pending->_view == view);
    if (!samePendingTree) {
        // The render args of the pending setter go below the ones of this setter
        setUpPendingTree();
    }

    if (deferred) {
        // the pending setter of the same tree stays pending until this one takes it over, after setUpNode(), which may
        // throw (useTLSOf() of the root doesn't set up its tree)
        setUpNode(treeRoot, 1, nullptr);
        // (no effect: the root was destroyed during the render, see Node::destroyNode(); setUpNode() did nothing)
        EffectInstancePtr rootEffect = treeRoot->getEffectInstance();
        _rootArgs = rootEffect ? rootEffect->getParallelRenderArgsTLS() : ParallelRenderArgsPtr();
        assert(_rootArgs || !rootEffect);
        if (samePendingTree) {
            // the same tree, still not used: set up both later, the pending one first (setUpTree())
            assert(tPendingTree == pending); // setUpNode() did not set it up
            _outerPendingTree = pending;
        }
        tPendingTree = this;
    } else {
        setUpTree();
    }
}

void
ParallelRenderArgsSetter::setUpNode(const NodePtr& node,
                                    int visitsCount,
                                    std::map<const Node*, bool>* gpuNeededUpstream)
{
    gNodesSetUpCount.fetch_add(1, std::memory_order_relaxed);

    EffectInstancePtr liveInstance = node->getEffectInstance();
    if (!liveInstance) {
        // destroyed since the tree was read (Node::destroyNode() on another thread, e.g. while this frame waited for
        // an OpenGL context): no render args, and the render no longer reaches it (its outputs were reconnected, or
        // their renders fail)
        return;
    }
    const OpenGLFrameLease* glLease = _openGLLease.get();
    bool duringPaintStrokeCreation = _activeRotoPaintNode && node->isDuringPaintStrokeCreation();
    RenderSafetyEnum safety = node->getCurrentRenderThreadSafety();
    PluginOpenGLRenderSupport glSupport = node->getCurrentOpenGLRenderSupport();
    NodesList rotoPaintNodes;
    RotoContextPtr roto = node->getRotoContext();
    if (roto) {
        roto->getRotoPaintTreeNodes(&rotoPaintNodes);
    }

    {
        U64 nodeHash = node->getHashValue();
        liveInstance->setParallelRenderArgsTLS(_time, _view, _isRenderUserInteraction, _isSequential, nodeHash,
                                               _abortInfo, _treeRoot, visitsCount, NodeFrameRequestPtr(), glLease, _textureIndex, _timeline, _isAnalysis, duringPaintStrokeCreation, rotoPaintNodes, safety, glSupport, _doNanHandling, _draftMode, _stats);
        // only once its render args are pushed: the destructor pops them (if setting them failed, it would pop those
        // of an outer setter)
        nodes.push_back(node);
        _effectsWithArgs.push_back(liveInstance);
        if (_frameOrderRender) {
            liveInstance->getParallelRenderArgsTLS()->frameOrderRender = _frameOrderRender;
        }
        liveInstance->getParallelRenderArgsTLS()->alphaToColor = _alphaToColor;
        liveInstance->getParallelRenderArgsTLS()->unlicensedRenderContinued = _unlicensedRenderContinued;
        liveInstance->getParallelRenderArgsTLS()->upstreamNeedsGPU = gpuNeededUpstream && isGPUNeededUpstreamOf(node, gpuNeededUpstream);
    }
    for (NodesList::iterator it2 = rotoPaintNodes.begin(); it2 != rotoPaintNodes.end(); ++it2) {
        U64 nodeHash = (*it2)->getHashValue();

        // For rotopaint nodes, since the tree internally is always the same for all renders (it doesn't depend where the viewer is connected) the visits count is the  number of output nodes
        NodesWList outputs;
        (*it2)->getOutputs_mt_safe(outputs);
        int visitsCounter = (int)outputs.size();

        EffectInstancePtr rotoPaintEffect = (*it2)->getEffectInstance();
        if (!rotoPaintEffect) {
            // destroyed since the tree was read, as liveInstance above
            continue;
        }
        rotoPaintEffect->setParallelRenderArgsTLS(_time, _view, _isRenderUserInteraction, _isSequential, nodeHash, _abortInfo, _treeRoot, visitsCounter, NodeFrameRequestPtr(), glLease, _textureIndex, _timeline, _isAnalysis, _activeRotoPaintNode && (*it2)->isDuringPaintStrokeCreation(), NodesList(), (*it2)->getCurrentRenderThreadSafety(),  (*it2)->getCurrentOpenGLRenderSupport(), _doNanHandling, _draftMode, _stats);
        if (_frameOrderRender) {
            rotoPaintEffect->getParallelRenderArgsTLS()->frameOrderRender = _frameOrderRender;
        }
        rotoPaintEffect->getParallelRenderArgsTLS()->alphaToColor = _alphaToColor;
        rotoPaintEffect->getParallelRenderArgsTLS()->unlicensedRenderContinued = _unlicensedRenderContinued;
        // its inputs are internal nodes and the inputs of the RotoPaint node (#2130)
        rotoPaintEffect->getParallelRenderArgsTLS()->upstreamNeedsGPU = gpuNeededUpstream && isGPUNeededUpstreamOf(*it2, gpuNeededUpstream);
    }

    if ( node->isMultiInstance() ) {
        ///If the node has children, set the thread-local storage on them too, even if they do not render, it can be useful for expressions
        ///on parameters.
        NodesList children;
        node->getChildrenMultiInstance(&children);
        for (NodesList::iterator it2 = children.begin(); it2 != children.end(); ++it2) {
            U64 nodeHash = (*it2)->getHashValue();

            assert(*it2);
            EffectInstancePtr childLiveInstance = (*it2)->getEffectInstance();
            if (!childLiveInstance) {
                // destroyed since the tree was read, as liveInstance above
                continue;
            }
            RenderSafetyEnum childSafety = (*it2)->getCurrentRenderThreadSafety();
            PluginOpenGLRenderSupport childGlSupport = (*it2)->getCurrentOpenGLRenderSupport();
            childLiveInstance->setParallelRenderArgsTLS(_time, _view, _isRenderUserInteraction, _isSequential, nodeHash, _abortInfo, _treeRoot, 1, NodeFrameRequestPtr(), glLease, _textureIndex, _timeline, _isAnalysis, false, NodesList(), childSafety, childGlSupport, _doNanHandling, _draftMode, _stats);
            _effectsWithArgs.push_back(childLiveInstance);
            childLiveInstance->getParallelRenderArgsTLS()->alphaToColor = _alphaToColor;
            childLiveInstance->getParallelRenderArgsTLS()->unlicensedRenderContinued = _unlicensedRenderContinued;
            // its inputs are those of node (#2130)
            childLiveInstance->getParallelRenderArgsTLS()->upstreamNeedsGPU = gpuNeededUpstream && isGPUNeededUpstreamOf(*it2, gpuNeededUpstream);
        }
    }
} // ParallelRenderArgsSetter::setUpNode

void
ParallelRenderArgsSetter::setUpTree()
{
    assert( !_rootArgs || (std::this_thread::get_id() == _ownerThread) );
    // first: setting the render args uses the thread-local storage of the effects. A set-up that fails is not retried
    // (see useTLSOf()).
    if (tPendingTree == this) {
        tPendingTree = nullptr;
    }
    // the render args of the outer setter of the same tree go below the ones of this setter
    if (_outerPendingTree) {
        ParallelRenderArgsSetter* outer = _outerPendingTree;
        _outerPendingTree = nullptr;
        outer->setUpTree();
    }

    FindDependenciesMap dependenciesMap;
    getAllUpstreamNodesWithDependencies(_treeRoot, dependenciesMap);

    // The OpenGL slot of the frame: its OpenGL actions take a context, after their render locks, only if a node of the
    // tree will render with OpenGL (and the nodes that need OpenGL upstream are only looked for then). The rule of
    // renderRoI() is applied as far as it is known now, to the nodes whose images the tree renders (not the expression
    // dependencies): a plug-in that needs OpenGL; or one that can use it (OpenGL enabled for it in the Preferences, the project and the node), visited once in the tree
    // and without "Force caching". The rest is only known during the render, and assumed to allow OpenGL: the render
    // window (not over the maximum texture size), the render time (that of the node downstream), and whether its image
    // is cached already.
    bool openGLNeeded = false;
    for (FindDependenciesMap::iterator it = dependenciesMap.begin(); it != dependenciesMap.end() && !openGLNeeded; ++it) {
        if (!it->second.recursed) {
            // only an expression dependency of the tree: its images are not rendered (a disabled or identity node
            // is counted: whether it is, at the time of the render, is only known later)
            continue;
        }
        const PluginOpenGLRenderSupport glSupport = it->first->getCurrentOpenGLRenderSupport();
        openGLNeeded = (glSupport == ePluginOpenGLRenderSupportNeeded) ||
                       ( (glSupport == ePluginOpenGLRenderSupportYes) && (it->second.visitCounter <= 1) &&
                         !it->first->isForceCachingEnabled() );
    }
    _openGLLease = std::make_unique<OpenGLFrameLease>(openGLNeeded, _isFrameRender, _abortInfo, _time);
    const OpenGLFrameLease* glLease = _openGLLease.get();

    // The nodes with a plug-in that can't render on the CPU upstream of them (isGPUNeededUpstreamOf()), whether or not
    // the frame wants OpenGL: such a plug-in may render with another GPU API, or fail with its message, on the frame's
    // thread only
    std::map<const Node*, bool> gpuNeededUpstream;

    // the root of a setter created with eTreeSetupWhenUsed has its render args already: complete them
    if (_rootArgs) {
        _rootArgs->openGLLease = glLease;
        _rootArgs->upstreamNeedsGPU = isGPUNeededUpstreamOf(_treeRoot, &gpuNeededUpstream);
    }

    for (FindDependenciesMap::iterator it = dependenciesMap.begin(); it != dependenciesMap.end(); ++it) {
        if ( _rootArgs && (it->first == _treeRoot) ) {
            continue;
        }
        setUpNode(it->first, it->second.visitCounter, &gpuNeededUpstream);
    }
} // ParallelRenderArgsSetter::setUpTree

// static
void
ParallelRenderArgsSetter::useTLSOf(const EffectInstance* effect)
{
    ParallelRenderArgsSetter* pending = tPendingTree;

    if ( pending && ( effect != pending->_treeRoot->getEffectInstance().get() ) ) {
        setUpTreeNoThrow(pending);
    }
}

// static
void
ParallelRenderArgsSetter::setUpPendingTree()
{
    ParallelRenderArgsSetter* pending = tPendingTree;

    if (pending) {
        setUpTreeNoThrow(pending);
    }
}

// static
void
ParallelRenderArgsSetter::setUpTreeNoThrow(ParallelRenderArgsSetter* pending) noexcept
{
    // called from the accessors of the thread-local storage, inside OFX suite functions (an exception must not unwind
    // through the plug-in) and destructors: the nodes not set up keep no render args, as outside any setter
    try {
        pending->setUpTree();
    } catch (const std::exception& e) {
        qDebug() << "ParallelRenderArgsSetter: setting up the render args of the tree"
                 << "failed:" << e.what();
    } catch (...) {
        qDebug() << "ParallelRenderArgsSetter: setting up the render args of the tree"
                 << "failed";
    }
}

// static
unsigned long long
ParallelRenderArgsSetter::getNodesSetUpCount()
{
    return gNodesSetUpCount.load(std::memory_order_relaxed);
}

void
ParallelRenderArgsSetter::updateNodesRequest(const FrameRequestMap& request)
{
    if (tPendingTree == this) {
        setUpTree();
    }
    applyGPUOnlyInChain(request);
    for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        {
            FrameRequestMap::const_iterator foundRequest = request.find(*it);
            if ( foundRequest != request.end() ) {
                // (no effect: destroyed during the render, see Node::destroyNode())
                if (EffectInstancePtr requestEffect = (*it)->getEffectInstance()) {
                    requestEffect->setNodeRequestThreadLocal(foundRequest->second);
                }
            }
        }

        NodesList rotoPaintNodes;
        RotoContextPtr roto = (*it)->getRotoContext();
        if (roto) {
            roto->getRotoPaintTreeNodes(&rotoPaintNodes);
        }

        for (NodesList::iterator it2 = rotoPaintNodes.begin(); it2 != rotoPaintNodes.end(); ++it2) {
            FrameRequestMap::const_iterator foundRequest = request.find(*it2);
            if ( foundRequest != request.end() ) {
                // (no effect: destroyed during the render, see Node::destroyNode())
                if (EffectInstancePtr requestEffect = (*it2)->getEffectInstance()) {
                    requestEffect->setNodeRequestThreadLocal(foundRequest->second);
                }
            }
        }

        if ( (*it)->isMultiInstance() ) {
            ///If the node has children, set the thread-local storage on them too, even if they do not render, it can be useful for expressions
            ///on parameters.
            NodesList children;
            (*it)->getChildrenMultiInstance(&children);
            for (NodesList::iterator it2 = children.begin(); it2 != children.end(); ++it2) {
                FrameRequestMap::const_iterator foundRequest = request.find(*it2);
                if ( foundRequest != request.end() ) {
                    // (no effect: destroyed during the render, see Node::destroyNode())
                    if (EffectInstancePtr requestEffect = (*it2)->getEffectInstance()) {
                        requestEffect->setNodeRequestThreadLocal(foundRequest->second);
                    }
                }
            }
        }
    }
}

ParallelRenderArgsPusher::ParallelRenderArgsPusher(const EffectInstancePtr& effect,
                                                   double time,
                                                   U64 nodeHash)
    : _effect(effect)
    , _pushed(effect ? effect->pushParallelRenderArgsTLS(time, nodeHash) : false)
    , _ownerThread( std::this_thread::get_id() )
{
}

ParallelRenderArgsPusher::~ParallelRenderArgsPusher()
{
    assert( !_pushed || (std::this_thread::get_id() == _ownerThread) );
    if (_pushed) {
        _effect->invalidateParallelRenderArgsTLS();
    }
}

ParallelRenderArgsSetter::~ParallelRenderArgsSetter()
{
    assert( !_rootArgs || (std::this_thread::get_id() == _ownerThread) );
    if (tPendingTree == this) {
        // the outer setter of the same tree, if its tree is still not set up, is pending again
        tPendingTree = _outerPendingTree;
    }
    // the effects themselves, not through their nodes: a node destroyed during the render no longer has its effect,
    // which still holds the render args of this thread
    for (std::list<EffectInstancePtr>::iterator it = _effectsWithArgs.begin(); it != _effectsWithArgs.end(); ++it) {
        (*it)->invalidateParallelRenderArgsTLS();
    }

    // the OpenGL slot of the frame (_openGLLease) goes after the thread-local storage
}

FrameOrderRender::FrameOrderRender(const std::set<const Node*>& affectedNodes)
    : _affectedNodes(affectedNodes)
    , _claimsMutex()
    , _claims()
{
}

bool
FrameOrderRender::isAffected(const Node* node) const
{
    return _affectedNodes.find(node) != _affectedNodes.end();
}

bool
FrameOrderRender::claimFirstRender(U64 keyHash,
                                   const std::function<void()>& onClaim)
{
    QMutexLocker l(&_claimsMutex);

    if ( !_claims.insert( std::make_pair(keyHash, false) ).second ) {
        return false;
    }
    // under the lock: the other threads that need this image wait until it is done
    if (onClaim) {
        onClaim();
    }

    return true;
}

void
FrameOrderRender::setRendered(U64 keyHash)
{
    QMutexLocker l(&_claimsMutex);

    _claims[keyHash] = true;
}

void
FrameOrderRender::releaseClaim(U64 keyHash)
{
    QMutexLocker l(&_claimsMutex);
    std::map<U64, bool>::iterator found = _claims.find(keyHash);

    if ( (found != _claims.end()) && !found->second ) {
        _claims.erase(found);
    }
}

bool
FrameOrderRender::isClaimed(U64 keyHash) const
{
    QMutexLocker l(&_claimsMutex);

    return _claims.find(keyHash) != _claims.end();
}

ParallelRenderArgs::ParallelRenderArgs()
    : time(0)
    , timeline(0)
    , nodeHash(0)
    , request()
    , view(0)
    , abortInfo()
    , treeRoot()
    , visitsCount(0)
    , rotoPaintNodes()
    , stats()
    , openGLLease(nullptr)
    , upstreamNeedsGPU(false)
    , textureIndex(0)
    , currentThreadSafety(eRenderSafetyInstanceSafe)
    , currentOpenglSupport(ePluginOpenGLRenderSupportNone)
    , gpuApiOrder()
    , alphaToColor(eAlphaToColorBlack)
    , unlicensedRenderContinued(true)
    , isRenderResponseToUserInteraction(false)
    , isSequentialRender(false)
    , isAnalysis(false)
    , isDuringPaintStrokeCreation(false)
    , doNansHandling(true)
    , draftMode(false)
    , isThumbnailRender(false)
    , tilesSupported(false)
    , frameVaryingOrAnimatedRecursive(-1)
{
}

bool
ParallelRenderArgs::isCurrentFrameRenderNotAbortable() const
{
    AbortableRenderInfoPtr info = abortInfo.lock();

    return isRenderResponseToUserInteraction && ( !info || !info->canAbort() );
}

NATRON_NAMESPACE_EXIT
