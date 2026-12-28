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

#include "KnobSerialization.h"

#include <iostream>

#include <algorithm> // min, max
#include <cassert>
#include <sstream>
#include <stdexcept>

#include <ofxNatron.h>

#include <QDateTime>
#include <QDebug>


#include "Global/StrUtils.h"

#include "Engine/Knob.h"
#include "Engine/Curve.h"
#include "Engine/Node.h"
#include "Engine/EffectInstance.h"
#include "Engine/ExpressionNodeNames.h"
#include "Engine/AppInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/TrackMarker.h"
#include "Engine/TrackerContext.h"


NATRON_NAMESPACE_ENTER

ValueSerialization::ValueSerialization()
: _serialization(0)
, _knob()
, _dimension(0)
, _master()
, _expression()
, _exprHasRetVar(false)
{

}

ValueSerialization::ValueSerialization(KnobSerializationBase* serialization,
                                       const KnobIPtr & knob,
                                       int dimension)
    : _serialization(serialization)
    , _knob(knob)
    , _dimension(dimension)
    , _master()
    , _expression()
    , _exprHasRetVar(false)
{
}

void
ValueSerialization::initForLoad(KnobSerializationBase* serialization,
                 const KnobIPtr & knob,
                 int dimension)
{
    _serialization = serialization;
    _knob = knob;
    _dimension = dimension;
}

ValueSerialization::ValueSerialization(const KnobIPtr & knob,
                                       int dimension,
                                       bool exprHasRetVar,
                                       const std::string& expr)
    : _serialization(0)
    , _knob()
    , _dimension(0)
    , _master()
    , _expression()
    , _exprHasRetVar(false)
{
    initForSave(knob, dimension, exprHasRetVar, expr);
}

void
ValueSerialization::initForSave(const KnobIPtr & knob,
                 int dimension,
                 bool exprHasRetVar,
                 const std::string& expr)
{
    _knob = knob;
    _dimension = dimension;
    _expression = expr;
    _exprHasRetVar = exprHasRetVar;
    setMasterFrom(knob, dimension);
}

void
ValueSerialization::setLinkAndExpressionFrom(const KnobIPtr & knob,
                                             int dimension)
{
    // an expression that is only shown is not saved (KnobI::areExpressionsShownOnly())
    if ( !knob->areExpressionsShownOnly() ) {
        _expression = knob->getExpression(dimension);
        _exprHasRetVar = knob->isExpressionUsingRetVariable(dimension);
    }
    setMasterFrom(knob, dimension);
}

void
ValueSerialization::setMasterFrom(const KnobIPtr & knob,
                                  int dimension)
{
    _hasMaster = knob->isSlave(dimension);
    _master = MasterSerialization();

    std::pair<int, KnobIPtr> m = knob->getMaster(dimension);

    if ( m.second && isKnobOfDeletedNode(*m.second) ) {
        // a link to a node that was deleted, but is kept for undo (Node::deactivate() keeps the links of its parent
        // Group's knobs to it): the file doesn't have that node, saved as no link, with the value (#2450)
        _hasMaster = false;
        m = std::make_pair( -1, KnobIPtr() );
    }

    if ( m.second && !knob->isMastersPersistenceIgnored() ) {
        _master.masterDimension = m.first;
        NamedKnobHolder* holder = dynamic_cast<NamedKnobHolder*>( m.second->getHolder() );
        assert(holder);

        TrackMarker* isMarker = dynamic_cast<TrackMarker*>(holder);
        if (isMarker) {
            _master.masterTrackName = isMarker->getScriptName_mt_safe();
            _master.masterNodeNameFull = isMarker->getContext()->getNode()->getFullyQualifiedName();
            _master.masterNodeName = isMarker->getContext()->getNode()->getScriptName_mt_safe();
        } else {
            // coverity[dead_error_line]
            _master.masterNodeNameFull = holder ? holder->getFullyQualifiedName() : "";
            _master.masterNodeName = holder ? holder->getScriptName_mt_safe() : "";
        }
        _master.masterKnobName = m.second->getName();
    } else {
        _master.masterDimension = -1;
    }

}

void
KnobSerialization::setFilePathsToSave(const std::function<std::string(const std::string&)>& pathToSave)
{
    // (a knob without a holder is the one of a serialization that was loaded and is saved again: its raw value, as
    // ValueSerialization::save() writes it)
    const KnobFile* isFile = dynamic_cast<const KnobFile*>( _knob.get() );
    const KnobOutputFile* isOutputFile = dynamic_cast<const KnobOutputFile*>( _knob.get() );
    if (!isFile && !isOutputFile) {
        return;
    }
    KnobStringBase* isString = dynamic_cast<KnobStringBase*>( _knob.get() );
    assert(isString);
    if (!isString) {
        return;
    }
    const bool loadedValue = !_knob->getHolder();
    for (std::size_t i = 0; i < _values.size(); ++i) {
        const int dim = static_cast<int>(i);
        // value: the one that save() writes unless it differs from saved, the path as the file has it. pathToSave()
        // takes the value that the parameter has after the render that queued its last change (file paths only, this
        // function), which a save to another folder makes relative to it ([Project]): getValue() is the value before
        // that change from another thread, and from the main thread too when another thread queued it, relative to the
        // old folder (#3143)
        const std::string value = loadedValue ? isString->getRawValue(dim) : isString->getValue(dim);
        const std::string saved = pathToSave( loadedValue ? value : isString->getValueIncludingQueued(dim) );
        if (saved != value) {
            _values[i]._hasSavedString = true;
            _values[i]._savedString = saved;
        }
    }
}

void
ValueSerialization::setChoiceExtraLabel(const std::string& label)
{
    assert(_serialization);
    _serialization->setChoiceExtraString(label);
}

KnobIPtr
KnobSerialization::createKnob(const std::string & typeName,
                              int dimension)
{
    KnobIPtr ret;

    if ( typeName == KnobInt::typeNameStatic() ) {
        ret = std::make_shared<KnobInt>((KnobHolder*)NULL, std::string(), dimension, false);
    } else if ( typeName == KnobBool::typeNameStatic() ) {
        ret = std::make_shared<KnobBool>((KnobHolder*)NULL, std::string(), dimension, false);
    } else if ( typeName == KnobDouble::typeNameStatic() ) {
        ret = std::make_shared<KnobDouble>((KnobHolder*)NULL, std::string(), dimension, false);
    } else if ( typeName == KnobChoice::typeNameStatic() ) {
        ret = std::make_shared<KnobChoice>((KnobHolder*)NULL, std::string(), dimension, false);
    } else if ( typeName == KnobString::typeNameStatic() ) {
        ret = std::make_shared<KnobString>((KnobHolder*)NULL, std::string(), dimension, false);
    } else if ( typeName == KnobBytes::typeNameStatic() ) {
        ret = std::make_shared<KnobBytes>((KnobHolder*)NULL, std::string(), dimension, false);
    } else if ( typeName == KnobParametric::typeNameStatic() ) {
        ret = std::make_shared<KnobParametric>((KnobHolder*)NULL, std::string(), dimension, false);
    } else if ( typeName == KnobColor::typeNameStatic() ) {
        ret = std::make_shared<KnobColor>((KnobHolder*)NULL, std::string(), dimension, false);
    } else if ( typeName == KnobPath::typeNameStatic() ) {
        ret = std::make_shared<KnobPath>((KnobHolder*)NULL, std::string(), dimension, false);
    } else if ( typeName == KnobLayers::typeNameStatic() ) {
        ret = std::make_shared<KnobLayers>((KnobHolder*)NULL, std::string(), dimension, false);
    } else if ( typeName == KnobFile::typeNameStatic() ) {
        ret = std::make_shared<KnobFile>((KnobHolder*)NULL, std::string(), dimension, false);
    } else if ( typeName == KnobOutputFile::typeNameStatic() ) {
        ret = std::make_shared<KnobOutputFile>((KnobHolder*)NULL, std::string(), dimension, false);
    } else if ( typeName == KnobButton::typeNameStatic() ) {
        ret = std::make_shared<KnobButton>((KnobHolder*)NULL, std::string(), dimension, false);
    } else if ( typeName == KnobSeparator::typeNameStatic() ) {
        ret = std::make_shared<KnobSeparator>((KnobHolder*)NULL, std::string(), dimension, false);
    } else if ( typeName == KnobGroup::typeNameStatic() ) {
        ret = std::make_shared<KnobGroup>((KnobHolder*)NULL, std::string(), dimension, false);
    } else if ( typeName == KnobPage::typeNameStatic() ) {
        ret = std::make_shared<KnobPage>((KnobHolder*)NULL, std::string(), dimension, false);
    }

    if (ret) {
        ret->populate();
    }

    return ret;
}

// declared in KnobTypes.h
KnobIPtr
createKnobCopy(const KnobIPtr & originalKnob)
{
    const std::string & typeName = originalKnob->typeName();

    // only the knobs that hold values: KnobLayers (the project's Default Layers, a table of strings) holds one, and
    // Restore Defaults in the Project Settings panel copies it to undo the reset (#2787)
    if ( (typeName == KnobButton::typeNameStatic()) || (typeName == KnobSeparator::typeNameStatic()) ||
         (typeName == KnobGroup::typeNameStatic()) || (typeName == KnobPage::typeNameStatic()) ) {
        return KnobIPtr();
    }
    KnobIPtr copy = KnobSerialization::createKnob( typeName, originalKnob->getDimension() );
    if (copy) {
        ///make a clone of the original knob at that time and stash it
        copy->clone(originalKnob);
    }

    return copy;
}


void
KnobSerialization::restoreBytesKnob()
{
    KnobString* isString = dynamic_cast<KnobString*>( _knob.get() );

    if ( !isString || (_typeName != KnobString::typeNameStatic()) || (_knob->getDimension() != 1) || _isUserKnob ||
         _knob->isAnimated(0) ) {
        return;
    }
    const std::string value = isString->getValue(0);
    const std::string def = isString->getDefaultValue(0);
    if ( !KnobBytes::isSerializedBytes(value) || !KnobBytes::isSerializedBytes(def) ) {
        return;
    }
    KnobBytesPtr bytes = std::make_shared<KnobBytes>( (KnobHolder*)NULL, std::string(), 1, false );
    bytes->populate();
    bytes->setName( _knob->getName() );
    bytes->setSecret( _knob->getIsSecret() );
    bytes->setEnabled( 0, _knob->isEnabled(0) );
    std::string defData, data;
    if ( !KnobBytes::decodeFromSerialization(def, &defData) ) {
        std::cerr << _knob->getName() << ": Warning: the default value in the project is not valid base64, ignoring it" << std::endl;
        defData.clear();
    }
    bytes->setDefaultValueWithoutApplying(defData, 0);
    if ( !KnobBytes::decodeFromSerialization(value, &data) ) {
        // no garbage: the value is the default
        std::cerr << _knob->getName() << ": Warning: the value in the project is not valid base64, using the default value" << std::endl;
        data = defData;
    }
    bytes->setValue(data, ViewIdx(0), 0);
    _knob = bytes;
    _typeName = KnobBytes::typeNameStatic();
    for (std::size_t i = 0; i < _values.size(); ++i) {
        _values[i]._knob = bytes;
    }
}

void
reportKnobSerializationWarning(const std::string& knobName,
                               const std::string& message)
{
    std::cerr << knobName << ": Warning: " << message << std::endl;
    if (appPTR) {
        appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( knobName.c_str() ), QDateTime::currentDateTime(),
                                         QString::fromUtf8( ( "Warning: " + message ).c_str() ), false, LogEntry::LogEntryColor(),
                                         true /*printed*/ );
    }
}

void
reportKnobWarning(const KnobI& knob,
                  const QString& message)
{
    const NamedKnobHolder* holder = dynamic_cast<const NamedKnobHolder*>( knob.getHolder() );
    const QString node = holder ? QString::fromUtf8( holder->getFullyQualifiedName().c_str() ) : QString();

    // printed, e.g. by NatronRenderer, and in the log, as reportKnobSerializationWarning() does
    std::cerr << node.toStdString() << ": " << message.toStdString() << std::endl;
    appPTR->writeToErrorLog_mt_safe( node, QDateTime::currentDateTime(), message, false, LogEntry::LogEntryColor(), true /*printed*/ );
}

void
KnobSerialization::storeKnobLinks(const KnobIPtr & knob)
{
    if (_masterIsAlias) {
        /*
         * _masters can be empty for example if we expand a group: the slaved knobs are no longer slaves
         */
        if ( !_masters.empty() ) {
            const std::string& aliasNodeNameFull = _masters.front().masterNodeNameFull;
            const std::string& aliasNodeName = _masters.front().masterNodeName;
            const std::string& masterTrackName  = _masters.front().masterTrackName;
            const std::string& aliasKnobName = _masters.front().masterKnobName;
            knob->storeLink(-1, aliasNodeNameFull, aliasNodeName, masterTrackName, aliasKnobName, -1);
        }
    } else {
        assert( _masters.size() == static_cast<std::size_t>(_dimension) );
        int slaveDim = 0;
        for (std::list<MasterSerialization>::iterator it = _masters.begin(); it != _masters.end(); ++it, ++slaveDim) {
            if (it->masterDimension != -1) {
                knob->storeLink(slaveDim, it->masterNodeNameFull, it->masterNodeName, it->masterTrackName, it->masterKnobName, it->masterDimension);
            }
        }
    }
}



void
KnobSerialization::restoreExpressions(const KnobIPtr & knob,
                                      const std::map<std::string, std::string>& oldNewScriptNamesMapping)
{
    int dims = std::min( knob->getDimension(), _knob->getDimension() );

    try {
        for (int i = 0; i < dims; ++i) {
            if ( !_expressions[i].first.empty() ) {
                // the script-names that we know have changed, where they are whole names (Merge1, not in Merge10)
                const std::string expr = renameNodesInExpression(_expressions[i].first, oldNewScriptNamesMapping, eExpressionNodeNamesTopLevel);
                knob->restoreExpression(i, expr, _expressions[i].second);
            }
        }
    } catch (const std::exception& e) {
        QString err = QString::fromUtf8("Failed to restore expression: %1").arg( QString::fromUtf8( e.what() ) );
        appPTR->writeToErrorLog_mt_safe(QString::fromUtf8( knob->getName().c_str() ), QDateTime::currentDateTime(), err);
    }
}

void
KnobSerialization::setChoiceExtraString(const std::string& label)
{
    assert(_extraData);
    ChoiceExtraData* cData = dynamic_cast<ChoiceExtraData*>(_extraData);
    assert(cData);
    if (cData) {
        cData->_choiceString = label;
    }
}

static bool
startsWith(const std::string& str,
           const std::string& prefix)
{
    return str.substr( 0, prefix.size() ) == prefix;
    // case insensitive version:
    //return ci_string(str.substr(0,prefix.size()).c_str()) == prefix.c_str();
}

static bool
endsWith(const std::string &str,
         const std::string &suffix)
{
    return ( ( str.size() >= suffix.size() ) &&
            (str.compare(str.size() - suffix.size(), suffix.size(), suffix) == 0) );
}

static bool
equalsStringCaseSensitive(const std::string& str1, const std::string& str2)
{
    return str1 == str2;
}

static bool
equalsStringCaseInsensitive(const std::string& str1, const std::string& str2)
{
    return StrUtils::iequals(str1, str2);
}

typedef bool (*stringFuncPtr)(const std::string&,const std::string&);

NATRON_NAMESPACE_ANONYMOUS_ENTER

struct FilterMatcher
{
    // The second string parameter that is passed to the nameMatcher function
    std::string nameToMatch;

    // The function used to compare the knob name to detemrine if it matches the input or not
    stringFuncPtr func;
};

struct PluginMatch
{
    // The ID of the plug-in that is concerned by this filter.
    std::string pluginID;

    // The minimal version of the plug-in to which this filter can be applied
    // If -1 the filter is always applied on version below version max
    int pluginVersionMajorMin;
    int pluginVersionMinorMin;

    // The version of the plug-in up to which the filter must be applied
    // If these values are -1, the filter is always applied above version min
    int pluginVersionMajorMax;
    int pluginVersionMinorMax;

    stringFuncPtr func;
};

struct KnobMatch
{
    // List of plug-ins to which it applies to. If empty, applies to any plug-in
    std::list<PluginMatch> plugin;
    FilterMatcher filter;
};

struct NatronVersionMatch
{
    // The version of Natron up to which the filter must be applied.
    // If these values are -1, the filter is always applied.
    int vMajor, vMinor, vRev;

    NatronVersionMatch()
    : vMajor(-1)
    , vMinor(-1)
    , vRev(-1)
    {

    }
};


struct KnobNameFilter
{

    // All elements in the string will be checked, if one is matched, the filter applies.
    std::list<KnobMatch> filters;

    // If the string is matched using nameMatcher, this is the string that should replace it
    std::string replacement;

    // The version of Natron min/max for which it applies to.
    NatronVersionMatch natronVersionMin, natronVersionMax;

    KnobNameFilter()
    : filters()
    , replacement()
    , natronVersionMin()
    , natronVersionMax()
    {

    }
};

struct KnobChoiceOptionFilter
{

    // All elements in the string will be checked, if one is matched, the filter applies.
    std::list<KnobMatch> filters;
    std::list<FilterMatcher> optionFilters;

    // If the string is matched using nameMatcher, this is the string that should replace it
    std::string replacement;

    // The version of Natron min/max for which it applies to.
    NatronVersionMatch natronVersionMin, natronVersionMax;

    KnobChoiceOptionFilter()
    : filters()
    , optionFilters()
    , replacement()
    , natronVersionMin()
    , natronVersionMax()
    {

    }
};


static
PluginMatch&
addPluginMatch(KnobMatch& f,
               const std::string& pluginID,
               int pluginMajorMin = -1,
               int pluginMinorMin = -1,
               int pluginMajorMax = -1,
               int pluginMinorMax = -1)
{
    PluginMatch m = {pluginID, pluginMajorMin, pluginMinorMin, pluginMajorMax, pluginMinorMax, equalsStringCaseInsensitive};
    f.plugin.push_back(m);
    return f.plugin.back();
}


template <typename FILTER>
KnobMatch& addKnobFilter(FILTER& f, const std::string& nameToMatch, stringFuncPtr func)
{
    KnobMatch m;
    m.filter.nameToMatch = nameToMatch;
    m.filter.func = func;
    f.filters.push_back(m);
    return f.filters.back();
}

void addOptionFilter(KnobChoiceOptionFilter& f, const std::string& nameToMatch, stringFuncPtr func)
{
    FilterMatcher m = {nameToMatch, func};
    f.optionFilters.push_back(m);
}

template <typename FILTER>
void setNatronVersionMin(FILTER &f, int major = -1, int minor = -1, int rev = -1) {
    f.natronVersionMin.vMajor = major;
    f.natronVersionMin.vMinor = minor;
    f.natronVersionMin.vRev = rev;
}

template <typename FILTER>
void setNatronVersionMax(FILTER &f, int major = -1, int minor = -1, int rev = -1) {
    f.natronVersionMax.vMajor = major;
    f.natronVersionMax.vMinor = minor;
    f.natronVersionMax.vRev = rev;
}

class KnobNameFilters
{
public:

    std::vector<KnobNameFilter> filters;

    KnobNameFilters()
    {
        {
            KnobNameFilter f;
            f.replacement = kNatronOfxParamProcessR;
            {
                KnobMatch& m = addKnobFilter(f, "r", equalsStringCaseSensitive); // Natron 1.0
                {
                    PluginMatch& p = addPluginMatch(m, "fr.inria.");
                    p.func = startsWith;
                }
                {
                    PluginMatch& p = addPluginMatch(m, "net.sf.openfx.");
                    p.func = startsWith;
                }
            }
            {
                KnobMatch& m = addKnobFilter(f, "doRed", equalsStringCaseSensitive); // Natron 2.0-2.2 (Roto)
                {
                    PluginMatch& p = addPluginMatch(m, "fr.inria.");
                    p.func = startsWith;
                }
                {
                    PluginMatch& p = addPluginMatch(m, "net.sf.openfx.");
                    p.func = startsWith;
                }
            }
            setNatronVersionMax(f, 2, 2, 99);
            filters.push_back(f);
        }
        {
            KnobNameFilter f;
            f.replacement = kNatronOfxParamProcessG;
            {
                KnobMatch& m = addKnobFilter(f, "g", equalsStringCaseSensitive); // Natron 1.0
                {
                    PluginMatch& p = addPluginMatch(m, "fr.inria.");
                    p.func = startsWith;
                }
                {
                    PluginMatch& p = addPluginMatch(m, "net.sf.openfx.");
                    p.func = startsWith;
                }
            }
            {
                KnobMatch& m = addKnobFilter(f, "doGreen", equalsStringCaseSensitive); // Natron 2.0-2.2 (Roto)
                {
                    PluginMatch& p = addPluginMatch(m, "fr.inria.");
                    p.func = startsWith;
                }
                {
                    PluginMatch& p = addPluginMatch(m, "net.sf.openfx.");
                    p.func = startsWith;
                }
            }
            setNatronVersionMax(f, 2, 2, 99);
            filters.push_back(f);
        }
        {
            KnobNameFilter f;
            f.replacement = kNatronOfxParamProcessB;
            {
                KnobMatch& m = addKnobFilter(f, "b", equalsStringCaseSensitive); // Natron 1.0
                {
                    PluginMatch& p = addPluginMatch(m, "fr.inria.");
                    p.func = startsWith;
                }
                {
                    PluginMatch& p = addPluginMatch(m, "net.sf.openfx.");
                    p.func = startsWith;
                }
            }
            {
                KnobMatch& m = addKnobFilter(f, "doBlue", equalsStringCaseSensitive); // Natron 2.0-2.2 (Roto)
                {
                    PluginMatch& p = addPluginMatch(m, "fr.inria.");
                    p.func = startsWith;
                }
                {
                    PluginMatch& p = addPluginMatch(m, "net.sf.openfx.");
                    p.func = startsWith;
                }
            }
            setNatronVersionMax(f, 2, 2, 99);
            filters.push_back(f);
        }
        {
            KnobNameFilter f;
            f.replacement = kNatronOfxParamProcessA;
            {
                KnobMatch& m = addKnobFilter(f, "a", equalsStringCaseSensitive); // Natron 1.0
                {
                    PluginMatch& p = addPluginMatch(m, "fr.inria.");
                    p.func = startsWith;
                }
                {
                    PluginMatch& p = addPluginMatch(m, "net.sf.openfx.");
                    p.func = startsWith;
                }
            }
            {
                KnobMatch& m = addKnobFilter(f, "doAlpha", equalsStringCaseSensitive); // Natron 2.0-2.2 (Roto)
                {
                    PluginMatch& p = addPluginMatch(m, "fr.inria.");
                    p.func = startsWith;
                }
                {
                    PluginMatch& p = addPluginMatch(m, "net.sf.openfx.");
                    p.func = startsWith;
                }
            }
            setNatronVersionMax(f, 2, 2, 99);
            filters.push_back(f);
        }
        {
            // Premult and Unpremult used the host's channel selector of their Source input (Node::createChannelSelector())
            // until openfx-misc gave them their own plane choice (Natron 2.3): the saved plane goes to that choice
            KnobNameFilter f;
            f.replacement = "inputPlane";
            KnobMatch& m = addKnobFilter(f, "Source_channels", equalsStringCaseSensitive);
            addPluginMatch(m, "net.sf.openfx.Premult", 2);
            addPluginMatch(m, "net.sf.openfx.Unpremult", 2);
            setNatronVersionMax(f, 2, 2, 99);
            filters.push_back(f);
        }
        {
            // Shuffle's output layer was the host-named "outputChannels" (kNatronOfxParamOutputChannels) until
            // openfx-misc renamed it (13dbb4cf, first in Natron 2.3.0)
            KnobNameFilter f;
            f.replacement = "outputLayer";
            KnobMatch& m = addKnobFilter(f, kNatronOfxParamOutputChannels, equalsStringCaseSensitive);
            addPluginMatch(m, "net.sf.openfx.ShufflePlugin");
            setNatronVersionMax(f, 2, 2, 99);
            filters.push_back(f);
        }
    }
};

class KnobChoiceOptionFilters
{
public:

    std::vector<KnobChoiceOptionFilter> filters;

    KnobChoiceOptionFilters()
    {
        {
            KnobChoiceOptionFilter f;
            f.replacement = kNatronColorPlaneID;
            addKnobFilter(f, "outputChannels", equalsStringCaseSensitive);
            addKnobFilter(f, "channels", endsWith);
            setNatronVersionMax(f, 2, 2, 99);
            addOptionFilter(f, "RGBA", equalsStringCaseInsensitive);
            addOptionFilter(f, "RGB", equalsStringCaseInsensitive);
            addOptionFilter(f, "Alpha", equalsStringCaseInsensitive);
            addOptionFilter(f, "Color.RGBA", equalsStringCaseInsensitive);
            addOptionFilter(f, "Color.RGB", equalsStringCaseInsensitive);
            addOptionFilter(f, "Color.Alpha", equalsStringCaseInsensitive);
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f;
            f.replacement = kNatronBackwardMotionVectorsPlaneID "." kNatronMotionComponentsLabel;
            addKnobFilter(f, "outputChannels", equalsStringCaseSensitive);
            addKnobFilter(f, "channels", endsWith);
            setNatronVersionMax(f, 2, 2, 99);
            addOptionFilter(f, "Backward.Motion", equalsStringCaseInsensitive);
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f;
            f.replacement = kNatronForwardMotionVectorsPlaneID "." kNatronMotionComponentsLabel;
            addKnobFilter(f, "outputChannels", equalsStringCaseSensitive);
            addKnobFilter(f, "channels", endsWith);
            setNatronVersionMax(f, 2, 2, 99);
            addOptionFilter(f, "Forward.Motion", equalsStringCaseInsensitive);
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f;
            f.replacement = kNatronDisparityLeftPlaneID "." kNatronDisparityComponentsLabel;
            addKnobFilter(f, "outputChannels", equalsStringCaseSensitive);
            addKnobFilter(f, "channels", endsWith);
            setNatronVersionMax(f, 2, 2, 99);
            addOptionFilter(f, "DisparityLeft.Disparity", equalsStringCaseInsensitive);
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f;
            f.replacement = kNatronDisparityRightPlaneID "." kNatronDisparityComponentsLabel;
            addKnobFilter(f, "outputChannels", equalsStringCaseSensitive);
            addKnobFilter(f, "channels", endsWith);
            setNatronVersionMax(f, 2, 2, 99);
            addOptionFilter(f, "DisparityRight.Disparity", equalsStringCaseInsensitive);
            filters.push_back(f);
        }

        KnobChoiceOptionFilter channelsFilterBase;
        {
            KnobChoiceOptionFilter& f = channelsFilterBase;
            addKnobFilter(f, "maskChannel", startsWith);
            addKnobFilter(f, "premultChannel", equalsStringCaseSensitive);
            {
                KnobMatch& m = addKnobFilter(f, "channelU", equalsStringCaseSensitive);
                addPluginMatch(m, "net.sf.openfx.IDistort");
                addPluginMatch(m, "net.sf.openfx.STMap");
            }
            {
                KnobMatch& m = addKnobFilter(f, "channelV", equalsStringCaseSensitive);
                addPluginMatch(m, "net.sf.openfx.IDistort");
                addPluginMatch(m, "net.sf.openfx.STMap");
            }
            {
                // the Alpha Channel too: without it, a Natron 2.2 project's "UV.a" names no option, and the menu,
                // which keeps a missing option (kNatronOfxParamPropChoiceKeepsMissingOption), fails the render
                KnobMatch& m = addKnobFilter(f, "channelA", equalsStringCaseSensitive);
                addPluginMatch(m, "net.sf.openfx.IDistort");
                addPluginMatch(m, "net.sf.openfx.STMap");
            }
            {
                KnobMatch& m = addKnobFilter(f, "outputR", equalsStringCaseSensitive);
                addPluginMatch(m, "net.sf.openfx.ShufflePlugin", 2);
            }
            {
                KnobMatch& m = addKnobFilter(f, "outputG", equalsStringCaseSensitive);
                addPluginMatch(m, "net.sf.openfx.ShufflePlugin", 2);
            }
            {
                KnobMatch& m = addKnobFilter(f, "outputB", equalsStringCaseSensitive);
                addPluginMatch(m, "net.sf.openfx.ShufflePlugin", 2);
            }
            {
                KnobMatch& m = addKnobFilter(f, "outputA", equalsStringCaseSensitive);
                addPluginMatch(m, "net.sf.openfx.ShufflePlugin", 2);
            }
            setNatronVersionMax(f, 2, 2, 99);
        }
        {
            KnobChoiceOptionFilter f = channelsFilterBase;
            addOptionFilter(f, "RGBA.R", equalsStringCaseInsensitive);
            addOptionFilter(f, "UV.r", equalsStringCaseInsensitive);
            addOptionFilter(f, "red", equalsStringCaseInsensitive);
            addOptionFilter(f, "r", equalsStringCaseInsensitive);
            f.replacement = kNatronColorPlaneID ".R";
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f = channelsFilterBase;
            addOptionFilter(f, "RGBA.G", equalsStringCaseInsensitive);
            addOptionFilter(f, "UV.g", equalsStringCaseInsensitive);
            addOptionFilter(f, "green", equalsStringCaseInsensitive);
            addOptionFilter(f, "g", equalsStringCaseInsensitive);
            f.replacement = kNatronColorPlaneID ".G";
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f = channelsFilterBase;
            addOptionFilter(f, "RGBA.B", equalsStringCaseInsensitive);
            addOptionFilter(f, "UV.b", equalsStringCaseInsensitive);
            addOptionFilter(f, "blue", equalsStringCaseInsensitive);
            addOptionFilter(f, "b", equalsStringCaseInsensitive);
            f.replacement = kNatronColorPlaneID ".B";
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f = channelsFilterBase;
            addOptionFilter(f, "RGBA.A", equalsStringCaseInsensitive);
            addOptionFilter(f, "UV.a", equalsStringCaseInsensitive);
            addOptionFilter(f, "alpha", equalsStringCaseInsensitive);
            addOptionFilter(f, "a", equalsStringCaseInsensitive);
            f.replacement = kNatronColorPlaneID ".A";
            filters.push_back(f);
        }
        {
            // Premult and Unpremult 2 of Natron 2.2 and older had a "None" option, which 2.3 removed. Natron 2.3 to
            // 2.5 gave such a project the menu's default, A; the menu now keeps a missing option
            // (kNatronOfxParamPropChoiceKeepsMissingOption), so "None" gets A here
            KnobChoiceOptionFilter f;
            KnobMatch& m = addKnobFilter(f, "premultChannel", equalsStringCaseSensitive);
            addPluginMatch(m, "net.sf.openfx.Premult", 2);
            addPluginMatch(m, "net.sf.openfx.Unpremult", 2);
            setNatronVersionMax(f, 2, 2, 99);
            addOptionFilter(f, "None", equalsStringCaseInsensitive);
            f.replacement = kNatronColorPlaneID ".A";
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f = channelsFilterBase;
            addOptionFilter(f, "A.r", equalsStringCaseInsensitive);
            f.replacement = "A." kNatronColorPlaneID ".R";
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f = channelsFilterBase;
            addOptionFilter(f, "A.g", equalsStringCaseInsensitive);
            f.replacement = "A." kNatronColorPlaneID ".G";
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f = channelsFilterBase;
            addOptionFilter(f, "A.b", equalsStringCaseInsensitive);
            f.replacement = "A." kNatronColorPlaneID ".B";
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f = channelsFilterBase;
            addOptionFilter(f, "A.a", equalsStringCaseInsensitive);
            f.replacement = "A." kNatronColorPlaneID ".A";
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f = channelsFilterBase;
            addOptionFilter(f, "B.r", equalsStringCaseInsensitive);
            f.replacement = "B." kNatronColorPlaneID ".R";
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f = channelsFilterBase;
            addOptionFilter(f, "B.g", equalsStringCaseInsensitive);
            f.replacement = "B." kNatronColorPlaneID ".G";
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f = channelsFilterBase;
            addOptionFilter(f, "B.b", equalsStringCaseInsensitive);
            f.replacement = "B." kNatronColorPlaneID ".B";
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f = channelsFilterBase;
            addOptionFilter(f, "B.a", equalsStringCaseInsensitive);
            f.replacement = "B." kNatronColorPlaneID ".A";
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f;
            f.replacement = "project";
            {
                KnobMatch& m = addKnobFilter(f, "frameRange", equalsStringCaseSensitive);
                {
                    PluginMatch& p = addPluginMatch(m, "fr.inria."); // fr.inria.openfx.Write* and fr.inria.built-in.Write
                    p.func = startsWith;
                }
            }
            addOptionFilter(f, "Timeline bounds", equalsStringCaseInsensitive);
            setNatronVersionMax(f, 1);
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f;
            f.replacement = "8u";
            {
                KnobMatch& m = addKnobFilter(f, "bitDepth", equalsStringCaseSensitive);
                {
                    PluginMatch& p = addPluginMatch(m, "fr.inria."); // fr.inria.openfx.Write* and fr.inria.built-in.Write
                    p.func = startsWith;
                }
            }
            addOptionFilter(f, "8i", equalsStringCaseInsensitive);
            //setNatronVersionMax(f, 1);
            filters.push_back(f);
        }
        {
            KnobChoiceOptionFilter f;
            f.replacement = "16u";
            {
                KnobMatch& m = addKnobFilter(f, "bitDepth", equalsStringCaseSensitive);
                {
                    PluginMatch& p = addPluginMatch(m, "fr.inria."); // fr.inria.openfx.Write* and fr.inria.built-in.Write
                    p.func = startsWith;
                }
            }
            addOptionFilter(f, "16i", equalsStringCaseInsensitive);
            //setNatronVersionMax(f, 1);
            filters.push_back(f);
        }
    }
};

static const KnobNameFilters knobNameFilters = KnobNameFilters();
static const KnobChoiceOptionFilters knobChoiceOptionFilters = KnobChoiceOptionFilters();

template <typename FILTER>
bool matchKnobFilterInternal(const FILTER& filter, const std::string& name, const std::string& pluginID, int pluginVersionMajor, int pluginVersionMinor,
                             int natronVersionMajor, int natronVersionMinor, int natronVersionRevision)
{
    assert(!filter.replacement.empty());

    // match natron version
    if ( natronVersionMajor != -1 &&
        filter.natronVersionMin.vMajor != -1 &&
        ( (natronVersionMajor < filter.natronVersionMin.vMajor) || // major < min.major
         ( filter.natronVersionMin.vMinor != -1 &&
          ( (natronVersionMajor == filter.natronVersionMin.vMajor &&  // major == min.major &&
             natronVersionMinor < filter.natronVersionMin.vMinor) ||  //  minor < min.minor
           ( filter.natronVersionMin.vRev != -1 &&
            natronVersionMajor == filter.natronVersionMin.vMajor && // major == min.major &&
            natronVersionMinor == filter.natronVersionMin.vMinor && // minor == min.minor &&
            natronVersionRevision < filter.natronVersionMin.vRev) ) ) ) ) { // rev < min.rev
        return false;
    }
    if (natronVersionMajor != -1 &&
        filter.natronVersionMax.vMajor != -1 &&
        ( (natronVersionMajor > filter.natronVersionMax.vMajor) || // major > max.major
         ( filter.natronVersionMax.vMinor != -1 &&
          ( (natronVersionMajor == filter.natronVersionMax.vMajor &&  // major == max.major &&
             natronVersionMinor > filter.natronVersionMax.vMinor) ||  //  minor > max.minor
           ( filter.natronVersionMax.vRev != -1 &&
            natronVersionMajor == filter.natronVersionMax.vMajor && // major == max.major &&
            natronVersionMinor == filter.natronVersionMax.vMinor && // minor == max.minor &&
            natronVersionRevision > filter.natronVersionMax.vRev) ) ) ) ) { // rev > max.rev
        return false;
    }

    // match plugin
    if (!filter.filters.empty()) {
        for (std::list<KnobMatch>::const_iterator it = filter.filters.begin(); it != filter.filters.end(); ++it) {

            if (!it->plugin.empty()) {
                bool matchPlugin = false;
                for (std::list<PluginMatch>::const_iterator it2 = it->plugin.begin(); it2 != it->plugin.end(); ++it2) {
                    if (!it2->func(pluginID, it2->pluginID)) {
                        continue;
                    }
                    if (pluginVersionMajor != -1 &&
                        it2->pluginVersionMajorMin != -1 &&
                        ( (pluginVersionMajor < it2->pluginVersionMajorMin) ||
                         (it2->pluginVersionMinorMin != -1 &&
                          pluginVersionMajor == it2->pluginVersionMajorMin &&
                          pluginVersionMinor < it2->pluginVersionMinorMin) ) ) {
                        return false;
                    }
                    if (pluginVersionMajor != -1 &&
                        it2->pluginVersionMajorMax != -1 &&
                        ( (pluginVersionMajor > it2->pluginVersionMajorMax) ||
                         (it2->pluginVersionMinorMax != -1 &&
                          pluginVersionMajor == it2->pluginVersionMajorMax &&
                          pluginVersionMinor > it2->pluginVersionMinorMax) ) ) {
                        return false;
                    }

                    matchPlugin = true;
                    break;
                }
                if (!matchPlugin) {
                    continue;
                }
            }

            if (it->filter.func(name, it->filter.nameToMatch)) {
                return true;
            }
        }
        return false;
    }


    return true;
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

bool
filterKnobNameCompat(const std::string& pluginID, int pluginVersionMajor, int pluginVersionMinor,
                     int natronVersionMajor, int natronVersionMinor, int natronVersionRevision, std::string* name)
{
    for (std::size_t i = 0; i < knobNameFilters.filters.size(); ++i) {
        const KnobNameFilter& filter = knobNameFilters.filters[i];
        assert(!filter.replacement.empty());
        if (!matchKnobFilterInternal(filter, *name, pluginID, pluginVersionMajor, pluginVersionMinor, natronVersionMajor, natronVersionMinor, natronVersionRevision)) {
            continue;
        } else {
            *name = filter.replacement;
            return true;
        }
    }
    return false;
}

bool
filterKnobChoiceOptionCompat(const std::string& pluginID, int pluginVersionMajor, int pluginVersionMinor,
                             int natronVersionMajor, int natronVersionMinor, int natronVersionRevision,
                             const std::string& paramName,
                             std::string* name)
{
    for (std::size_t i = 0; i < knobChoiceOptionFilters.filters.size(); ++i) {
        const KnobChoiceOptionFilter& filter = knobChoiceOptionFilters.filters[i];
        assert(!filter.replacement.empty());
        assert(!filter.optionFilters.empty());
        if (matchKnobFilterInternal(filter, paramName, pluginID, pluginVersionMajor, pluginVersionMinor, natronVersionMajor, natronVersionMinor, natronVersionRevision)) {
            for (std::list<FilterMatcher>::const_iterator it = filter.optionFilters.begin(); it != filter.optionFilters.end(); ++it) {
                if (it->func(*name, it->nameToMatch)) {
                    *name = filter.replacement;
                    return true;
                }
            }
        }

    }
    return false;
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

// The Double parameters that a plug-in no longer has, which made no difference at 0 (filterKnobObsoleteCompat())
const struct
{
    const char* pluginID;
    int pluginVersionMajor;
    const char* name;
} obsoleteParams[] = {
    // secret coefficients of LensDistortion, never used, removed in 2016
    { "net.sf.openfx.LensDistortion", 2, "k3" },
    { "net.sf.openfx.LensDistortion", 2, "p1" },
    { "net.sf.openfx.LensDistortion", 2, "p2" },
};

NATRON_NAMESPACE_ANONYMOUS_EXIT

bool
filterKnobObsoleteCompat(const std::string& pluginID,
                         int pluginVersionMajor,
                         const KnobSerialization& saved)
{
    const KnobIPtr knob = saved.getKnob();
    KnobDouble* isDouble = dynamic_cast<KnobDouble*>( knob.get() );

    if ( !isDouble || saved.hasLinksOrExpressions() ) {
        return false;
    }
    for (const auto& p : obsoleteParams) {
        if ( (pluginID != p.pluginID) || (pluginVersionMajor != p.pluginVersionMajor) || (knob->getName() != p.name) ) {
            continue;
        }
        for (int i = 0; i < knob->getDimension(); ++i) {
            if ( knob->isAnimated(i) || (isDouble->getValue(i) != 0.) ) {
                return false;
            }
        }

        return true;
    }

    return false;
}

// declared in KnobSerialization.h
bool
restoreChoiceByOptionID(KnobChoice& knob,
                        const KnobSerialization& serialization)
{
    KnobChoice* choiceSerialized = dynamic_cast<KnobChoice*>( serialization.getKnob().get() );
    const ChoiceExtraData* choiceData = dynamic_cast<const ChoiceExtraData*>( serialization.getExtraData() );
    if (!choiceSerialized || !choiceData) {
        return false;
    }
    const std::string& optionID = choiceData->_choiceString;
    // first, try to get the id the easy way ( see choiceMatch() )
    const int id = knob.choiceRestorationId(choiceSerialized, optionID);
    knob.choiceRestoration(choiceSerialized, optionID, id, choiceData->_dimensionChoiceStrings, choiceData->_keyframeChoiceStrings);

    return true;
}

// declared in KnobSerialization.h
void
loadKnobWithCallbackRule(KnobI& knob,
                         const KnobSerialization& serialization,
                         const std::function<void()>& load)
{
    KnobString* isString = dynamic_cast<KnobString*>(&knob);
    if (!isString) {
        load();

        return;
    }
    const std::string textBefore = isString->getValue();
    const bool nameOnlyBefore = isString->isCallbackNameOnly();
    isString->setCallbackNameOnly(true);
    load();
    if (isString->getValue() == textBefore) {
        isString->setCallbackNameOnly(nameOnlyBefore);
    } else {
        const KnobString* saved = dynamic_cast<const KnobString*>( serialization.getKnob().get() );
        isString->setCallbackNameOnly( saved && saved->isCallbackNameOnly() );
    }
}

// declared in KnobSerialization.h
std::list<KnobSerializationPtr>
copyKnobSerializations(const std::list<KnobSerializationPtr>& serialized)
{
    std::string serializationString;
    try {
        std::ostringstream ss;
        {   // see http://boost.2283326.n4.nabble.com/the-boost-xml-serialization-to-a-stringstream-does-not-have-an-end-tag-td2580772.html
            // xml_oarchive must be destroyed before obtaining ss.str(), or the </boost_serialization> tag is missing,
            // which throws an exception in boost 1.66.0, due to the following change:
            // https://fossies.org/diffs/boost/1_65_1_vs_1_66_0/libs/serialization/src/basic_xml_grammar.ipp-diff.html
            // see also https://svn.boost.org/trac10/ticket/13400
            // see also https://svn.boost.org/trac10/ticket/13354

            boost::archive::xml_oarchive oArchive(ss);
            int n = (int)serialized.size();
            oArchive << boost::serialization::make_nvp("numItems", n);
            for (std::list<KnobSerializationPtr>::const_iterator it = serialized.begin(); it!= serialized.end(); ++it) {
                oArchive << boost::serialization::make_nvp("item", **it);
            }
        }
        serializationString = ss.str();
    } catch (...) {
        assert(false);
    }

    std::list<KnobSerializationPtr> copy;
    try {
        std::stringstream ss(serializationString);
        {
            boost::archive::xml_iarchive iArchive(ss);
            int n ;
            iArchive >> boost::serialization::make_nvp("numItems", n);
            for (int i = 0; i < n; ++i) {
                KnobSerializationPtr s = std::make_shared<KnobSerialization>();
                iArchive >> boost::serialization::make_nvp("item", *s);
                copy.push_back(s);
            }
        }
    } catch (const std::exception& e) {
        qDebug() << e.what();
        assert(false);
    } catch (...) {
        assert(false);
    }

    return copy;
}

NATRON_NAMESPACE_EXIT
