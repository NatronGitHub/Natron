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

// What the paint strokes of a RotoPaint node render, on a background with a dark and a bright region (a Rectangle on a
// Constant), as the RotoPaint scenes of Natron-Tests (TestRotoParity) measure them:
// - a Smear stroke drags the colours under it along the stroke (#2396);
// - a Clone stroke clones the frame given by its time offset, relative to the current frame or absolute (#2416);
// - the brush: the profile of a soft dab (#2398), the last dab of a stroke whose length is a multiple of the spacing
//   (#2419), the spacing when the pressure alters the size (#2421), a spacing above 1 (#2330), and the visible portion
//   (#2422), with the values of the reference host's renders of the same scenes, and a strong Blur stroke near the
//   edge of the image (#2420);
//   strokes of Natron 2.5 projects keep the Natron 2.5 brush (a hidden parameter), its hard dabs included (#2510);
// - the interactive render of a stroke on an RGB image, and a Blur stroke loaded from a project;
// - a Sharpen stroke is an unsharp mask, as the reference host's Sharpen brush (#1909);
// - a Clone stroke whose rotated and scaled source doesn't cover it extends the edges of the source (#2417), and a
//   pasted Clone stroke clones as the stroke it copies;
// - a new Clone or Reveal stroke rotates its source about the centre of the format of its input, and its Transform node
//   about its Center, also when it is pasted, loaded, or its Time Offset Mode changes (#2492);
// - a new Clone stroke clones the foreground, as the reference host's Clone tool: over a shape, it copies the shape (#2485);
// - a Clone stroke of a transformed image resamples it once, the transforms concatenated (#2489);
// - the mask input of the internal Roto node of a shape is optional, and the shape renders on an alpha-only background.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <cmath>
#include <list>
#include <memory>
#include <set>
#include <string>
#include <utility> // pair
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QByteArray>
#include <QtCore/QFile>
#include <QtCore/QString>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Bezier.h"
#include "Engine/Curve.h"
#include "Engine/EffectInstance.h"
#include "Engine/Format.h"
#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoLayer.h"
#include "Engine/RotoPoint.h"
#include "Engine/RotoStrokeItem.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
const char* const kRectanglePluginID = "net.sf.openfx.Rectangle";
// The rendered window: the scenes are in the square from (0, 0) to (100, 100)
const RectI kWindow(0, 0, 100, 100);
// The colours of the background (red channel)
const double kDark = 0.1;
const double kBright = 0.9;

// Renders the output of node over kWindow at time, view 0 and full scale: a null image if the render failed
ImagePtr
renderAt(const NodePtr& node,
         double time)
{
    return NatronTestPlugin::renderFrame(node, time, true, AbortableRenderInfoPtr(), &kWindow);
}

// The red channel of an image at pixel (x, y), -1 outside its bounds or without image
double
redAt(const ImagePtr& image,
      int x,
      int y)
{
    if ( !image || !image->getBounds().contains(x, y) ) {
        return -1.;
    }
    Image::ReadAccess access = image->getReadRights();

    return reinterpret_cast<const float*>( access.pixelAt(x, y) )[0];
}

// The alpha of an image at pixel (x, y), -1 outside its bounds or without image
double
alphaAt(const ImagePtr& image,
        int x,
        int y)
{
    if ( !image || !image->getBounds().contains(x, y) || (image->getComponentsCount() != 4) ) {
        return -1.;
    }
    Image::ReadAccess access = image->getReadRights();

    return reinterpret_cast<const float*>( access.pixelAt(x, y) )[3];
}

// A rectangle (x1, y1, x2, y2) at a frame
struct Box
{
    double time;
    double x1, y1, x2, y2;
};

class RotoPaintStrokeRenderTest
    : public testing::Test
{
protected:
    virtual void SetUp() OVERRIDE FINAL
    {
        // Every stroke is rendered by OpenFX nodes (see RotoDrawableItem::createNodes()), clones through Transform,
        // TimeOffset and FrameHold. Without them, the test is skipped: its body does not run.
        (void)NatronTest::requirePlugins({
            PLUGINID_OFX_MERGE, PLUGINID_OFX_ROTO, PLUGINID_OFX_CONSTANT, kRectanglePluginID,
            PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_TIMEOFFSET, PLUGINID_OFX_FRAMEHOLD }, "openfx-misc");
    }

    // A dark Constant with a bright Rectangle, at the given positions over time (a single one does not animate). A
    // null node if it cannot be made (a failure is recorded).
    NodePtr makeBackground(const std::vector<Box>& boxes)
    {
        NodePtr constant = create(PLUGINID_OFX_CONSTANT);
        NodePtr rectangle = create(kRectanglePluginID);
        if ( !constant || !rectangle || !rectangle->connectInput(constant, 0) ) {
            ADD_FAILURE() << "cannot make the background";

            return NodePtr();
        }
        KnobColorPtr color = std::dynamic_pointer_cast<KnobColor>( constant->getKnobByName("color") );
        KnobColorPtr color1 = std::dynamic_pointer_cast<KnobColor>( rectangle->getKnobByName("color1") );
        KnobDoublePtr bottomLeft = std::dynamic_pointer_cast<KnobDouble>( rectangle->getKnobByName("bottomLeft") );
        KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( rectangle->getKnobByName("size") );
        KnobDoublePtr softness = std::dynamic_pointer_cast<KnobDouble>( rectangle->getKnobByName("softness") );
        if (!color || !color1 || !bottomLeft || !size || !softness) {
            ADD_FAILURE() << "Constant or Rectangle parameters not found";

            return NodePtr();
        }
        for (int i = 0; i < 3; ++i) {
            color->setValue(kDark, ViewSpec::all(), i);
            color1->setValue(kBright, ViewSpec::all(), i);
        }
        color->setValue(1., ViewSpec::all(), 3);
        color1->setValue(1., ViewSpec::all(), 3);
        softness->setValue(0.);
        // the RoD of the Constant, without the transparent border that the Rectangle adds around itself (the reference
        // host's has none): a blur that extends the image beyond its edges would spread it
        KnobBoolPtr expandRoD = std::dynamic_pointer_cast<KnobBool>( rectangle->getKnobByName("expandRoD") );
        if (expandRoD) {
            expandRoD->setValue(false);
        }
        for (const Box& box : boxes) {
            if (boxes.size() == 1) {
                bottomLeft->setValues(box.x1, box.y1, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
                size->setValues(box.x2 - box.x1, box.y2 - box.y1, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
            } else {
                bottomLeft->setValueAtTime(box.time, box.x1, ViewSpec::all(), 0);
                bottomLeft->setValueAtTime(box.time, box.y1, ViewSpec::all(), 1);
                size->setValueAtTime(box.time, box.x2 - box.x1, ViewSpec::all(), 0);
                size->setValueAtTime(box.time, box.y2 - box.y1, ViewSpec::all(), 1);
            }
        }

        return rectangle;
    }

    // Gives the background (made by makeBackground()) the format (0, 0, width, height), through the extent of its
    // Constant
    static bool setBackgroundFormat(const NodePtr& background,
                                    double width,
                                    double height)
    {
        const NodePtr constant = background ? background->getInput(0) : NodePtr();
        KnobChoicePtr extent = constant ? std::dynamic_pointer_cast<KnobChoice>( constant->getKnobByName("extent") ) : KnobChoicePtr();
        KnobBoolPtr reformat = constant ? std::dynamic_pointer_cast<KnobBool>( constant->getKnobByName("reformat") ) : KnobBoolPtr();
        KnobDoublePtr bottomLeft = constant ? std::dynamic_pointer_cast<KnobDouble>( constant->getKnobByName("bottomLeft") ) : KnobDoublePtr();
        KnobDoublePtr size = constant ? std::dynamic_pointer_cast<KnobDouble>( constant->getKnobByName("size") ) : KnobDoublePtr();
        if (!extent || !reformat || !bottomLeft || !size) {
            return false;
        }
        extent->setValueFromID("size", 0);
        reformat->setValue(true);
        bottomLeft->setValues(0., 0., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        size->setValues(width, height, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        const RectI format = background->getEffectInstance()->getOutputFormat();

        return (format.x1 == 0) && (format.y1 == 0) && (format.x2 == width) && (format.y2 == height);
    }

    // A RotoPaint node on background, with a hard stroke of the given type and size through points (at the pressures
    // given, 1 without), drawn on every frame. A null stroke if it cannot be made (a failure is recorded).
    // viewerOrder: made as the viewer's paint tools make it (RotoPaintInteract::makeStroke(): its nodes made unconnected,
    // its new-stroke defaults set, then added to the RotoPaint node, which connects them), else as Python does
    // (RotoContext::makeStroke()).
    RotoStrokeItemPtr makeStroke(const NodePtr& background,
                                 RotoStrokeType type,
                                 double brushSize,
                                 const std::vector<Point>& points,
                                 const std::vector<double>& pressures = std::vector<double>(),
                                 bool viewerOrder = false)
    {
        _rotoPaint = create(PLUGINID_NATRON_ROTOPAINT);
        if ( !_rotoPaint || !_rotoPaint->connectInput(background, 0) || !_rotoPaint->getRotoContext() ) {
            ADD_FAILURE() << "cannot make the RotoPaint node";

            return RotoStrokeItemPtr();
        }
        const RotoContextPtr context = _rotoPaint->getRotoContext();
        RotoStrokeItemPtr stroke;
        if (viewerOrder) {
            stroke.reset( new RotoStrokeItem( type, context, context->generateUniqueName("Stroke"), RotoLayerPtr() ) );
            stroke->createNodes(false);
            stroke->setNewStrokeDefaults();
            context->addItem(context->getOrCreateBaseLayer(), 0, stroke, RotoItem::eSelectionReasonOther);
        } else {
            stroke = context->makeStroke(type, "Stroke", false);
        }
        if (!stroke) {
            ADD_FAILURE() << "cannot make the stroke";

            return stroke;
        }
        std::vector<RotoPoint> strokePoints;
        for (std::size_t i = 0; i < points.size(); ++i) {
            strokePoints.push_back( RotoPoint(points[i], (i < pressures.size()) ? pressures[i] : 1., 0.01 * i) ); // 10 ms apart
        }
        stroke->addStroke(strokePoints);
        stroke->setStrokeFinished();
        KnobChoicePtr lifeTime = std::dynamic_pointer_cast<KnobChoice>( stroke->getKnobByName("lifeTime") );
        if (!lifeTime) {
            ADD_FAILURE() << "no lifeTime parameter";

            return RotoStrokeItemPtr();
        }
        lifeTime->setValue(0); // All
        stroke->getBrushSizeKnob()->setValue(brushSize);
        stroke->getBrushHardnessKnob()->setValue(1.);

        return stroke;
    }

    // Saves the project as a text file dir + name, as saved by Natron 2.minor before the Natron 2.5 brush existed: its
    // parameter renamed, so that loading ignores it. False if it cannot be saved (a failure is recorded).
    bool saveProjectWithoutNatron25Brush(const QString& dir,
                                         const QString& name,
                                         int minor)
    {
        ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        if ( !project->saveProject(dir, name, 0, eProjectFileFormatText) ) {
            ADD_FAILURE() << "cannot save the project";

            return false;
        }
        QFile file(dir + name);
        if ( !file.open(QIODevice::ReadOnly) ) {
            ADD_FAILURE() << "cannot read the project";

            return false;
        }
        QByteArray text = file.readAll();
        file.close();
        const QByteArray version = QByteArray("<VersionMinor>") + QByteArray::number(NATRON_VERSION_MINOR) + "</VersionMinor>";
        if ( !text.contains(version) || !text.contains("natron25Brush") ) {
            ADD_FAILURE() << "no version or no Natron 2.5 brush in the project";

            return false;
        }
        text.replace( version, QByteArray("<VersionMinor>") + QByteArray::number(minor) + "</VersionMinor>" );
        text.replace("natron25Brush", "unknownParam");
        if ( !file.open(QIODevice::WriteOnly | QIODevice::Truncate) || (file.write(text) != text.size()) ) {
            ADD_FAILURE() << "cannot write the project";

            return false;
        }

        return true;
    }

    // The stroke strokeName of the RotoPaint node rotoPaintName (in *rotoPaint) once the project dir + name is loaded.
    // A null stroke if it cannot be loaded or found (a failure is recorded).
    RotoStrokeItemPtr loadStroke(const QString& dir,
                                 const QString& name,
                                 const std::string& rotoPaintName,
                                 const std::string& strokeName,
                                 NodePtr* rotoPaint)
    {
        ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        if ( !project->loadProject(dir, name) ) {
            ADD_FAILURE() << "cannot load the project";

            return RotoStrokeItemPtr();
        }
        *rotoPaint = project->getNodeByName(rotoPaintName);
        RotoStrokeItemPtr stroke;
        if ( *rotoPaint && (*rotoPaint)->getRotoContext() ) {
            stroke = std::dynamic_pointer_cast<RotoStrokeItem>( (*rotoPaint)->getRotoContext()->getItemByName(strokeName) );
        }
        if (!stroke) {
            ADD_FAILURE() << "no stroke in the loaded project";
        }

        return stroke;
    }

    // A node, destroyed at the end of the test unless _nodesInProjectFile (a test that loads a project, which
    // destroys them)
    NodePtr create(const char* pluginID)
    {
        return _nodesInProjectFile ? NatronTest::createNode(pluginID) : _nodes.create(pluginID);
    }

    // Whether roto.<path> of the RotoPaint node is the Python attribute of the item at path: the item whose script name
    // is the last part of path (RotoContext::declareItemAsPythonField())
    bool hasPythonAttribute(const std::string& path) const
    {
        const std::string attribute = _rotoPaint->getApp()->getAppIDString() + "." + _rotoPaint->getFullyQualifiedName() + ".roto." + path;
        const std::string name = path.substr(path.rfind('.') + 1); // the whole path if it has no '.'
        std::string error;

        return NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("assert " + attribute + ".getScriptName() == \"" + name + "\"\n",
                                                                                &error, 0);
    }

    NatronTest::ProjectResetScope _projectReset;
    NatronTest::NodeScope _nodes;
    bool _nodesInProjectFile = false;
    NodePtr _rotoPaint;
};

// The points of a line from (x1, y1) to (x2, y2), every 2 px
std::vector<Point>
line(double x1,
     double y1,
     double x2,
     double y2)
{
    std::vector<Point> points;
    const int n = (int)( std::max( std::abs(x2 - x1), std::abs(y2 - y1) ) / 2. );

    for (int i = 0; i <= n; ++i) {
        Point p;
        p.x = x1 + (x2 - x1) * i / n;
        p.y = y1 + (y2 - y1) * i / n;
        points.push_back(p);
    }

    return points;
}
} // anonymous namespace

// #2396: a Smear stroke from the dark region into the bright one, across their edge at x = 50 (the TestRotoParity
// case paint_smear). Its dots copied the image under them about 0.2 px further, rounded to whole pixels: nothing
// moved. The colours under the stroke are dragged along it, about half the brush size: the edge becomes a ramp, from
// the dark colour at x = 50 to the bright one at about x = 68 (0.5 at x = 60 in the reference renders).
TEST_F(RotoPaintStrokeRenderTest, SmearDragsTheColoursAlongTheStroke)
{
    NodePtr background = makeBackground({ { 1., 50., 0., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    ASSERT_TRUE( bool( makeStroke(background, eRotoStrokeTypeSmear, 12., line(30., 50., 70., 50.)) ) );
    const ImagePtr image = renderAt(_rotoPaint, 1.);
    ASSERT_TRUE( bool(image) );

    // under the stroke: the dark side unchanged, the ramp, then the bright side unchanged
    EXPECT_NEAR(kDark, redAt(image, 45, 50), 1e-6);
    EXPECT_NEAR(kDark, redAt(image, 50, 50), 0.05);
    EXPECT_LT(redAt(image, 54, 50), 0.5);
    EXPECT_GT(redAt(image, 58, 50), 0.2);
    EXPECT_LT(redAt(image, 58, 50), 0.7);
    EXPECT_GT(redAt(image, 66, 50), 0.6);
    EXPECT_NEAR(kBright, redAt(image, 72, 50), 0.01); // the ramp ends at about x = 68
    // outside the stroke (its brush is 12 px wide): the edge, unchanged
    EXPECT_NEAR(kDark, redAt(image, 49, 60), 1e-6);
    EXPECT_NEAR(kBright, redAt(image, 50, 60), 1e-6);
}

// #2396: a large Smear brush, back and forth across the edge, the passes 5 px apart. The old dot walk could paint the
// same dot forever: after a dot, a segment whose rest was exactly the spacing (here 2.5 px, half of the 5 px between
// two passes) gave a dot at the same point again. The render finishes, and the stroke smears.
TEST_F(RotoPaintStrokeRenderTest, LargeSmearOverManyPassesFinishes)
{
    NodePtr background = makeBackground({ { 1., 50., 0., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    std::vector<Point> points;
    for (int pass = 0; pass < 13; ++pass) {
        const bool forward = (pass % 2) == 0;
        const std::vector<Point> row = line(forward ? 10. : 90., 20. + 5. * pass, forward ? 90. : 10., 20. + 5. * pass);
        points.insert( points.end(), row.begin(), row.end() );
    }
    ASSERT_TRUE( bool( makeStroke(background, eRotoStrokeTypeSmear, 50., points) ) );
    const ImagePtr image = renderAt(_rotoPaint, 1.);
    ASSERT_TRUE( bool(image) );
    EXPECT_LT(redAt(image, 55, 50), kBright - 0.05);
}

// #2416: a Clone stroke at x = 50, from y = 20 to y = 80, over a Rectangle that moves between frames: at x = 50..80
// on frames 0 and 2, at x = 10..40 on frame 1 (the TestRotoParity case clone_time_offset). The time offset of the
// stroke was not given to its TimeOffset node (a double since TimeOffset 2: it was set only if it was an integer)
// and, with TimeOffset 1, had the opposite sign; set before the Absolute mode, it was not given to the FrameHold node.
// The stroke clones the frame at the offset from the current one (Relative), or the frame given (Absolute). #2930: its
// FrameHold node is FrameHold 1, whose First Frame is an integer; FrameHold 2's is a double, and the Absolute offset
// was ignored with it.
TEST_F(RotoPaintStrokeRenderTest, CloneTimeOffset)
{
    NodePtr background = makeBackground({ { 0., 50., 40., 80., 70. }, { 1., 10., 40., 40., 70. }, { 2., 50., 40., 80., 70. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeClone, 16., line(50., 20., 50., 80.));
    ASSERT_TRUE( bool(stroke) );
    const NodePtr frameHold = stroke->getFrameHoldNode();
    ASSERT_TRUE( bool(frameHold) );
    EXPECT_EQ( 1, frameHold->getMajorVersion() );
    EXPECT_TRUE( bool( std::dynamic_pointer_cast<KnobInt>( frameHold->getKnobByName("firstFrame") ) ) );
    // without an offset, the stroke clones the current frame: the image does not change
    EXPECT_NEAR(kBright, redAt(renderAt(_rotoPaint, 2.), 54, 55), 1e-6);
    EXPECT_NEAR(kDark, redAt(renderAt(_rotoPaint, 1.), 54, 55), 1e-6);

    KnobIntPtr timeOffset = stroke->getTimeOffsetKnob();
    KnobChoicePtr timeOffsetMode = stroke->getTimeOffsetModeKnob();
    ASSERT_TRUE(timeOffset && timeOffsetMode);
    ASSERT_EQ(0, timeOffsetMode->getValue()); // Relative

    // Relative, -1: frame 2 shows frame 1 under the stroke (dark at x = 50..58), and the Rectangle elsewhere
    timeOffset->setValue(-1);
    ImagePtr image = renderAt(_rotoPaint, 2.);
    EXPECT_NEAR(kDark, redAt(image, 54, 55), 1e-6);
    EXPECT_NEAR(kBright, redAt(image, 65, 55), 1e-6) << "outside the stroke, 16 px wide";

    // Relative, +1: frame 1 shows frame 2 under the stroke
    timeOffset->setValue(1);
    EXPECT_NEAR(kBright, redAt(renderAt(_rotoPaint, 1.), 54, 55), 1e-6);

    // Absolute, frame 1 (set before the mode): every frame shows frame 1 under the stroke
    timeOffsetMode->setValue(1);
    EXPECT_NEAR(kDark, redAt(renderAt(_rotoPaint, 2.), 54, 55), 1e-6);
    EXPECT_NEAR(kDark, redAt(renderAt(_rotoPaint, 0.), 54, 55), 1e-6);
}

// #3156: the Translate of a Clone stroke with an expression that reads the stroke (thisItem) moves its source at each
// frame by the expression's value: the stroke's Transform node follows the stroke's Translate. A copy of the expression
// on the Transform node, whose thisItem doesn't exist, was invalid there, and the source didn't move. Its Time Offset
// takes no expression.
TEST_F(RotoPaintStrokeRenderTest, CloneTranslateExpressionRenders)
{
    NodePtr background = makeBackground({ { 0., 50., 40., 80., 70. }, { 1., 50., 40., 80., 70. }, { 2., 50., 40., 80., 70. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeClone, 16., line(50., 20., 50., 80.));
    ASSERT_TRUE( bool(stroke) );
    KnobIPtr translate;
    for (const KnobIPtr& k : stroke->getKnobs()) {
        if (k->getName() == "cloneTranslate") {
            translate = k;
        }
    }
    ASSERT_TRUE( bool(translate) );
    // frame 1: no move, the Rectangle under the stroke; frame 2: 20 to the right, the dark background at x = 34
    translate->setExpression(0, "20 * (frame - 1) if thisItem.getScriptName() else 0", false, true);
    translate->evaluateValueChange(0, 1., ViewIdx(0), eValueChangedReasonNatronInternalEdited);
    EXPECT_NEAR(kBright, redAt(renderAt(_rotoPaint, 1.), 54, 55), 1e-6);
    EXPECT_NEAR(kDark, redAt(renderAt(_rotoPaint, 2.), 54, 55), 1e-6) << "the source moved by the expression";

    // the Time Offset and its mode, copied negated or as relative frames into the TimeOffset or FrameHold node, take
    // no expression
    EXPECT_THROW( stroke->getTimeOffsetKnob()->setExpression(0, "1", false, true), std::exception );
    EXPECT_THROW( stroke->getTimeOffsetModeKnob()->setExpression(0, "1", false, true), std::exception );
    EXPECT_EQ( "", stroke->getTimeOffsetKnob()->getExpression(0) );
}

// #3156: the Effect strength of a Blur stroke with an expression that reads the stroke (thisItem) blurs by the
// expression's value at each frame: the Blur node's Size follows it. It was read once, at the current frame.
TEST_F(RotoPaintStrokeRenderTest, BlurStrengthExpressionRenders)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_BLURCIMG }, "openfx-misc") ) {
        return;
    }
    NodePtr background = makeBackground({ { 1., 50., 0., 100., 100. }, { 2., 50., 0., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeBlur, 20., line(50., 20., 50., 80.));
    ASSERT_TRUE( bool(stroke) );
    const KnobDoublePtr strength = stroke->getBrushEffectKnob();
    strength->setExpression(0, "20 if frame == 2 and thisItem.getScriptName() else 0", false, true);
    strength->evaluateValueChange(0, 1., ViewIdx(0), eValueChangedReasonNatronInternalEdited);
    EXPECT_NEAR(kBright, redAt(renderAt(_rotoPaint, 1.), 50, 50), 1e-4) << "frame 1: no blur";
    EXPECT_NEAR(0.5, redAt(renderAt(_rotoPaint, 2.), 50, 50), 0.02) << "frame 2: the edge blurred";
}

// #3156, #1909: the same for a Sharpen stroke: both dimensions of its SharpenCImg node's Size follow the Effect,
// whose expression is evaluated with the stroke, and the node gets no copy of the expression, which it would compile
// with itself, where thisItem doesn't exist. Frame 1: no sharpening; frame 2: the edge overshoots on both sides (the
// unsharp mask of SharpenStrokeIsAnUnsharpMask: about 1.09 at x = 50 and -0.09 at x = 49).
TEST_F(RotoPaintStrokeRenderTest, SharpenStrengthExpressionRenders)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_SHARPENCIMG }, "openfx-misc") ) {
        return;
    }
    NodePtr background = makeBackground({ { 1., 50., 0., 100., 100. }, { 2., 50., 0., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSharpen, 20., line(50., 20., 50., 80.));
    ASSERT_TRUE( bool(stroke) );
    ASSERT_TRUE( bool( stroke->getEffectNode() ) );
    const KnobDoublePtr strength = stroke->getBrushEffectKnob();
    strength->setExpression(0, "20 if frame == 2 and thisItem.getScriptName() else 0", false, true);
    strength->evaluateValueChange(0, 1., ViewIdx(0), eValueChangedReasonNatronInternalEdited);
    const KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( stroke->getEffectNode()->getKnobByName("size") );
    ASSERT_TRUE( bool(size) );
    for (int i = 0; i < size->getDimension(); ++i) {
        EXPECT_EQ( "", size->getExpression(i) ) << "no copy of the stroke's expression, dimension " << i;
        EXPECT_EQ( KnobIPtr(strength), size->getMaster(i).second ) << "dimension " << i << " follows the Effect";
    }
    EXPECT_FALSE( stroke->getEffectNode()->getApp()->isInvalidExpressionKnob( size.get() ) );

    testing::internal::CaptureStdout();
    const ImagePtr frame1 = renderAt(_rotoPaint, 1.);
    const ImagePtr frame2 = renderAt(_rotoPaint, 2.);
    const std::string output = testing::internal::GetCapturedStdout();
    ASSERT_TRUE(frame1 && frame2) << "the render failed";
    EXPECT_EQ( std::string::npos, output.find("NameError") ) << output;
    EXPECT_NEAR(kBright, redAt(frame1, 50, 50), 1e-4) << "frame 1: no sharpening";
    EXPECT_GT(redAt(frame2, 50, 50), kBright + 0.1) << "frame 2: the bright side overshoots";
    EXPECT_LT(redAt(frame2, 49, 50), kDark - 0.1) << "frame 2: and the dark side";
}

// #2930: the internal nodes of a stroke are created at the majors that Natron pins, also when these are deactivated, as
// openfx-misc's obsolete majors are (FrameHold 1, since FrameHold 2) and as the Preferences can deactivate a plug-in:
// the Clone stroke is made, and clones the frame of its Absolute offset.
TEST_F(RotoPaintStrokeRenderTest, CloneStrokeWithDeactivatedInternalPlugins)
{
    NodePtr background = makeBackground({ { 0., 50., 40., 80., 70. }, { 1., 10., 40., 40., 70. }, { 2., 50., 40., 80., 70. } });
    ASSERT_TRUE( bool(background) );
    // deactivates the plug-ins, and restores them at the end, as the other tests expect them
    struct Deactivated
    {
        std::vector<std::pair<Plugin*, bool> > plugins;
        Deactivated() = default;
        Deactivated(const Deactivated&) = delete;
        Deactivated& operator=(const Deactivated&) = delete;
        ~Deactivated()
        {
            for (const std::pair<Plugin*, bool>& p : plugins) {
                p.first->setActivated(p.second);
            }
        }
    } deactivated;
    const std::pair<const char*, int> internalPlugins[] = {
        { PLUGINID_OFX_FRAMEHOLD, 1 }, { PLUGINID_OFX_TIMEOFFSET, -1 }, { PLUGINID_OFX_TRANSFORM, -1 },
        { PLUGINID_OFX_MERGE, -1 }, { PLUGINID_OFX_CONSTANT, -1 },
    };
    for (const std::pair<const char*, int>& id : internalPlugins) {
        Plugin* plugin = appPTR->getPluginBinary(QString::fromUtf8(id.first), id.second, -1, false);
        ASSERT_TRUE(plugin) << id.first;
        deactivated.plugins.push_back( std::make_pair( plugin, plugin->isActivated() ) );
        plugin->setActivated(false);
    }
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeClone, 16., line(50., 20., 50., 80.));
    ASSERT_TRUE( bool(stroke) );
    ASSERT_TRUE( bool( stroke->getFrameHoldNode() ) );
    EXPECT_EQ( 1, stroke->getFrameHoldNode()->getMajorVersion() );
    // Absolute, frame 1: frame 2 shows frame 1 under the stroke
    stroke->getTimeOffsetKnob()->setValue(1);
    stroke->getTimeOffsetModeKnob()->setValue(1);
    EXPECT_NEAR(kDark, redAt(renderAt(_rotoPaint, 2.), 54, 55), 1e-6);
}

// #2416: Natron 2.5 and earlier cloned frame t - offset for a Relative offset. A project they saved keeps its render:
// its offset is negated when it is loaded. Here a Relative offset of -1, saved as a text project, then loaded as saved by
// Natron 2.6 (frame 2 clones frame 1, dark), and as saved by 2.5 (+1: frame 2 clones frame 3, the Rectangle of frame
// 2, bright). Another stroke (away from the first) has an animated Relative offset, -1 at frame 1 and 2 at frame 3:
// a 2.5 project keeps its keyframes, negated (#2438). Its Clone strokes, saved without Downscale Filtering, get
// Supersampling, the filtering of the Transform of Natron 2.5, and keep it once the project is saved again and loaded
// (#2521); a solid stroke keeps the default. The project saved again by 2.6 renders as the 2.5 one.
TEST_F(RotoPaintStrokeRenderTest, CloneTimeOffsetOfNatron25Project)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    _nodesInProjectFile = true;
    NodePtr background = makeBackground({ { 0., 50., 40., 80., 70. }, { 1., 10., 40., 40., 70. }, { 2., 50., 40., 80., 70. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeClone, 16., line(50., 20., 50., 80.));
    ASSERT_TRUE( bool(stroke) );
    stroke->getTimeOffsetKnob()->setValue(-1);
    RotoStrokeItemPtr animated = stroke->getContext()->makeStroke(eRotoStrokeTypeClone, "Stroke", false);
    ASSERT_TRUE( bool(animated) );
    {
        std::vector<RotoPoint> points;
        for (const Point& p : line(90., 20., 90., 80.)) {
            points.push_back( RotoPoint(p, 1., 0.01 * points.size()) );
        }
        animated->addStroke(points);
        animated->setStrokeFinished();
    }
    animated->getTimeOffsetKnob()->setValueAtTime(1., -1, ViewSpec::all(), 0);
    animated->getTimeOffsetKnob()->setValueAtTime(3., 2, ViewSpec::all(), 0);
    const std::string animatedName = animated->getScriptName();
    animated.reset();
    // a solid stroke, away from the window of the checks below
    RotoStrokeItemPtr solid = stroke->getContext()->makeStroke(eRotoStrokeTypeSolid, "Stroke", false);
    ASSERT_TRUE( bool(solid) );
    {
        std::vector<RotoPoint> points;
        for (const Point& p : line(150., 20., 150., 80.)) {
            points.push_back( RotoPoint(p, 1., 0.01 * points.size()) );
        }
        solid->addStroke(points);
        solid->setStrokeFinished();
    }
    const std::string solidName = solid->getScriptName();
    solid.reset();
    // a clone of the current frame (a time offset of 0) from the background, the Source of the Clone strokes of 2.5
    RotoStrokeItemPtr current = stroke->getContext()->makeStroke(eRotoStrokeTypeClone, "Stroke", false);
    ASSERT_TRUE( bool(current) );
    {
        std::vector<RotoPoint> points;
        for (const Point& p : line(120., 20., 120., 80.)) {
            points.push_back( RotoPoint(p, 1., 0.01 * points.size()) );
        }
        current->addStroke(points);
        current->setStrokeFinished();
    }
    current->getBrushSourceTypeKnob()->setValue(1);
    const std::string currentName = current->getScriptName();
    current.reset();
    KnobBoolPtr strokeBlackOutside = std::dynamic_pointer_cast<KnobBool>( stroke->getKnobByName("blackOutside") );
    ASSERT_TRUE( bool(strokeBlackOutside) );
    const bool savedBlackOutside = strokeBlackOutside->getValue();
    const std::string rotoPaintName = _rotoPaint->getScriptName();
    const std::string strokeName = stroke->getScriptName();
    ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("clone.ntp"), 0, eProjectFileFormatText) );
    QByteArray text;
    {
        QFile saved( dir + QString::fromUtf8("clone.ntp") );
        ASSERT_TRUE( saved.open(QIODevice::ReadOnly) );
        text = saved.readAll();
    }
    const QByteArray version = QByteArray("<VersionMinor>") + QByteArray::number(NATRON_VERSION_MINOR) + "</VersionMinor>";
    ASSERT_TRUE( text.contains(version) );
    // as Natron 2.5 saved it: without the Natron 2.5 brush parameter (#2398), which loading such a project checks,
    // and without Downscale Filtering (#2521)
    ASSERT_TRUE( text.contains("natron25Brush") );
    text.replace("natron25Brush", "unknownParam");
    ASSERT_TRUE( text.contains("<Name>cloneDownscaleFiltering</Name>") );
    text.replace("<Name>cloneDownscaleFiltering</Name>", "<Name>unknownParam2</Name>");
    stroke.reset();
    background.reset();
    _rotoPaint.reset();

    // the project as saved by 2.6, by 2.5, and the 2.5 one saved again by 2.6
    bool checkedDownscale = false;
    for (int load = 0; load < 3; ++load) {
        const int minor = (load == 0) ? 6 : 5; // (resaved: as the 2.5 one)
        const bool resaved = (load == 2);
        const QString name = resaved ? QString::fromUtf8("clone-2.5-resaved.ntp") : QString::fromUtf8("clone-2.%1.ntp").arg(minor);
        SCOPED_TRACE( name.toStdString() );
        if (!resaved) {
            QFile out(dir + name);
            ASSERT_TRUE( out.open(QIODevice::WriteOnly) );
            QByteArray copy = text;
            copy.replace( version, QByteArray("<VersionMinor>") + QByteArray::number(minor) + "</VersionMinor>" );
            ASSERT_EQ( copy.size(), out.write(copy) );
        }
        ASSERT_TRUE( project->loadProject(dir, name) );
        if ( (minor == 5) && !resaved ) {
            ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("clone-2.5-resaved.ntp"), 0, eProjectFileFormatText) );
        }
        NodePtr rotoPaint = project->getNodeByName(rotoPaintName);
        ASSERT_TRUE( rotoPaint && rotoPaint->getRotoContext() );
        RotoStrokeItemPtr loaded = std::dynamic_pointer_cast<RotoStrokeItem>( rotoPaint->getRotoContext()->getItemByName(strokeName) );
        ASSERT_TRUE( bool(loaded) );
        EXPECT_EQ( (minor == 5) ? 1 : -1, loaded->getTimeOffsetKnob()->getValue() );
        RotoStrokeItemPtr loadedAnimated = std::dynamic_pointer_cast<RotoStrokeItem>( rotoPaint->getRotoContext()->getItemByName(animatedName) );
        ASSERT_TRUE( bool(loadedAnimated) );
        const KnobIntPtr animatedOffset = loadedAnimated->getTimeOffsetKnob();
        EXPECT_EQ( 2, animatedOffset->getKeyFramesCount(ViewSpec::current(), 0) ) << "the keyframes are kept";
        EXPECT_EQ( (minor == 5) ? 1 : -1, animatedOffset->getValueAtTime(1., 0) );
        EXPECT_EQ( (minor == 5) ? -2 : 2, animatedOffset->getValueAtTime(3., 0) );
        // the clone of the current frame keeps its Source (#2485); with the Natron 2.5 brush its TimeOffset node stays
        // between its Transform and its source, as loading a 2.5 project sets that brush with its signals blocked
        // (#2489)
        RotoStrokeItemPtr loadedCurrent = std::dynamic_pointer_cast<RotoStrokeItem>( rotoPaint->getRotoContext()->getItemByName(currentName) );
        ASSERT_TRUE( loadedCurrent && loadedCurrent->getEffectNode() && loadedCurrent->getTimeOffsetNode() );
        EXPECT_EQ( 1, loadedCurrent->getBrushSourceTypeKnob()->getValue() ) << "the background";
        if (minor == 5) {
            EXPECT_EQ( loadedCurrent->getTimeOffsetNode(), loadedCurrent->getEffectNode()->getInput(0) );
        } else {
            EXPECT_NE( loadedCurrent->getTimeOffsetNode(), loadedCurrent->getEffectNode()->getInput(0) );
        }
        // the clone of a 2.5 project keeps the transparent outside of its source, its Black Outside is the saved one
        // (#2417)
        KnobBoolPtr extendEdges = std::dynamic_pointer_cast<KnobBool>( loaded->getEffectNode()->getKnobByName("extendEdges") );
        if (extendEdges) {
            EXPECT_EQ( minor != 5, extendEdges->getValue() );
        }
        KnobBoolPtr blackOutside = std::dynamic_pointer_cast<KnobBool>( loaded->getKnobByName("blackOutside") );
        ASSERT_TRUE( bool(blackOutside) );
        EXPECT_EQ( savedBlackOutside, blackOutside->getValue() );
        EXPECT_NEAR( (minor == 5) ? kBright : kDark, redAt(renderAt(rotoPaint, 2.), 54, 55), 1e-6 );
        // where it scales its source down, the clone of a 2.5 project filters it as the Transform of Natron 2.5 did,
        // with supersampling (#2521); a stroke of a later project without the parameter gets the default, Exact
        KnobChoicePtr downscale = std::dynamic_pointer_cast<KnobChoice>( loaded->getKnobByName("cloneDownscaleFiltering") );
        ASSERT_TRUE( bool(downscale) );
        if ( !downscale->hasOption_mt_safe("supersampling") ) {
            continue; // a Transform plug-in without Downscale Filtering: skipped below
        }
        checkedDownscale = true;
        const std::string defaultDownscale = downscale->getEntry( downscale->getDefaultValue(0) ).id;
        const std::string expectedDownscale = (minor == 5) ? "supersampling" : defaultDownscale;
        EXPECT_EQ( expectedDownscale, downscale->getActiveEntry().id );
        if (minor != 5) {
            EXPECT_EQ("exact", expectedDownscale) << "the default of the Transform plug-in";
        }
        KnobChoicePtr transformDownscale = std::dynamic_pointer_cast<KnobChoice>( loaded->getEffectNode()->getKnobByName("downscaleFiltering") );
        ASSERT_TRUE( bool(transformDownscale) );
        EXPECT_EQ( expectedDownscale, transformDownscale->getActiveEntry().id ) << "the stroke's Transform";
        RotoStrokeItemPtr loadedSolid = std::dynamic_pointer_cast<RotoStrokeItem>( rotoPaint->getRotoContext()->getItemByName(solidName) );
        ASSERT_TRUE( bool(loadedSolid) );
        KnobChoicePtr solidDownscale = std::dynamic_pointer_cast<KnobChoice>( loadedSolid->getKnobByName("cloneDownscaleFiltering") );
        ASSERT_TRUE( bool(solidDownscale) );
        EXPECT_EQ( defaultDownscale, solidDownscale->getActiveEntry().id ) << "a solid stroke, which has no Transform";
    }
    if (!checkedDownscale) {
        GTEST_SKIP() << "the Transform plug-in has no Downscale Filtering: the checks of #2521 did not run";
    }
}

namespace {
// A background without its bright Rectangle (out of the rendered window): the dark colour everywhere
const std::vector<Box> kDarkBackground = { { 1., 200., 200., 210., 210. } };

// The red of a white paint of alpha a over the dark background
double
overDark(double a)
{
    return a + kDark * (1. - a);
}
} // anonymous namespace

// #2398: a dab of a soft brush (size 40, hardness 0.5), alone, centred on a pixel. The reference host's dab is 1 up to
// the hardness times the radius (10 px), then exp(-3 pi t), t going from 0 there to 1 at the radius; Natron's was a
// radial gradient of about (1 - d^2) with d to the power 0.4 / (1 - hardness), in 8 bits: wider (0.99 at 11 px from
// the centre, where the reference host has 0.52). The Natron 2.5 brush keeps it.
TEST_F(RotoPaintStrokeRenderTest, SoftDabMatchesReferenceHost)
{
    NodePtr background = makeBackground(kDarkBackground);
    ASSERT_TRUE( bool(background) );
    Point center = { 50.5, 50.5 };
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSolid, 40., std::vector<Point>(1, center));
    ASSERT_TRUE( bool(stroke) );
    stroke->getBrushHardnessKnob()->setValue(0.5);
    ImagePtr image = renderAt(_rotoPaint, 1.);
    // the reference host's render (red, pixels 58 to 67 of row 50): 1 up to 10 px from the centre
    const double reference[] = { 1., 1., 1., 0.565, 0.326, 0.203, 0.144, 0.118, 0.107, 0.102 };
    for (int i = 0; i < 10; ++i) {
        EXPECT_NEAR(reference[i], redAt(image, 58 + i, 50), 0.002) << "x = " << 58 + i;
    }
    EXPECT_NEAR(redAt(image, 61, 50), redAt(image, 50, 61), 1e-6) << "round";

    stroke->getNatron25BrushKnob()->setValue(true);
    EXPECT_GT(redAt(renderAt(_rotoPaint, 1.), 61, 50), 0.9) << "the Natron 2.5 brush";
}

// #2398: a soft stroke (size 12, hardness 0.5) along y = 50, the TestRotoParity case paint_soft: the dabs 1.2 px
// apart build up across the stroke as in the reference host's render (column x = 50, rows 44 to 55).
TEST_F(RotoPaintStrokeRenderTest, SoftStrokeMatchesReferenceHost)
{
    NodePtr background = makeBackground(kDarkBackground);
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSolid, 12., line(20., 50., 80., 50.));
    ASSERT_TRUE( bool(stroke) );
    stroke->getBrushSpacingKnob()->setValue(0.1); // the spacing of the reference render (as refgen.py's)
    stroke->getBrushHardnessKnob()->setValue(0.5);
    const ImagePtr image = renderAt(_rotoPaint, 1.);
    const double reference[] = { 0.104, 0.195, 0.828, 0.999, 1., 1., 1., 1., 0.999, 0.828, 0.195, 0.104 };
    for (int i = 0; i < 12; ++i) {
        EXPECT_NEAR(reference[i], redAt(image, 50, 44 + i), 0.005) << "y = " << 44 + i;
    }
}

// #2419: a hard stroke of size 24 from x = 20 to x = 80: its length, 60 px, is a multiple of the spacing (24 x 0.1 =
// 2.4 px). The sum of the spacings ended just past the last point, whose dab was dropped: the paint ended at x = 89.6
// instead of 92 (the dab between pixels 91 and 92 half covers pixel 91, as in the reference host).
TEST_F(RotoPaintStrokeRenderTest, LastDabOnTheEndOfTheStroke)
{
    NodePtr background = makeBackground(kDarkBackground);
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSolid, 24., line(20., 50., 80., 50.));
    ASSERT_TRUE( bool(stroke) );
    stroke->getBrushSpacingKnob()->setValue(0.1); // the spacing of the reference render (as refgen.py's)
    ImagePtr image = renderAt(_rotoPaint, 1.);
    EXPECT_NEAR(1., redAt(image, 90, 50), 1e-6);
    EXPECT_NEAR(0.55, redAt(image, 91, 50), 1e-6); // the reference host's render: 0.550
    EXPECT_NEAR(kDark, redAt(image, 92, 50), 1e-6);

    stroke->getNatron25BrushKnob()->setValue(true);
    EXPECT_NEAR(kDark, redAt(renderAt(_rotoPaint, 1.), 90, 50), 1e-6) << "the Natron 2.5 brush";
}

// The default brush spacing is the reference host's, 0.05 of the brush size (measured black-box: a new stroke's spacing
// and the node's Brush Spacing read 0.05), on the stroke and on the RotoPaint node; it was 0.1. A hard stroke of size 20
// from x = 20 to x = 79.4 has its dabs 1 px apart, its last one at x = 79, and its edge at x = 88.5, as the reference
// host's, which covers pixel 88 by half. Every 2 px (0.1), the last dab is at x = 78, the edge at x = 87.5. (At x =
// 78.6 both spacings end with a dab at x = 78, in Natron and in the reference host, whose edge is at x = 87.5 there.)
TEST_F(RotoPaintStrokeRenderTest, DefaultSpacingIsTheReferenceHosts)
{
    NodePtr background = makeBackground(kDarkBackground);
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSolid, 20., line(20., 50., 79.4, 50.));
    ASSERT_TRUE( bool(stroke) );
    EXPECT_EQ( 0.05, stroke->getBrushSpacingKnob()->getValue() );
    KnobDoublePtr nodeSpacing = std::dynamic_pointer_cast<KnobDouble>( _rotoPaint->getKnobByName("brushSpacing") );
    ASSERT_TRUE( bool(nodeSpacing) );
    EXPECT_EQ( 0.05, nodeSpacing->getDefaultValue(0) );
    // the edge: x = 80 plus the painted fraction of the pixels from 80 on
    const auto edge = [](const ImagePtr & image) {
        double x = 80.;
        for (int i = 80; i < 100; ++i) {
            x += (redAt(image, i, 50) - kDark) / (1. - kDark);
        }

        return x;
    };
    EXPECT_NEAR(88.5, edge( renderAt(_rotoPaint, 1.) ), 0.1);
    stroke->getBrushSpacingKnob()->setValue(0.1);
    EXPECT_NEAR(87.5, edge( renderAt(_rotoPaint, 1.) ), 0.1) << "a spacing of 0.1";
}

// #2330: a hard stroke of size 12 from x = 20 to x = 80 with a spacing of 2: its dabs are 24 px apart, at x = 20, 44
// and 68, with gaps between them, as in the reference host. The spacing was limited to 1 (dabs that touch), on the
// stroke and on the node's Brush Spacing, which the properties panel edits and which a selected stroke reads.
static void
expectDabsTwoSizesApart(const ImagePtr& image,
                        const char* what)
{
    for (int x = 20; x <= 68; x += 24) {
        EXPECT_NEAR(1., redAt(image, x, 50), 1e-6) << what << ": a dab at x = " << x;
        EXPECT_NEAR(kDark, redAt(image, x + 12, 50), 1e-6) << what << ": a gap at x = " << x + 12;
    }
}

TEST_F(RotoPaintStrokeRenderTest, SpacingAboveOneLeavesGaps)
{
    NodePtr background = makeBackground(kDarkBackground);
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSolid, 12., line(20., 50., 80., 50.));
    ASSERT_TRUE( bool(stroke) );
    stroke->getBrushSpacingKnob()->setValue(2.);
    EXPECT_EQ( 2., stroke->getBrushSpacingKnob()->getValue() );
    expectDabsTwoSizesApart(renderAt(_rotoPaint, 1.), "the stroke's spacing");

    // selected, the stroke reads the node's knob, which the properties panel edits
    const RotoContextPtr context = _rotoPaint->getRotoContext();
    context->select(stroke, RotoItem::eSelectionReasonSettingsPanel);
    KnobDoublePtr nodeSpacing = std::dynamic_pointer_cast<KnobDouble>( _rotoPaint->getKnobByName("brushSpacing") );
    ASSERT_TRUE( bool(nodeSpacing) );
    EXPECT_EQ( 2., nodeSpacing->getValue() );
    EXPECT_EQ( 2., stroke->getBrushSpacingKnob()->getValue() ) << "selected";
    expectDabsTwoSizesApart(renderAt(_rotoPaint, 1.), "selected");
    nodeSpacing->setValue(1.);
    nodeSpacing->setValue(2.);
    EXPECT_EQ( 2., stroke->getBrushSpacingKnob()->getValue() ) << "set on the node";
    expectDabsTwoSizesApart(renderAt(_rotoPaint, 1.), "set on the node");
    context->deselect(stroke, RotoItem::eSelectionReasonSettingsPanel);
    EXPECT_EQ( 2., stroke->getBrushSpacingKnob()->getValue() ) << "deselected";
}

// #2421: a hard stroke of size 20 with the pressure on its size and opacity, from 0.2 at x = 20 to 1 at x = 80. The
// dabs were spaced by their size, so the small ones, at a low pressure, were close together and built up to an almost
// opaque line (red 0.89 at x = 20); they are spaced by the size of the brush, as in the reference host.
TEST_F(RotoPaintStrokeRenderTest, PressureOnSizeKeepsTheSpacing)
{
    NodePtr background = makeBackground(kDarkBackground);
    ASSERT_TRUE( bool(background) );
    const std::vector<Point> points = line(20., 50., 80., 50.);
    std::vector<double> pressures;
    for (std::size_t i = 0; i < points.size(); ++i) {
        pressures.push_back( 0.2 + 0.8 * i / (points.size() - 1.) );
    }
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSolid, 20., points, pressures);
    ASSERT_TRUE( bool(stroke) );
    stroke->getBrushSpacingKnob()->setValue(0.1); // the spacing of the reference render (as refgen.py's)
    stroke->getPressureSizeKnob()->setValue(true);
    stroke->getPressureOpacityKnob()->setValue(true);
    const ImagePtr image = renderAt(_rotoPaint, 1.);
    // the reference host's render, red along row 50
    const int x[] = { 20, 24, 28, 32, 40, 50 };
    const double reference[] = { 0.443, 0.604, 0.707, 0.862, 0.962, 0.998 };
    for (int i = 0; i < 6; ++i) {
        EXPECT_NEAR(reference[i], redAt(image, x[i], 50), 0.01) << "x = " << x[i];
    }
}

// #2422: the visible portion 0.25 to 0.75 of a hard stroke of size 12 from x = 20 to x = 80, its dabs 1.2 px apart.
// The portion was counted in the points evaluated along the stroke, so it started one evaluated point late (the paint
// began at x = 30). As in the reference host, a dab is drawn if the stretch of the stroke from it to the next dab is
// visible: from the dab at x = 34.4 (pixel 28 covered at 0.1) to the one at x = 64.4 (pixel 69 at 0.9).
TEST_F(RotoPaintStrokeRenderTest, VisiblePortionAlongTheLength)
{
    NodePtr background = makeBackground(kDarkBackground);
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSolid, 12., line(20., 50., 80., 50.));
    ASSERT_TRUE( bool(stroke) );
    stroke->getBrushSpacingKnob()->setValue(0.1); // the spacing of the reference render (as refgen.py's)
    KnobDoublePtr visiblePortion = stroke->getBrushVisiblePortionKnob();
    visiblePortion->setValue(0.25, ViewSpec::all(), 0);
    visiblePortion->setValue(0.75, ViewSpec::all(), 1);
    ImagePtr image = renderAt(_rotoPaint, 1.);
    // the reference host's render, red along row 50
    EXPECT_NEAR(kDark, redAt(image, 27, 50), 1e-6);
    EXPECT_NEAR(overDark(0.1), redAt(image, 28, 50), 1e-3);
    EXPECT_NEAR(1., redAt(image, 29, 50), 1e-6);
    EXPECT_NEAR(1., redAt(image, 68, 50), 1e-6);
    EXPECT_NEAR(overDark(0.9), redAt(image, 69, 50), 1e-3);
    EXPECT_NEAR(kDark, redAt(image, 70, 50), 1e-6);

    stroke->getNatron25BrushKnob()->setValue(true);
    EXPECT_NEAR(kDark, redAt(renderAt(_rotoPaint, 1.), 29, 50), 1e-6) << "the Natron 2.5 brush";
}

// #2420: a strong Blur stroke (size 20, effect 20) along the edge between the dark and the bright regions, from y = 20
// to y = 80 (the TestRotoParity case rp_blur_strong). Its Blur node took the image as black beyond its edges (its
// default Border Conditions), so near the bottom of the image, at the end of the stroke, the blur faded to transparent
// black (alpha 0.93 at y = 12); the image is extended beyond its edges, as the reference host does: alpha 1 and the
// blurred edge (0.5 at x = 50).
TEST_F(RotoPaintStrokeRenderTest, StrongBlurNearTheEdgeOfTheImage)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_BLURCIMG }, "openfx-misc") ) {
        return;
    }
    NodePtr background = makeBackground({ { 1., 50., 0., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeBlur, 20., line(50., 20., 50., 80.));
    ASSERT_TRUE( bool(stroke) );
    stroke->getBrushEffectKnob()->setValue(20.);
    KnobChoicePtr boundary = std::dynamic_pointer_cast<KnobChoice>( stroke->getEffectNode()->getKnobByName("boundary") );
    ASSERT_TRUE( bool(boundary) );
    EXPECT_EQ( std::string("nearest"), boundary->getActiveEntry().id );
    ImagePtr image = renderAt(_rotoPaint, 1.);
    for (int y : { 12, 14, 20, 50 }) {
        EXPECT_NEAR(1., alphaAt(image, 50, y), 1e-4) << "y = " << y;
        EXPECT_NEAR(0.5, redAt(image, 50, y), 0.02) << "y = " << y; // the reference host's render: 0.500
    }

    stroke->getNatron25BrushKnob()->setValue(true);
    EXPECT_LT(alphaAt(renderAt(_rotoPaint, 1.), 50, 12), 0.95) << "the Natron 2.5 brush";
}

// #1909: a Sharpen stroke (size 20, hard, effect 20) along the edge between the dark and the bright regions, from y
// = 20 to y = 80 (the TestRotoParity case paint_sharpen), as the reference host's Sharpen brush, measured with an
// impulse and an edge: an unsharp mask, the image plus 0.5 times its difference with its blur, a Gaussian whose full
// width at half maximum is the effect. The edge overshoots on both sides: Natron's render of row 50 (x = 44 to 56)
// is that unsharp mask of the edge between x = 49 and x = 50, within the rounding of the discrete Gaussian, and with
// an effect of 5 the blur is narrower, and with 60 wider. (The reference host's render of that row is the same
// unsharp mask of an edge half a pixel to the right, at the centre of pixel 50: the parity cases paint_sharpen and
// rp_sharpen_soft compare with it.) Sharpen strokes had no node to render them, and Natron 2.5 could not make them:
// no project of an official release has one.
TEST_F(RotoPaintStrokeRenderTest, SharpenStrokeIsAnUnsharpMask)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_SHARPENCIMG }, "openfx-misc") ) {
        return;
    }
    NodePtr background = makeBackground({ { 1., 50., 0., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    // the format of the parity case, beyond which the edge pixels are repeated: the bright region reaches it
    ASSERT_TRUE( setBackgroundFormat(background, 100., 100.) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSharpen, 20., line(50., 20., 50., 80.));
    ASSERT_TRUE( bool(stroke) );
    ASSERT_TRUE( bool( stroke->getEffectNode() ) );
    // the blur is never computed on a reduced image (SharpenCImg's Quality, from openfx-misc 1298378b2 on)
    KnobIntPtr quality = std::dynamic_pointer_cast<KnobInt>( stroke->getEffectNode()->getKnobByName("quality") );
    if (quality) {
        EXPECT_EQ( 1000, quality->getValue() );
    }
    // the unsharp mask of the edge at x, with a blur of that full width at half maximum
    const auto unsharp = [](int x, double effect) {
        const double sigma = effect / ( 2. * std::sqrt( 2. * std::log(2.) ) );
        const double value = (x < 50) ? kDark : kBright;
        const double blur = kDark + (kBright - kDark) * 0.5 * std::erfc( (49.5 - x) / ( sigma * std::sqrt(2.) ) );

        return value + 0.5 * (value - blur);
    };
    stroke->getBrushEffectKnob()->setValue(20.);
    ImagePtr image = renderAt(_rotoPaint, 1.);
    for (int x = 44; x <= 56; x += 2) {
        EXPECT_NEAR(unsharp(x, 20.), redAt(image, x, 50), 0.002) << "x = " << x;
    }
    EXPECT_NEAR(1., alphaAt(image, 50, 50), 1e-5);
    EXPECT_NEAR(kDark, redAt(image, 20, 50), 1e-5) << "outside the stroke";

    stroke->getBrushEffectKnob()->setValue(5.);
    image = renderAt(_rotoPaint, 1.);
    for (int x : { 49, 50 }) {
        EXPECT_NEAR(unsharp(x, 5.), redAt(image, x, 50), 0.002) << "effect 5, x = " << x;
    }
    EXPECT_NEAR(kBright, redAt(image, 60, 50), 0.002) << "effect 5: the blur is narrower";

    // a large effect, whose blur reaches past the format, and which SharpenCImg (from openfx-misc 1298378b2 on) would
    // blur on a reduced image above its Quality
    stroke->getBrushEffectKnob()->setValue(60.);
    image = renderAt(_rotoPaint, 1.);
    for (int x = 44; x <= 56; x += 4) {
        EXPECT_NEAR(unsharp(x, 60.), redAt(image, x, 50), 0.002) << "effect 60, x = " << x;
    }
}

// An animated Effect of a Blur or Sharpen stroke (5 at frame 1, 20 at frame 10) animates the size of its BlurCImg or
// SharpenCImg node, in both dimensions, when it is set and after the project is saved and loaded: the stroke copied
// only the value at the current frame when the Effect changed (and, for a Sharpen stroke, on load too), so it rendered
// one size at every frame.
TEST_F(RotoPaintStrokeRenderTest, AnimatedEffectOfBlurAndSharpen)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_BLURCIMG, PLUGINID_OFX_SHARPENCIMG }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    _nodesInProjectFile = true;
    const auto checkSizes = [](const RotoStrokeItemPtr & stroke, const char* when) {
        KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( stroke->getEffectNode()->getKnobByName("size") );
        ASSERT_TRUE( bool(size) );
        for (int dim = 0; dim < 2; ++dim) {
            EXPECT_DOUBLE_EQ( 5., size->getValueAtTime(1., dim) ) << when << ", dimension " << dim;
            EXPECT_DOUBLE_EQ( 20., size->getValueAtTime(10., dim) ) << when << ", dimension " << dim;
        }
    };
    for (RotoStrokeType type : { eRotoStrokeTypeBlur, eRotoStrokeTypeSharpen }) {
        SCOPED_TRACE(type == eRotoStrokeTypeBlur ? "Blur" : "Sharpen");
        NodePtr background = makeBackground(kDarkBackground);
        ASSERT_TRUE( bool(background) );
        RotoStrokeItemPtr stroke = makeStroke(background, type, 20., line(50., 20., 50., 80.));
        ASSERT_TRUE( stroke && stroke->getEffectNode() );
        KnobDoublePtr effect = stroke->getBrushEffectKnob();
        KeyFrame key;
        effect->setValueAtTime(1., 5., ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key);
        effect->setValueAtTime(10., 20., ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key);
        checkSizes(stroke, "set");

        const std::string rotoPaintName = _rotoPaint->getScriptName();
        const std::string strokeName = stroke->getScriptName();
        ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("effect.ntp"), 0, eProjectFileFormatText) );
        stroke.reset();
        background.reset();
        _rotoPaint.reset();
        NodePtr rotoPaint;
        RotoStrokeItemPtr loaded = loadStroke(dir, QString::fromUtf8("effect.ntp"), rotoPaintName, strokeName, &rotoPaint);
        ASSERT_TRUE( loaded && loaded->getEffectNode() );
        checkSizes(loaded, "loaded");
    }
}

// The strokes of a project saved by Natron 2.5 and earlier keep the Natron 2.5 brush: the soft dab of
// SoftDabMatchesReferenceHost, saved as a text project without the Natron 2.5 brush parameter, then loaded as saved by
// Natron 2.6 (a development version: the brush of the reference host) and as saved by 2.5 (the Natron 2.5 brush). A
// new stroke has the brush of the reference host, and a 2.6 project saved with the Natron 2.5 brush checked keeps it.
TEST_F(RotoPaintStrokeRenderTest, StrokeOfNatron25ProjectKeepsItsBrush)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    _nodesInProjectFile = true;
    NodePtr background = makeBackground(kDarkBackground);
    ASSERT_TRUE( bool(background) );
    Point center = { 50.5, 50.5 };
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSolid, 40., std::vector<Point>(1, center));
    ASSERT_TRUE( bool(stroke) );
    EXPECT_FALSE( stroke->getNatron25BrushKnob()->getValue() ) << "a new stroke";
    stroke->getBrushHardnessKnob()->setValue(0.5);
    const std::string rotoPaintName = _rotoPaint->getScriptName();
    const std::string strokeName = stroke->getScriptName();
    for (int minor : { 6, 5 }) {
        ASSERT_TRUE( saveProjectWithoutNatron25Brush(dir, QString::fromUtf8("brush-2.%1.ntp").arg(minor), minor) );
    }
    // the same project saved with the Natron 2.5 brush checked
    stroke->getNatron25BrushKnob()->setValue(true);
    ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("brush-checked.ntp"), 0, eProjectFileFormatText) );
    stroke.reset();
    background.reset();
    _rotoPaint.reset();

    for (int minor : { 6, 5 }) {
        SCOPED_TRACE(minor);
        NodePtr rotoPaint;
        RotoStrokeItemPtr loaded = loadStroke(dir, QString::fromUtf8("brush-2.%1.ntp").arg(minor), rotoPaintName, strokeName, &rotoPaint);
        ASSERT_TRUE( bool(loaded) );
        EXPECT_EQ( minor == 5, loaded->getNatron25BrushKnob()->getValue() );
        const double red = redAt(renderAt(rotoPaint, 1.), 61, 50);
        if (minor == 5) {
            EXPECT_GT(red, 0.9);
        } else {
            EXPECT_NEAR(0.565, red, 0.002);
        }
    }

    // a 2.6 project with the Natron 2.5 brush checked loads it checked
    NodePtr rotoPaint;
    RotoStrokeItemPtr checked = loadStroke(dir, QString::fromUtf8("brush-checked.ntp"), rotoPaintName, strokeName, &rotoPaint);
    ASSERT_TRUE( bool(checked) );
    EXPECT_TRUE( checked->getNatron25BrushKnob()->getValue() );
    EXPECT_GT(redAt(renderAt(rotoPaint, 1.), 61, 50), 0.9);
}

// #2510: the hard dabs of the Natron 2.5 brush keep the opacity of the stroke when the pressure alters the opacity,
// as in Natron 2.5; those of the reference host's brush have the opacity times the pressure. Two hard strokes (size 20)
// at pressure 0.25, without build-up, each in a RotoPaint node of its own: one from x = 20 to x = 80, and one of a
// single point (a dab drawn by itself). Saved as a text project without the Natron 2.5 brush parameter, then loaded as
// saved by Natron 2.6 (opacity 0.25) and as saved by 2.5 (opaque).
TEST_F(RotoPaintStrokeRenderTest, HardStrokeOfNatron25ProjectKeepsItsOpacity)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    _nodesInProjectFile = true;
    NodePtr background = makeBackground(kDarkBackground);
    ASSERT_TRUE( bool(background) );
    const Point center = { 50.5, 50.5 };
    const std::vector<std::vector<Point> > strokePoints = { line(20., 50., 80., 50.), std::vector<Point>(1, center) };
    const std::vector<std::vector<int> > xs = { { 30, 50, 70 }, { 50 } }; // the pixels checked on row 50
    std::vector<std::string> rotoPaintNames, strokeNames;
    for (const std::vector<Point>& points : strokePoints) {
        RotoStrokeItemPtr stroke = makeStroke( background, eRotoStrokeTypeSolid, 20., points, std::vector<double>(points.size(), 0.25) );
        ASSERT_TRUE( bool(stroke) );
        stroke->getPressureOpacityKnob()->setValue(true);
        stroke->getBuildupKnob()->setValue(false); // the dabs don't add up: the stroke has the opacity of one dab
        rotoPaintNames.push_back( _rotoPaint->getScriptName() );
        strokeNames.push_back( stroke->getScriptName() );
    }
    for (int minor : { 6, 5 }) {
        ASSERT_TRUE( saveProjectWithoutNatron25Brush(dir, QString::fromUtf8("hard-2.%1.ntp").arg(minor), minor) );
    }
    background.reset();
    _rotoPaint.reset();

    for (int minor : { 6, 5 }) {
        for (std::size_t i = 0; i < strokePoints.size(); ++i) {
            SCOPED_TRACE( std::to_string(minor) + (i ? ", a single point" : ", a line") );
            NodePtr rotoPaint;
            RotoStrokeItemPtr loaded = loadStroke(dir, QString::fromUtf8("hard-2.%1.ntp").arg(minor), rotoPaintNames[i], strokeNames[i], &rotoPaint);
            ASSERT_TRUE( bool(loaded) );
            EXPECT_EQ( minor == 5, loaded->getNatron25BrushKnob()->getValue() );
            const ImagePtr image = renderAt(rotoPaint, 1.);
            for (int x : xs[i]) {
                EXPECT_NEAR( (minor == 5) ? 1. : overDark(0.25), redAt(image, x, 50), 0.01 ) << "x = " << x;
            }
        }
    }
}

// #2510: the Natron 2.5 brush is a hidden parameter of the strokes, which the RotoPaint node does not show. A project
// saved by Natron 2.5 still sets it, and it stays hidden; so does a project that saved it visible (a development
// version of 2.6 did).
TEST_F(RotoPaintStrokeRenderTest, Natron25BrushIsHidden)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    _nodesInProjectFile = true;
    NodePtr background = makeBackground(kDarkBackground);
    ASSERT_TRUE( bool(background) );
    Point center = { 50.5, 50.5 };
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSolid, 20., std::vector<Point>(1, center));
    ASSERT_TRUE( bool(stroke) );
    EXPECT_TRUE( stroke->getNatron25BrushKnob()->getIsSecret() ) << "a new stroke";
    EXPECT_FALSE( bool( _rotoPaint->getKnobByName("natron25Brush") ) ) << "the RotoPaint node";
    const std::string rotoPaintName = _rotoPaint->getScriptName();
    const std::string strokeName = stroke->getScriptName();
    ASSERT_TRUE( saveProjectWithoutNatron25Brush(dir, QString::fromUtf8("hidden-2.5.ntp"), 5) );
    stroke->getNatron25BrushKnob()->setSecret(false);
    ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("visible.ntp"), 0, eProjectFileFormatText) );
    stroke.reset();
    background.reset();
    _rotoPaint.reset();

    NodePtr rotoPaint;
    RotoStrokeItemPtr loaded = loadStroke(dir, QString::fromUtf8("hidden-2.5.ntp"), rotoPaintName, strokeName, &rotoPaint);
    ASSERT_TRUE( bool(loaded) );
    EXPECT_TRUE( loaded->getNatron25BrushKnob()->getValue() ) << "a project of Natron 2.5";
    EXPECT_TRUE( loaded->getNatron25BrushKnob()->getIsSecret() ) << "a project of Natron 2.5";
    EXPECT_FALSE( bool( rotoPaint->getKnobByName("natron25Brush") ) ) << "the RotoPaint node of a project of Natron 2.5";

    loaded = loadStroke(dir, QString::fromUtf8("visible.ntp"), rotoPaintName, strokeName, &rotoPaint);
    ASSERT_TRUE( bool(loaded) );
    EXPECT_FALSE( loaded->getNatron25BrushKnob()->getValue() ) << "saved visible";
    EXPECT_TRUE( loaded->getNatron25BrushKnob()->getIsSecret() ) << "saved visible";
}

// The interactive render of a stroke (RotoStrokeItem::renderSingleStroke(), while it is painted) adds each new part of
// the stroke over the image painted so far, whose coverage it reads back. A stroke from x = 20 to x = 40 in two parts:
// pixel 22, painted by the first part only, stays painted after the second, whatever the colour and the channels of the
// image. With the float brush, an RGB image (no alpha) was read in the red channel over the red of the colour: for a
// green stroke, nothing, and each part erased what was painted before it in its bounding box. With the Natron 2.5 brush
// (the strokes of Natron 2.5 projects), the image is converted to a Cairo image before each part and back afterwards:
// the conversion read the blue channel over the blue of the colour (a colour with no blue, or black, erased the parts
// painted so far), and an RGB image failed an assertion and was read at the offsets of an RGBA image.
TEST_F(RotoPaintStrokeRenderTest, InteractiveStrokeKeepsWhatIsPainted)
{
    NodePtr background = makeBackground(kDarkBackground);
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSolid, 12., line(20., 50., 40., 50.));
    ASSERT_TRUE( bool(stroke) );
    const auto part = [](double x1, double x2) {
        std::list<std::pair<Point, double> > points;
        for (double x = x1; x <= x2; x += 2.) {
            Point p = { x, 50. };
            points.push_back( std::make_pair(p, 1.) );
        }
        return points;
    };
    struct Case
    {
        const char* name;
        bool rgba;
        double green; // the colour is (0, green, 0)
    };
    const Case cases[] = {
        { "green on RGB", false, 1. },
        { "green on RGBA", true, 1. },
        { "black on RGBA", true, 0. },
    };
    for (const bool natron25Brush : { false, true }) {
        stroke->getNatron25BrushKnob()->setValue(natron25Brush);
        for (const Case& c : cases) {
            SCOPED_TRACE( std::string(natron25Brush ? "Natron 2.5 brush, " : "float brush, ") + c.name );
            stroke->setColor(1., 0., c.green, 0.);
            const ImagePlaneDesc& comps = c.rgba ? ImagePlaneDesc::getRGBAComponents() : ImagePlaneDesc::getRGBComponents();
            const int nComps = c.rgba ? 4 : 3;
            ImagePtr image;
            double distToNext = stroke->renderSingleStroke(RectD(10., 40., 40., 60.), part(20., 30.), 0, 1., comps, eImageBitDepthFloat, 0., &image);
            ASSERT_TRUE( image && ( (int)image->getComponentsCount() == nComps ) );
            const auto at = [&](int x, int channel) {
                Image::ReadAccess access = image->getReadRights();

                return reinterpret_cast<const float*>( access.pixelAt(x, 50) )[channel];
            };
            const auto expectPainted = [&](int x, const char* what) {
                EXPECT_NEAR(c.green, at(x, 1), 1e-6) << what << ", green";
                if (c.rgba) {
                    EXPECT_NEAR(1., at(x, 3), 1e-6) << what << ", alpha";
                }
            };
            expectPainted(22, "the first part");
            stroke->renderSingleStroke(RectD(22., 40., 50., 60.), part(30., 40.), 0, 1., comps, eImageBitDepthFloat, distToNext, &image);
            expectPainted(22, "the first part, after the second part");
            expectPainted(38, "the second part");
        }
    }
}

// #2556: the image of the parts of a stroke painted so far may be held by an OfxImage of a render that still runs (the
// image that Node::getOrRenderLastStrokeImage() returned to it), which pins it (Image::BufferPin) and doesn't lock
// it. The next part is painted into a copy, which becomes the stroke image: the held image keeps its buffer, its bounds
// and its pixels. It was grown in place, which a pin forbids (an assertion failed in a Debug build, and the part was
// painted past the bounds of the image in a Release build), and painted while the plug-in read it. Without a pin, the
// next part is painted into the image itself. With the float brush, and with the Natron 2.5 brush (the strokes of Natron 2.5
// projects), whose drawing converts the image to and from a Cairo image while it holds the image's write lock.
TEST_F(RotoPaintStrokeRenderTest, InteractiveStrokeDoesNotChangeAPinnedImage)
{
    NodePtr background = makeBackground(kDarkBackground);
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSolid, 12., line(20., 50., 60., 50.));
    ASSERT_TRUE( bool(stroke) );
    stroke->setColor(1., 0., 1., 0.);
    const auto part = [](double x1, double x2) {
        std::list<std::pair<Point, double> > points;
        for (double x = x1; x <= x2; x += 2.) {
            Point p = { x, 50. };
            points.push_back( std::make_pair(p, 1.) );
        }
        return points;
    };
    const auto greenAt = [](const ImagePtr & image, int x) {
        Image::ReadAccess access = image->getReadRights();
        const float* pix = reinterpret_cast<const float*>( access.pixelAt(x, 50) );

        return pix ? pix[1] : -1.f;
    };
    const auto pixels = [](const ImagePtr & image) {
        Image::ReadAccess access = image->getReadRights();
        const RectI& bounds = image->getBounds();
        std::vector<float> ret;
        for (int y = bounds.y1; y < bounds.y2; ++y) {
            const float* row = reinterpret_cast<const float*>( access.pixelAt(bounds.x1, y) );
            ret.insert(ret.end(), row, row + (std::size_t)bounds.width() * 3);
        }

        return ret;
    };
    for (const bool natron25Brush : { false, true }) {
        SCOPED_TRACE(natron25Brush ? "Natron 2.5 brush" : "float brush");
        stroke->getNatron25BrushKnob()->setValue(natron25Brush);
        ImagePtr image;
        const ImagePlaneDesc& rgb = ImagePlaneDesc::getRGBComponents();
        double distToNext = stroke->renderSingleStroke(RectD(10., 40., 40., 60.), part(20., 30.), 0, 1., rgb, eImageBitDepthFloat, 0., &image);
        ASSERT_TRUE( image && (image->getComponentsCount() == 3) );
        const ImagePtr held = image;
        const RectI heldBounds = held->getBounds();
        const std::vector<float> heldPixels = pixels(held);
        {
            const Image::BufferPin pin(held);
            // the next part, outside the bounds of the held image
            distToNext = stroke->renderSingleStroke(RectD(22., 40., 50., 60.), part(30., 40.), 0, 1., rgb, eImageBitDepthFloat, distToNext, &image);
            EXPECT_NE(held, image) << "the next part was painted into the held image";
            EXPECT_EQ( heldBounds, held->getBounds() );
            EXPECT_TRUE( heldPixels == pixels(held) ) << "the pixels of the held image changed";
            EXPECT_TRUE( image->getBounds().contains( RectI(10, 40, 50, 60) ) );
            EXPECT_NEAR(1., greenAt(image, 22), 1e-6) << "the first part, in the copy";
            EXPECT_NEAR(1., greenAt(image, 38), 1e-6) << "the second part";

            // the held image is no longer the stroke image: a part within the bounds is painted into the copy itself
            const ImagePtr copy = image;
            distToNext = stroke->renderSingleStroke(RectD(30., 40., 50., 60.), part(40., 42.), 0, 1., rgb, eImageBitDepthFloat, distToNext, &image);
            EXPECT_EQ(copy, image);
        }
        // within the bounds of a pinned stroke image: a copy too, as the plug-in reads its pixels
        const ImagePtr current = image;
        const std::vector<float> currentPixels = pixels(current);
        {
            const Image::BufferPin pin(current);
            stroke->renderSingleStroke(RectD(30., 40., 50., 60.), part(42., 44.), 0, 1., rgb, eImageBitDepthFloat, distToNext, &image);
            EXPECT_NE(current, image);
            EXPECT_TRUE( currentPixels == pixels(current) ) << "the pixels of the held image changed";
            EXPECT_NEAR(1., greenAt(image, 44), 1e-6);
        }
    }
}

// A Blur stroke saved in a project and loaded again renders as it did: the project restored the effect into the
// horizontal size of its Blur node only, the vertical one keeping its default, so the loaded stroke blurred
// differently from the one made in the session (or loaded from a Python project). Strokes with the Natron 2.5 brush
// (the projects of Natron 2.5 and earlier) keep the former loading.
TEST_F(RotoPaintStrokeRenderTest, BlurStrokeLoadedFromAProject)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_BLURCIMG }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    _nodesInProjectFile = true;
    NodePtr background = makeBackground({ { 1., 0., 50., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeBlur, 20., line(30., 50., 70., 50.));
    ASSERT_TRUE( bool(stroke) );
    stroke->getBrushEffectKnob()->setValue(10.);
    const std::string rotoPaintName = _rotoPaint->getScriptName();
    const std::string strokeName = stroke->getScriptName();
    // the horizontal edge (bright above y = 50), blurred across: rows 46 to 54 of column 50
    std::vector<double> session;
    {
        const ImagePtr image = renderAt(_rotoPaint, 1.);
        for (int y = 46; y <= 54; ++y) {
            session.push_back( redAt(image, 50, y) );
        }
    }
    ASSERT_GT(session.front(), kDark + 0.01) << "blurred across the edge";
    ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("blur.ntp"), 0, eProjectFileFormatText) );
    stroke.reset();
    background.reset();
    _rotoPaint.reset();
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("blur.ntp") ) );
    NodePtr rotoPaint = project->getNodeByName(rotoPaintName);
    ASSERT_TRUE( rotoPaint && rotoPaint->getRotoContext() );
    RotoStrokeItemPtr loaded = std::dynamic_pointer_cast<RotoStrokeItem>( rotoPaint->getRotoContext()->getItemByName(strokeName) );
    ASSERT_TRUE( bool(loaded) );
    KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( loaded->getEffectNode()->getKnobByName("size") );
    ASSERT_TRUE( bool(size) );
    EXPECT_EQ( 10., size->getValue(0) );
    EXPECT_EQ( 10., size->getValue(1) );
    const ImagePtr image = renderAt(rotoPaint, 1.);
    for (int y = 46; y <= 54; ++y) {
        EXPECT_NEAR(session[y - 46], redAt(image, 50, y), 1e-6) << "y = " << y;
    }
}

// #2417: a Clone stroke along y = 55 from x = 20 to x = 80, its source rotated 90 degrees and scaled 0.5 about (50, 50)
// (the TestRotoParity case clone_transform): the transformed source, 50 px wide, doesn't reach the ends of the stroke,
// where the clone was transparent black (a hole in the image). As in the reference host, the source is extended by
// its edge pixels: a new Clone stroke has Black Outside off and its Transform node Extend Edges on (openfx-misc's
// Transform with it; the test is skipped without), and the ends of the stroke show the dark edge of the source, alpha
// 1. The Natron 2.5 brush keeps the hole.
TEST_F(RotoPaintStrokeRenderTest, CloneWithATransformedSourceExtendsItsEdges)
{
    // a 100x100 source, as in the reference host's render (a larger one would cover the ends of the stroke)
    appPTR->getTopLevelInstance()->getProject()->setOrAddProjectFormat( Format(0, 0, 100, 100, "RotoParity", 1.) );
    NodePtr background = makeBackground({ { 1., 40., 40., 70., 70. } });
    ASSERT_TRUE( bool(background) );
    _rotoPaint = create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( _rotoPaint && _rotoPaint->connectInput(background, 0) && _rotoPaint->getRotoContext() );
    // a new stroke, as from the viewer or Python
    RotoStrokeItemPtr stroke = _rotoPaint->getRotoContext()->makeStroke(eRotoStrokeTypeClone, "Clone", false);
    ASSERT_TRUE( bool(stroke) );
    if ( !stroke->getEffectNode()->getKnobByName("extendEdges") ) {
        GTEST_SKIP() << "the Transform plug-in has no Extend Edges (openfx-misc with SupportExt's extendEdges)";
    }
    KnobBoolPtr blackOutside = std::dynamic_pointer_cast<KnobBool>( stroke->getKnobByName("blackOutside") );
    ASSERT_TRUE( bool(blackOutside) );
    EXPECT_FALSE( blackOutside->getValue() ) << "a new Clone stroke";
    std::vector<RotoPoint> strokePoints;
    const std::vector<Point> points = line(20., 55., 80., 55.);
    for (std::size_t i = 0; i < points.size(); ++i) {
        strokePoints.push_back( RotoPoint(points[i], 1., 0.01 * i) );
    }
    stroke->addStroke(strokePoints);
    stroke->setStrokeFinished();
    KnobChoicePtr lifeTime = std::dynamic_pointer_cast<KnobChoice>( stroke->getKnobByName("lifeTime") );
    ASSERT_TRUE( bool(lifeTime) );
    lifeTime->setValue(0); // All
    stroke->getBrushSizeKnob()->setValue(16.);
    stroke->getBrushHardnessKnob()->setValue(1.);
    KnobDoublePtr rotate = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneRotate") );
    KnobDoublePtr scale = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneScale") );
    KnobDoublePtr center = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneCenter") );
    ASSERT_TRUE(rotate && scale && center);
    rotate->setValue(90.);
    scale->setValues(0.5, 0.5, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    center->setValues(50., 50., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    ImagePtr image = renderAt(_rotoPaint, 1.);
    for (int x : { 22, 26, 76, 78 }) { // the ends of the stroke, beyond the transformed source
        EXPECT_NEAR(1., alphaAt(image, x, 55), 1e-5) << "x = " << x;
        EXPECT_NEAR(kDark, redAt(image, x, 55), 1e-5) << "x = " << x << " (the reference host's render: 0.1)";
    }
    EXPECT_NEAR(kBright, redAt(image, 50, 55), 1e-5) << "the centre, from the transformed rectangle";

    stroke->getNatron25BrushKnob()->setValue(true);
    blackOutside->setValue(true);
    EXPECT_LT(alphaAt(renderAt(_rotoPaint, 1.), 22, 55), 0.5) << "the Natron 2.5 brush: a hole";
}

// #2485: a Clone stroke at x = 70, over the dark background, whose source is 20 px to its left, at x = 50 in a square
// shape (red 0.25, from 20 to 60). The reference host's Clone tool clones the foreground, the image
// painted by the items below the stroke: the stroke copies the shape. A new Clone stroke, made from Python as from the
// viewer's Clone tool, has the foreground as its Source; a Clone stroke whose Source is the background (as those of
// Natron 2.5 projects) copies the background, and keeps it in a Python project, which writes the Source of a Clone
// stroke also at the default of the parameter (the background).
TEST_F(RotoPaintStrokeRenderTest, CloneStrokeOverAShapeClonesTheShape)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    _nodesInProjectFile = true;
    NodePtr background = makeBackground({ { 1., 90., 0., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    _rotoPaint = create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( _rotoPaint && _rotoPaint->connectInput(background, 0) && _rotoPaint->getRotoContext() );
    const RotoContextPtr context = _rotoPaint->getRotoContext();
    BezierPtr square = context->makeBezier(20., 20., kRotoBezierBaseName, 1., false);
    ASSERT_TRUE( bool(square) );
    for (const auto& p : { std::make_pair(60., 20.), std::make_pair(60., 80.), std::make_pair(20., 80.) }) {
        square->addControlPoint(p.first, p.second, 1.);
    }
    square->setCurveFinished(true);
    for (int i = 0; i < 3; ++i) {
        square->getColorKnob()->setValue(0.25, ViewSpec::all(), i);
    }
    RotoStrokeItemPtr stroke = context->makeStroke(eRotoStrokeTypeClone, "Clone", false);
    ASSERT_TRUE( bool(stroke) );
    EXPECT_EQ( 0, stroke->getBrushSourceTypeKnob()->getValue() ) << "a new Clone stroke clones the foreground";
    std::vector<RotoPoint> strokePoints;
    const std::vector<Point> points = line(70., 30., 70., 70.);
    for (std::size_t i = 0; i < points.size(); ++i) {
        strokePoints.push_back( RotoPoint(points[i], 1., 0.01 * i) );
    }
    stroke->addStroke(strokePoints);
    stroke->setStrokeFinished();
    KnobChoicePtr lifeTime = std::dynamic_pointer_cast<KnobChoice>( stroke->getKnobByName("lifeTime") );
    KnobDoublePtr translate = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneTranslate") );
    ASSERT_TRUE(lifeTime && translate);
    lifeTime->setValue(0); // All
    stroke->getBrushSizeKnob()->setValue(10.);
    stroke->getBrushHardnessKnob()->setValue(1.);
    translate->setValues(20., 0., ViewSpec::all(), eValueChangedReasonNatronInternalEdited); // copies x = 50 to x = 70
    EXPECT_NEAR(0.25, redAt(renderAt(_rotoPaint, 1.), 70, 50), 1e-5) << "the shape, as composited below the stroke";

    stroke->getBrushSourceTypeKnob()->setValue(1); // background
    EXPECT_NEAR(kDark, redAt(renderAt(_rotoPaint, 1.), 70, 50), 1e-5) << "the background";
    const std::string rotoPaintName = _rotoPaint->getScriptName();
    const std::string strokeName = stroke->getScriptName();
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("clone.py"), 0, eProjectFileFormatPython ) );
    stroke.reset();
    square.reset();
    background.reset();
    _rotoPaint.reset();
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("clone.py") ) );
    NodePtr rotoPaint = project->getNodeByName(rotoPaintName);
    ASSERT_TRUE( rotoPaint && rotoPaint->getRotoContext() );
    RotoStrokeItemPtr loaded = std::dynamic_pointer_cast<RotoStrokeItem>( rotoPaint->getRotoContext()->getItemByName(strokeName) );
    ASSERT_TRUE( bool(loaded) );
    EXPECT_EQ( 1, loaded->getBrushSourceTypeKnob()->getValue() ) << "the background, kept by the Python project";
    EXPECT_NEAR(kDark, redAt(renderAt(rotoPaint, 1.), 70, 50), 1e-5);
}

// #2489: a Clone stroke of a RotoPaint node whose input is a Transform (a translation by (0.37, 0.21)), its source
// rotated 30 degrees and scaled 0.8 about (50, 50). Natron resampled the image twice, the TimeOffset node of the stroke
// between the two transforms stopping their concatenation, which softens the cloned image. The stroke renders as the
// same stroke whose Transform does both (its translation plus the rotated and scaled upstream one) on the image itself:
// within rounding. The reference host resamples twice there (measured black-box: its render equals, to the bit, that of
// the same two transforms with a Grade between them, which stops its concatenation), a loss of sharpness that Natron
// does not copy. The Natron 2.5 brush keeps the TimeOffset node, and the two resamplings.
TEST_F(RotoPaintStrokeRenderTest, CloneConcatenatesWithAnUpstreamTransform)
{
    NodePtr background = makeBackground({ { 1., 40., 0., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    const NodePtr transform = create(PLUGINID_OFX_TRANSFORM);
    ASSERT_TRUE( transform && transform->connectInput(background, 0) );
    KnobDoublePtr upstreamTranslate = std::dynamic_pointer_cast<KnobDouble>( transform->getKnobByName("translate") );
    ASSERT_TRUE( bool(upstreamTranslate) );
    const double tx = 0.37, ty = 0.21;
    upstreamTranslate->setValues(tx, ty, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    const double angle = 30., scale = 0.8, cx = 50., cy = 50.;
    // the stroke, with its Transform's translation (tx2, ty2)
    const auto clone = [&](const NodePtr & input, double tx2, double ty2) {
        RotoStrokeItemPtr stroke = makeStroke(input, eRotoStrokeTypeClone, 30., line(50., 20., 50., 80.));
        if (!stroke) {
            return stroke;
        }
        KnobDoublePtr translate = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneTranslate") );
        KnobDoublePtr rotate = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneRotate") );
        KnobDoublePtr scaleKnob = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneScale") );
        KnobDoublePtr center = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneCenter") );
        if (!translate || !rotate || !scaleKnob || !center) {
            ADD_FAILURE() << "no clone transform parameters";

            return RotoStrokeItemPtr();
        }
        translate->setValues(tx2, ty2, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        rotate->setValue(angle);
        scaleKnob->setValues(scale, scale, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        center->setValues(cx, cy, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);

        return stroke;
    };
    const RotoStrokeItemPtr stroke = clone(transform, 0., 0.);
    ASSERT_TRUE( bool(stroke) );
    const NodePtr rotoPaint = _rotoPaint;
    // the stroke's Transform maps p to R S (p - c) + c + t: after the upstream translation u, to R S (p - c) + c + R S u
    const double a = angle * M_PI / 180.;
    ASSERT_TRUE( bool( clone(background, scale * (std::cos(a) * tx - std::sin(a) * ty), scale * (std::sin(a) * tx + std::cos(a) * ty) ) ) );
    const NodePtr once = _rotoPaint;

    const ImagePtr image = renderAt(rotoPaint, 1.);
    const ImagePtr expected = renderAt(once, 1.);
    ASSERT_TRUE(image && expected);
    double largest = 0.;
    for (int y = 25; y < 76; ++y) {
        for (int x = 38; x < 63; ++x) {
            largest = std::max( largest, std::abs( redAt(image, x, y) - redAt(expected, x, y) ) );
        }
    }
    EXPECT_LT(largest, 1e-4) << "the source resampled once";

    // a time offset puts the TimeOffset node back between the transforms, and an offset of 0 takes it out again
    stroke->getTimeOffsetKnob()->setValue(-1);
    EXPECT_EQ( stroke->getTimeOffsetNode(), stroke->getEffectNode()->getInput(0) ) << "a time offset";
    stroke->getTimeOffsetKnob()->setValue(0);
    EXPECT_EQ( transform, stroke->getEffectNode()->getInput(0) ) << "the time offset back to 0";

    stroke->getNatron25BrushKnob()->setValue(true);
    EXPECT_EQ( stroke->getTimeOffsetNode(), stroke->getEffectNode()->getInput(0) ) << "the Natron 2.5 brush";
    EXPECT_EQ( transform, stroke->getTimeOffsetNode()->getInput(0) );
}

// https://github.com/NatronGitHub/Natron/issues/2558: a Clone stroke set to Downscale Filtering Rows, its source scaled
// 0.5 about (50, 50), so that the source is scaled down, renders with Rows: its Transform node gets Rows (by option ID) and
// reports no "Unknown downscale filtering", and the stroke shows the bright rectangle it clones. Skipped with a
// Transform plug-in without Rows (openfx-misc before openfx-supportext#349).
TEST_F(RotoPaintStrokeRenderTest, CloneStrokeWithRowsRenders)
{
    NodePtr background = makeBackground({ { 1., 40., 40., 70., 70. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeClone, 16., line(50., 20., 50., 80.));
    ASSERT_TRUE( bool(stroke) );
    KnobChoicePtr transformDownscale = std::dynamic_pointer_cast<KnobChoice>( stroke->getEffectNode()->getKnobByName("downscaleFiltering") );
    if (!transformDownscale) {
        GTEST_SKIP() << "the Transform plug-in has no Downscale Filtering choice";
    }
    if ( !transformDownscale->hasOption_mt_safe("rows") ) {
        GTEST_SKIP() << "the Transform plug-in has no Rows (openfx-misc before openfx-supportext#349)";
    }
    KnobChoicePtr strokeDownscale = std::dynamic_pointer_cast<KnobChoice>( stroke->getKnobByName("cloneDownscaleFiltering") );
    KnobDoublePtr scale = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneScale") );
    KnobDoublePtr center = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneCenter") );
    ASSERT_TRUE(strokeDownscale && scale && center);
    scale->setValues(0.5, 0.5, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    center->setValues(50., 50., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    strokeDownscale->setValueFromID("rows", 0);
    // the option at the index, which the plug-in renders
    EXPECT_EQ( "rows", transformDownscale->getEntry( transformDownscale->getValue() ).id ) << "the stroke's Transform";

    // the tests run in background mode, where Node::setPersistentMessage() prints the message
    testing::internal::CaptureStdout();
    const ImagePtr image = renderAt(_rotoPaint, 1.);
    const std::string output = testing::internal::GetCapturedStdout();
    ASSERT_TRUE( bool(image) ) << "the render failed";
    EXPECT_EQ( std::string::npos, output.find("Unknown downscale filtering") ) << output;
    // (50, 55) clones (50, 60), inside the bright rectangle; (50, 65), on the bright rectangle, clones (50, 80), outside it,
    // so it is dark only if the clone draws
    EXPECT_NEAR(kBright, redAt(image, 50, 55), 1e-5);
    EXPECT_NEAR(kDark, redAt(image, 50, 65), 1e-5);
}

// #3156: a Clone stroke's Downscale Filtering with an expression that reads the stroke (thisItem): its Transform node
// follows the stroke's parameter, whose expression is evaluated with the stroke. It got a copy of the expression,
// which it compiled with itself, where thisItem doesn't exist: an invalid expression and the first option.
TEST_F(RotoPaintStrokeRenderTest, CloneDownscaleFilteringExpressionRenders)
{
    NodePtr background = makeBackground({ { 1., 40., 40., 70., 70. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeClone, 16., line(50., 20., 50., 80.));
    ASSERT_TRUE( bool(stroke) );
    KnobChoicePtr transformDownscale = std::dynamic_pointer_cast<KnobChoice>( stroke->getEffectNode()->getKnobByName("downscaleFiltering") );
    if ( !transformDownscale || !transformDownscale->hasOption_mt_safe("rows") ) {
        GTEST_SKIP() << "the Transform plug-in has no Rows in Downscale Filtering (openfx-misc before openfx-supportext#349)";
    }
    KnobChoicePtr strokeDownscale = std::dynamic_pointer_cast<KnobChoice>( stroke->getKnobByName("cloneDownscaleFiltering") );
    KnobDoublePtr scale = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneScale") );
    KnobDoublePtr center = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneCenter") );
    ASSERT_TRUE(strokeDownscale && scale && center);
    int rows = -1;
    const std::vector<ChoiceOption> options = strokeDownscale->getEntries_mt_safe();
    for (std::size_t i = 0; i < options.size(); ++i) {
        if (options[i].id == "rows") {
            rows = (int)i;
        }
    }
    ASSERT_GT(rows, 0) << "Rows, not the first option";
    scale->setValues(0.5, 0.5, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    center->setValues(50., 50., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    strokeDownscale->setExpression(0, std::to_string(rows) + " if thisItem.getScriptName() else 0", false, true);
    strokeDownscale->evaluateValueChange(0, 1., ViewIdx(0), eValueChangedReasonNatronInternalEdited);
    EXPECT_EQ( "", transformDownscale->getExpression(0) ) << "no copy of the stroke's expression";
    EXPECT_FALSE( stroke->getEffectNode()->getApp()->isInvalidExpressionKnob( transformDownscale.get() ) );
    EXPECT_EQ( "rows", transformDownscale->getEntry( transformDownscale->getValueAtTime(1.) ).id ) << "the stroke's Transform";

    testing::internal::CaptureStdout();
    const ImagePtr image = renderAt(_rotoPaint, 1.);
    const std::string output = testing::internal::GetCapturedStdout();
    ASSERT_TRUE( bool(image) ) << "the render failed";
    EXPECT_EQ( std::string::npos, output.find("NameError") ) << output;
    EXPECT_NEAR(kBright, redAt(image, 50, 55), 1e-5);
    EXPECT_NEAR(kDark, redAt(image, 50, 65), 1e-5);
}

// A Clone stroke pasted in the session (the Roto panel's paste: a new stroke whose nodes are made, which gets the values
// of the copied one; its nodes were then made again, #2494) cloned as if it had no clone transform until the project was
// loaded again: making its nodes didn't give its Transform node its clone parameters, as loading does. A stroke along
// x = 30 cloning the bright region 30 px away, and its pasted copy, the original deactivated: the copy clones the same.
TEST_F(RotoPaintStrokeRenderTest, PastedCloneStrokeKeepsItsTransform)
{
    NodePtr background = makeBackground({ { 1., 50., 0., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeClone, 16., line(30., 20., 30., 80.));
    ASSERT_TRUE( bool(stroke) );
    KnobDoublePtr translate = stroke->getBrushCloneTranslateKnob();
    for (double dx : { 30., -30. }) {
        translate->setValues(dx, 0., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        if (redAt(renderAt(_rotoPaint, 1.), 30, 50) > 0.5) {
            break;
        }
    }
    const double original = redAt(renderAt(_rotoPaint, 1.), 30, 50);
    ASSERT_NEAR(kBright, original, 1e-5) << "the stroke clones the bright region";

    // the paste of the Roto panel (Gui/RotoPanel.cpp)
    RotoStrokeItemPtr copy( new RotoStrokeItem( eRotoStrokeTypeClone, stroke->getContext(), "Clone2", RotoLayerPtr() ) );
    copy->createNodes();
    stroke->getParentLayer()->insertItem(copy, 0);
    copy->clone( stroke.get() );
    copy->setScriptName("Clone2");
    // the original only on frame 100
    KnobChoicePtr lifeTime = std::dynamic_pointer_cast<KnobChoice>( stroke->getKnobByName("lifeTime") );
    ASSERT_TRUE( bool(lifeTime) );
    lifeTime->setValue(1); // Single
    stroke->getLifeTimeFrameKnob()->setValue(100);
    EXPECT_NEAR(original, redAt(renderAt(_rotoPaint, 1.), 30, 50), 1e-5) << "the pasted copy";
}

// #2492: a new Clone or Reveal stroke rotates and scales its source about the centre of the format of its RotoPaint
// node (that of its input), as in the reference host (whose new strokes take the clone transform of the toolbar,
// centred on the format of the RotoPaint node when it is made). Its Center was (0, 0), the default of the parameter,
// but in the session its Transform node pivoted about the centre of the project: the Transform plug-in moves its
// centre when its source is connected (outside a project load); after a reload it pivoted about (0, 0). A 100x100
// input in a 200x200 project, strokes made by Python and in the viewer: their Center and their Transform node's are
// (50, 50), also after a change of Time Offset Mode (which connects the Transform node again). A Clone stroke along
// y = 50 on a source bright above y = 50, its source rotated 90 degrees about (50, 50): its left end shows the bright
// half, its right end the dark one; about the project centre (100, 100), its right end would show the bright top
// edge.
TEST_F(RotoPaintStrokeRenderTest, NewCloneStrokeRotatesAboutTheFormatCentre)
{
    appPTR->getTopLevelInstance()->getProject()->setOrAddProjectFormat( Format(0, 0, 200, 200, "RotoParity200", 1.) );
    NodePtr background = makeBackground({ { 1., 0., 50., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    ASSERT_TRUE( setBackgroundFormat(background, 100., 100.) );
    for (bool viewerOrder : { false, true }) {
        for (RotoStrokeType type : { eRotoStrokeTypeReveal, eRotoStrokeTypeClone }) {
            SCOPED_TRACE( std::string(viewerOrder ? "viewer" : "Python") + ( (type == eRotoStrokeTypeClone) ? " Clone" : " Reveal" ) );
            RotoStrokeItemPtr stroke = makeStroke(background, type, 16., line(20., 50., 80., 50.), std::vector<double>(), viewerOrder);
            ASSERT_TRUE( bool(stroke) );
            KnobDoublePtr center = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneCenter") );
            ASSERT_TRUE( bool(center) );
            EXPECT_EQ( 50., center->getValue(0) );
            EXPECT_EQ( 50., center->getValue(1) );
            KnobDoublePtr transformCenter = std::dynamic_pointer_cast<KnobDouble>( stroke->getEffectNode()->getKnobByName("center") );
            ASSERT_TRUE( bool(transformCenter) );
            EXPECT_EQ( 50., transformCenter->getValue(0) ) << "the Transform node of the stroke";
            EXPECT_EQ( 50., transformCenter->getValue(1) ) << "the Transform node of the stroke";
            KnobChoicePtr timeOffsetMode = stroke->getTimeOffsetModeKnob();
            timeOffsetMode->setValue(1); // Absolute
            timeOffsetMode->setValue(0); // Relative
            EXPECT_EQ( 50., transformCenter->getValue(0) ) << "after a change of Time Offset Mode";
            EXPECT_EQ( 50., transformCenter->getValue(1) ) << "after a change of Time Offset Mode";
            if (type != eRotoStrokeTypeClone) {
                continue;
            }
            KnobDoublePtr rotate = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneRotate") );
            ASSERT_TRUE( bool(rotate) );
            rotate->setValue(90.);
            const ImagePtr image = renderAt(_rotoPaint, 1.);
            EXPECT_NEAR(kBright, redAt(image, 24, 50), 1e-5) << "from (50, 76), as in the reference host";
            EXPECT_NEAR(kDark, redAt(image, 76, 50), 1e-5) << "from (50, 24), as in the reference host";
        }
    }
}

// #2492: a pasted Clone stroke renders as the stroke it copies, whose Center (5, 5) is neither the centre of its source
// nor that of the project: the Transform node of the copy (made when the copy is pasted, then connected) moved its
// centre to the centre of its source. A stroke along y = 5 whose source is rotated -90 degrees about (5, 5) clones
// the column x = 5, bright above y = 50 (the bright region is the top-left quadrant); about another centre, it
// would clone a column on the right, dark.
TEST_F(RotoPaintStrokeRenderTest, PastedCloneStrokeKeepsItsCenter)
{
    appPTR->getTopLevelInstance()->getProject()->setOrAddProjectFormat( Format(0, 0, 100, 100, "RotoParity", 1.) );
    NodePtr background = makeBackground({ { 1., 0., 50., 50., 100. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeClone, 16., line(20., 5., 80., 5.));
    ASSERT_TRUE( bool(stroke) );
    KnobDoublePtr rotate = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneRotate") );
    KnobDoublePtr center = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneCenter") );
    ASSERT_TRUE(rotate && center);
    rotate->setValue(-90.);
    center->setValues(5., 5., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    std::vector<double> original;
    {
        const ImagePtr image = renderAt(_rotoPaint, 1.);
        for (int x = 20; x <= 80; x += 4) {
            original.push_back( redAt(image, x, 5) );
        }
    }
    ASSERT_NEAR(kDark, original.front(), 1e-5) << "x = 20 clones (5, 20)";
    ASSERT_NEAR(kBright, original.back(), 1e-5) << "x = 80 clones (5, 80)";

    // the paste of the Roto panel (Gui/RotoPanel.cpp), as in PastedCloneStrokeKeepsItsTransform
    RotoStrokeItemPtr copy( new RotoStrokeItem( eRotoStrokeTypeClone, stroke->getContext(), "Clone2", RotoLayerPtr() ) );
    copy->createNodes();
    stroke->getParentLayer()->insertItem(copy, 0);
    copy->clone( stroke.get() );
    copy->setScriptName("Clone2");
    KnobDoublePtr copyCenter = std::dynamic_pointer_cast<KnobDouble>( copy->getEffectNode()->getKnobByName("center") );
    ASSERT_TRUE( bool(copyCenter) );
    EXPECT_EQ( 5., copyCenter->getValue(0) ) << "the Transform node of the copy";
    EXPECT_EQ( 5., copyCenter->getValue(1) ) << "the Transform node of the copy";
    // the original only on frame 100
    KnobChoicePtr lifeTime = std::dynamic_pointer_cast<KnobChoice>( stroke->getKnobByName("lifeTime") );
    ASSERT_TRUE( bool(lifeTime) );
    lifeTime->setValue(1); // Single
    stroke->getLifeTimeFrameKnob()->setValue(100);
    const ImagePtr image = renderAt(_rotoPaint, 1.);
    for (int x = 20; x <= 80; x += 4) {
        EXPECT_NEAR(original[(x - 20) / 4], redAt(image, x, 5), 1e-5) << "the pasted copy, x = " << x;
    }
}

// #2492: a Clone stroke whose Center is (0, 0) (the strokes of the projects of Natron 2.5 and earlier, and of 2.6
// before #2492, once loaded) keeps it when the project is loaded again, and renders as it did, also after a change of
// Time Offset Mode (which connects its Transform node again, which moved its centre to that of its source). In the
// Python format: a Python project didn't write a Center at its default, and the stroke that it makes now gets the
// format centre.
TEST_F(RotoPaintStrokeRenderTest, LoadedCloneStrokeKeepsItsCenter)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    _nodesInProjectFile = true;
    const struct
    {
        ProjectFileFormatEnum format;
        const char* fileName;
    } formats[] = {
        { eProjectFileFormatText, "clone.ntp" },
        { eProjectFileFormatPython, "clone.py" },
    };
    for (const auto& f : formats) {
        SCOPED_TRACE(f.fileName);
        project->resetProject();
        project->setOrAddProjectFormat( Format(0, 0, 100, 100, "RotoParity", 1.) );
        NodePtr background = makeBackground({ { 1., 0., 50., 100., 100. } });
        ASSERT_TRUE( bool(background) );
        RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeClone, 16., line(20., 50., 80., 50.));
        ASSERT_TRUE( bool(stroke) );
        KnobDoublePtr rotate = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneRotate") );
        KnobDoublePtr center = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneCenter") );
        ASSERT_TRUE(rotate && center);
        rotate->setValue(90.);
        center->setValues(0., 0., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        const std::string rotoPaintName = _rotoPaint->getScriptName();
        const std::string strokeName = stroke->getScriptName();
        std::vector<double> session;
        {
            const ImagePtr image = renderAt(_rotoPaint, 1.);
            for (int x = 20; x <= 80; x += 4) {
                session.push_back( redAt(image, x, 50) );
            }
        }
        ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8(f.fileName), 0, f.format ) );
        center.reset();
        rotate.reset();
        stroke.reset();
        background.reset();
        _rotoPaint.reset();
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(f.fileName) ) );
        NodePtr rotoPaint = project->getNodeByName(rotoPaintName);
        ASSERT_TRUE( rotoPaint && rotoPaint->getRotoContext() );
        RotoStrokeItemPtr loaded = std::dynamic_pointer_cast<RotoStrokeItem>( rotoPaint->getRotoContext()->getItemByName(strokeName) );
        ASSERT_TRUE( bool(loaded) );
        center = std::dynamic_pointer_cast<KnobDouble>( loaded->getKnobByName("cloneCenter") );
        ASSERT_TRUE( bool(center) );
        EXPECT_EQ( 0., center->getValue(0) );
        EXPECT_EQ( 0., center->getValue(1) );
        KnobDoublePtr transformCenter = std::dynamic_pointer_cast<KnobDouble>( loaded->getEffectNode()->getKnobByName("center") );
        KnobDoublePtr transformTranslate = std::dynamic_pointer_cast<KnobDouble>( loaded->getEffectNode()->getKnobByName("translate") );
        ASSERT_TRUE(transformCenter && transformTranslate);
        for (int mode : { -1, 1, 0 }) { // as loaded, then Absolute and back to Relative
            SCOPED_TRACE(mode);
            if (mode >= 0) {
                loaded->getTimeOffsetModeKnob()->setValue(mode);
            }
            // the Transform node keeps the stroke's Center: a moved centre (with its translate compensating for it)
            // renders the same, but the next edit of the rotation or the scale would not
            for (int i = 0; i < 2; ++i) {
                EXPECT_EQ( 0., transformCenter->getValue(i) ) << "the Transform node's center, dimension " << i;
                EXPECT_EQ( 0., transformTranslate->getValue(i) ) << "the Transform node's translate, dimension " << i;
            }
            const ImagePtr image = renderAt(rotoPaint, 1.);
            for (int x = 20; x <= 80; x += 4) {
                EXPECT_NEAR(session[(x - 20) / 4], redAt(image, x, 50), 1e-6) << "x = " << x;
            }
        }
    }
}

// #2492: a Clone stroke of a Python project written before #2492, which has no Center (it was at its default), pivots
// about the centre of the project format, as in Natron 2.5, where its Transform node kept its default centre (the
// project's): the script makes the stroke before it connects the RotoPaint node, whose format is then the project's,
// even with a 100x100 input in a 200x200 project.
TEST_F(RotoPaintStrokeRenderTest, CloneStrokeOfAnOlderPythonProjectGetsTheProjectCentre)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    _nodesInProjectFile = true;
    project->setOrAddProjectFormat( Format(0, 0, 200, 200, "RotoParity200", 1.) );
    NodePtr background = makeBackground({ { 1., 0., 50., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    ASSERT_TRUE( setBackgroundFormat(background, 100., 100.) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeClone, 16., line(20., 50., 80., 50.));
    ASSERT_TRUE( bool(stroke) );
    const std::string rotoPaintName = _rotoPaint->getScriptName();
    const std::string strokeName = stroke->getScriptName();
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("clone.py"), 0, eProjectFileFormatPython ) );
    stroke.reset();
    background.reset();
    _rotoPaint.reset();
    QByteArray script;
    {
        QFile saved( dir + QString::fromUtf8("clone.py") );
        ASSERT_TRUE( saved.open(QIODevice::ReadOnly) );
        script = saved.readAll();
    }
    // as written before #2492, without the Center at its default: the script reads a parameter that doesn't exist
    // (getParam() returns None) and sets nothing
    ASSERT_TRUE( script.contains("\"cloneCenter\"") ) << "the Center of the stroke is written";
    script.replace("\"cloneCenter\"", "\"cloneCenterNotWritten\"");
    ASSERT_TRUE( script.contains("connectInput") );
    {
        QFile old( dir + QString::fromUtf8("old.py") );
        ASSERT_TRUE( old.open(QIODevice::WriteOnly) );
        ASSERT_EQ( script.size(), old.write(script) );
    }
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("old.py") ) );
    NodePtr rotoPaint = project->getNodeByName(rotoPaintName);
    ASSERT_TRUE( rotoPaint && rotoPaint->getRotoContext() );
    RotoStrokeItemPtr loaded = std::dynamic_pointer_cast<RotoStrokeItem>( rotoPaint->getRotoContext()->getItemByName(strokeName) );
    ASSERT_TRUE( bool(loaded) );
    KnobDoublePtr center = std::dynamic_pointer_cast<KnobDouble>( loaded->getKnobByName("cloneCenter") );
    KnobDoublePtr transformCenter = std::dynamic_pointer_cast<KnobDouble>( loaded->getEffectNode()->getKnobByName("center") );
    ASSERT_TRUE(center && transformCenter);
    EXPECT_EQ( 100., center->getValue(0) );
    EXPECT_EQ( 100., center->getValue(1) );
    EXPECT_EQ( 100., transformCenter->getValue(0) );
    EXPECT_EQ( 100., transformCenter->getValue(1) );
}

// #2494: a stroke pasted in the session (the Roto panel's paste, RotoContext::makeItemCopy()) rendered
// as if its Activated were on and its Opacity 1 until the project was loaded again. A Brush stroke at y = 50 across
// the dark region, its opacity 0.5, and its pasted copy, the original deactivated: the copy paints half its colour
// over the background; with Activated off (a Custom lifetime), it paints nothing.
TEST_F(RotoPaintStrokeRenderTest, PastedStrokeKeepsItsActivatedAndOpacity)
{
    NodePtr background = makeBackground({ { 1., 50., 0., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSolid, 10., line(10., 50., 40., 50.));
    ASSERT_TRUE( bool(stroke) );
    stroke->getBuildupKnob()->setValue(false); // the dabs of opacity 0.5 don't build up to 1
    stroke->getOpacityKnob()->setValue(0.5);
    const double expected = kDark * 0.5 + 1. * 0.5; // the colour of the stroke is white
    ASSERT_NEAR(expected, redAt(renderAt(_rotoPaint, 1.), 25, 50), 1e-5) << "the original stroke";

    // the paste of the Roto panel (Gui/RotoPanel.cpp: the copy, then its redo())
    RotoStrokeItemPtr copy = std::dynamic_pointer_cast<RotoStrokeItem>( RotoContext::makeItemCopy( stroke, "Brush2", RotoLayerPtr() ) );
    ASSERT_TRUE( bool(copy) );
    stroke->getContext()->addItem(stroke->getParentLayer(), 0, copy, RotoItem::eSelectionReasonOther);
    // the original only on frame 100
    KnobChoicePtr lifeTime = std::dynamic_pointer_cast<KnobChoice>( stroke->getKnobByName("lifeTime") );
    ASSERT_TRUE( bool(lifeTime) );
    lifeTime->setValue(1); // Single
    stroke->getLifeTimeFrameKnob()->setValue(100);
    EXPECT_NEAR(expected, redAt(renderAt(_rotoPaint, 1.), 25, 50), 1e-5) << "the pasted copy";

    KnobChoicePtr copyLifeTime = std::dynamic_pointer_cast<KnobChoice>( copy->getKnobByName("lifeTime") );
    ASSERT_TRUE( bool(copyLifeTime) );
    copyLifeTime->setValue(4); // Custom
    copy->getActivatedKnob()->setValue(false);
    EXPECT_NEAR(kDark, redAt(renderAt(_rotoPaint, 1.), 25, 50), 1e-5) << "the pasted copy, deactivated";
}

// #2494: a shape pasted with the Roto panel. The copy, made with the original's name and renamed, took the Python
// attribute of the original (RotoItem::setScriptName() renamed the attribute of the copy's former name, which is the
// original's): roto.Layer1.Bezier1 raised AttributeError, and inserting the copy printed Python errors. The names of
// the copies: "Bezier1_copy", then "Bezier1_copy_1" and "Bezier1_copy_2" (the third copy got the second's name:
// RotoItem::setScriptName() checked that the name tried, "Bezier1_copy 1", was free, and set "Bezier1_copy_1", so a
// rename to "Bezier1_copy 1" now fails). The paste onto another shape (RotoItem::cloneKeepingPlace()) leaves the
// copied shape's attribute, and the target's.
TEST_F(RotoPaintStrokeRenderTest, PastedShapeLeavesThePythonAttributeOfTheOriginal)
{
    _rotoPaint = create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( _rotoPaint && _rotoPaint->getRotoContext() );
    const RotoContextPtr context = _rotoPaint->getRotoContext();
    const BezierPtr shape = context->makeBezier(10., 10., kRotoBezierBaseName, 1., false);
    ASSERT_TRUE( bool(shape) );
    const std::string original = shape->getFullyQualifiedName();
    ASSERT_TRUE( hasPythonAttribute(original) ) << original;

    std::vector<RotoItemPtr> copies;
    testing::internal::CaptureStdout(); // the Python errors (AppInstance::appendToScriptEditor())
    for (int i = 0; i < 3; ++i) {
        // the paste (Gui/RotoPanel.cpp: the copy, then its redo())
        copies.push_back( RotoContext::makeItemCopy( shape, context->getItemCopyName(shape), RotoLayerPtr() ) );
        if ( copies.back() ) {
            context->addItem(shape->getParentLayer(), 0, copies.back(), RotoItem::eSelectionReasonOther);
        }
    }
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_EQ( std::string::npos, output.find("Traceback") ) << output;
    EXPECT_TRUE( hasPythonAttribute(original) ) << "the original, " << original;
    const char* const names[] = { "_copy", "_copy_1", "_copy_2" };
    for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE( bool(copies[i]) );
        EXPECT_EQ( shape->getScriptName() + names[i], copies[i]->getScriptName() );
        EXPECT_TRUE( hasPythonAttribute( copies[i]->getFullyQualifiedName() ) ) << "the copy, " << copies[i]->getFullyQualifiedName();
    }
    const std::string shapeName = shape->getScriptName();
    EXPECT_FALSE( shape->setScriptName(shapeName + "_copy 1") ) << "the name of the second copy, with a space";
    EXPECT_EQ( shapeName, shape->getScriptName() );

    // the paste onto a shape (PasteItemUndoCommand::redo())
    const BezierPtr target = context->makeBezier(50., 50., kRotoBezierBaseName, 1., false);
    ASSERT_TRUE( bool(target) );
    const std::string targetName = target->getScriptName();
    testing::internal::CaptureStdout();
    target->cloneKeepingPlace( shape.get() );
    const std::string pasteOutput = testing::internal::GetCapturedStdout();
    EXPECT_EQ( std::string::npos, pasteOutput.find("Traceback") ) << pasteOutput;
    EXPECT_EQ( targetName, target->getScriptName() );
    EXPECT_TRUE( hasPythonAttribute(original) ) << "after a paste onto a shape, the original, " << original;
    EXPECT_TRUE( hasPythonAttribute( target->getFullyQualifiedName() ) ) << "the target, " << target->getFullyQualifiedName();
}

// #2494: a paste onto a shape of another layer (PasteItemUndoCommand::redo() and undo()) gave the target the copied
// shape's layer and label (RotoItem::clone()): its nodes connected as if it were in that layer (an assertion in
// findPreviousOfItemInLayer() in a Debug build), and the panel showed the copied shape's label. The target keeps its
// layer, name and label (RotoItem::cloneKeepingPlace()), and its Python attribute.
TEST_F(RotoPaintStrokeRenderTest, PasteOntoAShapeOfAnotherLayerKeepsItsLayerAndLabel)
{
    _rotoPaint = create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( _rotoPaint && _rotoPaint->getRotoContext() );
    const RotoContextPtr context = _rotoPaint->getRotoContext();
    const BezierPtr shape = context->makeBezier(10., 10., kRotoBezierBaseName, 1., false);
    ASSERT_TRUE( bool(shape) );
    shape->setLabel("Copied");
    const RotoLayerPtr layer = context->addLayer(); // selected: the next shape goes in it
    ASSERT_TRUE(layer && shape->getParentLayer() && layer != shape->getParentLayer());
    const BezierPtr target = context->makeBezier(50., 50., kRotoBezierBaseName, 1., false);
    ASSERT_TRUE( bool(target) );
    ASSERT_EQ( layer, target->getParentLayer() );
    target->setLabel("Target");
    const std::string targetName = target->getScriptName();
    // the former state of the target, which undo() gives back
    const BezierPtr former( new Bezier( context, targetName, RotoLayerPtr(), false ) );
    former->createNodes();
    former->clone( target.get() );

    testing::internal::CaptureStdout();
    for (const BezierPtr& from : { shape, former }) { // redo(), then undo()
        target->cloneKeepingPlace( from.get() );
        target->refreshNodesConnections(); // as the next change of the target does
    }
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_EQ( std::string::npos, output.find("Traceback") ) << output;
    EXPECT_EQ( layer, target->getParentLayer() );
    EXPECT_EQ( targetName, target->getScriptName() );
    EXPECT_EQ( std::string("Target"), target->getLabel() );
    EXPECT_TRUE( hasPythonAttribute( target->getFullyQualifiedName() ) ) << target->getFullyQualifiedName();
    EXPECT_TRUE( hasPythonAttribute( shape->getFullyQualifiedName() ) ) << shape->getFullyQualifiedName();
}

// #2494: one paste of a layer and of a shape in it (PasteItemUndoCommand: the names are given to all the copies before
// redo() inserts them) named both copies of the shape "Bezier1_copy": the names given together are taken too
// (RotoContext::getItemCopyName()).
TEST_F(RotoPaintStrokeRenderTest, CopiesPastedTogetherGetNamesOfTheirOwn)
{
    _rotoPaint = create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( _rotoPaint && _rotoPaint->getRotoContext() );
    const RotoContextPtr context = _rotoPaint->getRotoContext();
    const BezierPtr shape = context->makeBezier(10., 10., kRotoBezierBaseName, 1., false);
    ASSERT_TRUE( bool(shape) );
    const RotoLayerPtr layer = shape->getParentLayer();
    ASSERT_TRUE( bool(layer) );

    testing::internal::CaptureStdout();
    std::set<std::string> given;
    const RotoLayerPtr layerCopy = std::dynamic_pointer_cast<RotoLayer>( RotoContext::makeItemCopy( layer, layer->getScriptName(), RotoLayerPtr() ) );
    const RotoItemPtr shapeCopy = RotoContext::makeItemCopy( shape, context->getItemCopyName(shape, &given), RotoLayerPtr() );
    if (layerCopy && shapeCopy) {
        context->setItemCopyNames(layerCopy, &given);
        context->addItem(layer, 0, layerCopy, RotoItem::eSelectionReasonOther);
        context->addItem(layer, 0, shapeCopy, RotoItem::eSelectionReasonOther);
    }
    const std::string output = testing::internal::GetCapturedStdout();
    ASSERT_TRUE(layerCopy && shapeCopy);
    const std::list<RotoItemPtr> items = layerCopy->getItems_mt_safe();
    ASSERT_EQ( 1u, items.size() );
    const RotoItemPtr shapeCopyInLayer = items.front();
    EXPECT_NE( shapeCopy->getScriptName(), shapeCopyInLayer->getScriptName() );
    EXPECT_EQ( std::string::npos, output.find("Traceback") ) << output;
    for (const RotoItemPtr& item : { shapeCopy, shapeCopyInLayer }) {
        EXPECT_TRUE( hasPythonAttribute( item->getFullyQualifiedName() ) ) << item->getFullyQualifiedName();
    }
}

// #2493: a layer copied in the session (the Roto panel's paste or duplicate of a layer: RotoContext::makeItemCopy(),
// a new layer that clones the copied one) gave its strokes the default parameters and its shapes the over operator:
// their nodes were made, but they didn't get the values of the items they copy; a layer in it threw
// (std::bad_weak_ptr). A layer with a Brush stroke at y = 50 across the dark region (opacity 0.5, size 10), and a
// layer in it with a grey square on the bright region, multiplied, and its copy, the originals deactivated: the copies
// have the values of the originals and render as they did. The copies have the names of copies ("<name>_copy", as the
// panel names them), the originals and the copies their Python attributes, and no Python error is printed.
TEST_F(RotoPaintStrokeRenderTest, CopiedLayerKeepsTheValuesOfItsItems)
{
    NodePtr background = makeBackground({ { 1., 50., 0., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSolid, 10., line(10., 50., 40., 50.));
    ASSERT_TRUE( bool(stroke) );
    stroke->getBuildupKnob()->setValue(false); // the dabs of opacity 0.5 don't build up to 1
    stroke->getOpacityKnob()->setValue(0.5);
    const RotoContextPtr context = stroke->getContext();
    const RotoLayerPtr layer = stroke->getParentLayer();
    ASSERT_TRUE( bool(layer) );
    // the layer in it, with the square
    const RotoLayerPtr nested( new RotoLayer( context, "Nested", RotoLayerPtr() ) );
    context->addItem(layer, 0, nested, RotoItem::eSelectionReasonOther);
    const BezierPtr square = context->makeBezier(60., 20., kRotoBezierBaseName, 1., false);
    ASSERT_TRUE( bool(square) );
    for (const auto& p : { std::make_pair(90., 20.), std::make_pair(90., 40.), std::make_pair(60., 40.) }) {
        square->addControlPoint(p.first, p.second, 1.);
    }
    square->setCurveFinished(true);
    nested->insertItem(square, 0);
    square->getColorKnob()->setValue(0.5, ViewSpec::all(), 0);
    square->getColorKnob()->setValue(0.5, ViewSpec::all(), 1);
    square->getColorKnob()->setValue(0.5, ViewSpec::all(), 2);
    square->getOperatorKnob()->setValue( (int)eMergeMultiply, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
    const double expected = kDark * 0.5 + 1. * 0.5; // the colour of the stroke is white
    const double multiplied = kBright * 0.5;
    {
        const ImagePtr image = renderAt(_rotoPaint, 1.);
        ASSERT_NEAR(expected, redAt(image, 25, 50), 1e-5) << "the original stroke";
        ASSERT_NEAR(kDark, redAt(image, 25, 57), 1e-5) << "outside the original stroke";
        ASSERT_NEAR(multiplied, redAt(image, 75, 30), 1e-5) << "the original square";
    }

    // the paste of a layer in the Roto panel (Gui/RotoPanel.cpp: the copy, renamed with its items, then its redo())
    testing::internal::CaptureStdout(); // the Python errors (AppInstance::appendToScriptEditor())
    const RotoLayerPtr copy = std::dynamic_pointer_cast<RotoLayer>( RotoContext::makeItemCopy( layer, layer->getScriptName(), RotoLayerPtr() ) );
    if (copy) {
        context->setItemCopyNames(copy);
        context->addItem(layer, 0, copy, RotoItem::eSelectionReasonOther);
    }
    std::string output = testing::internal::GetCapturedStdout();
    ASSERT_TRUE( bool(copy) );
    EXPECT_EQ( layer->getScriptName() + "_copy", copy->getScriptName() );
    const std::list<RotoItemPtr> items = copy->getItems_mt_safe();
    ASSERT_EQ( 2u, items.size() );
    RotoLayerPtr copiedNested;
    RotoStrokeItemPtr copiedStroke;
    for (const RotoItemPtr& item : items) {
        copiedNested = copiedNested ? copiedNested : std::dynamic_pointer_cast<RotoLayer>(item);
        copiedStroke = copiedStroke ? copiedStroke : std::dynamic_pointer_cast<RotoStrokeItem>(item);
    }
    ASSERT_TRUE(copiedStroke && copiedNested);
    EXPECT_NE(nested, copiedNested);
    EXPECT_EQ(copy, copiedNested->getParentLayer());
    EXPECT_EQ( 0.5, copiedStroke->getOpacityKnob()->getValue() );
    EXPECT_EQ( 10., copiedStroke->getBrushSizeKnob()->getValue() );
    EXPECT_EQ( 1., copiedStroke->getBrushHardnessKnob()->getValue() );
    EXPECT_FALSE( copiedStroke->getBuildupKnob()->getValue() );
    const std::list<RotoItemPtr> nestedItems = copiedNested->getItems_mt_safe();
    ASSERT_EQ( 1u, nestedItems.size() );
    const BezierPtr copiedSquare = std::dynamic_pointer_cast<Bezier>( nestedItems.front() );
    ASSERT_TRUE( bool(copiedSquare) );
    EXPECT_NE(square, copiedSquare);
    EXPECT_EQ( (int)eMergeMultiply, copiedSquare->getCompositingOperator() );
    EXPECT_EQ( nested->getScriptName() + "_copy", copiedNested->getScriptName() );
    EXPECT_EQ( square->getScriptName() + "_copy", copiedSquare->getScriptName() );
    // the undo and the redo of the paste: the layers of the copy are the context's again
    testing::internal::CaptureStdout();
    context->removeItem(copy, RotoItem::eSelectionReasonOther);
    context->addItem(layer, 0, copy, RotoItem::eSelectionReasonOther);
    output += testing::internal::GetCapturedStdout();
    const std::list<RotoLayerPtr>& layers = context->getLayers();
    EXPECT_NE( layers.end(), std::find(layers.begin(), layers.end(), copiedNested) ) << "the layer in the copy, after the redo";
    // the Python attributes of the originals and of the copies (RotoItem::setScriptName() renamed the original's for
    // each copy renamed), and no Python error
    EXPECT_EQ( std::string::npos, output.find("Traceback") ) << output;
    const std::vector<RotoItemPtr> declared = { layer, nested, square, copy, copiedNested, copiedSquare };
    for (const RotoItemPtr& item : declared) {
        EXPECT_TRUE( hasPythonAttribute( item->getFullyQualifiedName() ) ) << item->getFullyQualifiedName();
    }
    // the originals only on frame 100
    for (const RotoDrawableItemPtr& item : { RotoDrawableItemPtr(stroke), RotoDrawableItemPtr(square) }) {
        KnobChoicePtr lifeTime = std::dynamic_pointer_cast<KnobChoice>( item->getKnobByName("lifeTime") );
        ASSERT_TRUE( bool(lifeTime) );
        lifeTime->setValue(1); // Single
        item->getLifeTimeFrameKnob()->setValue(100);
    }
    const ImagePtr image = renderAt(_rotoPaint, 1.);
    EXPECT_NEAR(expected, redAt(image, 25, 50), 1e-5) << "the copied stroke";
    EXPECT_NEAR(kDark, redAt(image, 25, 57), 1e-5) << "outside the copied stroke";
    EXPECT_NEAR(multiplied, redAt(image, 75, 30), 1e-5) << "the copied square, multiplied";
}

// #2438: an animated Clone time offset in the Relative mode: each frame clones the frame at its own offset. The stroke's
// TimeOffset node had one offset, the value at the current frame when the offset last changed. The scene of
// CloneTimeOffset, the offset keyed +1 at frame 1 and -1 at frame 2: frame 1 shows frame 2 under the stroke (bright),
// frame 2 shows frame 1 (dark).
TEST_F(RotoPaintStrokeRenderTest, AnimatedRelativeCloneTimeOffset)
{
    NodePtr background = makeBackground({ { 0., 50., 40., 80., 70. }, { 1., 10., 40., 40., 70. }, { 2., 50., 40., 80., 70. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeClone, 16., line(50., 20., 50., 80.));
    ASSERT_TRUE( bool(stroke) );
    KnobIntPtr timeOffset = stroke->getTimeOffsetKnob();
    ASSERT_TRUE( bool(timeOffset) );
    ASSERT_EQ( 0, stroke->getTimeOffsetModeKnob()->getValue() ); // Relative
    timeOffset->setValueAtTime(1., 1, ViewSpec::all(), 0);
    timeOffset->setValueAtTime(2., -1, ViewSpec::all(), 0);
    EXPECT_NEAR(kBright, redAt(renderAt(_rotoPaint, 1.), 54, 55), 1e-6) << "frame 1 clones frame 2";
    EXPECT_NEAR(kDark, redAt(renderAt(_rotoPaint, 2.), 54, 55), 1e-6) << "frame 2 clones frame 1";
    EXPECT_NEAR(kBright, redAt(renderAt(_rotoPaint, 2.), 65, 55), 1e-6) << "outside the stroke, 16 px wide";
}

// #2438: the frames that an animated Relative offset clones between and past its keyframes, and after a keyframe is
// deleted (the FrameHold node follows the edits of the keyframes). The background is bright under the stroke on the
// even frames, dark on the odd ones (frames 1 to 5).
TEST_F(RotoPaintStrokeRenderTest, AnimatedRelativeCloneTimeOffsetBetweenAndPastItsKeys)
{
    NodePtr background = makeBackground({ { 1., 10., 40., 40., 70. }, { 2., 50., 40., 80., 70. }, { 3., 10., 40., 40., 70. },
        { 4., 50., 40., 80., 70. }, { 5., 10., 40., 40., 70. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeClone, 16., line(50., 20., 50., 80.));
    ASSERT_TRUE( bool(stroke) );
    KnobIntPtr timeOffset = stroke->getTimeOffsetKnob();
    ASSERT_TRUE( bool(timeOffset) );
    ASSERT_EQ( 0, stroke->getTimeOffsetModeKnob()->getValue() ); // Relative
    timeOffset->setValueAtTime(1., 1, ViewSpec::all(), 0);
    timeOffset->setValueAtTime(2., -1, ViewSpec::all(), 0);
    EXPECT_NEAR(kBright, redAt(renderAt(_rotoPaint, 3.), 54, 55), 1e-6) << "frame 3, past the last keyframe, clones frame 2";
    EXPECT_NEAR(kDark, redAt(renderAt(_rotoPaint, 4.), 54, 55), 1e-6) << "frame 4 clones frame 3";

    // a Constant keyframe at frame 1, then one at frame 4: frames 2 and 3 have the offset of frame 1
    static_cast<KnobI&>(*timeOffset).deleteValueAtTime(eCurveChangeReasonInternal, 2., ViewSpec::all(), 0, true);
    timeOffset->setValueAtTime(4., 0, ViewSpec::all(), 0);
    KeyFrame key;
    ASSERT_TRUE( timeOffset->setInterpolationAtTime(eCurveChangeReasonInternal, ViewSpec::all(), 0, 1., eKeyframeTypeConstant, &key) );
    EXPECT_NEAR(kDark, redAt(renderAt(_rotoPaint, 2.), 54, 55), 1e-6) << "frame 2 clones frame 3";
    EXPECT_NEAR(kBright, redAt(renderAt(_rotoPaint, 3.), 54, 55), 1e-6) << "frame 3 clones frame 4";
    EXPECT_NEAR(kBright, redAt(renderAt(_rotoPaint, 4.), 54, 55), 1e-6) << "frame 4, offset 0";

    // the keyframe of frame 4 deleted: the offset is that of frame 1 everywhere
    static_cast<KnobI&>(*timeOffset).deleteValueAtTime(eCurveChangeReasonInternal, 4., ViewSpec::all(), 0, true);
    EXPECT_NEAR(kDark, redAt(renderAt(_rotoPaint, 4.), 54, 55), 1e-6) << "frame 4 clones frame 5";
}

// #2469, #2612: a soft Smear brush (hardness 0, size 20) across the edge at x = 50, from x = 30 to x = 70, as the
// reference host renders that scene (row y = 50, and column x = 52 across the stroke), at the spacing of its render
// (0.1) and at the default spacing of a Smear stroke (0.05, the reference host's default). The Smear had the Natron 2.5
// dab, wider at hardness 0, which dragged the dark side further (0.34 at x = 52, the reference host 0.21 at the spacing
// 0.1); it has the dab of the other strokes (#2469). The image under each dot moves by half the step from the previous
// dot, as in the reference host: a stroke of the same spacing renders as its render, within rounding. At 0.05, the dots
// are 1 px apart, the image moves by half a pixel at each, and the bilinear move blurs the edge more than at 0.1, where
// it moves by whole pixels: 0.32 at x = 52 (#2612 compared Natron's default spacing with a render at 0.1).
TEST_F(RotoPaintStrokeRenderTest, SoftSmearMatchesReferenceHost)
{
    NodePtr background = makeBackground({ { 1., 50., 0., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSmear, 20., line(30., 50., 70., 50.));
    ASSERT_TRUE( bool(stroke) );
    stroke->getBrushHardnessKnob()->setValue(0.);
    EXPECT_EQ( 0.05, stroke->getBrushSpacingKnob()->getValue() ) << "the spacing of a new Smear stroke";
    // the reference host's renders, x = 48 to 62 and, at x = 52, y = 44 to 56: spacing 0.1, then 0.05
    const struct
    {
        double spacing;
        double row[8];
        double column[7];
    } renders[] = {
        { 0.1, { 0.100, 0.104, 0.210, 0.561, 0.841, 0.897, 0.900, 0.900 }, { 0.899, 0.828, 0.371, 0.210, 0.637, 0.890, 0.900 } },
        { 0.05, { 0.100, 0.127, 0.318, 0.576, 0.757, 0.846, 0.882, 0.895 }, { 0.899, 0.818, 0.433, 0.318, 0.641, 0.887, 0.900 } },
    };
    for (const auto& r : renders) {
        stroke->getBrushSpacingKnob()->setValue(r.spacing);
        const ImagePtr image = renderAt(_rotoPaint, 1.);
        ASSERT_TRUE( bool(image) );
        for (int i = 0; i < 8; ++i) {
            EXPECT_NEAR(r.row[i], redAt(image, 48 + 2 * i, 50), 0.01) << "spacing " << r.spacing << ", x = " << 48 + 2 * i;
        }
        for (int i = 0; i < 7; ++i) {
            EXPECT_NEAR(r.column[i], redAt(image, 52, 44 + 2 * i), 0.01) << "spacing " << r.spacing << ", y = " << 44 + 2 * i;
        }
    }
}

// #2469: the Smear strokes of a Natron 2.5 project (natron25Brush on) keep the Natron 2.5 dot, as the other strokes keep
// its dab: the scene of SoftSmearMatchesReferenceHost renders as in Natron 2.5.
TEST_F(RotoPaintStrokeRenderTest, SmearOfNatron25ProjectKeepsItsDot)
{
    NodePtr background = makeBackground({ { 1., 50., 0., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSmear, 20., line(30., 50., 70., 50.));
    ASSERT_TRUE( bool(stroke) );
    stroke->getBrushHardnessKnob()->setValue(0.);
    stroke->getNatron25BrushKnob()->setValue(true);
    const ImagePtr image = renderAt(_rotoPaint, 1.);
    ASSERT_TRUE( bool(image) );
    EXPECT_NEAR(0.344, redAt(image, 52, 50), 0.01);
    EXPECT_NEAR(0.802, redAt(image, 52, 46), 0.01);
    EXPECT_NEAR(0.681, redAt(image, 52, 52), 0.01);
}

// #2513 (#2419 for Smear): a hard Smear stroke of size 24 from x = 20 to x = 80 into the bright region at x >= 85: its
// length, 60 px, is a multiple of the spacing (24 x 0.1 = 2.4 px). Its last dot was dropped, as the other strokes' last
// dab was: the dark side reached x = 87 only in part (0.65 there, 0.88 at x = 88). Its dots are those of the other
// strokes (the dab walker), the last one on the end of the stroke: x = 87 is dark, and the dark side reaches x = 88,
// with the Natron 2.5 dot too.
TEST_F(RotoPaintStrokeRenderTest, SmearLastDotOnTheEndOfTheStroke)
{
    NodePtr background = makeBackground({ { 1., 85., 0., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSmear, 24., line(20., 50., 80., 50.));
    ASSERT_TRUE( bool(stroke) );
    stroke->getBrushSpacingKnob()->setValue(0.1);
    ImagePtr image = renderAt(_rotoPaint, 1.);
    ASSERT_TRUE( bool(image) );
    EXPECT_NEAR(kDark, redAt(image, 87, 50), 1e-6); // 0.650 without the last dot
    EXPECT_NEAR(0.540, redAt(image, 88, 50), 0.01); // 0.878 without the last dot
    EXPECT_NEAR(kBright, redAt(image, 91, 50), 1e-6);

    stroke->getNatron25BrushKnob()->setValue(true);
    image = renderAt(_rotoPaint, 1.);
    EXPECT_NEAR(kDark, redAt(image, 87, 50), 1e-6) << "the Natron 2.5 dot"; // 0.612 without the last dot
    EXPECT_NEAR(0.510, redAt(image, 88, 50), 0.01) << "the Natron 2.5 dot"; // 0.868 without the last dot
}

// #2513 (#2422 for Smear): the visible portion 0.25 to 0.75 of a hard Smear stroke of size 12 from x = 20 to x = 80,
// into the bright region at x >= 60, its dots 1.2 px apart. The portion was counted in the points evaluated along the
// stroke; it is a fraction of the length, as for the other strokes (VisiblePortionAlongTheLength): the dots go from
// x = 34.4 to x = 64.4, and drag the dark side into the bright one up to about x = 68.
TEST_F(RotoPaintStrokeRenderTest, SmearVisiblePortionAlongTheLength)
{
    NodePtr background = makeBackground({ { 1., 60., 0., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr stroke = makeStroke(background, eRotoStrokeTypeSmear, 12., line(20., 50., 80., 50.));
    ASSERT_TRUE( bool(stroke) );
    stroke->getBrushSpacingKnob()->setValue(0.1);
    KnobDoublePtr visiblePortion = stroke->getBrushVisiblePortionKnob();
    visiblePortion->setValue(0.25, ViewSpec::all(), 0);
    visiblePortion->setValue(0.75, ViewSpec::all(), 1);
    ImagePtr image = renderAt(_rotoPaint, 1.);
    ASSERT_TRUE( bool(image) );
    EXPECT_NEAR(kDark, redAt(image, 59, 50), 1e-6);
    EXPECT_NEAR(0.225, redAt(image, 63, 50), 0.01); // 0.270 along the evaluated points
    EXPECT_NEAR(0.401, redAt(image, 64, 50), 0.01); // 0.472 along the evaluated points
    EXPECT_NEAR(0.799, redAt(image, 66, 50), 0.01); // 0.838 along the evaluated points
    EXPECT_NEAR(kBright, redAt(image, 70, 50), 1e-6);
}

// The "Roto" input of the internal Roto node of a shape takes the shape's rasterised mask from Natron, not from a
// connection: it is optional (OfxEffectInstance::createOfxImageEffectInstance() read the flag before setting it, and
// Node::hasMandatoryInputDisconnected() said that the node missed a mandatory input). Its metadata are those of the
// output (the Source of the node isn't connected: RGBA, float), and the shape renders over an alpha-only background as
// over any other.
TEST_F(RotoPaintStrokeRenderTest, ShapeMaskInputIsOptional)
{
    ASSERT_TRUE( NatronTestPlugin::requireTestPlugins({ "net.natron.test.AlphaGenerator" }) );
    const NodePtr background = create("net.natron.test.AlphaGenerator"); // transparent black, alpha-only
    _rotoPaint = create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( background && _rotoPaint && _rotoPaint->connectInput(background, 0) && _rotoPaint->getRotoContext() );
    const RotoContextPtr context = _rotoPaint->getRotoContext();
    BezierPtr square = context->makeBezier(20., 20., kRotoBezierBaseName, 1., false);
    ASSERT_TRUE( bool(square) );
    for (const auto& p : { std::make_pair(80., 20.), std::make_pair(80., 80.), std::make_pair(20., 80.) }) {
        square->addControlPoint(p.first, p.second, 1.);
    }
    square->setCurveFinished(true);
    for (int i = 0; i < 3; ++i) {
        square->getColorKnob()->setValue(0.25, ViewSpec::all(), i);
    }
    const NodePtr effect = square->getEffectNode();
    ASSERT_TRUE( bool(effect) );
    const EffectInstancePtr instance = effect->getEffectInstance();
    const int brush = instance->getRotoBrushInputIndex();
    ASSERT_GE(brush, 0);
    EXPECT_TRUE( instance->isInputOptional(brush) );
    EXPECT_FALSE( effect->hasMandatoryInputDisconnected() );

    const ImagePtr image = renderAt(_rotoPaint, 1.);
    ASSERT_TRUE( bool(image) );
    EXPECT_EQ( 4, instance->getMetadataNComps(brush) );
    EXPECT_EQ( instance->getMetadataNComps(-1), instance->getMetadataNComps(brush) ) << "the mask, as the output";
    EXPECT_EQ( instance->getBitDepth(-1), instance->getBitDepth(brush) ) << "the mask, as the output";
    ASSERT_EQ( 4u, image->getComponentsCount() );
    EXPECT_NEAR( 0.25, redAt(image, 50, 50), 1e-5 ) << "inside the shape";
    EXPECT_NEAR( 1., alphaAt(image, 50, 50), 1e-5 ) << "inside the shape";
    EXPECT_NEAR( 0., alphaAt(image, 5, 5), 1e-5 ) << "outside the shape";
}

// #2400: in the Global motion-blur mode, the paint strokes are not blurred, as in the reference host (measured
// black-box: a Clone stroke with a time offset of -1 shows the background at the frame before, sharp; a Solid stroke
// that exists at the frame only is drawn whole). The Clone stroke at x = 50 shows frame 1 at frame 2 (dark at x =
// 50..58), over a background whose Rectangle moves 40 px a frame, under a Global shutter of one frame: its source was
// read at the sample times, and the Solid stroke, whose lifetime was judged at them, vanished. The Global render is the
// Per-Shape one.
TEST_F(RotoPaintStrokeRenderTest, GlobalMotionBlurKeepsPaintStrokesAtTheFrame)
{
    NodePtr background = makeBackground( { { 0., -30., 40., 0., 70. }, { 1., 10., 40., 40., 70. },
        { 2., 50., 40., 80., 70. }, { 3., 90., 40., 120., 70. } } );
    ASSERT_TRUE( bool(background) );
    RotoStrokeItemPtr clone = makeStroke(background, eRotoStrokeTypeClone, 16., line(50., 20., 50., 80.));
    ASSERT_TRUE( bool(clone) );
    clone->getBrushSourceTypeKnob()->setValue(1); // Background
    clone->getTimeOffsetKnob()->setValue(-1);
    // a Solid stroke along the bottom, which exists at frame 2 only
    RotoStrokeItemPtr solid = clone->getContext()->makeStroke(eRotoStrokeTypeSolid, "Stroke", false);
    ASSERT_TRUE( bool(solid) );
    {
        std::vector<RotoPoint> points;
        for (const Point& p : line(10., 5., 90., 5.)) {
            points.push_back( RotoPoint(p, 1., 0.01 * points.size()) );
        }
        solid->addStroke(points);
        solid->setStrokeFinished();
    }
    solid->getBrushSizeKnob()->setValue(6.);
    solid->getBrushHardnessKnob()->setValue(1.);
    const int single = 1; // the Single option of the Life Time parameter (RotoPaintItemLifeTimeTypeEnum)
    ASSERT_EQ( std::string("Single"), solid->getLifeTimeKnob()->getEntry(single).id );
    solid->getLifeTimeKnob()->setValue(single);
    solid->getLifeTimeFrameKnob()->setValue(2);

    const ImagePtr perShape = renderAt(_rotoPaint, 2.);
    ASSERT_TRUE( bool(perShape) );
    EXPECT_NEAR(kDark, redAt(perShape, 54, 55), 1e-6) << "frame 1 under the Clone stroke";
    EXPECT_NEAR(kBright, redAt(perShape, 65, 55), 1e-6) << "frame 2 beside it";
    EXPECT_NEAR(1., redAt(perShape, 50, 5), 1e-6) << "the Solid stroke";

    KnobChoicePtr mode = std::dynamic_pointer_cast<KnobChoice>( _rotoPaint->getKnobByName("motionBlurMode") );
    KnobDoublePtr samples = std::dynamic_pointer_cast<KnobDouble>( _rotoPaint->getKnobByName("globalMotionBlur") );
    KnobDoublePtr shutter = std::dynamic_pointer_cast<KnobDouble>( _rotoPaint->getKnobByName("globalMotionBlurShutter") );
    KnobChoicePtr offset = std::dynamic_pointer_cast<KnobChoice>( _rotoPaint->getKnobByName("globalMotionBlurShutterOffset") );
    ASSERT_TRUE(mode && samples && shutter && offset);
    mode->setValue( static_cast<int>(eRotoMotionBlurModeGlobal) );
    samples->setValue(0.25);
    shutter->setValue(1.);
    offset->setValue( static_cast<int>(eRotoMotionBlurShutterOffsetCentered) );
    const ImagePtr global = renderAt(_rotoPaint, 2.);
    ASSERT_TRUE( bool(global) );
    for (int y = 0; y < 100; y += 5) {
        for (int x = 0; x < 100; ++x) {
            EXPECT_NEAR(redAt(perShape, x, y), redAt(global, x, y), 1e-6) << "x=" << x << ", y=" << y;
        }
    }
}

// #2400: in the Global motion-blur mode, a stroke whose source is the shapes below it sees them blurred, as in the
// reference host (measured black-box: a Clone stroke from the foreground copies the blurred edge of a moving square, a
// Blur stroke over it blurs its blurred edge). A Clone stroke at x = 75 copies x = 55, on the right edge of a square
// that moves 20 px a frame (its edge at x = 60 at frame 1, blurred from 50 to 70 by a shutter of one frame): the copy
// is the blurred edge, not the square at the frame (read through the stroke's hold, as a source from an input is).
TEST_F(RotoPaintStrokeRenderTest, GlobalMotionBlurStrokesSeeTheShapesBelowBlurred)
{
    NodePtr background = makeBackground({ { 1., 90., 0., 100., 100. } });
    ASSERT_TRUE( bool(background) );
    _rotoPaint = create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( _rotoPaint && _rotoPaint->connectInput(background, 0) && _rotoPaint->getRotoContext() );
    const RotoContextPtr context = _rotoPaint->getRotoContext();
    BezierPtr square = context->makeBezier(20., 20., kRotoBezierBaseName, 1., false);
    ASSERT_TRUE( bool(square) );
    for (const auto& p : { std::make_pair(60., 20.), std::make_pair(60., 80.), std::make_pair(20., 80.) }) {
        square->addControlPoint(p.first, p.second, 1.);
    }
    square->setCurveFinished(true);
    KnobDoublePtr squareTranslate = std::dynamic_pointer_cast<KnobDouble>( square->getKnobByName("translate") );
    ASSERT_TRUE( bool(squareTranslate) );
    for (int t = -1; t <= 3; ++t) {
        squareTranslate->setValueAtTime(t, 20. * (t - 1), ViewSpec::all(), 0);
    }
    RotoStrokeItemPtr stroke = context->makeStroke(eRotoStrokeTypeClone, "Clone", false);
    ASSERT_TRUE( bool(stroke) );
    ASSERT_EQ( 0, stroke->getBrushSourceTypeKnob()->getValue() ) << "the foreground";
    std::vector<RotoPoint> strokePoints;
    for (const Point& p : line(75., 30., 75., 70.)) {
        strokePoints.push_back( RotoPoint(p, 1., 0.01 * strokePoints.size()) );
    }
    stroke->addStroke(strokePoints);
    stroke->setStrokeFinished();
    KnobChoicePtr lifeTime = std::dynamic_pointer_cast<KnobChoice>( stroke->getKnobByName("lifeTime") );
    KnobDoublePtr translate = std::dynamic_pointer_cast<KnobDouble>( stroke->getKnobByName("cloneTranslate") );
    ASSERT_TRUE(lifeTime && translate);
    lifeTime->setValue(0); // All
    stroke->getBrushSizeKnob()->setValue(10.);
    stroke->getBrushHardnessKnob()->setValue(1.);
    translate->setValues(20., 0., ViewSpec::all(), eValueChangedReasonNatronInternalEdited); // copies x = 55 to x = 75

    KnobChoicePtr mode = std::dynamic_pointer_cast<KnobChoice>( _rotoPaint->getKnobByName("motionBlurMode") );
    KnobDoublePtr samples = std::dynamic_pointer_cast<KnobDouble>( _rotoPaint->getKnobByName("globalMotionBlur") );
    KnobDoublePtr shutter = std::dynamic_pointer_cast<KnobDouble>( _rotoPaint->getKnobByName("globalMotionBlurShutter") );
    KnobChoicePtr offset = std::dynamic_pointer_cast<KnobChoice>( _rotoPaint->getKnobByName("globalMotionBlurShutterOffset") );
    ASSERT_TRUE(mode && samples && shutter && offset);
    mode->setValue( static_cast<int>(eRotoMotionBlurModeGlobal) );
    samples->setValue(0.25);
    shutter->setValue(1.);
    offset->setValue( static_cast<int>(eRotoMotionBlurShutterOffsetCentered) );
    const ImagePtr image = renderAt(_rotoPaint, 1.);
    ASSERT_TRUE( bool(image) );
    const double edge = redAt(image, 55, 50);
    EXPECT_GT(edge, kDark + 0.1) << "the blurred edge of the square";
    EXPECT_LT(edge, 0.9) << "the blurred edge of the square";
    EXPECT_NEAR(edge, redAt(image, 75, 50), 1e-5) << "its copy, blurred";
}
