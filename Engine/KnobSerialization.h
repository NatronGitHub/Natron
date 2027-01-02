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

#ifndef KNOBSERIALIZATION_H
#define KNOBSERIALIZATION_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <functional>
#include <iostream>
#include <map>
#include <stdexcept>
#include <vector>
#include <string>
#include <type_traits>
#include <utility>

#if !defined(SBK_RUN) && !defined(Q_MOC_RUN)
// clang-format off
GCC_DIAG_OFF(unused-parameter)
GCC_DIAG_OFF(sign-compare)
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_OFF
// /opt/local/include/boost/serialization/smart_cast.hpp:254:25: warning: unused parameter 'u' [-Wunused-parameter]
#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>
#include <boost/serialization/level.hpp>
#include <boost/serialization/list.hpp>
#include <boost/serialization/map.hpp>
#include <boost/serialization/vector.hpp>
#include <boost/serialization/split_member.hpp>
#include <boost/serialization/version.hpp>
GCC_DIAG_ON(unused-parameter)
GCC_DIAG_ON(sign-compare)
// clang-format on
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_ON
#endif

#include <ofxImageEffect.h>

#include <SequenceParsing.h>

#include "Engine/Variant.h"
#include "Engine/KnobTypes.h"
#include "Engine/KnobFile.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/CurveSerialization.h"
#include "Engine/StringAnimationManager.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"


#define KNOB_SERIALIZATION_INTRODUCES_SLAVED_TRACKS 2
#define KNOB_SERIALIZATION_INTRODUCES_SLAVED_TRACKS_OFFSET 3
#define KNOB_SERIALIZATION_INTRODUCES_CHOICE_LABEL 4
#define KNOB_SERIALIZATION_INTRODUCES_USER_KNOB 5
#define KNOB_SERIALIZATION_NODE_SCRIPT_NAME 6
#define KNOB_SERIALIZATION_INTRODUCES_NATIVE_OVERLAYS 7
#define KNOB_SERIALIZATION_INTRODUCES_CHOICE_HELP_STRINGS 8
#define KNOB_SERIALIZATION_INTRODUCES_DEFAULT_VALUES 9
#define KNOB_SERIALIZATION_INTRODUCES_DISPLAY_MIN_MAX 10
#define KNOB_SERIALIZATION_INTRODUCES_ALIAS 11
#define KNOB_SERIALIZATION_REMOVE_SLAVED_TRACKS 12
#define KNOB_SERIALIZATION_REMOVE_DEFAULT_VALUES 13
#define KNOB_SERIALIZATION_CHANGE_PLANES_SERIALIZATION 14
// Natron 2.6 (one version for all the changes since Natron 2.5, which saves 14; the development builds that saved 15 or
// 16 before the release are not read):
// - the option ID of every dimension of a choice ("ChoiceLabel", then "DimensionChoiceLabels" for a choice of more
//   than one dimension, the view pair of an OpenFX plug-in), which a view param is restored by
//   (KnobChoice::restoreIndices());
// - the string of every keyframe, by keyframe time, one map per dimension ("KeyframeStrings", after the values): the
//   option ID of each keyframe of a choice, next to the index curve, which stays as before (a loaded keyframe gets the
//   option of its ID: KnobChoice::restoreKeyframeOptions()); the string of each keyframe of a String knob at its exact
//   time, which older versions saved by integer time, of the first dimension only ("StringsAnimation");
// - the axis that each dimension of a Double user knob is normalised against ("ValueIsNormalized", after its display
//   range: a copy of a param of a deprecated OpenFX Normalised type, KnobDouble::getValueIsNormalized()), and the axis
//   that its default value is normalised against ("DefaultValueIsNormalized",
//   KnobDouble::getDefaultValueIsNormalized());
// - the interpolation of the new keyframes of an Int, Double or Color user knob ("KeyFrameInterpolation", after its
//   display range and the normalised axes: a copy of a param whose plug-in set kOfxParamInterpType,
//   KnobI::getDefaultKeyFrameInterpolation(); -1 when it has none).
#define KNOB_SERIALIZATION_NATRON26 15
#define KNOB_SERIALIZATION_VERSION KNOB_SERIALIZATION_NATRON26

#define VALUE_SERIALIZATION_INTRODUCES_CHOICE_LABEL 2
#define VALUE_SERIALIZATION_INTRODUCES_EXPRESSIONS 3
#define VALUE_SERIALIZATION_REMOVES_EXTRA_DATA 4
#define VALUE_SERIALIZATION_INTRODUCES_EXPRESSIONS_RESULTS 5
#define VALUE_SERIALIZATION_REMOVES_EXPRESSIONS_RESULTS 6
#define VALUE_SERIALIZATION_INTRODUCES_DEFAULT_VALUES 7
#define VALUE_SERIALIZATION_VERSION VALUE_SERIALIZATION_INTRODUCES_DEFAULT_VALUES

#define MASTER_SERIALIZATION_INTRODUCE_MASTER_TRACK_NAME 2
#define MASTER_SERIALIZATION_INTRODUCE_MASTER_NODE_NAME_FULL 3
#define MASTER_SERIALIZATION_VERSION MASTER_SERIALIZATION_INTRODUCE_MASTER_NODE_NAME_FULL

#if !defined(SBK_RUN) && !defined(Q_MOC_RUN)
// The strings of the keyframes ("KeyframeStrings": the strings of a String knob, the option IDs of the keyframes of a
// Choice, ChoiceExtraData::_keyframeChoiceStrings) are saved without the class information (class_id, tracking level and
// version attributes) that an archive writes on the first object of each class only. Natron reads every knob element of
// a file, in the order it wrote them, but a project edited by hand or by a script (as the tests make the projects of
// older versions) may have lost the element that carries it: the next ones would then be read with the version of
// another class, which Boost 1.84 and later refuse ("class version"). No other saved data has these types.
typedef std::pair<const double, std::string> KnobSerializationKeyframeString;
typedef std::map<double, std::string> KnobSerializationKeyframeStrings;
typedef std::vector<KnobSerializationKeyframeStrings> KnobSerializationDimensionKeyframeStrings;
static_assert(std::is_same<KnobSerializationDimensionKeyframeStrings, NATRON_NAMESPACE::KeyframeStrings>::value &&
              std::is_same<KnobSerializationDimensionKeyframeStrings, NATRON_NAMESPACE::KnobChoice::KeyframeOptionIDs>::value,
              "the strings of the keyframes are saved with the type of AnimatingKnobStringHelper::saveAnimation() and "
              "KnobChoice::getKeyframeOptionIDs()");
BOOST_CLASS_IMPLEMENTATION(KnobSerializationKeyframeString, boost::serialization::object_serializable)
BOOST_CLASS_IMPLEMENTATION(KnobSerializationKeyframeStrings, boost::serialization::object_serializable)
BOOST_CLASS_IMPLEMENTATION(KnobSerializationDimensionKeyframeStrings, boost::serialization::object_serializable)
#endif

NATRON_NAMESPACE_ENTER

// The largest number of dimensions a knob read from a file may have: more than any knob has, and
// small enough that a damaged value doesn't allocate gigabytes before the load fails (#1612).
// The number of curves of a parametric knob is set by the plug-in (kOfxParamPropParametricDimension)
// or by Python (createParametricParam()), and isn't limited: a parametric knob with more curves
// than this is saved, but its project can't be loaded again. Natron-Tests' knobs have at most 9.
inline constexpr int kKnobSerializationMaxDimension = 4096;

// Reports a problem in the knob data being read, which was worked around (e.g. an invalid choice
// index): on stderr, and in the error log, which the GUI shows. The data may come from a project,
// a preset, the clipboard, or a node's own saved state.
void reportKnobSerializationWarning(const std::string& knobName, const std::string& message);

// Reports a problem met while loading the value of knob, which was worked around (e.g. a missing option): on stderr,
// and in the error log, both under the fully qualified name of the node of knob
void reportKnobWarning(const KnobI& knob, const QString& message);

// Thrown when the knob data read from a project file (or a preset, or the clipboard) is not
// valid, e.g. an unknown knob type or an impossible number of dimensions: the file is damaged
// or was edited by hand. Project::loadProjectInternal() reports it as a damaged project file.
class KnobSerializationError
    : public std::runtime_error
{
public:
    explicit KnobSerializationError(const std::string& what)
        : std::runtime_error(what)
    {
    }
};

struct MasterSerialization
{
    int masterDimension;
    std::string masterNodeName;
    std::string masterNodeNameFull;
    std::string masterTrackName;
    std::string masterKnobName;

    MasterSerialization()
        : masterDimension(-1)
        , masterNodeName()
        , masterNodeNameFull()
        , masterTrackName()
        , masterKnobName()
    {
    }

    template<class Archive>
    void save(Archive & ar,
              const unsigned int /*version*/) const
    {
        ar & ::boost::serialization::make_nvp("MasterDimension", masterDimension);
        ar & ::boost::serialization::make_nvp("MasterNodeName", masterNodeName);
        ar & ::boost::serialization::make_nvp("MasterNodeNameFull", masterNodeNameFull);
        ar & ::boost::serialization::make_nvp("MasterKnobName", masterKnobName);
        ar & ::boost::serialization::make_nvp("MasterTrackName", masterTrackName);
    }

    template<class Archive>
    void load(Archive & ar,
              const unsigned int version)
    {
        ar & ::boost::serialization::make_nvp("MasterDimension", masterDimension);
        ar & ::boost::serialization::make_nvp("MasterNodeName", masterNodeName);
        if (version >= MASTER_SERIALIZATION_INTRODUCE_MASTER_NODE_NAME_FULL) {
            ar & ::boost::serialization::make_nvp("MasterNodeNameFull", masterNodeNameFull);
        }
        ar & ::boost::serialization::make_nvp("MasterKnobName", masterKnobName);

        if (version >= MASTER_SERIALIZATION_INTRODUCE_MASTER_TRACK_NAME) {
            ar & ::boost::serialization::make_nvp("MasterTrackName", masterTrackName);
        }
    }

    BOOST_SERIALIZATION_SPLIT_MEMBER()
};

class TypeExtraData
{
public:

    TypeExtraData() {}

    virtual ~TypeExtraData() {}

    // a copy of the same type (KnobSerialization::clone())
    virtual TypeExtraData* clone() const { return new TypeExtraData(*this); }
};

class ChoiceExtraData
    : public TypeExtraData
{
public:


    ChoiceExtraData()
        : TypeExtraData(), _choiceString(), _dimensionChoiceStrings(), _keyframeChoiceStrings(), _entries(), _helpStrings() {}

    virtual ~ChoiceExtraData() {}

    virtual TypeExtraData* clone() const OVERRIDE { return new ChoiceExtraData(*this); }

    std::string _choiceString; // the option ID of the value (of the first dimension), or its pending option
    // The option ID of the value of every dimension (the first one is _choiceString), "" for an index that is not an
    // option. The first one is the pending option of a menu that doesn't have it yet (KnobChoice::getPendingOptionID():
    // a layer of an input that is not there), whatever the index. Empty when the file is older than KNOB_SERIALIZATION_NATRON26: a view param
    // is then restored by its indices only.
    std::vector<std::string> _dimensionChoiceStrings;
    // The option ID of every keyframe of every dimension, by keyframe time ("" for an index that is not an option). Empty
    // when no dimension is animated, for a view param (whose keyframes are view indices), and when the file is older than
    // KNOB_SERIALIZATION_NATRON26: the keyframes then keep their saved indices
    // (KnobChoice::restoreKeyframeOptions()).
    KnobSerializationDimensionKeyframeStrings _keyframeChoiceStrings;
    std::vector<std::string> _entries;
    std::vector<std::string> _helpStrings;
};

class FileExtraData
    : public TypeExtraData
{
public:
    virtual TypeExtraData* clone() const OVERRIDE { return new FileExtraData(*this); }

    FileExtraData()
        : TypeExtraData(), useSequences(false) {}

    bool useSequences;
};

class PathExtraData
    : public TypeExtraData
{
public:
    virtual TypeExtraData* clone() const OVERRIDE { return new PathExtraData(*this); }

    PathExtraData()
        : TypeExtraData(), multiPath(false) {}

    bool multiPath;
};

class TextExtraData
    : public TypeExtraData
{
public:
    virtual TypeExtraData* clone() const OVERRIDE { return new TextExtraData(*this); }

    TextExtraData()
        : TypeExtraData(), label(false),  multiLine(false), richText(false) {}

    bool label;
    bool multiLine;
    bool richText;
};

class ValueExtraData
    : public TypeExtraData
{
public:
    virtual TypeExtraData* clone() const OVERRIDE { return new ValueExtraData(*this); }

    ValueExtraData()
        : TypeExtraData()
        , min(0.)
        , max(0.)
        , dmin(0.)
        , dmax(0.)
        , valueIsNormalized()
        , defaultValueIsNormalized()
        , keyFrameInterpolation(-1)
    {
    }

    double min;
    double max;
    double dmin;
    double dmax;
    // the ValueIsNormalizedEnum of each dimension of a KnobDouble; empty for the other knobs and the older files
    std::vector<int> valueIsNormalized;
    // the same for the default values (KnobDouble::getDefaultValueIsNormalized())
    std::vector<int> defaultValueIsNormalized;
    // the KeyframeTypeEnum of the new keyframes (KnobI::getDefaultKeyFrameInterpolation()), or -1 for Natron's default
    int keyFrameInterpolation;
};

/*
 * @brief Maps a knob name that existed in a specific version of Natron to the actual knob name in the current version.
 * @param pluginID The plugin ID of the plug-in being loaded.
 * @param natronVersionMajor/Minor/Revision The version of Natron that saved the project being loaded. This is -1 if the version of Natron could not be determined.
 * @param pluginVersionMajor/Minor The version of the plug-in that saved the project being loaded. This is -1 if the version of the plug-in could not be determined.
 * @param name[in][out] In input and output the name of the knob which may be modified by this function
 * @returns true if a filter was applied, false otherwise
 */
bool filterKnobNameCompat(const std::string& pluginID,
                          int pluginVersionMajor, int pluginVersionMinor,
                          int natronVersionMajor, int natronVersionMinor, int natronVersionRevision,
                          std::string* name);

// The number of calls of filterKnobNameCompat() since the start of the process (thread-safe): the tests check with it
// that the load of a node costs a number of calls proportional to its number of saved knobs (Node::SavedKnobs)
unsigned long long filterKnobNameCompatCalls();

/*
 * @brief Maps a KnobChoice option ID that existed in a specific version of Natron to the actual option in the current version.
 * @param pluginID The plugin ID of the plug-in being loaded
 * @param natronVersionMajor/Minor/Revision The version of Natron that saved the project being loaded
 * @param pluginVersionMajor/Minor The version of the plug-in that saved the project being loaded
 * @param paramName The name of the parameter being loaded. Note that this is the name of the parameter in the saved project, prior to being passed to filterKnobNameCompat
 * dynamic choice parameters: we used to store the value in a string parameter with the suffix "Choice".
 * @param optionID[in][out] In input and output the optionID which may be modified by this function
 * @returns true if a filter was applied, false otherwise
 */
bool filterKnobChoiceOptionCompat(const std::string& pluginID,
                                  int pluginVersionMajor, int pluginVersionMinor,
                                  int natronVersionMajor, int natronVersionMinor, int natronVersionRevision,
                                  const std::string& paramName,
                                  std::string* optionID);

/*
 * @brief Whether saved is a parameter that the plug-in pluginID (of major version pluginVersionMajor, the version of the
 * node) no longer has, saved with the value that made no difference, without animation, link or expression: the
 * load drops it without an error. E.g. LensDistortion 2's secret "k3", "p1" and "p2" saved as 0. Any other value is
 * reported as lost.
 */
bool filterKnobObsoleteCompat(const std::string& pluginID,
                              int pluginVersionMajor,
                              const KnobSerialization& saved);

class KnobSerializationBase;
struct ValueSerialization
{
    KnobSerializationBase* _serialization;
    KnobIPtr _knob;
    int _dimension;
    MasterSerialization _master;
    std::string _expression;
    bool _exprHasRetVar;
    // saved as "HasMaster": the state of the knob when it was saved from one (initForSave()), as the file has it when
    // it was loaded, so that a loaded serialization saved again keeps its link (see PlaceholderNode)
    bool _hasMaster = false;
    // the value that a project file saves instead of the knob's, for a file path in a folder of a project path
    // (KnobSerialization::setFilePathsToSave())
    bool _hasSavedString = false;
    std::string _savedString;

    ValueSerialization();

    ///Load
    ValueSerialization(KnobSerializationBase* serialization,
                       const KnobIPtr & knob,
                       int dimension);
    void initForLoad(KnobSerializationBase* serialization,
                     const KnobIPtr & knob,
                     int dimension);

    ///Save
    ValueSerialization(const KnobIPtr & knob,
                       int dimension,
                       bool exprHasRetVar,
                       const std::string& expr);
    void initForSave(const KnobIPtr & knob,
                     int dimension,
                     bool exprHasRetVar,
                     const std::string& expr);

    void setChoiceExtraLabel(const std::string& label);

    // The link and the expression of the dimension of knob, as initForSave() takes them; the values stay
    void setLinkAndExpressionFrom(const KnobIPtr & knob, int dimension);

private:
    void setMasterFrom(const KnobIPtr & knob, int dimension);

public:


    template<class Archive>
    void save(Archive & ar,
              const unsigned int /*version*/) const
    {
        KnobIntBase* isInt = dynamic_cast<KnobIntBase*>( _knob.get() );
        KnobBoolBase* isBool = dynamic_cast<KnobBoolBase*>( _knob.get() );
        KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>( _knob.get() );
        KnobChoice* isChoice = dynamic_cast<KnobChoice*>( _knob.get() );
        KnobStringBase* isString = dynamic_cast<KnobStringBase*>( _knob.get() );
        KnobParametric* isParametric = dynamic_cast<KnobParametric*>( _knob.get() );
        KnobPage* isPage = dynamic_cast<KnobPage*>( _knob.get() );
        KnobGroup* isGrp = dynamic_cast<KnobGroup*>( _knob.get() );
        KnobSeparator* isSep = dynamic_cast<KnobSeparator*>( _knob.get() );
        KnobButton* btn = dynamic_cast<KnobButton*>( _knob.get() );
        KnobBytes* isBytes = dynamic_cast<KnobBytes*>( _knob.get() );
        bool enabled = _knob->isEnabled(_dimension);
        ar & ::boost::serialization::make_nvp("Enabled", enabled);
        // A knob of a node that renders: with the keys queued during the render, which it sets when the render ends
        // (Knob::getCurveWithQueuedKeys()), e.g. the first key of a dimension, set from a Python thread
        AnimatingKnobStringHelper* isAnimatedString = dynamic_cast<AnimatingKnobStringHelper*>( _knob.get() );
        const CurvePtr curve = ( _knob->getHolder() && !isAnimatedString ) ? _knob->getCurveWithQueuedKeys(_dimension) : CurvePtr();
        // the curve as it will be (no key left if the render's edits removed them all), as the Python format reads it
        bool hasAnimation = curve ? curve->isAnimated() : _knob->isAnimated(_dimension);
        ar & ::boost::serialization::make_nvp("HasAnimation", hasAnimation);

        if (hasAnimation) {
            if (isAnimatedString) {
                // the strings are saved by time in KnobSerialization ("KeyframeStrings")
                Curve c;
                isAnimatedString->getCurveForSerialization(_dimension, &c);
                ar & ::boost::serialization::make_nvp("Curve", c);
            } else {
                ar & ::boost::serialization::make_nvp( "Curve", *( curve ? curve : _knob->getCurve(ViewIdx(0), _dimension, true) ) );
            }
        }

        // The static value. A knob without a holder is the one of a serialization that was loaded and is saved again
        // (PlaceholderNode): the value of the file, not the value of its animation at the time 0, which getValue()
        // returns for such a knob, whatever the current frame of the timeline. A knob of a node that renders: with the
        // values queued during the render, which it sets when the render ends (a save from another thread read the
        // value before them, e.g. a file path that a Save As rebased on the new project folder, #3143).
        const bool loadedValue = !_knob->getHolder();
        if (isInt && !isChoice) {
            int v = loadedValue ? isInt->getRawValue(_dimension) : isInt->getValueWithQueuedSets(_dimension);
            int defV = isInt->getDefaultValue(_dimension);
            ar & ::boost::serialization::make_nvp("Value", v);
            ar & ::boost::serialization::make_nvp("Default", defV);
        } else if (isBool && !isPage && !isGrp && !isSep && !btn) {
            bool v = loadedValue ? isBool->getRawValue(_dimension) : isBool->getValueWithQueuedSets(_dimension);
            bool defV = isBool->getDefaultValue(_dimension);
            ar & ::boost::serialization::make_nvp("Value", v);
            ar & ::boost::serialization::make_nvp("Default", defV);
        } else if (isDouble && !isParametric) {
            double v = loadedValue ? isDouble->getRawValue(_dimension) : isDouble->getValueWithQueuedSets(_dimension);
            double defV = isDouble->getDefaultValue(_dimension);
            ar & ::boost::serialization::make_nvp("Value", v);
            ar & ::boost::serialization::make_nvp("Default", defV);
        } else if (isChoice) {
            int v = loadedValue ? isChoice->getRawValue(_dimension) : isChoice->getValueWithQueuedSets(_dimension);
            int defV = isChoice->getDefaultValue(_dimension);
            std::vector<ChoiceOption> entries = isChoice->getEntries_mt_safe();
            std::string label;
            if ( ( v < (int)entries.size() ) && (v >= 0) ) {
                label = entries[v].id;
            }
            ar & ::boost::serialization::make_nvp("Value", v);
            ar & ::boost::serialization::make_nvp("Default", defV);
        } else if (isBytes) {
            // raw bytes: XML text can't hold them (NUL bytes, invalid UTF-8). Saved as the value of a String knob
            // (see KnobSerialization::save()): the text of KnobBytes::encodeForSerialization().
            std::string v = KnobBytes::encodeForSerialization( loadedValue ? isBytes->getRawValue(_dimension) : isBytes->getValueWithQueuedSets(_dimension) );
            std::string defV = KnobBytes::encodeForSerialization( isBytes->getDefaultValue(_dimension) );
            ar & ::boost::serialization::make_nvp("Value", v);
            ar & ::boost::serialization::make_nvp("Default", defV);
        } else if (isString) {
            std::string v = _hasSavedString ? _savedString : ( loadedValue ? isString->getRawValue(_dimension) : isString->getValueWithQueuedSets(_dimension) );
            std::string defV = isString->getDefaultValue(_dimension);
            ar & ::boost::serialization::make_nvp("Value", v);
            ar & ::boost::serialization::make_nvp("Default", defV);
        }

        bool hasMaster = _hasMaster;
        ar & ::boost::serialization::make_nvp("HasMaster", hasMaster);
        if (hasMaster) {
            ar & ::boost::serialization::make_nvp("Master", _master);
        }

        ar & ::boost::serialization::make_nvp("Expression", _expression);
        ar & ::boost::serialization::make_nvp("ExprHasRet", _exprHasRetVar);
    } // save

    template<class Archive>
    void load(Archive & ar,
              const unsigned int version)
    {
        KnobIntBase* isInt = dynamic_cast<KnobIntBase*>( _knob.get() );
        KnobBoolBase* isBool = dynamic_cast<KnobBoolBase*>( _knob.get() );
        KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>( _knob.get() );
        KnobChoice* isChoice = dynamic_cast<KnobChoice*>( _knob.get() );
        KnobStringBase* isString = dynamic_cast<KnobStringBase*>( _knob.get() );
        KnobFile* isFile = dynamic_cast<KnobFile*>( _knob.get() );
        KnobParametric* isParametric = dynamic_cast<KnobParametric*>( _knob.get() );
        KnobPage* isPage = dynamic_cast<KnobPage*>( _knob.get() );
        KnobGroup* isGrp = dynamic_cast<KnobGroup*>( _knob.get() );
        KnobSeparator* isSep = dynamic_cast<KnobSeparator*>( _knob.get() );
        KnobButton* btn = dynamic_cast<KnobButton*>( _knob.get() );
        bool enabled;
        ar & ::boost::serialization::make_nvp("Enabled", enabled);

        _knob->setEnabled(_dimension, enabled);

        bool hasAnimation;
        ar & ::boost::serialization::make_nvp("HasAnimation", hasAnimation);
        bool convertOldFileKeyframesToPattern = false;
        if (hasAnimation) {
            // A knob that can't animate has no curve: the curve from the file is read, so that
            // the archive stays in step, and dropped below (#1612).
            if ( !_knob->canAnimate() ) {
                reportKnobSerializationWarning( _knob->getName(), "animation saved for a parameter that can't be animated, ignoring it" );
            }
            Curve c;
            const int nonFiniteBefore = CurveSerializationDetail::nonFiniteValuesRead;
            ar & ::boost::serialization::make_nvp("Curve", c);
            // the file contained NaN values (#1267): the real knob, cloned from this
            // temporary knob, must recompute the derivatives with its own properties
            const bool mustRefreshDerivatives = (CurveSerializationDetail::nonFiniteValuesRead != nonFiniteBefore);
            ///This is to overcome the change to the animation of file params: They no longer hold keyframes
            ///Don't try to load keyframes
            convertOldFileKeyframesToPattern = isFile && isFile->getName() == kOfxImageEffectFileParamName;
            if (!convertOldFileKeyframesToPattern) {
                CurvePtr curve = _knob->getCurve(ViewIdx(0), _dimension);
                if (curve) {
                    curve->clone(c);
                    if (mustRefreshDerivatives) {
                        curve->setMustRefreshDerivatives();
                    }
                }
            }
        }

        if (isInt && !isChoice) {
            int v;
            ar & ::boost::serialization::make_nvp("Value", v);
            isInt->setValue(v, ViewSpec::all(), _dimension);
            if (version >= VALUE_SERIALIZATION_INTRODUCES_DEFAULT_VALUES) {
                int defV;
                ar & ::boost::serialization::make_nvp("Default", defV);
                isInt->setDefaultValueWithoutApplying(defV, _dimension);
            }
        } else if (isBool && !isGrp && !isPage && !isSep && !btn) {
            bool v;
            ar & ::boost::serialization::make_nvp("Value", v);
            isBool->setValue(v, ViewSpec::all(), _dimension);
            if (version >= VALUE_SERIALIZATION_INTRODUCES_DEFAULT_VALUES) {
                bool defV;
                ar & ::boost::serialization::make_nvp("Default", defV);
                isBool->setDefaultValueWithoutApplying(defV, _dimension);
            }
        } else if (isDouble && !isParametric) {
            double v;
            ar & ::boost::serialization::make_nvp("Value", v);
            isDouble->setValue(v, ViewSpec::all(), _dimension);
            if (version >= VALUE_SERIALIZATION_INTRODUCES_DEFAULT_VALUES) {
                double defV;
                ar & ::boost::serialization::make_nvp("Default", defV);
                isDouble->setDefaultValueWithoutApplying(defV, _dimension);
            }
        } else if (isChoice) {
            int v;
            ar & ::boost::serialization::make_nvp("Value", v);
            if (version >= VALUE_SERIALIZATION_INTRODUCES_CHOICE_LABEL) {
                if (version < VALUE_SERIALIZATION_REMOVES_EXTRA_DATA) {
                    std::string label;
                    ar & ::boost::serialization::make_nvp("Label", label);
                    setChoiceExtraLabel(label);
                }
            }
            // A negative index (from a damaged or hand-edited file, or set by a Python script) would
            // be read out of bounds later, or passed to an OpenFX plug-in: use the default value
            // instead, or the first entry (#1612). The default comes after the value in the file.
            int defV = 0;
            if (version >= VALUE_SERIALIZATION_INTRODUCES_DEFAULT_VALUES) {
                ar & ::boost::serialization::make_nvp("Default", defV);
                if (defV < 0) {
                    reportKnobSerializationWarning( _knob->getName(), "invalid default choice index " + std::to_string(defV) + ", using 0" );
                    defV = 0;
                }
                isChoice->setDefaultValueWithoutApplying(defV, _dimension);
            }
            if (v < 0) {
                reportKnobSerializationWarning( _knob->getName(), "invalid choice index " + std::to_string(v) + ", using " + std::to_string(defV) );
                v = defV;
            }
            isChoice->setValue(v, ViewIdx(0), _dimension);
        } else if (isString && !isFile) {
            std::string v;
            ar & ::boost::serialization::make_nvp("Value", v);
            isString->setValue(v, ViewIdx(0), _dimension);
            if (version >= VALUE_SERIALIZATION_INTRODUCES_DEFAULT_VALUES) {
                std::string defV;
                ar & ::boost::serialization::make_nvp("Default", defV);
                isString->setDefaultValueWithoutApplying(defV, _dimension);
            }
        } else if (isFile) {
            std::string v;
            ar & ::boost::serialization::make_nvp("Value", v);

            ///Convert the old keyframes stored in the file parameter by analysing one keyframe
            ///and deducing the pattern from it and setting it as a value instead
            if (convertOldFileKeyframesToPattern) {
                SequenceParsing::FileNameContent content(v);
                content.generatePatternWithFrameNumberAtIndex(content.getPotentialFrameNumbersCount() - 1,
                                                              content.getLeadingZeroes() + 1,
                                                              &v);
            }
            isFile->setValue(v, ViewIdx(0), _dimension);
            if (version >= VALUE_SERIALIZATION_INTRODUCES_DEFAULT_VALUES) {
                std::string defV;
                ar & ::boost::serialization::make_nvp("Default", defV);
                isFile->setDefaultValueWithoutApplying(defV, _dimension);
            }
        }

        ///We cannot restore the master yet. It has to be done in another pass.
        bool hasMaster;
        ar & ::boost::serialization::make_nvp("HasMaster", hasMaster);
        _hasMaster = hasMaster;
        if (hasMaster) {
            ar & ::boost::serialization::make_nvp("Master", _master);
        }

        if (version >= VALUE_SERIALIZATION_INTRODUCES_EXPRESSIONS) {
            ar & ::boost::serialization::make_nvp("Expression", _expression);
            ar & ::boost::serialization::make_nvp("ExprHasRet", _exprHasRetVar);
        }

        if ( (version >= VALUE_SERIALIZATION_INTRODUCES_EXPRESSIONS_RESULTS) && (version < VALUE_SERIALIZATION_REMOVES_EXPRESSIONS_RESULTS) ) {
            if (isInt) {
                std::map<SequenceTime, int> exprValues;
                ar & ::boost::serialization::make_nvp("ExprResults", exprValues);
            } else if (isBool) {
                std::map<SequenceTime, bool> exprValues;
                ar & ::boost::serialization::make_nvp("ExprResults", exprValues);
            } else if (isDouble) {
                std::map<SequenceTime, double> exprValues;
                ar & ::boost::serialization::make_nvp("ExprResults", exprValues);
            } else if (isString) {
                std::map<SequenceTime, std::string> exprValues;
                ar & ::boost::serialization::make_nvp("ExprResults", exprValues);
            }
        }
    } // load

    BOOST_SERIALIZATION_SPLIT_MEMBER()
};


class KnobSerializationBase
{
public:

    KnobSerializationBase() {}

    virtual ~KnobSerializationBase() {}


    virtual const std::string& getName() const = 0;
    virtual KnobIPtr getKnob() const = 0;
    virtual void setChoiceExtraString(const std::string& /*label*/) {}

    // a copy that shares nothing with this serialization but its knob (KnobSerialization::clone(),
    // GroupKnobSerialization::clone())
    virtual KnobSerializationBasePtr copy() const = 0;
};

class KnobSerialization
    : public KnobSerializationBase
{
    KnobIPtr _knob; //< used when serializing
    std::string _typeName;
    int _dimension;
    std::list<MasterSerialization> _masters; //< used when deserializating, we can't restore it before all knobs have been restored.
    bool _masterIsAlias;
    std::vector<std::pair<std::string, bool> > _expressions; //< used when deserializing, we can't restore it before all knobs have been restored.
    std::list<Curve > parametricCurves;
    mutable TypeExtraData* _extraData;
    bool _isUserKnob;
    std::string _label;
    bool _triggerNewLine;
    bool _evaluatesOnChange;
    bool _isPersistent;
    bool _animationEnabled;
    std::string _tooltip;
    bool _useHostOverlay;
    mutable std::vector<ValueSerialization> _values;

public:

    unsigned int _version;
private:

    virtual void setChoiceExtraString(const std::string& label) OVERRIDE FINAL;

    friend class ::boost::serialization::access;
    template<class Archive>
    void save(Archive & ar,
              const unsigned int /*version*/) const
    {

        assert(_knob);
        AnimatingKnobStringHelper* isString = dynamic_cast<AnimatingKnobStringHelper*>( _knob.get() );
        KnobParametric* isParametric = dynamic_cast<KnobParametric*>( _knob.get() );
        KnobDouble* isDouble = dynamic_cast<KnobDouble*>( _knob.get() );
        // A KnobBytes is saved as a non-animated String knob whose value is the text of
        // KnobBytes::encodeForSerialization(), with the same elements as a String knob, which Natron 2.5 and
        // older, which have no Bytes knobs, read without getting out of step (they don't skip the elements of a
        // knob of an unknown type); load() turns it back into a KnobBytes. Natron 2.5 can't open the projects of
        // Natron 2.6 any more (NodeSerialization version 16, #1754), but the knob keeps this layout.
        KnobBytes* isBytes = dynamic_cast<KnobBytes*>( _knob.get() );
        std::string name = _knob->getName();
        ar & ::boost::serialization::make_nvp("Name", name);
        std::string typeName = isBytes ? KnobString::typeNameStatic() : _typeName;
        ar & ::boost::serialization::make_nvp("Type", typeName);
        ar & ::boost::serialization::make_nvp("Dimension", _dimension);
        // the default visible state for a project parameter, whose state is Natron's (see
        // KnobHelper::hasModificationsForSerialization()), e.g. "Natron 2.5 Alpha to Color" shown in a project that
        // comes from Natron 2.5 (#2792)
        const KnobHolder* holder = _knob->getHolder();
        bool secret = (holder && holder->isProject()) ? _knob->getDefaultIsSecret() : _knob->getIsSecret();
        ar & ::boost::serialization::make_nvp("Secret", secret);
        ar & ::boost::serialization::make_nvp("MasterIsAlias", _masterIsAlias);

        assert((int)_values.size() == _dimension);
        for (int i = 0; i < _knob->getDimension(); ++i) {
            ar & ::boost::serialization::make_nvp("item", _values[i]);
        }

        ChoiceExtraData* cdata = dynamic_cast<ChoiceExtraData*>(_extraData);
        ////restore extra datas
        if (isParametric) {
            std::list<Curve > curves;
            isParametric->saveParametricCurves(&curves);
            ar & ::boost::serialization::make_nvp("ParametricCurves", curves);
        } else if (isString || isBytes) {
            KnobSerializationDimensionKeyframeStrings strings; // (none for a KnobBytes, which doesn't animate)
            if (isString) {
                isString->saveAnimation(&strings);
            }
            ar & ::boost::serialization::make_nvp("KeyframeStrings", strings);
        } else if (cdata) {
            // The keyframes keep their indices in the curves above, and get their option IDs here. (Natron 2.5 doesn't
            // read this layout: it refuses a knob of a later version, and a project of Natron 2.6, NodeSerialization 16.)
            ar & ::boost::serialization::make_nvp("KeyframeStrings", cdata->_keyframeChoiceStrings);
        }
        if (cdata) {
            ar & ::boost::serialization::make_nvp("ChoiceLabel", cdata->_choiceString);
            if (_dimension > 1) {
                // the other dimensions (initialize() sets one per dimension)
                std::vector<std::string> others;
                if ( (int)cdata->_dimensionChoiceStrings.size() == _dimension ) {
                    others.assign( cdata->_dimensionChoiceStrings.begin() + 1, cdata->_dimensionChoiceStrings.end() );
                } else {
                    others.resize(_dimension - 1);
                }
                ar & ::boost::serialization::make_nvp("DimensionChoiceLabels", others);
            }
        }

        // (plug-ins define Bytes params: a KnobBytes is never a user knob, whose String data it doesn't have)
        bool isUserKnob = _isUserKnob && !isBytes;
        ar & ::boost::serialization::make_nvp("UserKnob", isUserKnob);
        if (isUserKnob) {
            ar & ::boost::serialization::make_nvp("Label", _label);
            ar & ::boost::serialization::make_nvp("Help", _tooltip);
            ar & ::boost::serialization::make_nvp("NewLine", _triggerNewLine);
            ar & ::boost::serialization::make_nvp("Evaluate", _evaluatesOnChange);
            ar & ::boost::serialization::make_nvp("Animates", _animationEnabled);
            ar & ::boost::serialization::make_nvp("Persistent", _isPersistent);
            if (_extraData) {
                ValueExtraData* vdata = dynamic_cast<ValueExtraData*>(_extraData);
                TextExtraData* tdata = dynamic_cast<TextExtraData*>(_extraData);
                FileExtraData* fdata = dynamic_cast<FileExtraData*>(_extraData);
                PathExtraData* pdata = dynamic_cast<PathExtraData*>(_extraData);

                if (cdata) {
                    ar & ::boost::serialization::make_nvp("Entries", cdata->_entries);
                    ar & ::boost::serialization::make_nvp("Helps", cdata->_helpStrings);
                } else if (vdata) {
                    ar & ::boost::serialization::make_nvp("Min", vdata->min);
                    ar & ::boost::serialization::make_nvp("Max", vdata->max);
                    ar & ::boost::serialization::make_nvp("DMin", vdata->dmin);
                    ar & ::boost::serialization::make_nvp("DMax", vdata->dmax);
                    if (isDouble) {
                        ar & ::boost::serialization::make_nvp("ValueIsNormalized", vdata->valueIsNormalized);
                        ar & ::boost::serialization::make_nvp("DefaultValueIsNormalized", vdata->defaultValueIsNormalized);
                    }
                    ar & ::boost::serialization::make_nvp("KeyFrameInterpolation", vdata->keyFrameInterpolation);
                } else if (fdata) {
                    ar & ::boost::serialization::make_nvp("Sequences", fdata->useSequences);
                } else if (pdata) {
                    ar & ::boost::serialization::make_nvp("MultiPath", pdata->multiPath);
                } else if (tdata) {
                    ar & ::boost::serialization::make_nvp("IsLabel", tdata->label);
                    ar & ::boost::serialization::make_nvp("IsMultiLine", tdata->multiLine);
                    ar & ::boost::serialization::make_nvp("UseRichText", tdata->richText);
                }
            }

            if ( isDouble && (isDouble->getDimension() == 2) ) {
                bool useOverlay = isDouble->getHasHostOverlayHandle();
                ar & ::boost::serialization::make_nvp("HasOverlayHandle", useOverlay);
            }
        }
    } // save

    template<class Archive>
    void load(Archive & ar,
              const unsigned int version)
    {
        // the next elements of the archive are unknown: nothing after them can be read (as NodeSerialization::load())
        if (version > KNOB_SERIALIZATION_VERSION) {
            throw std::invalid_argument("The project you're trying to load contains data produced by a more recent "
                                        "version of Natron, which makes it unreadable");
        }
        _version = version;
        assert(!_knob);
        std::string name;
        ar & ::boost::serialization::make_nvp("Name", name);
        ar & ::boost::serialization::make_nvp("Type", _typeName);
        ar & ::boost::serialization::make_nvp("Dimension", _dimension);
        // The type and the dimension come from the file: check them before using them (#1612).
        if ( (_dimension < 1) || (_dimension > kKnobSerializationMaxDimension) ) {
            throw KnobSerializationError("parameter \"" + name + "\": invalid number of dimensions " + std::to_string(_dimension));
        }
        KnobIPtr created = createKnob(_typeName, _dimension);
        if (!created) {
            // The layout of the rest of the element depends on the type: it can't be skipped.
            throw KnobSerializationError("parameter \"" + name + "\": unknown parameter type \"" + _typeName + "\"");
        }
        _values.resize(_dimension);
        _knob = created;
        _knob->setName(name);
        KnobString* isCallback = dynamic_cast<KnobString*>( _knob.get() );
        if (isCallback) {
            // a callback text that Natron 2.6 or later saved must be a function name, one of Natron 2.5 runs as there
            isCallback->setCallbackNameOnly(version > KNOB_SERIALIZATION_CHANGE_PLANES_SERIALIZATION);
        }

        bool secret;
        ar & ::boost::serialization::make_nvp("Secret", secret);
        _knob->setSecret(secret);

        if (version >= KNOB_SERIALIZATION_INTRODUCES_ALIAS) {
            ar & ::boost::serialization::make_nvp("MasterIsAlias", _masterIsAlias);
        } else {
            _masterIsAlias = false;
        }

        AnimatingKnobStringHelper* isStringAnimated = dynamic_cast<AnimatingKnobStringHelper*>( _knob.get() );
        KnobFile* isFile = dynamic_cast<KnobFile*>( _knob.get() );
        KnobParametric* isParametric = dynamic_cast<KnobParametric*>( _knob.get() );
        KnobDouble* isDouble = dynamic_cast<KnobDouble*>( _knob.get() );
        KnobChoice* isChoice = dynamic_cast<KnobChoice*>( _knob.get() );
        if (isChoice && !_extraData) {
            _extraData = new ChoiceExtraData;
        }

        for (int i = 0; i < _knob->getDimension(); ++i) {
            _values[i].initForLoad(this, _knob, i);
            ar & ::boost::serialization::make_nvp("item", _values[i]);
            _masters.push_back(_values[i]._master);
            _expressions.push_back( std::make_pair(_values[i]._expression, _values[i]._exprHasRetVar) );
        }

        ////restore extra datas
        if (isParametric) {
            std::list<Curve > curves;
            const int nonFiniteBefore = CurveSerializationDetail::nonFiniteValuesRead;
            ar & ::boost::serialization::make_nvp("ParametricCurves", curves);
            isParametric->loadParametricCurves(curves);
            if (CurveSerializationDetail::nonFiniteValuesRead != nonFiniteBefore) {
                // the file contained NaN values (#1267): the real knob, cloned from this
                // temporary knob, must recompute the derivatives with its own periodicity
                for (int i = 0; i < isParametric->getDimension(); ++i) {
                    CurvePtr curve = isParametric->getParametricCurve(i);
                    if (curve) {
                        curve->setMustRefreshDerivatives();
                    }
                }
            }
        } else if (isStringAnimated) {
            ///Don't load animation for input image files: they no longer hold keyframes
            // in the Reader context, the script name must be kOfxImageEffectFileParamName, @see kOfxImageEffectContextReader
            const bool loadsAnimation = !isFile || ( isFile && (isFile->getName() != kOfxImageEffectFileParamName) );
            if (version >= KNOB_SERIALIZATION_NATRON26) {
                KnobSerializationDimensionKeyframeStrings strings;
                ar & ::boost::serialization::make_nvp("KeyframeStrings", strings);
                if (loadsAnimation) {
                    isStringAnimated->loadAnimation(strings);
                }
            } else {
                // the strings of the first dimension, by integer time
                std::map<int, std::string> strings;
                ar & ::boost::serialization::make_nvp("StringsAnimation", strings);
                if (loadsAnimation) {
                    isStringAnimated->loadLegacyAnimation(strings);
                }
            }
        } else if ( isChoice && (version >= KNOB_SERIALIZATION_NATRON26) ) {
            ChoiceExtraData* cData = dynamic_cast<ChoiceExtraData*>(_extraData);
            assert(cData);
            KnobSerializationDimensionKeyframeStrings ids;
            ar & ::boost::serialization::make_nvp("KeyframeStrings", ids);
            if ( (int)ids.size() > _dimension ) {
                ids.resize(_dimension);
            }
            if (cData) {
                cData->_keyframeChoiceStrings.swap(ids);
            }
        }
        if ( ( (version >= KNOB_SERIALIZATION_INTRODUCES_SLAVED_TRACKS) && (version < KNOB_SERIALIZATION_REMOVE_SLAVED_TRACKS) ) &&
             isDouble && ( isDouble->getName() == "center") && ( isDouble->getDimension() == 2) ) {
            int count;
            ar & ::boost::serialization::make_nvp("SlavePtsNo", count);
            for (int i = 0; i < count; ++i) {
                std::string rotoNodeName, bezierName;
                int cpIndex;
                bool isFeather;
                int offsetTime;
                ar & ::boost::serialization::make_nvp("SlavePtNodeName", rotoNodeName);
                ar & ::boost::serialization::make_nvp("SlavePtBezier", bezierName);
                ar & ::boost::serialization::make_nvp("SlavePtIndex", cpIndex);
                ar & ::boost::serialization::make_nvp("SlavePtIsFeather", isFeather);
                if (version >= KNOB_SERIALIZATION_INTRODUCES_SLAVED_TRACKS_OFFSET) {
                    ar & ::boost::serialization::make_nvp("OffsetTime", offsetTime);
                }
            }
        }

        if (version >= KNOB_SERIALIZATION_INTRODUCES_USER_KNOB) {
            KnobChoice* isChoice = dynamic_cast<KnobChoice*>( _knob.get() );
            if (isChoice) {
                //ChoiceExtraData* cData = new ChoiceExtraData;
                assert(_extraData);
                ChoiceExtraData* cData = dynamic_cast<ChoiceExtraData*>(_extraData);
                assert(cData);
                if (cData) {
                    ar & ::boost::serialization::make_nvp("ChoiceLabel", cData->_choiceString);
                    cData->_dimensionChoiceStrings.clear();
                    if (version >= KNOB_SERIALIZATION_NATRON26) {
                        std::vector<std::string> others;
                        if (_dimension > 1) {
                            ar & ::boost::serialization::make_nvp("DimensionChoiceLabels", others);
                        }
                        cData->_dimensionChoiceStrings.push_back(cData->_choiceString);
                        cData->_dimensionChoiceStrings.insert( cData->_dimensionChoiceStrings.end(), others.begin(), others.end() );
                        cData->_dimensionChoiceStrings.resize(_dimension);
                    }
                    /*if (version < KNOB_SERIALIZATION_CHANGE_PLANES_SERIALIZATION) {
                        // In Natron 2.2.6 we changed the encoding of planes: they no longer are planeLabel + "." + channels
                        // but planeID + "." + channels
                        // Hard-code the mapping
                        filterKnobChoiceOption(getPluginID(), projectInfos.vMajor, projectInfos.vMinor, isChoice->getName(), &cData->_choiceString);
                    }*/
                    //_extraData = cData;
                }
            }


            ar & ::boost::serialization::make_nvp("UserKnob", _isUserKnob);
            if (_isUserKnob) {
                ar & ::boost::serialization::make_nvp("Label", _label);
                ar & ::boost::serialization::make_nvp("Help", _tooltip);
                ar & ::boost::serialization::make_nvp("NewLine", _triggerNewLine);
                ar & ::boost::serialization::make_nvp("Evaluate", _evaluatesOnChange);
                ar & ::boost::serialization::make_nvp("Animates", _animationEnabled);
                ar & ::boost::serialization::make_nvp("Persistent", _isPersistent);

                if (isChoice) {
                    assert(_extraData);
                    ChoiceExtraData* data = dynamic_cast<ChoiceExtraData*>(_extraData);
                    assert(data);
                    ar & ::boost::serialization::make_nvp("Entries", data->_entries);
                    if (version >= KNOB_SERIALIZATION_INTRODUCES_CHOICE_HELP_STRINGS) {
                        ar & ::boost::serialization::make_nvp("Helps", data->_helpStrings);
                    }
                }

                KnobString* isString = dynamic_cast<KnobString*>( _knob.get() );
                if (isString) {
                    TextExtraData* tdata = new TextExtraData;
                    ar & ::boost::serialization::make_nvp("IsLabel", tdata->label);
                    ar & ::boost::serialization::make_nvp("IsMultiLine", tdata->multiLine);
                    ar & ::boost::serialization::make_nvp("UseRichText", tdata->richText);
                    _extraData = tdata;
                }
                KnobDouble* isDbl = dynamic_cast<KnobDouble*>( _knob.get() );
                KnobInt* isInt = dynamic_cast<KnobInt*>( _knob.get() );
                KnobColor* isColor = dynamic_cast<KnobColor*>( _knob.get() );
                if (isDbl || isInt || isColor) {
                    ValueExtraData* extraData = new ValueExtraData;
                    ar & ::boost::serialization::make_nvp("Min", extraData->min);
                    ar & ::boost::serialization::make_nvp("Max", extraData->max);
                    if (version >= KNOB_SERIALIZATION_INTRODUCES_DISPLAY_MIN_MAX) {
                        ar & ::boost::serialization::make_nvp("DMin", extraData->dmin);
                        ar & ::boost::serialization::make_nvp("DMax", extraData->dmax);
                    }
                    if ( isDbl && (version >= KNOB_SERIALIZATION_NATRON26) ) {
                        ar & ::boost::serialization::make_nvp("ValueIsNormalized", extraData->valueIsNormalized);
                        ar & ::boost::serialization::make_nvp("DefaultValueIsNormalized", extraData->defaultValueIsNormalized);
                    }
                    if (version >= KNOB_SERIALIZATION_NATRON26) {
                        ar & ::boost::serialization::make_nvp("KeyFrameInterpolation", extraData->keyFrameInterpolation);
                    }
                    _extraData = extraData;
                }

                KnobFile* isFile = dynamic_cast<KnobFile*>( _knob.get() );
                KnobOutputFile* isOutFile = dynamic_cast<KnobOutputFile*>( _knob.get() );
                if (isFile || isOutFile) {
                    FileExtraData* extraData = new FileExtraData;
                    ar & ::boost::serialization::make_nvp("Sequences", extraData->useSequences);
                    _extraData = extraData;
                }

                KnobPath* isPath = dynamic_cast<KnobPath*>( _knob.get() );
                if (isPath) {
                    PathExtraData* extraData = new PathExtraData;
                    ar & ::boost::serialization::make_nvp("MultiPath", extraData->multiPath);
                    _extraData = extraData;
                }


                if ( isDbl && (version >= KNOB_SERIALIZATION_INTRODUCES_NATIVE_OVERLAYS) && (isDbl->getDimension() == 2) ) {
                    ar & ::boost::serialization::make_nvp("HasOverlayHandle", _useHostOverlay);
                }

                if (version >= KNOB_SERIALIZATION_INTRODUCES_DEFAULT_VALUES && version < KNOB_SERIALIZATION_REMOVE_DEFAULT_VALUES) {
                    KnobDoubleBase* isDoubleVal = dynamic_cast<KnobDoubleBase*>( _knob.get() );
                    KnobIntBase* isIntVal = dynamic_cast<KnobIntBase*>( _knob.get() );
                    KnobBool* isBool = dynamic_cast<KnobBool*>( _knob.get() );
                    KnobStringBase* isStr = dynamic_cast<KnobStringBase*>( _knob.get() );

                    for (int i = 0; i < _knob->getDimension(); ++i) {
                        if (isDoubleVal) {
                            double def;
                            ar & ::boost::serialization::make_nvp("DefaultValue", def);
                        } else if (isIntVal) {
                            int def;
                            ar & ::boost::serialization::make_nvp("DefaultValue", def);
                        } else if (isBool) {
                            bool def;
                            ar & ::boost::serialization::make_nvp("DefaultValue", def);
                        } else if (isStr) {
                            std::string def;
                            ar & ::boost::serialization::make_nvp("DefaultValue", def);
                        }
                    }
                }
            }
        }

        // a KnobBytes saved as a String knob (see save())
        restoreBytesKnob();
    } // load

    /// If the knob is a String knob that holds a KnobBytes (see save()), replace it with the KnobBytes.
    void restoreBytesKnob();

    BOOST_SERIALIZATION_SPLIT_MEMBER()

public:

    ///Constructor used to serialize
    explicit KnobSerialization(const KnobIPtr & knob)
        : _knob()
        , _dimension(0)
        , _masterIsAlias(false)
        , _extraData(NULL)
        , _isUserKnob(false)
        , _label()
        , _triggerNewLine(false)
        , _evaluatesOnChange(false)
        , _isPersistent(false)
        , _animationEnabled(false)
        , _tooltip()
        , _useHostOverlay(false)
        , _version(KNOB_SERIALIZATION_VERSION)
    {

        initialize(knob);
    }


    ///Doing the empty param constructor + this function is the same
    ///as calling the constructore above
    void initialize(const KnobIPtr & knob)
    {
        _knob = knob;

        _typeName = knob->typeName();
        _dimension = knob->getDimension();

        _values.resize(_dimension);

        // an expression that is only shown is not saved (KnobI::areExpressionsShownOnly())
        const bool savesExpressions = !knob->areExpressionsShownOnly();
        for (int i = 0; i < _dimension; ++i) {
            _expressions.push_back( savesExpressions ? std::make_pair( knob->getExpression(i), knob->isExpressionUsingRetVariable(i) ) :
                                    std::make_pair( std::string(), false ) );
            _values[i].initForSave(_knob, i, _expressions[i].second, _expressions[i].first);
            _masters.push_back(_values[i]._master);
        }



        _masterIsAlias = isAliasOfAKnobInTheProject(*knob);

        _isUserKnob = knob->isUserKnob();
        _label = knob->getLabel();
        _triggerNewLine = knob->isNewLineActivated();
        _evaluatesOnChange = knob->getEvaluateOnChange();
        _isPersistent = knob->getIsPersistent();
        _animationEnabled = knob->isAnimationEnabled();
        _tooltip = knob->getHintToolTip();

        KnobChoice* isChoice = dynamic_cast<KnobChoice*>( _knob.get() );
        if (isChoice) {
            ChoiceExtraData* extraData = new ChoiceExtraData;
            std::vector<ChoiceOption> options = isChoice->getEntries_mt_safe();
            extraData->_entries.resize(options.size());
            extraData->_helpStrings.resize(options.size());
            for (std::size_t i = 0; i < options.size(); ++i) {
                extraData->_entries[i] = options[i].id;
                extraData->_helpStrings[i] = options[i].tooltip;
            }
            extraData->_dimensionChoiceStrings.resize(_dimension);
            for (int i = 0; i < _dimension; ++i) {
                // the option of the saved index (ValueSerialization::save())
                int idx = isChoice->getValueWithQueuedSets(i);
                if ( (idx >= 0) && ( idx < (int)extraData->_entries.size() ) ) {
                    extraData->_dimensionChoiceStrings[i] = extraData->_entries[idx];
                }
            }
            // a saved option that the menu doesn't have yet (a layer of an input that is not there): the index is
            // not an option, or another one
            const std::string pending = isChoice->getPendingOptionID();
            if ( !pending.empty() && !extraData->_dimensionChoiceStrings.empty() ) {
                extraData->_dimensionChoiceStrings[0] = pending;
            } else if ( !extraData->_dimensionChoiceStrings.empty() ) {
                // the option of a menu restored by its saved index, which a load or a script set and the menu doesn't
                // have yet (KnobChoice::getSavedOptionID()): the menu shows the option at the index until the plug-in
                // adds it (#2728). A copy taken in between (a decoder that a Python project creates again from the
                // state of its node, #2723) keeps it, and the copy's load selects it once the plug-in adds it.
                const std::string saved = isChoice->getSavedOptionID();
                if ( !saved.empty() && (extraData->_dimensionChoiceStrings[0] != saved) ) {
                    extraData->_dimensionChoiceStrings[0] = saved;
                }
            }
            extraData->_choiceString = extraData->_dimensionChoiceStrings.empty() ? std::string() : extraData->_dimensionChoiceStrings[0];
            extraData->_keyframeChoiceStrings = isChoice->getKeyframeOptionIDs();
            _extraData = extraData;
        }
        if (_isUserKnob) {
            KnobString* isString = dynamic_cast<KnobString*>( _knob.get() );
            if (isString) {
                TextExtraData* extraData = new TextExtraData;
                extraData->label = isString->isLabel();
                extraData->multiLine = isString->isMultiLine();
                extraData->richText = isString->usesRichText();
                _extraData = extraData;
            }
            KnobDouble* isDbl = dynamic_cast<KnobDouble*>( _knob.get() );
            KnobInt* isInt = dynamic_cast<KnobInt*>( _knob.get() );
            KnobColor* isColor = dynamic_cast<KnobColor*>( _knob.get() );
            if (isDbl || isInt || isColor) {
                ValueExtraData* extraData = new ValueExtraData;
                if (isDbl) {
                    extraData->min = isDbl->getMinimum();
                    extraData->max = isDbl->getMaximum();
                    extraData->dmin = isDbl->getDisplayMinimum();
                    extraData->dmax = isDbl->getDisplayMaximum();
                    for (int i = 0; i < isDbl->getDimension(); ++i) {
                        extraData->valueIsNormalized.push_back( static_cast<int>( isDbl->getValueIsNormalized(i) ) );
                        extraData->defaultValueIsNormalized.push_back( static_cast<int>( isDbl->getDefaultValueIsNormalized(i) ) );
                    }
                } else if (isInt) {
                    extraData->min = isInt->getMinimum();
                    extraData->max = isInt->getMaximum();
                    extraData->dmin = isInt->getDisplayMinimum();
                    extraData->dmax = isInt->getDisplayMaximum();
                } else if (isColor) {
                    extraData->min = isColor->getMinimum();
                    extraData->max = isColor->getMaximum();
                    extraData->dmin = isColor->getDisplayMinimum();
                    extraData->dmax = isColor->getDisplayMaximum();
                }
                KeyframeTypeEnum interp = eKeyframeTypeNone;
                if ( _knob->getDefaultKeyFrameInterpolation(&interp) ) {
                    extraData->keyFrameInterpolation = static_cast<int>(interp);
                }
                _extraData = extraData;
            }

            KnobFile* isFile = dynamic_cast<KnobFile*>( _knob.get() );
            KnobOutputFile* isOutFile = dynamic_cast<KnobOutputFile*>( _knob.get() );
            if (isFile || isOutFile) {
                FileExtraData* extraData = new FileExtraData;
                extraData->useSequences = isFile ? isFile->isInputImageFile() : isOutFile->isOutputImageFile();
                _extraData = extraData;
            }

            KnobPath* isPath = dynamic_cast<KnobPath*>( _knob.get() );
            if (isPath) {
                PathExtraData* extraData = new PathExtraData;
                extraData->multiPath = isPath->isMultiPath();
                _extraData = extraData;
            }
        }
    } // initialize

    ///Constructor used to deserialize: It will try to deserialize the next knob in the archive
    ///into a knob of the holder. If it couldn't find a knob with the same name as it was serialized
    ///this the deserialization will not succeed.
    KnobSerialization()
        : _knob()
        , _dimension(0)
        , _masters()
        , _masterIsAlias(false)
        , _extraData(NULL)
        , _isUserKnob(false)
        , _label()
        , _triggerNewLine(false)
        , _evaluatesOnChange(false)
        , _isPersistent(false)
        , _animationEnabled(false)
        , _tooltip()
        , _useHostOverlay(false)
        , _version(KNOB_SERIALIZATION_VERSION)
    {
    }

    ~KnobSerialization() { delete _extraData; }

    /**
     * @brief A copy that shares nothing with this serialization but its knob, whose values it saves: its own extra
     * data, links and expressions, which setLinksAndExpressionsFrom() may change while this one is saved (see
     * PlaceholderNode::refreshLinksAndExpressions()).
     **/
    KnobSerializationPtr clone() const
    {
        return KnobSerializationPtr( new KnobSerialization(*this) );
    }

    virtual KnobSerializationBasePtr copy() const OVERRIDE FINAL
    {
        return clone();
    }

private:
    // (clone(): _extraData is owned, and each value points to its serialization)
    KnobSerialization(const KnobSerialization& other)
        : KnobSerializationBase()
        , _knob(other._knob)
        , _typeName(other._typeName)
        , _dimension(other._dimension)
        , _masters(other._masters)
        , _masterIsAlias(other._masterIsAlias)
        , _expressions(other._expressions)
        , parametricCurves(other.parametricCurves)
        , _extraData(other._extraData ? other._extraData->clone() : NULL)
        , _isUserKnob(other._isUserKnob)
        , _label(other._label)
        , _triggerNewLine(other._triggerNewLine)
        , _evaluatesOnChange(other._evaluatesOnChange)
        , _isPersistent(other._isPersistent)
        , _animationEnabled(other._animationEnabled)
        , _tooltip(other._tooltip)
        , _useHostOverlay(other._useHostOverlay)
        , _values(other._values)
        , _version(other._version)
    {
        for (std::vector<ValueSerialization>::iterator it = _values.begin(); it != _values.end(); ++it) {
            if (it->_serialization) {
                it->_serialization = this;
            }
        }
    }

    KnobSerialization& operator=(const KnobSerialization&) = delete;

public:

    /**
     * @brief Store the links, which can be restored once all Nodes and Knobs have been created, using KnobI::restoreLinks()
     **/
    void storeKnobLinks(const KnobIPtr & knob);

    /**
     * @brief This function cannot be called until all knobs of the project have been created.
     **/
    void restoreExpressions(const KnobIPtr & knob,
                            const std::map<std::string, std::string>& oldNewScriptNamesMapping);

    /**
     * @brief For a serialization that was loaded and is saved again (see PlaceholderNode): the links and the
     * expressions of each dimension become those that knob, which was restored from it, has now (e.g. after a
     * rename of the node that they name). The values stay as loaded.
     **/
    void setLinksAndExpressionsFrom(const KnobIPtr & knob)
    {
        const int n = std::min( (int)_values.size(), knob->getDimension() );

        for (int i = 0; i < n; ++i) {
            _values[i].setLinkAndExpressionFrom(knob, i);
        }
        _masterIsAlias = isAliasOfAKnobInTheProject(*knob);
        // and those that a restore from this serialization reads (storeKnobLinks(), restoreExpressions()), as a
        // serialization made from knob has them (initialize()): e.g. a copy of the node pasted after a rename of a
        // node that they name
        _masters.clear();
        _expressions.clear();
        for (std::vector<ValueSerialization>::const_iterator it = _values.begin(); it != _values.end(); ++it) {
            _masters.push_back(it->_master);
            _expressions.push_back( std::make_pair(it->_expression, it->_exprHasRetVar) );
        }
    }

    /**
     * @brief For a project file: the value of each dimension of a file parameter (KnobFile, KnobOutputFile) that the
     * save writes, pathToSave() of its value (a path in the folder of a project path is saved through it, e.g.
     * [Project]/a.exr), if it differs. The knob itself doesn't change.
     **/
    void setFilePathsToSave(const std::function<std::string(const std::string&)>& pathToSave);

    /// Whether a dimension was saved with a link (or as an alias) or an expression (storeKnobLinks(), restoreExpressions())
    bool hasLinksOrExpressions() const
    {
        if ( _masterIsAlias && !_masters.empty() ) {
            return true;
        }

        const bool linked = std::any_of( _masters.begin(), _masters.end(), [](const MasterSerialization & m) {
            return m.masterDimension != -1;
        } );
        const bool hasExpression = std::any_of( _expressions.begin(), _expressions.end(), [](const std::pair<std::string, bool>& e) {
            return !e.first.empty();
        } );

        return linked || hasExpression;
    }

    virtual KnobIPtr getKnob() const OVERRIDE FINAL
    {
        return _knob;
    }

    virtual const std::string& getName() const OVERRIDE FINAL
    {
        return _knob->getName();
    }

    static KnobIPtr createKnob(const std::string & typeName, int dimension);
    const TypeExtraData* getExtraData() const { return _extraData; }

    /// The option ID of the value of a menu, which its load looks for first (Node::loadKnob()): e.g. for a value
    /// converted from a parameter of another type (Engine/NodeUpgrade.cpp)
    void setChoiceOptionID(const std::string& optionID)
    {
        ChoiceExtraData* data = dynamic_cast<ChoiceExtraData*>(_extraData);
        if (data) {
            data->_choiceString = optionID;
            if ( !data->_dimensionChoiceStrings.empty() ) {
                data->_dimensionChoiceStrings[0] = optionID;
            }
        }
    }

    bool isPersistent() const
    {
        return _isPersistent;
    }

    bool getEvaluatesOnChange() const
    {
        return _evaluatesOnChange;
    }

    bool isAnimationEnabled() const
    {
        return _animationEnabled;
    }

    bool triggerNewLine() const
    {
        return _triggerNewLine;
    }

    bool isUserKnob() const
    {
        return _isUserKnob;
    }

    std::string getLabel() const
    {
        return _label;
    }

    std::string getHintToolTip() const
    {
        return _tooltip;
    }

    bool getUseHostOverlayHandle() const
    {
        return _useHostOverlay;
    }

private:
};


template <typename T>
KnobSerializationPtr
createDefaultValueForParam(const std::string& paramName,
                           const T& value0,
                           const T& value1)
{
    std::shared_ptr< Knob<T> > knob = std::make_shared<Knob<T> >(NULL, paramName, 2, false);

    knob->populate();
    knob->setName(paramName);
    knob->setValues(value0, value1, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    KnobSerializationPtr ret = std::make_shared<KnobSerialization>(knob);

    return ret;
}

template <typename T>
KnobSerializationPtr
createDefaultValueForParam(const std::string& paramName,
                           const T& value)
{
    std::shared_ptr< Knob<T> > knob = std::make_shared<Knob<T> >(NULL, paramName, 1, false);

    knob->populate();
    knob->setName(paramName);
    knob->setValue(value);
    KnobSerializationPtr ret = std::make_shared<KnobSerialization>(knob);

    return ret;
}

///Used by Groups and Pages for serialization of User knobs, to maintain their layout.
class GroupKnobSerialization
    : public KnobSerializationBase
{
    KnobIPtr _knob;
    std::list<KnobSerializationBasePtr> _children;
    std::string _name, _label;
    bool _secret;
    bool _isSetAsTab; //< only valid for groups
    bool _isOpened; //< only for groups

public:

    GroupKnobSerialization(const KnobIPtr& knob)
        : _knob(knob)
        , _children()
        , _name()
        , _label()
        , _secret(false)
        , _isSetAsTab(false)
        , _isOpened(false)
    {
        KnobGroup* isGrp = dynamic_cast<KnobGroup*>( knob.get() );
        KnobPage* isPage = dynamic_cast<KnobPage*>( knob.get() );

        assert(isGrp || isPage);

        _name = knob->getName();
        _label = knob->getLabel();
        _secret = _knob->getIsSecret();

        if (isGrp) {
            _isSetAsTab = isGrp->isTab();
            _isOpened = isGrp->getValue();
        }

        KnobsVec children;

        if (isGrp) {
            children = isGrp->getChildren();
        } else if (isPage) {
            children = isPage->getChildren();
        }
        for (U32 i = 0; i < children.size(); ++i) {
            if (isPage) {
                ///If page, check that the child is a top level child and not child of a sub-group
                ///otherwise let the sub group register the child
                KnobIPtr parent = children[i]->getParentKnob();
                if (parent.get() != isPage) {
                    continue;
                }
            }
            KnobGroupPtr isGrp = std::dynamic_pointer_cast<KnobGroup>(children[i]);
            if (isGrp) {
                GroupKnobSerializationPtr serialisation = std::make_shared<GroupKnobSerialization>(isGrp);
                _children.push_back(serialisation);
            } else {
                //KnobChoice* isChoice = dynamic_cast<KnobChoice*>(children[i].get());
                //bool copyKnob = false;//isChoice != NULL;
                KnobSerializationPtr serialisation = std::make_shared<KnobSerialization>(children[i]);
                _children.push_back(serialisation);
            }
        }
    }

    GroupKnobSerialization()
        : _knob()
        , _children()
        , _name()
        , _label()
        , _secret(false)
        , _isSetAsTab(false)
        , _isOpened(false)
    {
    }

    ~GroupKnobSerialization()
    {
    }

    // A copy of the page or group with copies of its children (KnobSerialization::clone())
    GroupKnobSerializationPtr clone() const
    {
        GroupKnobSerializationPtr group = std::make_shared<GroupKnobSerialization>(*this);

        group->_children.clear();
        for (std::list<KnobSerializationBasePtr>::const_iterator it = _children.begin(); it != _children.end(); ++it) {
            group->_children.push_back( (*it)->copy() );
        }

        return group;
    }

    virtual KnobSerializationBasePtr copy() const OVERRIDE FINAL
    {
        return clone();
    }

    const std::list<KnobSerializationBasePtr>& getChildren() const
    {
        return _children;
    }

    virtual KnobIPtr getKnob() const OVERRIDE FINAL
    {
        return _knob;
    }

    virtual const std::string& getName() const OVERRIDE FINAL
    {
        return _name;
    }

    const std::string& getLabel() const
    {
        return _label;
    }

    bool isSecret() const
    {
        return _secret;
    }

    bool isOpened() const
    {
        return _isOpened;
    }

    bool isSetAsTab() const
    {
        return _isSetAsTab;
    }

private:

    friend class ::boost::serialization::access;
    template<class Archive>
    void save(Archive & ar,
              const unsigned int /*version*/) const
    {
        // no _knob for a page loaded from a file and saved again (the user pages of a PlaceholderNode): the save only
        // writes the members
        ar & ::boost::serialization::make_nvp("Name", _name);
        ar & ::boost::serialization::make_nvp("Label", _label);
        ar & ::boost::serialization::make_nvp("Secret", _secret);
        ar & ::boost::serialization::make_nvp("IsTab", _isSetAsTab);
        ar & ::boost::serialization::make_nvp("IsOpened", _isOpened);
        int nbChildren = (int)_children.size();
        ar & ::boost::serialization::make_nvp("NbChildren", nbChildren);
        for (std::list<KnobSerializationBasePtr>::const_iterator it = _children.begin();
             it != _children.end(); ++it) {
            GroupKnobSerialization* isGrp = dynamic_cast<GroupKnobSerialization*>( it->get() );
            KnobSerialization* isRegularKnob = dynamic_cast<KnobSerialization*>( it->get() );
            assert(isGrp || isRegularKnob);

            std::string type;
            if (isGrp) {
                type = "Group";
            } else {
                type = "Regular";
            }
            ar & ::boost::serialization::make_nvp("Type", type);
            if (isGrp) {
                ar & ::boost::serialization::make_nvp("item", *isGrp);
            } else {
                ar & ::boost::serialization::make_nvp("item", *isRegularKnob);
            }
        }
    }

    template<class Archive>
    void load(Archive & ar,
              const unsigned int /*version*/)
    {
        assert(!_knob);
        ar & ::boost::serialization::make_nvp("Name", _name);
        ar & ::boost::serialization::make_nvp("Label", _label);
        ar & ::boost::serialization::make_nvp("Secret", _secret);
        ar & ::boost::serialization::make_nvp("IsTab", _isSetAsTab);
        ar & ::boost::serialization::make_nvp("IsOpened", _isOpened);
        int nbChildren;
        ar & ::boost::serialization::make_nvp("NbChildren", nbChildren);
        for (int i = 0; i < nbChildren; ++i) {
            std::string type;
            ar & ::boost::serialization::make_nvp("Type", type);

            if (type == "Group") {
                GroupKnobSerializationPtr knob = std::make_shared<GroupKnobSerialization>();
                ar & ::boost::serialization::make_nvp("item", *knob);
                _children.push_back(knob);
            } else {
                KnobSerializationPtr knob = std::make_shared<KnobSerialization>();
                ar & ::boost::serialization::make_nvp("item", *knob);
                _children.push_back(knob);
            }
        }
    } // load

    BOOST_SERIALIZATION_SPLIT_MEMBER()
};

// A copy of the serializations, which keeps the values of the knobs at the time of the call, unlike the serializations
// themselves, which read them when they are written (ReadNode and WriteNode keep the parameters of their decoder or
// encoder this way while they replace it)
std::list<KnobSerializationPtr> copyKnobSerializations(const std::list<KnobSerializationPtr>& serialized);

/**
 * @brief Restores the loaded menu knob from serialization, the serialization of a menu, by the saved option ID of its
 * value and of its keyframes (ChoiceExtraData), as KnobChoice::choiceRestorationId() and choiceRestoration() find them,
 * rather than by the saved index, whose option may have moved. Does nothing and returns false if serialization is not
 * the serialization of a menu.
 **/
bool restoreChoiceByOptionID(KnobChoice& knob, const KnobSerialization& serialization);

/**
 * @brief Runs load(), which loads serialization into knob. A string knob gets the stricter rule of
 * KnobString::isCallbackNameOnly() (true) while its text changes, so that no thread runs the new text with the rule of
 * the old one, then the loaded rule: that of the serialization's knob, which is the knob that was saved for a
 * serialization made in memory (an undo, a duplicate), and for a serialization read from a file, true if Natron 2.6 or
 * later saved it (a version above 14, that of Natron 2.5: KnobSerialization::load()). A text that load() left as it
 * was (a PyPlug's) keeps its own rule.
 **/
void loadKnobWithCallbackRule(KnobI& knob, const KnobSerialization& serialization, const std::function<void()>& load);

NATRON_NAMESPACE_EXIT

BOOST_CLASS_VERSION(NATRON_NAMESPACE::KnobSerialization, KNOB_SERIALIZATION_VERSION)
BOOST_CLASS_VERSION(NATRON_NAMESPACE::ValueSerialization, VALUE_SERIALIZATION_VERSION)
BOOST_CLASS_VERSION(NATRON_NAMESPACE::MasterSerialization, MASTER_SERIALIZATION_VERSION)

#endif // KNOBSERIALIZATION_H
