/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2026 The Natron developers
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

// The Prefilter Downscaling parameter of the Transform nodes inside the Tracker and the Clone and Reveal strokes of
// RotoPaint, and of the CornerPin node inside the Tracker (#2211). Natron recreates these nodes at the latest plug-in
// version, whose default may change (on since openfx-misc#440), and their parameters are not saved: the Tracker and
// the strokes have their own Prefilter Downscaling, which controls them.
// - a Tracker has the default of the plug-ins, and a stroke has it on, also when they were saved before the parameter
//   existed (Natron 2.5), as the Transform nodes of such a project do;
// - a saved value is kept, and controls the internal nodes.
// The tests need openfx-misc with Prefilter Downscaling (Transform 1.1, CornerPin 2.1): they are skipped without it.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <functional>
#include <initializer_list>
#include <list>
#include <memory>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>

#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Project.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoLayer.h"
#include "Engine/RotoStrokeItem.h"
#include "Engine/RotoStrokeItemSerialization.h"
#include "Engine/TrackerContext.h"

#include "TestUtils.h"

// The Prefilter Downscaling parameter of the Transform and CornerPin plug-ins, duplicated on the Tracker
// (kParamFilterPrefilter in openfx-supportext's ofxsFilter.h), and of the RotoPaint strokes (Engine/RotoContextPrivate.h)
#define kParamPrefilter "prefilter"
#define kRotoBrushPrefilterParam "clonePrefilter"
#define kTrackerParamTransformType "transformType" // Engine/TrackerContextPrivate.h
const int kTransformTypeTransform = 0; // eTrackerTransformNodeTransform
const int kTransformTypeCornerPin = 1; // eTrackerTransformNodeCornerPin

NATRON_NAMESPACE_USING

namespace {
KnobBoolPtr
prefilterKnob(const NodePtr& node,
              const char* name = kParamPrefilter)
{
    return node ? std::dynamic_pointer_cast<KnobBool>( node->getKnobByName(name) ) : KnobBoolPtr();
}

// The Prefilter Downscaling of the internal Transform or CornerPin node of tracker (transformType)
KnobBoolPtr
internalPrefilter(const NodePtr& tracker,
                  int transformType)
{
    KnobChoicePtr type = std::dynamic_pointer_cast<KnobChoice>( tracker->getKnobByName(kTrackerParamTransformType) );

    if (!type) {
        return KnobBoolPtr();
    }
    type->setValue(transformType);

    return prefilterKnob( tracker->getTrackerContext()->getCurrentlySelectedTransformNode() );
}

class TransformPrefilterTest
    : public ::testing::Test
{
protected:
    // true if the test must return: the plug-ins are missing, or don't have Prefilter Downscaling (skipped)
    bool skippedWithoutPrefilter(std::initializer_list<const char*> pluginIDs)
    {
        if ( !NatronTest::requirePlugins(pluginIDs, "openfx-misc") ) {
            return true;
        }
        NodePtr transform = NatronTest::createNode(PLUGINID_OFX_TRANSFORM);
        KnobBoolPtr transformPrefilter = prefilterKnob(transform);
        const bool hasPrefilter = bool(transformPrefilter);
        _pluginDefault = hasPrefilter && transformPrefilter->getDefaultValue(0);
        transformPrefilter.reset();
        if (transform) {
            transform->destroyNode(true, false);
        }
        if (!hasPrefilter) {
            NatronTest::skip("the Transform plug-in has no Prefilter Downscaling (needs openfx-misc with Transform 1.1)");

            return true;
        }

        return false;
    }

    // A Tracker created as a project loads one that has no saved value (here, none at all), or as a paste does
    NodePtr loadTracker(const NodeSerializationPtr& serialization,
                        const std::string& name)
    {
        AppInstancePtr app = appPTR->getTopLevelInstance();
        CreateNodeArgs args( PLUGINID_NATRON_TRACKER, app->getProject() );

        args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
        args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, name);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);

        return _nodes.add( app->createNode(args) );
    }

    // Checks the Prefilter Downscaling of tracker and of its internal Transform and CornerPin nodes
    void expectTrackerPrefilter(const NodePtr& tracker,
                                bool expected,
                                const char* what)
    {
        ASSERT_TRUE( bool(tracker) ) << what << ": no Tracker";
        KnobBoolPtr trackerPrefilter = prefilterKnob(tracker);
        ASSERT_TRUE( bool(trackerPrefilter) ) << what << ": the Tracker has no Prefilter Downscaling";
        EXPECT_EQ( expected, trackerPrefilter->getValue() ) << what << ": the Tracker";
        KnobBoolPtr transformPrefilter = internalPrefilter(tracker, kTransformTypeTransform);
        KnobBoolPtr cornerPinPrefilter = internalPrefilter(tracker, kTransformTypeCornerPin);
        ASSERT_TRUE(transformPrefilter && cornerPinPrefilter) << what << ": an internal node has no Prefilter Downscaling";
        EXPECT_EQ( expected, transformPrefilter->getValue() ) << what << ": the internal Transform";
        EXPECT_EQ( expected, cornerPinPrefilter->getValue() ) << what << ": the internal CornerPin";
    }

    NatronTest::ProjectResetScope _projectReset;
    NatronTest::NodeScope _nodes;
    bool _pluginDefault = false; // the default Prefilter Downscaling of the Transform plug-in (on since openfx-misc#440)
};

// The parameter of a RotoPaint stroke (item knob) by name
KnobBoolPtr
strokeKnob(const RotoStrokeItemPtr& stroke,
           const std::string& name)
{
    const std::list<KnobIPtr>& knobs = stroke->getKnobs();

    for (std::list<KnobIPtr>::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        if ( (*it)->getName() == name ) {
            return std::dynamic_pointer_cast<KnobBool>(*it);
        }
    }

    return KnobBoolPtr();
}

// stroke saved and loaded into a new stroke of the same type, as a project does (RotoLayer::load()), through the
// XML archive. editXml changes the saved text first.
RotoStrokeItemPtr
saveAndLoadStroke(const RotoStrokeItemPtr& stroke,
                  const std::function<void(std::string*)>& editXml = std::function<void(std::string*)>())
{
    std::string xml;
    {
        RotoStrokeItemSerialization saved;
        stroke->save(&saved);
        std::ostringstream os;
        {
            boost::archive::xml_oarchive oa(os);
            const RotoStrokeItemSerialization& constSaved = saved;
            oa << boost::serialization::make_nvp("Stroke", constSaved);
        }
        xml = os.str();
    }
    if (editXml) {
        editXml(&xml);
    }
    RotoStrokeItemSerialization loaded;
    {
        std::istringstream is(xml);
        boost::archive::xml_iarchive ia(is);
        ia >> boost::serialization::make_nvp("Stroke", loaded);
    }
    RotoContextPtr context = stroke->getContext();
    RotoStrokeItemPtr copy( new RotoStrokeItem( (RotoStrokeType)loaded.getType(), context, context->generateUniqueName("Loaded"), RotoLayerPtr() ) );
    copy->createNodes(false);
    copy->load(loaded);
    context->addItem(context->getLayers().front(), 0, copy, RotoItem::eSelectionReasonOther);

    return copy;
}
} // anonymous namespace

// A new Tracker has the Prefilter Downscaling of the plug-ins, and it controls its internal Transform and CornerPin
TEST_F(TransformPrefilterTest, NewTrackerControlsTheInternalNodes)
{
    if ( skippedWithoutPrefilter({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }) ) {
        return;
    }
    NodePtr tracker = _nodes.create(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( bool( prefilterKnob(tracker) ) ) << "the Tracker has no Prefilter Downscaling";
    expectTrackerPrefilter(tracker, _pluginDefault, "new Tracker");
    prefilterKnob(tracker)->setValue(false);
    expectTrackerPrefilter(tracker, false, "turned off");
    prefilterKnob(tracker)->setValue(true);
    expectTrackerPrefilter(tracker, true, "turned on again");
}

// A Tracker saved without Prefilter Downscaling (by Natron 2.5, or with the default value) gets the default of the
// plug-ins, as a Transform node of the same project does
TEST_F(TransformPrefilterTest, TrackerSavedWithoutItGetsThePluginDefault)
{
    if ( skippedWithoutPrefilter({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }) ) {
        return;
    }
    expectTrackerPrefilter( loadTracker(std::make_shared<NodeSerialization>(), "OldTracker"), _pluginDefault, "loaded without a value" );
}

// A copy of a Tracker keeps its Prefilter Downscaling, on or off
TEST_F(TransformPrefilterTest, TrackerCopyKeepsItsValue)
{
    if ( skippedWithoutPrefilter({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }) ) {
        return;
    }
    NodePtr tracker = _nodes.create(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( bool( prefilterKnob(tracker) ) );
    for (bool value : { true, false }) {
        prefilterKnob(tracker)->setValue(value);
        NodeSerializationPtr serialization = std::make_shared<NodeSerialization>(tracker);
        expectTrackerPrefilter( loadTracker(serialization, value ? "CopyOn" : "CopyOff"), value, value ? "copy of on" : "copy of off" );
    }
}

// A Tracker saved in a project, as .ntp or as Python (the script creates its nodes as a PyPlug does), keeps its
// Prefilter Downscaling
TEST_F(TransformPrefilterTest, TrackerKeepsItsValueInSavedProjects)
{
    if ( skippedWithoutPrefilter({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const struct
    {
        ProjectFileFormatEnum format;
        const char* fileName;
    } formats[] = {
        { eProjectFileFormatText, "Prefilter.ntp" },
        { eProjectFileFormatPython, "Prefilter.py" },
    };
    for (const auto& f : formats) {
        for (bool value : { false, true }) {
            SCOPED_TRACE( std::string(f.fileName) + (value ? ", on" : ", off") );
            project->resetProject();
            {
                NodePtr tracker = NatronTest::createNode(PLUGINID_NATRON_TRACKER);
                ASSERT_TRUE( bool(tracker) );
                tracker->setScriptName("PrefilterTracker");
                KnobBoolPtr prefilter = prefilterKnob(tracker);
                ASSERT_TRUE( bool(prefilter) ) << "the Tracker has no Prefilter Downscaling";
                prefilter->setValue(value);
            }
            QString savedPath;
            ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8(f.fileName), &savedPath, f.format ) );
            ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(f.fileName) ) );
            NodePtr loaded = project->getNodeByName("PrefilterTracker");
            ASSERT_TRUE( bool(loaded) );
            KnobBoolPtr loadedPrefilter = prefilterKnob(loaded);
            ASSERT_TRUE( bool(loadedPrefilter) );
            EXPECT_EQ( value, loadedPrefilter->getValue() ) << "the Tracker";
            KnobBoolPtr transformPrefilter = internalPrefilter(loaded, kTransformTypeTransform);
            ASSERT_TRUE( bool(transformPrefilter) );
            EXPECT_EQ( value, transformPrefilter->getValue() ) << "the internal Transform";
        }
    }
}

// A new Clone or Reveal stroke prefilters the downscales of its Transform node; its Prefilter Downscaling controls it,
// and is saved. A stroke saved without it (by Natron 2.5) gets it on too.
TEST_F(TransformPrefilterTest, CloneAndRevealStrokes)
{
    if ( skippedWithoutPrefilter({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_TIMEOFFSET, PLUGINID_OFX_FRAMEHOLD, PLUGINID_OFX_MERGE }) ) {
        return;
    }
    NodePtr rotoPaint = _nodes.create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( rotoPaint && rotoPaint->getRotoContext() );
    RotoContextPtr context = rotoPaint->getRotoContext();
    for (RotoStrokeType type : { eRotoStrokeTypeClone, eRotoStrokeTypeReveal }) {
        SCOPED_TRACE(type == eRotoStrokeTypeClone ? "Clone" : "Reveal");
        RotoStrokeItemPtr stroke = context->makeStroke(type, "Stroke", false);
        ASSERT_TRUE( bool(stroke) );
        KnobBoolPtr strokePrefilter = strokeKnob(stroke, kRotoBrushPrefilterParam);
        KnobBoolPtr transformPrefilter = prefilterKnob( stroke->getEffectNode() );
        ASSERT_TRUE(strokePrefilter && transformPrefilter);
        EXPECT_TRUE( strokePrefilter->getValue() ) << "new stroke";
        EXPECT_TRUE( transformPrefilter->getValue() ) << "new stroke: its Transform";

        strokePrefilter->setValue(false);
        EXPECT_FALSE( transformPrefilter->getValue() ) << "turned off: its Transform";

        // The checkbox of the RotoPaint panel drives the selected stroke, which drives its Transform
        KnobBoolPtr panelPrefilter = prefilterKnob(rotoPaint, kRotoBrushPrefilterParam);
        ASSERT_TRUE( bool(panelPrefilter) ) << "no " kRotoBrushPrefilterParam " on the RotoPaint node";
        context->select(stroke, RotoItem::eSelectionReasonOther);
        EXPECT_FALSE( panelPrefilter->getValue() ) << "the panel shows the selected stroke";
        panelPrefilter->setValue(true);
        EXPECT_TRUE( strokePrefilter->getValue() ) << "panel turned on: the stroke";
        EXPECT_TRUE( transformPrefilter->getValue() ) << "panel turned on: its Transform";
        panelPrefilter->setValue(false);
        EXPECT_FALSE( strokePrefilter->getValue() ) << "panel turned off: the stroke";
        EXPECT_FALSE( transformPrefilter->getValue() ) << "panel turned off: its Transform";
        context->clearSelection(RotoItem::eSelectionReasonOther);

        for (bool value : { false, true }) {
            strokePrefilter->setValue(value);
            RotoStrokeItemPtr loaded = saveAndLoadStroke(stroke);
            ASSERT_TRUE( bool(loaded) );
            EXPECT_EQ( value, strokeKnob(loaded, kRotoBrushPrefilterParam)->getValue() ) << "saved and loaded";
            EXPECT_EQ( value, prefilterKnob( loaded->getEffectNode() )->getValue() ) << "saved and loaded: its Transform";
        }

        // As saved by Natron 2.5: no clonePrefilter (the loader ignores the parameters it doesn't know). The stroke has
        // it off, so the loaded stroke shows the default, not the saved value.
        strokePrefilter->setValue(false);
        bool edited = false;
        RotoStrokeItemPtr old = saveAndLoadStroke(stroke, [&edited](std::string* xml) {
            const std::string name = "<Name>" kRotoBrushPrefilterParam "</Name>";
            const std::string::size_type pos = xml->find(name);
            if (pos != std::string::npos) {
                xml->replace(pos, name.size(), "<Name>unknownParameter</Name>");
                edited = true;
            }
        });
        ASSERT_TRUE(edited) << "no " kRotoBrushPrefilterParam " in the saved stroke";
        ASSERT_TRUE( bool(old) );
        EXPECT_TRUE( strokeKnob(old, kRotoBrushPrefilterParam)->getValue() ) << "saved without it";
        EXPECT_TRUE( prefilterKnob( old->getEffectNode() )->getValue() ) << "saved without it: its Transform";
    }
}
