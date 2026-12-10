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

// Regression tests for https://github.com/NatronGitHub/Natron/issues/1290
// ("Animated string params: keyframe values shift when other keys are added, deleted or moved").
//
// The value of a string keyframe used to be the index of the keyframe in the sorted list of strings, computed
// when the keyframe was set: adding, removing or moving another keyframe changed the string read by the
// following keyframes.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_OFF
// clang-format off
GCC_DIAG_OFF(unused-parameter)
GCC_DIAG_OFF(sign-compare)
#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>
#include <boost/serialization/list.hpp>
#include <boost/serialization/map.hpp>
#include <boost/serialization/string.hpp>
#include <boost/serialization/vector.hpp>
#include <boost/serialization/version.hpp>
GCC_DIAG_ON(sign-compare)
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_ON
GCC_DIAG_ON(unused-parameter)
// clang-format on

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Curve.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobSerialization.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/Transform.h"
#include "Engine/ViewIdx.h"

NATRON_NAMESPACE_USING

class KnobStringAnimationTest
    : public testing::Test
{
protected:

    virtual void SetUp() OVERRIDE FINAL
    {
        AppInstancePtr app = appPTR->getTopLevelInstance();
        ASSERT_TRUE( bool(app) );
        // Dot is a built-in node: no OpenFX plug-in is needed.
        CreateNodeArgs args( PLUGINID_NATRON_DOT, app->getProject() );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        _node = app->createNode(args);
        ASSERT_TRUE( bool(_node) );
        _knob = createStringKnob("str");
    }

    virtual void TearDown() OVERRIDE FINAL
    {
        _knob.reset();
        if (_node) {
            _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        }
        _node.reset();
    }

    KnobStringPtr createStringKnob(const std::string& name)
    {
        KnobStringPtr knob = AppManager::createKnob<KnobString>(_node->getEffectInstance().get(), name, 1);
        knob->setName(name);
        EXPECT_TRUE( knob->isAnimationEnabled() );

        return knob;
    }

    static KnobHelper::ValueChangedReturnCodeEnum setKey(const KnobStringPtr& knob,
                                                         double time,
                                                         const std::string& v)
    {
        KeyFrame k;

        return knob->setValueAtTime(time, v, ViewSpec::all(), 0, eValueChangedReasonNatronInternalEdited, &k);
    }

    static std::string at(const KnobStringPtr& knob,
                          double time)
    {
        return knob->getValueAtTime(time, 0, ViewIdx(0), false /*clamp*/, true /*byPassMaster*/);
    }

    static int keyCount(const KnobStringPtr& knob)
    {
        return knob->getCurve(ViewIdx(0), 0, true /*byPassMaster*/)->getKeyFramesCount();
    }

    static void deleteKey(const KnobStringPtr& knob,
                          double time)
    {
        static_cast<KnobI*>( knob.get() )->deleteValueAtTime(eCurveChangeReasonInternal, time, ViewSpec::all(), 0, false);
    }

    NodePtr _node;
    KnobStringPtr _knob;
};

// First repro of the issue: keys a@0 and c@10, then insert b@5: t=10 read "b".
TEST_F(KnobStringAnimationTest, InsertKeyBetweenKeys)
{
    setKey(_knob, 0., "a");
    setKey(_knob, 10., "c");
    EXPECT_EQ( KnobHelper::eValueChangedReturnCodeKeyframeAdded, setKey(_knob, 5., "b") );
    ASSERT_EQ( 3, keyCount(_knob) );
    EXPECT_EQ( "a", at(_knob, -5.) );
    EXPECT_EQ( "a", at(_knob, 0.) );
    EXPECT_EQ( "a", at(_knob, 4.) );
    EXPECT_EQ( "b", at(_knob, 5.) );
    EXPECT_EQ( "b", at(_knob, 7.) );
    EXPECT_EQ( "c", at(_knob, 10.) );
    EXPECT_EQ( "c", at(_knob, 20.) );

    // a key before all the others
    setKey(_knob, -10., "z");
    EXPECT_EQ( "z", at(_knob, -10.) );
    EXPECT_EQ( "a", at(_knob, 0.) );
    EXPECT_EQ( "b", at(_knob, 5.) );
    EXPECT_EQ( "c", at(_knob, 10.) );

    // keyframe values by index
    bool ok = false;
    EXPECT_EQ( "z", _knob->getKeyFrameValueByIndex(ViewIdx(0), 0, 0, &ok) );
    EXPECT_TRUE(ok);
    EXPECT_EQ( "b", _knob->getKeyFrameValueByIndex(ViewIdx(0), 0, 2, &ok) );
    EXPECT_TRUE(ok);
    EXPECT_EQ( "c", _knob->getKeyFrameValueByIndex(ViewIdx(0), 0, 3, &ok) );
    EXPECT_TRUE(ok);
}

// Second repro of the issue: keys a@0, b@5, c@10, d@15, then delete the key at 5: t=10 read "d".
TEST_F(KnobStringAnimationTest, DeleteKey)
{
    setKey(_knob, 0., "a");
    setKey(_knob, 5., "b");
    setKey(_knob, 10., "c");
    setKey(_knob, 15., "d");
    deleteKey(_knob, 5.);
    ASSERT_EQ( 3, keyCount(_knob) );
    EXPECT_EQ( "a", at(_knob, 0.) );
    EXPECT_EQ( "a", at(_knob, 5.) );
    EXPECT_EQ( "c", at(_knob, 10.) );
    EXPECT_EQ( "d", at(_knob, 15.) );

    deleteKey(_knob, 0.);
    EXPECT_EQ( "c", at(_knob, 0.) );
    EXPECT_EQ( "c", at(_knob, 10.) );
    EXPECT_EQ( "d", at(_knob, 15.) );
}

// Third repro of the issue: editing at t=5 on {0:x2, 10:x4} gave {0:x2, 5:x3, 10:x3}.
TEST_F(KnobStringAnimationTest, ColorspaceMenuEdit)
{
    setKey(_knob, 0., "x2");
    setKey(_knob, 10., "x4");
    setKey(_knob, 5., "x3");
    EXPECT_EQ( "x2", at(_knob, 0.) );
    EXPECT_EQ( "x3", at(_knob, 5.) );
    EXPECT_EQ( "x4", at(_knob, 10.) );
}

// Re-setting an existing key with a different string is a modification: it was reported as "nothing changed"
// when the index of the key did not change.
TEST_F(KnobStringAnimationTest, OverwriteKey)
{
    {
        KnobStringPtr single = createStringKnob("single");
        EXPECT_EQ( KnobHelper::eValueChangedReturnCodeKeyframeAdded, setKey(single, 0., "a") );
        EXPECT_EQ( KnobHelper::eValueChangedReturnCodeKeyframeModified, setKey(single, 0., "b") );
        EXPECT_EQ( "b", at(single, 0.) );
        EXPECT_EQ( KnobHelper::eValueChangedReturnCodeNothingChanged, setKey(single, 0., "b") );
    }

    EXPECT_EQ( KnobHelper::eValueChangedReturnCodeKeyframeAdded, setKey(_knob, 0., "a") );
    EXPECT_EQ( KnobHelper::eValueChangedReturnCodeKeyframeAdded, setKey(_knob, 10., "b") );

    EXPECT_EQ( KnobHelper::eValueChangedReturnCodeKeyframeModified, setKey(_knob, 10., "x") );
    EXPECT_EQ( "x", at(_knob, 10.) );
    EXPECT_EQ( "a", at(_knob, 0.) );
    EXPECT_EQ( KnobHelper::eValueChangedReturnCodeKeyframeModified, setKey(_knob, 0., "y") );
    EXPECT_EQ( "y", at(_knob, 0.) );
    EXPECT_EQ( "x", at(_knob, 10.) );

    // the same string at the same time
    EXPECT_NE( KnobHelper::eValueChangedReturnCodeKeyframeAdded, setKey(_knob, 10., "x") );
    EXPECT_EQ( 2, keyCount(_knob) );
    EXPECT_EQ( "x", at(_knob, 10.) );

    // Undo of a modified key (MultipleKnobEditsUndoCommand) sets the old value back: the key stays.
    EXPECT_EQ( KnobHelper::eValueChangedReturnCodeKeyframeModified, setKey(_knob, 10., "b") );
    EXPECT_EQ( 2, keyCount(_knob) );
    EXPECT_EQ( "b", at(_knob, 10.) );
}

// The values of string keyframes reference strings and are not shown to users: Param.curve() (and the curve
// editor) return the index of the keyframe at or before the time, as before.
TEST_F(KnobStringAnimationTest, CurveValueIsKeyFrameIndex)
{
    // intern other strings first, so that the internal values differ from the indices
    setKey(_knob, 100., "zz");
    setKey(_knob, 101., "yy");
    deleteKey(_knob, 100.);
    deleteKey(_knob, 101.);

    setKey(_knob, 0., "a");
    setKey(_knob, 10., "c");
    setKey(_knob, 5., "b");
    setKey(_knob, 20., "a");
    const double times[] = {-5., 0., 3., 5., 7., 10., 15., 20., 30.};
    const double expected[] = {0., 0., 0., 1., 1., 2., 2., 3., 3.};
    for (int i = 0; i < 9; ++i) {
        EXPECT_EQ( expected[i], _knob->getRawCurveValueAt(times[i], ViewIdx(0), 0) ) << "t=" << times[i];
        EXPECT_EQ( expected[i], _knob->getCurve(ViewIdx(0), 0)->getValueAt(times[i], false) ) << "t=" << times[i];
    }
    KeyFrameSet keys = _knob->getCurve(ViewIdx(0), 0)->getKeyFramesForDisplay_mt_safe();
    ASSERT_EQ( 4U, keys.size() );
    int i = 0;
    for (KeyFrameSet::const_iterator it = keys.begin(); it != keys.end(); ++it, ++i) {
        EXPECT_EQ( (double)i, it->getValue() );
    }

    // a keyframe value that does not reference a string is rejected
    EXPECT_FALSE( _knob->setKeyFrame(KeyFrame(7., 1e9), ViewSpec::all(), 0, eValueChangedReasonNatronInternalEdited) );
    EXPECT_FALSE( _knob->setKeyFrame(KeyFrame(7., -1.), ViewSpec::all(), 0, eValueChangedReasonNatronInternalEdited) );
    EXPECT_EQ( 4, keyCount(_knob) );
}

// Undo/redo and copy/paste re-add keyframes with their value: a keyframe value must not depend on the other
// keyframes of the curve, nor on the knob.
TEST_F(KnobStringAnimationTest, ReAddKeyFrame)
{
    setKey(_knob, 0., "a");
    setKey(_knob, 5., "b");
    setKey(_knob, 10., "c");
    KeyFrame removed;
    ASSERT_TRUE( _knob->getCurve(ViewIdx(0), 0)->getKeyFrameWithTime(5., &removed) );
    deleteKey(_knob, 5.);
    setKey(_knob, 2., "d");
    EXPECT_EQ( "c", at(_knob, 10.) );

    // undo of the removal
    EXPECT_TRUE( _knob->setKeyFrame(removed, ViewSpec::all(), 0, eValueChangedReasonNatronInternalEdited) );
    EXPECT_EQ( "a", at(_knob, 0.) );
    EXPECT_EQ( "d", at(_knob, 2.) );
    EXPECT_EQ( "b", at(_knob, 5.) );
    EXPECT_EQ( "c", at(_knob, 10.) );

    // paste into another knob
    KnobStringPtr other = createStringKnob("other");
    setKey(other, 0., "o");
    EXPECT_TRUE( other->setKeyFrame(removed, ViewSpec::all(), 0, eValueChangedReasonNatronInternalEdited) );
    EXPECT_EQ( "o", at(other, 0.) );
    EXPECT_EQ( "b", at(other, 5.) );
}

// moveValueAtTimeInternal() passed the time where the index should go.
TEST_F(KnobStringAnimationTest, MoveKey)
{
    setKey(_knob, 0., "a");
    setKey(_knob, 5., "b");
    setKey(_knob, 10., "c");

    KeyFrame newKey;
    ASSERT_TRUE( _knob->moveValueAtTime(eCurveChangeReasonInternal, 5., ViewSpec::all(), 0, 3., 0., &newKey) );
    EXPECT_EQ( 8., newKey.getTime() );
    EXPECT_EQ( "a", at(_knob, 5.) );
    EXPECT_EQ( "b", at(_knob, 8.) );
    EXPECT_EQ( "c", at(_knob, 10.) );

    // move past another keyframe
    ASSERT_TRUE( _knob->moveValueAtTime(eCurveChangeReasonInternal, 8., ViewSpec::all(), 0, 7., 0., &newKey) );
    EXPECT_EQ( "a", at(_knob, 8.) );
    EXPECT_EQ( "c", at(_knob, 10.) );
    EXPECT_EQ( "b", at(_knob, 15.) );

    // move the first keyframe
    ASSERT_TRUE( _knob->moveValueAtTime(eCurveChangeReasonInternal, 0., ViewSpec::all(), 0, 12., 0., &newKey) );
    EXPECT_EQ( "c", at(_knob, 10.) );
    EXPECT_EQ( "a", at(_knob, 12.) );
    EXPECT_EQ( "b", at(_knob, 15.) );
}

// Transforming keyframes (e.g. in the dope sheet) moves them in time: the string must follow, and the
// Y part of the transform must not change it.
TEST_F(KnobStringAnimationTest, TransformKeys)
{
    setKey(_knob, 0., "a");
    setKey(_knob, 5., "b");
    setKey(_knob, 10., "c");

    std::vector<KeyFrame> keys;
    KeyFrameSet set = _knob->getCurve(ViewIdx(0), 0)->getKeyFrames_mt_safe();
    keys.assign( set.begin(), set.end() );
    // translate time by 3, scale value by 2
    Transform::Matrix3x3 m(1., 0., 3.,
                           0., 2., 0.,
                           0., 0., 1.);
    ASSERT_TRUE( _knob->transformValuesAtTime(eCurveChangeReasonInternal, ViewSpec::all(), 0, m, &keys) );
    ASSERT_EQ( 3, keyCount(_knob) );
    EXPECT_EQ( "a", at(_knob, 3.) );
    EXPECT_EQ( "a", at(_knob, 5.) );
    EXPECT_EQ( "b", at(_knob, 8.) );
    EXPECT_EQ( "b", at(_knob, 10.) );
    EXPECT_EQ( "c", at(_knob, 13.) );
}

TEST_F(KnobStringAnimationTest, CloneAndLink)
{
    setKey(_knob, 0., "a");
    setKey(_knob, 5., "b");
    setKey(_knob, 10., "c");

    KnobStringPtr other = createStringKnob("other");
    setKey(other, 3., "o");
    static_cast<KnobI*>( other.get() )->clone( _knob.get() );
    EXPECT_EQ( 3, keyCount(other) );
    EXPECT_EQ( "a", at(other, 3.) );
    EXPECT_EQ( "b", at(other, 5.) );
    EXPECT_EQ( "c", at(other, 10.) );

    // copy with an offset, as OFX paramCopy does
    KnobStringPtr shifted = createStringKnob("shifted");
    RangeD range = {5., 10.};
    static_cast<KnobI*>( shifted.get() )->clone(_knob.get(), 100., &range);
    EXPECT_EQ( 2, keyCount(shifted) );
    EXPECT_EQ( "b", at(shifted, 105.) );
    EXPECT_EQ( "c", at(shifted, 110.) );

    // editing the source does not change the copy
    setKey(_knob, 7., "d");
    deleteKey(_knob, 5.);
    EXPECT_EQ( "b", at(other, 5.) );
    EXPECT_EQ( "b", at(other, 7.) );
    EXPECT_EQ( "c", at(other, 10.) );

    // a linked knob reads the keyframes of its master
    KnobStringPtr slave = createStringKnob("slave");
    ASSERT_TRUE( slave->slaveTo(0, _knob, 0) );
    EXPECT_EQ( "a", slave->getValueAtTime(5., 0) );
    EXPECT_EQ( "d", slave->getValueAtTime(7., 0) );
    setKey(_knob, 3., "e");
    EXPECT_EQ( "e", slave->getValueAtTime(5., 0) );
    EXPECT_EQ( "c", slave->getValueAtTime(10., 0) );
    slave->unSlave(0, true /*copyState*/);
    EXPECT_EQ( "e", at(slave, 5.) );
    EXPECT_EQ( "d", at(slave, 7.) );
    EXPECT_EQ( "c", at(slave, 10.) );
}

// Save the knob as in a project and load it in a new knob.
static KnobIPtr
roundTrip(const KnobIPtr& knob)
{
    std::stringstream ss;
    {
        KnobSerialization s(knob);
        boost::archive::xml_oarchive oArchive(ss);
        oArchive << boost::serialization::make_nvp("Knob", s);
    }
    KnobSerialization loaded;
    {
        boost::archive::xml_iarchive iArchive(ss);
        iArchive >> boost::serialization::make_nvp("Knob", loaded);
    }

    return loaded.getKnob();
}

TEST_F(KnobStringAnimationTest, SerializationRoundTrip)
{
    setKey(_knob, 0., "a");
    setKey(_knob, 10., "c");
    setKey(_knob, 5., "b");
    setKey(_knob, 20., "a");

    // Projects store the index of each keyframe in the curve, which older versions of Natron read.
    {
        Curve c;
        _knob->getCurveForSerialization(0, &c);
        KeyFrameSet keys = c.getKeyFrames_mt_safe();
        ASSERT_EQ( 4U, keys.size() );
        int i = 0;
        for (KeyFrameSet::const_iterator it = keys.begin(); it != keys.end(); ++it, ++i) {
            EXPECT_EQ( (double)i, it->getValue() );
        }
        KeyframeStrings strings;
        _knob->saveAnimation(&strings);
        const KeyframeStrings expected = { { { 0., "a" }, { 5., "b" }, { 10., "c" }, { 20., "a" } } };
        EXPECT_EQ(expected, strings);
    }

    KnobStringPtr loaded = std::dynamic_pointer_cast<KnobString>( roundTrip(_knob) );
    ASSERT_TRUE( bool(loaded) );
    EXPECT_EQ( 4, keyCount(loaded) );
    EXPECT_EQ( "a", at(loaded, 0.) );
    EXPECT_EQ( "b", at(loaded, 5.) );
    EXPECT_EQ( "c", at(loaded, 10.) );
    EXPECT_EQ( "c", at(loaded, 15.) );
    EXPECT_EQ( "a", at(loaded, 20.) );
}

// A project saved by an older version of Natron after inserting b@5 between a@0 and c@10: the curve values are the
// indices computed when each key was set (0, 1, 1), the strings are saved by time.
TEST_F(KnobStringAnimationTest, LoadOldProjectWithStaleIndices)
{
    KeyFrameSet keys;
    keys.insert( KeyFrame(0., 0.) );
    keys.insert( KeyFrame(5., 1.) );
    keys.insert( KeyFrame(10., 1.) );
    _knob->getCurve(ViewIdx(0), 0)->setKeyframes(keys, false);
    std::map<int, std::string> strings;
    strings[0] = "a";
    strings[5] = "b";
    strings[10] = "c";
    _knob->loadLegacyAnimation(strings);
    EXPECT_EQ( "a", at(_knob, 0.) );
    EXPECT_EQ( "b", at(_knob, 5.) );
    EXPECT_EQ( "c", at(_knob, 10.) );

    // keyframe times are saved as integers
    KnobStringPtr fractional = createStringKnob("fractional");
    keys.clear();
    keys.insert( KeyFrame(0., 0.) );
    keys.insert( KeyFrame(2.5, 1.) );
    fractional->getCurve(ViewIdx(0), 0)->setKeyframes(keys, false);
    strings.clear();
    strings[0] = "a";
    strings[2] = "b";
    fractional->loadLegacyAnimation(strings);
    EXPECT_EQ( "a", at(fractional, 2.) );
    EXPECT_EQ( "b", at(fractional, 2.5) );
    EXPECT_EQ( "b", at(fractional, 3.) );
}

// A project saves the string of each keyframe at its exact time ("KeyframeStrings"): keyframes at fractional times, and
// several keyframes within one frame, keep their strings. Before, the times were saved as integers: the keyframe at
// 2.75 got the string of 2.5, and the one at 7.5 the string of 7.
TEST_F(KnobStringAnimationTest, ExactTimesRoundTrip)
{
    setKey(_knob, 0., "a");
    setKey(_knob, 2.5, "b");
    setKey(_knob, 2.75, "c");
    setKey(_knob, 7., "d");
    setKey(_knob, 7.5, "e");
    setKey(_knob, -1.25, "f");

    // one map per dimension, without the class information of Boost (KnobSerialization.h)
    std::stringstream ss;
    {
        KnobSerialization s(_knob);
        boost::archive::xml_oarchive oArchive(ss);
        oArchive << boost::serialization::make_nvp("Knob", s);
    }
    const std::string xml = ss.str();
    EXPECT_EQ( std::string::npos, xml.find("StringsAnimation") ) << xml;
    const std::size_t begin = xml.find("<KeyframeStrings>");
    const std::size_t end = xml.find("</KeyframeStrings>");
    ASSERT_TRUE( (begin != std::string::npos) && (end != std::string::npos) ) << xml;
    EXPECT_EQ( std::string::npos, xml.substr(begin, end - begin).find("class_id") ) << xml;
    EXPECT_NE( std::string::npos, xml.find("<second>c</second>", begin) ) << xml;

    KnobStringPtr loaded = std::dynamic_pointer_cast<KnobString>( roundTrip(_knob) );
    ASSERT_TRUE( bool(loaded) );
    EXPECT_EQ( 6, keyCount(loaded) );
    const std::pair<double, const char*> values[] = {
        { -1.25, "f" }, { 0., "a" }, { 2.5, "b" }, { 2.6, "b" }, { 2.75, "c" }, { 7., "d" }, { 7.5, "e" }, { 9., "e" }
    };
    for (const auto& v : values) {
        EXPECT_EQ( std::string(v.second), at(loaded, v.first) ) << "frame " << v.first;
    }
}

// The curve editor keeps the real keyframes in its selection (CurveGui::getKeyFrames()) and only shows their
// index (CurveGui::getKeyFramesForDisplay()). Deleting a selected keyframe and undoing it (RemoveKeysCommand ->
// KnobGui::setKeyframes() -> onKeyFrameSet()) must restore its string. It gave "c" when the selection held indices.
TEST_F(KnobStringAnimationTest, CurveEditorDeleteUndo)
{
    // intern other strings first, so that the internal values differ from the indices
    setKey(_knob, 100., "zz");
    setKey(_knob, 101., "yy");
    setKey(_knob, 102., "xx");
    deleteKey(_knob, 100.);
    deleteKey(_knob, 101.);
    deleteKey(_knob, 102.);
    setKey(_knob, 0., "a");
    setKey(_knob, 5., "b");
    setKey(_knob, 10., "c");
    KeyFrameSet keys = _knob->getCurve(ViewIdx(0), 0)->getKeyFrames_mt_safe();
    KeyFrame selected = *Curve::findWithTime(keys, 5.);
    deleteKey(_knob, 5.);
    EXPECT_TRUE( _knob->onKeyFrameSet(5., ViewSpec::all(), selected, 0) ); // RemoveKeysCommand::undo
    EXPECT_EQ( "a", at(_knob, 0.) );
    EXPECT_EQ( "b", at(_knob, 5.) );
    EXPECT_EQ( "c", at(_knob, 10.) );
}

// Adding a keyframe on a string curve in the curve editor (CurveWidget::addKey()): the displayed y is the
// keyframe index, so the keyframe value is built from the string at that time. Using y gave "c" at t=7.
TEST_F(KnobStringAnimationTest, CurveEditorAddKeyOnCurve)
{
    setKey(_knob, 100., "zz");
    setKey(_knob, 101., "yy");
    setKey(_knob, 102., "xx");
    deleteKey(_knob, 100.);
    deleteKey(_knob, 101.);
    deleteKey(_knob, 102.);
    setKey(_knob, 0., "a");
    setKey(_knob, 5., "b");
    setKey(_knob, 10., "c");
    // the displayed value
    EXPECT_EQ( 1., _knob->getValueAtWithExpression(7., ViewIdx(0), 0) );
    double value;
    _knob->stringToKeyFrameValue( 7., ViewIdx(0), _knob->getValueAtTime(7., 0), &value );
    EXPECT_TRUE( _knob->onKeyFrameSet(7., ViewSpec::all(), KeyFrame(7., value), 0) ); // AddKeysCommand::redo
    EXPECT_EQ( "b", at(_knob, 5.) );
    EXPECT_EQ( "b", at(_knob, 7.) );
    EXPECT_EQ( "c", at(_knob, 10.) );
    EXPECT_EQ( 4, keyCount(_knob) );
}

// The value of a string keyframe references its string: moving a keyframe in y (curve editor drag, or the
// keyframe dialog restoring its original value on Escape) must not change it.
TEST_F(KnobStringAnimationTest, MoveKeyValueIsIgnored)
{
    setKey(_knob, 0., "a");
    setKey(_knob, 10., "b");
    KeyFrame newKey;
    ASSERT_TRUE( _knob->moveValueAtTime(eCurveChangeReasonInternal, 10., ViewSpec::all(), 0, 0., -7., &newKey) );
    EXPECT_EQ( "a", at(_knob, 0.) );
    EXPECT_EQ( "b", at(_knob, 10.) );
    ASSERT_TRUE( _knob->moveValueAtTime(eCurveChangeReasonInternal, 10., ViewSpec::all(), 0, 2., 3., &newKey) );
    EXPECT_EQ( 12., newKey.getTime() );
    EXPECT_EQ( "b", at(_knob, 12.) );
    // CurveEditorUndoRedo sets the time and value of keyframes directly
    CurvePtr curve = _knob->getCurve(ViewIdx(0), 0);
    KeyFrame k = curve->setKeyFrameValueAndTime(14., 1., 1);
    EXPECT_EQ( 14., k.getTime() );
    EXPECT_EQ( "a", at(_knob, 0.) );
    EXPECT_EQ( "b", at(_knob, 14.) );
}

// Ctrl+double-click in the dope sheet adds a keyframe to each pasted dimension with the value of that dimension
// (DSPasteKeysCommand with setValuesFromDestination -> KnobI::onKeyFrameSet()). It used the value of dimension 0.
TEST_F(KnobStringAnimationTest, AddKeyWithValueOfEachDimension)
{
    KnobDoublePtr translate = AppManager::createKnob<KnobDouble>(_node->getEffectInstance().get(), std::string("translate"), 3);
    translate->setName("translate");
    translate->setValue(1., ViewSpec::all(), 0);
    translate->setValue(2., ViewSpec::all(), 1);
    translate->setValueAtTime(0., 3., ViewSpec::all(), 2);
    translate->setValueAtTime(20., 5., ViewSpec::all(), 2);
    for (int i = 0; i < 3; ++i) {
        EXPECT_TRUE( translate->onKeyFrameSet(10., ViewIdx(0), i) );
    }
    EXPECT_EQ( 1., translate->getValueAtTime(10., 0) );
    EXPECT_EQ( 2., translate->getValueAtTime(10., 1) );
    EXPECT_EQ( 4., translate->getValueAtTime(10., 2) );
    for (int i = 0; i < 3; ++i) {
        KeyFrame k;
        ASSERT_TRUE( translate->getCurve(ViewIdx(0), i)->getKeyFrameWithTime(10., &k) );
        EXPECT_EQ( translate->getValueAtTime(10., i), k.getValue() ) << "dimension " << i;
    }

    // a string parameter keeps its string
    setKey(_knob, 0., "a");
    setKey(_knob, 20., "b");
    EXPECT_TRUE( _knob->onKeyFrameSet(10., ViewIdx(0), 0) );
    EXPECT_EQ( 3, keyCount(_knob) );
    EXPECT_EQ( "a", at(_knob, 10.) );
    EXPECT_EQ( "a", at(_knob, 15.) );
    EXPECT_EQ( "b", at(_knob, 20.) );
}
