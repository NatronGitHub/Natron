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
// - the Tracker duplicates the parameter of the plug-ins: the Downscale Filtering choice (Supersampling, Exact, Feline, Rows
//   since openfx-supportext#349, and None since openfx-supportext#383), or the
//   Prefilter Downscaling Boolean of older openfx-misc versions; the strokes have the choice, which they copy to
//   either (a Boolean is on unless Supersampling);
// - a Tracker has the default of the plug-ins, and a stroke has Exact, also when they were saved before the parameter
//   existed (Natron 2.5), as the Transform nodes of such a project do;
// - a saved value is kept, and controls the internal nodes;
// - Prefilter Downscaling, as saved by 2.6 development versions (Tracker, strokes, Transform nodes), loads as Exact when
//   it is on and as Supersampling when it is off, from .ntp and Python projects, with its animation and its expression.
// The tests need openfx-misc with either parameter (Transform 1.1, CornerPin 2.1): they are skipped without it.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <functional>
#include <initializer_list>
#include <iterator>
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
#include "Engine/LogEntry.h"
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
// The Booleans they replaced: the Prefilter Downscaling of older openfx-misc versions and of 2.6 development versions
#define kParamPrefilter "prefilter"
#define kRotoBrushPrefilterParam "clonePrefilter"
#define kTrackerParamTransformType "transformType" // Engine/TrackerContextPrivate.h
const int kTransformTypeTransform = 0; // eTrackerTransformNodeTransform
const int kTransformTypeCornerPin = 1; // eTrackerTransformNodeCornerPin
// The options of Downscale Filtering (FilterDownscaleEnum in ofxsFilter.h)
const int kDownscaleSupersampling = 0;
const int kDownscaleExact = 1;
const int kDownscaleFeline = 2;
const int kDownscaleRows = 3;
const int kDownscaleNone = 4;
// Their ids, in this order: the strokes have them all, and their Transform node gets the index
const char* const kDownscaleIds[] = { "supersampling", "exact", "feline", "rows", "none" };

NATRON_NAMESPACE_USING

namespace {
// The value of a Downscale Filtering choice, or of a Prefilter Downscaling Boolean as the option it stands for
int
downscaleValue(const KnobIPtr& knob)
{
    KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>(knob);

    if (choice) {
        return choice->getValue();
    }
    KnobBoolPtr boolean = std::dynamic_pointer_cast<KnobBool>(knob);

    return (boolean && boolean->getValue()) ? kDownscaleExact : kDownscaleSupersampling;
}

void
setDownscaleValue(const KnobIPtr& knob,
                  int value)
{
    KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>(knob);
    KnobBoolPtr boolean = std::dynamic_pointer_cast<KnobBool>(knob);

    ASSERT_TRUE(choice || boolean) << knob->getName() << " is neither a Choice nor a Boolean";
    if (choice) {
        choice->setValue(value);
    } else {
        boolean->setValue(value != kDownscaleSupersampling);
    }
}

// What knob shows when it gets value from a Downscale Filtering choice: a Boolean is on (Exact) unless Supersampling
int
asShownBy(const KnobIPtr& knob,
          int value)
{
    if ( std::dynamic_pointer_cast<KnobChoice>(knob) ) {
        return value;
    }

    return (value == kDownscaleSupersampling) ? kDownscaleSupersampling : kDownscaleExact;
}

// xml as saved by a version where the Choice named choiceName was the Boolean booleanName: a Boolean has no
// KeyframeStrings and no ChoiceLabel. value is the value the Boolean gets (0 or 1), or -1 to keep the Choice's
// (an animated or linked Choice keyed or computed as Supersampling and Exact). The Choice must be saved (not at its default).
// With several Choices of that name (a project), the first one.
bool
asSavedWithTheBoolean(std::string* xml,
                      const std::string& choiceName,
                      const std::string& booleanName,
                      int value = -1)
{
    const std::string name = "<Name>" + choiceName + "</Name>";
    const std::string::size_type begin = xml->find(name);
    const std::string::size_type end = (begin == std::string::npos) ? begin : xml->find("<UserKnob>", begin);

    if (end == std::string::npos) {
        return false;
    }
    std::string knob = xml->substr(begin, end - begin);
    // the keyframe option IDs follow the values, the ChoiceLabel follows them (a Choice of one dimension has no
    // DimensionChoiceLabels)
    const std::string stringsBegin = "<KeyframeStrings>";
    const std::string labelEnd = "</ChoiceLabel>";
    const std::string::size_type labelsBegin = knob.find(stringsBegin);
    const std::string::size_type labelsEnd = knob.find(labelEnd);
    const std::string::size_type typePos = knob.find("<Type>Choice</Type>");
    const std::string::size_type valueBegin = knob.find("<Value>");
    const std::string::size_type valueEnd = knob.find("</Value>");
    if ( (labelsBegin == std::string::npos) || (labelsEnd == std::string::npos) || (typePos == std::string::npos) ||
         (valueBegin == std::string::npos) || (valueEnd == std::string::npos) ) {
        return false;
    }
    // from the end, so that the positions stay valid
    knob.erase( labelsBegin, labelsEnd + labelEnd.size() - labelsBegin );
    if (value >= 0) {
        knob.replace( valueBegin, valueEnd - valueBegin, std::string("<Value>") + (value ? "1" : "0") );
    }
    knob.replace( typePos, std::string("<Type>Choice</Type>").size(), "<Type>Bool</Type>" );
    knob.replace( 0, name.size(), "<Name>" + booleanName + "</Name>" );
    xml->replace(begin, end - begin, knob);

    return true;
}

// A Python project or PyPlug as written by a version where the Choice named choiceName was the Boolean booleanName:
// each block that sets it (from "getParam(\"choiceName\")" to the next "param = ") gets the Boolean's name and sets
// False or True instead of the options Supersampling and Exact, whose indices they are. Returns the number of blocks.
int
pythonAsSavedWithTheBoolean(std::string* script,
                            const std::string& choiceName,
                            const std::string& booleanName)
{
    const std::string getParam = "getParam(\"" + choiceName + "\")";
    const std::pair<std::string, std::string> replacements[] = {
        { "param.set(\"supersampling\")", "param.setValue(False)" },
        { "param.set(\"exact\")", "param.setValue(True)" },
        { "param.setValue(0", "param.setValue(False" },
        { "param.setValue(1", "param.setValue(True" },
        { "param.setValueAtTime(0,", "param.setValueAtTime(False," },
        { "param.setValueAtTime(1,", "param.setValueAtTime(True," },
    };
    int blocks = 0;
    std::string::size_type begin;

    while ( ( begin = script->find(getParam) ) != std::string::npos ) {
        std::string::size_type end = script->find("param = ", begin);
        if (end == std::string::npos) {
            end = script->size();
        }
        std::string block = script->substr(begin, end - begin);
        block.replace( 0, getParam.size(), "getParam(\"" + booleanName + "\")" );
        for (const auto& r : replacements) {
            std::string::size_type pos;
            while ( ( pos = block.find(r.first) ) != std::string::npos ) {
                block.replace(pos, r.first.size(), r.second);
            }
        }
        script->replace(begin, end - begin, block);
        ++blocks;
    }

    return blocks;
}

// serialization saved and loaded through the XML archive, as a copy and paste does; editXml changes the saved text first
NodeSerializationPtr
saveAndLoadNode(const NodeSerialization& serialization,
                const std::function<bool(std::string*)>& editXml)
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
    if ( !editXml(&xml) ) {
        return NodeSerializationPtr();
    }
    NodeSerializationPtr loaded = std::make_shared<NodeSerialization>();
    {
        std::istringstream is(xml);
        boost::archive::xml_iarchive ia(is);
        ia >> boost::serialization::make_nvp("Node", *loaded);
    }

    return loaded;
}

class TransformDownscaleFilteringTest
    : public ::testing::Test
{
protected:
    // true if the test must return: the plug-ins are missing, or have neither Downscale Filtering nor Prefilter
    // Downscaling (skipped)
    bool skippedWithoutDownscaleFiltering(std::initializer_list<const char*> pluginIDs)
    {
        if ( !NatronTest::requirePlugins(pluginIDs, "openfx-misc") ) {
            return true;
        }
        NodePtr transform = NatronTest::createNode(PLUGINID_OFX_TRANSFORM);
        if (transform) {
            for (const char* name : { kParamDownscaleFiltering, kParamPrefilter }) {
                KnobIPtr knob = transform->getKnobByName(name);
                KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>(knob);
                KnobBoolPtr boolean = std::dynamic_pointer_cast<KnobBool>(knob);
                if (choice) {
                    _pluginParam = name;
                    _pluginHasChoice = true;
                    _pluginDefault = choice->getDefaultValue(0);
                    _pluginValues.clear(); // Supersampling, Exact, Feline, and Rows and None if it has them
                    for (int i = 0; i < choice->getNumEntries(); ++i) {
                        _pluginValues.push_back(i);
                    }
                    _pluginEntries = choice->getEntries_mt_safe();
                    break;
                } else if (boolean) {
                    _pluginParam = name;
                    _pluginDefault = boolean->getDefaultValue(0) ? kDownscaleExact : kDownscaleSupersampling;
                    _pluginValues = { kDownscaleSupersampling, kDownscaleExact };
                    break;
                }
            }
            transform->destroyNode(true, false);
        }
        if ( _pluginParam.empty() ) {
            NatronTest::skip("the Transform plug-in has neither Downscale Filtering nor Prefilter Downscaling (needs openfx-misc with Transform 1.1)");

            return true;
        }

        return false;
    }

    // The Downscale Filtering of node, as the Transform plug-in names it
    KnobIPtr downscaleKnob(const NodePtr& node) const
    {
        return node ? node->getKnobByName(_pluginParam) : KnobIPtr();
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
                                int expected,
                                const char* what)
    {
        ASSERT_TRUE( bool(tracker) ) << what << ": no Tracker";
        KnobIPtr trackerKnob = downscaleKnob(tracker);
        ASSERT_TRUE( bool(trackerKnob) ) << what << ": the Tracker has no " << _pluginParam;
        KnobIPtr transformKnob = internalDownscaleKnob(tracker, kTransformTypeTransform);
        KnobIPtr cornerPinKnob = internalDownscaleKnob(tracker, kTransformTypeCornerPin);
        ASSERT_TRUE(transformKnob && cornerPinKnob) << what << ": an internal node has no " << _pluginParam;
        EXPECT_EQ( transformKnob->typeName(), trackerKnob->typeName() ) << what << ": the Tracker's parameter is not the plug-ins'";
        EXPECT_EQ( expected, downscaleValue(trackerKnob) ) << what << ": the Tracker";
        EXPECT_EQ( expected, downscaleValue(transformKnob) ) << what << ": the internal Transform";
        EXPECT_EQ( expected, downscaleValue(cornerPinKnob) ) << what << ": the internal CornerPin";
    }

    NatronTest::ProjectResetScope _projectReset;
    NatronTest::NodeScope _nodes;
    std::string _pluginParam; // the parameter of the Transform plug-in: kParamDownscaleFiltering or kParamPrefilter
    bool _pluginHasChoice = false; // _pluginParam is the Downscale Filtering choice
    int _pluginDefault = kDownscaleSupersampling; // its default (Exact in Transform 1.1)
    std::vector<int> _pluginValues; // the values it can take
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

// A new Tracker (Tracker 2) has the Downscale Filtering of the plug-ins (the choice, or the Boolean of older versions), and it
// controls its internal Transform and CornerPin
TEST_F(TransformDownscaleFilteringTest, NewTrackerControlsTheInternalNodes)
{
    if ( skippedWithoutDownscaleFiltering({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }) ) {
        return;
    }
    NodePtr tracker = _nodes.create(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( bool( downscaleKnob(tracker) ) ) << "the Tracker has no " << _pluginParam;
    expectTrackerDownscale(tracker, _pluginDefault, "new Tracker");
    for (int value : _pluginValues) {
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
    for (int value : _pluginValues) {
        SCOPED_TRACE(value);
        setDownscaleValue(downscaleKnob(tracker), value);
        NodeSerializationPtr serialization = std::make_shared<NodeSerialization>(tracker);
        expectTrackerDownscale( loadTracker( serialization, "Copy" + std::to_string(value) ), value, "copy" );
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
        for (int value : _pluginValues) {
            SCOPED_TRACE( std::string(f.fileName) + ", " + std::to_string(value) );
            project->resetProject();
            {
                NodePtr tracker = NatronTest::createNode(PLUGINID_NATRON_TRACKER);
                ASSERT_TRUE( bool(tracker) );
                tracker->setScriptName("DownscaleTracker");
                ASSERT_TRUE( bool( downscaleKnob(tracker) ) ) << "the Tracker has no " << _pluginParam;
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

// A Tracker or a Transform node saved with Prefilter Downscaling (by a 2.6 development version) gets Downscale
// Filtering Exact if it was on, Supersampling if it was off
TEST_F(TransformDownscaleFilteringTest, PrefilterDownscalingLoadsAsTheChoice)
{
    if ( skippedWithoutDownscaleFiltering({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }) ) {
        return;
    }
    if (!_pluginHasChoice) {
        NatronTest::skip("the Transform plug-in has Prefilter Downscaling, not Downscale Filtering (needs a later openfx-misc)");

        return;
    }
    for (const char* pluginID : { PLUGINID_NATRON_TRACKER, PLUGINID_OFX_TRANSFORM }) {
        for (bool on : { false, true }) {
            SCOPED_TRACE( std::string(pluginID) + (on ? ", on" : ", off") );
            NodePtr node = _nodes.create(pluginID);
            ASSERT_TRUE( bool( downscaleKnob(node) ) );
            // a value other than the default, so that it is saved
            setDownscaleValue(downscaleKnob(node), on ? kDownscaleFeline : kDownscaleSupersampling);
            NodeSerializationPtr saved = saveAndLoadNode(NodeSerialization(node), [on](std::string* xml) {
                return asSavedWithTheBoolean(xml, kParamDownscaleFiltering, kParamPrefilter, on ? 1 : 0);
            });
            ASSERT_TRUE( bool(saved) ) << "no " kParamDownscaleFiltering " in the saved node";
            ASSERT_TRUE( saved->hasKnob(kParamPrefilter) );
            NodePtr loaded = loadNode(pluginID, saved, on ? "SavedOn" : "SavedOff");
            ASSERT_TRUE( bool(loaded) );
            const int expected = on ? kDownscaleExact : kDownscaleSupersampling;
            if (pluginID == std::string(PLUGINID_NATRON_TRACKER)) {
                expectTrackerDownscale(loaded, expected, "loaded");
            } else {
                EXPECT_EQ( expected, downscaleValue( downscaleKnob(loaded) ) ) << "loaded";
            }
            // The option is the active one: a Python project saves the choices by option ID
            KnobChoicePtr loadedChoice = std::dynamic_pointer_cast<KnobChoice>( downscaleKnob(loaded) );
            ASSERT_TRUE( bool(loadedChoice) );
            EXPECT_EQ( on ? "exact" : "supersampling", loadedChoice->getActiveEntry().id );
        }

        // Animated: on at frame 1, off at frame 10 (the keys of the Choice are the Boolean's 0 and 1)
        SCOPED_TRACE( std::string(pluginID) + ", animated" );
        NodePtr node = _nodes.create(pluginID);
        KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>( downscaleKnob(node) );
        ASSERT_TRUE( bool(choice) );
        choice->setValueAtTime(1, kDownscaleExact, ViewSpec::all(), 0);
        choice->setValueAtTime(10, kDownscaleSupersampling, ViewSpec::all(), 0);
        NodeSerializationPtr saved = saveAndLoadNode(NodeSerialization(node), [](std::string* xml) {
            return asSavedWithTheBoolean(xml, kParamDownscaleFiltering, kParamPrefilter);
        });
        ASSERT_TRUE( saved && saved->hasKnob(kParamPrefilter) );
        NodePtr loaded = loadNode(pluginID, saved, "SavedAnimated");
        ASSERT_TRUE( bool(loaded) );
        std::vector<KnobIPtr> knobs = { downscaleKnob(loaded) };
        if (pluginID == std::string(PLUGINID_NATRON_TRACKER)) {
            knobs.push_back( internalDownscaleKnob(loaded, kTransformTypeTransform) );
            knobs.push_back( internalDownscaleKnob(loaded, kTransformTypeCornerPin) );
        }
        for (const KnobIPtr& k : knobs) {
            KnobChoicePtr c = std::dynamic_pointer_cast<KnobChoice>(k);
            ASSERT_TRUE( bool(c) );
            EXPECT_EQ( kDownscaleExact, c->getValueAtTime(1) ) << "frame 1";
            EXPECT_EQ( kDownscaleSupersampling, c->getValueAtTime(10) ) << "frame 10";
        }
    }
}

// Projects saved by a 2.6 development version, as .ntp or as Python, with Prefilter Downscaling: a Tracker animated
// on at frame 1 and off at frame 10, a Transform node with an expression (on after frame 5), another one off, and a
// Clone stroke off. Each gets Downscale Filtering with the same values, the animation and the expression.
TEST_F(TransformDownscaleFilteringTest, PrefilterDownscalingInSavedProjects)
{
    if ( skippedWithoutDownscaleFiltering({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN, PLUGINID_OFX_TIMEOFFSET, PLUGINID_OFX_FRAMEHOLD, PLUGINID_OFX_MERGE }) ) {
        return;
    }
    if (!_pluginHasChoice) {
        NatronTest::skip("the Transform plug-in has Prefilter Downscaling, not Downscale Filtering (needs a later openfx-misc)");

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const char* expression = "1 if frame > 5 else 0";
    for (ProjectFileFormatEnum format : { eProjectFileFormatText, eProjectFileFormatPython }) {
        const bool python = (format == eProjectFileFormatPython);
        const QString fileName = QString::fromUtf8(python ? "Prefilter.py" : "Prefilter.ntp");
        SCOPED_TRACE( fileName.toStdString() );
        project->resetProject();
        std::string strokeName;
        {
            NodePtr tracker = NatronTest::createNode(PLUGINID_NATRON_TRACKER);
            NodePtr linked = NatronTest::createNode(PLUGINID_OFX_TRANSFORM);
            NodePtr off = NatronTest::createNode(PLUGINID_OFX_TRANSFORM);
            NodePtr rotoPaint = NatronTest::createNode(PLUGINID_NATRON_ROTOPAINT);
            ASSERT_TRUE( tracker && linked && off && rotoPaint && rotoPaint->getRotoContext() );
            tracker->setScriptName("PrefilterTracker");
            linked->setScriptName("PrefilterExpression");
            off->setScriptName("PrefilterOff");
            rotoPaint->setScriptName("PrefilterRotoPaint");
            KnobChoicePtr trackerChoice = std::dynamic_pointer_cast<KnobChoice>( downscaleKnob(tracker) );
            KnobChoicePtr linkedChoice = std::dynamic_pointer_cast<KnobChoice>( downscaleKnob(linked) );
            KnobChoicePtr offChoice = std::dynamic_pointer_cast<KnobChoice>( downscaleKnob(off) );
            ASSERT_TRUE(trackerChoice && linkedChoice && offChoice);
            trackerChoice->setValueAtTime(1, kDownscaleExact, ViewSpec::all(), 0);
            trackerChoice->setValueAtTime(10, kDownscaleSupersampling, ViewSpec::all(), 0);
            linkedChoice->setExpression(0, expression, false, false);
            offChoice->setValue(kDownscaleSupersampling);
            RotoStrokeItemPtr stroke = rotoPaint->getRotoContext()->makeStroke(eRotoStrokeTypeClone, "PrefilterStroke", false);
            ASSERT_TRUE( bool(stroke) );
            strokeName = stroke->getScriptName();
            stroke->addStroke( { RotoPoint(10, 10, 1, 0), RotoPoint(20, 20, 1, 0.1), RotoPoint(30, 10, 1, 0.2) } );
            KnobChoicePtr strokeChoice = std::dynamic_pointer_cast<KnobChoice>( strokeKnob(stroke, kRotoBrushDownscaleFilteringParam) );
            ASSERT_TRUE( bool(strokeChoice) );
            strokeChoice->setValue(kDownscaleSupersampling);
        }
        QString savedPath;
        ASSERT_TRUE( project->saveProject(dir, fileName, &savedPath, format) );
        // as saved with the Booleans
        std::string text;
        {
            QFile f(dir + fileName);
            ASSERT_TRUE( f.open(QIODevice::ReadOnly) );
            text = f.readAll().toStdString();
        }
        if (python) {
            // the three nodes, and the expression, set after all nodes are created
            EXPECT_EQ( 4, pythonAsSavedWithTheBoolean(&text, kParamDownscaleFiltering, kParamPrefilter) ) << text;
            EXPECT_EQ( 1, pythonAsSavedWithTheBoolean(&text, kRotoBrushDownscaleFilteringParam, kRotoBrushPrefilterParam) ) << text;
        } else {
            int n = 0;
            while ( asSavedWithTheBoolean(&text, kParamDownscaleFiltering, kParamPrefilter) ) {
                ++n;
            }
            EXPECT_EQ(3, n);
            EXPECT_TRUE( asSavedWithTheBoolean(&text, kRotoBrushDownscaleFilteringParam, kRotoBrushPrefilterParam) );
        }
        {
            QFile f(dir + fileName);
            ASSERT_TRUE( f.open(QIODevice::WriteOnly | QIODevice::Truncate) );
            f.write( text.c_str(), (qint64)text.size() );
        }
        appPTR->clearErrorLog_mt_safe();
        ASSERT_TRUE( project->loadProject(dir, fileName) );
        // no "Could not find a parameter named prefilter" (the expression)
        {
            std::list<LogEntry> log;
            appPTR->getErrorLog_mt_safe(&log);
            for (const LogEntry& e : log) {
                EXPECT_FALSE( e.message.contains( QString::fromUtf8(kParamPrefilter) ) || e.message.contains( QString::fromUtf8(kRotoBrushPrefilterParam) ) ) << e.message.toStdString();
            }
        }

        NodePtr tracker = project->getNodeByName("PrefilterTracker");
        ASSERT_TRUE( bool(tracker) );
        for (const KnobIPtr& k : { downscaleKnob(tracker), internalDownscaleKnob(tracker, kTransformTypeTransform),
                                   internalDownscaleKnob(tracker, kTransformTypeCornerPin) }) {
            KnobChoicePtr c = std::dynamic_pointer_cast<KnobChoice>(k);
            ASSERT_TRUE( bool(c) );
            EXPECT_EQ( kDownscaleExact, c->getValueAtTime(1) ) << "the Tracker, frame 1";
            EXPECT_EQ( kDownscaleSupersampling, c->getValueAtTime(10) ) << "the Tracker, frame 10";
        }
        NodePtr linked = project->getNodeByName("PrefilterExpression");
        ASSERT_TRUE( bool(linked) );
        KnobChoicePtr linkedChoice = std::dynamic_pointer_cast<KnobChoice>( downscaleKnob(linked) );
        ASSERT_TRUE( bool(linkedChoice) );
        EXPECT_EQ( expression, linkedChoice->getExpression(0) ) << "the expression";
        EXPECT_EQ( kDownscaleSupersampling, linkedChoice->getValueAtTime(1) ) << "the expression, frame 1";
        EXPECT_EQ( kDownscaleExact, linkedChoice->getValueAtTime(10) ) << "the expression, frame 10";
        NodePtr off = project->getNodeByName("PrefilterOff");
        ASSERT_TRUE( bool(off) );
        EXPECT_EQ( kDownscaleSupersampling, downscaleValue( downscaleKnob(off) ) ) << "off";
        KnobChoicePtr offChoice = std::dynamic_pointer_cast<KnobChoice>( downscaleKnob(off) );
        ASSERT_TRUE( bool(offChoice) );
        EXPECT_EQ( "supersampling", offChoice->getActiveEntry().id );
        NodePtr rotoPaint = project->getNodeByName("PrefilterRotoPaint");
        ASSERT_TRUE( rotoPaint && rotoPaint->getRotoContext() );
        RotoStrokeItemPtr stroke = std::dynamic_pointer_cast<RotoStrokeItem>( rotoPaint->getRotoContext()->getItemByName(strokeName) );
        ASSERT_TRUE( bool(stroke) ) << "no stroke " << strokeName;
        EXPECT_EQ( kDownscaleSupersampling, downscaleValue( strokeKnob(stroke, kRotoBrushDownscaleFilteringParam) ) ) << "the stroke";
        EXPECT_EQ( kDownscaleSupersampling, downscaleValue( downscaleKnob( stroke->getEffectNode() ) ) ) << "the stroke's Transform";
    }
}

// A new Clone or Reveal stroke has Downscale Filtering Exact, as the Transform plug-in, and copies it to its
// Transform node (as a Boolean, on unless Supersampling, with older plug-ins); it is saved. A stroke saved without it (by Natron
// 2.5) gets Exact too, and one saved with Prefilter Downscaling (by a 2.6 development version) gets Exact if it was on,
// Supersampling if it was off.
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
        EXPECT_EQ( kDownscaleExact, strokeDownscale->getValue() ) << "new stroke";
        EXPECT_EQ( kDownscaleExact, downscaleValue(transformDownscale) ) << "new stroke: its Transform";

        for (int value : { kDownscaleSupersampling, kDownscaleFeline, kDownscaleRows, kDownscaleNone, kDownscaleExact }) {
            strokeDownscale->setValue(value);
            EXPECT_EQ( asShownBy(transformDownscale, value), downscaleValue(transformDownscale) ) << "set to " << value << ": its Transform";
        }

        // The choice of the RotoPaint panel drives the selected stroke, which drives its Transform
        KnobChoicePtr panelDownscale = std::dynamic_pointer_cast<KnobChoice>( rotoPaint->getKnobByName(kRotoBrushDownscaleFilteringParam) );
        ASSERT_TRUE( bool(panelDownscale) ) << "no " kRotoBrushDownscaleFilteringParam " on the RotoPaint node";
        strokeDownscale->setValue(kDownscaleSupersampling);
        context->select(stroke, RotoItem::eSelectionReasonOther);
        EXPECT_EQ( kDownscaleSupersampling, panelDownscale->getValue() ) << "the panel shows the selected stroke";
        for (int value : { kDownscaleFeline, kDownscaleRows, kDownscaleNone, kDownscaleExact, kDownscaleSupersampling }) {
            panelDownscale->setValue(value);
            EXPECT_EQ( value, strokeDownscale->getValue() ) << "panel set to " << value << ": the stroke";
            EXPECT_EQ( asShownBy(transformDownscale, value), downscaleValue(transformDownscale) ) << "panel set to " << value << ": its Transform";
        }
        context->clearSelection(RotoItem::eSelectionReasonOther);

        for (int value : { kDownscaleSupersampling, kDownscaleExact, kDownscaleFeline, kDownscaleRows, kDownscaleNone }) {
            strokeDownscale->setValue(value);
            RotoStrokeItemPtr loaded = saveAndLoadStroke(stroke);
            ASSERT_TRUE( bool(loaded) );
            EXPECT_EQ( value, downscaleValue( strokeKnob(loaded, kRotoBrushDownscaleFilteringParam) ) ) << "saved and loaded";
            EXPECT_EQ( asShownBy(transformDownscale, value), downscaleValue( downscaleKnob( loaded->getEffectNode() ) ) ) << "saved and loaded: its Transform";
        }

        // As saved by Natron 2.5: no cloneDownscaleFiltering (the loader ignores the parameters it doesn't know). The
        // stroke has it Supersampling, so the loaded stroke shows the default, not the saved value.
        strokeDownscale->setValue(kDownscaleSupersampling);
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

        // As saved by a 2.6 development version: the Prefilter Downscaling Boolean
        for (bool on : { false, true }) {
            // a value other than the default, so that it is saved
            strokeDownscale->setValue(on ? kDownscaleFeline : kDownscaleSupersampling);
            RotoStrokeItemPtr dev = saveAndLoadStroke(stroke, [on](std::string* xml) {
                return asSavedWithTheBoolean(xml, kRotoBrushDownscaleFilteringParam, kRotoBrushPrefilterParam, on ? 1 : 0);
            });
            ASSERT_TRUE( bool(dev) ) << "no " kRotoBrushDownscaleFilteringParam " in the saved stroke";
            const int expected = on ? kDownscaleExact : kDownscaleSupersampling;
            EXPECT_EQ( expected, downscaleValue( strokeKnob(dev, kRotoBrushDownscaleFilteringParam) ) ) << "saved with Prefilter Downscaling " << on;
            EXPECT_EQ( expected, downscaleValue( downscaleKnob( dev->getEffectNode() ) ) ) << "saved with Prefilter Downscaling " << on << ": its Transform";
        }
    }
}

// The Downscale Filtering of the strokes and of the RotoPaint panel has all the options of the Transform plug-in
// (Supersampling, Exact, Feline, Rows, None), in its order: a stroke's Transform node gets the index, so each index must
// be the same option in both. It needs openfx-misc with openfx-supportext#383 (openfx-misc 5acc0d81d or later), and
// fails, on purpose, with an older plug-in that has the choice: its option 0 is Off ("off"), and it has no None.
TEST_F(TransformDownscaleFilteringTest, StrokesHaveThePluginOptions)
{
    if ( skippedWithoutDownscaleFiltering({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_TIMEOFFSET, PLUGINID_OFX_FRAMEHOLD, PLUGINID_OFX_MERGE }) ) {
        return;
    }
    NodePtr rotoPaint = _nodes.create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( rotoPaint && rotoPaint->getRotoContext() );
    RotoStrokeItemPtr stroke = rotoPaint->getRotoContext()->makeStroke(eRotoStrokeTypeClone, "Stroke", false);
    ASSERT_TRUE( bool(stroke) );
    const std::vector<std::string> expected( std::begin(kDownscaleIds), std::end(kDownscaleIds) );
    for (const KnobIPtr& knob : { strokeKnob(stroke, kRotoBrushDownscaleFilteringParam), rotoPaint->getKnobByName(kRotoBrushDownscaleFilteringParam) }) {
        KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>(knob);
        ASSERT_TRUE( bool(choice) );
        SCOPED_TRACE( choice->getHolder() == rotoPaint->getEffectInstance().get() ? "the RotoPaint panel" : "the stroke" );
        std::vector<std::string> ids;
        for (const ChoiceOption& option : choice->getEntries_mt_safe()) {
            ids.push_back(option.id);
        }
        EXPECT_EQ(expected, ids);
    }
    if (_pluginHasChoice) {
        ASSERT_LE( _pluginEntries.size(), expected.size() ) << "the Transform plug-in has an option that the strokes lack";
        for (std::size_t i = 0; i < _pluginEntries.size(); ++i) {
            EXPECT_EQ(expected[i], _pluginEntries[i].id) << "option " << i << " of the Transform plug-in";
        }
    }
}
