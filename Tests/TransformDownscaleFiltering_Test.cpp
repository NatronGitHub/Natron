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

// The Downscale Filtering parameter of the Transform nodes inside the Tracker and the Clone and Reveal strokes of
// RotoPaint, and of the CornerPin node inside the Tracker. Natron recreates these nodes at the latest plug-in version,
// whose default may change, and their parameters are not saved: the Tracker and the strokes have their own Downscale
// Filtering, which controls them.
// - the Tracker duplicates the Downscale Filtering choice of the plug-ins; the strokes and the RotoPaint panel have the
//   options of the plug-in's choice, read from its descriptor, and a stroke copies its option to its Transform node by
//   ID. The tests name the options by ID: the plug-in may reorder them or add some;
// - a Tracker and a stroke have the default of the plug-in (Exact), also when they were saved before the parameter
//   existed (Natron 2.5), as the Transform nodes of such a project do;
// - a saved value is kept, and controls the internal nodes.
// The tests need openfx-misc with the choice (Transform 1.1, CornerPin 2.1): they are skipped without it.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cmath>
#include <functional>
#include <initializer_list>
#include <list>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>

#include <QtCore/QFile>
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
#include "Engine/RotoPoint.h"
#include "Engine/RotoStrokeItem.h"
#include "Engine/RotoStrokeItemSerialization.h"
#include "Engine/TrackerContext.h"

#include "TestUtils.h"

// The Downscale Filtering choice of the Transform and CornerPin plug-ins, duplicated on the Tracker
// (kParamFilterDownscale in openfx-supportext's ofxsFilter.h), and of the RotoPaint strokes (Engine/RotoContextPrivate.h)
#define kParamDownscaleFiltering "downscaleFiltering"
#define kRotoBrushDownscaleFilteringParam "cloneDownscaleFiltering"
#define kTrackerParamTransformType "transformType" // Engine/TrackerContextPrivate.h
const int kTransformTypeTransform = 0; // eTrackerTransformNodeTransform
const int kTransformTypeCornerPin = 1; // eTrackerTransformNodeCornerPin
// The IDs of options of Downscale Filtering (kParamFilterDownscaleOption* in ofxsFilter.h): the tests name the options
// by ID, never by index, since the plug-in may reorder them (openfx-supportext#454) or add some (#3030)
const char* const kDownscaleSupersampling = "supersampling";
const char* const kDownscaleExact = "exact";
const char* const kDownscaleFeline = "feline";
const char* const kDownscaleRows = "rows";
const char* const kDownscaleNone = "none";
// Those that every Transform plug-in with the choice and None has (openfx-supportext#383)
const char* const kDownscaleIds[] = { kDownscaleSupersampling, kDownscaleExact, kDownscaleFeline, kDownscaleRows, kDownscaleNone };

NATRON_NAMESPACE_USING

namespace {
// The option ID of a Downscale Filtering choice: the option at the index, which the plug-in renders (the active entry
// may name another one); empty if knob is not a choice
std::string
downscaleValue(const KnobIPtr& knob)
{
    KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>(knob);

    return choice ? choice->getEntry( choice->getValue() ).id : std::string();
}

// Sets the option value (an ID) of a Downscale Filtering choice
void
setDownscaleValue(const KnobIPtr& knob,
                  const std::string& value)
{
    KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>(knob);

    ASSERT_TRUE( bool(choice) ) << knob->getName() << " is not a Choice";
    ASSERT_TRUE( choice->hasOption_mt_safe(value) ) << knob->getName() << " has no option " << value;
    choice->setValueFromID(value, 0);
}

class TransformDownscaleFilteringTest
    : public ::testing::Test
{
protected:
    // true if the test must return: the plug-ins are missing, or have no Downscale Filtering choice (skipped)
    bool skippedWithoutDownscaleFiltering(std::initializer_list<const char*> pluginIDs)
    {
        if ( !NatronTest::requirePlugins(pluginIDs, "openfx-misc") ) {
            return true;
        }
        NodePtr transform = NatronTest::createNode(PLUGINID_OFX_TRANSFORM);
        bool hasChoice = false;
        if (transform) {
            KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>( transform->getKnobByName(kParamDownscaleFiltering) );
            if (choice) {
                hasChoice = true;
                _pluginEntries = choice->getEntries_mt_safe();
                _pluginDefault = choice->getEntry( choice->getDefaultValue(0) ).id;
                _pluginValues.clear(); // every option of the plug-in, in its order
                for (const ChoiceOption& option : _pluginEntries) {
                    _pluginValues.push_back(option.id);
                }
            }
            transform->destroyNode(true, false);
        }
        if (!hasChoice) {
            NatronTest::skip("the Transform plug-in has no Downscale Filtering choice (needs openfx-misc with Transform 1.1)");

            return true;
        }

        return false;
    }

    // The index of the option id of the Transform plug-in's Downscale Filtering, -1 if it has none
    int pluginIndexOf(const std::string& id) const
    {
        for (std::size_t i = 0; i < _pluginEntries.size(); ++i) {
            if (_pluginEntries[i].id == id) {
                return (int)i;
            }
        }

        return -1;
    }

    // The Downscale Filtering of node, as the Transform plug-in names it
    KnobIPtr downscaleKnob(const NodePtr& node) const
    {
        return node ? node->getKnobByName(kParamDownscaleFiltering) : KnobIPtr();
    }

    // The Downscale Filtering of the internal Transform or CornerPin node of tracker (transformType)
    KnobIPtr internalDownscaleKnob(const NodePtr& tracker,
                                   int transformType) const
    {
        KnobChoicePtr type = std::dynamic_pointer_cast<KnobChoice>( tracker->getKnobByName(kTrackerParamTransformType) );

        if (!type) {
            return KnobIPtr();
        }
        type->setValue(transformType);

        return downscaleKnob( tracker->getTrackerContext()->getCurrentlySelectedTransformNode() );
    }

    // A node created as a project loads one, or as a paste does
    NodePtr loadNode(const std::string& pluginID,
                     const NodeSerializationPtr& serialization,
                     const std::string& name)
    {
        AppInstancePtr app = appPTR->getTopLevelInstance();
        CreateNodeArgs args( pluginID, app->getProject() );

        args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
        args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, name);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);

        return _nodes.add( app->createNode(args) );
    }

    // A Tracker loaded from serialization (at the latest major: the serialization's major is not passed)
    NodePtr loadTracker(const NodeSerializationPtr& serialization,
                        const std::string& name)
    {
        return loadNode(PLUGINID_NATRON_TRACKER, serialization, name);
    }

    // Checks the Downscale Filtering of tracker and of its internal Transform and CornerPin nodes
    void expectTrackerDownscale(const NodePtr& tracker,
                                const std::string& expected,
                                const char* what)
    {
        ASSERT_TRUE( bool(tracker) ) << what << ": no Tracker";
        KnobIPtr trackerKnob = downscaleKnob(tracker);
        ASSERT_TRUE( bool(trackerKnob) ) << what << ": the Tracker has no " << kParamDownscaleFiltering;
        KnobIPtr transformKnob = internalDownscaleKnob(tracker, kTransformTypeTransform);
        KnobIPtr cornerPinKnob = internalDownscaleKnob(tracker, kTransformTypeCornerPin);
        ASSERT_TRUE(transformKnob && cornerPinKnob) << what << ": an internal node has no " << kParamDownscaleFiltering;
        EXPECT_EQ( transformKnob->typeName(), trackerKnob->typeName() ) << what << ": the Tracker's parameter is not the plug-ins'";
        EXPECT_EQ( expected, downscaleValue(trackerKnob) ) << what << ": the Tracker";
        EXPECT_EQ( expected, downscaleValue(transformKnob) ) << what << ": the internal Transform";
        EXPECT_EQ( expected, downscaleValue(cornerPinKnob) ) << what << ": the internal CornerPin";
    }

    NatronTest::ProjectResetScope _projectReset;
    NatronTest::NodeScope _nodes;
    std::string _pluginDefault = kDownscaleSupersampling; // the ID of its default (Exact in Transform 1.1)
    std::vector<std::string> _pluginValues; // the option IDs it can take
    std::vector<ChoiceOption> _pluginEntries; // the options of the choice
};

// The parameter of a RotoPaint stroke (item knob) by name
KnobIPtr
strokeKnob(const RotoStrokeItemPtr& stroke,
           const std::string& name)
{
    const std::list<KnobIPtr>& knobs = stroke->getKnobs();

    for (std::list<KnobIPtr>::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        if ( (*it)->getName() == name ) {
            return *it;
        }
    }

    return KnobIPtr();
}

// stroke saved and loaded into a new stroke of the same type, as a project does (RotoLayer::load()), through the
// XML archive. editXml changes the saved text first, and returns false if it can't (no stroke is loaded).
RotoStrokeItemPtr
saveAndLoadStroke(const RotoStrokeItemPtr& stroke,
                  const std::function<bool(std::string*)>& editXml = std::function<bool(std::string*)>())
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
    if ( editXml && !editXml(&xml) ) {
        return RotoStrokeItemPtr();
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

// A new Tracker (Tracker 2) has the Downscale Filtering of the plug-ins, and it
// controls its internal Transform and CornerPin
TEST_F(TransformDownscaleFilteringTest, NewTrackerControlsTheInternalNodes)
{
    if ( skippedWithoutDownscaleFiltering({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }) ) {
        return;
    }
    NodePtr tracker = _nodes.create(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( bool( downscaleKnob(tracker) ) ) << "the Tracker has no " << kParamDownscaleFiltering;
    expectTrackerDownscale(tracker, _pluginDefault, "new Tracker");
    for (const std::string& value : _pluginValues) {
        SCOPED_TRACE(value);
        setDownscaleValue(downscaleKnob(tracker), value);
        expectTrackerDownscale(tracker, value, "set");
    }
}

// A Tracker 2 saved without Downscale Filtering (with the default value) gets the default of the plug-ins, as a
// Transform node of the same project does. A Tracker of Natron 2.5 is a Tracker 1, which has no Downscale Filtering:
// its internal Transform 1 and CornerPin 1 keep their default, Supersampling, as Natron 2.5 filtered
// (TrackerTransformClamp_Test.cpp, TrackerVersions.Tracker1HasTheParametersOfNatron25).
TEST_F(TransformDownscaleFilteringTest, TrackerSavedWithoutItGetsThePluginDefault)
{
    if ( skippedWithoutDownscaleFiltering({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }) ) {
        return;
    }
    expectTrackerDownscale( loadTracker(std::make_shared<NodeSerialization>(), "OldTracker"), _pluginDefault, "loaded without a value" );
}

// A copy of a Tracker keeps its Downscale Filtering
TEST_F(TransformDownscaleFilteringTest, TrackerCopyKeepsItsValue)
{
    if ( skippedWithoutDownscaleFiltering({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }) ) {
        return;
    }
    NodePtr tracker = _nodes.create(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( bool( downscaleKnob(tracker) ) );
    for (const std::string& value : _pluginValues) {
        SCOPED_TRACE(value);
        setDownscaleValue(downscaleKnob(tracker), value);
        NodeSerializationPtr serialization = std::make_shared<NodeSerialization>(tracker);
        expectTrackerDownscale( loadTracker( serialization, "Copy" + value ), value, "copy" );
    }
}

// A Tracker saved in a project, as .ntp or as Python (the script creates its nodes as a PyPlug does), keeps its
// Downscale Filtering
TEST_F(TransformDownscaleFilteringTest, TrackerKeepsItsValueInSavedProjects)
{
    if ( skippedWithoutDownscaleFiltering({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }) ) {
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
        { eProjectFileFormatText, "DownscaleFiltering.ntp" },
        { eProjectFileFormatPython, "DownscaleFiltering.py" },
    };
    for (const auto& f : formats) {
        for (const std::string& value : _pluginValues) {
            SCOPED_TRACE( std::string(f.fileName) + ", " + value );
            project->resetProject();
            {
                NodePtr tracker = NatronTest::createNode(PLUGINID_NATRON_TRACKER);
                ASSERT_TRUE( bool(tracker) );
                tracker->setScriptName("DownscaleTracker");
                ASSERT_TRUE( bool( downscaleKnob(tracker) ) ) << "the Tracker has no " << kParamDownscaleFiltering;
                setDownscaleValue(downscaleKnob(tracker), value);
            }
            QString savedPath;
            ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8(f.fileName), &savedPath, f.format ) );
            ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(f.fileName) ) );
            NodePtr loaded = project->getNodeByName("DownscaleTracker");
            ASSERT_TRUE( bool(loaded) );
            KnobIPtr loadedKnob = downscaleKnob(loaded);
            ASSERT_TRUE( bool(loadedKnob) );
            EXPECT_EQ( value, downscaleValue(loadedKnob) ) << "the Tracker";
            KnobIPtr transformKnob = internalDownscaleKnob(loaded, kTransformTypeTransform);
            ASSERT_TRUE( bool(transformKnob) );
            EXPECT_EQ( value, downscaleValue(transformKnob) ) << "the internal Transform";
        }
    }
}

// A new Clone or Reveal stroke has Downscale Filtering Exact, the default of the Transform plug-in, and copies it to its
// Transform node; it is saved. A stroke saved without it (by Natron 2.5) gets Exact too.
TEST_F(TransformDownscaleFilteringTest, CloneAndRevealStrokes)
{
    if ( skippedWithoutDownscaleFiltering({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_TIMEOFFSET, PLUGINID_OFX_FRAMEHOLD, PLUGINID_OFX_MERGE }) ) {
        return;
    }
    NodePtr rotoPaint = _nodes.create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( rotoPaint && rotoPaint->getRotoContext() );
    RotoContextPtr context = rotoPaint->getRotoContext();
    for (RotoStrokeType type : { eRotoStrokeTypeClone, eRotoStrokeTypeReveal }) {
        SCOPED_TRACE(type == eRotoStrokeTypeClone ? "Clone" : "Reveal");
        RotoStrokeItemPtr stroke = context->makeStroke(type, "Stroke", false);
        ASSERT_TRUE( bool(stroke) );
        KnobChoicePtr strokeDownscale = std::dynamic_pointer_cast<KnobChoice>( strokeKnob(stroke, kRotoBrushDownscaleFilteringParam) );
        KnobIPtr transformDownscale = downscaleKnob( stroke->getEffectNode() );
        ASSERT_TRUE(strokeDownscale && transformDownscale);
        EXPECT_EQ( kDownscaleExact, downscaleValue(strokeDownscale) ) << "new stroke";
        EXPECT_EQ( kDownscaleExact, downscaleValue(transformDownscale) ) << "new stroke: its Transform";

        for (const std::string& value : _pluginValues) {
            setDownscaleValue(strokeDownscale, value);
            EXPECT_EQ( value, downscaleValue(transformDownscale) ) << "set to " << value << ": its Transform";
        }

        // The choice of the RotoPaint panel drives the selected stroke, which drives its Transform
        KnobChoicePtr panelDownscale = std::dynamic_pointer_cast<KnobChoice>( rotoPaint->getKnobByName(kRotoBrushDownscaleFilteringParam) );
        ASSERT_TRUE( bool(panelDownscale) ) << "no " kRotoBrushDownscaleFilteringParam " on the RotoPaint node";
        setDownscaleValue(strokeDownscale, kDownscaleSupersampling);
        context->select(stroke, RotoItem::eSelectionReasonOther);
        EXPECT_EQ( kDownscaleSupersampling, downscaleValue(panelDownscale) ) << "the panel shows the selected stroke";
        for (const std::string& value : _pluginValues) {
            setDownscaleValue(panelDownscale, value);
            EXPECT_EQ( value, downscaleValue(strokeDownscale) ) << "panel set to " << value << ": the stroke";
            EXPECT_EQ( value, downscaleValue(transformDownscale) ) << "panel set to " << value << ": its Transform";
        }
        context->clearSelection(RotoItem::eSelectionReasonOther);

        for (const std::string& value : _pluginValues) {
            setDownscaleValue(strokeDownscale, value);
            RotoStrokeItemPtr loaded = saveAndLoadStroke(stroke);
            ASSERT_TRUE( bool(loaded) );
            EXPECT_EQ( value, downscaleValue( strokeKnob(loaded, kRotoBrushDownscaleFilteringParam) ) ) << "saved and loaded";
            EXPECT_EQ( value, downscaleValue( downscaleKnob( loaded->getEffectNode() ) ) ) << "saved and loaded: its Transform";
        }

        // As saved by Natron 2.5: no cloneDownscaleFiltering (the loader ignores the parameters it doesn't know). The
        // stroke has it Supersampling, so the loaded stroke shows the default, not the saved value.
        setDownscaleValue(strokeDownscale, kDownscaleSupersampling);
        RotoStrokeItemPtr old = saveAndLoadStroke(stroke, [](std::string* xml) {
            const std::string name = "<Name>" kRotoBrushDownscaleFilteringParam "</Name>";
            const std::string::size_type pos = xml->find(name);
            if (pos == std::string::npos) {
                return false;
            }
            xml->replace(pos, name.size(), "<Name>unknownParameter</Name>");

            return true;
        });
        ASSERT_TRUE( bool(old) ) << "no " kRotoBrushDownscaleFilteringParam " in the saved stroke";
        EXPECT_EQ( kDownscaleExact, downscaleValue( strokeKnob(old, kRotoBrushDownscaleFilteringParam) ) ) << "saved without it";
        EXPECT_EQ( kDownscaleExact, downscaleValue( downscaleKnob( old->getEffectNode() ) ) ) << "saved without it: its Transform";
    }
}

// The Downscale Filtering of the strokes and of the RotoPaint panel has the options of the Transform plug-in, read from
// its descriptor (#3030): the same IDs, labels and hints in the same order (the panel is linked to the selected strokes),
// and its default. The plug-in has at least the options that the other tests set (kDownscaleIds): it needs openfx-misc
// with openfx-supportext#383 (openfx-misc 5acc0d81d or later), and fails, on purpose, with an older plug-in that has the
// choice: it has no None.
TEST_F(TransformDownscaleFilteringTest, StrokesHaveThePluginOptions)
{
    if ( skippedWithoutDownscaleFiltering({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_TIMEOFFSET, PLUGINID_OFX_FRAMEHOLD, PLUGINID_OFX_MERGE }) ) {
        return;
    }
    for (const char* id : kDownscaleIds) {
        EXPECT_GE( pluginIndexOf(id), 0 ) << "the Transform plug-in has no option " << id;
    }
    NodePtr rotoPaint = _nodes.create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( rotoPaint && rotoPaint->getRotoContext() );
    RotoStrokeItemPtr stroke = rotoPaint->getRotoContext()->makeStroke(eRotoStrokeTypeClone, "Stroke", false);
    ASSERT_TRUE( bool(stroke) );
    for (const KnobIPtr& knob : { strokeKnob(stroke, kRotoBrushDownscaleFilteringParam), rotoPaint->getKnobByName(kRotoBrushDownscaleFilteringParam) }) {
        KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>(knob);
        ASSERT_TRUE( bool(choice) );
        SCOPED_TRACE( choice->getHolder() == rotoPaint->getEffectInstance().get() ? "the RotoPaint panel" : "the stroke" );
        const std::vector<ChoiceOption> entries = choice->getEntries_mt_safe();
        ASSERT_EQ( _pluginEntries.size(), entries.size() );
        for (std::size_t i = 0; i < entries.size(); ++i) {
            EXPECT_EQ(_pluginEntries[i].id, entries[i].id) << "option " << i;
            EXPECT_EQ(_pluginEntries[i].label, entries[i].label) << "option " << i;
            EXPECT_EQ(_pluginEntries[i].tooltip, entries[i].tooltip) << "option " << i;
        }
        EXPECT_EQ( _pluginDefault, choice->getEntry( choice->getDefaultValue(0) ).id ) << "the default";
    }
}

namespace {
// The saved text of the knob knobName of a serialization: from its name to its saved option ID (ChoiceLabel)
bool
findSavedChoice(const std::string& xml,
                const std::string& knobName,
                std::string::size_type* begin,
                std::string::size_type* end)
{
    *begin = xml.find("<Name>" + knobName + "</Name>");
    if (*begin == std::string::npos) {
        return false;
    }
    *end = xml.find("<ChoiceLabel>", *begin);

    return *end != std::string::npos;
}

// Moves every saved index of the menu knobName (its value and its keyframes) to the next option, as a plug-in that
// reordered its options would leave them; the saved option IDs stay. False if the knob is not in xml.
bool
moveSavedIndices(std::string* xml,
                 const std::string& knobName,
                 int optionCount)
{
    std::string::size_type pos, end;
    if ( !findSavedChoice(*xml, knobName, &pos, &end) || (optionCount < 2) ) {
        return false;
    }
    const std::string open = "<Value>", close = "</Value>";
    int moved = 0;
    while ( ( pos = xml->find(open, pos) ) < end ) {
        const std::string::size_type valuePos = pos + open.size();
        const std::string::size_type valueEnd = xml->find(close, valuePos);
        if (valueEnd == std::string::npos) {
            return false;
        }
        const int index = (int)std::floor(std::stod( xml->substr(valuePos, valueEnd - valuePos) ) + 0.5);
        const std::string other = std::to_string( (index + 1) % optionCount );
        const std::string::size_type oldSize = valueEnd - valuePos;
        xml->replace(valuePos, oldSize, other);
        end = end + other.size() - oldSize;
        pos = valuePos + other.size();
        ++moved;
    }

    return moved > 0;
}

// Replaces the saved option ID of the static value of the menu knobName by optionID
bool
replaceSavedOptionID(std::string* xml,
                     const std::string& knobName,
                     const std::string& optionID)
{
    std::string::size_type begin, pos;
    if ( !findSavedChoice(*xml, knobName, &begin, &pos) ) {
        return false;
    }
    pos += std::string("<ChoiceLabel>").size();
    const std::string::size_type end = xml->find("</ChoiceLabel>", pos);
    if (end == std::string::npos) {
        return false;
    }
    xml->replace(pos, end - pos, optionID);

    return true;
}
} // anonymous namespace

// A loaded stroke gets the saved option ID of its Downscale Filtering, of its value and of its keyframes, not the saved
// index: the plug-in may have reordered its options or inserted some since the project was saved (#3030). A saved ID
// that the plug-in no longer has gives the plug-in's default, as for the Transform's own parameter (an OFX StrChoice).
TEST_F(TransformDownscaleFilteringTest, StrokesLoadTheSavedOptionID)
{
    if ( skippedWithoutDownscaleFiltering({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_TIMEOFFSET, PLUGINID_OFX_FRAMEHOLD, PLUGINID_OFX_MERGE }) ) {
        return;
    }
    NodePtr rotoPaint = _nodes.create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( rotoPaint && rotoPaint->getRotoContext() );
    RotoStrokeItemPtr stroke = rotoPaint->getRotoContext()->makeStroke(eRotoStrokeTypeClone, "Stroke", false);
    ASSERT_TRUE( bool(stroke) );
    KnobChoicePtr strokeDownscale = std::dynamic_pointer_cast<KnobChoice>( strokeKnob(stroke, kRotoBrushDownscaleFilteringParam) );
    ASSERT_TRUE( bool(strokeDownscale) );
    const int optionCount = (int)_pluginEntries.size();
    const std::string param = kRotoBrushDownscaleFilteringParam;

    // the static value, with every saved index moved to another option
    for (const std::string& value : _pluginValues) {
        SCOPED_TRACE(value);
        setDownscaleValue(strokeDownscale, value);
        RotoStrokeItemPtr loaded = saveAndLoadStroke(stroke, [&](std::string* xml) {
            return moveSavedIndices(xml, param, optionCount);
        });
        ASSERT_TRUE( bool(loaded) ) << "no " << param << " in the saved stroke";
        EXPECT_EQ( value, downscaleValue( strokeKnob(loaded, param) ) ) << "the stroke";
        EXPECT_EQ( value, downscaleValue( downscaleKnob( loaded->getEffectNode() ) ) ) << "its Transform";
    }

    // the keyframes
    ASSERT_TRUE( strokeDownscale->isAnimationEnabled() );
    ASSERT_GE( pluginIndexOf(kDownscaleFeline), 0 );
    ASSERT_GE( pluginIndexOf(kDownscaleNone), 0 );
    strokeDownscale->setValueAtTime(1., pluginIndexOf(kDownscaleFeline), ViewSpec::all(), 0);
    strokeDownscale->setValueAtTime(10., pluginIndexOf(kDownscaleNone), ViewSpec::all(), 0);
    {
        RotoStrokeItemPtr loaded = saveAndLoadStroke(stroke, [&](std::string* xml) {
            return moveSavedIndices(xml, param, optionCount);
        });
        ASSERT_TRUE( bool(loaded) );
        KnobChoicePtr loadedDownscale = std::dynamic_pointer_cast<KnobChoice>( strokeKnob(loaded, param) );
        ASSERT_TRUE( bool(loadedDownscale) );
        EXPECT_EQ( 2, loadedDownscale->getKeyFramesCount(ViewSpec::current(), 0) ) << "the keyframes are kept";
        EXPECT_EQ( kDownscaleFeline, loadedDownscale->getEntry( loadedDownscale->getValueAtTime(1., 0) ).id ) << "frame 1";
        EXPECT_EQ( kDownscaleNone, loadedDownscale->getEntry( loadedDownscale->getValueAtTime(10., 0) ).id ) << "frame 10";
    }
    strokeDownscale->removeAnimation(ViewSpec::all(), 0);

    // a saved ID that the plug-in doesn't have: the default, not the option at the saved index
    setDownscaleValue(strokeDownscale, kDownscaleFeline);
    RotoStrokeItemPtr removed = saveAndLoadStroke(stroke, [&](std::string* xml) {
        return replaceSavedOptionID(xml, param, "removedOption");
    });
    ASSERT_TRUE( bool(removed) );
    EXPECT_EQ( _pluginDefault, downscaleValue( strokeKnob(removed, param) ) ) << "an option the plug-in lacks";
    EXPECT_EQ( _pluginDefault, downscaleValue( downscaleKnob( removed->getEffectNode() ) ) ) << "an option the plug-in lacks: its Transform";
}

// A Python project sets the keyframes of a stroke's Downscale Filtering by option ID, as its static value
// (param.set("<id>")), so that it doesn't depend on the plug-in's order either, and loads them (#3030)
TEST_F(TransformDownscaleFilteringTest, StrokeKeyframesInPythonProjects)
{
    if ( skippedWithoutDownscaleFiltering({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_TIMEOFFSET, PLUGINID_OFX_FRAMEHOLD, PLUGINID_OFX_MERGE }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString fileName = QString::fromUtf8("StrokeDownscale.py");
    ASSERT_GE( pluginIndexOf(kDownscaleFeline), 0 );
    ASSERT_GE( pluginIndexOf(kDownscaleNone), 0 );
    std::string rotoPaintName, strokeName;
    {
        NodePtr rotoPaint = NatronTest::createNode(PLUGINID_NATRON_ROTOPAINT);
        ASSERT_TRUE( rotoPaint && rotoPaint->getRotoContext() );
        rotoPaintName = rotoPaint->getScriptName();
        RotoStrokeItemPtr stroke = rotoPaint->getRotoContext()->makeStroke(eRotoStrokeTypeClone, "Stroke", false);
        ASSERT_TRUE( bool(stroke) );
        std::vector<RotoPoint> points;
        for (int i = 0; i < 5; ++i) {
            points.push_back( RotoPoint(20. + 10. * i, 50., 1., 0.01 * i) );
        }
        stroke->addStroke(points);
        stroke->setStrokeFinished();
        strokeName = stroke->getScriptName();
        KnobChoicePtr downscale = std::dynamic_pointer_cast<KnobChoice>( strokeKnob(stroke, kRotoBrushDownscaleFilteringParam) );
        ASSERT_TRUE( bool(downscale) );
        downscale->setValueAtTime(1., pluginIndexOf(kDownscaleFeline), ViewSpec::all(), 0);
        downscale->setValueAtTime(10., pluginIndexOf(kDownscaleNone), ViewSpec::all(), 0);
    }
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, fileName, &savedPath, eProjectFileFormatPython ) );
    {
        QFile saved(dir + fileName);
        ASSERT_TRUE( saved.open(QIODevice::ReadOnly) );
        const QByteArray text = saved.readAll();
        EXPECT_TRUE( text.contains("param.setValueAtTime(\"feline\", 1)") ) << "the keyframes are written by option ID";
        EXPECT_TRUE( text.contains("param.setValueAtTime(\"none\", 10)") ) << "the keyframes are written by option ID";
    }
    ASSERT_TRUE( project->loadProject(dir, fileName) );
    NodePtr rotoPaint = project->getNodeByName(rotoPaintName);
    ASSERT_TRUE( rotoPaint && rotoPaint->getRotoContext() );
    RotoStrokeItemPtr loaded = std::dynamic_pointer_cast<RotoStrokeItem>( rotoPaint->getRotoContext()->getItemByName(strokeName) );
    ASSERT_TRUE( bool(loaded) );
    KnobChoicePtr loadedDownscale = std::dynamic_pointer_cast<KnobChoice>( strokeKnob(loaded, kRotoBrushDownscaleFilteringParam) );
    ASSERT_TRUE( bool(loadedDownscale) );
    EXPECT_EQ( 2, loadedDownscale->getKeyFramesCount(ViewSpec::current(), 0) );
    EXPECT_EQ( kDownscaleFeline, loadedDownscale->getEntry( loadedDownscale->getValueAtTime(1., 0) ).id ) << "frame 1";
    EXPECT_EQ( kDownscaleNone, loadedDownscale->getEntry( loadedDownscale->getValueAtTime(10., 0) ).id ) << "frame 10";
}
