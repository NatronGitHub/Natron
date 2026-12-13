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

// The Tracker uses Transform 2 and CornerPin 2 inside it and on export, with their Clamp and Deringing (#2865):
// - in the version 1 of the plug-ins (Natron 2.5), Clamp limited the output of the filters to the range of the nearby
//   source values; in Transform 2.0 and CornerPin 2.2, Clamp sets the negative values to 0, and Deringing does what
//   Clamp did, one filtering pass at a time;
// - the internal nodes and the exported node are the latest majors, and Clamp and Deringing drive them and are
//   copied on export;
// - a Tracker saved before (NodeSerialization version 17) with Clamp on loads with Clamp off and Deringing on, which
//   renders as version 1 with Clamp (Transform2DeringingRendersAsTransform1Clamp), except at an exact identity with
//   the filters that blur there (Mitchell, Parzen, Notch: version 1 with Clamp filters, version 2 passes the source
//   through), with Downscale Filtering Exact where the image is scaled down, and with Rows at every scale (version 1
//   clamps to the 2D range under the filter, Deringing each pass); Natron 2.5 had neither mode.
// - the Tracker also has the Extend Edges of Transform 2 and CornerPin 2 (#2917), off by default and disabled while
//   Black Outside is checked, which drives the internal nodes; a Tracker saved before has no saved value and loads
//   with it off.
// The tests need openfx-misc: they are skipped without it, and their CornerPin parts without CornerPin 2.2 (the first
// with Deringing) or a CornerPin 2 with Extend Edges (openfx-misc 2026-12-06).

// ***** BEGIN PYTHON BLOCK *****
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <cmath>
#include <list>
#include <map>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/Format.h"
#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeSerialization.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/TimeLine.h"
#include "Engine/TrackerContext.h"

#include "TestUtils.h"

#define PLUGINID_OFX_RECTANGLE "net.sf.openfx.Rectangle"
// Clamp and Deringing of the Transform and CornerPin plug-ins and of the Tracker (kParamFilterClamp and
// kParamFilterDeringing in openfx-supportext's ofxsFilter.h)
#define kParamClampName "clamp"
#define kParamDeringingName "deringing"

NATRON_NAMESPACE_USING

namespace {
constexpr double kTime = 1.;

// A node of the major version major of pluginID, as a project's node of an obsolete version is
NodePtr
createVersion(NatronTest::NodeScope& nodes,
              const std::string& pluginID,
              int major)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( pluginID, app->getProject() );

    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, major, 0);
    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, 0, 1);
    args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true); // an obsolete version is not offered
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);

    return nodes.add( app->createNode(args) );
}

RectD
regionOfDefinition(const NodePtr& node)
{
    RectD rod;
    bool isProjectFormat = false;
    const StatusEnum stat = node->getEffectInstance()->getRegionOfDefinition_public(node->getHashValue(), kTime, RenderScale::fromMipmapLevel(0), ViewIdx(0), &rod, &isProjectFormat);

    return (stat == eStatusFailed) ? RectD() : rod;
}

// Renders the output of node over its region of definition (as PixelAspectReformat_Test.cpp): a null image if it failed
ImagePtr
renderFrame(const NodePtr& node)
{
    EffectInstancePtr effect = node->getEffectInstance();
    const ViewIdx view(0);
    const RectD rod = regionOfDefinition(node);

    if ( rod.isNull() ) {
        return ImagePtr();
    }
    const RectI renderWindow = rod.toPixelEnclosing( 0, effect->getAspectRatio(-1) );
    RenderingFlagSetter flagIsRendering(node);
    AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
    ParallelRenderArgsSetter frameRenderArgs( kTime, view,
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
    if (EffectInstance::computeRequestPass(kTime, view, 0, rod, node, request) == eStatusFailed) {
        return ImagePtr();
    }
    frameRenderArgs.updateNodesRequest(request);

    std::list<ImagePlaneDesc> planes;
    {
        ImagePlaneDesc plane, pairedPlane;
        effect->getMetadataComponents(-1, &plane, &pairedPlane);
        planes.push_back(plane);
    }
    const EffectInstance::RenderRoIArgs renderArgs( kTime, RenderScale::fromMipmapLevel(0), 0, view,
                                                    true, // byPassCache
                                                    renderWindow, rod, planes,
                                                    effect->getBitDepth(-1),
                                                    false, // calledFromGetImage
                                                    effect.get(),
                                                    eStorageModeRAM, // returnStorage
                                                    kTime ); // callerRenderTime
    std::map<ImagePlaneDesc, ImagePtr> outputPlanes;
    if ( (effect->renderRoI(renderArgs, &outputPlanes) != EffectInstance::eRenderRoIRetCodeOk) || outputPlanes.empty() ) {
        return ImagePtr();
    }

    return outputPlanes.begin()->second;
}

// The difference of two float images, over the union of their bounds (0 outside each): the largest absolute
// difference of a component, and the number of pixels where it is above a tolerance
struct ImageDifference
{
    double maxAbs = 0.;
    int pixelsAbove = 0;
    int pixels = 0;
    bool boundsDiffer = false;
};

ImageDifference
compareImages(const ImagePtr& a,
              const ImagePtr& b,
              double tolerance)
{
    ImageDifference d;
    const RectI boundsA = a->getBounds();
    const RectI boundsB = b->getBounds();

    d.boundsDiffer = !(boundsA == boundsB);
    RectI bounds = boundsA;
    bounds.merge(boundsB);
    const int nComps = (int)std::min( a->getComponentsCount(), b->getComponentsCount() );
    Image::ReadAccess accessA = a->getReadRights();
    Image::ReadAccess accessB = b->getReadRights();
    for (int y = bounds.y1; y < bounds.y2; ++y) {
        for (int x = bounds.x1; x < bounds.x2; ++x) {
            const float* pixA = boundsA.contains(x, y) ? reinterpret_cast<const float*>( accessA.pixelAt(x, y) ) : nullptr;
            const float* pixB = boundsB.contains(x, y) ? reinterpret_cast<const float*>( accessB.pixelAt(x, y) ) : nullptr;
            double pixelMax = 0.;
            for (int c = 0; c < nComps; ++c) {
                const double va = pixA ? pixA[c] : 0.;
                const double vb = pixB ? pixB[c] : 0.;
                if ( std::isnan(va) != std::isnan(vb) ) {
                    pixelMax = HUGE_VAL; // NaN always fails
                } else if ( !std::isnan(va) ) {
                    pixelMax = std::max( pixelMax, std::fabs(va - vb) );
                }
            }
            d.maxAbs = std::max(d.maxAbs, pixelMax);
            d.pixelsAbove += (pixelMax > tolerance);
            ++d.pixels;
        }
    }

    return d;
}

// Sets the parameter name of node (a Double, Color, Boolean or Choice): it must exist
void
setDouble(const NodePtr& node,
          const char* name,
          std::initializer_list<double> values)
{
    KnobDoubleBasePtr knob = std::dynamic_pointer_cast<KnobDoubleBase>( node->getKnobByName(name) );

    ASSERT_TRUE( bool(knob) ) << "no parameter " << name;
    int dimension = 0;
    for (double value : values) {
        knob->setValue(value, ViewSpec::all(), dimension++);
    }
}

void
setBool(const NodePtr& node,
        const char* name,
        bool value)
{
    KnobBoolPtr knob = std::dynamic_pointer_cast<KnobBool>( node->getKnobByName(name) );

    ASSERT_TRUE( bool(knob) ) << "no parameter " << name;
    knob->setValue(value);
}

void
setChoice(const NodePtr& node,
          const char* name,
          int value)
{
    KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(name) );

    ASSERT_TRUE( bool(knob) ) << "no parameter " << name;
    knob->setValue(value);
}
} // anonymous namespace

// Transform 2 and CornerPin 2 with Clamp off and Deringing on render as their version 1 with Clamp, the settings
// that a Tracker saved with a version 1 inside gets: every filter, with and without Black Outside, translated,
// rotated, scaled up and down (Downscale Filtering Supersampling, Feline and None: the ones of version 1 where the
// two agree; a version 1 without Downscale Filtering supersamples), and at the identity with the filters that don't
// blur there
TEST(TrackerTransformClamp, Transform2DeringingRendersAsTransform1Clamp)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN, PLUGINID_OFX_RECTANGLE }, "openfx-misc") ) {
        return;
    }
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const NatronTest::ProjectResetScope resetProject;
    project->reset(false, true);
    project->setAutoSetProjectFormatEnabled(true);
    project->setOrAddProjectFormat( Format(0, 0, 64, 64, "TrackerTransformClamp", 1.) );
    NatronTest::NodeScope nodes;
    NodePtr rect = nodes.create(PLUGINID_OFX_RECTANGLE);
    ASSERT_TRUE( bool(rect) );
    setDouble(rect, "bottomLeft", { 18., 20. });
    setDouble(rect, "size", { 26., 21. });
    // a component above 1, a negative one and one at 1 inside, a dim colour outside: the sharp filters overshoot
    // above the range of the source and undershoot below it
    setDouble(rect, "color1", { 2., -0.5, 1., 1. });
    setDouble(rect, "color0", { 0.1, 0.3, 0., 0.2 });

    // the same image, within rounding (they are equal on Linux, to 1.2e-7 with Box)
    constexpr double kTolerance = 1e-6;
    const char* const filters[] = { "Impulse", "Box", "Bilinear", "Cubic", "Keys", "Simon", "Rifman", "Mitchell", "Parzen", "Notch", "Lanczos4", "Lanczos6", "Sinc4" };
    constexpr int kMitchellIndex = 7, kParzenIndex = 8, kNotchIndex = 9; // blur at the identity (FilterEnum)
    const char* const downscales[] = { "Supersampling", "Exact", "Feline", "Rows", "None" };
    constexpr int kExactIndex = 1, kRowsIndex = 3;
    // the geometries: Transform's translate, rotate, scale; CornerPin's "to" points, from the corners of the format
    struct Geometry
    {
        const char* name;
        double tx, ty, rotate, sx, sy;
        double to[4][2];
    };
    const Geometry geometries[] = {
        { "identity", 0., 0., 0., 1., 1., { { 0., 0. }, { 64., 0. }, { 64., 64. }, { 0., 64. } } },
        { "translated", 0.37, 0.61, 0., 1., 1., { { 0.37, 0.61 }, { 64.37, 0.61 }, { 64.37, 64.61 }, { 0.37, 64.61 } } },
        { "rotated, scaled up", 0.37, 0.61, 13., 1.25, 1.25, { { -3.2, 1.1 }, { 70.4, -4.3 }, { 72.9, 75.6 }, { -6.1, 69.8 } } },
        { "scaled down", 0.37, 0.61, 13., 0.4, 0.45, { { 20.3, 21.7 }, { 45.2, 19.9 }, { 47.6, 46.1 }, { 18.8, 43.4 } } },
    };
    const struct
    {
        const char* pluginID;
        bool isTransform;
    } plugins[] = { { PLUGINID_OFX_TRANSFORM, true }, { PLUGINID_OFX_CORNERPIN, false } };
    for (const auto& plugin : plugins) {
        SCOPED_TRACE(plugin.pluginID);
        NodePtr v1 = createVersion(nodes, plugin.pluginID, 1);
        NodePtr v2 = createVersion(nodes, plugin.pluginID, 2);
        ASSERT_TRUE( bool(v1) ) << "no version 1";
        ASSERT_TRUE( bool(v2) ) << "no version 2";
        ASSERT_EQ( 1, v1->getMajorVersion() );
        ASSERT_EQ( 2, v2->getMajorVersion() );
        ASSERT_FALSE( bool( v1->getKnobByName(kParamDeringingName) ) );
        if ( !v2->getKnobByName(kParamDeringingName) ) {
            NatronTest::skipPart( std::string(plugin.pluginID) + " 2 has no Deringing (needs a later openfx-misc)" );
            continue;
        }
        v1->connectInput(rect, 0);
        v2->connectInput(rect, 0);
        // without Downscale Filtering, the version 1 supersamples, as Natron 2.5 did
        const int downscaleModes = v1->getKnobByName("downscaleFiltering") ? 5 : 1;
        int compared = 0;
        for (bool blackOutside : { true, false }) {
            for (const Geometry& g : geometries) {
                const bool identity = (g.tx == 0.) && (g.ty == 0.) && (g.sx == 1.);
                const bool down = (g.sx < 1.);
                for (int downscale = 0; downscale < (down ? downscaleModes : 1); ++downscale) {
                    if ( (downscale == kExactIndex) || (downscale == kRowsIndex) ) {
                        continue; // the two differ there (see the top of this file)
                    }
                    for (int f = 0; f < (int)( sizeof(filters) / sizeof(filters[0]) ); ++f) {
                        if ( identity && ( (f == kMitchellIndex) || (f == kParzenIndex) || (f == kNotchIndex) ) ) {
                            continue; // version 1 with Clamp blurs there, version 2 passes the source through
                        }
                        SCOPED_TRACE( std::string(g.name) + ", " + filters[f] + ", " + downscales[downscale] + (blackOutside ? ", Black Outside" : "") );
                        for (const NodePtr& n : { v1, v2 }) {
                            if (plugin.isTransform) {
                                setDouble(n, "translate", { g.tx, g.ty });
                                setDouble(n, "rotate", { g.rotate });
                                setBool(n, "uniform", false);
                                setDouble(n, "scale", { g.sx, g.sy });
                                setDouble(n, "center", { 32., 32. });
                            } else {
                                const double from[4][2] = { { 0., 0. }, { 64., 0. }, { 64., 64. }, { 0., 64. } };
                                for (int i = 0; i < 4; ++i) {
                                    setDouble(n, ( "from" + std::to_string(i + 1) ).c_str(), { from[i][0], from[i][1] });
                                    setDouble(n, ( "to" + std::to_string(i + 1) ).c_str(), { g.to[i][0], g.to[i][1] });
                                }
                            }
                            setChoice(n, "filter", f);
                            setBool(n, "black_outside", blackOutside);
                            if ( n->getKnobByName("downscaleFiltering") ) {
                                setChoice(n, "downscaleFiltering", downscale);
                            }
                            setDouble(n, "motionBlur", { 0. });
                        }
                        setBool(v1, kParamClampName, true);
                        setBool(v2, kParamClampName, false);
                        setBool(v2, kParamDeringingName, true);
                        ImagePtr expected = renderFrame(v1);
                        ImagePtr rendered = renderFrame(v2);
                        ASSERT_TRUE(expected && rendered) << "render failed";
                        const ImageDifference d = compareImages(expected, rendered, kTolerance);
                        EXPECT_FALSE(d.boundsDiffer) << "not the same bounds";
                        EXPECT_LE(d.maxAbs, kTolerance) << d.pixelsAbove << " of " << d.pixels << " pixels differ";
                        ++compared;
                    }
                }
            }
        }
        EXPECT_GT(compared, 0);
    }
}

// ---- the Tracker tests ----
namespace {
#define kTrackerParamMotionType "motionType" // Engine/TrackerContextPrivate.h
#define kTrackerParamTransformType "transformType"
constexpr int kMotionTypeStabilize = 1;
constexpr int kTransformTypeTransform = 0; // eTrackerTransformNodeTransform
constexpr int kTransformTypeCornerPin = 1; // eTrackerTransformNodeCornerPin

// the highest major version of pluginID
int
latestMajor(const char* pluginID)
{
    const Plugin* plugin = appPTR->getPluginBinary(QString::fromUtf8(pluginID), -1, -1, false);

    return plugin ? plugin->getMajorVersion() : -1;
}

KnobBoolPtr
boolKnob(const NodePtr& node, const char* name)
{
    return node ? std::dynamic_pointer_cast<KnobBool>( node->getKnobByName(name) ) : KnobBoolPtr();
}

// Sets the Transform Type of tracker, and returns the internal Transform or CornerPin node that it selects
NodePtr
selectTransformType(const NodePtr& tracker,
                    int transformType)
{
    KnobChoicePtr type = std::dynamic_pointer_cast<KnobChoice>( tracker->getKnobByName(kTrackerParamTransformType) );
    if (!type) {
        return NodePtr();
    }
    type->setValue(transformType);

    return tracker->getTrackerContext()->getCurrentlySelectedTransformNode();
}

// node serialization saved and loaded through the XML archive, with the version of NodeSerialization changed to
// nodeVersion (as a project of an older Natron)
NodeSerializationPtr
saveAndLoadAsVersion(const NodeSerialization& serialization, unsigned int nodeVersion)
{
    std::string xml;
    {
        std::ostringstream os;
        {
            boost::archive::xml_oarchive oa(os);
            oa << boost::serialization::make_nvp("Node", serialization);
        }
        xml = os.str();
    }
    // the first element of the archive is the node, with the version of its class
    const std::string current = "version=\"" + std::to_string(NODE_SERIALIZATION_CURRENT_VERSION) + "\"";
    const std::size_t node = xml.find("<Node ");
    const std::size_t pos = (node == std::string::npos) ? node : xml.find(current, node);
    EXPECT_NE(std::string::npos, pos) << "no node version in the saved XML";
    if (pos == std::string::npos) {
        return NodeSerializationPtr();
    }
    xml.replace( pos, current.size(), "version=\"" + std::to_string(nodeVersion) + "\"" );
    if (nodeVersion < NODE_SERIALIZATION_INTRODUCES_CONVERTED_PYPLUG) {
        // the elements that the older version doesn't have (<ConvertedPyPlugID>...</ConvertedPyPlugID>...)
        for (std::size_t start = xml.find("<ConvertedPyPlug"); start != std::string::npos; start = xml.find("<ConvertedPyPlug", start)) {
            const std::size_t nameEnd = xml.find_first_of("> /", start);
            const std::string endTag = "</" + xml.substr(start + 1, nameEnd - start - 1) + ">";
            const std::size_t end = xml.find(endTag, start);
            if ( (nameEnd == std::string::npos) || (end == std::string::npos) ) {
                ADD_FAILURE() << "unexpected XML for " << endTag;

                return NodeSerializationPtr();
            }
            xml.erase(start, end + endTag.size() - start);
        }
    }
    NodeSerializationPtr loaded = std::make_shared<NodeSerialization>();
    std::istringstream is(xml);
    boost::archive::xml_iarchive ia(is);
    ia >> boost::serialization::make_nvp("Node", *loaded);

    return loaded;
}

NodePtr
loadTracker(NatronTest::NodeScope& nodes, const NodeSerializationPtr& serialization, const std::string& name)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( PLUGINID_NATRON_TRACKER, app->getProject() );

    args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
    args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, name);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);

    return nodes.add( app->createNode(args) );
}
} // anonymous namespace

// The Tracker's internal Transform and CornerPin are the latest majors of the plug-ins, as the node it exports. A new
// major of Transform or CornerPin makes it fail on purpose: kTrackerTransformMajorVersion and
// kTrackerCornerPinMajorVersion (Engine/TrackerContextPrivate.h) must then follow, with the conversion of the saved
// Trackers if a parameter changes its meaning.
TEST(TrackerTransformClamp, InternalAndExportedNodesAreTheLatestMajors)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    NodePtr tracker = nodes.create(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( bool(tracker) );
    std::dynamic_pointer_cast<KnobChoice>( tracker->getKnobByName(kTrackerParamMotionType) )->setValue(kMotionTypeStabilize);
    const struct { int type; const char* pluginID; } types[] = {
        { kTransformTypeTransform, PLUGINID_OFX_TRANSFORM }, { kTransformTypeCornerPin, PLUGINID_OFX_CORNERPIN },
    };
    for (const auto& t : types) {
        SCOPED_TRACE(t.pluginID);
        const int latest = latestMajor(t.pluginID);
        NodePtr internal = selectTransformType(tracker, t.type);
        ASSERT_TRUE( bool(internal) );
        EXPECT_EQ( t.pluginID, internal->getPluginID() );
        EXPECT_EQ( latest, internal->getMajorVersion() ) << "the internal node";
        const NodesList before = appPTR->getTopLevelInstance()->getProject()->getNodes();
        tracker->getTrackerContext()->exportTrackDataFromExportOptions();
        NodePtr exported;
        for (const NodePtr& n : appPTR->getTopLevelInstance()->getProject()->getNodes()) {
            if ( std::find(before.begin(), before.end(), n) == before.end() ) {
                exported = nodes.add(n);
            }
        }
        ASSERT_TRUE( bool(exported) ) << "nothing exported";
        EXPECT_EQ( t.pluginID, exported->getPluginID() );
        EXPECT_EQ( latest, exported->getMajorVersion() ) << "the exported node";
    }
    // Transform 2 is the first with Deringing: the Tracker must not use an older one
    EXPECT_GE(latestMajor(PLUGINID_OFX_TRANSFORM), 2);
}

// The Tracker has the Deringing of Transform 2, which drives its internal Transform, and its CornerPin when the
// plug-in has it; Clamp drives both
TEST(TrackerTransformClamp, ClampAndDeringingDriveTheInternalNodes)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    NodePtr tracker = nodes.create(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( bool(tracker) );
    KnobBoolPtr clamp = boolKnob(tracker, kParamClampName);
    KnobBoolPtr deringing = boolKnob(tracker, kParamDeringingName);
    ASSERT_TRUE( bool(clamp) );
    ASSERT_TRUE( bool(deringing) ) << "the Tracker has no Deringing";
    EXPECT_FALSE( clamp->getValue() );
    EXPECT_FALSE( deringing->getValue() );
    NodePtr transform = selectTransformType(tracker, kTransformTypeTransform);
    NodePtr cornerPin = selectTransformType(tracker, kTransformTypeCornerPin);
    ASSERT_TRUE(transform && cornerPin);
    const bool cornerPinHasDeringing = bool( boolKnob(cornerPin, kParamDeringingName) );
    std::dynamic_pointer_cast<KnobChoice>( tracker->getKnobByName(kTrackerParamMotionType) )->setValue(kMotionTypeStabilize);
    for (bool on : { true, false }) {
        SCOPED_TRACE(on);
        clamp->setValue(on);
        deringing->setValue(!on);
        EXPECT_EQ( on, boolKnob(transform, kParamClampName)->getValue() ) << "the internal Transform's Clamp";
        EXPECT_EQ( !on, boolKnob(transform, kParamDeringingName)->getValue() ) << "the internal Transform's Deringing";
        EXPECT_EQ( on, boolKnob(cornerPin, kParamClampName)->getValue() ) << "the internal CornerPin's Clamp";
        if (cornerPinHasDeringing) {
            EXPECT_EQ( !on, boolKnob(cornerPin, kParamDeringingName)->getValue() ) << "the internal CornerPin's Deringing";
        }
    }
    // shown with Transform Type Transform; with CornerPin, only if the CornerPin has it
    selectTransformType(tracker, kTransformTypeTransform);
    EXPECT_FALSE( deringing->getIsSecret() );
    selectTransformType(tracker, kTransformTypeCornerPin);
    EXPECT_EQ( !cornerPinHasDeringing, deringing->getIsSecret() );
}

// Export copies Clamp and Deringing, with the other filtering parameters, to the exported node
TEST(TrackerTransformClamp, ExportCopiesClampAndDeringing)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    NodePtr tracker = nodes.create(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( bool(tracker) );
    ASSERT_TRUE( bool( boolKnob(tracker, kParamDeringingName) ) ) << "the Tracker has no Deringing";
    std::dynamic_pointer_cast<KnobChoice>( tracker->getKnobByName(kTrackerParamMotionType) )->setValue(kMotionTypeStabilize);
    for (int type : { kTransformTypeTransform, kTransformTypeCornerPin }) {
        for (bool on : { true, false }) {
            SCOPED_TRACE( std::to_string(type) + (on ? ", Clamp on" : ", Deringing on") );
            selectTransformType(tracker, type);
            boolKnob(tracker, kParamClampName)->setValue(on);
            boolKnob(tracker, kParamDeringingName)->setValue(!on);
            const NodesList before = appPTR->getTopLevelInstance()->getProject()->getNodes();
            tracker->getTrackerContext()->exportTrackDataFromExportOptions();
            NodePtr exported;
            for (const NodePtr& n : appPTR->getTopLevelInstance()->getProject()->getNodes()) {
                if ( std::find(before.begin(), before.end(), n) == before.end() ) {
                    exported = nodes.add(n);
                }
            }
            ASSERT_TRUE( bool(exported) ) << "nothing exported";
            EXPECT_EQ( on, boolKnob(exported, kParamClampName)->getValue() ) << "Clamp";
            KnobBoolPtr exportedDeringing = boolKnob(exported, kParamDeringingName);
            if ( (type == kTransformTypeCornerPin) && !exportedDeringing ) {
                NatronTest::skipPart("CornerPin 2 has no Deringing (needs a later openfx-misc)");
            } else {
                ASSERT_TRUE( bool(exportedDeringing) ) << "the exported node has no Deringing";
                EXPECT_EQ( !on, exportedDeringing->getValue() ) << "Deringing";
            }
        }
    }
}

// A Tracker saved before its internal Transform was Transform 2 (by Natron 2.5) with Clamp on gets Deringing on and
// Clamp off, the settings of Transform 2 that render as Transform 1 with Clamp; a Tracker saved since keeps them
TEST(TrackerTransformClamp, TrackerSavedWithTransform1GetsDeringing)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    NodePtr tracker = nodes.create(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( bool(tracker) );
    ASSERT_TRUE( bool( boolKnob(tracker, kParamDeringingName) ) ) << "the Tracker has no Deringing";
    boolKnob(tracker, kParamClampName)->setValue(true);
    const NodeSerialization saved(tracker);
    const struct { unsigned int version; bool clamp, deringing; const char* what; } cases[] = {
        { NODE_SERIALIZATION_INTRODUCES_TRACKER_CONTEXT, false, true, "saved by Natron 2.5" }, // the version of 2.5
        { NODE_SERIALIZATION_TRACKER_TRANSFORM_2 - 1, false, true, "saved before Transform 2" },
        { NODE_SERIALIZATION_CURRENT_VERSION, true, false, "saved with Transform 2" },
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.what);
        NodePtr loaded = loadTracker( nodes, saveAndLoadAsVersion(saved, c.version), std::string("Loaded") + std::to_string(c.version) );
        ASSERT_TRUE( bool(loaded) );
        EXPECT_EQ( c.clamp, boolKnob(loaded, kParamClampName)->getValue() ) << "Clamp";
        EXPECT_EQ( c.deringing, boolKnob(loaded, kParamDeringingName)->getValue() ) << "Deringing";
        NodePtr transform = selectTransformType(loaded, kTransformTypeTransform);
        ASSERT_TRUE( bool(transform) );
        EXPECT_EQ( c.clamp, boolKnob(transform, kParamClampName)->getValue() ) << "the internal Transform's Clamp";
        EXPECT_EQ( c.deringing, boolKnob(transform, kParamDeringingName)->getValue() ) << "the internal Transform's Deringing";
    }
}

// The animation of the saved Clamp goes to Deringing; a Deringing saved before Transform 2 (meaningless then) is
// dropped
TEST(TrackerTransformClamp, TrackerSavedWithTransform1KeepsTheAnimationAsDeringing)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    NodePtr tracker = nodes.create(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( bool(tracker) );
    KnobBoolPtr clamp = boolKnob(tracker, kParamClampName);
    KnobBoolPtr deringing = boolKnob(tracker, kParamDeringingName);
    ASSERT_TRUE(clamp && deringing);
    clamp->setValueAtTime(1., false, ViewSpec::all(), 0);
    clamp->setValueAtTime(10., true, ViewSpec::all(), 0);
    deringing->setValue(true);
    const NodeSerialization saved(tracker);
    NodePtr loaded = loadTracker( nodes, saveAndLoadAsVersion(saved, NODE_SERIALIZATION_TRACKER_TRANSFORM_2 - 1), "LoadedAnimated" );
    ASSERT_TRUE( bool(loaded) );
    KnobBoolPtr loadedClamp = boolKnob(loaded, kParamClampName);
    KnobBoolPtr loadedDeringing = boolKnob(loaded, kParamDeringingName);
    ASSERT_TRUE(loadedClamp && loadedDeringing);
    EXPECT_FALSE( loadedClamp->isAnimated(0) ) << "Clamp";
    EXPECT_FALSE( loadedClamp->getValueAtTime(10.) ) << "Clamp";
    EXPECT_TRUE( loadedDeringing->isAnimated(0) ) << "Deringing has the animation of Clamp";
    EXPECT_FALSE( loadedDeringing->getValueAtTime(1.) ) << "Deringing at frame 1";
    EXPECT_TRUE( loadedDeringing->getValueAtTime(10.) ) << "Deringing at frame 10";

    // Deringing on and Clamp off, saved before Transform 2: Deringing is dropped
    NodePtr other = nodes.create(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( bool(other) );
    boolKnob(other, kParamDeringingName)->setValue(true);
    const NodeSerialization savedDeringing(other);
    loaded = loadTracker( nodes, saveAndLoadAsVersion(savedDeringing, NODE_SERIALIZATION_TRACKER_TRANSFORM_2 - 1), "LoadedDeringing" );
    ASSERT_TRUE( bool(loaded) );
    EXPECT_FALSE( boolKnob(loaded, kParamClampName)->getValue() ) << "Clamp";
    EXPECT_FALSE( boolKnob(loaded, kParamDeringingName)->getValue() ) << "Deringing";
}

// ---- Extend Edges (#2917) ----
// Shown and hidden with the other filtering parameters, and copied on export: TrackerHeadless_Test.cpp
// (FilteringParametersShownInCornerPinMode, ExportCopiesTheFilteringParameters)
namespace {
// Extend Edges and Black Outside of the Transform and CornerPin plug-ins and of the Tracker (kParamTransform3x3ExtendEdges
// in openfx-supportext's ofxsTransform3x3.h, kParamFilterBlackOutside in ofxsFilter.h), the Tracker's translate
constexpr const char kParamExtendEdgesName[] = "extendEdges";
constexpr const char kParamBlackOutsideName[] = "black_outside";
constexpr const char kTrackerParamTranslate[] = "translate";

std::string
toString(const RectD& r)
{
    std::ostringstream os;

    os << '(' << r.x1 << ", " << r.y1 << ") - (" << r.x2 << ", " << r.y2 << ')';

    return os.str();
}
} // anonymous namespace

// The Tracker has the Extend Edges of Transform 2, off by default, which drives its internal Transform, and its
// CornerPin when the plug-in has it (a CornerPin 2 from openfx-misc 2026-12-06 on). As in the plug-ins, it is disabled
// while Black Outside is checked (the default).
TEST(TrackerExtendEdges, DrivesTheInternalNodes)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    NodePtr tracker = nodes.create(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( bool(tracker) );
    KnobBoolPtr extendEdges = boolKnob(tracker, kParamExtendEdgesName);
    KnobBoolPtr blackOutside = boolKnob(tracker, kParamBlackOutsideName);
    ASSERT_TRUE( bool(extendEdges) ) << "the Tracker has no Extend Edges";
    ASSERT_TRUE( bool(blackOutside) );
    EXPECT_FALSE( extendEdges->getValue() );
    NodePtr transform = selectTransformType(tracker, kTransformTypeTransform);
    NodePtr cornerPin = selectTransformType(tracker, kTransformTypeCornerPin);
    ASSERT_TRUE(transform && cornerPin);
    ASSERT_TRUE( bool( boolKnob(transform, kParamExtendEdgesName) ) );
    const bool cornerPinHasExtendEdges = bool( boolKnob(cornerPin, kParamExtendEdgesName) );
    if (!cornerPinHasExtendEdges) {
        NatronTest::skipPart("CornerPin 2 has no Extend Edges (needs a later openfx-misc)");
    }
    EXPECT_FALSE( boolKnob(transform, kParamExtendEdgesName)->getValue() ) << "the internal Transform";
    if (cornerPinHasExtendEdges) {
        EXPECT_FALSE( boolKnob(cornerPin, kParamExtendEdgesName)->getValue() ) << "the internal CornerPin";
    }
    for (bool on : { true, false }) {
        SCOPED_TRACE(on);
        extendEdges->setValue(on);
        EXPECT_EQ( on, boolKnob(transform, kParamExtendEdgesName)->getValue() ) << "the internal Transform";
        if (cornerPinHasExtendEdges) {
            EXPECT_EQ( on, boolKnob(cornerPin, kParamExtendEdgesName)->getValue() ) << "the internal CornerPin";
        }
    }
    // enabled only while Black Outside is unchecked
    ASSERT_TRUE( blackOutside->getValue() ) << "Black Outside is not on by default";
    EXPECT_FALSE( extendEdges->isEnabled(0) ) << "enabled with Black Outside checked";
    blackOutside->setValue(false);
    EXPECT_TRUE( extendEdges->isEnabled(0) ) << "disabled with Black Outside unchecked";
    blackOutside->setValue(true);
    EXPECT_FALSE( extendEdges->isEnabled(0) ) << "enabled with Black Outside checked again";
}

// With Extend Edges and Black Outside off, the stabilized output of the Tracker, as a node connected to it reads it,
// also covers its input; without it, only the moved input. A node connected to the Tracker reads the node connected to
// the Output node inside it (the region of definition of the Tracker group itself is that of its input).
TEST(TrackerExtendEdges, StabilizedOutputCoversTheInput)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN, PLUGINID_OFX_RECTANGLE }, "openfx-misc") ) {
        return;
    }
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const NatronTest::ProjectResetScope resetProject;
    project->reset(false, true);
    project->setAutoSetProjectFormatEnabled(true);
    project->setOrAddProjectFormat( Format(0, 0, 64, 64, "TrackerExtendEdges", 1.) );
    NatronTest::NodeScope nodes;
    NodePtr rect = nodes.create(PLUGINID_OFX_RECTANGLE);
    ASSERT_TRUE( bool(rect) );
    setDouble(rect, "bottomLeft", { 18., 20. });
    setDouble(rect, "size", { 26., 21. });
    NodePtr tracker = nodes.create(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( bool(tracker) );
    ASSERT_TRUE( tracker->connectInput(rect, 0) );
    NodePtr dot = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(dot) );
    ASSERT_TRUE( dot->connectInput(tracker, 0) );
    KnobBoolPtr extendEdges = boolKnob(tracker, kParamExtendEdgesName);
    ASSERT_TRUE( bool(extendEdges) ) << "the Tracker has no Extend Edges";
    std::dynamic_pointer_cast<KnobChoice>( tracker->getKnobByName(kTrackerParamMotionType) )->setValue(kMotionTypeStabilize);
    selectTransformType(tracker, kTransformTypeTransform);
    setBool(tracker, kParamBlackOutsideName, false);
    setDouble(tracker, kTrackerParamTranslate, { 30., 0. });
    const RectD input = regionOfDefinition(rect);
    ASSERT_FALSE( input.isNull() );
    NodeGroup* group = dynamic_cast<NodeGroup*>( tracker->getEffectInstance().get() );
    ASSERT_TRUE(group);
    // what the Dot reads: the node connected to the Output node inside the Tracker
    const NodePtr output = dot->getInput(0);
    ASSERT_TRUE( bool(output) );
    EXPECT_EQ( group->getOutputNodeInput(false), output ) << "the Dot does not read the output of the Tracker";

    extendEdges->setValue(false);
    const RectD moved = regionOfDefinition(output);
    ASSERT_FALSE( moved.isNull() );
    EXPECT_FALSE( moved.contains(input) ) << "the output " << toString(moved) << " covers the input " << toString(input) << " without Extend Edges";
    extendEdges->setValue(true);
    const RectD extended = regionOfDefinition(output);
    EXPECT_TRUE( extended.contains(input) ) << "Extend Edges: the output " << toString(extended) << " does not cover the input " << toString(input);
    EXPECT_TRUE( extended.contains(moved) ) << "Extend Edges: the output " << toString(extended) << " does not cover the moved input " << toString(moved);
    // ignored with Black Outside
    setBool(tracker, kParamBlackOutsideName, true);
    const RectD blackOutside = regionOfDefinition(output);
    EXPECT_FALSE( blackOutside.contains(input) ) << "Extend Edges with Black Outside: the output " << toString(blackOutside) << " covers the input " << toString(input);
}

// A Tracker saved before it had Extend Edges (by Natron 2.5, or by a 2.6 version before it) has no saved value: it
// loads with Extend Edges off, the default, with no conversion and no change of the serialization version; a Tracker
// saved with it on keeps it
TEST(TrackerExtendEdges, TrackerSavedWithoutItLoadsItOff)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    NodePtr tracker = nodes.create(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( bool(tracker) );
    ASSERT_TRUE( bool( boolKnob(tracker, kParamExtendEdgesName) ) ) << "the Tracker has no Extend Edges";
    // a Tracker with a modified parameter, saved without Extend Edges, as a Natron that did not have it: its parameter
    // is not saved (the Tracker saves its hidden parameters, whose visibility differs from the default)
    boolKnob(tracker, kParamBlackOutsideName)->setValue(false);
    boolKnob(tracker, kParamExtendEdgesName)->setIsPersistent(false);
    const NodeSerialization saved(tracker);
    boolKnob(tracker, kParamExtendEdgesName)->setIsPersistent(true);
    ASSERT_FALSE( saved.hasKnob(kParamExtendEdgesName) ) << "Extend Edges is saved";
    ASSERT_TRUE( saved.hasKnob(kParamBlackOutsideName) );
    const struct { unsigned int version; const char* what; } cases[] = {
        { NODE_SERIALIZATION_INTRODUCES_TRACKER_CONTEXT, "saved by Natron 2.5" }, // the version of 2.5
        { NODE_SERIALIZATION_TRACKER_TRANSFORM_2 - 1, "saved before Transform 2" },
        { NODE_SERIALIZATION_CURRENT_VERSION, "saved with Transform 2" },
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.what);
        NodePtr loaded = loadTracker( nodes, saveAndLoadAsVersion(saved, c.version), std::string("NoExtendEdges") + std::to_string(c.version) );
        ASSERT_TRUE( bool(loaded) );
        EXPECT_FALSE( boolKnob(loaded, kParamBlackOutsideName)->getValue() ) << "the saved Black Outside";
        EXPECT_FALSE( boolKnob(loaded, kParamExtendEdgesName)->getValue() ) << "the Tracker";
        EXPECT_TRUE( boolKnob(loaded, kParamExtendEdgesName)->isEnabled(0) ) << "the Tracker, with Black Outside unchecked";
        NodePtr transform = selectTransformType(loaded, kTransformTypeTransform);
        ASSERT_TRUE( bool(transform) );
        EXPECT_FALSE( boolKnob(transform, kParamExtendEdgesName)->getValue() ) << "the internal Transform";
    }
    // a Tracker saved with no parameter at all
    {
        NodePtr loaded = loadTracker( nodes, std::make_shared<NodeSerialization>(), "NoExtendEdgesEmpty" );
        ASSERT_TRUE( bool(loaded) );
        EXPECT_FALSE( boolKnob(loaded, kParamExtendEdgesName)->getValue() ) << "a Tracker saved without parameters";
    }
    // a Tracker saved with Extend Edges on keeps it, and so does its internal Transform
    boolKnob(tracker, kParamExtendEdgesName)->setValue(true);
    const NodeSerialization savedOn(tracker);
    EXPECT_TRUE( savedOn.hasKnob(kParamExtendEdgesName) );
    NodePtr loaded = loadTracker( nodes, saveAndLoadAsVersion(savedOn, NODE_SERIALIZATION_CURRENT_VERSION), "ExtendEdgesOn" );
    ASSERT_TRUE( bool(loaded) );
    EXPECT_TRUE( boolKnob(loaded, kParamExtendEdgesName)->getValue() ) << "the Tracker";
    NodePtr transform = selectTransformType(loaded, kTransformTypeTransform);
    ASSERT_TRUE( bool(transform) );
    EXPECT_TRUE( boolKnob(transform, kParamExtendEdgesName)->getValue() ) << "the internal Transform";
}
