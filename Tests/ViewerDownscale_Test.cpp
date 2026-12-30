/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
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

// Tests of the renders at a coarser mipmap level than a render already cached (#2595): after playback has cached the
// frames at one level, a coarser level (zooming out) uses the same frame at the finer level if it's already cached
// (the node cache downscales it), without rendering the graph, and the downscaled image is the image rendered at that
// level. The same holds for any node rendered at a render scale below 1, not only the Viewer's input.
// Also the progress that a playback of the same headless Viewer reports, and the frame it starts from (ViewerPlayback),
// and a writer shown by the Viewer in proxy mode, which is called only at scale 1 (ViewerProxy, #2413).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <functional>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>

#include <gtest/gtest.h>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/OutputEffectInstance.h"
#include "Engine/OutputSchedulerThread.h"
#include "Engine/Plugin.h"
#include "Engine/OpenGLViewerI.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Project.h"
#include "Engine/RenderStats.h"
#include "Engine/Settings.h"
#include "Engine/TLSHolder.h"
#include "Engine/TimeLine.h"
#include "Engine/ViewerInstance.h"
#include "Engine/ViewerInstancePrivate.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace
{
// A Viewer UI without OpenGL that shows the whole image at its zoom factor, cut in tiles as ViewerGL cuts it
// (ViewerGL::getImageRectangleDisplayedRoundedToTileSize()).
class HeadlessViewerUI
    : public OpenGLViewerI
{
public:
    explicit HeadlessViewerUI(const TimeLinePtr& timeline)
        : _timeline(timeline)
    {
    }

    double zoom = 1.;
    // the frame range of the Viewer's timeline, which a playback plays
    int firstFrame = 1;
    int lastFrame = 1;

    virtual bool isViewerUIVisible() const OVERRIDE FINAL
    {
        return true;
    }
    virtual double getZoomFactor() const OVERRIDE FINAL
    {
        return zoom;
    }
    virtual void fitImageToFormat() OVERRIDE FINAL {}
    virtual bool isClippingImageToFormat() const OVERRIDE FINAL
    {
        return false;
    }
    virtual RectI getImageRectangleDisplayed(const RectI & pixelRod,
                                             const double /*par*/,
                                             unsigned int /*mipmapLevel*/) OVERRIDE FINAL {
        return pixelRod;
    }

    virtual RectI getImageRectangleDisplayedRoundedToTileSize(int /*texIndex*/,
                                                              const RectD & rod,
                                                              const double par,
                                                              unsigned int mipmapLevel,
                                                              std::vector<RectI> *tiles,
                                                              std::vector<RectI> *tilesRounded,
                                                              int *viewerTileSize,
                                                              RectI* roiNotRounded) OVERRIDE FINAL {
        const RectI roi = rod.toPixelEnclosing(mipmapLevel, par);
        const int tileSize = 1 << appPTR->getCurrentSettings()->getViewerTilesPowerOf2();
        RectI texRect;

        texRect.x1 = (int)std::floor((double)roi.x1 / tileSize) * tileSize;
        texRect.y1 = (int)std::floor((double)roi.y1 / tileSize) * tileSize;
        texRect.x2 = (int)std::ceil((double)roi.x2 / tileSize) * tileSize;
        texRect.y2 = (int)std::ceil((double)roi.y2 / tileSize) * tileSize;

        if (roiNotRounded)
        {
            *roiNotRounded = roi;
        }

        if (tilesRounded)
        {
            for (int y = texRect.y1; y < texRect.y2; y += tileSize) {
                for (int x = texRect.x1; x < texRect.x2; x += tileSize) {
                    const RectI tile(x, y, std::min(x + tileSize, texRect.x2), std::min(y + tileSize, texRect.y2));
                    tilesRounded->push_back(tile);

                    if (tiles) {
                        tiles->push_back(tile.intersect(roi));
                    }
                }
            }
        }

        if (viewerTileSize)
        {
            *viewerTileSize = tileSize;
        }

        return texRect;
    }

    virtual RectI getExactImageRectangleDisplayed(int /*texIndex*/,
                                                  const RectD & rod,
                                                  const double par,
                                                  unsigned int mipmapLevel) OVERRIDE FINAL {
        return rod.toPixelEnclosing(mipmapLevel, par);
    }

    virtual ImageBitDepthEnum getBitDepth() const OVERRIDE FINAL
    {
        return eImageBitDepthByte;
    }
    virtual bool isDisplayingByteTexture() const OVERRIDE FINAL
    {
        return true;
    }
    virtual bool isUserRegionOfInterestEnabled() const OVERRIDE FINAL
    {
        return false;
    }
    virtual RectD getUserRegionOfInterest() const OVERRIDE FINAL
    {
        return RectD();
    }
    virtual void clearPartialUpdateTextures() OVERRIDE FINAL {}
    virtual void transferBufferFromRAMtoGPU(const unsigned char* /*ramBuffer*/,
                                            size_t /*bytesCount*/,
                                            ImageBitDepthEnum /*depth*/,
                                            const RectI & /*roiRoundedToTileSize*/,
                                            const RectI & /*roi*/,
                                            const TextureRect & /*tileRect*/,
                                            int /*textureIndex*/,
                                            bool /*isPartialRect*/,
                                            bool /*isFirstTile*/,
                                            TexturePtr * /*texture*/) OVERRIDE FINAL {}
    virtual void endTransferBufferFromRAMToGPU(int /*textureIndex*/,
                                               const TexturePtr & /*texture*/,
                                               const ImagePtr & /*image*/,
                                               int /*time*/,
                                               const RectD & /*rod*/,
                                               double /*par*/,
                                               ImageBitDepthEnum /*depth*/,
                                               unsigned int /*mipmapLevel*/,
                                               ImagePremultiplicationEnum /*premult*/,
                                               double /*gain*/,
                                               double /*gamma*/,
                                               double /*offset*/,
                                               int /*lut*/,
                                               bool /*recenterViewer*/,
                                               const Point & /*viewportCenter*/,
                                               bool /*isPartialRect*/) OVERRIDE FINAL {}
    virtual void disconnectInputTexture(int /*textureIndex*/, bool /*clearRoD*/) OVERRIDE FINAL {}
    virtual void updateColorPicker(int /*textureIndex*/, int /*x*/, int /*y*/) OVERRIDE FINAL {}
    virtual void getTextureColorAt(int /*x*/, int /*y*/, double* r, double *g, double *b, double *a) OVERRIDE FINAL {
        *r = *g = *b = *a = 0.;
    }

    virtual void makeOpenGLcontextCurrent() OVERRIDE FINAL {}
    virtual void removeGUI() OVERRIDE FINAL {}
    virtual ViewIdx getCurrentView() const OVERRIDE FINAL
    {
        return ViewIdx(0);
    }
    virtual int getCurrentlyDisplayedTime() const OVERRIDE FINAL
    {
        return (int)_timeline->currentFrame();
    }
    virtual void getViewerFrameRange(int* first, int* last) const OVERRIDE FINAL
    {
        *first = firstFrame;
        *last = lastFrame;
    }

    virtual ViewerCompositingOperatorEnum getCompositingOperator() const OVERRIDE FINAL
    {
        return eViewerCompositingOperatorNone;
    }
    virtual void setCompositingOperator(ViewerCompositingOperatorEnum /*op*/) OVERRIDE FINAL {}
    virtual TimeLinePtr getTimeline() const OVERRIDE FINAL
    {
        return _timeline;
    }
    virtual void saveOpenGLContext() OVERRIDE FINAL {}
    virtual void restoreOpenGLContext() OVERRIDE FINAL {}
    virtual void clearLastRenderedImage() OVERRIDE FINAL {}
    virtual void redrawNow() OVERRIDE FINAL {}
    virtual void toWidgetCoordinates(double* /*x*/, double* /*y*/) const OVERRIDE FINAL {}
    virtual void toCanonicalCoordinates(double* /*x*/, double* /*y*/) const OVERRIDE FINAL {}
    virtual int getWidgetFontHeight() const OVERRIDE FINAL
    {
        return 10;
    }
    virtual int getStringWidthForCurrentFont(const std::string& string) const OVERRIDE FINAL
    {
        return (int)string.size() * 6;
    }
    virtual void swapOpenGLBuffers() OVERRIDE FINAL {}
    virtual void redraw() OVERRIDE FINAL {}
    virtual void getViewportSize(double &width, double &height) const OVERRIDE FINAL
    {
        width = 1000.;
        height = 1000.;
    }

    virtual void getPixelScale(double &xScale, double &yScale) const OVERRIDE FINAL
    {
        xScale = yScale = 1. / zoom;
    }

#ifdef OFX_EXTENSIONS_NATRON
    virtual double getScreenPixelRatio() const OVERRIDE FINAL
    {
        return 1.;
    }
#endif
    virtual void getBackgroundColour(double &r, double &g, double &b) const OVERRIDE FINAL
    {
        r = g = b = 0.;
    }

    virtual RectD getViewportRect() const OVERRIDE FINAL
    {
        return RectD(-1e6, -1e6, 1e6, 1e6);
    }
    virtual void getCursorPosition(double &x, double &y) const OVERRIDE FINAL
    {
        x = y = 0.;
    }

private:
    TimeLinePtr _timeline;
};

// Renders frame time in the Viewer as the playback does (ViewerRenderFrameRunnable::renderFrame()): looks up the
// texture cache, then renders what is not cached. Returns the status of the render, or of the cache lookup.
// isSequentialRender false renders it as the frame shown is rendered when a parameter changes; mipmapLevel, if not
// null, gets the mipmap level of the render.
ViewerInstance::ViewerRenderRetCode
renderViewerFrame(ViewerInstance* viewer,
                  SequenceTime time,
                  bool isSequentialRender = true,
                  unsigned int* mipmapLevel = nullptr)
{
    const RenderStatsPtr stats;
    const U64 viewerHash = viewer->getHash();
    ViewerArgsPtr args[2];

    args[0] = std::make_shared<ViewerArgs>();
    ViewerInstance::ViewerRenderRetCode status = viewer->getRenderViewerArgsAndCheckCache_public(time, isSequentialRender, ViewIdx(0), 0, viewerHash, true, NodePtr(), stats, args[0].get());
    if (mipmapLevel) {
        *mipmapLevel = args[0]->mipmapLevelWithDraft;
    }

    if (status != ViewerInstance::eViewerRenderRetCodeRender) {
        return status;
    }

    if ((args[0]->params->nbCachedTile > 0) && (args[0]->params->nbCachedTile == (int)args[0]->params->tiles.size())) {
        return status;
    }

    return viewer->renderViewer(ViewIdx(0), false, isSequentialRender, viewerHash, true, NodePtr(), true, args, ViewerCurrentFrameRequestSchedulerStartArgsPtr(), stats);
}

// The project of the tests, with an odd size (so that the coarser levels have pixels across the edges of the
// image), restored at the end of the test
class OddProjectFormat
{
public:
    explicit OddProjectFormat(const ProjectPtr& project)
        : _project(project)
        , _autoSet( project->isAutoSetProjectFormatEnabled() )
    {
        _project->getProjectDefaultFormat(&_format);
        // setOrAddProjectFormat() changes the format only if it may be auto-set, and disables the auto-set: a test
        // before this one may have disabled it
        _project->setAutoSetProjectFormatEnabled(true);
        _project->setOrAddProjectFormat( Format(0, 0, 201, 101, "odd", 1.) );
    }

    OddProjectFormat(const OddProjectFormat&) = delete;
    OddProjectFormat& operator=(const OddProjectFormat&) = delete;

    ~OddProjectFormat()
    {
        _project->setAutoSetProjectFormatEnabled(true);
        _project->setOrAddProjectFormat(_format);
        _project->setAutoSetProjectFormatEnabled(_autoSet);
    }

private:
    ProjectPtr _project;
    Format _format;
    bool _autoSet;
};

// The Viewer of the tests, connected to input, without OpenGL
class TestViewer
{
public:
    TestViewer(const AppInstancePtr& app,
               const NodePtr& input)
        : _node( NatronTest::createHeadlessViewer(app) )
        , _ui( app->getTimeLine() )
    {
        if (_node) {
            _node->isEffectViewer()->setUiContext(&_ui);
            _node->connectInput(input, 0);
        }
    }

    TestViewer(const TestViewer&) = delete;
    TestViewer& operator=(const TestViewer&) = delete;

    ~TestViewer()
    {
        if (_node) {
            _node->disconnectInput(0);
            _node->isEffectViewer()->invalidateUiContext();
            _node->destroyNode(true, false);
        }
    }

    bool isValid() const { return bool(_node); }

    ViewerInstance* viewer() const { return _node->isEffectViewer(); }

    HeadlessViewerUI& ui() { return _ui; }

    // Shows the frames first-last at zoom, as the playback does
    void play(double zoom,
              int first,
              int last)
    {
        _ui.zoom = zoom;
        for (int time = first; time <= last; ++time) {
            EXPECT_EQ( ViewerInstance::eViewerRenderRetCodeRender, renderViewerFrame(_node->isEffectViewer(), time) ) << "zoom " << zoom << " frame " << time;
        }
    }

private:
    NodePtr _node;
    HeadlessViewerUI _ui;
};

// The image of node over its RoD at time and mipmapLevel, from the cache (as the Viewer gets it), or rendered
// anew (byPassCache): a null image if the render failed
ImagePtr
renderNode(const NodePtr& node,
           unsigned int mipmapLevel,
           double time,
           bool byPassCache)
{
    EffectInstancePtr effect = node->getEffectInstance();
    const ViewIdx view(0);
    const RenderScale scale = RenderScale::fromMipmapLevel(mipmapLevel);
    RectD rod;
    bool isProjectFormat = false;

    if ( (effect->getRegionOfDefinition_public(node->getHashValue(), time, scale, view, &rod, &isProjectFormat) == eStatusFailed) || rod.isNull() ) {
        return ImagePtr();
    }
    RenderingFlagSetter flagIsRendering(node);
    AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
    ParallelRenderArgsSetter frameRenderArgs( time, view,
                                              true, // isRenderUserInteraction
                                              false, // isSequential
                                              abortInfo,
                                              node, // tree root
                                              0, // texture index
                                              node->getApp()->getTimeLine().get(),
                                              NodePtr(), // rotoPaint node
                                              false, // isAnalysis
                                              false, // isDraft
                                              RenderStatsPtr() );
    FrameRequestMap request;

    if (EffectInstance::computeRequestPass(time, view, mipmapLevel, rod, node, request) == eStatusFailed) {
        return ImagePtr();
    }
    frameRenderArgs.updateNodesRequest(request);
    std::list<ImagePlaneDesc> planes;
    {
        ImagePlaneDesc plane, pairedPlane;
        effect->getMetadataComponents(-1, &plane, &pairedPlane);
        planes.push_back(plane);
    }
    const EffectInstance::RenderRoIArgs renderArgs( time, scale, mipmapLevel, view, byPassCache,
                                                    rod.toPixelEnclosing( mipmapLevel, effect->getAspectRatio(-1) ), rod, planes,
                                                    effect->getBitDepth(-1),
                                                    false, // calledFromGetImage
                                                    effect.get(),
                                                    eStorageModeRAM, // returnStorage
                                                    time ); // callerRenderTime
    std::map<ImagePlaneDesc, ImagePtr> outputPlanes;

    if ( (effect->renderRoI(renderArgs, &outputPlanes) != EffectInstance::eRenderRoIRetCodeOk) || outputPlanes.empty() ) {
        return ImagePtr();
    }

    return outputPlanes.begin()->second;
} // renderNode

// The largest difference between the RGBA float images a and b over rect (both must cover it), and the smallest
// alpha of a there
void
compareImages(const Image& a,
              const Image& b,
              const RectI& rect,
              float* maxDifference,
              float* minAlphaA)
{
    *maxDifference = 0.f;
    *minAlphaA = 1.f;
    Image::ReadAccess accA(&a);
    Image::ReadAccess accB(&b);

    for (int y = rect.y1; y < rect.y2; ++y) {
        const float* pa = reinterpret_cast<const float*>( accA.pixelAt(rect.x1, y) );
        const float* pb = reinterpret_cast<const float*>( accB.pixelAt(rect.x1, y) );
        for (int x = rect.x1; x < rect.x2; ++x, pa += 4, pb += 4) {
            for (int c = 0; c < 4; ++c) {
                *maxDifference = std::max( *maxDifference, std::abs(pa[c] - pb[c]) );
            }
            *minAlphaA = std::min(*minAlphaA, pa[3]);
        }
    }
}
} // anon namespace

// Generator -> Params -> Params -> Viewer, the Params nodes animated (so frame-varying, as in a real sequence): the
// playback renders each frame at mipmap level 0. Zooming out to 50% and 25% (mipmap levels 1 and 2) then shows the
// same frames without any render action: the image of the Viewer's input cached at level 0 (Node::shouldCacheOutput())
// is downscaled (EffectInstance::getImageFromCacheAndConvertIfNeeded()), including the pixels across the edges of
// the odd-sized image, so that neither that node nor the nodes above it render.
TEST(ViewerDownscale, ZoomOutFromNodeCacheRendersNoNode)
{
    // what the renders print: in background mode, a persistent message is only printed
    NatronTestPlugin::PrintedMessages printed;
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginParams }) ) {
        return;
    }
    // the cache must not evict the images because the machine is short of free RAM
    NatronTest::ScopedMemoryPressure keepAllRAM(eMemoryPressureLevelNormal);
    appPTR->clearAllCaches();
    appPTR->waitForCacheThreads();
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    OddProjectFormat format( app->getProject() );

    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr filterA = nodes.create(kNatronTestPluginParams);
    NodePtr filterB = nodes.create(kNatronTestPluginParams);
    ASSERT_TRUE(generator && filterA && filterB);
    ASSERT_TRUE( filterA->connectInput(generator, 0) );
    ASSERT_TRUE( filterB->connectInput(filterA, 0) );
    for (const NodePtr& filter : { filterA, filterB }) {
        KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>( filter->getKnobByName("doubleFrom") );
        ASSERT_TRUE( bool(knob) );
        knob->setValueAtTime(1., 0., ViewSpec::all(), 0);
        knob->setValueAtTime(10., 1., ViewSpec::all(), 0);
    }
    TestViewer viewer(app, filterB);
    ASSERT_TRUE( viewer.isValid() );

    NatronTestPlugin::setCounter("Generator.render", 0);
    NatronTestPlugin::setCounter("Params.render", 0);
    viewer.play(1., 1, 3);
    EXPECT_GT( NatronTestPlugin::counter("Params.render"), 0 );

    for (double zoom : { 0.5, 0.25 }) {
        NatronTestPlugin::setCounter("Generator.render", 0);
        NatronTestPlugin::setCounter("Params.render", 0);
        viewer.play(zoom, 1, 3);
        EXPECT_EQ( 0, NatronTestPlugin::counter("Generator.render") ) << "zoom " << zoom;
        EXPECT_EQ( 0, NatronTestPlugin::counter("Params.render") ) << "zoom " << zoom;
    }
    // the test plug-ins write their output: a node whose output contained NaN values (uninitialised memory) would
    // have a persistent warning
    for (const NodePtr& node : { generator, filterA, filterB }) {
        EXPECT_FALSE( printed.hasPersistentMessage(node) ) << node->getScriptName_mt_safe();
    }
}

// The image that the zoom-out shows, downscaled from the cache, is the image rendered at that mipmap level: a
// generator of a constant color (0.5, premultiplied or opaque) gives the same color at every pixel of its RoD,
// along the edges of its odd-sized RoD too, at mipmap levels 1 and 2. The box filter is not exactly a render at the
// coarser level in general (Image::downscaleMipmap()), but it is for a constant color; the tolerance only allows for
// the rounding of the floats. An opaque image stays opaque: alpha 1, and the opaque flag.
namespace {
void
checkZoomOutMatchesRender(bool opaque)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    NatronTest::ScopedMemoryPressure keepAllRAM(eMemoryPressureLevelNormal);
    appPTR->clearAllCaches();
    appPTR->waitForCacheThreads();
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    OddProjectFormat format( app->getProject() );

    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    ASSERT_TRUE( bool(generator) );
    KnobBoolPtr opaqueKnob = std::dynamic_pointer_cast<KnobBool>( generator->getKnobByName("opaque") );
    ASSERT_TRUE( bool(opaqueKnob) );
    opaqueKnob->setValue(opaque);
    TestViewer viewer(app, generator);
    ASSERT_TRUE( viewer.isValid() );
    const double time = 1.;
    const float tolerance = 1e-6f;

    viewer.play(1., 1, 1);
    for (unsigned int level = 1; level <= 2; ++level) {
        NatronTestPlugin::setCounter("Generator.render", 0);
        viewer.play(1. / (1 << level), 1, 1);
        ImagePtr cached = renderNode(generator, level, time, false);
        ASSERT_TRUE( bool(cached) );
        EXPECT_EQ( 0, NatronTestPlugin::counter("Generator.render") ) << "level " << level;
        ImagePtr fresh = renderNode(generator, level, time, true);
        ASSERT_TRUE( bool(fresh) );
        EXPECT_GT( NatronTestPlugin::counter("Generator.render"), 0 ) << "level " << level;

        const RectI rodPixels = cached->getRoD().toPixelEnclosing( level, cached->getPixelAspectRatio() );
        ASSERT_EQ( RectI(0, 0, (201 + (1 << level) - 1) >> level, (101 + (1 << level) - 1) >> level), rodPixels );
        ASSERT_TRUE( cached->getBounds().contains(rodPixels) );
        ASSERT_TRUE( fresh->getBounds().contains(rodPixels) );
        ASSERT_EQ( eImageBitDepthFloat, cached->getBitDepth() );
        ASSERT_EQ( 4, cached->getComponentsCount() );
        float maxDifference, minAlpha;
        compareImages(*cached, *fresh, rodPixels, &maxDifference, &minAlpha);
        EXPECT_LE(maxDifference, tolerance) << "level " << level;
        if (opaque) {
            EXPECT_EQ( eImagePremultiplicationOpaque, cached->getPremultiplication() ) << "level " << level;
            EXPECT_GE(minAlpha, 1.f - tolerance) << "level " << level;
        }
    }
} // checkZoomOutMatchesRender
} // anon namespace

TEST(ViewerDownscale, ZoomOutMatchesRenderAtThatLevel)
{
    checkZoomOutMatchesRender(false);
}

TEST(ViewerDownscale, ZoomOutOfOpaqueImageStaysOpaque)
{
    checkZoomOutMatchesRender(true);
}

// The same for any node, not only the Viewer's input: a node rendered at a render scale below 1 uses its image
// cached at a finer scale if it's already cached (EffectInstance::getImageFromCacheAndConvertIfNeeded() downscales
// it), and neither it nor the nodes above it render. Generator -> Params (A) -> two Params (B and C), all animated:
// A is cached because two nodes read it (Node::shouldCacheOutput()), and no Viewer is connected. Rendering B at
// mipmap level 0 caches A; rendering C at levels 1 and 2 then renders C only.
TEST(ViewerDownscale, NodeCachedAtFinerScaleIsNotRenderedAgain)
{
    // what the renders print: in background mode, a persistent message is only printed
    NatronTestPlugin::PrintedMessages printed;
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginParams }) ) {
        return;
    }
    NatronTest::ScopedMemoryPressure keepAllRAM(eMemoryPressureLevelNormal);
    appPTR->clearAllCaches();
    appPTR->waitForCacheThreads();
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    OddProjectFormat format( app->getProject() );

    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr filterA = nodes.create(kNatronTestPluginParams);
    NodePtr filterB = nodes.create(kNatronTestPluginParams);
    NodePtr filterC = nodes.create(kNatronTestPluginParams);
    ASSERT_TRUE(generator && filterA && filterB && filterC);
    ASSERT_TRUE( filterA->connectInput(generator, 0) );
    ASSERT_TRUE( filterB->connectInput(filterA, 0) );
    ASSERT_TRUE( filterC->connectInput(filterA, 0) );
    for (const NodePtr& filter : { filterA, filterB, filterC }) {
        KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>( filter->getKnobByName("doubleFrom") );
        ASSERT_TRUE( bool(knob) );
        knob->setValueAtTime(1., 0., ViewSpec::all(), 0);
        knob->setValueAtTime(10., 1., ViewSpec::all(), 0);
    }
    const double time = 1.;

    NatronTestPlugin::setCounter("Generator.render", 0);
    NatronTestPlugin::setCounter("Params.render", 0);
    ASSERT_TRUE( bool( renderNode(filterB, 0, time, false) ) );
    EXPECT_EQ( 1, NatronTestPlugin::counter("Generator.render") );
    EXPECT_EQ( 2, NatronTestPlugin::counter("Params.render") ); // A and B

    for (unsigned int level = 1; level <= 2; ++level) {
        NatronTestPlugin::setCounter("Generator.render", 0);
        NatronTestPlugin::setCounter("Params.render", 0);
        ASSERT_TRUE( bool( renderNode(filterC, level, time, false) ) ) << "level " << level;
        EXPECT_EQ( 0, NatronTestPlugin::counter("Generator.render") ) << "level " << level;
        EXPECT_EQ( 1, NatronTestPlugin::counter("Params.render") ) << "level " << level; // C only
    }
    // no NaN values from uninitialised memory (see ZoomOutFromNodeCacheRendersNoNode)
    for (const NodePtr& node : { generator, filterA, filterB, filterC }) {
        EXPECT_FALSE( printed.hasPersistentMessage(node) ) << node->getScriptName_mt_safe();
    }
}

// The same when the cache already has an image of the node at the coarser level that lacks pixels: another render of
// the same frame created it and is still downscaling it (on a zoom-out, the render of the zoom and a refresh of the
// Viewer run together), its render was aborted, or it was rendered over another region. The pixels it lacks are
// downscaled from the finer image, the pixels it has are kept (values and bitmap), and the node does not render.
// Generator -> A -> B and C, as in NodeCachedAtFinerScaleIsNotRenderedAgain: A is cached. B is rendered at level 0,
// then A's image at level 1 is created in the cache with no pixel rendered, or with its left half rendered with a
// sentinel value (coarseLeftRendered); A's level-0 image may lack its left half (finerLeftCleared). C is then rendered
// at level 1. A renders only if neither image has the pixels.
namespace {
void
checkCoarserImageCompletedFromFinerImage(bool coarseLeftRendered,
                                         bool finerLeftCleared)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginParams }) ) {
        return;
    }
    NatronTest::ScopedMemoryPressure keepAllRAM(eMemoryPressureLevelNormal);
    appPTR->clearAllCaches();
    appPTR->waitForCacheThreads();
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    OddProjectFormat format( app->getProject() );

    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr filterA = nodes.create(kNatronTestPluginParams);
    NodePtr filterB = nodes.create(kNatronTestPluginParams);
    NodePtr filterC = nodes.create(kNatronTestPluginParams);
    ASSERT_TRUE(generator && filterA && filterB && filterC);
    ASSERT_TRUE( filterA->connectInput(generator, 0) );
    ASSERT_TRUE( filterB->connectInput(filterA, 0) );
    ASSERT_TRUE( filterC->connectInput(filterA, 0) );
    for (const NodePtr& filter : { filterA, filterB, filterC }) {
        KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>( filter->getKnobByName("doubleFrom") );
        ASSERT_TRUE( bool(knob) );
        knob->setValueAtTime(1., 0., ViewSpec::all(), 0);
        knob->setValueAtTime(10., 1., ViewSpec::all(), 0);
    }
    const double time = 1.;
    ASSERT_TRUE( bool( renderNode(filterB, 0, time, false) ) );

    // A's image at level 0, from the cache
    NatronTestPlugin::setCounter("Params.render", 0);
    ImagePtr fine = renderNode(filterA, 0, time, false);
    ASSERT_TRUE( bool(fine) );
    ASSERT_EQ( 0, NatronTestPlugin::counter("Params.render") ); // a cache hit
    ASSERT_TRUE( fine->isComplete() );
    // the image of A at level 1, and its left half (a whole number of level-0 pixels, so that the level-1 pixels of
    // the right half have all their source pixels in the right half)
    const unsigned int level = 1;
    const RectI coarseBounds = fine->getRoD().toPixelEnclosing( level, fine->getPixelAspectRatio() );
    const int xMid = (coarseBounds.x1 + coarseBounds.x2) / 2;
    const RectI coarseLeft(coarseBounds.x1, coarseBounds.y1, xMid, coarseBounds.y2);
    if (finerLeftCleared) {
        const RectI fineBounds = fine->getBounds();
        fine->clearBitmap( RectI(fineBounds.x1, fineBounds.y1, 2 * xMid, fineBounds.y2) );
        ASSERT_FALSE( fine->isComplete() );
    }
    ImagePtr coarse;
    appPTR->getImageOrCreate(fine->getKey(),
                             Image::makeParams(fine->getRoD(), coarseBounds, fine->getPixelAspectRatio(), level,
                                               fine->getParams()->isRodProjectFormat(), fine->getComponents(),
                                               fine->getBitDepth(), fine->getPremultiplication(), fine->getFieldingOrder(),
                                               eStorageModeRAM),
                             &coarse);
    ASSERT_TRUE( bool(coarse) );
    coarse->allocateMemory();
    const float sentinel = 0.25f; // the Params plug-in writes 0
    if (coarseLeftRendered) {
        coarse->fill(coarseLeft, sentinel, sentinel, sentinel, sentinel);
        coarse->markForRendered(coarseLeft);
    }
    ASSERT_FALSE( coarse->isComplete() );

    NatronTestPlugin::setCounter("Generator.render", 0);
    NatronTestPlugin::setCounter("Params.render", 0);
    ASSERT_TRUE( bool( renderNode(filterC, level, time, false) ) );
    EXPECT_EQ( 0, NatronTestPlugin::counter("Generator.render") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("Params.render") ); // C only
    EXPECT_TRUE( coarse->isComplete() );
    Image::ReadAccess acc( coarse.get() );
    const float* left = reinterpret_cast<const float*>( acc.pixelAt(coarseBounds.x1, coarseBounds.y1) );
    const float* right = reinterpret_cast<const float*>( acc.pixelAt(coarseBounds.x2 - 1, coarseBounds.y1) );
    ASSERT_TRUE(left && right);
    EXPECT_EQ(coarseLeftRendered ? sentinel : 0.f, left[0]); // kept, or downscaled
    EXPECT_EQ(coarseLeftRendered ? sentinel : 0.f, left[3]);
    EXPECT_EQ(0.f, right[0]); // downscaled from the finer image
}
} // anon namespace

TEST(ViewerDownscale, IncompleteImageAtCoarserScaleIsCompletedFromFinerScale)
{
    checkCoarserImageCompletedFromFinerImage(false, false);
}

TEST(ViewerDownscale, CoarserImageCompletedFromFinerScaleKeepsItsPixels)
{
    checkCoarserImageCompletedFromFinerImage(true, false);
}

TEST(ViewerDownscale, CoarserImageCompletedFromFinerScalePartialElsewhere)
{
    checkCoarserImageCompletedFromFinerImage(true, true);
}

// A cached image at the requested level that lacks pixels that a finer cached image doesn't cover (the finer image was
// rendered over a corner only) is returned as it is: nothing is downscaled, and the node renders the missing pixels.
TEST(ViewerDownscale, CoarserImageLacksPixelsTheFinerImageDoesNotCover)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams }) ) {
        return;
    }
    NatronTest::ScopedMemoryPressure keepAllRAM(eMemoryPressureLevelNormal);
    appPTR->clearAllCaches();
    appPTR->waitForCacheThreads();
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginParams);
    ASSERT_TRUE( bool(node) );
    EffectInstancePtr effect = node->getEffectInstance();
    const ImageKey key( node.get(), 0x2595259525952596ULL, false, 1., ViewIdx(0), 1., false, false, false );
    const RectD rod(0., 0., 201., 101.);
    const ImagePlaneDesc rgba = ImagePlaneDesc::getRGBAComponents();
    // the finer image, rendered over its bottom-left corner only
    const RectI fineBounds(0, 0, 40, 40);
    ImagePtr fine;
    appPTR->getImageOrCreate(key, Image::makeParams(rod, fineBounds, 1., 0, false, rgba, eImageBitDepthFloat,
                                                    eImagePremultiplicationOpaque, eImageFieldingOrderNone,
                                                    eStorageModeRAM), &fine);
    ASSERT_TRUE( bool(fine) );
    fine->allocateMemory();
    fine->fill(fineBounds, 0.5, 0.5, 0.5, 1.);
    fine->markForRendered(fineBounds);
    // the image at level 1, rendered on its left half: the right half is away from the finer image
    const unsigned int level = 1;
    const RectI bounds = rod.toPixelEnclosing(level, 1.);
    const int xMid = (bounds.x1 + bounds.x2) / 2;
    const RectI left(bounds.x1, bounds.y1, xMid, bounds.y2);
    ImagePtr coarse;
    appPTR->getImageOrCreate(key, Image::makeParams(rod, bounds, 1., level, false, rgba, eImageBitDepthFloat,
                                                    eImagePremultiplicationOpaque, eImageFieldingOrderNone,
                                                    eStorageModeRAM), &coarse);
    ASSERT_TRUE( bool(coarse) );
    coarse->allocateMemory();
    const float sentinel = 0.25f;
    coarse->fill(left, sentinel, sentinel, sentinel, sentinel);
    coarse->markForRendered(left);

    ImagePtr image;
    effect->getImageFromCacheAndConvertIfNeeded(true, eStorageModeRAM, key, level, &bounds, &rod, eImageBitDepthFloat,
                                                rgba, EffectInstance::InputImagesMap(), RenderStatsPtr(), &image);
    ASSERT_EQ(coarse, image);
    std::list<RectI> rest;
    image->getRestToRender(bounds, rest);
    RectI missing;
    for (const RectI& r : rest) {
        missing.merge(r);
    }
    EXPECT_EQ( RectI(xMid, bounds.y1, bounds.x2, bounds.y2), missing ); // left for the node to render
    Image::ReadAccess acc( image.get() );
    const float* p = reinterpret_cast<const float*>( acc.pixelAt(bounds.x1, bounds.y1) );
    ASSERT_TRUE(p);
    EXPECT_EQ(sentinel, p[0]); // kept
    appPTR->clearAllCaches();
}

// A DiskCache node rendered at a render scale below 1 uses its image cached on disk at a finer scale if it's already
// cached: EffectInstance::getImageFromCacheAndConvertIfNeeded() downscales it into the DiskCache node's cache (on
// disk), where the next lookup finds it. The lookup is called directly: in background mode the DiskCache node is an
// identity (EffectInstance::isIdentity_public()), so a render of it never reaches its cache.
TEST(ViewerDownscale, DiskCacheImageAtFinerScaleIsDownscaledOnDisk)
{
    appPTR->clearAllCaches();
    appPTR->waitForCacheThreads();
    NatronTest::NodeScope nodes;
    NodePtr diskCache = nodes.create(PLUGINID_NATRON_DISKCACHE);
    ASSERT_TRUE( bool(diskCache) );
    EffectInstancePtr effect = diskCache->getEffectInstance();
    const ImageKey key( diskCache.get(), 0x2595259525952595ULL, false, 1., ViewIdx(0), 1., false, false, false );
    const RectD rod(0., 0., 201., 101.);
    const ImagePlaneDesc rgba = ImagePlaneDesc::getRGBAComponents();
    {
        ImagePtr fine;
        appPTR->getImageOrCreate_diskCache(key, Image::makeParams(rod, 1., 0, false, rgba, eImageBitDepthFloat,
                                                                  eImagePremultiplicationOpaque, eImageFieldingOrderNone,
                                                                  eStorageModeDisk), &fine);
        ASSERT_TRUE( bool(fine) );
        fine->allocateMemory();
        fine->fill(fine->getBounds(), 0.5, 0.5, 0.5, 1.);
        fine->markForRendered( fine->getBounds() );
    }

    for (unsigned int level = 1; level <= 2; ++level) {
        const RectI bounds = rod.toPixelEnclosing(level, 1.);
        ImagePtr image;
        effect->getImageFromCacheAndConvertIfNeeded(true, eStorageModeDisk, key, level, &bounds, &rod, eImageBitDepthFloat,
                                                    rgba, EffectInstance::InputImagesMap(), RenderStatsPtr(), &image);
        ASSERT_TRUE( bool(image) ) << "level " << level;
        EXPECT_EQ( level, image->getMipmapLevel() );
        EXPECT_EQ( eStorageModeDisk, image->getStorageMode() ) << "level " << level;
        EXPECT_TRUE( image->isComplete() ) << "level " << level;
        Image::ReadAccess acc( image.get() );
        const float* p = reinterpret_cast<const float*>( acc.pixelAt(bounds.x2 - 1, bounds.y2 - 1) ); // the edge
        EXPECT_EQ(0.5f, p[0]) << "level " << level;
        EXPECT_EQ(1.f, p[3]) << "level " << level;

        // the next lookup finds it in the disk cache
        std::list<ImagePtr> images;
        ASSERT_TRUE( appPTR->getImage_diskCache(key, &images) );
        bool found = false;
        for (const ImagePtr& cached : images) {
            found = found || ( (cached->getMipmapLevel() == level) && (cached->getStorageMode() == eStorageModeDisk) );
        }
        EXPECT_TRUE(found) << "level " << level;
    }
    appPTR->clearDiskCache();
}

// The progress that a playback reports with each frame it shows (RenderEngine::frameRendered) is the part of the
// Viewer's frame range shown so far, up to 1 at its last frame: the Ordered scheduling of the Viewer counts the
// frames by their position in the range, including the frame just shown
TEST(ViewerPlayback, ProgressIsThePartOfTheRangeShown)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    ASSERT_TRUE( bool(generator) );
    TestViewer viewer(app, generator);
    ASSERT_TRUE( viewer.isValid() );
    viewer.ui().firstFrame = 1;
    viewer.ui().lastFrame = 4;
    RenderEnginePtr engine = viewer.viewer()->getRenderEngine();
    ASSERT_TRUE( bool(engine) );
    const int previousMode = (int)engine->getPlaybackMode();
    engine->setPlaybackMode( (int)ePlaybackModeOnce );
    const SequenceTime previousTime = app->getTimeLine()->currentFrame();
    app->getTimeLine()->seekFrame(1, false, NULL, eTimelineChangeReasonOtherSeek);

    // The signals of the engine are emitted by the scheduler thread of the playback
    struct Progress
    {
        std::mutex mutex;
        std::condition_variable cond;
        std::map<int, double> byFrame;
        int starts = 0; // runs of the playback started: the first one, then its restart
        bool restarted = false; // the main thread restarted the first run
        bool heldUntilRestarted = false; // the first run waited for that restart, without timing out
        bool ended = false; // a run ended, not aborted
    };
    std::shared_ptr<Progress> progress = std::make_shared<Progress>();
    {
        NatronTest::ConnectionGuard c( QObject::connect( engine.get(), &RenderEngine::frameRendered, [progress](int time, double fraction) {
            std::lock_guard<std::mutex> l(progress->mutex);
            progress->byFrame[time] = fraction;
        } ) );
        // A restart of the playback before it displays a frame (a change right after the start, here the refresh
        // below; in the weekly, the queued refresh of the input connection of the viewer did it in a race, #2837)
        // still shows frame 1: the first run waits, before it renders any frame, until the main thread has
        // restarted it
        NatronTest::ConnectionGuard s( QObject::connect( engine.get(), &RenderEngine::renderStarted, [progress](bool) {
            std::unique_lock<std::mutex> l(progress->mutex);
            if (++progress->starts == 1) {
                progress->cond.notify_all();
                progress->heldUntilRestarted = progress->cond.wait_for( l, std::chrono::seconds(10), [&progress] { return progress->restarted; } );
            }
        } ) );
        NatronTest::ConnectionGuard f( QObject::connect( engine.get(), &RenderEngine::renderFinished, [progress](int retCode) {
            std::lock_guard<std::mutex> l(progress->mutex);
            progress->ended = progress->ended || (retCode == 0);
        } ) );
        engine->renderFromCurrentFrame( false, std::vector<ViewIdx>( 1, ViewIdx(0) ), eRenderDirectionForward );
        {
            std::unique_lock<std::mutex> l(progress->mutex);
            EXPECT_TRUE( progress->cond.wait_for( l, std::chrono::seconds(10), [&progress] { return progress->starts > 0; } ) )
                    << "the playback did not start";
        }
        engine->renderCurrentFrame(false, true);
        engine->onCurrentFrameRenderRequestPosted(); // now, while the first run waits
        {
            std::lock_guard<std::mutex> l(progress->mutex);
            progress->restarted = true;
        }
        progress->cond.notify_all();
        // Not isDoingSequentialRender(), which is false between the aborted run and its restart
        const auto ended = [progress] {
            std::lock_guard<std::mutex> l(progress->mutex);
            return progress->ended;
        };
        QElapsedTimer timer;
        timer.start();
        while ( !ended() && (timer.elapsed() < 30000) ) {
            QCoreApplication::processEvents();
            QThread::msleep(1);
        }
        EXPECT_TRUE( ended() ) << "the playback did not end";
        engine->stopPlayback();
    }
    {
        std::lock_guard<std::mutex> l(progress->mutex);
        // else the restart came after the first frame, or never, and the test checks nothing more than a playback
        EXPECT_TRUE(progress->heldUntilRestarted) << "the first run was not restarted while it waited";
        EXPECT_GE(progress->starts, 2) << "the playback was not restarted";
    }
    engine->setPlaybackMode(previousMode);
    app->getTimeLine()->seekFrame(previousTime, false, NULL, eTimelineChangeReasonOtherSeek);

    std::lock_guard<std::mutex> l(progress->mutex);
    // a playback that plays once shows every frame of the range
    EXPECT_EQ( 4u, progress->byFrame.size() ) << "the playback didn't show the four frames";
    for (const std::pair<const int, double>& p : progress->byFrame) {
        EXPECT_DOUBLE_EQ(p.first / 4., p.second) << "frame " << p.first;
    }
}

namespace {
// The frames that a playback of a headless Viewer shows (RenderEngine::frameRendered, emitted by the scheduler thread)
struct ShownFrames
{
    std::mutex mutex;
    std::condition_variable cond;
    std::vector<int> frames;
    bool ended = false; // a run ended, not aborted
    int finished = 0; // the runs that finished, ended or aborted
    // a frame at which the scheduler thread, which emits frameRendered, waits once until the main thread sets
    // released (INT_MIN: none)
    int holdAt = std::numeric_limits<int>::min();
    bool held = false;
    bool released = false;
    bool heldUntilReleased = false; // the wait at holdAt ended with released, not on its timeout
};

// Records the frames shown by engine's playback while it exists
class ShownFramesRecorder
{
public:
    explicit ShownFramesRecorder(const RenderEnginePtr& engine)
        : shown( std::make_shared<ShownFrames>() )
    {
        std::shared_ptr<ShownFrames> s = shown;
        _r.reset( new NatronTest::ConnectionGuard( QObject::connect( engine.get(), &RenderEngine::frameRendered, [s](int time, double) {
            std::unique_lock<std::mutex> l(s->mutex);
            s->frames.push_back(time);
            if ( (time == s->holdAt) && !s->held ) {
                s->held = true;
                s->cond.notify_all();
                s->heldUntilReleased = s->cond.wait_for( l, std::chrono::seconds(10), [&s] { return s->released; } );
            }
        } ) ) );
        _f.reset( new NatronTest::ConnectionGuard( QObject::connect( engine.get(), &RenderEngine::renderFinished, [s](int retCode) {
            std::lock_guard<std::mutex> l(s->mutex);
            s->ended = s->ended || (retCode == 0);
            ++s->finished;
        } ) ) );
    }

    std::vector<int> frames()
    {
        std::lock_guard<std::mutex> l(shown->mutex);

        return shown->frames;
    }

    // Processes the events until the playback ends, or has shown count frames (count > 0); false on a timeout
    bool waitFor(std::size_t count)
    {
        return processEventsUntil([count](const ShownFrames& s) {
            return s.ended || ( (count > 0) && (s.frames.size() >= count) );
        });
    }

    // Processes the events until a run ended or done(the frames shown) is true; false on a timeout
    bool waitForFrames(const std::function<bool(const std::vector<int>&)>& done)
    {
        return processEventsUntil([&done](const ShownFrames& s) { return s.ended || done(s.frames); });
    }

    // Processes the events until the scheduler thread waits at holdAt; false on a timeout
    bool waitForHold()
    {
        return processEventsUntil([](const ShownFrames& s) { return s.held; });
    }

    // Processes the events until count runs have finished (ended or aborted, e.g. by stopPlayback()), so that no frame
    // of them is shown after this recorder is gone; false on a timeout
    bool waitForFinished(int count = 1)
    {
        return processEventsUntil([count](const ShownFrames& s) { return s.finished >= count; });
    }

    int finished()
    {
        std::lock_guard<std::mutex> l(shown->mutex);

        return shown->finished;
    }

    bool heldUntilReleased()
    {
        std::lock_guard<std::mutex> l(shown->mutex);

        return shown->heldUntilReleased;
    }

    std::shared_ptr<ShownFrames> shown;

private:
    // the scheduler thread displays each frame from the main thread's events, which are processed while waiting
    bool processEventsUntil(const std::function<bool(const ShownFrames&)>& done)
    {
        QElapsedTimer timer;
        timer.start();
        for (;;) {
            {
                std::lock_guard<std::mutex> l(shown->mutex);
                if ( done(*shown) ) {
                    return true;
                }
            }
            if (timer.elapsed() > 30000) {
                return false;
            }
            QCoreApplication::processEvents();
            QThread::msleep(1);
        }
    }

    std::unique_ptr<NatronTest::ConnectionGuard> _r, _f;
};
} // anon namespace

// A playback started while the timeline is out of the Viewer's frame range (#2856) starts at the nearest end of the
// range (In before it, Out after it), in either direction, not at the frame of the timeline, then goes on as its
// playback mode does at that end: played once, from after Out forward (or from before In backward) it shows that one
// frame and ends. Before the fix, it showed the timeline's frame first, then went on in the range. Once mode ends;
// Loop and Bounce are stopped after the frames checked.
TEST(ViewerPlayback, StartOutOfTheRangeShowsTheRange)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    ASSERT_TRUE( bool(generator) );
    TestViewer viewer(app, generator);
    ASSERT_TRUE( viewer.isValid() );
    RenderEnginePtr engine = viewer.viewer()->getRenderEngine();
    ASSERT_TRUE( bool(engine) );
    const int previousMode = (int)engine->getPlaybackMode();
    const SequenceTime previousTime = app->getTimeLine()->currentFrame();

    const struct
    {
        const char* name;
        PlaybackModeEnum mode;
        int first, last; // the viewer's range
        int timelineFrame;
        RenderDirectionEnum direction;
        std::vector<int> shown; // all the frames shown (Once), or the first ones
    } cases[] = {
        { "once, forward, before the range", ePlaybackModeOnce, 1, 4, -2, eRenderDirectionForward, { 1, 2, 3, 4 } },
        { "once, forward, after the range", ePlaybackModeOnce, 1, 4, 10, eRenderDirectionForward, { 4 } },
        { "once, backward, before the range", ePlaybackModeOnce, 1, 4, -2, eRenderDirectionBackward, { 1 } },
        { "once, backward, after the range", ePlaybackModeOnce, 1, 4, 10, eRenderDirectionBackward, { 4, 3, 2, 1 } },
        { "once, forward, before a range of one frame", ePlaybackModeOnce, 3, 3, -2, eRenderDirectionForward, { 3 } },
        { "once, backward, after a range of one frame", ePlaybackModeOnce, 3, 3, 10, eRenderDirectionBackward, { 3 } },
        { "loop, forward, after the range", ePlaybackModeLoop, 1, 4, 10, eRenderDirectionForward, { 4, 1, 2, 3, 4 } },
        { "loop, backward, before the range", ePlaybackModeLoop, 1, 4, -2, eRenderDirectionBackward, { 1, 4, 3, 2, 1 } },
        { "bounce, forward, after the range", ePlaybackModeBounce, 1, 4, 10, eRenderDirectionForward, { 4, 3, 2, 1, 2 } },
        { "bounce, backward, before the range", ePlaybackModeBounce, 1, 4, -2, eRenderDirectionBackward, { 1, 2, 3, 4, 3 } },
    };
    for (const auto& c : cases) {
        viewer.ui().firstFrame = c.first;
        viewer.ui().lastFrame = c.last;
        engine->setPlaybackMode( (int)c.mode );
        app->getTimeLine()->seekFrame(c.timelineFrame, false, NULL, eTimelineChangeReasonOtherSeek);
        std::vector<int> shown;
        {
            ShownFramesRecorder recorder(engine);
            engine->renderFromCurrentFrame( false, std::vector<ViewIdx>( 1, ViewIdx(0) ), c.direction );
            const bool once = (c.mode == ePlaybackModeOnce);
            EXPECT_TRUE( recorder.waitFor(once ? 0 : c.shown.size()) ) << c.name << ": the playback did not end";
            engine->stopPlayback();
            EXPECT_TRUE( recorder.waitForFinished() ) << c.name << ": the playback did not finish";
            shown = recorder.frames();
            if (!once) {
                shown.resize( std::min( shown.size(), c.shown.size() ) );
            }
        }
        EXPECT_EQ(c.shown, shown) << c.name;
        if (c.mode == ePlaybackModeOnce) {
            // the timeline follows the playback into the range, to the last frame shown
            EXPECT_EQ( c.shown.back(), (int)app->getTimeLine()->currentFrame() ) << c.name;
        }
    }
    engine->setPlaybackMode(previousMode);
    app->getTimeLine()->seekFrame(previousTime, false, NULL, eTimelineChangeReasonOtherSeek);
}

// The restarts of a playback (RenderEngine::renderCurrentFrame() during the playback, as a seek or a parameter change
// does) and the viewer's range (#2856):
// - a seek out of the range during the playback shows the frame sought (it is not moved into the range, which only a
//   start does), then the playback goes on as from that frame: past the end in the direction of the playback, in Once
//   mode, it ends; before it, the playback goes on from that end itself, not one frame past it. A seek goes on in
//   the direction the playback was going after the frame displayed: a bounce that has turned around goes on the
//   new way;
// - after the In or Out point moved during the playback, leaving the frame displayed out of the range, a restart goes
//   on from the nearest end of the range, as a start does: in Once mode, if that end is the last one in the direction
//   of the playback, it shows that frame and ends, else it plays the range on;
// - a restart before the first frame of a start out of the range is shown (a parameter change at once, the timeline
//   still where the start found it) starts at the nearest end of the range too, as the start does.
// The first run waits at a frame shown until the main thread has changed the timeline or the range and restarted it.
TEST(ViewerPlayback, RestartAndTheRange)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    ASSERT_TRUE( bool(generator) );
    TestViewer viewer(app, generator);
    ASSERT_TRUE( viewer.isValid() );
    RenderEnginePtr engine = viewer.viewer()->getRenderEngine();
    ASSERT_TRUE( bool(engine) );
    const int previousMode = (int)engine->getPlaybackMode();
    const SequenceTime previousTime = app->getTimeLine()->currentFrame();

    const int none = std::numeric_limits<int>::min();
    const struct
    {
        const char* name;
        PlaybackModeEnum mode;
        RenderDirectionEnum direction; // the playback starts in the range 1-4, at 1 forward, at 4 backward
        int holdAt; // the frame shown when the main thread changes the timeline or the range
        int seekTo; // the frame sought then, or none
        int newFirst, newLast; // the In and Out points set then
        std::vector<int> shown; // all the frames shown (Once), or the first ones
    } cases[] = {
        // 1 and 2 shown, then a seek to 10 (Once, forward: it ends there). A seek is not moved into the range (only a
        // start is)
        { "once, forward, seek after", ePlaybackModeOnce, eRenderDirectionForward, 2, 10, 1, 4, { 1, 2, 10 } },
        // a seek to -2, then on from 1, the In point itself, not from 2
        { "once, forward, seek before", ePlaybackModeOnce, eRenderDirectionForward, 2, -2, 1, 4, { 1, 2, -2, 1, 2, 3, 4 } },
        // a seek to 10 playing backward, then on from 4, the Out point itself, not from 3
        { "once, backward, seek after", ePlaybackModeOnce, eRenderDirectionBackward, 3, 10, 1, 4, { 4, 3, 10, 4, 3, 2, 1 } },
        // a seek to 10: the bounce turns at 4, the Out point itself, not at 3
        { "bounce, forward, seek after", ePlaybackModeBounce, eRenderDirectionForward, 2, 10, 1, 4, { 1, 2, 10, 4, 3, 2 } },
        // a seek to -2 in a loop, then on from 1, the In point itself, not from 2
        { "loop, forward, seek before", ePlaybackModeLoop, eRenderDirectionForward, 2, -2, 1, 4, { 1, 2, -2, 1, 2, 3 } },
        // a seek to 10 in a backward loop, then on from 4, the Out point itself, not from 3
        { "loop, backward, seek after", ePlaybackModeLoop, eRenderDirectionBackward, 3, 10, 1, 4, { 4, 3, 10, 4, 3, 2 } },
        // a seek to -2 in a backward bounce: it turns at 1, the In point itself, not at 2
        { "bounce, backward, seek before", ePlaybackModeBounce, eRenderDirectionBackward, 3, -2, 1, 4, { 4, 3, -2, 1, 2, 3 } },
        // the Out point moved to 2 while frame 3 is shown: on from 2, the nearest end, which ends a forward playback
        // played once
        { "once, forward, Out moved before", ePlaybackModeOnce, eRenderDirectionForward, 3, none, 1, 2, { 1, 2, 3, 2 } },
        // the Out point moved to 2 while frame 3 is shown: on from 2, the nearest end, through the rest of the range
        { "once, backward, Out moved before", ePlaybackModeOnce, eRenderDirectionBackward, 3, none, 1, 2, { 4, 3, 2, 1 } },
        // the In point moved to 3 while frame 2 is shown: on from 3, the nearest end, which ends a backward playback
        // played once
        { "once, backward, In moved after", ePlaybackModeOnce, eRenderDirectionBackward, 2, none, 3, 4, { 4, 3, 2, 3 } },
        // the In point moved to 3 while frame 2 is shown: on from 3, the nearest end, through the rest of the range
        { "once, forward, In moved after", ePlaybackModeOnce, eRenderDirectionForward, 2, none, 3, 4, { 1, 2, 3, 4 } },
        // the Out point moved to 2 while frame 3 is shown: on from 2, the nearest end, then the loop goes on at 1
        { "loop, forward, Out moved before", ePlaybackModeLoop, eRenderDirectionForward, 3, none, 1, 2, { 1, 2, 3, 2, 1, 2 } },
        // the Out point moved to 3 while frame 4 is shown: on from 3, the nearest end, where the bounce turns
        { "bounce, forward, Out moved before", ePlaybackModeBounce, eRenderDirectionForward, 4, none, 1, 3, { 1, 2, 3, 4, 3, 2, 1 } },
        // a seek to 3 while frame 1 is shown, in a bounce started backward that turns there: on forward from 3, the way
        // the bounce goes after 1, not backward, the way it started
        { "bounce, backward, seek, turned", ePlaybackModeBounce, eRenderDirectionBackward, 1, 3, 1, 4, { 4, 3, 2, 1, 3, 4, 3 } },
    };
    for (const auto& c : cases) {
        const bool forward = (c.direction == eRenderDirectionForward);
        const bool once = (c.mode == ePlaybackModeOnce);
        engine->setPlaybackMode( (int)c.mode );
        viewer.ui().firstFrame = 1;
        viewer.ui().lastFrame = 4;
        app->getTimeLine()->seekFrame(forward ? 1 : 4, false, NULL, eTimelineChangeReasonOtherSeek);
        std::vector<int> shown;
        {
            ShownFramesRecorder recorder(engine);
            recorder.shown->holdAt = c.holdAt;
            engine->renderFromCurrentFrame( false, std::vector<ViewIdx>( 1, ViewIdx(0) ), c.direction );
            // the main thread processes its events meanwhile: the viewer shows each frame from them
            EXPECT_TRUE( recorder.waitForHold() ) << c.name << ": frame " << c.holdAt << " was not shown";
            viewer.ui().firstFrame = c.newFirst;
            viewer.ui().lastFrame = c.newLast;
            if (c.seekTo != none) {
                app->getTimeLine()->seekFrame(c.seekTo, false, NULL, eTimelineChangeReasonOtherSeek);
            }
            engine->renderCurrentFrame(false, true);
            engine->onCurrentFrameRenderRequestPosted(); // now, while the first run waits
            {
                std::lock_guard<std::mutex> l(recorder.shown->mutex);
                recorder.shown->released = true;
            }
            recorder.shown->cond.notify_all();
            // the restarted run ends (Once), or has shown the frames checked
            EXPECT_TRUE( recorder.waitFor(once ? 0 : c.shown.size()) ) << c.name << ": the playback did not end";
            EXPECT_TRUE( recorder.heldUntilReleased() ) << c.name << ": the hold at frame " << c.holdAt << " timed out";
            // the restarted run, if it goes on, is stopped, and finished before the recorder is gone
            const int finished = recorder.finished();
            engine->stopPlayback();
            if (!once) {
                EXPECT_TRUE( recorder.waitForFinished(finished + 1) ) << c.name << ": the playback did not finish";
            }
            shown = recorder.frames();
            if (!once) {
                shown.resize( std::min( shown.size(), c.shown.size() ) );
            }
        }
        EXPECT_EQ(c.shown, shown) << c.name;
    }
    engine->setPlaybackMode( (int)ePlaybackModeOnce );
    {
        // range 1-4, started forward from 10 and restarted before any frame is shown: the headless viewer shows each
        // frame from the main thread's events, which are not processed until the restart. The restart waits until the
        // start runs (a start still queued would make it return early, rendering nothing new). It exercises the
        // restart path only when the start's first frame is not yet waiting to be shown; if it is, the start shows
        // it, and the case expects the same frames without exercising that path
        viewer.ui().firstFrame = 1;
        viewer.ui().lastFrame = 4;
        app->getTimeLine()->seekFrame(10, false, NULL, eTimelineChangeReasonOtherSeek);
        std::vector<int> shown;
        {
            ShownFramesRecorder recorder(engine);
            engine->renderFromCurrentFrame( false, std::vector<ViewIdx>( 1, ViewIdx(0) ), eRenderDirectionForward );
            QElapsedTimer timer;
            timer.start();
            while ( !engine->isDoingSequentialRender() && (timer.elapsed() < 10000) ) {
                QThread::msleep(1);
            }
            EXPECT_TRUE( engine->isDoingSequentialRender() ) << "restart before the first frame: the start did not run";
            engine->renderCurrentFrame(false, true);
            engine->onCurrentFrameRenderRequestPosted();
            EXPECT_TRUE( recorder.waitFor(0) ) << "restart before the first frame: the playback did not end";
            engine->stopPlayback();
            EXPECT_TRUE( recorder.waitForFinished() ) << "restart before the first frame: the playback did not finish";
            shown = recorder.frames();
        }
        // the nearest end, 4, once
        EXPECT_EQ( std::vector<int>({ 4 }), shown ) << "restart before the first frame";
    }
    engine->setPlaybackMode(previousMode);
    app->getTimeLine()->seekFrame(previousTime, false, NULL, eTimelineChangeReasonOtherSeek);
}

// The end of a playback played once turns the auto-restart off, after it has reported that end (renderFinished); a
// playback started or restarted in between keeps its auto-restart: a seek or a parameter change during it restarts it.
// Before the fix, the end turned off the auto-restart of the playback that came after it, whose seeks and changes then
// restarted nothing: ViewerPlayback.RestartAndTheRange failed now and then on it, since each of its cases starts the
// next playback as soon as the previous one reports its end
// (https://github.com/NatronGitHub/Natron/actions/runs/52487664242). The first playback, of the frames 1 and 2, is held
// in the report of its end while the main thread starts a new playback, or restarts the playback (a seek to 1, as
// RenderEngine::renderCurrentFrame() does it for a seek or a parameter change); the new run is then held at frame 1,
// after the end of the first run has turned the auto-restart off or not. In a third case the end turns it off while
// the start is under way: the start turns auto-restart on and counts itself in one step, before the scheduler seeks the
// timeline to its first frame (frameChanged, from that start, on the main thread), where the first run is let go and
// given the time to end. A restart checks and counts in one step too, with no signal in between to test it.
TEST(ViewerPlayback, AutoRestartOfAPlaybackStartedAsAOncePlaybackEnds)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    ASSERT_TRUE( bool(generator) );
    TestViewer viewer(app, generator);
    ASSERT_TRUE( viewer.isValid() );
    RenderEnginePtr engine = viewer.viewer()->getRenderEngine();
    ASSERT_TRUE( bool(engine) );
    // restores the playback mode and the timeline of the shared app, also after a failure
    struct PlaybackStateScope
    {
        RenderEnginePtr engine;
        TimeLinePtr timeline;
        int mode;
        SequenceTime time;
        ~PlaybackStateScope()
        {
            engine->setPlaybackMode(mode);
            timeline->seekFrame(time, false, NULL, eTimelineChangeReasonOtherSeek);
        }
    } restore { engine, app->getTimeLine(), (int)engine->getPlaybackMode(), app->getTimeLine()->currentFrame() };
    engine->setPlaybackMode( (int)ePlaybackModeOnce );
    viewer.ui().firstFrame = 1;
    viewer.ui().lastFrame = 2;
    const std::vector<ViewIdx> views( 1, ViewIdx(0) );

    enum CaseEnum
    {
        eCaseStart, // a start while the end is held
        eCaseRestart, // a restart while the end is held
        eCaseEndDuringTheStart, // the end let go during a start
    };
    for (const CaseEnum c : { eCaseStart, eCaseRestart, eCaseEndDuringTheStart }) {
        const char* const name = (c == eCaseStart) ? "a start as the playback ends" :
                                 (c == eCaseRestart) ? "a restart as the playback ends" : "the end during a start";
        app->getTimeLine()->seekFrame(1, false, NULL, eTimelineChangeReasonOtherSeek);
        {
            ShownFramesRecorder recorder(engine);
            // holds the scheduler thread in the renderFinished of the first run, the one that reports the end after
            // frame 2 was shown (a direct connection: the slot runs in the thread that emits; another renderFinished,
            // e.g. the abort of this run by a restart from the seek's refresh, still queued, is let through), until the
            // main thread has started the next playback
            struct EndHold
            {
                std::mutex mutex;
                std::condition_variable cond;
                bool held = false;
                bool released = false;
            };
            std::shared_ptr<EndHold> hold = std::make_shared<EndHold>();
            std::shared_ptr<ShownFrames> shown = recorder.shown;
            const auto holdTheEnd = [hold, shown](int) {
                bool afterFrame2;
                {
                    std::lock_guard<std::mutex> l(shown->mutex);
                    afterFrame2 = !shown->frames.empty() && (shown->frames.back() == 2);
                }
                std::unique_lock<std::mutex> l(hold->mutex);
                if ( afterFrame2 && !hold->held ) {
                    hold->held = true;
                    hold->cond.wait_for( l, std::chrono::seconds(30), [&hold] { return hold->released; } );
                }
            };
            NatronTest::ConnectionGuard h( QObject::connect(engine.get(), &RenderEngine::renderFinished, holdTheEnd) );
            const auto release = [hold]() {
                {
                    std::lock_guard<std::mutex> l(hold->mutex);
                    hold->released = true;
                }
                hold->cond.notify_all();
            };
            engine->renderFromCurrentFrame(false, views, eRenderDirectionForward);
            QElapsedTimer timer;
            timer.start();
            bool held = false;
            while ( !held && (timer.elapsed() < 30000) ) {
                QCoreApplication::processEvents();
                QThread::msleep(1);
                std::lock_guard<std::mutex> l(hold->mutex);
                held = hold->held;
            }
            if (!held) {
                release();
                engine->stopPlayback();
                FAIL() << name << ": the first playback did not end";
            }
            EXPECT_EQ( std::vector<int>({ 1, 2 }), recorder.frames() ) << name;
            {
                std::lock_guard<std::mutex> l(recorder.shown->mutex);
                recorder.shown->holdAt = 1;
            }
            if (c == eCaseEndDuringTheStart) {
                // the timeline shows frame 2, where the first run ended: the start seeks it to 1, its first frame.
                // There the first run is let go, and has 500 ms to turn the auto-restart off (it does at once if it
                // may)
                RenderEngine* const e = engine.get();
                // main thread only: the slot runs in the start's call, on the main thread
                std::shared_ptr<bool> letGo = std::make_shared<bool>(false);
                const auto letTheEndGo = [release, e, letGo](SequenceTime, int) {
                    *letGo = true;
                    release();
                    QElapsedTimer t;
                    t.start();
                    while ( e->isPlaybackAutoRestartEnabled() && (t.elapsed() < 500) ) {
                        QThread::msleep(1);
                    }
                };
                TimeLine* const timeline = app->getTimeLine().get();
                NatronTest::ConnectionGuard f( QObject::connect(timeline, &TimeLine::frameChanged, letTheEndGo) );
                engine->renderFrameRange(false, false, 1, 2, 1, views, eRenderDirectionForward);
                EXPECT_TRUE(*letGo) << name << ": the start did not seek the timeline, so the end was not let go";
            } else {
                app->getTimeLine()->seekFrame(1, false, NULL, eTimelineChangeReasonOtherSeek);
                if (c == eCaseRestart) {
                    // the first run, still active, is aborted and restarted (its end has already read that it was not
                    // aborted)
                    engine->renderCurrentFrame(false, true);
                    engine->onCurrentFrameRenderRequestPosted();
                } else {
                    engine->renderFromCurrentFrame(false, views, eRenderDirectionForward);
                }
            }
            release();
            // the new run shows frame 1, once the first run has ended
            EXPECT_TRUE( recorder.waitForHold() ) << name << ": the new playback did not show frame 1";
            EXPECT_TRUE( engine->isPlaybackAutoRestartEnabled() )
                    << name << ": the end of the playback played once turned off the auto-restart of the next one";
            const int finished = recorder.finished();
            {
                std::lock_guard<std::mutex> l(recorder.shown->mutex);
                recorder.shown->released = true;
            }
            recorder.shown->cond.notify_all();
            engine->stopPlayback();
            EXPECT_TRUE( recorder.waitForFinished(finished + 1) ) << name << ": the new playback did not finish";
        }
    }
}

namespace {
// The frames of shown from the last one before J, the frame at index atJ, without the repeats (the backward start shows
// the frame displayed when J came), and without the frames that the forward playback had already requested when J
// came, however many: from the last frame before the first backward step in the Viewer's range 3-8
std::vector<int>
framesFromTheBackwardStart(const std::vector<int>& shown,
                           std::size_t atJ)
{
    std::vector<int> sinceJ;

    for (std::size_t j = (atJ > 0 ? atJ - 1 : 0); j < shown.size(); ++j) {
        if ( sinceJ.empty() || (sinceJ.back() != shown[j]) ) {
            sinceJ.push_back(shown[j]);
        }
    }
    std::size_t firstBackward = 0;
    while ( (firstBackward + 1 < sinceJ.size()) &&
            (sinceJ[firstBackward + 1] == ( (sinceJ[firstBackward] >= 8) ? 3 : sinceJ[firstBackward] + 1 )) ) {
        ++firstBackward;
    }

    return std::vector<int>( sinceJ.begin() + firstBackward, sinceJ.end() );
}
} // anon namespace

// J (play backward) during a forward playback, as ViewerTab::startBackward() does it (stopPlayback(), then a backward
// start, queued while the forward playback is being aborted), with a parameter change right after it (#2452): the
// playback goes on backward, frame after frame, in a loop through the Viewer's range 3-8, at the pace of the frame
// rate, and doesn't stall. Repeated, since the parameter change may come while the start is queued, while it starts,
// or once it has shown a frame; with a pause of a few milliseconds between J and the change in some iterations.
TEST(ViewerPlayback, BackwardStartWithAParameterChangeGoesOn)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginParams }) ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr params = nodes.create(kNatronTestPluginParams);
    ASSERT_TRUE(generator && params);
    ASSERT_TRUE( params->connectInput(generator, 0) );
    KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>( params->getKnobByName("doubleFrom") );
    ASSERT_TRUE( bool(knob) );
    TestViewer viewer(app, params);
    ASSERT_TRUE( viewer.isValid() );
    viewer.ui().firstFrame = 3;
    viewer.ui().lastFrame = 8;
    RenderEnginePtr engine = viewer.viewer()->getRenderEngine();
    ASSERT_TRUE( bool(engine) );
    const int previousMode = (int)engine->getPlaybackMode();
    const double previousFps = engine->getDesiredFPS();
    const SequenceTime previousTime = app->getTimeLine()->currentFrame();
    engine->setPlaybackMode( (int)ePlaybackModeLoop );
    engine->setDesiredFPS(25.);
    const std::vector<ViewIdx> views( 1, ViewIdx(0) );
    const char* iterations = std::getenv("NATRON_TEST_BACKWARD_RESTART_ITERATIONS");
    const int count = iterations ? std::atoi(iterations) : 8;
    for (int i = 0; i < count; ++i) {
        app->getTimeLine()->seekFrame(3, false, NULL, eTimelineChangeReasonOtherSeek);
        std::vector<int> shown;
        std::size_t atJ = 0;
        bool goesOn = false;
        {
            ShownFramesRecorder recorder(engine);
            engine->renderFromCurrentFrame(false, views, eRenderDirectionForward);
            // the forward playback shows 3 frames, from 3: 3, 4, 5
            EXPECT_TRUE( recorder.waitFor(3) ) << "iteration " << i << ": the forward playback did not show 3 frames";
            // J
            engine->stopPlayback();
            engine->renderFromCurrentFrame(false, views, eRenderDirectionBackward);
            atJ = recorder.frames().size();
            if (i % 3 == 1) {
                QThread::msleep(i % 7);
            } else if (i % 3 == 2) {
                QCoreApplication::processEvents();
            }
            // the parameter change: an abort, then a render of the current frame, posted
            knob->setValue( 0.5 + 0.01 * (i + 1) );
            // 5 frames after the first backward step, however many frames of the forward playback came first
            goesOn = recorder.waitForFrames([atJ](const std::vector<int>& frames) {
                return framesFromTheBackwardStart(frames, atJ).size() >= 6;
            });
            const int finished = recorder.finished();
            engine->stopPlayback();
            EXPECT_TRUE( recorder.waitForFinished(finished + 1) ) << "iteration " << i << ": the playback did not finish";
            shown = recorder.frames();
        }
        const std::vector<int> backward = framesFromTheBackwardStart(shown, atJ);
        std::string text;
        for (int f : shown) {
            text += std::to_string(f) + " ";
        }
        EXPECT_TRUE(goesOn) << "iteration " << i << ": the backward playback stalled, frames shown: " << text << "(J after " << atJ << ")";
        EXPECT_GE( backward.size(), 6u ) << "iteration " << i << ": frames shown: " << text << "(J after " << atJ << ")";
        for (std::size_t j = 1; j < backward.size(); ++j) {
            const int expected = (backward[j - 1] <= 3) ? 8 : backward[j - 1] - 1;
            EXPECT_EQ(expected, backward[j]) << "iteration " << i << ": not backward at " << j << ", frames shown: " << text << "(J after " << atJ << ")";
        }
    }
    engine->setPlaybackMode(previousMode);
    engine->setDesiredFPS(previousFps);
    app->getTimeLine()->seekFrame(previousTime, false, NULL, eTimelineChangeReasonOtherSeek);
}

// A Viewer's render engine destroyed while it plays and renders the current frame, with no quitEngine() first:
// both of its schedulers run (the playback, ViewerDisplayScheduler, and the current-frame renders,
// ViewerCurrentFrameRequestScheduler, on the global thread pool and on its backup thread), and each stops its threads
// in its own destructor, the current-frame threads before either scheduler is deleted (#2754). Their threads wait for
// the main thread to show their frames while the main thread, in ~RenderEngine(), waits for them: the destructor drops
// those requests (#3025). The engine is a second engine of the Viewer, destroyed once a frame has been shown, so that
// its threads run.
TEST(ViewerPlayback, EngineDestroyedWhilePlayingAndRenderingTheCurrentFrame)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    ASSERT_TRUE( bool(generator) );
    TestViewer viewer(app, generator);
    ASSERT_TRUE( viewer.isValid() );
    viewer.ui().firstFrame = 1;
    viewer.ui().lastFrame = 100;
    OutputEffectInstancePtr output = std::dynamic_pointer_cast<OutputEffectInstance>( viewer.viewer()->getNode()->getEffectInstance() );
    ASSERT_TRUE( bool(output) );
    const SequenceTime previousTime = app->getTimeLine()->currentFrame();
    for (int i = 0; i < 5; ++i) {
        app->getTimeLine()->seekFrame(1, false, NULL, eTimelineChangeReasonOtherSeek);
        std::unique_ptr<RenderEngine> engine( new ViewerRenderEngine(output) );
        engine->setPlaybackMode( (int)ePlaybackModeLoop );
        // emitted by the playback's scheduler thread when it shows a frame: the threads run when it is
        std::shared_ptr<std::atomic<int> > shown = std::make_shared<std::atomic<int> >(0);
        QObject::connect( engine.get(), &RenderEngine::frameRendered, [shown](int, double) {
            ++*shown;
        } );
        engine->renderFromCurrentFrame( false, std::vector<ViewIdx>( 1, ViewIdx(0) ), eRenderDirectionForward );
        engine->renderCurrentFrameNotAsPlayback(false, true);
        QElapsedTimer timer;
        timer.start();
        while ( (*shown == 0) && (timer.elapsed() < 30000) ) {
            QCoreApplication::processEvents();
            QThread::msleep(1);
        }
        ASSERT_LT( 0, shown->load() ) << "no frame shown (iteration " << i << ")";
        // current-frame renders on the global thread pool, still running when the engine is destroyed
        for (int j = 0; j < 4; ++j) {
            engine->renderCurrentFrameNotAsPlayback(false, true);
        }
        NatronTest::Watchdog watchdog("ViewerPlayback.EngineDestroyedWhilePlayingAndRenderingTheCurrentFrame: ~RenderEngine()");
        engine.reset(); // also disconnects frameRendered
    }
    app->getTimeLine()->seekFrame(previousTime, false, NULL, eTimelineChangeReasonOtherSeek);
}

namespace {
// Generator -> OverlayDrag, whose render takes 1.5 s, -> Viewer: the Viewer's current-frame render is still in
// OverlayDrag's render while the test quits the Viewer's render engine
class SlowCurrentFrame
{
public:
    explicit SlowCurrentFrame(const AppInstancePtr& app)
        : generator( nodes.create(kNatronTestPluginGenerator) )
        , slow( nodes.create(kNatronTestPluginOverlayDrag) )
    {
        if (!generator || !slow) {
            return;
        }
        slow->connectInput(generator, 0);
        KnobIntPtr delay = std::dynamic_pointer_cast<KnobInt>( slow->getKnobByName("delay") );
        if (delay) {
            delay->setValue(1500);
        }
        viewer.reset( new TestViewer(app, slow) );
    }

    SlowCurrentFrame(const SlowCurrentFrame&) = delete;
    SlowCurrentFrame& operator=(const SlowCurrentFrame&) = delete;

    ~SlowCurrentFrame()
    {
        // the renders of a failed test end first: OverlayDrag is destroyed with the nodes
        waitWhileRendering();
        viewer.reset();
    }

    bool isValid() const { return viewer && viewer->isValid(); }

    RenderEnginePtr engine() const
    {
        OutputEffectInstancePtr output = std::dynamic_pointer_cast<OutputEffectInstance>( viewer->viewer()->getNode()->getEffectInstance() );

        return output ? output->getRenderEngine() : RenderEnginePtr();
    }

    // a Viewer render of the current frame, once it is in OverlayDrag's render (false if it didn't get there)
    bool startRender()
    {
        engine()->renderCurrentFrameNotAsPlayback(false, true);

        return waitFor([this]() { return slow->isNodeRendering(); });
    }

    // false if pred is still false after 10 s. Without processEvents, no event can ask for a render meanwhile.
    static bool waitFor(const std::function<bool()>& pred,
                        bool processEvents = true)
    {
        QElapsedTimer timer;
        timer.start();
        while ( !pred() && (timer.elapsed() < 10000) ) {
            if (processEvents) {
                QCoreApplication::processEvents();
            }
            QThread::msleep(1);
        }

        return pred();
    }

    void waitWhileRendering()
    {
        waitFor([this]() { return !slow || !slow->isNodeRendering(); });
    }

    NatronTest::NodeScope nodes;
    NodePtr generator;
    NodePtr slow;
    std::unique_ptr<TestViewer> viewer;
};
} // anon namespace

// The non-blocking quit of natron.quit() and of the end of a script (RenderEngine::quitEngine(true), through
// Node::quitAnyProcessing_non_blocking()) stops the Viewer's current-frame scheduler thread at once, while its render
// on the global thread pool (or its backup thread) goes on. Until that render ends, the engine has threads alive:
// otherwise Node::areAllProcessingThreadsQuit() let the Viewer node be destroyed without waiting for it.
TEST(ViewerPlayback, CurrentFrameRenderKeepsTheEngineAliveAfterTheQuit)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginOverlayDrag }) ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    SlowCurrentFrame graph(app);
    ASSERT_TRUE( graph.isValid() );
    RenderEnginePtr engine = graph.engine();
    ASSERT_TRUE( bool(engine) );
    ASSERT_TRUE( graph.startRender() ) << "the Viewer's render did not reach OverlayDrag's render";

    engine->quitEngine(true);
    // Until the render ends, the engine has threads alive. The wait processes no events: only the main thread, which
    // runs it, starts renders (renderCurrentFrame()), and the quit allows restarts, which would keep the scheduler
    // thread alive (idle) after the render.
    bool renderWithoutThreads = false;
    EXPECT_TRUE( SlowCurrentFrame::waitFor([&engine, &graph, &renderWithoutThreads]() {
        const bool alive = engine->hasThreadsAlive();
        const bool rendering = graph.slow->isNodeRendering();
        if (rendering && !alive) {
            renderWithoutThreads = true;
        }

        return !rendering;
    }, false) ) << "the render did not end";
    EXPECT_FALSE(renderWithoutThreads) << "the engine had no threads alive while its render ran";
}

// After that quit, the blocking quit that does not allow restarts (Node::quitAnyProcessing_blocking(false), when the
// project closes or the node is destroyed) found the scheduler thread stopped: it neither stopped the restarts
// (GenericSchedulerThread::quitThread()) nor did renderCurrentFrame() check that its request was refused. A render
// asked for then (e.g. by a parameter change while the project closes) started on the global thread pool, after the
// waits for the renders.
TEST(ViewerPlayback, NoCurrentFrameRenderAfterTheQuitWithoutRestarts)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginOverlayDrag }) ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    SlowCurrentFrame graph(app);
    ASSERT_TRUE( graph.isValid() );
    RenderEnginePtr engine = graph.engine();
    ASSERT_TRUE( bool(engine) );
    ASSERT_TRUE( graph.startRender() ) << "the Viewer's render did not reach OverlayDrag's render";

    // as at exit: the quit that allows restarts, then the blocking one that doesn't
    engine->quitEngine(true);
    {
        NatronTest::Watchdog watchdog("ViewerPlayback.NoCurrentFrameRenderAfterTheQuitWithoutRestarts: the first wait");
        engine->waitForEngineToQuit_enforce_blocking();
    }
    ASSERT_FALSE( engine->hasThreadsAlive() );
    engine->quitEngine(false);
    {
        NatronTest::Watchdog watchdog("ViewerPlayback.NoCurrentFrameRenderAfterTheQuitWithoutRestarts: the second wait");
        engine->waitForEngineToQuit_enforce_blocking();
    }

    // a new value, so that the render is not the cached image of the first one
    KnobIntPtr delay = std::dynamic_pointer_cast<KnobInt>( graph.slow->getKnobByName("delay") );
    ASSERT_TRUE( bool(delay) );
    delay->setValue(1600);
    engine->renderCurrentFrameNotAsPlayback(false, true);
    EXPECT_FALSE( graph.slow->isNodeRendering() ) << "a render started after the quit without restarts";
    EXPECT_FALSE( engine->hasThreadsAlive() ) << "a thread started after the quit without restarts";
}

namespace {
#define kGILWaitSource "net.natron.test.GILWaitSource"

// The number of render threads of the preferences (Settings::getNumberOfThreads()) during the test, restored at its end
class NumberOfThreads
{
public:
    explicit NumberOfThreads(int n)
        : _previous( appPTR->getCurrentSettings()->getNumberOfThreads() )
    {
        appPTR->getCurrentSettings()->setNumberOfThreads(n);
    }

    NumberOfThreads(const NumberOfThreads&) = delete;
    NumberOfThreads& operator=(const NumberOfThreads&) = delete;

    ~NumberOfThreads()
    {
        appPTR->getCurrentSettings()->setNumberOfThreads(_previous);
    }

private:
    const int _previous;
};

// Destroys a node at the end of the test, also when an ASSERT_* returns early, so that no node with a Python expression
// stays in the shared project (E.19)
class DestroyedAtEnd
{
public:
    explicit DestroyedAtEnd(const NodePtr& node)
        : _node(node)
    {
    }

    DestroyedAtEnd(const DestroyedAtEnd&) = delete;
    DestroyedAtEnd& operator=(const DestroyedAtEnd&) = delete;

    ~DestroyedAtEnd()
    {
        if (_node) {
            _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        }
    }

private:
    const NodePtr _node;
};
} // anon namespace

// RenderEngine::onCurrentFrameRenderRequestPosted() renders the posted requests of the current frame. A call nested in
// one of these renders (a render on the main thread that serves the events, or RotoContext::evaluateNeatStrokeRender(),
// which calls it from a pen-up) renders the requests left, and none is rendered twice. The request being rendered was
// still in the queue: the nested call rendered it again and emptied the queue, and the outer call then popped an empty
// list. Here the nested call comes from the stats of the first render, which multi-threading off reports on the main
// thread, inside the outer call.
TEST(ViewerPlayback, NestedCurrentFrameRequestsRenderEachRequestOnce)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    NodePtr source = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    ASSERT_TRUE( bool(source) );
    DestroyedAtEnd destroySource(source);
    TestViewer viewer(app, source);
    ASSERT_TRUE( viewer.isValid() );
    RenderEnginePtr engine = viewer.viewer()->getRenderEngine();
    ASSERT_TRUE( bool(engine) );
    NumberOfThreads noMultiThreading(-1);

    int statsRenders = 0; // the renders of the request with stats
    bool nested = false;
    NatronTest::ConnectionGuard c( QObject::connect( viewer.viewer(), &ViewerInstance::renderStatsAvailable, [&]() {
        ++statsRenders;
        if (!nested) {
            nested = true;
            engine->onCurrentFrameRenderRequestPosted();
        }
    } ) );
    // two requests that are not merged: with stats, then without them
    engine->renderCurrentFrame(true, true);
    engine->renderCurrentFrame(false, false);
    engine->onCurrentFrameRenderRequestPosted();
    EXPECT_TRUE(nested) << "the request with stats reported none";
    EXPECT_EQ(1, statsRenders) << "the request with stats was rendered again by the nested call";
    // the posted signals find nothing left to render
    QCoreApplication::processEvents();
    EXPECT_EQ(1, statsRenders);
}

// With multi-threading off (-1 render threads in the preferences; 0 is the automatic number), the Viewer renders the
// current frame on the main thread (ViewerCurrentFrameRequestScheduler::renderCurrentFrame()), which holds the Python
// GIL when a script triggered the render. Another thread renders the Viewer's input, an InstanceSafe plug-in, at another frame: it holds the input's
// render lock and needs the GIL to read a parameter with a Python expression (net.natron.test.GILWaitSource, see
// Tests/OfxTestPlugin/NatronTestPluginGILWait.cpp). The Viewer's render waits for that lock: it held the GIL
// meanwhile, and both threads waited for each other (#2700). The watchdog ends the test program after 60 s.
TEST(ViewerPlayback, CurrentFrameRenderedOnTheMainThreadLetsOtherThreadsTakeTheGIL)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kGILWaitSource }) ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    NodePtr source = NatronTestPlugin::createNode(kGILWaitSource);
    ASSERT_TRUE( bool(source) );
    DestroyedAtEnd destroySource(source);
    KnobDoublePtr value = std::dynamic_pointer_cast<KnobDouble>( source->getKnobByName("value") );
    ASSERT_TRUE( bool(value) );
    value->setExpression(0, "frame * 2", false /*hasRetVariable*/, true /*failIfInvalid*/);
    // the Viewer must render another frame than the other thread, and both must render; before the Viewer exists, so
    // that the seek renders nothing
    const SequenceTime previousTime = app->getTimeLine()->currentFrame();
    app->getTimeLine()->seekFrame(10, false, NULL, eTimelineChangeReasonOtherSeek);
    {
        TestViewer viewer(app, source);
        ASSERT_TRUE( viewer.isValid() );
        RenderEnginePtr engine = viewer.viewer()->getRenderEngine();
        ASSERT_TRUE( bool(engine) );
        NumberOfThreads noMultiThreading(-1);
        appPTR->clearAllCaches();

        const int sourceRenders = NatronTestPlugin::counter("GILWait.sourceRender");
        NatronTestPlugin::setCounter("GILWait.go", 0);
        NatronTestPlugin::setCounter("GILWait.inRender", 0);
        NatronTestPlugin::setCounter("GILWait.holdRender", 1);
        {
            NatronTest::Watchdog watchdog("ViewerPlayback.CurrentFrameRenderedOnTheMainThreadLetsOtherThreadsTakeTheGIL");
            std::atomic<bool> rendered(false);
            std::unique_ptr<NatronTest::JoiningThread> renderThread( new NatronTest::JoiningThread([&source, &rendered]() {
                rendered = bool( NatronTestPlugin::renderFrame(source, 50.) );
                // as Natron's render threads do: no thread-local data stays keyed by this thread once it has exited
                appPTR->getAppTLS()->cleanupTLSForThread();
            }) );
            for (int i = 0; i < 2000 && NatronTestPlugin::counter("GILWait.inRender") == 0; ++i) {
                std::this_thread::sleep_for( std::chrono::milliseconds(10) );
            }
            EXPECT_EQ( 1, NatronTestPlugin::counter("GILWait.inRender") ) << "the render on the other thread did not start";
            {
                PythonGILLocker pgl; // the script runs
                NatronTestPlugin::setCounter("GILWait.go", 1); // the other render now waits for the GIL
                engine->renderCurrentFrameNotAsPlayback(false, true);
            }
            renderThread.reset(); // join
            EXPECT_TRUE(rendered);
        }
        EXPECT_EQ( sourceRenders + 2, NatronTestPlugin::counter("GILWait.sourceRender") ) << "the Viewer did not render its input";
    }
    app->getTimeLine()->seekFrame(previousTime, false, NULL, eTimelineChangeReasonOtherSeek);
    EXPECT_FALSE( PyGILState_Check() );
}

namespace {
// Renders frame 1 of writer to disk at the render scale mipMapLevel, as App.render() does (blocking in background mode)
void
renderToDisk(const NodePtr& writer,
             unsigned int mipMapLevel)
{
    AppInstance::RenderWork work(dynamic_cast<OutputEffectInstance*>( writer->getEffectInstance().get() ), 1, 1, 1, false);

    work.mipMapLevel = mipMapLevel;
    writer->getApp()->startWritersRendering( false, std::list<AppInstance::RenderWork>(1, work) );
}
} // anonymous namespace

// A Viewer in proxy mode shows a writer that supports render scale (#2413): the writer is called only at scale 1
// (EffectInstance::supportsRenderScaleMaybe()) and writes nothing, since it passes its input through in any render
// but its own render to disk (#815). Its render to disk without a render scale, which follows, writes a full-size
// image. The node above it gets kOfxImageEffectPropInteractiveRenderStatus 1 in the render of the frame shown, and 0
// in a playback and in the render to disk (ofxImageEffect.h: 1 "because a user is modifying parameters in an
// interactive session", 0 "due to some reason other than an interactive tweak on a UI"); so does the writer in its
// render to disk.
TEST(ViewerProxy, WriterIsCalledAtScaleOneOutsideItsRenderToDisk)
{
    NatronTestPlugin::PrintedMessages printed;
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, "net.natron.test.ScaledWriter" }) ) {
        return;
    }
    appPTR->clearAllCaches();
    appPTR->waitForCacheThreads();
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    OddProjectFormat format( app->getProject() );
    QTemporaryDir dir;
    ASSERT_TRUE( dir.isValid() );
    const QString path = dir.filePath( QString::fromUtf8("ProxyWriter.pgm") );
    // what its render to disk at 1/2 writes to
    const QString proxyPath = dir.filePath( QString::fromUtf8("ProxyWriter-proxy.pgm") );

    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr writer = nodes.create("net.natron.test.ScaledWriter");
    ASSERT_TRUE(generator && writer);
    ASSERT_TRUE( writer->connectInput(generator, 0) );
    writer->setOutputFilesForWriter( path.toStdString() );
    KnobOutputFile* proxy = dynamic_cast<KnobOutputFile*>( writer->getKnobByName(kOfxImageEffectProxyParamName).get() );
    ASSERT_TRUE(proxy != NULL);
    proxy->setValue( proxyPath.toStdString() );
    // the scale of its render to disk below
    KnobDouble* proxyScale = dynamic_cast<KnobDouble*>( writer->getKnobByName("proxyScale").get() );
    ASSERT_TRUE(proxyScale != NULL);
    proxyScale->setValue(0.5);
    const std::vector<std::string> counters = {
        "ScaledWriter.render", "ScaledWriter.scaledActions", "ScaledWriter.interactiveRender",
        "ScaledWriter.interactiveRenderMissing", "Generator.render", "Generator.interactiveRender",
        "Generator.interactiveRenderMissing"
    };
    const auto resetCounters = [&counters]() {
        for (const std::string& name : counters) {
            NatronTestPlugin::setCounter(name, 0);
        }
    };

    // the writer renders at a scale in its own render to disk at that scale: 201x101 at 1/2 is 101x51
    resetCounters();
    renderToDisk(writer, 1);
    EXPECT_EQ( 1, NatronTestPlugin::counter("ScaledWriter.render") );
    EXPECT_EQ( 500, NatronTestPlugin::counter("ScaledWriter.scale") );
    EXPECT_EQ( 101, NatronTestPlugin::counter("ScaledWriter.width") );
    EXPECT_EQ( 51, NatronTestPlugin::counter("ScaledWriter.height") );
    EXPECT_GT( NatronTestPlugin::counter("ScaledWriter.scaledActions"), 0 );
    EXPECT_EQ( 0, NatronTestPlugin::counter("ScaledWriter.interactiveRender") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("Generator.interactiveRender") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("ScaledWriter.interactiveRenderMissing") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("Generator.interactiveRenderMissing") );
    EXPECT_FALSE( QFile::exists(path) );
    ASSERT_TRUE( QFile::remove(proxyPath) );

    TestViewer viewer(app, writer);
    ASSERT_TRUE( viewer.isValid() );
    // the proxy mode at 1/2 (ViewerTab's proxy menu), then at 1/4, in a render of the frame shown and in a playback;
    // the writer's action cache is cleared, so that each one calls its actions again (its render to disk at 1/2 and
    // the render before would otherwise have left their results there)
    for (unsigned int proxyLevel : { 1u, 2u }) {
        for (bool isSequentialRender : { false, true }) {
            viewer.viewer()->onMipmapLevelChanged(proxyLevel);
            appPTR->clearAllCaches();
            appPTR->waitForCacheThreads();
            writer->getEffectInstance()->clearActionsCache();
            resetCounters();
            unsigned int mipmapLevel = 0;
            EXPECT_EQ( ViewerInstance::eViewerRenderRetCodeRender, renderViewerFrame(viewer.viewer(), 1, isSequentialRender, &mipmapLevel) );
            EXPECT_EQ(proxyLevel, mipmapLevel);
            EXPECT_EQ( 0, NatronTestPlugin::counter("ScaledWriter.render") ) << "level " << proxyLevel << ", playback " << isSequentialRender;
            EXPECT_EQ( 0, NatronTestPlugin::counter("ScaledWriter.scaledActions") ) << "level " << proxyLevel << ", playback " << isSequentialRender;
            EXPECT_FALSE( QFile::exists(path) ) << "level " << proxyLevel << ", playback " << isSequentialRender;
            EXPECT_FALSE( QFile::exists(proxyPath) ) << "level " << proxyLevel << ", playback " << isSequentialRender;
            EXPECT_GT( NatronTestPlugin::counter("Generator.render"), 0 ) << "level " << proxyLevel << ", playback " << isSequentialRender;
            EXPECT_EQ( isSequentialRender ? 0 : NatronTestPlugin::counter("Generator.render"),
                       NatronTestPlugin::counter("Generator.interactiveRender") ) << "level " << proxyLevel << ", playback " << isSequentialRender;
            EXPECT_EQ( 0, NatronTestPlugin::counter("Generator.interactiveRenderMissing") ) << "level " << proxyLevel << ", playback " << isSequentialRender;
        }
    }

    // its render to disk without a render scale, after the Viewer: full size
    resetCounters();
    renderToDisk(writer, 0);
    EXPECT_EQ( 1, NatronTestPlugin::counter("ScaledWriter.render") );
    EXPECT_EQ( 1000, NatronTestPlugin::counter("ScaledWriter.scale") );
    EXPECT_EQ( 201, NatronTestPlugin::counter("ScaledWriter.width") );
    EXPECT_EQ( 101, NatronTestPlugin::counter("ScaledWriter.height") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("ScaledWriter.scaledActions") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("ScaledWriter.interactiveRender") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("ScaledWriter.interactiveRenderMissing") );
    EXPECT_TRUE( QFile::exists(path) );
    EXPECT_FALSE( QFile::exists(proxyPath) );
    EXPECT_FALSE( printed.hasPersistentMessage(writer) );
}

// A writer whose render-scale support is still unknown (eSupportsMaybe): Natron probes it when it is made, before it
// has an input, and again when its inputs change if it is still unknown, so it stays unknown when its own region of
// definition fails at scale 1 then (a plug-in may fail it without an input) until a render other than a pulled one
// probes it. The test sets that state. A Viewer at 1/4 that shows the writer calls it at scale 1, as any render other
// than its own render to disk, and renders: supportsRenderScale(), which the request pass of the render reads,
// answers as supportsRenderScaleMaybe() (it threw "supportsRenderScale not set" there, and the Viewer render failed).
TEST(ViewerProxy, WriterWithUnknownScaleSupportIsShownAtScaleOne)
{
    NatronTestPlugin::PrintedMessages printed;
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, "net.natron.test.ScaledWriter" }) ) {
        return;
    }
    appPTR->clearAllCaches();
    appPTR->waitForCacheThreads();
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    OddProjectFormat format( app->getProject() );
    QTemporaryDir dir;
    ASSERT_TRUE( dir.isValid() );
    const QString path = dir.filePath( QString::fromUtf8("UnknownSupport.pgm") );

    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr writer = nodes.create("net.natron.test.ScaledWriter");
    ASSERT_TRUE(generator && writer);
    ASSERT_TRUE( writer->connectInput(generator, 0) );
    writer->setOutputFilesForWriter( path.toStdString() );
    // the case: nothing has found out yet whether the writer supports render scale
    writer->getEffectInstance()->setSupportsRenderScaleMaybe(EffectInstance::eSupportsMaybe);
    ASSERT_EQ( EffectInstance::eSupportsMaybe, writer->getEffectInstance()->supportsRenderScaleMaybe() );

    TestViewer viewer(app, writer);
    ASSERT_TRUE( viewer.isValid() );
    viewer.viewer()->onMipmapLevelChanged(2);
    NatronTestPlugin::setCounter("ScaledWriter.render", 0);
    NatronTestPlugin::setCounter("ScaledWriter.scaledActions", 0);
    NatronTestPlugin::setCounter("Generator.render", 0);
    unsigned int mipmapLevel = 0;
    EXPECT_EQ( ViewerInstance::eViewerRenderRetCodeRender, renderViewerFrame(viewer.viewer(), 1, false, &mipmapLevel) );
    EXPECT_EQ(2u, mipmapLevel);
    EXPECT_GT( NatronTestPlugin::counter("Generator.render"), 0 );
    EXPECT_EQ( 0, NatronTestPlugin::counter("ScaledWriter.render") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("ScaledWriter.scaledActions") );
    EXPECT_FALSE( QFile::exists(path) );
}
