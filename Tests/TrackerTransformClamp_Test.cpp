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

// The versions of the Tracker (#2916) and the Clamp and Deringing of their internal nodes (#2865):
// - Tracker 1, the Tracker of Natron 2.5, which the projects and PyPlugs of Natron 2.5 create (they save the major),
//   has a Transform 1 and a CornerPin 1 inside and creates them on export: their Clamp limits the output of the filters
//   to the range of the nearby source values, as in Natron 2.5, and it has no Deringing, Downscale Filtering or Extend
//   Edges. It is obsolete: out of the menus, but created by the projects and scripts that ask for it. Nothing is
//   converted when a project loads.
// - Tracker 2, which new Trackers and scripts without a version are, has a Transform 2 and a CornerPin 2 inside and
//   creates them on export: Clamp sets the negative values to 0, and Deringing, which the Tracker has, limits the
//   ringing to the range of the nearby source values, one filtering pass at a time; Clamp and Deringing drive the
//   internal nodes and are copied on export.
// - Tracker 2 also has the Extend Edges of Transform 2 and CornerPin 2 (#2917), off by default and disabled while
//   Black Outside is checked, which drives the internal nodes; a Tracker 2 saved with it off (the default, not
//   saved) loads with it off.
// The tests need openfx-misc: they are skipped without it, and their CornerPin parts without CornerPin 2.2 (the first
// with Deringing) or a CornerPin 2 with Extend Edges (openfx-misc 2026-12-06), their Tracker 1 parts without the
// version 1 of Transform and CornerPin (openfx-misc 2026-11-15).

// ***** BEGIN PYTHON BLOCK *****
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <list>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>

#include <QtCore/QTemporaryDir>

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
#include "Engine/TrackMarker.h"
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

// A node of the major version major of pluginID, as a project's node of an obsolete version is (in the project, which
// destroys it when it resets)
NodePtr
createVersion(const std::string& pluginID,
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

    return app->createNode(args);
}

// The same, destroyed with nodes
NodePtr
createVersion(NatronTest::NodeScope& nodes,
              const std::string& pluginID,
              int major)
{
    return nodes.add( createVersion(pluginID, major) );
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

// A Tracker loaded from serialization as a project loads it: at the saved major (NodeCollectionSerialization)
NodePtr
loadTracker(NatronTest::NodeScope& nodes, const NodeSerializationPtr& serialization, const std::string& name)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( PLUGINID_NATRON_TRACKER, app->getProject() );

    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, serialization->getPluginMajorVersion(), 0);
    args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true); // also the obsolete Tracker 1
    args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
    args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, name);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);

    return nodes.add( app->createNode(args) );
}

// Whether openfx-misc has the major version major of pluginID (getPluginBinary() returns another major without it)
bool
hasMajor(const char* pluginID,
         int major)
{
    const Plugin* plugin = appPTR->getPluginBinary(QString::fromUtf8(pluginID), major, -1, false);

    return plugin && (plugin->getMajorVersion() == major);
}

// Whether openfx-misc has the internal nodes of a Tracker of the major trackerMajor; skips the part otherwise
bool
hasInternalNodes(int trackerMajor)
{
    if ( hasMajor( PLUGINID_OFX_TRANSFORM, trackerTransformMajorVersion(trackerMajor) ) &&
         hasMajor( PLUGINID_OFX_CORNERPIN, trackerCornerPinMajorVersion(trackerMajor) ) ) {
        return true;
    }
    NatronTest::skipPart( "no Transform or CornerPin of the majors of Tracker " + std::to_string(trackerMajor) + " (needs a later openfx-misc)" );

    return false;
}

// The node that the export of tracker creates (TrackerContext::exportTrackDataFromExportOptions())
NodePtr
exportNode(NatronTest::NodeScope& nodes,
           const NodePtr& tracker)
{
    const NodesList before = appPTR->getTopLevelInstance()->getProject()->getNodes();
    NodePtr exported;

    tracker->getTrackerContext()->exportTrackDataFromExportOptions();
    for (const NodePtr& n : appPTR->getTopLevelInstance()->getProject()->getNodes()) {
        if ( std::find(before.begin(), before.end(), n) == before.end() ) {
            exported = nodes.add(n);
        }
    }

    return exported;
}
} // anonymous namespace

// Tracker 1, the Tracker of Natron 2.5, is obsolete: out of the menus (which list the user-creatable plug-ins), but
// created at its major. Tracker 2 is the latest, which a node created without a version is.
TEST(TrackerVersions, Tracker1IsObsolete)
{
    const Plugin* tracker1 = appPTR->getPluginBinary(QString::fromUtf8(PLUGINID_NATRON_TRACKER), kTrackerNodeMajorVersion1, -1, false);
    const Plugin* latest = appPTR->getPluginBinary(QString::fromUtf8(PLUGINID_NATRON_TRACKER), -1, -1, false);

    ASSERT_TRUE(tracker1 && latest);
    EXPECT_EQ(kTrackerNodeMajorVersion1, tracker1->getMajorVersion());
    EXPECT_TRUE( tracker1->getIsDeprecated() );
    EXPECT_FALSE( tracker1->getIsUserCreatable() ) << "Tracker 1 is in the menus";
    EXPECT_EQ(kTrackerNodeMajorVersion, latest->getMajorVersion());
    EXPECT_FALSE( latest->getIsDeprecated() );
    EXPECT_TRUE( latest->getIsUserCreatable() );
}

// The internal Transform and CornerPin of a Tracker, and the node it exports (with its Clamp), are the majors of the
// Tracker's: version 1 in Tracker 1, the latest in Tracker 2. A new major of Transform or CornerPin makes it fail on purpose:
// trackerTransformMajorVersion() and trackerCornerPinMajorVersion() (Engine/TrackerContext.h) must then follow, with a
// new major of the Tracker if a parameter changes its meaning.
TEST(TrackerVersions, InternalAndExportedNodesFollowTheTrackerMajor)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    for (int trackerMajor : { kTrackerNodeMajorVersion1, kTrackerNodeMajorVersion }) {
        SCOPED_TRACE("Tracker " + std::to_string(trackerMajor));
        if ( !hasInternalNodes(trackerMajor) ) {
            continue;
        }
        NodePtr tracker = createVersion(nodes, PLUGINID_NATRON_TRACKER, trackerMajor);
        ASSERT_TRUE( bool(tracker) );
        EXPECT_EQ( trackerMajor, tracker->getMajorVersion() );
        std::dynamic_pointer_cast<KnobChoice>( tracker->getKnobByName(kTrackerParamMotionType) )->setValue(kMotionTypeStabilize);
        boolKnob(tracker, kParamClampName)->setValue(true); // copied on export, with its meaning in that major
        const struct { int type; const char* pluginID; int major; } types[] = {
            { kTransformTypeTransform, PLUGINID_OFX_TRANSFORM, trackerTransformMajorVersion(trackerMajor) },
            { kTransformTypeCornerPin, PLUGINID_OFX_CORNERPIN, trackerCornerPinMajorVersion(trackerMajor) },
        };
        for (const auto& t : types) {
            SCOPED_TRACE(t.pluginID);
            if (trackerMajor == kTrackerNodeMajorVersion) {
                EXPECT_EQ( latestMajor(t.pluginID), t.major ) << "Tracker 2 does not use the latest major";
            } else {
                EXPECT_EQ(1, t.major);
            }
            NodePtr internal = selectTransformType(tracker, t.type);
            ASSERT_TRUE( bool(internal) );
            EXPECT_EQ( t.pluginID, internal->getPluginID() );
            EXPECT_EQ( t.major, internal->getMajorVersion() ) << "the internal node";
            NodePtr exported = exportNode(nodes, tracker);
            ASSERT_TRUE( bool(exported) ) << "nothing exported";
            EXPECT_EQ( t.pluginID, exported->getPluginID() );
            EXPECT_EQ( t.major, exported->getMajorVersion() ) << "the exported node";
            EXPECT_TRUE( boolKnob(exported, kParamClampName)->getValue() ) << "the exported node's Clamp";
        }
    }
    // Transform 2 is the first with Deringing: Tracker 2 must not use an older one
    EXPECT_GE(trackerTransformMajorVersion(kTrackerNodeMajorVersion), 2);
}

// Tracker 1 has the filtering parameters of Natron 2.5: Clamp, which drives its internal Transform 1 and CornerPin 1,
// and no Deringing, Downscale Filtering or Extend Edges; the internal nodes keep their default Downscale Filtering,
// Supersampling, as Natron 2.5 filtered. Tracker 2 has all of them.
TEST(TrackerVersions, Tracker1HasTheParametersOfNatron25)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    if ( !hasInternalNodes(kTrackerNodeMajorVersion1) ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    NodePtr tracker = createVersion(nodes, PLUGINID_NATRON_TRACKER, kTrackerNodeMajorVersion1);
    ASSERT_TRUE( bool(tracker) );
    for ( const char * name : { kParamDeringingName, "downscaleFiltering", "extendEdges" } ) {
        EXPECT_FALSE( bool( tracker->getKnobByName(name) ) ) << "Tracker 1 has " << name;
    }
    KnobBoolPtr clamp = boolKnob(tracker, kParamClampName);
    ASSERT_TRUE( bool(clamp) );
    EXPECT_FALSE( clamp->getValue() );
    NodePtr transform = selectTransformType(tracker, kTransformTypeTransform);
    NodePtr cornerPin = selectTransformType(tracker, kTransformTypeCornerPin);
    ASSERT_TRUE(transform && cornerPin);
    for (const NodePtr& internal : { transform, cornerPin }) {
        SCOPED_TRACE( internal->getPluginID() );
        KnobChoicePtr downscale = std::dynamic_pointer_cast<KnobChoice>( internal->getKnobByName("downscaleFiltering") );
        if (downscale) {
            EXPECT_EQ( "supersampling", downscale->getEntry( downscale->getValue() ).id ) << "the internal node";
        }
        for (bool on : { true, false }) {
            clamp->setValue(on);
            EXPECT_EQ( on, boolKnob(internal, kParamClampName)->getValue() ) << "the internal node's Clamp";
        }
    }
    NodePtr tracker2 = createVersion(nodes, PLUGINID_NATRON_TRACKER, kTrackerNodeMajorVersion);
    ASSERT_TRUE( bool(tracker2) );
    EXPECT_TRUE( bool( tracker2->getKnobByName(kParamDeringingName) ) ) << "Tracker 2 has no Deringing";
    EXPECT_TRUE( bool( tracker2->getKnobByName("downscaleFiltering") ) ) << "Tracker 2 has no Downscale Filtering";
    EXPECT_TRUE( bool( tracker2->getKnobByName("extendEdges") ) ) << "Tracker 2 has no Extend Edges";
}

// Tracker 1 with Clamp renders as Transform 1 and CornerPin 1 with Clamp (Natron 2.5), and Tracker 2 as Transform 2
// and CornerPin 2: a sharp filter rotating and scaling up an image with a component above 1 and a negative one, whose
// Clamp in version 1 keeps the negative values that the source has, and in version 2 sets them to 0. Each Tracker is
// compared with its version of the plug-in, with the same parameters, and must differ from the other version.
TEST(TrackerVersions, TrackerRendersAsItsVersionOfThePlugins)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN, PLUGINID_OFX_RECTANGLE }, "openfx-misc") ) {
        return;
    }
    if ( !hasInternalNodes(kTrackerNodeMajorVersion1) || !hasInternalNodes(kTrackerNodeMajorVersion) ) {
        return;
    }
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const NatronTest::ProjectResetScope resetProject;
    project->reset(false, true);
    project->setAutoSetProjectFormatEnabled(true);
    project->setOrAddProjectFormat( Format(0, 0, 64, 64, "TrackerVersions", 1.) );
    NatronTest::NodeScope nodes;
    NodePtr rect = nodes.create(PLUGINID_OFX_RECTANGLE);
    ASSERT_TRUE( bool(rect) );
    setDouble(rect, "bottomLeft", { 18., 20. });
    setDouble(rect, "size", { 26., 21. });
    setDouble(rect, "color1", { 2., -0.5, 1., 1. });
    setDouble(rect, "color0", { 0.1, 0.3, 0., 0.2 });
    constexpr double kTolerance = 1e-6; // the same image, within rounding
    constexpr double kDiffers = 0.1; // the two Clamps differ by 0.5 where the source is negative
    constexpr int kLanczos4 = 10; // FilterEnum
    const double to[4][2] = { { -3.2, 1.1 }, { 70.4, -4.3 }, { 72.9, 75.6 }, { -6.1, 69.8 } };
    for (int type : { kTransformTypeTransform, kTransformTypeCornerPin }) {
        const char* pluginID = (type == kTransformTypeTransform) ? PLUGINID_OFX_TRANSFORM : PLUGINID_OFX_CORNERPIN;
        // the geometry, on the Tracker and on the plug-ins: rotated and scaled up
        auto setGeometry = [&](const NodePtr & n) {
            if (type == kTransformTypeTransform) {
                setDouble(n, "translate", { 0.37, 0.61 });
                setDouble(n, "rotate", { 13. });
                setDouble(n, "scale", { 1.25, 1.25 });
                setDouble(n, "center", { 32., 32. });
            } else {
                const double from[4][2] = { { 0., 0. }, { 64., 0. }, { 64., 64. }, { 0., 64. } };
                for (int i = 0; i < 4; ++i) {
                    setDouble(n, ( "from" + std::to_string(i + 1) ).c_str(), { from[i][0], from[i][1] });
                    setDouble(n, ( "to" + std::to_string(i + 1) ).c_str(), { to[i][0], to[i][1] });
                }
            }
            setChoice(n, "filter", kLanczos4);
            setBool(n, kParamClampName, true);
            setDouble(n, "motionBlur", { 0. });
        };
        std::map<int, ImagePtr> plugins; // by major
        for (int major : { 1, 2 }) {
            NodePtr n = createVersion(nodes, pluginID, major);
            ASSERT_TRUE( n && (n->getMajorVersion() == major) );
            n->connectInput(rect, 0);
            setGeometry(n);
            plugins[major] = renderFrame(n);
            ASSERT_TRUE( bool(plugins[major]) ) << pluginID << " " << major << ": render failed";
        }
        for (int trackerMajor : { kTrackerNodeMajorVersion1, kTrackerNodeMajorVersion }) {
            SCOPED_TRACE( std::string(pluginID) + ", Tracker " + std::to_string(trackerMajor) );
            NodePtr tracker = createVersion(nodes, PLUGINID_NATRON_TRACKER, trackerMajor);
            ASSERT_TRUE( bool(tracker) );
            ASSERT_TRUE( tracker->connectInput(rect, 0) );
            NodePtr dot = nodes.create(PLUGINID_NATRON_DOT);
            ASSERT_TRUE( dot && dot->connectInput(tracker, 0) );
            std::dynamic_pointer_cast<KnobChoice>( tracker->getKnobByName(kTrackerParamMotionType) )->setValue(kMotionTypeStabilize);
            selectTransformType(tracker, type);
            setGeometry(tracker);
            // what the Dot reads: the node connected to the Output node inside the Tracker
            ImagePtr rendered = renderFrame( dot->getInput(0) );
            ASSERT_TRUE( bool(rendered) ) << "render failed";
            const int sameMajor = (trackerMajor == kTrackerNodeMajorVersion1) ? 1 : 2;
            const ImageDifference same = compareImages(plugins[sameMajor], rendered, kTolerance);
            EXPECT_FALSE(same.boundsDiffer) << "not the bounds of version " << sameMajor;
            EXPECT_LE(same.maxAbs, kTolerance) << "not version " << sameMajor << ": " << same.pixelsAbove << " of " << same.pixels << " pixels differ";
            const ImageDifference other = compareImages(plugins[3 - sameMajor], rendered, kTolerance);
            EXPECT_GT(other.maxAbs, kDiffers) << "renders as version " << (3 - sameMajor) << " too";
        }
    }
}

// Tracker 2 has the Deringing of Transform 2, which drives its internal Transform, and its CornerPin when the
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

// The export of Tracker 2 copies Clamp and Deringing, with the other filtering parameters, to the exported node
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

// A Tracker saved by Natron 2.5 (major 1, NodeSerialization version 15) loads as Tracker 1, with its Clamp as saved
// (its value and animation): nothing is converted. A Tracker 2 saved since loads as Tracker 2.
TEST(TrackerVersions, SavedTrackersKeepTheirMajorAndClamp)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    if ( !hasInternalNodes(kTrackerNodeMajorVersion1) ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const struct { int major; unsigned int version; const char* what; } cases[] = {
        { kTrackerNodeMajorVersion1, NODE_SERIALIZATION_INTRODUCES_TRACKER_CONTEXT, "saved by Natron 2.5" }, // the version of 2.5
        { kTrackerNodeMajorVersion1, NODE_SERIALIZATION_CURRENT_VERSION, "Tracker 1 saved now" },
        { kTrackerNodeMajorVersion, NODE_SERIALIZATION_CURRENT_VERSION, "Tracker 2 saved now" },
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.what);
        NodePtr tracker = createVersion(nodes, PLUGINID_NATRON_TRACKER, c.major);
        ASSERT_TRUE( bool(tracker) );
        KnobBoolPtr clamp = boolKnob(tracker, kParamClampName);
        ASSERT_TRUE( bool(clamp) );
        clamp->setValueAtTime(1., false, ViewSpec::all(), 0);
        clamp->setValueAtTime(10., true, ViewSpec::all(), 0);
        const NodeSerialization saved(tracker);
        EXPECT_EQ( c.major, saved.getPluginMajorVersion() );
        NodePtr loaded = loadTracker( nodes, saveAndLoadAsVersion(saved, c.version), std::string("Loaded") + std::to_string(c.major) + "v" + std::to_string(c.version) );
        ASSERT_TRUE( bool(loaded) );
        EXPECT_EQ( c.major, loaded->getMajorVersion() );
        KnobBoolPtr loadedClamp = boolKnob(loaded, kParamClampName);
        ASSERT_TRUE( bool(loadedClamp) );
        EXPECT_TRUE( loadedClamp->isAnimated(0) ) << "Clamp";
        EXPECT_FALSE( loadedClamp->getValueAtTime(1.) ) << "Clamp at frame 1";
        EXPECT_TRUE( loadedClamp->getValueAtTime(10.) ) << "Clamp at frame 10";
        EXPECT_EQ( c.major == kTrackerNodeMajorVersion, bool( boolKnob(loaded, kParamDeringingName) ) ) << "Deringing";
        KnobBoolPtr loadedDeringing = boolKnob(loaded, kParamDeringingName);
        if (loadedDeringing) {
            EXPECT_FALSE( loadedDeringing->isAnimated(0) || loadedDeringing->getValueAtTime(10.) ) << "Deringing";
        }
        NodePtr transform = selectTransformType(loaded, kTransformTypeTransform);
        ASSERT_TRUE( bool(transform) );
        EXPECT_EQ( trackerTransformMajorVersion(c.major), transform->getMajorVersion() ) << "the internal Transform";
        EXPECT_TRUE( boolKnob(transform, kParamClampName)->getValueAtTime(10.) ) << "the internal Transform's Clamp";
    }
}

namespace {
// A track: its position at frames 1 (the reference) and 2
struct TrackMotion
{
    double x1, y1, x2, y2;
};

// The Fitting Error at frame 2 of a Tracker of the major major, solved for tracks in a 1000x500 image, with Robust
// Model robust, Warn If Error Is Above warnAbove, and whether it warns (the "Incorrect model" warning). A Tracker 1 is saved
// and loaded as a project of Natron 2.5 loads it, before the solve.
void
solveFittingError(NatronTest::NodeScope& nodes,
                  int major,
                  int transformType,
                  bool robust,
                  const std::vector<TrackMotion>& tracks,
                  double warnAbove,
                  double* fittingErrorAt2,
                  bool* warns)
{
    *fittingErrorAt2 = -1.;
    *warns = false;
    NodePtr tracker = createVersion(nodes, PLUGINID_NATRON_TRACKER, major);
    ASSERT_TRUE( bool(tracker) );
    setBool(tracker, "autoComputeransform", false); // kTrackerParamAutoGenerateTransform: the test solves
    setBool(tracker, "robustModel", robust);
    setDouble(tracker, "fittingErrorWarnAbove", { warnAbove });
    setChoice(tracker, kTrackerParamMotionType, kMotionTypeStabilize);
    ASSERT_TRUE( bool( selectTransformType(tracker, transformType) ) );
    KnobIntPtr referenceFrame = std::dynamic_pointer_cast<KnobInt>( tracker->getKnobByName("referenceFrame") );
    ASSERT_TRUE( bool(referenceFrame) );
    referenceFrame->setValue(1);
    for (const TrackMotion& t : tracks) {
        KnobDoublePtr center = tracker->getTrackerContext()->createMarker()->getCenterKnob();
        center->setValueAtTime(1., t.x1, ViewSpec::all(), 0);
        center->setValueAtTime(1., t.y1, ViewSpec::all(), 1);
        center->setValueAtTime(2., t.x2, ViewSpec::all(), 0);
        center->setValueAtTime(2., t.y2, ViewSpec::all(), 1);
    }
    NodePtr solved = tracker;
    if (major == kTrackerNodeMajorVersion1) {
        solved = loadTracker( nodes, saveAndLoadAsVersion(NodeSerialization(tracker), NODE_SERIALIZATION_INTRODUCES_TRACKER_CONTEXT), tracker->getScriptName() + "_25" );
        ASSERT_TRUE( bool(solved) );
        ASSERT_EQ( kTrackerNodeMajorVersion1, solved->getMajorVersion() );
    }
    solved->getTrackerContext()->solveTransformParams();
    KnobDoublePtr fittingError = std::dynamic_pointer_cast<KnobDouble>( solved->getKnobByName("fittingError") );
    KnobIPtr warning = solved->getKnobByName("fittingErrorWarning");
    ASSERT_TRUE(fittingError && warning);
    *fittingErrorAt2 = fittingError->getValueAtTime(2., 0);
    *warns = !warning->getIsSecret();
}
} // anonymous namespace

// The Fitting Error is the distance between the tracks and their reference points moved by the model (the root mean
// square over the tracks, weighted with Robust Model), and a Tracker 1, which the projects and PyPlugs of Natron 2.5
// create, reports the one of Natron 2.5.0, so that their Warn If Error Is Above warns as it did (#2579). The values
// of a Tracker 1 are those that v2.5.0's code gave on the same tracks (ModelSearch.Natron25FittingError, Tracker_Test.cpp);
// those of a Tracker 2 were measured (the least-squares Transform ones agree with a separate least-squares fit to
// 1e-15), except the first case:
// - four tracks around (500, 250), at (+-100, 0) and (0, +-100) from it, move by (+-8, 0) and (0, -+8): the least-squares
//   similarity is the identity, and each track is 8 pixels from its reference point. Natron 2.5 reported the RMS of the
//   solver's errors 8 / (1 + 1) = 4 pixels normalized by max(w, h) = 1000 and converted back with w / 2: 2. With Warn If
//   Error Is Above at 3, a Tracker 1 doesn't warn and a Tracker 2 does;
// - five Transform tracks moving by (5, 3) with noise, one of them 3.6 pixels off, with Robust Model off and on, and the
//   same with that track 20 pixels off, which 2.5 left out of the least-squares RMS;
// - six CornerPin tracks moving by (4, -2) with noise, one of them 2.9 pixels off, with Robust Model off and on;
// - the minimal tracks, two for a Transform and four for a CornerPin (Robust Model on, which 2.5 ignored there): the
//   model fits them exactly, and both Trackers report about 0 (v2.5.0's code gave 2e-14 and 4e-14);
// - the four symmetric tracks moving by 12 pixels instead of 8, with Warn If Error Is Above at 2: each track is
//   12 pixels from its reference point, or 3 on 2.5's scale, above 2.5's inlier threshold (about 2.45), so that
//   no track is close to the model. Natron 2.5 reported NaN and didn't warn; a Tracker 1 reports the RMS over all
//   the tracks, 3, and warns, the one departure from Natron 2.5.
// Without the fix, both Trackers reported #3055's values: half the distance, over all the tracks.
TEST(TrackerVersions, FittingErrorIsTheDistanceOrTheOneOfNatron25)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const NatronTest::ProjectResetScope resetProject;
    project->reset(false, true);
    project->setAutoSetProjectFormatEnabled(true);
    project->setOrAddProjectFormat( Format(0, 0, 1000, 500, "FittingError", 1.) );
    NatronTest::NodeScope nodes;
    const std::vector<TrackMotion> symmetric = {
        { 400., 250., 392., 250. }, { 600., 250., 608., 250. }, { 500., 150., 500., 158. }, { 500., 350., 500., 342. },
    };
    const double transformRef[5][2] = { { 300., 200. }, { 700., 220. }, { 500., 400. }, { 450., 100. }, { 600., 300. } };
    const double transformNoise[5][2] = { { 0.5, -0.3 }, { -0.4, 0.2 }, { 0.3, 0.6 }, { -0.6, -0.1 }, { 3., -2. } };
    std::vector<TrackMotion> transform, transformOutlier;
    for (int i = 0; i < 5; ++i) {
        const double* r = transformRef[i];
        transform.push_back( { r[0], r[1], r[0] + 5. + transformNoise[i][0], r[1] + 3. + transformNoise[i][1] } );
        transformOutlier.push_back( { r[0], r[1], r[0] + 5. + (i == 4 ? 20. : transformNoise[i][0]), r[1] + 3. + (i == 4 ? 0. : transformNoise[i][1]) } );
    }
    const double cornerPinRef[6][2] = { { 100., 100. }, { 900., 120. }, { 880., 420. }, { 120., 400. }, { 500., 250. }, { 300., 300. } };
    const double cornerPinNoise[6][2] = { { 0.4, 0.1 }, { -0.3, 0.5 }, { 0.2, -0.4 }, { -0.5, -0.2 }, { 0.1, 0.3 }, { 2.5, 1.5 } };
    std::vector<TrackMotion> cornerPin;
    for (int i = 0; i < 6; ++i) {
        const double* r = cornerPinRef[i];
        cornerPin.push_back( { r[0], r[1], r[0] + 4. + cornerPinNoise[i][0], r[1] - 2. + cornerPinNoise[i][1] } );
    }
    const std::vector<TrackMotion> minimalTransform = { { 300., 200., 305.5, 203.2 }, { 700., 220., 704.6, 223.1 } };
    const std::vector<TrackMotion> minimalCornerPin(cornerPin.begin(), cornerPin.begin() + 4);
    const std::vector<TrackMotion> noTrackClose = {
        { 400., 250., 388., 250. }, { 600., 250., 612., 250. }, { 500., 150., 500., 162. }, { 500., 350., 500., 338. },
    };
    const struct
    {
        const char* what;
        int transformType;
        bool robust;
        const std::vector<TrackMotion>* tracks;
        double natron25; // Tracker 1
        double distance; // Tracker 2
        double warnAbove;
    } cases[] = {
        { "symmetric Transform", kTransformTypeTransform, false, &symmetric, 2., 8., 3. },
        { "Transform", kTransformTypeTransform, false, &transform, 0.37433671741912561, 1.4980124163542758, 3. },
        { "Transform, Robust Model", kTransformTypeTransform, true, &transform, 0.16167560744748524, 1.1818292578314145, 3. },
        { "Transform with an outlier", kTransformTypeTransform, false, &transformOutlier, 1.127001710302884, 7.6407532079764051, 3. },
        { "Transform with an outlier, Robust Model", kTransformTypeTransform, true, &transformOutlier, 0.8059079906178096, 6.1222823769112855, 3. },
        { "CornerPin", kTransformTypeCornerPin, false, &cornerPin, 0.50318236975074371, 1.0067360931372857, 3. },
        { "CornerPin, Robust Model", kTransformTypeCornerPin, true, &cornerPin, 0.20276426243309273, 0.97581106351587721, 3. },
        { "2 Transform tracks", kTransformTypeTransform, false, &minimalTransform, 0., 0., 3. },
        { "4 CornerPin tracks, Robust Model", kTransformTypeCornerPin, true, &minimalCornerPin, 0., 0., 3. },
        { "Transform with no track close to the model", kTransformTypeTransform, false, &noTrackClose, 3., 12., 2. },
    };
    for (int major : { kTrackerNodeMajorVersion1, kTrackerNodeMajorVersion }) {
        SCOPED_TRACE("Tracker " + std::to_string(major));
        if ( !hasInternalNodes(major) ) {
            continue;
        }
        for (const auto& c : cases) {
            SCOPED_TRACE(c.what);
            double fittingError;
            bool warns;
            solveFittingError(nodes, major, c.transformType, c.robust, *c.tracks, c.warnAbove, &fittingError, &warns);
            const double expected = (major == kTrackerNodeMajorVersion1) ? c.natron25 : c.distance;
            EXPECT_NEAR(expected, fittingError, 1e-6) << "Fitting Error " << std::setprecision(17) << fittingError;
            EXPECT_EQ(expected >= c.warnAbove, warns) << "the Incorrect model warning";
        }
    }
}

// The default of Warn If Error Is Above depends on the major (#2579): 2 pixels on the distance of a Tracker 2, and 1 on
// the Fitting Error of Natron 2.5 in a Tracker 1. Projects don't save a parameter at its default, so a Tracker of a
// project of Natron 2.5 that left it there loads with 1, the default of Natron 2.5.
TEST(TrackerVersions, WarnIfErrorIsAboveDefaultOfEachMajor)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const struct { int major; double defaultValue; } cases[] = {
        { kTrackerNodeMajorVersion1, 1. },
        { kTrackerNodeMajorVersion, 2. },
    };
    for (const auto& c : cases) {
        SCOPED_TRACE("Tracker " + std::to_string(c.major));
        if ( !hasInternalNodes(c.major) ) {
            continue;
        }
        NodePtr tracker = createVersion(nodes, PLUGINID_NATRON_TRACKER, c.major);
        ASSERT_TRUE( bool(tracker) );
        KnobDoublePtr warnAbove = std::dynamic_pointer_cast<KnobDouble>( tracker->getKnobByName("fittingErrorWarnAbove") );
        ASSERT_TRUE( bool(warnAbove) );
        EXPECT_EQ( c.defaultValue, warnAbove->getDefaultValue(0) );
        EXPECT_EQ( c.defaultValue, warnAbove->getValue() );
        if (c.major != kTrackerNodeMajorVersion1) {
            continue;
        }
        // saved as Natron 2.5 saves it: without the parameter, at its default
        const NodeSerializationPtr saved = saveAndLoadAsVersion(NodeSerialization(tracker), NODE_SERIALIZATION_INTRODUCES_TRACKER_CONTEXT);
        ASSERT_TRUE( bool(saved) );
        for (const KnobSerializationPtr& k : saved->getKnobsValues()) {
            EXPECT_NE( "fittingErrorWarnAbove", k->getName() ) << "a parameter at its default is saved";
        }
        NodePtr loaded = loadTracker(nodes, saved, "LoadedDefault25");
        ASSERT_TRUE( bool(loaded) );
        KnobDoublePtr loadedWarnAbove = std::dynamic_pointer_cast<KnobDouble>( loaded->getKnobByName("fittingErrorWarnAbove") );
        ASSERT_TRUE( bool(loadedWarnAbove) );
        EXPECT_EQ( 1., loadedWarnAbove->getValue() ) << "a Tracker of Natron 2.5 at the default";
    }
}

// Projects saved as .ntp and as Python (whose script creates the nodes as a PyPlug does, with their major) keep the
// major of their Trackers; a script that creates a Tracker without a version gets Tracker 2, and one that asks for
// version 1 (as the PyPlugs and Python projects of Natron 2.5 do) gets Tracker 1.
TEST(TrackerVersions, ProjectsAndScriptsCreateTheirMajor)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    if ( !hasInternalNodes(kTrackerNodeMajorVersion1) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const struct { ProjectFileFormatEnum format; const char* fileName; } formats[] = {
        { eProjectFileFormatText, "TrackerVersions.ntp" },
        { eProjectFileFormatPython, "TrackerVersions.py" },
    };
    for (const auto& f : formats) {
        SCOPED_TRACE(f.fileName);
        project->resetProject();
        for (int major : { kTrackerNodeMajorVersion1, kTrackerNodeMajorVersion }) {
            NodePtr tracker = createVersion(PLUGINID_NATRON_TRACKER, major);
            ASSERT_TRUE( bool(tracker) );
            tracker->setScriptName("SavedTracker" + std::to_string(major));
            boolKnob(tracker, kParamClampName)->setValue(true);
        }
        QString savedPath;
        ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8(f.fileName), &savedPath, f.format ) );
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(f.fileName) ) );
        for (int major : { kTrackerNodeMajorVersion1, kTrackerNodeMajorVersion }) {
            NodePtr loaded = project->getNodeByName("SavedTracker" + std::to_string(major));
            ASSERT_TRUE( bool(loaded) ) << "Tracker " << major;
            EXPECT_EQ( major, loaded->getMajorVersion() );
            EXPECT_TRUE( boolKnob(loaded, kParamClampName)->getValue() ) << "Tracker " << major << ": Clamp";
        }
    }

    project->resetProject();
    AppInstancePtr app = appPTR->getTopLevelInstance();
    const std::string app_ = app->getAppIDString();
    const std::string trackerID = PLUGINID_NATRON_TRACKER;
    const std::string script =
        "t = " + app_ + ".createNode('" + trackerID + "')\n"
        "t.setScriptName('ScriptTracker')\n"
        "t1 = " + app_ + ".createNode('" + trackerID + "', 1)\n"
        "t1.setScriptName('ScriptTracker1')\n";
    std::string err, output;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, &output) ) << err;
    NodePtr scripted = project->getNodeByName("ScriptTracker");
    NodePtr scripted1 = project->getNodeByName("ScriptTracker1");
    ASSERT_TRUE(scripted && scripted1);
    EXPECT_EQ( kTrackerNodeMajorVersion, scripted->getMajorVersion() ) << "without a version";
    EXPECT_EQ( kTrackerNodeMajorVersion1, scripted1->getMajorVersion() ) << "version 1";
    project->resetProject();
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

// A Tracker 2 saved without a value for Extend Edges (off, the default, is not saved) loads with it off; a Tracker
// saved with it on keeps it (a Tracker of Natron 2.5 is a Tracker 1, which has no Extend Edges: TrackerVersions)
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
    // a Tracker with a modified parameter, saved without Extend Edges: its parameter is not saved (the Tracker saves its hidden parameters, whose visibility differs from the default)
    boolKnob(tracker, kParamBlackOutsideName)->setValue(false);
    boolKnob(tracker, kParamExtendEdgesName)->setIsPersistent(false);
    const NodeSerialization saved(tracker);
    boolKnob(tracker, kParamExtendEdgesName)->setIsPersistent(true);
    ASSERT_FALSE( saved.hasKnob(kParamExtendEdgesName) ) << "Extend Edges is saved";
    ASSERT_TRUE( saved.hasKnob(kParamBlackOutsideName) );
    const struct { unsigned int version; const char* what; } cases[] = {
        { NODE_SERIALIZATION_CURRENT_VERSION, "saved without it" },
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
