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

#include "Knob.h"
#include "KnobImpl.h"

#include <algorithm> // min, max, find
#include <atomic>
#include <cassert>
#include <stdexcept>
#include <sstream> // stringstream
#include <cctype> // isspace
#include <set>
#include <chrono>
#include <cstdint>
#include <functional>
#include <utility>
#include <cmath> // floor, fabs, nearbyint, nextafter
#include <cstring> // memcpy
#include <iostream>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

#include <QDataStream>
#include <QEvent>
#include <QDateTime>
#include <QByteArray>
#include <QCoreApplication>
#include <QThread>
#include <QDebug>
#include <QPointer>
#include <QRegularExpression>
#include <QStringList>

#include "Global/GlobalDefines.h"
#include "Global/StrUtils.h"

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Curve.h"
#include "Engine/DockablePanelI.h"
#include "Engine/Hash64.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobGuiI.h"
#include "Engine/KnobSerialization.h"
#include "Engine/KnobTypes.h"
#include "Engine/LibraryBinary.h"
#include "Engine/EffectInstance.h"
#include "Engine/ExpressionNodeNames.h"
#include "Engine/Node.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Project.h"
#include "Engine/PythonObjectRef.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoDrawableItem.h"
#include "Engine/StringAnimationManager.h"
#include "Engine/TLSHolder.h"
#include "Engine/TimeLine.h"
#include "Engine/TrackMarker.h"
#include "Engine/TrackerContext.h"
#include "Engine/Transform.h"
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"

#include "Engine/EngineFwd.h"

// ThreadSanitizer builds (NATRON_SANITIZE=thread): see postToHolderThread() below
#if defined(__SANITIZE_THREAD__)
#define NATRON_KNOB_TSAN_ANNOTATIONS
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define NATRON_KNOB_TSAN_ANNOTATIONS
#endif
#endif
#ifdef NATRON_KNOB_TSAN_ANNOTATIONS
#include <sanitizer/tsan_interface.h>
#endif

NATRON_NAMESPACE_ENTER

using std::make_pair; using std::pair;

KnobSignalSlotHandler::KnobSignalSlotHandler(const KnobIPtr& knob)
    : QObject()
    , k(knob)
{
}

/*
 * The onMaster* slots are connected to the signals of every master of the knob, which carry the dimension of
 * the master that changed. Return the dimensions of the knob that are slaved to that master dimension: there
 * may be none (the knob may have fewer dimensions than the master, e.g. a 1-D parameter linked to the width of
 * a 2-D Size parameter, see issue #1018), or they may differ from the master dimension.
 */
static std::vector<int>
getDimensionsSlavedTo(const KnobIPtr& knob,
                      const KnobIPtr& master,
                      int masterDimension)
{
    std::vector<int> dims;

    if (!knob || !master) {
        return dims;
    }
    for (int i = 0; i < knob->getDimension(); ++i) {
        std::pair<int, KnobIPtr> m = knob->getMaster(i);
        if ( (m.second == master) && (m.first == masterDimension) ) {
            dims.push_back(i);
        }
    }

    return dims;
}

void
KnobSignalSlotHandler::onAnimationRemoved(ViewSpec view,
                                          int dimension)
{
    getKnob()->onAnimationRemoved(view, dimension);
}

void
KnobSignalSlotHandler::onMasterKeyFrameSet(double time,
                                           ViewSpec view,
                                           int dimension,
                                           int reason,
                                           bool added)
{
    KnobSignalSlotHandler* handler = qobject_cast<KnobSignalSlotHandler*>( sender() );

    if (!handler) {
        // sender() is null if the master was deleted before a queued signal was delivered.
        return;
    }
    KnobIPtr master = handler->getKnob();

    KnobIPtr knob = getKnob();
    std::vector<int> dims = getDimensionsSlavedTo(knob, master, dimension);

    for (std::size_t i = 0; i < dims.size(); ++i) {
        knob->clone(master.get(), dims[i], dimension);
        Q_EMIT keyFrameSet(time, view, dims[i], reason, added);
    }
}

void
KnobSignalSlotHandler::onMasterKeyFrameRemoved(double time,
                                               ViewSpec view,
                                               int dimension,
                                               int reason)
{
    KnobSignalSlotHandler* handler = qobject_cast<KnobSignalSlotHandler*>( sender() );

    if (!handler) {
        // sender() is null if the master was deleted before a queued signal was delivered.
        return;
    }
    KnobIPtr master = handler->getKnob();

    KnobIPtr knob = getKnob();
    std::vector<int> dims = getDimensionsSlavedTo(knob, master, dimension);

    for (std::size_t i = 0; i < dims.size(); ++i) {
        knob->clone(master.get(), dims[i], dimension);
        Q_EMIT keyFrameRemoved(time, view, dims[i], reason);
    }
}

void
KnobSignalSlotHandler::onMasterKeyFrameMoved(ViewSpec view,
                                             int dimension,
                                             double oldTime,
                                             double newTime)
{
    KnobSignalSlotHandler* handler = qobject_cast<KnobSignalSlotHandler*>( sender() );

    if (!handler) {
        // sender() is null if the master was deleted before a queued signal was delivered.
        return;
    }
    KnobIPtr master = handler->getKnob();

    KnobIPtr knob = getKnob();
    std::vector<int> dims = getDimensionsSlavedTo(knob, master, dimension);

    for (std::size_t i = 0; i < dims.size(); ++i) {
        knob->clone(master.get(), dims[i], dimension);
        Q_EMIT keyFrameMoved(view, dims[i], oldTime, newTime);
    }
}

void
KnobSignalSlotHandler::onMasterAnimationRemoved(ViewSpec view,
                                                int dimension)
{
    KnobSignalSlotHandler* handler = qobject_cast<KnobSignalSlotHandler*>( sender() );

    if (!handler) {
        // sender() is null if the master was deleted before a queued signal was delivered.
        return;
    }
    KnobIPtr master = handler->getKnob();
    KnobIPtr knob = getKnob();
    std::vector<int> dims = getDimensionsSlavedTo(knob, master, dimension);

    for (std::size_t i = 0; i < dims.size(); ++i) {
        knob->clone(master.get(), dims[i], dimension);
        Q_EMIT animationRemoved(view, dims[i]);
    }
}

/***************** KNOBI**********************/

bool
KnobI::slaveTo(int dimension,
               const KnobIPtr & other,
               int otherDimension,
               bool ignoreMasterPersistence)
{
    return slaveToInternal(dimension, other, otherDimension, eValueChangedReasonNatronInternalEdited, ignoreMasterPersistence);
}

static KnobIPtr
findMaster(const KnobIPtr & knob,
           const NodesList & allNodes,
           const std::string& masterNodeNameFull,
           const std::string& masterNodeName,
           const std::string& masterTrackName,
           const std::string& masterKnobName,
           const std::map<std::string, std::string>& oldNewScriptNamesMapping,
           bool* masterNodeFound)
{
    ///we need to cycle through all the nodes of the project to find the real master
    NodePtr masterNode;
    *masterNodeFound = false;

    qDebug() << "Link slave/master for" << knob->getName().c_str() << "restoring linkage" << masterNodeNameFull.c_str() << '|' << masterNodeName.c_str()  << '/' << masterTrackName.c_str() << '/' << masterKnobName.c_str();

    /*
       When copy pasting, the new node copied has a script-name different from what is inside the serialization because 2
       nodes cannot co-exist with the same script-name. We keep in the map the script-names mapping.
       oldNewScriptNamesMapping is set in NodeGraphPrivate::pasteNode()
     */
    std::string masterNodeNameToFind = masterNodeName;
    std::string masterNodeNameFullToFind = masterNodeNameFull;
    {
        std::map<std::string, std::string>::const_iterator foundMapping = oldNewScriptNamesMapping.find(masterNodeName);
        if ( foundMapping != oldNewScriptNamesMapping.end() ) {
            // found it!
            // first, replace the last past of the full name
            if (!masterNodeNameFull.empty()) {
                std::size_t found = masterNodeNameFullToFind.find_last_of('.');
                if (found != std::string::npos && masterNodeNameFullToFind.substr(found + 1) == masterNodeName) {
                    masterNodeNameFullToFind = masterNodeNameFullToFind.substr(0, found + 1) + foundMapping->second;
                }
            }
            // then update masterNodeNameToFind
            masterNodeNameToFind = foundMapping->second;
        }
    }
    // The following is probably useless: NodeGraphPrivate::pasteNode() only uses the node name, not the fully qualified name.
    // Let us still do that check.
    {
        std::map<std::string, std::string>::const_iterator foundMapping = oldNewScriptNamesMapping.find(masterNodeNameFull.empty() ? masterNodeName : masterNodeNameFull);
        if ( foundMapping != oldNewScriptNamesMapping.end() ) {
            masterNodeNameFullToFind = foundMapping->second;
        }
    }
    if (masterNodeNameFullToFind.empty()) {
        masterNodeNameFullToFind = masterNodeNameToFind;
    }
    for (NodesList::const_iterator it2 = allNodes.begin(); it2 != allNodes.end(); ++it2) {
        qDebug() << "Trying node" << (*it2)->getScriptName().c_str() << '/' << (*it2)->getFullyQualifiedName().c_str();
        if ( (*it2)->getFullyQualifiedName() == masterNodeNameFullToFind ) {
            masterNode = *it2;
            break;
        }
    }
    if (!masterNode) {
        qDebug() << "Link slave/master for" << knob->getName().c_str() << "could not find master node" << masterNodeNameFullToFind.c_str() << "trying without the group name (Natron project files before 2.3.16)...";

        for (NodesList::const_iterator it2 = allNodes.begin(); it2 != allNodes.end(); ++it2) {
            qDebug() << "Trying node" << (*it2)->getScriptName().c_str() << '/' << (*it2)->getFullyQualifiedName().c_str();
            if ( (*it2)->getScriptName() == masterNodeNameToFind ) {
                masterNode = *it2;
                qDebug() << "Got node" << (*it2)->getFullyQualifiedName().c_str();
                break;
            }
        }
    }
    if (!masterNode) {
        qDebug() << "Link slave/master for" << knob->getName().c_str() << "could not find master node" << masterNodeNameFullToFind.c_str() << '|' << masterNodeNameToFind.c_str();

        return KnobIPtr();
    }
    *masterNodeFound = true;

    if ( !masterTrackName.empty() ) {
        TrackerContextPtr context = masterNode->getTrackerContext();
        if (context) {
            TrackMarkerPtr masterTrack = context->getMarkerByName(masterTrackName);
            if (!masterTrack) {
                qDebug() << "Link slave/master for" << knob->getName().c_str() << "could not find track" << masterNodeNameToFind.c_str() << '/' << masterTrackName.c_str();
            } else {
                KnobIPtr masterKnob = masterTrack->getKnobByName(masterKnobName);
                if (!masterKnob) {
                    qDebug() << "Link slave/master for" << knob->getName().c_str() << "cound not find knob in track" << masterNodeNameToFind.c_str()  << '/' << masterTrackName.c_str() << '/' << masterKnobName.c_str();
                }
                return masterKnob;
            }
        }
    } else {
        ///now that we have the master node, find the corresponding knob
        const std::vector<KnobIPtr> & otherKnobs = masterNode->getKnobs();
        for (std::size_t j = 0; j < otherKnobs.size(); ++j) {
            qDebug() << "Trying knob" << otherKnobs[j]->getName().c_str();
            // The other knob doesn't need to be persistent (it may be a pushbutton)
            if (otherKnobs[j]->getName() == masterKnobName) {
                return otherKnobs[j];
            }
        }
        // a placeholder (PlaceholderNode) doesn't have the parameters that the project file doesn't save
        if ( KnobIPtr created = masterNode->getEffectInstance()->createKnobForLink(knob, masterKnobName) ) {
            return created;
        }
        qDebug() << "Link slave/master for" << knob->getName().c_str() << "cound not find knob" << masterNodeNameToFind.c_str()  << '/' << masterTrackName.c_str() << '/' << masterKnobName.c_str();
    }

    qDebug() << "Link slave/master for" << knob->getName().c_str() << "failed to restore linkage" << masterNodeNameFullToFind.c_str() << '|' << masterNodeNameToFind.c_str()  << '/' << masterTrackName.c_str() << '/' << masterKnobName.c_str();

    return KnobIPtr();
}

void
KnobI::restoreLinks(const NodesList & allNodes,
                    const std::map<std::string, std::string>& oldNewScriptNamesMapping,
                    bool throwOnFailure)
{
    KnobIPtr thisKnob = shared_from_this();
    // All the links are restored, even if one of them fails, then the failures are reported at once (#1612).
    std::vector<std::string> errors;
    const std::string prefix("KnobI::restoreLinks(): Could not restore ");
    EffectInstance* effect = dynamic_cast<EffectInstance*>( getHolder() );
    // the knob, with its node: the log may have the same knob of several nodes (paste)
    const std::string knobName = ( ( effect && effect->getNode() ) ? effect->getNode()->getScriptName_mt_safe() + '/' : std::string() ) + getName();
    for (std::vector<Link>::const_iterator l = _links.begin(); l != _links.end(); ++l) {
        const std::string linkName = "node/knob/track " + l->nodeName + '/' + l->knobName + '/' + l->trackName;
        bool masterNodeFound = false;
        KnobIPtr linkedKnob = findMaster(thisKnob, allNodes, l->nodeNameFull, l->nodeName, l->trackName, l->knobName, oldNewScriptNamesMapping, &masterNodeFound);
        if ( !linkedKnob && !masterNodeFound && throwOnFailure ) {
            // A link to a node that the project doesn't have: Natron 2.5 (and 2.6 before #2450) saved the parameters of a
            // Group linked to a node inside it that was deleted, kept for undo, which made such a project fail to load.
            // The knob keeps its saved value, without the link, as when a load deletes a node (#2280).
            const std::string master = l->nodeName + ( l->trackName.empty() ? std::string() : '.' + l->trackName ) + '.' + l->knobName;
            const std::string message = "Warning: " + knobName + " was linked to " + master + ", but the project has no node " +
                                        l->nodeName + ": it is no longer linked, and keeps its value.";
            appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( getName().c_str() ), QDateTime::currentDateTime(), QString::fromUtf8( message.c_str() ),
                                             false, LogEntry::LogEntryColor(), true /*printed*/ );
            std::cerr << message << std::endl;
        } else if (!linkedKnob) {
            errors.push_back(prefix + "the link of " + knobName + " to " + linkName);
        } else if (linkedKnob == thisKnob) {
            errors.push_back(prefix + "the link of " + knobName + " to " + linkName + " because it returned the same Knob. Probably a pre-2.3.16 project with Group clones.");
        } else if (l->dimension == -1) {
            setKnobAsAliasOfThis(linkedKnob, true);
        } else if ( (l->slaveDimension < 0) || (l->slaveDimension >= getDimension()) ||
                    (l->dimension < 0) || ( l->dimension >= linkedKnob->getDimension() ) ) {
            // The dimensions come from the file: it may be damaged, or a plug-in may have reduced
            // the number of dimensions of one of the two parameters since it was saved (#1612).
            errors.push_back(prefix + "the link of dimension " + std::to_string(l->slaveDimension) +
                             " of " + knobName + " (" + std::to_string( getDimension() ) + " dimension(s)) to dimension " +
                             std::to_string(l->dimension) + " of " + linkName +
                             " (" + std::to_string( linkedKnob->getDimension() ) + " dimension(s))");
        } else {
            slaveTo(l->slaveDimension, linkedKnob, l->dimension);
        }
    }
    _links.clear();
    if ( errors.empty() ) {
        return;
    }
    if (!throwOnFailure) {
        // the callers that don't throw (paste, presets) would not report them otherwise
        for (const std::string& err : errors) {
            appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( getName().c_str() ), QDateTime::currentDateTime(), QString::fromUtf8( err.c_str() ) );
        }

        return;
    }
    std::string what = errors.front();
    for (std::size_t i = 1; i < errors.size(); ++i) {
        what += '\n' + errors[i];
    }
    throw std::runtime_error(what);
}

void
KnobI::onKnobSlavedTo(int dimension,
                      const KnobIPtr &  other,
                      int otherDimension)
{
    slaveToInternal(dimension, other, otherDimension, eValueChangedReasonUserEdited, false);
}

void
KnobI::unSlave(int dimension,
               bool copyState)
{
    unSlaveInternal(dimension, eValueChangedReasonNatronInternalEdited, copyState);
}

void
KnobI::onKnobUnSlaved(int dimension)
{
    unSlaveInternal(dimension, eValueChangedReasonUserEdited, true);
}

void
KnobI::removeAnimation(ViewSpec view,
                       int dimension)
{
    if ( canAnimate() ) {
        removeAnimationWithReason(view, dimension, eValueChangedReasonNatronInternalEdited);
    }
}

void
KnobI::onAnimationRemoved(ViewSpec view,
                          int dimension)
{
    if ( canAnimate() ) {
        removeAnimationWithReason(view, dimension, eValueChangedReasonUserEdited);
    }
}

KnobPagePtr
KnobI::getTopLevelPage() const
{
    KnobIPtr parentKnob = getParentKnob();
    KnobIPtr parentKnobTmp = parentKnob;

    while (parentKnobTmp) {
        KnobIPtr parent = parentKnobTmp->getParentKnob();
        if (!parent) {
            break;
        } else {
            parentKnobTmp = parent;
        }
    }

    ////find in which page the knob should be
    KnobPagePtr isTopLevelParentAPage = std::dynamic_pointer_cast<KnobPage>(parentKnobTmp);

    return isTopLevelParentAPage;
}

/***********************************KNOB HELPER******************************************/

///for each dimension, the dimension of the master this dimension is linked to, and a pointer to the master
typedef std::vector<std::pair<int, KnobIWPtr> > MastersMap;

///a curve for each dimension
typedef std::vector<CurvePtr> CurvesMap;

struct Expr
{
    // the compiled function of the expression, expressionN(frame, view), which returns its value; null if it is invalid.
    // It was an attribute of the parameter's Python object (app1.Node.param.expression0), which a parameter that a
    // project or a script named after another attribute of its node (a method of Effect such as getParam) does not
    // have: its expressions always failed, in Natron 2.5 too (#2615). The GIL must be held to use it.
    PythonObjectRef function;
    std::string originalExpression; //< the one input by the user
    std::string exprInvalid;
    bool hasRet;

    ///The list of pair<knob, dimension> dpendencies for an expression
    std::list<std::pair<KnobIWPtr, int> > dependencies;

    //PyObject* code;

    Expr()
        : function(), originalExpression(), exprInvalid(), hasRet(false) /*, code(0)*/ {}
};

struct KnobHelperPrivate
{
    KnobHelper* publicInterface;

#ifdef DEBUG
//#pragma message WARN("This should be a weak_ptr")
#endif
    KnobHolder* holder;
    // the Roto shape or paint stroke of a knob without a holder, set while the item exists (setExpressionItem()): the
    // item's destructor clears it, under expressionItemMutex, which getExpressionItemScriptName() holds while it reads
    // the item's name (a render thread may release the item, CP.20). Only compared and tested otherwise; the render
    // threads use its context, which outlives it.
    std::atomic<RotoDrawableItem*> expressionItem;
    mutable std::mutex expressionItemMutex;
    // the Roto context of expressionItem, set with it before other threads use the knob, and never cleared
    RotoContextWPtr expressionContext;
    // see KnobI::areExpressionsShownOnly(); set once, when the knob is made
    bool expressionsShownOnly;
    // see KnobHelper::setClonesNoExpressions(); set once, on the main thread, before the knob follows another
    std::atomic<bool> clonesNoExpressions;
    mutable QMutex labelMutex;
    std::string label; //< the text label that will be displayed  on the GUI
    std::string iconFilePath[2]; //< an icon to replace the label (one when checked, one when unchecked, for toggable buttons)
    std::string name; //< the knob can have a name different than the label displayed on GUI.
    //By default this is the same as label but can be set by calling setName().
    std::string originalName; //< the original name passed to setName() by the user
    std::string pythonName; //< the name Python gives the knob, if it differs from name (setPythonName())

    // Gui related stuff
    bool newLine;
    bool addSeparator;
    int itemSpacing;

    // If this knob is supposed to be visible in the Viewer UI, this is the index at which it should be positioned
    int inViewerContextAddSeparator;
    int inViewerContextItemSpacing;
    int inViewerContextAddNewLine;
    std::string inViewerContextLabel;
    bool inViewerContextHasShortcut;
    KnobIWPtr parentKnob;
    mutable QMutex stateMutex; // protects IsSecret defaultIsSecret enabled stateSetByPlugin enabledByPlugin
    bool IsSecret, defaultIsSecret, inViewerContextSecret;
    std::vector<bool> enabled, defaultEnabled;
    bool stateSetByPlugin; // see setStateSetByPlugin()
    int enabledByPlugin; // see setEnabledByPlugin(): -1 if the plug-in never set it, else 0 or 1
    bool CanUndo;
    bool canUndoSet; // setCanUndo() was called
    QMutex evaluateOnChangeMutex;
    bool evaluateOnChange; //< if true, a value change will never trigger an evaluation
    bool IsPersistent; //will it be serialized?
    std::string tooltipHint;
    bool hintIsMarkdown;
    bool isAnimationEnabled;
    // see setDefaultKeyFrameInterpolation(): a KeyframeTypeEnum, or -1 if it was never called (read by any thread
    // that sets a value)
    std::atomic<int> defaultKeyFrameInterpolation;
    int dimension;
    /* the keys for a specific dimension*/
    CurvesMap curves;

    // The brackets of changes of the curves (KnobHelper::beginCurvesChanges()), opened by curvesChangesThread, and the
    // value changes that its thread made in them, reported when the outermost one ends
    mutable QMutex curvesChangesMutex;
    int curvesChangesBrackets = 0;
    QThread* curvesChangesThread = nullptr;
    std::set<int> curvesChangesDimensions;
    double curvesChangesTime = 0.;
    ViewSpec curvesChangesView;
    ValueChangedReasonEnum curvesChangesReason = eValueChangedReasonNatronInternalEdited;
    ValueChangedReasonEnum curvesChangesOriginalReason = eValueChangedReasonNatronInternalEdited;
    // the copies of the curves to the GUI curves (guiCurveCloneInternalCurve()) deferred to the end of the brackets,
    // by dimension: one copy of each curve instead of one per change
    struct GuiCurveClone
    {
        CurveChangeReason curveChangeReason;
        ViewSpec view;
        ValueChangedReasonEnum reason;
    };
    std::map<int, GuiCurveClone> curvesChangesGuiClones;
    // the GUI curves, in the brackets too: a command of the interface changes them with the internal curves, key by key
    std::vector<CurvePtr> curvesChangesGuiCurves;

    ////curve links
    ///A slave link CANNOT be master at the same time (i.e: if _slaveLinks[i] != NULL  then _masterLinks[i] == NULL )
    mutable QReadWriteLock mastersMutex; //< protects _masters & ignoreMasterPersistence & listeners
    MastersMap masters; //from what knob is slaved each curve if any

    // False as long as the parameter never had an expression that reads another parameter, nor a master: set (and never
    // cleared) where a dependency is added (addListener()) and where a master is set (slaveToInternal()), under the mutex that
    // protects each. getAllExpressionDependenciesRecursive() reads it first, without a lock: it is called for each
    // parameter of each node upstream each time the render args of a tree are set.
    std::atomic<bool> mayReadOtherParameters;
    bool ignoreMasterPersistence; //< when true masters will not be serialized

    //Used when this knob is an alias of another knob. The other knob is set in "slaveForAlias"
    KnobIPtr slaveForAlias;

    ///This is a list of all the knobs that have expressions/links to this knob.
    KnobI::ListenerDimsMap listeners;
    mutable QMutex animationLevelMutex;
    std::vector<AnimationLevelEnum> animationLevel; //< indicates for each dimension whether it is static/interpolated/onkeyframe
    bool declaredByPlugin; //< was the knob declared by a plug-in or added by Natron
    bool dynamicallyCreated; //< true if the knob was dynamically created by the user (either via python or via the gui)
    bool userKnob; //< true if it was created by the user and should be put into the "User" page

    ///Pointer to the ofx param overlay interact
    OfxParamOverlayInteractPtr customInteract;

    ///Pointer to the knobGui interface if it has any
    KnobGuiIWPtr gui;
    mutable QMutex mustCloneGuiCurvesMutex;
    /// Set to true if gui curves were modified by the user instead of the real internal curves.
    /// If true then when finished rendering, the knob should clone the guiCurves into the internal curves.
    std::vector<bool> mustCloneGuiCurves;
    std::vector<bool> mustCloneInternalCurves;

    ///Used by deQueueValuesSet to know whether we should clear expressions results or not
    std::vector<bool> mustClearExprResults;

    ///A blind handle to the ofx param, needed for custom overlay interacts
    void* ofxParamHandle;

    ///This is to deal with multi-instance effects such as the Tracker: instance specifics knobs are
    ///not shared between instances whereas non instance specifics are shared.
    bool isInstanceSpecific;
    std::vector<std::string> dimensionNames;
    // std::mutex rather than QMutex: render threads lock it on every getValue() (see #1451)
    mutable std::mutex expressionMutex;
    std::vector<Expr> expressions; //< protected by expressionMutex, including Expr::dependencies
    mutable QMutex lastRandomHashMutex;
    mutable U32 lastRandomHash;

    ///Used to prevent recursive calls for expressions
    std::shared_ptr<TLSHolder<KnobHelper::KnobTLSData> > tlsData;
    mutable QMutex hasModificationsMutex;
    std::vector<bool> hasModifications;
    mutable QMutex valueChangedBlockedMutex;
    int valueChangedBlocked; // protected by valueChangedBlockedMutex
    int listenersNotificationBlocked; // protected by valueChangedBlockedMutex
    bool isClipPreferenceSlave;

    KnobHelperPrivate(KnobHelper* publicInterface_,
                      KnobHolder*  holder_,
                      int dimension_,
                      const std::string & label_,
                      bool declaredByPlugin_)
        : publicInterface(publicInterface_)
        , holder(holder_)
        , expressionItem(nullptr)
        , expressionContext()
        , expressionsShownOnly(false)
        , clonesNoExpressions(false)
        , labelMutex()
        , label(label_)
        , iconFilePath()
        , name( label_.c_str() )
        , originalName( label_.c_str() )
        , pythonName()
        , newLine(true)
        , addSeparator(false)
        , itemSpacing(0)
        , inViewerContextAddSeparator(false)
        , inViewerContextItemSpacing(5)
        , inViewerContextAddNewLine(false)
        , inViewerContextLabel()
        , inViewerContextHasShortcut(false)
        , parentKnob()
        , stateMutex()
        , IsSecret(false)
        , defaultIsSecret(false)
        , inViewerContextSecret(false)
        , enabled(dimension_)
        , defaultEnabled(dimension_)
        , stateSetByPlugin(false)
        , enabledByPlugin(-1)
        , CanUndo(true)
        , canUndoSet(false)
        , evaluateOnChangeMutex()
        , evaluateOnChange(true)
        , IsPersistent(true)
        , tooltipHint()
        , hintIsMarkdown(false)
        , isAnimationEnabled(true)
        , defaultKeyFrameInterpolation(-1)
        , dimension(dimension_)
        , curves(dimension_)
        , mastersMutex()
        , masters(dimension_)
        , mayReadOtherParameters(false)
        , ignoreMasterPersistence(false)
        , slaveForAlias()
        , listeners()
        , animationLevelMutex()
        , animationLevel(dimension_)
        , declaredByPlugin(declaredByPlugin_)
        , dynamicallyCreated(false)
        , userKnob(false)
        , customInteract()
        , gui()
        , mustCloneGuiCurvesMutex()
        , mustCloneGuiCurves()
        , mustCloneInternalCurves()
        , mustClearExprResults()
        , ofxParamHandle(0)
        , isInstanceSpecific(false)
        , dimensionNames(dimension_)
        , expressionMutex()
        , expressions()
        , lastRandomHash(0)
        , tlsData()
        , hasModificationsMutex()
        , hasModifications()
        , valueChangedBlockedMutex()
        , valueChangedBlocked(0)
        , listenersNotificationBlocked(0)
        , isClipPreferenceSlave(false)
    {
        tlsData = std::make_shared<TLSHolder<KnobHelper::KnobTLSData> >();
        if ( holder && !holder->canKnobsAnimate() ) {
            isAnimationEnabled = false;
        }

        mustCloneGuiCurves.resize(dimension);
        mustCloneInternalCurves.resize(dimension);
        mustClearExprResults.resize(dimension);
        expressions.resize(dimension);
        hasModifications.resize(dimension);
        for (int i = 0; i < dimension_; ++i) {
            defaultEnabled[i] = enabled[i] = true;
            mustCloneGuiCurves[i] = false;
            mustCloneInternalCurves[i] = false;
            mustClearExprResults[i] = false;
            hasModifications[i] = false;
        }
    }

    // logFailure: whether a failure of the script is logged (qDebug); not for an expression whose trial already
    // failed, whose error it is and which keeps it (a re-check would log it again each time)
    void parseListenersFromExpression(int dimension, bool logFailure);

    // The writes of several dimensions (KnobHelper::readDimensionsAsOne()), a seqlock that more than one thread may
    // write: the low bits count the writes in progress, the high bits the writes begun and ended
    std::atomic<std::uint64_t> multiDimensionWrites{0};

    // The variables of an expression of dimension, in a function (addTab) or at the top level. The function of a
    // parameter of a Roto item gets thisItem and thisParam as arguments (KnobHelper::validateExpressionInternal()).
    std::string declarePythonVariables(bool addTab, int dimension, const std::string& expression);

    bool shouldUseGuiCurve() const
    {
        if (!holder) {
            return false;
        }

        return !holder->isSetValueCurrentlyPossible() && gui.lock();
    }
};

KnobHelper::KnobHelper(KnobHolder* holder,
                       const std::string &label,
                       int dimension,
                       bool declaredByPlugin)
    : _signalSlotHandler()
    , _imp( new KnobHelperPrivate(this, holder, dimension, label, declaredByPlugin) )
{
}

namespace {
const std::uint64_t kWritesInProgress = 0xffff; // the writes in progress (see multiDimensionWrites)
const std::uint64_t kWriteEvent = kWritesInProgress + 1; // one write begun or ended
} // anonymous namespace

void
KnobHelper::beginMultiDimensionWrite()
{
    // before the values are written (acquire), after the marks of this thread (release)
    _imp->multiDimensionWrites.fetch_add(kWriteEvent + 1, std::memory_order_acq_rel);
}

void
KnobHelper::endMultiDimensionWrite()
{
    // after the values are written (release)
    _imp->multiDimensionWrites.fetch_add(kWriteEvent - 1, std::memory_order_acq_rel);
}

bool
KnobHelper::readDimensionsAsOne(const std::function<void()>& read,
                                std::chrono::milliseconds patience) const
{
    // the knobs whose values read reads: this one and the masters of its linked dimensions, and theirs (getValue()
    // reads the values of the master, which may itself be linked, e.g. a parameter exposed by nested PyPlugs); the
    // masters are kept alive while they are read
    std::vector<KnobIPtr> masters;
    std::vector<const KnobHelper*> knobs(1, this);
    for (std::size_t k = 0; k < knobs.size(); ++k) {
        for (int i = 0; i < knobs[k]->getDimension(); ++i) {
            KnobIPtr master = knobs[k]->getMaster(i).second;
            const KnobHelper* m = dynamic_cast<const KnobHelper*>( master.get() );
            if ( m && ( std::find(knobs.begin(), knobs.end(), m) == knobs.end() ) ) {
                knobs.push_back(m);
                masters.push_back(master);
            }
        }
    }
    for (const KnobHelper * k : knobs) {
        if ( KnobDimensionsChange_RAII::marksWrites(k) ) {
            // this thread writes the knob or one of its masters: the values it reads are its own (another thread that
            // writes the same knob at the same time may still tear them)
            read();

            return true;
        }
    }
    std::vector<std::uint64_t> before( knobs.size() );
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + patience;
    // released while this thread waits, if it holds it (a Python get(), e.g. in a callback, or an OpenFX getter in an
    // action called by a script): the writer may need it, e.g. for the Python handler of a change reported between two
    // of its writes; read then runs without it
    std::optional<PythonGILUnlocker> gilReleased;
    for (int attempt = 0;; ++attempt) {
        bool writing = false;
        for (std::size_t i = 0; i < knobs.size(); ++i) {
            before[i] = knobs[i]->_imp->multiDimensionWrites.load(std::memory_order_acquire);
            writing = writing || ( (before[i] & kWritesInProgress) != 0 );
        }
        if (!writing) {
            // read takes each dimension's lock: a value written by a write begun after `before` was loaded makes the
            // loads below see that write's mark (the lock orders them, the fence keeps that true for a read that
            // takes no lock)
            read();
            std::atomic_thread_fence(std::memory_order_acquire);
            bool unchanged = true;
            for (std::size_t i = 0; unchanged && i < knobs.size(); ++i) {
                unchanged = knobs[i]->_imp->multiDimensionWrites.load(std::memory_order_relaxed) == before[i];
            }
            if (unchanged) {
                return true;
            }
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            break;
        }
        if (!gilReleased) {
            gilReleased.emplace();
        }
        if (attempt < 64) {
            std::this_thread::yield();
        } else {
            std::this_thread::sleep_for( std::chrono::microseconds(100) );
        }
    }
    // a writer that keeps its mark (e.g. one that waits for this thread) delays the read, and doesn't block it
    read();
    // with its node's name, as Find finds it
    EffectInstance* effect = dynamic_cast<EffectInstance*>( getHolder() );
    NodePtr node = effect ? effect->getNode() : NodePtr();
    const std::string knobName = ( node ? node->getFullyQualifiedName() + '.' : std::string() ) + getName();
    const std::string message = "Warning: " + knobName + " was read while another thread was still setting its " +
                                "values: they may be from two changes.";
    appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( knobName.c_str() ), QDateTime::currentDateTime(),
                                     QString::fromUtf8( message.c_str() ), false, LogEntry::LogEntryColor(),
                                     true /*printed*/ );
    std::cerr << message << std::endl;

    return false;
}

KnobHelper::~KnobHelper()
{
}

void
KnobHelper::setHolder(KnobHolder* holder)
{
    _imp->holder = holder;
}

namespace {
// the expressions that this thread is evaluating, of any knob (KnobHelper::isEvaluatingExpression())
thread_local int tlsExpressionDepth = 0;
} // anonymous namespace

void
KnobHelper::incrementExpressionRecursionLevel() const
{
    KnobDataTLSPtr tls = _imp->tlsData->getOrCreateTLSData();

    assert(tls);
    ++tls->expressionRecursionLevel;
    ++tlsExpressionDepth;
}

void
KnobHelper::decrementExpressionRecursionLevel() const
{
    KnobDataTLSPtr tls = _imp->tlsData->getTLSData();

    assert(tls);
    assert(tls->expressionRecursionLevel > 0);
    --tls->expressionRecursionLevel;
    assert(tlsExpressionDepth > 0);
    --tlsExpressionDepth;
}

bool
KnobHelper::isEvaluatingExpression()
{
    return tlsExpressionDepth > 0;
}

int
KnobHelper::getExpressionRecursionLevel() const
{
    KnobDataTLSPtr tls = _imp->tlsData->getTLSData();

    if (!tls) {
        return 0;
    }

    return tls->expressionRecursionLevel;
}

void
KnobHelper::deleteKnob()
{
    KnobHolder* holder = getHolder();

    // The parameters of a group or a page go first: each of them checks the invalid expressions again once it is gone
    // (KnobHolder::deleteKnob()), and the expressions that read this knob must not be checked while it is still here.
    if (holder) {
        KnobGroup* isGrp =  dynamic_cast<KnobGroup*>(this);
        KnobPage* isPage = dynamic_cast<KnobPage*>(this);
        if (isGrp) {
            KnobsVec children = isGrp->getChildren();
            for (KnobsVec::iterator it = children.begin(); it != children.end(); ++it) {
                holder->deleteKnob(it->get(), true);
            }
        } else if (isPage) {
            KnobsVec children = isPage->getChildren();
            for (KnobsVec::iterator it = children.begin(); it != children.end(); ++it) {
                holder->deleteKnob(it->get(), true);
            }
        }
    }

    KnobI::ListenerDimsMap listenersCpy;
    getListeners(listenersCpy); // under mastersMutex, which guards the listeners
    // The expressions that read this knob keep their text but no longer depend on it. They are checked again once it
    // has left its holder and Python (KnobHolder::deleteKnob()): before, they still found it, became valid and
    // depended on it again, and the dependency outlived it. Before unSlave() below, which removes the listener of a
    // dimension that is also linked to this knob, with its expression's dependency still there.
    removeDependenciesOfListeners();

    for (ListenerDimsMap::iterator it = listenersCpy.begin(); it != listenersCpy.end(); ++it) {
        KnobIPtr knob = it->first.lock();
        if (!knob) {
            continue;
        }
        KnobIPtr aliasKnob = knob->getAliasMaster();
        if (aliasKnob.get() == this) {
            knob->setKnobAsAliasOfThis(aliasKnob, false);
        }
        for (int i = 0; i < knob->getDimension(); ++i) {
            knob->setExpressionInvalid( i, false, tr("%1: parameter does not exist").arg( QString::fromUtf8( getName().c_str() ) ).toStdString() );
            knob->unSlave(i, false);
        }
    }

    for (int i = 0; i < getDimension(); ++i) {
        clearExpression(i, true);
    }

    resetParent();

    if (holder) {
        EffectInstance* effect = dynamic_cast<EffectInstance*>(holder);
        if (effect) {
            if ( useHostOverlayHandle() ) {
                effect->getNode()->removePositionHostOverlay(this);
            }
            // only the attributes that are this parameter (#2615): not that of another parameter, whose script name is
            // this parameter's Python name (KnobI::getPythonName(), that of an OpenFX parameter); nor another
            // attribute, which removeParameterFromPython() leaves too
            const NodePtr node = effect->getNode();
            if (node->getPythonAttribute( getName(), getName() ) == Node::ePythonAttributeParam) {
                node->removeParameterFromPython( getName() );
            }
            if ( ( getPythonName() != getName() ) &&
                 (node->getPythonAttribute( getPythonName(), getName() ) == Node::ePythonAttributeParam) ) {
                node->removeParameterFromPython( getPythonName() );
            }
        }
    }
    _signalSlotHandler.reset();
} // KnobHelper::deleteKnob

void
KnobHelper::setKnobGuiPointer(const KnobGuiIPtr& ptr)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->gui = ptr;
}

KnobGuiIPtr
KnobHelper::getKnobGuiPointer() const
{
    return _imp->gui.lock();
}

bool
KnobHelper::getAllDimensionVisible() const
{
    if ( getKnobGuiPointer() ) {
        return getKnobGuiPointer()->getAllDimensionsVisible();
    }

    return true;
}

#ifdef DEBUG
void
KnobHelper::debugHook()
{
    assert(true);
}

#endif

bool
KnobHelper::isDeclaredByPlugin() const
{
    return _imp->declaredByPlugin;
}

void
KnobHelper::setAsInstanceSpecific()
{
    _imp->isInstanceSpecific = true;
}

bool
KnobHelper::isInstanceSpecific() const
{
    return _imp->isInstanceSpecific;
}

void
KnobHelper::setDynamicallyCreated()
{
    _imp->dynamicallyCreated = true;
}

bool
KnobHelper::isDynamicallyCreated() const
{
    return _imp->dynamicallyCreated;
}

void
KnobHelper::setAsUserKnob(bool b)
{
    _imp->userKnob = b;
    _imp->dynamicallyCreated = b;
}

bool
KnobHelper::isUserKnob() const
{
    return _imp->userKnob;
}

void
KnobHelper::populate()
{
    KnobIPtr thisKnob = shared_from_this();
    KnobSignalSlotHandlerPtr handler = std::make_shared<KnobSignalSlotHandler>(thisKnob);

    setSignalSlotHandler(handler);

    KnobColor* isColor = dynamic_cast<KnobColor*>(this);
    KnobSeparator* isSep = dynamic_cast<KnobSeparator*>(this);
    KnobPage* isPage = dynamic_cast<KnobPage*>(this);
    KnobGroup* isGrp = dynamic_cast<KnobGroup*>(this);
    if (isPage || isGrp) {
        _imp->evaluateOnChange = false;
    }
    if (isSep) {
        _imp->IsPersistent = false;
    }
    for (int i = 0; i < _imp->dimension; ++i) {
        _imp->enabled[i] = true;
        if ( canAnimate() ) {
            _imp->curves[i] = std::make_shared<Curve>(this, i);
        }
        _imp->animationLevel[i] = eAnimationLevelNone;


        if (!isColor) {
            switch (i) {
            case 0:
                _imp->dimensionNames[i] = "x";
                break;
            case 1:
                _imp->dimensionNames[i] = "y";
                break;
            case 2:
                _imp->dimensionNames[i] = "z";
                break;
            case 3:
                _imp->dimensionNames[i] = "w";
                break;
            default:
                break;
            }
        } else {
            switch (i) {
            case 0:
                _imp->dimensionNames[i] = "r";
                break;
            case 1:
                _imp->dimensionNames[i] = "g";
                break;
            case 2:
                _imp->dimensionNames[i] = "b";
                break;
            case 3:
                _imp->dimensionNames[i] = "a";
                break;
            default:
                break;
            }
        }
    }
} // KnobHelper::populate

std::string
KnobHelper::getDimensionName(int dimension) const
{
    assert( dimension < (int)_imp->dimensionNames.size() && dimension >= 0);

    return _imp->dimensionNames[dimension];
}

void
KnobHelper::setDimensionName(int dim,
                             const std::string & name)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->dimensionNames[dim] = name;
    if (_signalSlotHandler) {
        _signalSlotHandler->s_dimensionNameChanged(dim);
    }
}

template <typename T>
const std::string &
Knob<T>::typeName() const
{
    static std::string knobNoTypeName("NoType");

    return knobNoTypeName;
}

template <typename T>
bool
Knob<T>::canAnimate() const
{
    return false;
}

void
KnobHelper::setSignalSlotHandler(const KnobSignalSlotHandlerPtr & handler)
{
    _signalSlotHandler = handler;
}

void
KnobHelper::deleteValuesAtTime(CurveChangeReason curveChangeReason,
                               const std::list<double>& times,
                               ViewSpec view,
                               int dimension, bool copyCurveValueAtTimeToInternalValue)
{
    checkDimension(dimension, "KnobHelper::deleteValuesAtTime");

    if ( times.empty() ) {
        return;
    }

    // before the check: the keys queued during the last render may animate it, on the curve that the edit changes
    const bool useGuiCurve = useGuiCurveForKeyframeEdit();
    if (!useGuiCurve) {
        // as deleteValueAtTimeWithReason()
        for (std::list<double>::const_iterator it = times.begin(); it != times.end(); ++it) {
            removeQueuedKeyFrames(dimension, *it);
        }
    }
    if ( !isEditedCurveAnimated(useGuiCurve, view, dimension) ) {
        return;
    }
    CurvePtr curve;
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (!useGuiCurve) {
        curve = _imp->curves[dimension];
    } else {
        curve = hasGui->getCurve(view, dimension);
        setGuiCurveHasChanged(view, dimension, true);
    }

    assert(curve);

    // We are about to remove the last keyframe, ensure that the internal value of the knob is the one of the animation
    if (copyCurveValueAtTimeToInternalValue) {
        copyValuesFromCurve(dimension);
    }

    try {
        for (std::list<double>::const_iterator it = times.begin(); it != times.end(); ++it) {
            curve->removeKeyFrameWithTime(*it);
        }
    } catch (const std::exception & e) {
        //qDebug() << e.what();
    }

    if (!useGuiCurve && hasGui) {
        CurvePtr guiCurve = hasGui->getCurve(view, dimension);
        assert(guiCurve);
        for (std::list<double>::const_iterator it = times.begin(); it != times.end(); ++it) {
            guiCurve->removeKeyFrameWithTime(*it);
        }
    }


    //virtual portion
    for (std::list<double>::const_iterator it = times.begin(); it != times.end(); ++it) {
        keyframeRemoved_virtual(dimension, *it);
    }


    if (_imp->holder) {
        _imp->holder->updateHasAnimation();
    }


    ValueChangedReasonEnum reason = eValueChangedReasonNatronInternalEdited;

    if (!useGuiCurve) {
        checkAnimationLevel(view, dimension);
        evaluateValueChange(dimension, *times.begin(), view, reason);
    }
    if (_signalSlotHandler) {
        _signalSlotHandler->s_redrawGuiCurve(curveChangeReason, view, dimension);
    }


    if (_signalSlotHandler /* && reason != eValueChangedReasonUserEdited*/) {
        _signalSlotHandler->s_multipleKeyFramesRemoved(times, view, dimension, (int)reason);
    }
} // KnobHelper::deleteValuesAtTime

void
KnobHelper::deleteValueAtTime(CurveChangeReason curveChangeReason,
                              double time,
                              ViewSpec view,
                              int dimension, bool copyCurveValueAtTimeToInternalValue)
{
    deleteValueAtTimeWithReason(curveChangeReason, time, view, dimension, copyCurveValueAtTimeToInternalValue,
                                eValueChangedReasonNatronInternalEdited);
}

bool
KnobHelper::appendKeyDeletionToEditBlock(double time,
                                         ViewSpec view,
                                         int dimension,
                                         bool allKeys)
{
    KnobHolder* holder = getHolder();

#ifdef DEBUG
    // as for a value that the plug-in sets (Knob<T>::setValueAtTime())
    EffectInstance* isEffect = dynamic_cast<EffectInstance*>(holder);
    if (isEffect) {
        isEffect->checkCanSetValueAndWarn();
    }
#endif

    // In an edit block of the plug-in (paramEditBegin()), the deletion is a change of the block's undo command, as a
    // value set is (Knob<T>::setValueAtTime()): the GUI deletes the keys, and the undo sets them back. The GUI's
    // deletion comes back to the caller, inside the signal (isInsideSetValue()), and deletes them. The signal's slot
    // runs inside it only on the main thread (a direct connection): elsewhere, the keys are deleted at once, without an
    // undo command, and nothing of the GUI is read.
    const QCoreApplication* const application = QCoreApplication::instance();
    if ( !application || ( QThread::currentThread() != application->thread() ) ||
         !holder || !getKnobGuiPointer() || !getCanUndo() || !_signalSlotHandler || isInsideSetValue() ) {
        return false;
    }
    // the first change of a block creates its undo command (as in Knob<T>::setValue())
    const KnobHolder::MultipleParamsEditEnum paramEditLevel = holder->takeMultipleParamsEditCreateNewCommand();
    if (paramEditLevel == KnobHolder::eMultipleParamsEditOff) {
        return false;
    }
    // inside the signal, also if its slot throws
    struct InsideSetValue
    {
        KnobHelper* const knob;
        explicit InsideSetValue(KnobHelper* k) : knob(k) { knob->addToSetValueRecursionLevel(1); }
        ~InsideSetValue() { knob->addToSetValueRecursionLevel(-1); }
        InsideSetValue(const InsideSetValue&) = delete;
        InsideSetValue& operator=(const InsideSetValue&) = delete;
    } const inside(this);
    _signalSlotHandler->s_appendParamEditKeyDeleted(view, dimension, time,
                                                    paramEditLevel == KnobHolder::eMultipleParamsEditOnCreateNewCommand,
                                                    allKeys);

    return true;
}

void
KnobHelper::deleteValueAtTimeFromPlugin(double time,
                                        ViewSpec view,
                                        int dimension)
{
    if ( appendKeyDeletionToEditBlock(time, view, dimension, false) ) {
        return;
    }
    deleteValueAtTimeWithReason(eCurveChangeReasonInternal, time, view, dimension, false, eValueChangedReasonPluginEdited);
}

void
KnobHelper::removeAnimationFromPlugin(ViewSpec view,
                                      int dimension)
{
    if ( !canAnimate() ) {
        return;
    }
    // a dimension without keys makes no change, and no undo command (as in removeAnimationWithReason())
    if ( isEditedCurveAnimated(useGuiCurveForKeyframeEdit(), view, dimension) &&
         appendKeyDeletionToEditBlock(0., view, dimension, true) ) {
        return;
    }
    removeAnimationWithReason(view, dimension, eValueChangedReasonPluginEdited);
}

void
KnobHelper::deleteValueAtTimeWithReason(CurveChangeReason curveChangeReason,
                                        double time,
                                        ViewSpec view,
                                        int dimension,
                                        bool copyCurveValueAtTimeToInternalValue,
                                        ValueChangedReasonEnum reason)
{
    checkDimension(dimension, "KnobHelper::deleteValueAtTime");

    // before the check: the keys queued during the last render may animate it, on the curve that the edit changes
    const bool useGuiCurve = useGuiCurveForKeyframeEdit();
    if (!useGuiCurve) {
        // during a render that edits the internal curve, a key queued at this time would come back when it ends
        // (the GUI curve has the queued keys, addQueuedKeyFrameToGuiCurve())
        removeQueuedKeyFrames(dimension, time);
    }
    if ( !isEditedCurveAnimated(useGuiCurve, view, dimension) ) {
        return;
    }

    CurvePtr curve;
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (!useGuiCurve) {
        curve = _imp->curves[dimension];
    } else {
        curve = hasGui->getCurve(view, dimension);
        setGuiCurveHasChanged(view, dimension, true);
    }

    assert(curve);

    // We are about to remove the last keyframe, ensure that the internal value of the knob is the one of the animation
    if (copyCurveValueAtTimeToInternalValue) {
        copyValuesFromCurve(dimension);
    }


    try {
        curve->removeKeyFrameWithTime(time);
    } catch (const std::exception & e) {
        //qDebug() << e.what();
    }

    if (!useGuiCurve && hasGui) {
        CurvePtr guiCurve = hasGui->getCurve(view, dimension);
        assert(guiCurve);
        guiCurve->removeKeyFrameWithTime(time);
    }


    //virtual portion
    keyframeRemoved_virtual(dimension, time);


    if (_imp->holder) {
        _imp->holder->updateHasAnimation();
    }


    if (!useGuiCurve) {
        checkAnimationLevel(view, dimension);
        evaluateValueChange(dimension, time, view, reason);
    }
    if (_signalSlotHandler) {
        _signalSlotHandler->s_redrawGuiCurve(curveChangeReason, view, dimension);
    }


    if (_signalSlotHandler /* && reason != eValueChangedReasonUserEdited*/) {
        _signalSlotHandler->s_keyFrameRemoved(time, view, dimension, (int)reason);
    }
} // KnobHelper::deleteValueAtTimeWithReason

void
KnobHelper::onKeyFrameRemoved(double time,
                              ViewSpec view,
                              int dimension,
                              bool copyCurveValueAtTimeToInternalValue)
{
    deleteValueAtTime(eCurveChangeReasonInternal, time, view, dimension, copyCurveValueAtTimeToInternalValue);
}

bool
KnobHelper::moveValuesAtTime(CurveChangeReason reason,
                             ViewSpec view,
                             int dimension,
                             double dt,
                             double dv,
                             std::vector<KeyFrame>* keyframes)
{
    assert(keyframes);
    assert( QThread::currentThread() == qApp->thread() );
    assert( dimension >= 0 && dimension < (int)_imp->curves.size() );

    /*
       We write on the "GUI" curve if the engine is either:
       - using it
       - is still marked as different from the "internal" curve
       Before the check: the keys queued during the last render may animate it, on the curve that the edit changes.
     */
    const bool useGuiCurve = useGuiCurveForKeyframeEdit();
    if ( !isEditedCurveAnimated(useGuiCurve, view, dimension) ) {
        return false;
    }

    for (std::size_t i = 0; i < keyframes->size(); ++i) {
        if ( !moveValueAtTimeInternal(useGuiCurve, (*keyframes)[i].getTime(), view, dimension, dt, dv, &(*keyframes)[i]) ) {
            return false;
        }
    }


    if (!useGuiCurve) {
        evaluateValueChange(dimension, getCurrentTime(), view, eValueChangedReasonNatronInternalEdited);
    } else {
        setGuiCurveHasChanged(view, dimension, true);
    }
    //notify that the gui curve has changed to redraw it
    if (_signalSlotHandler) {
        _signalSlotHandler->s_redrawGuiCurve(reason, view, dimension);
    }

    return true;
}

bool
KnobHelper::moveValueAtTimeInternal(bool useGuiCurve,
                                    double time,
                                    ViewSpec view,
                                    int dimension,
                                    double dt,
                                    double dv,
                                    KeyFrame* newKey)
{
    CurvePtr curve;
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (!useGuiCurve) {
        curve = _imp->curves[dimension];
    } else {
        assert(hasGui);
        curve = hasGui->getCurve(view, dimension);
    }
    assert(curve);

    if ( !curve->moveKeyFrameValueAndTime(time, dt, dv, newKey) ) {
        return false;
    }
    if (!useGuiCurve && hasGui) {
        CurvePtr guiCurve = hasGui->getCurve(view, dimension);
        assert(guiCurve);
        guiCurve->moveKeyFrameValueAndTime(time, dt, dv, 0);
    }
    keyframeMoved_virtual(dimension, time, *newKey);


    if (_signalSlotHandler) {
        _signalSlotHandler->s_keyFrameMoved( view, dimension, time, newKey->getTime() );
    }

    return true;
}

bool
KnobHelper::moveValueAtTime(CurveChangeReason reason,
                            double time,
                            ViewSpec view,
                            int dimension,
                            double dt,
                            double dv,
                            KeyFrame* newKey)
{
    assert( QThread::currentThread() == qApp->thread() );
    assert( dimension >= 0 && dimension < (int)_imp->curves.size() );

    /*
       We write on the "GUI" curve if the engine is either:
       - using it
       - is still marked as different from the "internal" curve
       Before the check: the keys queued during the last render may animate it, on the curve that the edit changes.
     */
    const bool useGuiCurve = useGuiCurveForKeyframeEdit();
    if ( !isEditedCurveAnimated(useGuiCurve, view, dimension) ) {
        return false;
    }

    if ( !moveValueAtTimeInternal(useGuiCurve, time, view, dimension, dt, dv, newKey) ) {
        return false;
    }

    if (!useGuiCurve) {
        evaluateValueChange(dimension, newKey->getTime(), view, eValueChangedReasonNatronInternalEdited);
    } else {
        setGuiCurveHasChanged(view, dimension, true);
    }
    //notify that the gui curve has changed to redraw it
    if (_signalSlotHandler) {
        _signalSlotHandler->s_redrawGuiCurve(reason, view, dimension);
    }

    return true;
}

bool
KnobHelper::transformValuesAtTime(CurveChangeReason curveChangeReason,
                                  ViewSpec view,
                                  int dimension,
                                  const Transform::Matrix3x3& matrix,
                                  std::vector<KeyFrame>* keyframes)
{
    assert( QThread::currentThread() == qApp->thread() );
    assert( dimension >= 0 && dimension < (int)_imp->curves.size() );

    // before the check: the keys queued during the last render may animate it, on the curve that the edit changes
    const bool useGuiCurve = useGuiCurveForKeyframeEdit();
    if ( !isEditedCurveAnimated(useGuiCurve, view, dimension) ) {
        return false;
    }

    for (std::size_t i = 0; i < keyframes->size(); ++i) {
        if ( !transformValueAtTimeInternal(useGuiCurve, (*keyframes)[i].getTime(), view, dimension, matrix, &(*keyframes)[i]) ) {
            return false;
        }
    }

    if (_signalSlotHandler) {
        _signalSlotHandler->s_redrawGuiCurve(curveChangeReason, view, dimension);
    }

    if (!useGuiCurve) {
        evaluateValueChange(dimension, getCurrentTime(), view,  eValueChangedReasonNatronInternalEdited);
    } else {
        setGuiCurveHasChanged(view, dimension, true);
    }

    return true;
}

bool
KnobHelper::transformValueAtTimeInternal(bool useGuiCurve,
                                         double time,
                                         ViewSpec view,
                                         int dimension,
                                         const Transform::Matrix3x3& matrix,
                                         KeyFrame* newKey)
{
    CurvePtr curve;
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (!useGuiCurve) {
        curve = _imp->curves[dimension];
    } else {
        assert(hasGui);
        curve = hasGui->getCurve(view, dimension);
    }
    assert(curve);

    KeyFrame k;
    int keyindex = curve->keyFrameIndex(time);
    if (keyindex == -1) {
        return false;
    }

    bool gotKey = curve->getKeyFrameWithIndex(keyindex, &k);
    if (!gotKey) {
        return false;
    }

    Transform::Point3D p;
    p.x = k.getTime();
    p.y = k.getValue();
    p.z = 1;

    p = Transform::matApply(matrix, p);


    if ( !curve->isYComponentMovable() ) {
        // the value of a string keyframe references its string (see StringAnimationManager)
        p.y = k.getValue();
    } else if ( curve->areKeyFramesValuesClampedToIntegers() ) {
        p.y = std::floor(p.y + 0.5);
    } else if ( curve->areKeyFramesValuesClampedToBooleans() ) {
        p.y = p.y < 0.5 ? 0 : 1;
    }


    try {
        *newKey = curve->setKeyFrameValueAndTime(p.x, p.y, keyindex, NULL);
    } catch (...) {
        return false;
    }

    if (!useGuiCurve && hasGui) {
        CurvePtr guiCurve = hasGui->getCurve(view, dimension);
        try {
            guiCurve->setKeyFrameValueAndTime(p.x, p.y, keyindex, NULL);
        } catch (...) {
            return false;
        }
    }

    keyframeMoved_virtual(dimension, time, *newKey);

    if (_signalSlotHandler) {
        _signalSlotHandler->s_keyFrameMoved(view, dimension, time, p.x);
    }

    return true;
} // KnobHelper::transformValueAtTimeInternal

bool
KnobHelper::transformValueAtTime(CurveChangeReason curveChangeReason,
                                 double time,
                                 ViewSpec view,
                                 int dimension,
                                 const Transform::Matrix3x3& matrix,
                                 KeyFrame* newKey)
{
    assert( QThread::currentThread() == qApp->thread() );
    assert( dimension >= 0 && dimension < (int)_imp->curves.size() );

    // before the check: the keys queued during the last render may animate it, on the curve that the edit changes
    const bool useGuiCurve = useGuiCurveForKeyframeEdit();
    if ( !isEditedCurveAnimated(useGuiCurve, view, dimension) ) {
        return false;
    }

    if ( !transformValueAtTimeInternal(useGuiCurve, time, view, dimension, matrix, newKey) ) {
        return false;
    }

    if (_signalSlotHandler) {
        _signalSlotHandler->s_redrawGuiCurve(curveChangeReason, view, dimension);
    }

    if (!useGuiCurve) {
        evaluateValueChange(dimension, getCurrentTime(), view,  eValueChangedReasonNatronInternalEdited);
    } else {
        setGuiCurveHasChanged(view, dimension, true);
    }

    return true;
}

void
KnobHelper::cloneCurve(ViewSpec view,
                       int dimension,
                       const Curve& curve)
{
    assert( dimension >= 0 && dimension < (int)_imp->curves.size() );
    CurvePtr thisCurve;
    KnobGuiIPtr hasGui = getKnobGuiPointer();
    const bool useGuiCurve = useGuiCurveForKeyframeEdit();
    if (!useGuiCurve) {
        thisCurve = _imp->curves[dimension];
    } else {
        assert(hasGui);
        thisCurve = hasGui->getCurve(view, dimension);
        setGuiCurveHasChanged(view, dimension, true);
    }
    assert(thisCurve);

    if (_signalSlotHandler) {
        _signalSlotHandler->s_animationAboutToBeRemoved(view, dimension);
        _signalSlotHandler->s_animationRemoved(view, dimension);
    }
    thisCurve->clone(curve);
    // the node renders each frame only while its holder knows that it animates (KnobHolder::getHasAnimation())
    if (_imp->holder) {
        _imp->holder->updateHasAnimation();
    }
    // (not animationRemoved_virtual(): the keyframes are replaced, and those that are the same keep their data)
    keyframesCloned_virtual(dimension, curve);
    if (!useGuiCurve) {
        evaluateValueChange(dimension, getCurrentTime(), view,  eValueChangedReasonNatronInternalEdited);
        guiCurveCloneInternalCurve(eCurveChangeReasonInternal, view, dimension, eValueChangedReasonNatronInternalEdited);
    }

    if (_signalSlotHandler) {
        std::list<double> keysList;
        KeyFrameSet keys = thisCurve->getKeyFrames_mt_safe();
        for (KeyFrameSet::iterator it = keys.begin(); it != keys.end(); ++it) {
            keysList.push_back( it->getTime() );
        }
        if ( !keysList.empty() ) {
            _signalSlotHandler->s_multipleKeyFramesSet(keysList, view, dimension, (int)eValueChangedReasonNatronInternalEdited);
        }
    }
}

bool
KnobHelper::setInterpolationAtTime(CurveChangeReason reason,
                                   ViewSpec view,
                                   int dimension,
                                   double time,
                                   KeyframeTypeEnum interpolation,
                                   KeyFrame* newKey)
{
    assert( QThread::currentThread() == qApp->thread() );
    assert( dimension >= 0 && dimension < (int)_imp->curves.size() );

    // before the check: the keys queued during the last render may animate it, on the curve that the edit changes
    const bool useGuiCurve = useGuiCurveForKeyframeEdit();
    if ( !isEditedCurveAnimated(useGuiCurve, view, dimension) ) {
        return false;
    }

    CurvePtr curve;
    KnobGuiIPtr hasGui = getKnobGuiPointer();
    if (!useGuiCurve) {
        curve = _imp->curves[dimension];
    } else {
        assert(hasGui);
        curve = hasGui->getCurve(view, dimension);
        setGuiCurveHasChanged(view, dimension, true);
    }
    assert(curve);

    int keyIndex = curve->keyFrameIndex(time);
    if (keyIndex == -1) {
        return false;
    }

    *newKey = curve->setKeyFrameInterpolation(interpolation, keyIndex);

    if (!useGuiCurve && hasGui) {
        CurvePtr guiCurve = hasGui->getCurve(view, dimension);
        assert(guiCurve);
        guiCurve->setKeyFrameInterpolation(interpolation, keyIndex);
    }

    if (!useGuiCurve) {
        evaluateValueChange(dimension, time, view, eValueChangedReasonNatronInternalEdited);
    }
    if (_signalSlotHandler) {
        _signalSlotHandler->s_redrawGuiCurve(reason, view, dimension);
    }

    if (_signalSlotHandler) {
        _signalSlotHandler->s_keyFrameInterpolationChanged(time, view, dimension);
    }

    return true;
}

bool
KnobHelper::moveDerivativesAtTime(CurveChangeReason reason,
                                  ViewSpec view,
                                  int dimension,
                                  double time,
                                  double left,
                                  double right)
{
    assert( QThread::currentThread() == qApp->thread() );
    checkDimension(dimension, "KnobHelper::moveDerivativesAtTime");

    // before the check: the keys queued during the last render may animate it, on the curve that the edit changes
    const bool useGuiCurve = useGuiCurveForKeyframeEdit();
    if ( !isEditedCurveAnimated(useGuiCurve, view, dimension) ) {
        return false;
    }

    CurvePtr curve;
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (!useGuiCurve) {
        curve = _imp->curves[dimension];
    } else {
        assert(hasGui);
        curve = hasGui->getCurve(view, dimension);
        setGuiCurveHasChanged(view, dimension, true);
    }

    assert(curve);

    int keyIndex = curve->keyFrameIndex(time);
    if (keyIndex == -1) {
        return false;
    }

    curve->setKeyFrameInterpolation(eKeyframeTypeFree, keyIndex);
    curve->setKeyFrameDerivatives(left, right, keyIndex);

    if (!useGuiCurve && hasGui) {
        CurvePtr guiCurve = hasGui->getCurve(view, dimension);
        assert(guiCurve);
        guiCurve->setKeyFrameInterpolation(eKeyframeTypeFree, keyIndex);
        guiCurve->setKeyFrameDerivatives(left, right, keyIndex);
    }

    if (!useGuiCurve) {
        evaluateValueChange(dimension, time, view, eValueChangedReasonNatronInternalEdited);
    }
    if (_signalSlotHandler) {
        _signalSlotHandler->s_redrawGuiCurve(reason, view, dimension);
    }

    if (_signalSlotHandler) {
        _signalSlotHandler->s_derivativeMoved(time, view, dimension);
    }

    return true;
} // KnobHelper::moveDerivativesAtTime

bool
KnobHelper::moveDerivativeAtTime(CurveChangeReason reason,
                                 ViewSpec view,
                                 int dimension,
                                 double time,
                                 double derivative,
                                 bool isLeft)
{
    assert( QThread::currentThread() == qApp->thread() );
    checkDimension(dimension, "KnobHelper::moveDerivativeAtTime");

    // before the check: the keys queued during the last render may animate it, on the curve that the edit changes
    const bool useGuiCurve = useGuiCurveForKeyframeEdit();
    if ( !isEditedCurveAnimated(useGuiCurve, view, dimension) ) {
        return false;
    }

    CurvePtr curve;
    KnobGuiIPtr hasGui = getKnobGuiPointer();
    if (!useGuiCurve) {
        curve = _imp->curves[dimension];
    } else {
        assert(hasGui);
        curve = hasGui->getCurve(view, dimension);
        setGuiCurveHasChanged(view, dimension, true);
    }
    assert(curve);

    int keyIndex = curve->keyFrameIndex(time);
    if (keyIndex == -1) {
        return false;
    }

    curve->setKeyFrameInterpolation(eKeyframeTypeBroken, keyIndex);
    if (isLeft) {
        curve->setKeyFrameLeftDerivative(derivative, keyIndex);
    } else {
        curve->setKeyFrameRightDerivative(derivative, keyIndex);
    }

    if (!useGuiCurve && hasGui) {
        CurvePtr guiCurve = hasGui->getCurve(view, dimension);
        assert(guiCurve);
        guiCurve->setKeyFrameInterpolation(eKeyframeTypeBroken, keyIndex);
        if (isLeft) {
            guiCurve->setKeyFrameLeftDerivative(derivative, keyIndex);
        } else {
            guiCurve->setKeyFrameRightDerivative(derivative, keyIndex);
        }
    }


    if (!useGuiCurve) {
        evaluateValueChange(dimension, time, view, eValueChangedReasonNatronInternalEdited);
    }
    if (_signalSlotHandler) {
        _signalSlotHandler->s_redrawGuiCurve(reason, view, dimension);
    }

    if (_signalSlotHandler) {
        _signalSlotHandler->s_derivativeMoved(time, view, dimension);
    }

    return true;
} // KnobHelper::moveDerivativeAtTime

void
KnobHelper::removeAnimationWithReason(ViewSpec view,
                                      int dimension,
                                      ValueChangedReasonEnum reason)
{
    checkDimension(dimension, "KnobHelper::removeAnimationWithReason");

    // before the check: the keys queued during the last render may animate it, on the curve that the edit changes
    const bool useGuiCurve = useGuiCurveForKeyframeEdit();
    if ( !isEditedCurveAnimated(useGuiCurve, view, dimension) ) {
        return;
    }

    CurvePtr curve;
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (!useGuiCurve) {
        curve = _imp->curves[dimension];
    } else {
        assert(hasGui);
        curve = hasGui->getCurve(view, dimension);
        setGuiCurveHasChanged(view, dimension, true);
    }

    if ( _signalSlotHandler && (reason != eValueChangedReasonUserEdited) ) {
        _signalSlotHandler->s_animationAboutToBeRemoved(view, dimension);
    }

    copyValuesFromCurve(dimension);

    assert(curve);
    if (curve) {
        curve->clearKeyFrames();
    }
    // the curve of the GUI (Curve Editor, Dope Sheet) too, as the other edits of the keyframes do
    if (!useGuiCurve && hasGui) {
        CurvePtr guiCurve = hasGui->getCurve(view, dimension);
        if (guiCurve) {
            guiCurve->clearKeyFrames();
        }
    }

    if ( _signalSlotHandler && (reason != eValueChangedReasonUserEdited) ) {
        _signalSlotHandler->s_animationRemoved(view, dimension);
    }

    animationRemoved_virtual(dimension);

    if (_imp->holder) {
        _imp->holder->updateHasAnimation();
    }


    if (!useGuiCurve) {
        //virtual portion
        evaluateValueChange(dimension, getCurrentTime(), view, reason);
        guiCurveCloneInternalCurve(eCurveChangeReasonInternal, view, dimension, reason);
    } else {
        if (_signalSlotHandler) {
            _signalSlotHandler->s_redrawGuiCurve(eCurveChangeReasonInternal, view, dimension);
        }
    }
} // KnobHelper::removeAnimationWithReason

void
KnobHelper::clearExpressionsResultsIfNeeded(std::map<int, ValueChangedReasonEnum>& modifiedDimensions)
{
    QMutexLocker k(&_imp->mustCloneGuiCurvesMutex);

    for (int i = 0; i < getDimension(); ++i) {
        if (_imp->mustClearExprResults[i]) {
            clearExpressionsResults(i);
            _imp->mustClearExprResults[i] = false;
            modifiedDimensions.insert( std::make_pair(i, eValueChangedReasonNatronInternalEdited) );
        }
    }
}

CurvePtr
KnobHelper::guiCurveEditedDuringRender(int dimension) const
{
    QMutexLocker k(&_imp->mustCloneGuiCurvesMutex);
    if ( ( dimension < 0 ) || ( dimension >= (int)_imp->mustCloneGuiCurves.size() ) || !_imp->mustCloneGuiCurves[dimension] ) {
        return CurvePtr();
    }
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    return hasGui ? hasGui->getCurve(ViewIdx(0), dimension) : CurvePtr();
}

void
KnobHelper::cloneInternalCurvesIfNeeded(std::map<int, ValueChangedReasonEnum>& modifiedDimensions)
{
    QMutexLocker k(&_imp->mustCloneGuiCurvesMutex);

    for (int i = 0; i < getDimension(); ++i) {
        if (_imp->mustCloneInternalCurves[i]) {
            guiCurveCloneInternalCurve(eCurveChangeReasonInternal, ViewIdx(0), i, eValueChangedReasonNatronInternalEdited);
            _imp->mustCloneInternalCurves[i] = false;
            modifiedDimensions.insert( std::make_pair(i, eValueChangedReasonNatronInternalEdited) );
        }
    }
}

void
KnobHelper::setInternalCurveHasChanged(ViewSpec /*view*/,
                                       int dimension,
                                       bool changed)
{
    QMutexLocker k(&_imp->mustCloneGuiCurvesMutex);

    _imp->mustCloneInternalCurves[dimension] = changed;
}

void
KnobHelper::cloneGuiCurvesIfNeeded(std::map<int, ValueChangedReasonEnum>& modifiedDimensions)
{
    if ( !canAnimate() ) {
        return;
    }

    bool hasChanged = false;
    QMutexLocker k(&_imp->mustCloneGuiCurvesMutex);
    for (int i = 0; i < getDimension(); ++i) {
        if (_imp->mustCloneGuiCurves[i]) {
            hasChanged = true;
            CurvePtr curve = _imp->curves[i];
            assert(curve);
            KnobGuiIPtr hasGui = getKnobGuiPointer();
            CurvePtr guicurve;
            if (hasGui) {
                guicurve = hasGui->getCurve(ViewIdx(0), i);
                assert(guicurve);
                curve->clone(*guicurve);
            }

            _imp->mustCloneGuiCurves[i] = false;

            modifiedDimensions.insert( std::make_pair(i, eValueChangedReasonUserEdited) );
        }
    }
    if (hasChanged && _imp->holder) {
        _imp->holder->updateHasAnimation();
    }
}

void
KnobHelper::guiCurveCloneInternalCurve(CurveChangeReason curveChangeReason,
                                       ViewSpec view,
                                       int dimension,
                                       ValueChangedReasonEnum reason)
{
    if ( !canAnimate() ) {
        return;
    }
    KnobGuiIPtr hasGui = getKnobGuiPointer();
    if (hasGui) {
        {
            // in a bracket of changes of the curves: copied once, at its end
            QMutexLocker l(&_imp->curvesChangesMutex);
            if ( (_imp->curvesChangesBrackets > 0) && ( _imp->curvesChangesThread == QThread::currentThread() ) ) {
                _imp->curvesChangesGuiClones[dimension] = KnobHelperPrivate::GuiCurveClone{curveChangeReason, view, reason};

                return;
            }
        }
        CurvePtr guicurve = hasGui->getCurve(view, dimension);
        assert(guicurve);
        guicurve->clone( *(_imp->curves[dimension]) );
        if ( _signalSlotHandler && (reason != eValueChangedReasonUserEdited) ) {
            _signalSlotHandler->s_redrawGuiCurve(curveChangeReason, view, dimension);
        }
    }
}

CurvePtr
KnobHelper::getGuiCurve(ViewSpec view,
                        int dimension,
                        bool byPassMaster) const
{
    if ( !canAnimate() ) {
        return CurvePtr();
    }

    std::pair<int, KnobIPtr> master = getMaster(dimension);
    if (!byPassMaster && master.second) {
        return master.second->getGuiCurve(view, master.first);
    }

    KnobGuiIPtr hasGui = getKnobGuiPointer();
    if (hasGui) {
        return hasGui->getCurve(view, dimension);
    } else {
        return CurvePtr();
    }
}

void
KnobHelper::setGuiCurveHasChanged(ViewSpec /*view*/,
                                  int dimension,
                                  bool changed)
{
    assert( dimension < (int)_imp->mustCloneGuiCurves.size() );
    QMutexLocker k(&_imp->mustCloneGuiCurvesMutex);
    _imp->mustCloneGuiCurves[dimension] = changed;
}

bool
KnobHelper::hasGuiCurveChanged(ViewSpec /*view*/,
                               int dimension) const
{
    assert( dimension < (int)_imp->mustCloneGuiCurves.size() );
    QMutexLocker k(&_imp->mustCloneGuiCurvesMutex);

    return _imp->mustCloneGuiCurves[dimension];
}

// The render that queued values (and the GUI curve edits made during it) has ended, but the main thread hasn't handled
// its Node::dequeueActions() yet: e.g. the undo of an overlay drag right after the render ended removed the key that
// the drag added from the internal curve, which didn't have it yet, and the queued key came back with the dragged value.
// A parameter that a render to disk listens to holds its values as during a render (holdForDiskRender()), until that
// render ends: its keyframe edits change the GUI curve too, which the end of the render copies.
bool
KnobHelper::useGuiCurveForKeyframeEdit()
{
    if ( _imp->shouldUseGuiCurve() || ( _imp->holder && _imp->gui.lock() && holdForDiskRender() ) ) {
        return true;
    }
    setQueuedValuesBeforeKeyframeEdit();

    return false;
}

bool
KnobHelper::useGuiCurveForKeyFrameSet()
{
    // as useGuiCurveForKeyframeEdit(): during a render, or one to disk that listens to this parameter
    const bool useGuiCurve = _imp->gui.lock() &&
                             ( !_imp->holder || !_imp->holder->isSetValueCurrentlyPossible() || holdForDiskRender() );
    if (!useGuiCurve) {
        setQueuedValuesBeforeKeyframeEdit();
    }

    return useGuiCurve;
}

CurvePtr
KnobHelper::getCurveForKeyFrameSet(ViewSpec view,
                                   int dimension)
{
    return useGuiCurveForKeyFrameSet() ? getGuiCurve(view, dimension) : getCurve(view, dimension);
}

// Only when a set would set them (Knob<T>::setValue()): not during a render, which edits the internal curve of a
// parameter without a GUI (e.g. in NatronRenderer) and keeps the queued values for its end
void
KnobHelper::setQueuedValuesBeforeKeyframeEdit()
{
    if ( !_imp->holder || _imp->holder->isSetValueCurrentlyPossible() ) {
        dequeueValuesSet(true /*disableEvaluation*/);
    }
}

// The GUI curve has the keys queued during a render before the internal curve (addQueuedKeyFrameToGuiCurve()): e.g. a
// static parameter whose first key is queued is animated there only
bool
KnobHelper::isEditedCurveAnimated(bool useGuiCurve,
                                  ViewSpec view,
                                  int dimension) const
{
    if ( !canAnimate() ) {
        return false;
    }
    if (!useGuiCurve) {
        return isAnimated(dimension, view);
    }
    KnobGuiIPtr hasGui = getKnobGuiPointer();
    assert(hasGui);
    CurvePtr guiCurve = hasGui ? hasGui->getCurve(view, dimension) : CurvePtr();

    return guiCurve && guiCurve->isAnimated();
}

CurvePtr KnobHelper::getCurve(ViewSpec view,
                              int dimension,
                              bool byPassMaster) const
{
    if ( (dimension < 0) || ( dimension >= (int)_imp->curves.size() ) ) {
        return CurvePtr();
    }

    std::pair<int, KnobIPtr> master = getMaster(dimension);
    if (!byPassMaster && master.second) {
        return master.second->getCurve(view, master.first);
    }

    return _imp->curves[dimension];
}

bool
KnobHelper::isAnimated(int dimension,
                       ViewSpec view) const
{
    if ( !canAnimate() ) {
        return false;
    }
    CurvePtr curve = getCurve(view, dimension);
    assert(curve);

    return curve->isAnimated();
}

const std::vector<CurvePtr> &
KnobHelper::getCurves() const
{
    return _imp->curves;
}

int
KnobHelper::getDimension() const
{
    return _imp->dimension;
}

void
KnobHelper::checkDimension(int dimension,
                           const char* function) const
{
    if ( (dimension < 0) || (dimension >= _imp->dimension) ) {
        throw std::invalid_argument( std::string(function) + "(): Dimension out of range" );
    }
}

void
KnobHelper::beginChanges()
{
    if (_imp->holder) {
        _imp->holder->beginChanges();
    }
}

void
KnobHelper::endChanges()
{
    if (_imp->holder) {
        _imp->holder->endChanges();
    }
}

void
KnobHelper::beginCurvesChanges()
{
    {
        QMutexLocker l(&_imp->curvesChangesMutex);
        if (_imp->curvesChangesBrackets++ == 0) {
            _imp->curvesChangesThread = QThread::currentThread();
            KnobGuiIPtr hasGui = getKnobGuiPointer();
            if (hasGui) {
                for (int i = 0; i < (int)_imp->curves.size(); ++i) {
                    CurvePtr guiCurve = hasGui->getCurve(ViewIdx(0), i);
                    if (guiCurve) {
                        guiCurve->beginChanges();
                        _imp->curvesChangesGuiCurves.push_back(guiCurve);
                    }
                }
            }
        }
    }
    for (const CurvePtr& curve : _imp->curves) {
        if (curve) {
            curve->beginChanges();
        }
    }
}

bool
KnobHelper::endCurvesChanges()
{
    std::set<int> dimensions;
    double time;
    ViewSpec view;
    ValueChangedReasonEnum reason;
    ValueChangedReasonEnum originalReason;
    std::map<int, KnobHelperPrivate::GuiCurveClone> guiClones;
    std::vector<CurvePtr> guiCurves;
    {
        QMutexLocker l(&_imp->curvesChangesMutex);
        if (_imp->curvesChangesBrackets <= 0) {
            return false;
        }
        if (--_imp->curvesChangesBrackets == 0) {
            _imp->curvesChangesThread = nullptr;
            dimensions.swap(_imp->curvesChangesDimensions);
            guiClones.swap(_imp->curvesChangesGuiClones);
            guiCurves.swap(_imp->curvesChangesGuiCurves);
        }
        time = _imp->curvesChangesTime;
        view = _imp->curvesChangesView;
        reason = _imp->curvesChangesReason;
        originalReason = _imp->curvesChangesOriginalReason;
    }
    for (const CurvePtr& curve : _imp->curves) {
        if (curve) {
            curve->endChanges();
        }
    }
    for (const CurvePtr& guiCurve : guiCurves) {
        guiCurve->endChanges();
    }
    for (const auto& clone : guiClones) {
        guiCurveCloneInternalCurve(clone.second.curveChangeReason, clone.second.view, clone.first, clone.second.reason);
    }
    // the bracket is closed: a change made by the handlers is reported at once
    if ( !dimensions.empty() ) {
        reportValueChange(dimensions, time, view, reason, originalReason);
    }

    return true;
}

static bool sameViewSpec(ViewSpec a, ViewSpec b);

bool
KnobHelper::collectCurvesChange(const std::set<int>& dimensions,
                                double time,
                                ViewSpec view,
                                ValueChangedReasonEnum reason,
                                ValueChangedReasonEnum originalReason)
{
    std::set<int> previous;
    double previousTime;
    ViewSpec previousView;
    ValueChangedReasonEnum previousReason;
    ValueChangedReasonEnum previousOriginalReason;
    {
        QMutexLocker l(&_imp->curvesChangesMutex);
        if ( (_imp->curvesChangesBrackets == 0) || ( _imp->curvesChangesThread != QThread::currentThread() ) ) {
            return false;
        }
        // a change with other reasons or another view: the changes collected before it are reported first, as
        // KnobDimensionsChange_RAII does
        if ( !_imp->curvesChangesDimensions.empty() &&
             ( (_imp->curvesChangesReason != reason) || (_imp->curvesChangesOriginalReason != originalReason) ||
               !sameViewSpec(_imp->curvesChangesView, view) ) ) {
            previous.swap(_imp->curvesChangesDimensions);
            previousTime = _imp->curvesChangesTime;
            previousView = _imp->curvesChangesView;
            previousReason = _imp->curvesChangesReason;
            previousOriginalReason = _imp->curvesChangesOriginalReason;
        }
        _imp->curvesChangesDimensions.insert( dimensions.begin(), dimensions.end() );
        _imp->curvesChangesTime = time;
        _imp->curvesChangesView = view;
        _imp->curvesChangesReason = reason;
        _imp->curvesChangesOriginalReason = originalReason;
    }
    if ( !previous.empty() ) {
        // outside the bracket: reported at once
        reportValueChangeNow(previous, previousTime, previousView, previousReason, previousOriginalReason);
    }

    return true;
}

void
KnobHelper::blockValueChanges()
{
    QMutexLocker k(&_imp->valueChangedBlockedMutex);

    ++_imp->valueChangedBlocked;
}

void
KnobHelper::unblockValueChanges()
{
    QMutexLocker k(&_imp->valueChangedBlockedMutex);

    --_imp->valueChangedBlocked;
}

bool
KnobHelper::isValueChangesBlocked() const
{
    QMutexLocker k(&_imp->valueChangedBlockedMutex);

    return _imp->valueChangedBlocked > 0;
}

void
KnobHelper::blockListenersNotification()
{
    QMutexLocker k(&_imp->valueChangedBlockedMutex);

    ++_imp->listenersNotificationBlocked;
}

void
KnobHelper::unblockListenersNotification()
{
    QMutexLocker k(&_imp->valueChangedBlockedMutex);

    --_imp->listenersNotificationBlocked;
}

bool
KnobHelper::isListenersNotificationBlocked() const
{
    QMutexLocker k(&_imp->valueChangedBlockedMutex);

    return _imp->listenersNotificationBlocked > 0;
}

bool
KnobHelper::evaluateValueChangeInternal(int dimension,
                                        double time,
                                        ViewSpec view,
                                        ValueChangedReasonEnum reason,
                                        ValueChangedReasonEnum originalReason)
{
    onInternalValueChanged(dimension, time, view);
    if ( KnobDimensionsChange_RAII::collect(this, dimension, time, view, reason, originalReason) ) {
        return false;
    }

    std::set<int> dimensions;
    dimensions.insert(dimension);

    return reportValueChange(dimensions, time, view, reason, originalReason);
}

bool
KnobHelper::reportValueChange(const std::set<int>& dimensions,
                              double time,
                              ViewSpec view,
                              ValueChangedReasonEnum reason,
                              ValueChangedReasonEnum originalReason)
{
    // in a bracket of changes of the curves (beginCurvesChanges()): reported once, at its end
    if ( collectCurvesChange(dimensions, time, view, reason, originalReason) ) {
        return false;
    }

    return reportValueChangeNow(dimensions, time, view, reason, originalReason);
}

bool
KnobHelper::reportValueChangeNow(const std::set<int>& dimensions,
                                 double time,
                                 ViewSpec view,
                                 ValueChangedReasonEnum reason,
                                 ValueChangedReasonEnum originalReason)
{
    assert( !dimensions.empty() );
    AppInstancePtr app;

    if (_imp->holder) {
        app = _imp->holder->getApp();
    }
    bool refreshWidget = !app || hasAnimation() || time == app->getTimeLine()->currentFrame();

    bool ret = false;
    /// For eValueChangedReasonTimeChanged we never call the instanceChangedAction and evaluate otherwise it would just throttle
    /// the application responsiveness
    if ( ( (originalReason != eValueChangedReasonTimeChanged) || evaluateValueChangeOnTimeChange() ) && _imp->holder ) {
        // one bracket: the holder merges the dimensions into one change of the knob (appendValueChange())
        KnobChanges_RAII changes(_imp->holder);
        KnobIPtr thisShared = shared_from_this();
        assert(thisShared);
        for (std::set<int>::const_iterator it = dimensions.begin(); it != dimensions.end(); ++it) {
            _imp->holder->appendValueChange(thisShared, *it, refreshWidget, time, view, originalReason, reason);
        }
        ret |= changes.end();
    }


    if (!_imp->holder) {
        const int dimension = (dimensions.size() == 1) ? *dimensions.begin() : -1;
        computeHasModifications();
        if (refreshWidget && _signalSlotHandler) {
            _signalSlotHandler->s_valueChanged(view, dimension, (int)reason);
        }
        if ( !isListenersNotificationBlocked() ) {
            refreshListenersAfterValueChange(view, originalReason, dimension);
        }
        checkAnimationLevel(view, dimension);
    }

    return ret;
} // KnobHelper::reportValueChangeNow

bool
KnobHelper::evaluateValueChange(int dimension,
                                double time,
                                ViewSpec view,
                                ValueChangedReasonEnum reason)
{
    return evaluateValueChangeInternal(dimension, time, view, reason, reason);
}

bool
KnobHelper::evaluateValueChanges(const std::set<int>& dimensions,
                                 double time,
                                 ViewSpec view,
                                 ValueChangedReasonEnum reason)
{
    if ( dimensions.empty() ) {
        return false;
    }
    bool collected = false;
    for (std::set<int>::const_iterator it = dimensions.begin(); it != dimensions.end(); ++it) {
        onInternalValueChanged(*it, time, view);
        // all or none: the same KnobDimensionsChange_RAII collects them
        collected = KnobDimensionsChange_RAII::collect(this, *it, time, view, reason, reason);
    }
    if (collected) {
        return false;
    }

    return reportValueChange(dimensions, time, view, reason, reason);
}

// The innermost KnobDimensionsChange_RAII of this thread (they nest as the scopes that make them)
static thread_local KnobDimensionsChange_RAII* gDimensionsChange = 0;

static bool
sameViewSpec(ViewSpec a,
             ViewSpec b)
{
    if ( a.isViewIdx() && b.isViewIdx() ) {
        return a.value() == b.value();
    }

    return ( a.isAll() && b.isAll() ) || ( a.isCurrent() && b.isCurrent() );
}

KnobDimensionsChange_RAII::KnobDimensionsChange_RAII(KnobI* knob)
    : _knob( dynamic_cast<KnobHelper*>(knob) )
    , _marksOnly(0)
    , _previous(gDimensionsChange)
    , _ended(false)
    , _reporting(false)
    , _marking(false)
    , _oneChange(false)
    , _dimensions()
    , _recording(0)
    , _inSetValue(false)
    , _time(0.)
    , _view()
    , _reason(eValueChangedReasonNatronInternalEdited)
    , _originalReason(eValueChangedReasonNatronInternalEdited)
    , _queued(false)
    , _queuedTime(0.)
    , _queuedView()
    , _queuedReason(eValueChangedReasonNatronInternalEdited)
    , _queuedRecording(0)
{
    const KnobDimensionsChange_RAII* outer = _knob ? find(_knob) : 0;
    if (outer) {
        // the outer one collects the changes of the knob; if it has ended its writes (endWrites()), this one marks
        // its own (it is in the chain so that this thread reads them, marksWrites())
        if (!outer->_marking) {
            _marksOnly = _knob;
            gDimensionsChange = this;
            _marksOnly->beginMultiDimensionWrite();
        }
        _knob = 0;
    }
    if (_knob) {
        gDimensionsChange = this;
        beginMark();
    }
}

KnobDimensionsChange_RAII::KnobDimensionsChange_RAII(const KnobIPtr& knob,
                                                     double time,
                                                     ViewSpec view,
                                                     ValueChangedReasonEnum reason)
    : KnobDimensionsChange_RAII( knob.get() )
{
    if (_knob) {
        _oneChange = true;
        _time = _queuedTime = time;
        _view = _queuedView = view;
        _reason = _originalReason = _queuedReason = reason;
    }
}

KnobDimensionsChange_RAII::~KnobDimensionsChange_RAII()
{
    end();
}

void
KnobDimensionsChange_RAII::end()
{
    if (_marksOnly) {
        KnobHelper* const knob = _marksOnly;
        _marksOnly = 0;
        assert(gDimensionsChange == this);
        gDimensionsChange = _previous;
        knob->endMultiDimensionWrite();

        return;
    }
    if (!_knob || _ended) {
        return;
    }
    // ended now: if a report throws, the destructor does not end it a second time
    _ended = true;
    // the values are set: the readers see them all, also the handlers that the reports call on other threads
    endMark();
    // LIFO (see the class comment): an inner collector ended after this one would be left in the chain
    assert(gDimensionsChange == this);
    gDimensionsChange = _previous;
    // from now on, the changes of the knob (e.g. made by its handler) are reported at once
    reportCollected();
    reportQueued();
    _knob = 0;
}

void
KnobDimensionsChange_RAII::endWrites()
{
    if (_knob && !_ended) {
        endMark();
    }
}

// While the collector reports: the changes of its knob are reported at once, and the knob's setValue() recursion level
// is held up if asked. Restored also if a handler throws (E.6, E.19).
class KnobDimensionsChange_RAII::ReportingScope
{
    KnobDimensionsChange_RAII* const _c;
    const bool _insideSetValue;

public:
    ReportingScope(KnobDimensionsChange_RAII* c,
                   bool insideSetValue)
        : _c(c)
        , _insideSetValue(insideSetValue)
    {
        _c->_reporting = true;
        if (_insideSetValue) {
            _c->_knob->addToSetValueRecursionLevel(1);
        }
    }

    ~ReportingScope()
    {
        if (_insideSetValue) {
            _c->_knob->addToSetValueRecursionLevel(-1);
        }
        _c->_reporting = false;
    }

    ReportingScope(const ReportingScope&) = delete;
    ReportingScope& operator=(const ReportingScope&) = delete;
};

void
KnobDimensionsChange_RAII::beginMark()
{
    assert(!_marking);
    _marking = true;
    _knob->beginMultiDimensionWrite();
}

void
KnobDimensionsChange_RAII::endMark()
{
    if (_marking) {
        _marking = false;
        _knob->endMultiDimensionWrite();
    }
}

bool
KnobDimensionsChange_RAII::marksWrites(const KnobHelper* knob)
{
    for (const KnobDimensionsChange_RAII * c = gDimensionsChange; c; c = c->_previous) {
        if ( ( (c->_knob == knob) && c->_marking ) || (c->_marksOnly == knob) ) {
            return true;
        }
    }

    return false;
}

KnobDimensionsChange_RAII*
KnobDimensionsChange_RAII::find(const KnobHelper* knob)
{
    KnobDimensionsChange_RAII* c = gDimensionsChange;

    while ( c && (c->_knob != knob) ) {
        c = c->_previous;
    }
    if (c && c->_reporting) {
        return 0;
    }

    return c;
}

bool
KnobDimensionsChange_RAII::collect(KnobHelper* knob,
                                   int dimension,
                                   double time,
                                   ViewSpec view,
                                   ValueChangedReasonEnum reason,
                                   ValueChangedReasonEnum originalReason)
{
    KnobDimensionsChange_RAII* c = find(knob);

    if (!c) {
        return false;
    }
    if ( !c->_oneChange && !c->_dimensions.empty() &&
         ( (c->_reason != reason) || (c->_originalReason != originalReason) || !sameViewSpec(c->_view, view) ) ) {
        c->reportCollected();
    }
    // as setValue() would have reported it (see the class comment)
    KnobHolder::ValueChanges* recording = KnobHolder::ValueChangesRecorder::current();
    if ( c->_dimensions.empty() || !c->_recording ) {
        c->_recording = recording;
    }
    if ( knob->isInsideSetValue() ) {
        c->_inSetValue = true;
    }
    c->_dimensions.insert(dimension);
    if (c->_oneChange) {
        return true;
    }
    c->_time = time;
    c->_view = view;
    c->_reason = reason;
    c->_originalReason = originalReason;

    return true;
}

bool
KnobDimensionsChange_RAII::collectQueued(KnobHelper* knob,
                                         double time,
                                         ViewSpec view,
                                         ValueChangedReasonEnum reason)
{
    KnobDimensionsChange_RAII* c = find(knob);

    if (!c) {
        return false;
    }
    if ( !c->_oneChange && c->_queued && ( (c->_queuedReason != reason) || !sameViewSpec(c->_queuedView, view) ) ) {
        c->reportQueued();
    }
    KnobHolder::ValueChanges* recording = KnobHolder::ValueChangesRecorder::current();
    if ( !c->_queued || !c->_queuedRecording ) {
        c->_queuedRecording = recording;
    }
    c->_queued = true;
    if (c->_oneChange) {
        return true;
    }
    c->_queuedTime = time;
    c->_queuedView = view;
    c->_queuedReason = reason;

    return true;
}

void
KnobDimensionsChange_RAII::reportCollected()
{
    if ( _dimensions.empty() ) {
        return;
    }
    std::set<int> dimensions;
    dimensions.swap(_dimensions);
    const bool inSetValue = _inSetValue;
    _inSetValue = false;
    // as Knob<T>::setValue() reports a change: under its recorder, and inside the setValue() recursion level
    KnobHolder::ValueChangesRecorder recorder(_recording);
    _recording = 0;
    ReportingScope reporting(this, inSetValue);
    _knob->reportValueChange(dimensions, _time, _view, _reason, _originalReason);
}

void
KnobDimensionsChange_RAII::reportQueued()
{
    if (!_queued) {
        return;
    }
    _queued = false;
    KnobHolder* holder = _knob->getHolder();
    // as Knob<T>::setValue() does for each queued change
    KnobHolder::ValueChangesRecorder recorder(_queuedRecording);
    _queuedRecording = 0;
    if ( holder && !_knob->isValueChangesBlocked() ) {
        ReportingScope reporting(this, false);
        holder->onKnobValueChanged_public(_knob, _queuedReason, _queuedTime, _queuedView, true);
    }
}

KnobDimensionsChanges::Writes::Writes(KnobDimensionsChanges* changes,
                                      const KnobIPtr& knob,
                                      double time,
                                      ViewSpec view,
                                      ValueChangedReasonEnum reason)
    : _collector( changes ? changes->add(knob, time, view, reason) : 0 )
{
}

KnobDimensionsChanges::Writes::~Writes()
{
    if (_collector) {
        _collector->endWrites();
    }
}

KnobDimensionsChanges::~KnobDimensionsChanges()
{
    end();
}

KnobDimensionsChange_RAII*
KnobDimensionsChanges::add(const KnobIPtr& knob,
                           double time,
                           ViewSpec view,
                           ValueChangedReasonEnum reason)
{
    _changes.push_back( std::make_unique<KnobDimensionsChange_RAII>(knob, time, view, reason) );

    return _changes.back().get();
}

void
KnobDimensionsChanges::end()
{
    while ( !_changes.empty() ) {
        _changes.back()->end();
        _changes.pop_back();
    }
}

void
KnobHelper::setAddNewLine(bool newLine)
{
    _imp->newLine = newLine;
}

bool
KnobHelper::isNewLineActivated() const
{
    return _imp->newLine;
}

void
KnobHelper::setAddSeparator(bool addSep)
{
    _imp->addSeparator = addSep;
}

bool
KnobHelper::isSeparatorActivated() const
{
    return _imp->addSeparator;
}

void
KnobHelper::setSpacingBetweenItems(int spacing)
{
    _imp->itemSpacing = spacing;
}

int
KnobHelper::getSpacingBetweenitems() const
{
    return _imp->itemSpacing;
}

std::string
KnobHelper::getInViewerContextLabel() const
{
    QMutexLocker k(&_imp->labelMutex);

    return _imp->inViewerContextLabel;
}

void
KnobHelper::setInViewerContextLabel(const QString& label)
{
    {
        QMutexLocker k(&_imp->labelMutex);

        _imp->inViewerContextLabel = label.toStdString();
    }
    if (_signalSlotHandler) {
        _signalSlotHandler->s_inViewerContextLabelChanged();
    }
}

void
KnobHelper::setInViewerContextCanHaveShortcut(bool haveShortcut)
{
    _imp->inViewerContextHasShortcut = haveShortcut;
}

bool
KnobHelper::getInViewerContextHasShortcut() const
{
    return _imp->inViewerContextHasShortcut;
}

void
KnobHelper::setInViewerContextItemSpacing(int spacing)
{
    _imp->inViewerContextItemSpacing = spacing;
}

int
KnobHelper::getInViewerContextItemSpacing() const
{
    return _imp->inViewerContextItemSpacing;
}

void
KnobHelper::setInViewerContextAddSeparator(bool addSeparator)
{
    _imp->inViewerContextAddSeparator = addSeparator;
}

bool
KnobHelper::getInViewerContextAddSeparator() const
{
    return _imp->inViewerContextAddSeparator;
}

void
KnobHelper::setInViewerContextNewLineActivated(bool activated)
{
    _imp->inViewerContextAddNewLine = activated;
}

bool
KnobHelper::getInViewerContextNewLineActivated() const
{
    return _imp->inViewerContextAddNewLine;
}

void
KnobHelper::setInViewerContextSecret(bool secret)
{
    {
        QMutexLocker k(&_imp->stateMutex);
        _imp->inViewerContextSecret = secret;
    }
    if (_signalSlotHandler) {
        _signalSlotHandler->s_viewerContextSecretChanged();
    }
}

bool
KnobHelper::getInViewerContextSecret() const
{
    QMutexLocker k(&_imp->stateMutex);

    return _imp->inViewerContextSecret;
}

void
KnobHelper::setEnabled(int dimension,
                       bool b)
{
    {
        QMutexLocker k(&_imp->stateMutex);
        _imp->enabled[dimension] = b;
    }
    if (_signalSlotHandler) {
        _signalSlotHandler->s_enabledChanged();
    }
}

void
KnobHelper::setDefaultEnabled(int dimension,
                              bool b)
{
    {
        QMutexLocker k(&_imp->stateMutex);
        _imp->defaultEnabled[dimension] = b;
    }
    setEnabled(dimension, b);
}

void
KnobHelper::setAllDimensionsEnabled(bool b)
{
    bool changed = false;
    {
        QMutexLocker k(&_imp->stateMutex);
        for (U32 i = 0; i < _imp->enabled.size(); ++i) {
            if (b != _imp->enabled[i]) {
                _imp->enabled[i] = b;
                changed = true;
            }
        }
    }

    if (changed && _signalSlotHandler) {
        _signalSlotHandler->s_enabledChanged();
    }
}

void
KnobHelper::setDefaultAllDimensionsEnabled(bool b)
{
    {
        QMutexLocker k(&_imp->stateMutex);
        for (U32 i = 0; i < _imp->enabled.size(); ++i) {
            _imp->defaultEnabled[i] = b;
        }
    }
    setAllDimensionsEnabled(b);
}

void
KnobHelper::setSecretByDefault(bool b)
{
    {
        QMutexLocker k(&_imp->stateMutex);
        _imp->defaultIsSecret = b;
    }
    setSecret(b);
}

void
KnobHelper::setSecret(bool b)
{
    {
        QMutexLocker k(&_imp->stateMutex);
        if (_imp->IsSecret == b) {
            return;
        }
        _imp->IsSecret = b;
    }

    ///the knob was revealed , refresh its gui to the current time
    if ( !b && _imp->holder && _imp->holder->getApp() ) {
        onTimeChanged( false, _imp->holder->getApp()->getTimeLine()->currentFrame() );
    }
    if (_signalSlotHandler) {
        _signalSlotHandler->s_secretChanged();
    }
}

int
KnobHelper::determineHierarchySize() const
{
    int ret = 0;
    KnobIPtr current = getParentKnob();

    while (current) {
        ++ret;
        current = current->getParentKnob();
    }

    return ret;
}

std::string
KnobHelper::getLabel() const
{
    QMutexLocker k(&_imp->labelMutex);

    return _imp->label;
}

void
KnobHelper::setLabel(const std::string& label)
{
    {
        QMutexLocker k(&_imp->labelMutex);
        _imp->label = label;
    }
    if (_signalSlotHandler) {
        _signalSlotHandler->s_labelChanged();
    }
}

void
KnobHelper::setIconLabel(const std::string& iconFilePath,
                         bool checked)
{
    QMutexLocker k(&_imp->labelMutex);
    int idx = !checked ? 0 : 1;

    _imp->iconFilePath[idx] = iconFilePath;
}

const std::string&
KnobHelper::getIconLabel(bool checked) const
{
    QMutexLocker k(&_imp->labelMutex);
    int idx = !checked ? 0 : 1;

    if ( !_imp->iconFilePath[idx].empty() ) {
        return _imp->iconFilePath[idx];
    }
    int otherIdx = !checked ? 1 : 0;

    return _imp->iconFilePath[otherIdx];
}

bool
KnobHelper::hasAnimation() const
{
    for (int i = 0; i < getDimension(); ++i) {
        if (getKeyFramesCount(ViewIdx(0), i) > 0) { // a linked dimension has the keys of its master (getCurve())
            return true;
        }
        // the expression of the dimension, else that of the dimension it is linked to (slaveTo()), whose value it has
        KnobIPtr master; // keeps the knob being looked at alive
        const KnobI* knob = this;
        int knobDimension = i;
        for (;;) {
            if ( !knob->getExpression(knobDimension).empty() ) {
                return true;
            }
            std::pair<int, KnobIPtr> linkedTo = knob->getMaster(knobDimension);
            if ( !linkedTo.second || (linkedTo.first < 0) ) {
                break;
            }
            master = linkedTo.second;
            knob = master.get();
            knobDimension = linkedTo.first;
        }
    }

    return false;
}

// The end of the string literal or of the comment that starts at pos: the position after the closing quote of the
// string (the closing three quotes of a triple-quoted string), or the position of the newline that ends the comment,
// or end if it does not end before end; pos if neither starts there. In a string literal, a backslash escapes the next
// character, as Python reads it, in a raw string too (r"a\"" is not closed by its second quote): "even in a raw
// literal, quotes can be escaped with a backslash, but the backslash remains in the result" (The Python Language
// Reference, String and Bytes literals).
static std::size_t
skipStringOrComment(const std::string& str,
                    std::size_t pos,
                    std::size_t end)
{
    assert( (pos < end) && ( end <= str.size() ) );
    const char c = str[pos];

    if (c == '#') {
        std::size_t i = pos + 1;
        while ( (i < end) && (str[i] != '\n') ) {
            ++i;
        }

        return i;
    }
    if ( (c != '"') && (c != '\'') ) {
        return pos;
    }
    const std::string triple(3, c);
    const std::string quote = ( (pos + 3 <= end) && (str.compare(pos, 3, triple) == 0) ) ? triple : std::string(1, c);
    for (std::size_t i = pos + quote.size(); i < end; ++i) {
        if (str[i] == '\\') {
            ++i;
        } else if ( (i + quote.size() <= end) && (str.compare(i, quote.size(), quote) == 0) ) {
            return i + quote.size();
        }
    }

    return end;
}

typedef std::vector<std::pair<std::size_t, std::size_t> > TextRanges;

// Whether the quote at quotePos starts an f-string: its prefix, the letters right before it, is f or F, alone or with
// r or R (f, rf, fr, in any case), and is not the end of a longer name
static bool
isFStringQuote(const std::string& str,
               std::size_t quotePos)
{
    std::size_t p = quotePos;
    bool f = false;

    while ( (p > 0) && (quotePos - p < 2) && (str[p - 1] != '\0') && std::strchr("rRfF", str[p - 1]) ) {
        --p;
        f = f || (str[p] == 'f') || (str[p] == 'F');
    }

    return f && ( (p == 0) || !( std::isalnum( (unsigned char)str[p - 1] ) || (str[p - 1] == '_') ) );
}

static std::size_t addTextRangesOfFString(const std::string& str, std::size_t pos, std::size_t end, TextRanges* ranges);
static std::size_t addTextRangesOfField(const std::string& str, std::size_t pos, std::size_t end, TextRanges* ranges);

// Adds the [start, end) of each string literal and comment in the code from pos to end, in order, as Python reads them
// (skipStringOrComment()). In the replacement field of an f-string (inField), it stops at the '}' that ends the field,
// or at the ':' that starts its format spec, outside the brackets of the field (a walrus is always in parentheses
// there: f"{x:=10}" is the spec "=10"). Returns where it stopped.
static std::size_t
addTextRanges(const std::string& str,
              std::size_t pos,
              std::size_t end,
              bool inField,
              TextRanges* ranges)
{
    int depth = 0; // the parentheses, brackets and braces opened in the field
    std::size_t i = pos;

    while (i < end) {
        const char c = str[i];
        if ( ( (c == '"') || (c == '\'') ) && isFStringQuote(str, i) ) {
            i = addTextRangesOfFString(str, i, end, ranges);
            continue;
        }
        const std::size_t next = skipStringOrComment(str, i, end);
        if (next != i) {
            ranges->push_back( std::make_pair(i, next) );
            i = next;
            continue;
        }
        if (inField) {
            if ( (c == '(') || (c == '[') || (c == '{') ) {
                ++depth;
            } else if ( (c == ')') || (c == ']') || (c == '}') ) {
                if (depth == 0) {
                    return i;
                }
                --depth;
            } else if ( (c == ':') && (depth == 0) ) {
                return i;
            }
        }
        ++i;
    }

    return end;
}

// The replacement field of an f-string whose code starts at pos: its code, then its format spec (after a ':'), which is
// text, except its nested fields ({...}), e.g. f"{x:#.3g}" or f"{x:>{width}}". Returns the position of the '}' that
// ends it, or end.
static std::size_t
addTextRangesOfField(const std::string& str,
                     std::size_t pos,
                     std::size_t end,
                     TextRanges* ranges)
{
    std::size_t i = addTextRanges(str, pos, end, true, ranges);

    if ( (i < end) && (str[i] == ':') ) {
        std::size_t pieceStart = i;
        while ( (i < end) && (str[i] != '}') ) {
            if (str[i] == '{') {
                ranges->push_back( std::make_pair(pieceStart, i) );
                i = addTextRangesOfField(str, i + 1, end, ranges);
                if (i < end) {
                    ++i; // the '}' is code, as the '{': the backward scan of parseTokenFrom() counts both
                }
                pieceStart = i;
            } else {
                ++i;
            }
        }
        ranges->push_back( std::make_pair(pieceStart, i) );
    }

    return i;
}

// The f-string at pos: its literal parts are text; its replacement fields ({...}, not {{ or }}) are code, which Python
// runs (e.g. f"{thisNode.a.getValue():.3f}"). Returns the position after its closing quote, or end.
static std::size_t
addTextRangesOfFString(const std::string& str,
                       std::size_t pos,
                       std::size_t end,
                       TextRanges* ranges)
{
    const char c = str[pos];
    const std::string triple(3, c);
    const std::string quote = ( (pos + 3 <= end) && (str.compare(pos, 3, triple) == 0) ) ? triple : std::string(1, c);
    bool raw = false;
    for (std::size_t p = pos; (p > 0) && (pos - p < 2) && std::isalpha( (unsigned char)str[p - 1] ); --p) {
        raw = raw || (str[p - 1] == 'r') || (str[p - 1] == 'R');
    }
    std::size_t pieceStart = pos;
    std::size_t i = pos + quote.size();

    while (i < end) {
        if (str[i] == '\\') {
            if ( !raw && (i + 2 < end) && (str[i + 1] == 'N') && (str[i + 2] == '{') ) {
                // a named escape, \N{...}, is not a field
                const std::size_t close = str.find('}', i + 2);
                i = (close == std::string::npos) ? end : close + 1;
            } else if ( (i + 1 < end) && ( (str[i + 1] == '{') || (str[i + 1] == '}') ) ) {
                ++i; // a backslash doesn't escape a brace: \{x} is a backslash and a field
            } else {
                i += 2;
            }
        } else if ( (i + quote.size() <= end) && (str.compare(i, quote.size(), quote) == 0) ) {
            ranges->push_back( std::make_pair(pieceStart, i + quote.size()) );

            return i + quote.size();
        } else if ( ( (str[i] == '{') || (str[i] == '}') ) && (i + 1 < end) && (str[i + 1] == str[i]) ) {
            i += 2; // {{ or }}: a brace of the text
        } else if (str[i] == '{') {
            ranges->push_back( std::make_pair(pieceStart, i) );
            i = addTextRangesOfField(str, i + 1, end, ranges); // at the '}' that ends the field
            if (i < end) {
                ++i; // the '}' is code, as the '{': the backward scan of parseTokenFrom() counts both
            }
            pieceStart = i;
        } else {
            ++i;
        }
    }
    ranges->push_back( std::make_pair( pieceStart, std::min(i, end) ) );

    return end;
}

// The [start, end) of each string literal and comment of str, in order, as Python reads them: the code of the
// replacement fields of an f-string is not text
static TextRanges
stringAndCommentRanges(const std::string& str)
{
    TextRanges ranges;

    addTextRanges(str, 0, str.size(), false, &ranges);

    return ranges;
}

// The position of the closingChar that matches the openingChar at openingParenthesisPos, outside string literals
// and comments, or npos
static std::size_t
getMatchingParenthesisPosition(std::size_t openingParenthesisPos,
                               char openingChar,
                               char closingChar,
                               const std::string& str)
{
    assert(openingParenthesisPos < str.size() && str.at(openingParenthesisPos) == openingChar);

    const std::size_t size = str.size();
    int depth = 0;
    std::size_t i = openingParenthesisPos + 1;

    while (i < size) {
        const std::size_t next = skipStringOrComment(str, i, size);
        if (next != i) {
            i = next;
            continue;
        }
        const char c = str[i];
        if (c == closingChar) {
            if (depth == 0) {
                return i;
            }
            --depth;
        } else if (c == openingChar) {
            ++depth;
        }
        ++i;
    }

    return std::string::npos;
}

// Extract the list of arguments between two parentheses: the text between startParenthesis and endParenthesis is
// split at the commas that are not inside parentheses, brackets, braces, a string literal or a comment, and each
// argument loses its comments and the whitespace around it. An empty argument is skipped.
static void
extractParameters(std::size_t startParenthesis,
                  std::size_t endParenthesis,
                  const std::string& str,
                  std::vector<std::string>* params)
{
    const std::size_t end = std::min( endParenthesis, str.size() );
    std::string curParam;
    int depth = 0;
    const auto pushParam = [&curParam, params]() {
        std::string param = StrUtils::trim_copy(curParam);

        if ( !param.empty() ) {
            params->push_back(param);
        }
        curParam.clear();
    };
    std::size_t i = startParenthesis + 1;

    while (i < end) {
        const char c = str[i];
        const std::size_t next = skipStringOrComment(str, i, end);
        if (next != i) {
            // a string literal is copied whole (its commas and parentheses do not count); a comment is left out
            if (c != '#') {
                curParam.append(str, i, next - i);
            }
            i = next;
            continue;
        }
        if ( (c == '(') || (c == '[') || (c == '{') ) {
            ++depth;
        } else if ( (c == ')') || (c == ']') || (c == '}') ) {
            --depth;
        } else if ( (c == ',') && (depth == 0) ) {
            pushParam();
            ++i;
            continue;
        }
        curParam.push_back(c);
        ++i;
    }
    pushParam();
}

static bool
parseTokenFrom(int fromDim,
               int dimensionParamPos,
               bool returnsTuple,
               const std::string& str,
               const std::string& token,
               std::size_t inputPos,
               std::size_t *tokenStart,
               std::string* output)
{
    std::size_t pos;
    // the string literals and comments, which Python doesn't run: a token inside one is not a call (e.g. an older
    // call kept in a comment, "# was thisNode.a.getValue()"), and the backward scan below skips them whole
    const TextRanges skipped = stringAndCommentRanges(str);

//    std::size_t tokenSize;
    bool foundMatchingToken = false;

    while (!foundMatchingToken) {
        pos = str.find(token, inputPos);
        if (pos == std::string::npos) {
            return false;
        }
        bool inStringOrComment = false;
        for (std::size_t r = 0; r < skipped.size() && skipped[r].first <= pos; ++r) {
            if (pos < skipped[r].second) {
                inStringOrComment = true;
                inputPos = skipped[r].second;
                break;
            }
        }
        if (inStringOrComment) {
            continue;
        }
        // a method of a parameter: the token comes right after a '.'; the end of a longer name (target(), budget,
        // thisNode.mygetValue()) is not a call of it
        if ( (pos == 0) || (str[pos - 1] != '.') ) {
            inputPos = pos + token.size();
            continue;
        }

        *tokenStart = pos;
        pos += token.size();

        ///Find nearest opening parenthesis
        for (; pos < str.size(); ++pos) {
            if (str.at(pos) == '(') {
                foundMatchingToken = true;
                break;
            } else if (str.at(pos) != ' ') {
                //We didn't find a good token
                break;
            }
        }

        if ( pos >= str.size() ) {
            // the method is read, not called, at the end of the expression (f = d.get): no more calls
            return false;
        }

        if (!foundMatchingToken) {
            inputPos = pos;
        }
    }

    std::size_t endingParenthesis = getMatchingParenthesisPosition(pos, '(', ')',  str);
    if (endingParenthesis == std::string::npos) {
        throw std::invalid_argument("Invalid expr");
    }

    std::vector<std::string> params;
    ///If the function returns a tuple like get()[dimension], do not extract parameters
    if (!returnsTuple) {
        extractParameters(pos, endingParenthesis, str, &params);
    } else {
        //try to find the tuple
        std::size_t it = endingParenthesis + 1;
        while (it < str.size() && str.at(it) == ' ') {
            ++it;
        }
        if ( ( it < str.size() ) && (str.at(it) == '[') ) {
            ///we found a tuple
            std::size_t endingBracket = getMatchingParenthesisPosition(it, '[', ']',  str);
            if (endingBracket == std::string::npos) {
                throw std::invalid_argument("Invalid expr");
            }
            params.push_back( str.substr(it + 1, endingBracket - it - 1) );
        }
    }

    // A call that leaves out its last argument, the dimension, as in getValueAtTime(frame - 1), reads the dimension 0:
    // the default of getValueAtTime(), getDerivativeAtTime() and getIntegrateFromTimeToTime() in Python, and the only
    // dimension of a parameter whose getValueAtTime() has no dimension argument (BooleanParam, StringParam)
    if ( !returnsTuple && (dimensionParamPos > 0) && ( (int)params.size() == dimensionParamPos ) ) {
        params.push_back("0");
    }

    //The get() function does not always returns a tuple
    if ( params.empty() ) {
        params.push_back("-1");
    }
    if (dimensionParamPos == -1) {
        ++dimensionParamPos;
    }


    if ( (dimensionParamPos < 0) || ( (int)params.size() <= dimensionParamPos ) ) {
        throw std::invalid_argument("Invalid expr");
    }

    // the dimension may be given by its keyword, as in getValueAtTime(frame, dimension=1)
    std::string dimension = params[dimensionParamPos];
    {
        const std::string keyword = "dimension";
        if (dimension.compare(0, keyword.size(), keyword) == 0) {
            std::size_t k = keyword.size();
            while ( (k < dimension.size()) && std::isspace( (unsigned char)dimension[k] ) ) {
                ++k;
            }
            if ( (k < dimension.size()) && (dimension[k] == '=') && ( (k + 1 >= dimension.size()) || (dimension[k + 1] != '=') ) ) {
                dimension = dimension.substr(k + 1);
            }
        }
    }
    // The script runs the expression once, at frame 0, then evaluates the dimension at the top level: that is right
    // for an integer literal and for the variable dimension (the expression's own dimension, as in the getValue(dimension)
    // of a link), not for any other variable or expression: the variable of a for statement had its last value there,
    // d = int(frame) % 2 its value at frame 0, so that the dimensions read in the other iterations or at other frames
    // were not registered, and their changes didn't update the expression (#2848). Anything else than a literal or
    // dimension registers all the dimensions (-1).
    {
        dimension = StrUtils::trim_copy(dimension);
        std::size_t digits = ( !dimension.empty() && ( (dimension[0] == '-') || (dimension[0] == '+') ) ) ? 1 : 0;
        bool isLiteral = digits < dimension.size();
        for (; isLiteral && digits < dimension.size(); ++digits) {
            isLiteral = std::isdigit( (unsigned char)dimension[digits] ) != 0;
        }
        if ( !isLiteral && (dimension != "dimension") ) {
            dimension = "-1";
        }
    }

    /*
       When replacing the getValue() (or similar function) call by addAsDepdendencyOf
       the parameter prefixing the addAsDepdendencyOf will register itself its dimension as a dependency of the expression
       at the "fromDim" dimension of thisParam.
       The script runs at the top level, after the expression: a dimension that is neither a literal nor dimension
       registers all the dimensions (-1, above), and so does a dimension that the script can't evaluate there (the
       second try below), instead of making the script fail, which would refuse the expression. What is not a
       parameter there registers nothing: an object whose get() is another method (d.get("k", 0) on a dict), or a name
       that doesn't exist there, such as the argument of a function of the expression.
     */
    std::stringstream ss;
    ss << ".addAsDependencyOf(" << fromDim << ",thisParam," << dimension << ")\n"
       << "except Exception:\n"
       << "    try:\n"
       << "        ";
    const std::string toInsertTry = ss.str();
    std::stringstream ssAll;
    ssAll << ".addAsDependencyOf(" << fromDim << ",thisParam,-1)\n"
          << "    except Exception:\n"
          << "        pass\n";
    const std::string toInsertAll = ssAll.str();

    // tokenSize = endingParenthesis - tokenStart + 1;
    if (*tokenStart < 2) {
        throw std::invalid_argument("Invalid expr"); // nothing before the '.'
    }

    // Find the start of the symbol: back to an operator, a space, a comma or an opening parenthesis, bracket or brace
    // that are not inside the parentheses, brackets or braces of the symbol itself, e.g.
    // getattr(thisGroup, "Blur" + str(n)).size, which stopped at the space and the "+" inside them, so that the script
    // that registers the dependencies was invalid. A string literal or a comment is skipped whole: the characters
    // inside it are not counted. They are found by the forward scan above (skipped): a comment can't be found from its
    // end, and "# don't" is not a string.
    const int symbolEnd = (int) * tokenStart - 1; // the '.' before the token, outside the skipped ranges
    std::size_t nBefore = 0; // the skipped ranges before the symbol
    while ( ( nBefore < skipped.size() ) && ( (int)skipped[nBefore].first < symbolEnd ) ) {
        ++nBefore;
    }
    int i = symbolEnd - 1;
    int depth = 0; // the parentheses, brackets and braces closed, from the end of the symbol
    while (i >= 0) {
        if ( (nBefore > 0) && ( i < (int)skipped[nBefore - 1].second ) ) {
            // inside a string literal or a comment: back to the character before it
            --nBefore;
            i = (int)skipped[nBefore].first - 1;
            continue;
        }
        const char c = str[i];
        if ( (c == ')') || (c == ']') || (c == '}') ) {
            ++depth;
        } else if ( (c == '(') || (c == '[') || (c == '{') ) {
            if (depth == 0) {
                break;
            }
            --depth;
        } else if ( (depth == 0) && ( std::isspace( (unsigned char)c ) || std::strchr("=+-*/%,<>!&|^~:;", c) ) ) {
            break;
        }
        --i;
    }
    ++i;
    std::string varName = str.substr(i, *tokenStart - 1 - i);
    output->append("try:\n    " + varName + toInsertTry + varName + toInsertAll);

    //assert(*tokenSize > 0);
    return true;
} // parseTokenFrom

static bool
extractAllOcurrences(const std::string& str,
                     const std::string& token,
                     bool returnsTuple,
                     int dimensionParamPos,
                     int fromDim,
                     std::string *outputScript)
{
    std::size_t tokenStart;
    bool couldFindToken;

    try {
        couldFindToken = parseTokenFrom(fromDim, dimensionParamPos, returnsTuple, str, token, 0, &tokenStart, outputScript);
    } catch (...) {
        return false;
    }

    while (couldFindToken) {
        try {
            couldFindToken = parseTokenFrom(fromDim, dimensionParamPos, returnsTuple, str, token, tokenStart + 1, &tokenStart, outputScript);
        } catch (...) {
            return false;
        }
    }

    return true;
}

namespace {
// the nodes declared in the scopes of the expressions (see KnobHelper::getExpressionScopeNodesCount())
std::atomic<unsigned long long> gExpressionScopeNodes(0);
}

// static
unsigned long long
KnobHelper::getExpressionScopeNodesCount()
{
    return gExpressionScopeNodes.load(std::memory_order_relaxed);
}

std::string
KnobHelperPrivate::declarePythonVariables(bool addTab,
                                          int dim,
                                          const std::string& expression)
{
    // an application-global holder (the preferences, Settings) has no application instance, nor Python variable; a
    // parameter of a Roto item has the item's Roto node (KnobHelper::getExpressionHolder())
    KnobHolder* exprHolder = publicInterface->getExpressionHolder();
    if ( !exprHolder || !exprHolder->getApp() ) {
        throw std::runtime_error("This parameter cannot have an expression");
    }

    std::string appID = exprHolder->getApp()->getAppIDString();
    std::string tabStr = addTab ? "    " : "";
    EffectInstance* effect = dynamic_cast<EffectInstance*>(exprHolder);
    NodeCollectionPtr collection;
    NodeGroup* isParentGrp = nullptr;
    if (effect) {
        NodePtr node = effect->getNode();
        assert(node);

        collection = node->getGroup();
        if (!collection) {
            throw std::runtime_error("This parameter cannot have an expression");
        }
        isParentGrp = dynamic_cast<NodeGroup*>( collection.get() );
    }
    std::stringstream ss;
    if (appID != "app") {
        ss << tabStr << "app = " << appID << "\n";
    }


    //Define all nodes reachable through expressions in the scope


    // Define the nodes of the same group that the expression names by their bare script-name: each word of the
    // expression (an identifier, or a word in a string, as for eval("Blur1")) that is the name of a node, and its own
    // node. Declaring every node of the group made each evaluation of an expression, and its compilation, linear in
    // the number of nodes, so that loading a project with an expression on each node was quadratic (#2215). An
    // expression that may name a node only at run time (eval(), exec(), compile(), locals(), vars(), dir(),
    // globals()) still gets every node of the group, as before.
    std::string collectionScriptName;
    if (isParentGrp) {
        collectionScriptName = isParentGrp->getNode()->getFullyQualifiedName();
    } else {
        collectionScriptName = appID;
    }
    if (collection) {
        // the characters of a word: ASCII letters and digits, '_', and the bytes of the non-ASCII characters (UTF-8),
        // whatever the locale (a Python identifier may have non-ASCII letters)
        const auto isWordChar = [](unsigned char c) {
            return ( (c >= 'a') && (c <= 'z') ) || ( (c >= 'A') && (c <= 'Z') ) || ( (c >= '0') && (c <= '9') ) || (c == '_') || (c >= 0x80);
        };
        static const std::set<std::string> kRunTimeNames = {"eval", "exec", "compile", "locals", "vars", "dir", "globals"};
        NodesList siblings;
        std::set<std::string> words;
        bool allNodes = false;
        if (effect) {
            // its own node too: thisNode is defined from it below
            siblings.push_back( effect->getNode() );
            words.insert( effect->getNode()->getScriptName_mt_safe() );
        }
        for (std::size_t i = 0; i < expression.size() && !allNodes;) {
            const unsigned char c = expression[i];
            if ( !isWordChar(c) ) {
                ++i;
                continue;
            }
            std::size_t j = i + 1;
            while ( ( j < expression.size() ) && isWordChar( (unsigned char)expression[j] ) ) {
                ++j;
            }
            const std::string word = expression.substr(i, j - i);
            i = j;
            if ( (c >= '0') && (c <= '9') ) {
                continue; // a number
            }
            if ( kRunTimeNames.count(word) ) {
                allNodes = true;
            } else if ( words.insert(word).second ) {
                NodePtr sibling = collection->getNodeByName(word);
                if (sibling) {
                    siblings.push_back(sibling);
                }
            }
        }
        if (allNodes) {
            siblings = collection->getNodes();
        }
        for (NodesList::iterator it = siblings.begin(); it != siblings.end(); ++it) {
            if ( (*it)->isActivated() && !(*it)->getParentMultiInstance() ) {
                std::string scriptName = (*it)->getScriptName_mt_safe();
                if ( NATRON_PYTHON_NAMESPACE::isKeyword(scriptName) ) {
                    throw std::runtime_error(scriptName + " is a Python keyword");
                }
                std::string fullName = appID + "." + (*it)->getFullyQualifiedName();
                gExpressionScopeNodes.fetch_add(1, std::memory_order_relaxed);
                ss << tabStr << "if hasattr(";
                if (isParentGrp) {
                    ss << appID << ".";
                }
                ss << collectionScriptName << ",\"" <<  scriptName << "\"):\n";

                ss << tabStr << "    " << scriptName << " = " << fullName << "\n";
            }
        }
    }

    // the instance that evaluates the expression, which reaches any node of its project as thisApp.Group1.Blur1,
    // whatever the name of the instance (app1, app2...)
    ss << tabStr << "thisApp = " << appID << "\n";
    if (isParentGrp) {
        ss << tabStr << "thisGroup = " << appID << "." << collectionScriptName << "\n";
    } else {
        ss << tabStr << "thisGroup = " << appID << "\n";
    }
    bool hasThisParam = false;
    std::string itemName;
    const bool item = publicInterface->getExpressionItemScriptName(&itemName);
    if (effect) {
        NodePtr node = effect->getNode();
        assert(node);
        ss << tabStr << "thisNode = " << node->getScriptName_mt_safe() <<  "\n";
        if (item) {
            // A parameter of a Roto shape or paint stroke: thisNode is its Roto node, thisItem the item (Python's
            // BezierCurve or StrokeItem), by its script-name, which is unique in the node. The function gets them as
            // arguments, found once, when it is compiled: a render evaluates it with the Roto locks released, and a
            // lookup would take them again.
            if (!addTab) {
                ss << tabStr << "thisItem = thisNode.getRotoContext().getItemByName(\"" << itemName << "\")\n";
                ss << tabStr << "thisParam = thisItem.getParam(\"" << name << "\")\n";
            }
        } else {
            if (node->getPythonAttribute(name, name) == Node::ePythonAttributeParam) {
                // the attribute of the node, the object that thisNode.<name> gives, as in Natron 2.5 (Param has no __eq__,
                // and getParam() makes a new object at each call), read with getattr() for a name that is a Python keyword
                // (Node::declarePythonFields())
                ss << tabStr << "thisParam = " << NATRON_PYTHON_NAMESPACE::pythonGetAttr("thisNode", name) << "\n";
            } else {
                // by its script name: a parameter that a project or a script named after another Python attribute of its
                // node (a method of Effect such as getParam, a node of its group) has no attribute of its own, and
                // thisNode.<name> was that attribute, so that its expressions always failed, in Natron 2.5 too (#2615)
                ss << tabStr << "thisParam = thisNode.getParam(\"" << name << "\")\n";
                ss << tabStr << "if thisParam is None:\n";
                ss << tabStr << "    thisParam = " << NATRON_PYTHON_NAMESPACE::pythonGetAttr("thisNode", name) << "\n";
            }
        }
        hasThisParam = true;
    } else if ( dynamic_cast<Project * >(exprHolder) ) {
        // a parameter of the project settings: the same variables as the parameters of the nodes, but thisNode,
        // e.g. for curve(frame, 0) in what Ctrl+Shift+drag writes (KnobI::getLinkExpression())
        ss << tabStr << "thisParam = " << appID << ".getProjectParam(\"" << name << "\")\n";
        hasThisParam = true;
    }
    if (hasThisParam) {
        ///Now define the variables in the scope
        ss << tabStr << "random = thisParam.random\n";
        ss << tabStr << "randomInt = thisParam.randomInt\n";
        ss << tabStr << "curve = thisParam.curve\n";
    }

    if (dimension != -1) {
        ss << tabStr << "dimension = " << dim << "\n";
    }

    //If this node is a group, also define all nodes inside the group, though they will be referencable via
    //thisNode.childname but also with <NodeName.childname>
    /*NodeGroup* isHolderGrp = dynamic_cast<NodeGroup*>(effect);
    if (isHolderGrp) {
        NodesList children = isHolderGrp->getNodes();
        for (NodesList::iterator it = children.begin(); it != children.end(); ++it) {
            if ( (*it)->isActivated() && !(*it)->getParentMultiInstance() && (*it)->isPartOfProject() ) {
                std::string scriptName = (*it)->getScriptName_mt_safe();
                std::string fullName = (*it)->getFullyQualifiedName();

                std::string nodeFullName = appID + "." + fullName;
                bool isAttrDefined;
                PyObject* obj = NATRON_PYTHON_NAMESPACE::getAttrRecursive(nodeFullName, appPTR->getMainModule(), &isAttrDefined);
                Q_UNUSED(obj);
                if (isAttrDefined) {
                    ss << tabStr << "if hasattr(" << node->getScriptName_mt_safe() << ",\"" << scriptName << "\"):\n";
                    ss << tabStr << "    " << holderScriptName << "." << scriptName << " = " << nodeFullName << "\n";
                }
            }
        }
    }*/


    return ss.str();
} // KnobHelperPrivate::declarePythonVariables

void
KnobHelperPrivate::parseListenersFromExpression(int dimension,
                                                bool logFailure)
{
    //Extract pointers to knobs referred to by the expression
    //Our heuristic is quite simple: we replace in the python code all calls to:
    // - getValue
    // - getValueAtTime
    // - getDerivativeAtTime
    // - getIntegrateFromTimeToTime
    // - get
    // And replace them by addAsDependencyOf(thisParam) which will register the parameters as a dependency of this parameter

    std::string expressionCopy;

    {
        std::lock_guard<std::mutex> k(expressionMutex);
        expressionCopy = expressions[dimension].originalExpression;
    }
    std::string script;

    if  ( !extractAllOcurrences(expressionCopy, "getValue", false, 0, dimension, &script) ) {
        return;
    }

    if ( !extractAllOcurrences(expressionCopy, "getValueAtTime", false, 1,  dimension, &script) ) {
        return;
    }

    if ( !extractAllOcurrences(expressionCopy, "getDerivativeAtTime", false, 1,  dimension, &script) ) {
        return;
    }

    if ( !extractAllOcurrences(expressionCopy, "getIntegrateFromTimeToTime", false, 2, dimension, &script) ) {
        return;
    }

    if ( !extractAllOcurrences(expressionCopy, "get", true, -1, dimension, &script) ) {
        return;
    }

    std::string declarations = declarePythonVariables(false, dimension, expressionCopy);
    std::stringstream ss;
    ss << "frame=0\n";
    ss << "view=0\n";
    ss << declarations << '\n';
    ss << expressionCopy << '\n';
    ss << script;
    script = ss.str();
    ///This will register the listeners
    // Run the expression in a copy of the global variables of __main__, not in __main__ itself: the
    // variables it assigns (frame, thisNode, random, the variables of the expression...) would
    // overwrite those of the user scripts (#1252). A copy, not new local variables, so that the
    // functions and comprehensions of the expression see its variables, as in __main__.
    PyObject* globals = PyDict_Copy( PyModule_GetDict( NATRON_PYTHON_NAMESPACE::getMainModule() ) );
    if (!globals) {
        PyErr_Clear();
        throw std::runtime_error("KnobHelperPrivate::parseListenersFromExpression(): cannot copy the global variables of __main__");
    }
    std::string error;
    // The script can fail where the expression itself, which validateExpression() ran in a function at the current
    // frame, doesn't: at frame 0 (1 / frame) or at the top level. The expression is valid: it registers what the script
    // registered before it failed (nothing, when the expression failed), and is not refused. A project load
    // (KnobSerialization::restoreExpressions()) would skip the expressions of the knob's other dimensions.
    if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, NULL, globals) && logFailure ) {
        qDebug() << "the parameters that an expression reads are not all registered:" << error.c_str();
    }
    Py_DECREF(globals);
} // KnobHelperPrivate::parseListenersFromExpression

std::string
KnobHelper::validateExpression(const std::string& expression,
                               int dimension,
                               bool hasRetVariable,
                               std::string* resultAsString)
{
    // an expression set on a parameter that only shows the one of the selected shape goes to the selected shapes,
    // where it is evaluated with each (thisItem): validated with the first, as Python and the GUI set it
    if (_imp->expressionsShownOnly) {
        const KnobIPtr itemKnob = getExpressionShownFrom(true);
        if (!itemKnob) {
            // kept for the next shape that a script written for Natron 2.5 makes (RotoContext::natron25ScriptRule)
            const EffectInstance* effect = dynamic_cast<const EffectInstance*>( getHolder() );
            const NodePtr node = effect ? effect->getNode() : NodePtr();
            const RotoContextPtr roto = node ? node->getRotoContext() : RotoContextPtr();
            if ( roto && ( QThread::currentThread() == qApp->thread() ) && roto->keepsNatron25ScriptExpressions() ) {
                return validateExpressionInternal(expression, dimension, hasRetVariable, resultAsString, false /*install*/);
            }
            throw std::runtime_error("This parameter gives its expression to the selected shapes and strokes, and none is selected");
        }

        return itemKnob->validateExpression(expression, dimension, hasRetVariable, resultAsString);
    }

    return validateExpressionInternal(expression, dimension, hasRetVariable, resultAsString, false /*install*/);
}

static bool catchErrors(PyObject* mainModule, std::string* error);

namespace {
// Calls the function of an expression, expressionN(frame, view), and returns its value (a new reference), or null with
// the Python error set. frame is an int at a whole frame, as Natron 2.5 gave it (it ran the text of the call, with the
// time printed), so that "F" + str(frame), list[frame] and range(frame) work as before, and the exact time otherwise:
// the text had 6 significant digits, 1001.125 reached the expression as 1001.12, and 1234567 as 1.23457e+06. A time
// within 4 ulp of a whole frame is that frame, an int, as in Natron 2.5: the rounding error of a retime or of a sum
// of frame steps ((0.1 + 0.2) * 10 is 3.0000000000000004) is a few ulp, and a sub-frame that a user or a motion blur
// asks for is many orders of magnitude larger. The GIL must be held.
PyObject*
callExpressionFunction(PyObject* function,
                       double time,
                       ViewIdx view)
{
    const double nearestFrame = std::nearbyint(time);
    const double ulp = std::nextafter(std::fabs(time), HUGE_VAL) - std::fabs(time); // the same for -time
    const bool wholeFrame = ( std::fabs(time - nearestFrame) <= 4 * ulp ) && (std::fabs(nearestFrame) < 1e15);
    const PythonObjectRef frame( wholeFrame ? PyLong_FromLongLong( (long long)nearestFrame ) : PyFloat_FromDouble(time) );
    const PythonObjectRef viewArg( PyLong_FromLong( (int)view ) );

    if ( !frame.get() || !viewArg.get() ) {
        return nullptr;
    }

    return PyObject_CallFunctionObjArgs(function, frame.get(), viewArg.get(), nullptr);
}
} // anonymous namespace

std::string
KnobHelper::validateExpressionInternal(const std::string& expression,
                                       int dimension,
                                       bool hasRetVariable,
                                       std::string* resultAsString,
                                       bool install,
                                       std::string* evaluationError)
{
    assert(install || !evaluationError);

#ifdef NATRON_RUN_WITHOUT_PYTHON
    throw std::invalid_argument("NATRON_RUN_WITHOUT_PYTHON is defined");
#endif
    PythonGILLocker pgl;

    if ( expression.empty() ) {
        throw std::invalid_argument("empty expression");;
    }

    std::string error;

    std::string exprCpy = expression;

    //if !hasRetVariable the expression is expected to be single-line
    if (!hasRetVariable) {
        std::size_t foundNewLine = expression.find("\n");
        if (foundNewLine != std::string::npos) {
            throw std::invalid_argument("unexpected new line character \'\\n\'");
        }
        //preprend the line with "ret = ..."
        std::string toInsert("    ret = ");
        exprCpy.insert(0, toInsert);
    } else {
        exprCpy.insert(0, "    ");
        std::size_t foundNewLine = exprCpy.find("\n");
        while (foundNewLine != std::string::npos) {
            exprCpy.insert(foundNewLine + 1, "    ");
            foundNewLine = exprCpy.find("\n", foundNewLine + 1);
        }
    }

    KnobHolder* holder = getExpressionHolder();
    // an application-global holder (the preferences, Settings) has no application instance, nor Python variable
    if ( !holder || !holder->getApp() ) {
        throw std::runtime_error("This parameter cannot have an expression");
    }

    std::string appID = holder->getApp()->getAppIDString();
    EffectInstance* effect = dynamic_cast<EffectInstance*>(holder);
    // a parameter of a Roto item (its holder is the item's Roto node)
    std::string itemName;
    const bool item = getExpressionItemScriptName(&itemName);
    assert(!item || effect);

    std::string exprFuncName;
    {
        std::stringstream tmpSs;
        tmpSs << "expression" << dimension;
        exprFuncName = tmpSs.str();
    }

    exprCpy.append("\n    return ret\n");

    ///Now define the thisNode variable

    std::stringstream ss;
    if (item) {
        // the item and its parameter, found now (see KnobHelperPrivate::declarePythonVariables()), without a
        // parameter if the item is not in its node (a copy not inserted yet: it is compiled again when it is,
        // RotoContext::addItem())
        const std::string nodeFullName = appID + "." + effect->getNode()->getFullyQualifiedName();
        ss << "natronThisItem = " << nodeFullName << ".getRotoContext().getItemByName(\"" << itemName << "\")\n";
        ss << "natronThisParam = natronThisItem.getParam(\"" << getName() << "\") if natronThisItem else None\n";
        ss << "def "  << exprFuncName << "(frame, view, thisItem=natronThisItem, thisParam=natronThisParam):\n";
    } else {
        ss << "def "  << exprFuncName << "(frame, view):\n";
    }
    ss << _imp->declarePythonVariables(true, dimension, expression);


    std::string script = ss.str();
    script.append(exprCpy);

    ///Try to compile the expression and evaluate it, if it doesn't have a good syntax, throw an exception
    ///with the error.
    {
        EXPR_RECURSION_LEVEL();

        // The scripts get the global variables of __main__, but store their variables (the function
        // and "ret") in their own dictionary, not in __main__, where they would overwrite those of
        // the user scripts (#1252). The function itself keeps the globals of __main__. It is
        // evaluated from that dictionary: until it is installed, the dimension's expression keeps its
        // own function (#2840).
        PyObject* locals = PyDict_New();
        if (!locals) {
            PyErr_Clear();
            throw std::runtime_error("cannot create a Python dictionary");
        }
        if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, 0, NULL, locals) ) {
            Py_DECREF(locals);
            throw std::runtime_error(error);
        }

        // the function, called at the current frame as executeExpression() calls it
        PyObject* function = PyDict_GetItemString( locals, exprFuncName.c_str() ); // borrowed reference
        if ( !function || !PyCallable_Check(function) ) {
            Py_DECREF(locals);
            throw std::runtime_error("the function of the expression is not defined");
        }
        // the trial evaluation, at the current frame
        PyErr_Clear();
        PyObject *ret = callExpressionFunction( function, getCurrentTime(), getCurrentView() ); // new reference
        if (!ret) {
            // The trial keeps its error, which it doesn't print, as before it called the function: the expression's
            // state (shown in its parameter, and printed by an evaluation that fails, executeExpression()), the
            // message of the exception that a caller gets (the Edit Expression dialog, which checks the text at each
            // keystroke, shows it; Python's setExpression() prints it), or nothing (a re-check, a load, a rename).
            // A SystemExit is an error too (sys.exit() typed in the dialog or a field must not quit Natron), except
            // the one of a natron.quit() that the expression calls at the -t prompt, which ends the session.
            const bool quitAtPrompt = PyErr_Occurred() && PyErr_ExceptionMatches(PyExc_SystemExit) &&
                                      appPTR->isQuitRequested() && appPTR->isPythonInterpreterRunning();
            if ( !PyErr_Occurred() ) {
                error = "the expression returned no value";
            } else if (quitAtPrompt) {
                catchErrors(NATRON_PYTHON_NAMESPACE::getMainModule(), &error); // exits
            } else {
                error = NATRON_PYTHON_NAMESPACE::takePythonException();
                if ( error.empty() ) {
                    error = "Python error";
                }
            }
            // (never empty: an empty message means valid)
            assert( !error.empty() );
            if (!evaluationError) {
                Py_DECREF(locals);
                throw std::runtime_error(error);
            }
        }
        if (install) {
            // the function that the dimension's expression calls (executeExpression()), with the GIL held
            Py_INCREF(function);
            PythonObjectRef previous; // released after the mutex, with the GIL
            {
                std::lock_guard<std::mutex> k(_imp->expressionMutex);
                previous = std::move(_imp->expressions[dimension].function);
                _imp->expressions[dimension].function = PythonObjectRef(function);
            }
            // where Natron 2.5 kept it, for the scripts that call it: an attribute of the parameter's Python
            // attribute, app1.Group1.param.expression0, only if that attribute is this parameter: a parameter named
            // after a method of Effect, a node of its group or another parameter has none, and the object of that
            // name must not get it. A project parameter's attribute (app1.<param>) is set as before.
            // A parameter of a Roto item has none (Natron 2.5 had no expressions there): the attribute of its name is
            // the node's parameter.
            std::string paramPath = appID;
            bool hasOwnAttribute = !item;
            if (hasOwnAttribute && effect) {
                const NodePtr node = effect->getNode();
                paramPath += "." + node->getFullyQualifiedName();
                hasOwnAttribute = ( node->getPythonAttribute( getName(), getName() ) == Node::ePythonAttributeParam );
            }
            paramPath += "." + getName();
            if (hasOwnAttribute) {
                bool isDefined = false;
                const PythonObjectRef paramObj = NATRON_PYTHON_NAMESPACE::getAttrRecursive(paramPath, NATRON_PYTHON_NAMESPACE::getMainModule(), &isDefined);
                if ( isDefined && paramObj.get() && (PyObject_SetAttrString( paramObj.get(), exprFuncName.c_str(), function ) != 0) ) {
                    PyErr_Clear();
                }
            }
        }
        Py_DECREF(locals);
        if (!ret) {
            // defined and installed, but it failed at this frame: it may evaluate at another one
            *evaluationError = error;

            return script;
        }


        KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>(this);
        KnobIntBase* isInt = dynamic_cast<KnobIntBase*>(this);
        KnobBoolBase* isBool = dynamic_cast<KnobBoolBase*>(this);
        KnobStringBase* isString = dynamic_cast<KnobStringBase*>(this);
        if (isDouble) {
            double r = isDouble->pyObjectToType<double>(ret);
            *resultAsString = QString::number(r).toStdString();
        } else if (isInt) {
            int r = isInt->pyObjectToType<int>(ret);
            *resultAsString = QString::number(r).toStdString();
        } else if (isBool) {
            bool r = isBool->pyObjectToType<bool>(ret);
            *resultAsString = r ? "True" : "False";
        } else {
            assert(isString);
            if (PyUnicode_Check(ret) || PyBytes_Check(ret)) {
                *resultAsString = isString->pyObjectToType<std::string>(ret);
            } else {
                int index = 0;
                if ( PyFloat_Check(ret) ) {
                    index = std::floor( (double)PyFloat_AsDouble(ret) + 0.5 );
                } else if ( PyLong_Check(ret) ) {
                    index = (int)PyLong_AsLong(ret);
                } else if (PyObject_IsTrue(ret) == 1) {
                    index = 1;
                }

                // a number is the index of a keyframe (the last one if the index is too large)
                int nKeys = isString->getKeyFramesCount(ViewIdx(0), dimension);
                if ( (index >= 0) && (nKeys > 0) ) {
                    bool ok;
                    *resultAsString = isString->getKeyFrameValueByIndex(ViewIdx(0), dimension, std::min(index, nKeys - 1), &ok);
                }
            }
        }
        Py_DECREF(ret);
    }


    // the function definition that the expression became
    return script;
} // KnobHelper::validateExpressionInternal

bool
KnobHelper::checkInvalidExpressions()
{
    int ndims = getDimension();
    std::vector<std::pair<std::string, bool> > exprToReapply(ndims);
    {
        std::lock_guard<std::mutex> k(_imp->expressionMutex);
        for (int i = 0; i < ndims; ++i) {
            if ( !_imp->expressions[i].exprInvalid.empty() ) {
                exprToReapply[i] = std::make_pair(_imp->expressions[i].originalExpression, _imp->expressions[i].hasRet);
            }
        }
    }
    bool isInvalid = false;

    for (int i = 0; i < ndims; ++i) {
        if ( !exprToReapply[i].first.empty() ) {
            setExpressionInternal(i, exprToReapply[i].first, exprToReapply[i].second, true /*clearResults*/, false /*failIfInvalid*/);
        }
        std::string err;
        if ( !isExpressionValid(i, &err) ) {
            isInvalid = true;
        }
    }

    return !isInvalid;
}

bool
KnobHelper::isExpressionValid(int dimension,
                              std::string* error) const
{
    int ndims = getDimension();

    if ( (dimension < 0) || (dimension >= ndims) ) {
        return false;
    }
    {
        std::lock_guard<std::mutex> k(_imp->expressionMutex);
        if (error) {
            *error = _imp->expressions[dimension].exprInvalid;
        }

        return _imp->expressions[dimension].exprInvalid.empty();
    }
}

void
KnobHelper::setExpressionInvalid(int dimension,
                                 bool valid,
                                 const std::string& error)
{
    int ndims = getDimension();

    if ( (dimension < 0) || (dimension >= ndims) ) {
        return;
    }
    bool wasValid;
    {
        std::lock_guard<std::mutex> k(_imp->expressionMutex);
        wasValid = _imp->expressions[dimension].exprInvalid.empty();
        _imp->expressions[dimension].exprInvalid = error;
    }
    // a result computed while it was valid is not given any more (e.g. the deletion of a node that it reads)
    if (!valid) {
        clearExpressionsResults(dimension);
    }
    KnobHolder* const exprHolder = getExpressionHolder();
    if ( exprHolder && exprHolder->getApp() ) {
        if (wasValid && !valid) {
            exprHolder->getApp()->addInvalidExpressionKnob( std::const_pointer_cast<KnobI>( shared_from_this() ) );
            if (_signalSlotHandler) {
                _signalSlotHandler->s_expressionChanged(dimension);
            }
        } else if (!wasValid && valid) {
            bool haveOtherExprInvalid = false;
            {
                std::lock_guard<std::mutex> k(_imp->expressionMutex);
                for (int i = 0; i < ndims; ++i) {
                    if (i != dimension) {
                        if ( !_imp->expressions[i].exprInvalid.empty() ) {
                            haveOtherExprInvalid = true;
                            break;
                        }
                    }
                }
            }
            if (!haveOtherExprInvalid) {
                exprHolder->getApp()->removeInvalidExpressionKnob(this);
            }
            if (_signalSlotHandler) {
                _signalSlotHandler->s_expressionChanged(dimension);
            }
        }
    }
} // KnobHelper::setExpressionInvalid

void
KnobHelper::setExpressionInternal(int dimension,
                                  const std::string& expression,
                                  bool hasRetVariable,
                                  bool clearResults,
                                  bool failIfInvalid)
{
#ifdef NATRON_RUN_WITHOUT_PYTHON

    return;
#endif
    assert( dimension >= 0 && dimension < getDimension() );

    PythonGILLocker pgl;

    ///Clear previous expr
    clearExpression(dimension, clearResults);

    if ( expression.empty() ) {
        return;
    }
    // A parameter without a holder, such as a copy made by createKnobCopy(), has no Python variable: validateExpression()
    // always fails, and an expression kept as invalid would be run as a function at each evaluation (#3141); the undo
    // commands that keep a copy record the expressions apart. A parameter of a Roto item is evaluated in its node's
    // context (getExpressionHolder()).
    KnobHolder* const exprHolder = getExpressionHolder();
    if (!exprHolder) {
        if (failIfInvalid) {
            throw std::runtime_error("This parameter cannot have an expression");
        }

        return;
    }
    if (_imp->expressionsShownOnly) {
        // the text only: no function, no dependency, no error (see KnobI::areExpressionsShownOnly()). A script
        // (failIfInvalid) learns that the expression is invalid, or goes nowhere because no shape is selected.
        if (failIfInvalid) {
            std::string result;
            ignore_result( validateExpression(expression, dimension, hasRetVariable, &result) );
        }
        PythonObjectRef function; // released after the mutex
        {
            std::lock_guard<std::mutex> k(_imp->expressionMutex);
            _imp->expressions[dimension].hasRet = hasRetVariable;
            function = std::move(_imp->expressions[dimension].function);
            _imp->expressions[dimension].originalExpression = expression;
            _imp->expressions[dimension].exprInvalid.clear();
        }
        expressionChanged(dimension);

        return;
    }

    std::string exprResult;
    std::string exprInvalid;
    bool installed = false; // the expression has its function
    try {
        // installs the function of the expression. Without failIfInvalid (a load, the GUI after its own check with
        // validateExpression(); only Python's setExpression() outside a load passes it), an expression that is defined
        // but fails at the current frame gets its function all the same, as one that fails at an evaluation does: it is
        // invalid until an evaluation succeeds
        validateExpressionInternal(expression, dimension, hasRetVariable, &exprResult, true,
                                   failIfInvalid ? nullptr : &exprInvalid);
        installed = true;
    } catch (const std::exception &e) {
        exprInvalid = e.what();
        // no function to run: the text itself is not run (#2758), it is in originalExpression, and
        // checkInvalidExpressions() validates it again. The function may be installed already, if its result could
        // not be converted.
        PythonObjectRef function; // released after the mutex
        {
            std::lock_guard<std::mutex> k(_imp->expressionMutex);
            function = std::move(_imp->expressions[dimension].function);
        }
        if (failIfInvalid) {
            throw; // not "throw e", which would throw a std::exception without the message
        }
    }

    //Set internal fields

    {
        std::lock_guard<std::mutex> k(_imp->expressionMutex);
        _imp->expressions[dimension].hasRet = hasRetVariable;
        _imp->expressions[dimension].originalExpression = expression;
        _imp->expressions[dimension].exprInvalid = exprInvalid;
    }

    {
        //Parse listeners of the expression, to keep track of dependencies to indicate them to the user.

        if (installed) {
            EXPR_RECURSION_LEVEL();
            _imp->parseListenersFromExpression( dimension, exprInvalid.empty() /*logFailure*/ );
        }
        if ( !exprInvalid.empty() ) {
            AppInstancePtr app = exprHolder->getApp();
            if (app) {
                app->addInvalidExpressionKnob( shared_from_this() );
            }
        }
    }


    //Notify the expr. has changed
    expressionChanged(dimension);
} // KnobHelper::setExpressionInternal

std::string
renameNodesInExpression(const std::string& expr,
                        const std::map<std::string, std::string>& oldNewNames,
                        ExpressionNodeNamesEnum which)
{
    QStringList oldNames;
    for (std::map<std::string, std::string>::const_iterator it = oldNewNames.begin(); it != oldNewNames.end(); ++it) {
        if ( !it->first.empty() && (it->first != it->second) ) {
            oldNames.push_back( QRegularExpression::escape( QString::fromUtf8( it->first.c_str() ) ) );
        }
    }
    if ( oldNames.isEmpty() || expr.empty() ) {
        return expr;
    }
    // (1) what comes before the name, which is kept; (2) the name
    QString pattern;
    switch (which) {
    case eExpressionNodeNamesAll:
        pattern = QString::fromUtf8("(?<!\\w)()(%1)(?!\\w)");
        break;
    case eExpressionNodeNamesTopLevel:
        pattern = QString::fromUtf8("(?<![\\w.])((?:(?:app\\d*|thisApp|thisGroup)\\.)?)(%1)(?!\\w)");
        break;
    case eExpressionNodeNamesQualified:
        pattern = QString::fromUtf8("(?<![\\w.])((?:app\\d*|thisApp)\\.)(%1)(?!\\w)");
        break;
    }
    const QRegularExpression re( pattern.arg( oldNames.join( QLatin1Char('|') ) ) );
    const QString in = QString::fromUtf8( expr.c_str() );
    QString out;
    int last = 0; // (QString positions are int in Qt 5)
    QRegularExpressionMatchIterator it = re.globalMatch(in);
    while ( it.hasNext() ) {
        const QRegularExpressionMatch m = it.next();
        std::map<std::string, std::string>::const_iterator found = oldNewNames.find( m.captured(2).toStdString() );
        assert( found != oldNewNames.end() );
        out += in.mid( last, static_cast<int>( m.capturedStart(2) ) - last );
        out += QString::fromUtf8( found->second.c_str() );
        last = static_cast<int>( m.capturedEnd(2) );
    }
    out += in.mid(last);

    return out.toStdString();
}

void
KnobHelper::replaceNodeNameInExpression(int dimension,
                                        const std::string& oldName,
                                        const std::string& newName)
{
    assert(dimension >= 0 && dimension < _imp->dimension);
    // any holder: also a parameter of the project settings, whose expression may name a node (thisApp.Blur1), and a
    // parameter of a Roto item, which has no holder of its own (getExpressionHolder())
    if ( !getExpressionHolder() ) {
        return;
    }
    KnobHolder* holder = getHolder();
    std::string hasExpr = getExpression(dimension);
    if ( hasExpr.empty() ) {
        return;
    }

    const KnobChanges_RAII changes(holder, true);
    bool hasRetVar = isExpressionUsingRetVariable(dimension);
    try {
        //Change in expressions the script-name
        std::map<std::string, std::string> oldNewNames;
        oldNewNames[oldName] = newName;
        hasExpr = renameNodesInExpression(hasExpr, oldNewNames, eExpressionNodeNamesAll);
        setExpression(dimension, hasExpr, hasRetVar, false);
    } catch (...) {
    }
}

bool
KnobHelper::isExpressionUsingRetVariable(int dimension) const
{
    std::lock_guard<std::mutex> k(_imp->expressionMutex);

    return _imp->expressions[dimension].hasRet;
}

bool
KnobHelper::getExpressionDependencies(int dimension,
                                      std::list<std::pair<KnobIWPtr, int> >& dependencies) const
{
    std::lock_guard<std::mutex> k(_imp->expressionMutex);

    if ( !_imp->expressions[dimension].originalExpression.empty() ) {
        dependencies = _imp->expressions[dimension].dependencies;

        return true;
    }

    return false;
}

void
KnobHelper::clearExpression(int dimension,
                            bool clearResults)
{
    PythonGILLocker pgl;
    bool hadExpression;
    std::list<std::pair<KnobIWPtr, int> > dependencies;
    PythonObjectRef function; // released after the mutex, with the GIL
    {
        // The dependencies are protected by expressionMutex, like the rest of the expression: addListener(),
        // getExpressionDependencies() and getAllExpressionDependenciesRecursive() (e.g. from a render thread)
        // read or modify them under it (#1544).
        std::lock_guard<std::mutex> k(_imp->expressionMutex);
        hadExpression = !_imp->expressions[dimension].originalExpression.empty();
        function = std::move(_imp->expressions[dimension].function);
        _imp->expressions[dimension].originalExpression.clear();
        _imp->expressions[dimension].exprInvalid.clear();
        //Py_XDECREF(_imp->expressions[dimension].code); //< new ref
        //_imp->expressions[dimension].code = 0;
        dependencies.swap(_imp->expressions[dimension].dependencies);
    }
    KnobIPtr thisShared = shared_from_this();
    {
        for (std::list<std::pair<KnobIWPtr, int> >::iterator it = dependencies.begin();
             it != dependencies.end(); ++it) {
            KnobIPtr otherKnob = it->first.lock();
            if (!otherKnob) {
                // The knobs that go for good remove the dependencies on them (removeDependenciesOfListeners(): a
                // deleted parameter, the parameters of a destroyed node, Roto item or track): none is known to leave
                // one. A knob freed some other way has no listeners left to update.
                continue;
            }
            KnobHelper* other = dynamic_cast<KnobHelper*>( otherKnob.get() );
            assert(other);
            if (!other) {
                continue;
            }
            // in place, under the other knob's mastersMutex (#1572)
            other->removeListener(this, dimension);

            if ( getHolder() ) {
                getHolder()->onKnobSlaved(thisShared, otherKnob, dimension, false );
            }
        }
    }

    if (clearResults) {
        clearExpressionsResults(dimension);
    }

    if (hadExpression) {
        expressionChanged(dimension);
    }
} // KnobHelper::clearExpression

void
KnobHelper::removeDependenciesOfListeners()
{
    const KnobIPtr thisShared = shared_from_this();
    KnobI::ListenerDimsMap listeners;

    getListeners(listeners);
    for (KnobI::ListenerDimsMap::const_iterator l = listeners.begin(); l != listeners.end(); ++l) {
        const KnobIPtr listenerShared = l->first.lock();
        KnobHelper* listener = dynamic_cast<KnobHelper*>( listenerShared.get() );
        if (!listener) {
            continue;
        }
        for (int dimension = 0; dimension < listener->getDimension(); ++dimension) {
            bool removed = false;
            {
                std::lock_guard<std::mutex> k(listener->_imp->expressionMutex); // as in clearExpression()
                std::list<std::pair<KnobIWPtr, int> >& dependencies = listener->_imp->expressions[dimension].dependencies;
                for (std::list<std::pair<KnobIWPtr, int> >::iterator it = dependencies.begin(); it != dependencies.end();) {
                    // compared by owner: a shared_ptr from lock() that held the last reference would release the
                    // knob, and the function of its expression with the GIL, under expressionMutex
                    if ( !it->first.owner_before(thisShared) && !thisShared.owner_before(it->first) ) {
                        it = dependencies.erase(it);
                        removed = true;
                    } else {
                        ++it;
                    }
                }
            }
            if (!removed) {
                continue;
            }
            removeListener(listener, dimension);
            if ( listener->getHolder() ) {
                listener->getHolder()->onKnobSlaved(listenerShared, thisShared, dimension, false);
            }
        }
    }
}

// The holders of the knobs linked to knob (slaveTo(), not by an expression), and of the knobs linked to those, update
// their animation flag: a linked knob animates with its master (hasAnimation()).
static void
updateHasAnimationOfLinkedHolders(const KnobI& knob,
                                  std::set<const KnobI*>* visited)
{
    KnobI::ListenerDimsMap listeners;

    knob.getListeners(listeners);
    for (KnobI::ListenerDimsMap::const_iterator it = listeners.begin(); it != listeners.end(); ++it) {
        KnobIPtr listener = it->first.lock();
        bool linked = false;
        for (const KnobI::ListenerDim& dim : it->second) {
            linked |= dim.isListening && !dim.isExpr;
        }
        if ( !listener || !linked || !visited->insert( listener.get() ).second ) {
            continue;
        }
        if ( KnobHolder * holder = listener->getHolder() ) {
            holder->updateHasAnimation();
        }
        updateHasAnimationOfLinkedHolders(*listener, visited);
    }
}

void
KnobHelper::expressionChanged(int dimension)
{
    if (_imp->holder) {
        _imp->holder->updateHasAnimation();
    }
    // also when the change evaluates nothing (refreshListenersAfterValueChange() would clone it to the linked knobs)
    {
        std::set<const KnobI*> visited;
        visited.insert(this);
        updateHasAnimationOfLinkedHolders(*this, &visited);
    }

    if (_signalSlotHandler) {
        _signalSlotHandler->s_expressionChanged(dimension);
    }
    computeHasModifications();
}

static bool
catchErrors(PyObject* mainModule,
            std::string* error)
{
    PythonGILLocker pgl;

    if ( PyErr_Occurred() ) {
        if ( PyErr_ExceptionMatches(PyExc_SystemExit) ) {
            // sys.exit() in an expression, or the SystemExit of natron.quit() at the -t prompt (see
            // raiseSystemExitAtPrompt()): PyErr_Print() exits, as before
            PyErr_Print();
        }
        // PyObject_HasAttrString() clears the pending exception when there is no such attribute: keep it
        PyObject *excType, *excValue, *excTraceback;
        PyErr_Fetch(&excType, &excValue, &excTraceback);
        const bool captured = PyObject_HasAttrString(mainModule, "catchErr");
        PyErr_Restore(excType, excValue, excTraceback);
        if (!captured) {
            // background session: sys.stderr is not captured, so PyErr_Print() would not give the error (#1789)
            *error = NATRON_PYTHON_NAMESPACE::takePythonException();
            std::cerr << *error << std::flush;
        } else {
            PyErr_Print();
            ///Gui session, do stdout, stderr redirection
            PyObject* errCatcher = PyObject_GetAttrString(mainModule, "catchErr"); //get our catchOutErr created above, new ref
            PyObject *errorObj = 0;
            if (errCatcher) {
                errorObj = PyObject_GetAttrString(errCatcher, "value"); //get the  stderr from our catchErr object, new ref
                assert(errorObj);
                *error = NATRON_PYTHON_NAMESPACE::PyStringToStdString(errorObj);
                PyObject* unicode = PyUnicode_FromString(""); // a new reference, not stolen by PyObject_SetAttrString()
                PyObject_SetAttrString(errCatcher, "value", unicode);
                Py_XDECREF(unicode);
                Py_DECREF(errorObj);
                Py_DECREF(errCatcher);
            }
        }
        if ( error->empty() ) {
            // an empty error means a valid expression (see KnobHelper::isExpressionValid())
            *error = "Python error";
        }

        return false;
    }

    return true;
}

///The return value must be Py_DECRREF
/// The Python GIL must be held before calling this, so the the PyObject remains valid.
bool
KnobHelper::executeExpression(double time,
                              ViewIdx view,
                              int dimension,
                              PyObject** ret,
                              std::string* error) const
{
#if PY_VERSION_HEX >= 0x030400F0
    assert(PyGILState_Check());  // Not available prior to Python 3.4
#endif
    PyObject* function;
    {
        std::lock_guard<std::mutex> k(_imp->expressionMutex);
        function = _imp->expressions[dimension].function.get();
        if (!function) {
            // an expression that could not be validated has no function (#2758), and its text is not run
            if (error) {
                *error = _imp->expressions[dimension].exprInvalid;
            }
            *ret = 0;

            return false;
        }
        Py_INCREF(function); // the expression may be cleared while it runs
    }
    const PythonObjectRef functionRef(function);
    PyErr_Clear();
    // the function returns the value of the expression (its "ret" variable)
    *ret = callExpressionFunction(function, time, view);
    if ( !catchErrors(NATRON_PYTHON_NAMESPACE::getMainModule(), error) ) {
        Py_XDECREF(*ret);
        *ret = 0;

        return false;
    }
    if (!*ret) {
        if (error) {
            *error = "the expression returned no value";
        }

        return false;
    }

    return true;
}


/// The return value must be Py_DECRREF
/// The expression must put its result in the Python variable named "ret"
/// The Python GIL must be held before calling this, so the the PyObject remains valid.
bool
KnobHelper::executeExpression(const std::string& expr,
                              PyObject** ret,
                              std::string* error)
{
#if PY_VERSION_HEX >= 0x030400F0
    assert(PyGILState_Check());  // Not available prior to Python 3.4
#endif

    //returns a new ref, this function's documentation is not clear onto what it returns...
    //https://docs.python.org/2/c-api/veryhigh.html
    PyObject* mainModule = NATRON_PYTHON_NAMESPACE::getMainModule();
    PyObject* globalDict = PyModule_GetDict(mainModule);

    PyErr_Clear();

    *ret = 0;

    // The expression gets the global variables of __main__, but stores "ret" (and any variable
    // it assigns) in its own dictionary, not in __main__, where it would overwrite the variables
    // of the user scripts (#1252)
    PyObject* locals = PyDict_New();
    if (!locals) {
        catchErrors(mainModule, error);

        return false;
    }
    PyObject* v = PyRun_String(expr.c_str(), Py_file_input, globalDict, locals);
    Py_XDECREF(v);

    if ( !catchErrors(mainModule, error) ) {
        Py_DECREF(locals);

        return false;
    }
    *ret = PyDict_GetItemString(locals, "ret"); //get our ret variable created above (borrowed reference)
    Py_XINCREF(*ret);
    Py_DECREF(locals);
    if (!*ret) {
        *error = "Missing 'ret' attribute";

        return false;
    }

    return true;
}

std::string
KnobHelper::getExpression(int dimension) const
{
    if (dimension == -1) {
        dimension = 0;
    }
    std::lock_guard<std::mutex> k(_imp->expressionMutex);

    return _imp->expressions[dimension].originalExpression;
}

KnobHolder*
KnobHelper::getHolder() const
{
    return _imp->holder;
}

void
KnobHelper::setExpressionItem(RotoDrawableItem* item,
                              const RotoContextPtr& context)
{
    assert( !_imp->holder || !item );
    if (item) {
        _imp->expressionContext = context;
    }
    std::lock_guard<std::mutex> k(_imp->expressionItemMutex);
    _imp->expressionItem.store(item);
}

bool
KnobHelper::getExpressionItemScriptName(std::string* name) const
{
    std::lock_guard<std::mutex> k(_imp->expressionItemMutex);
    // the item's destructor waits for this lock to clear the pointer: its RotoItem base, which has the name, is alive
    const RotoDrawableItem* item = _imp->expressionItem.load();

    if (!item) {
        return false;
    }
    *name = item->getScriptName();

    return true;
}

void
KnobHelper::releaseExpressionFunctions()
{
    std::vector<PythonObjectRef> functions; // released after the mutex (each takes the GIL)
    {
        std::lock_guard<std::mutex> k(_imp->expressionMutex);
        for (Expr& expr : _imp->expressions) {
            if ( expr.function.get() ) {
                functions.push_back( std::move(expr.function) );
            }
        }
    }
}

bool
KnobHelper::hasExpressionFunction(int dimension) const
{
    std::lock_guard<std::mutex> k(_imp->expressionMutex);

    return dimension >= 0 && dimension < (int)_imp->expressions.size() && _imp->expressions[dimension].function.get();
}

void
KnobHelper::setClonesNoExpressions()
{
    _imp->clonesNoExpressions = true;
}

void
KnobHelper::setExpressionsShownOnly(bool shownOnly)
{
    _imp->expressionsShownOnly = shownOnly;
}

bool
KnobHelper::areExpressionsShownOnly() const
{
    return _imp->expressionsShownOnly;
}

KnobIPtr
KnobHelper::getExpressionShownFrom(bool anyExpression) const
{
    if ( !_imp->expressionsShownOnly || ( QThread::currentThread() != qApp->thread() ) ) {
        return KnobIPtr();
    }
    const EffectInstance* effect = dynamic_cast<const EffectInstance*>( getHolder() );
    const NodePtr node = effect ? effect->getNode() : NodePtr();
    const RotoContextPtr roto = node ? node->getRotoContext() : RotoContextPtr();

    return roto ? roto->getItemKnobShownBy(*this, anyExpression) : KnobIPtr();
}

RotoDrawableItem*
KnobHelper::getExpressionItem() const
{
    return _imp->expressionItem.load();
}

KnobHolder*
KnobHelper::getExpressionHolder() const
{
    if (_imp->holder) {
        return _imp->holder;
    }
    if ( !_imp->expressionItem.load() ) {
        return NULL;
    }
    const RotoContextPtr context = _imp->expressionContext.lock();
    const NodePtr node = context ? context->getNode() : NodePtr();

    return node ? node->getEffectInstance().get() : NULL;
}

void
KnobHelper::setAnimationEnabled(bool val)
{
    if ( !canAnimate() ) {
        return;
    }
    if ( _imp->holder && !_imp->holder->canKnobsAnimate() ) {
        return;
    }
    _imp->isAnimationEnabled = val;
}

bool
KnobHelper::isAnimationEnabled() const
{
    return canAnimate() && _imp->isAnimationEnabled;
}

void
KnobHelper::setDefaultKeyFrameInterpolation(KeyframeTypeEnum interp)
{
    _imp->defaultKeyFrameInterpolation = static_cast<int>(interp);
}

bool
KnobHelper::getDefaultKeyFrameInterpolation(KeyframeTypeEnum* interp) const
{
    const int value = _imp->defaultKeyFrameInterpolation;
    if (value < 0) {
        return false;
    }
    *interp = static_cast<KeyframeTypeEnum>(value);

    return true;
}

bool
KnobI::isDefaultKeyFrameInterpolation(KeyframeTypeEnum interp)
{
    switch (interp) {
    case eKeyframeTypeConstant:
    case eKeyframeTypeLinear:
    case eKeyframeTypeSmooth:
    case eKeyframeTypeCatmullRom:
    case eKeyframeTypeCubic:
    case eKeyframeTypeHorizontal:

        return true;
    case eKeyframeTypeFree:
    case eKeyframeTypeBroken:
    case eKeyframeTypeNone:
        break;
    }

    return false;
}

KeyframeTypeEnum
KnobI::getBaseKeyFrameInterpolation() const
{
    return dynamic_cast<const KnobInt*>(this) ? eKeyframeTypeConstant : eKeyframeTypeSmooth;
}

KeyframeTypeEnum
KnobI::getKeyFrameInterpolationForNewKey() const
{
    // the keyframes that the script of a PyPlug of Natron 2.5 sets get the interpolation of Natron 2.5, whatever the
    // plug-in chose since (kOfxParamInterpType)
    const KnobHolder* holder = getHolder();
    const AppInstancePtr app = holder ? holder->getApp() : AppInstancePtr();
    KeyframeTypeEnum interp = eKeyframeTypeNone;
    if ( ( app && app->isCreatingPyPlugExportedBefore26() ) || !getDefaultKeyFrameInterpolation(&interp) ) {
        return getBaseKeyFrameInterpolation();
    }

    return interp;
}

KeyFrame
KnobI::keyFrameForValue(const Curve& curve,
                        double time,
                        double value) const
{
    KeyFrame existing;
    if ( curve.getKeyFrameWithTime(time, &existing) ) {
        return KeyFrame( time, value, existing.getLeftDerivative(), existing.getRightDerivative(), existing.getInterpolation() );
    }

    return KeyFrame( time, value, 0., 0., getKeyFrameInterpolationForNewKey() );
}

void
KnobHelper::setName(const std::string & name,
                    bool throwExceptions)
{
    const std::string oldName = _imp->name;
    const std::string oldOriginalName = _imp->originalName;

    _imp->originalName = name;
    _imp->name = NATRON_PYTHON_NAMESPACE::makeNameScriptFriendly(name);

    if ( !getHolder() ) {
        return;
    }
    //Try to find a duplicate
    int no = 1;
    bool foundItem;
    std::string finalName;
    do {
        std::stringstream ss;
        ss << _imp->name;
        if (no > 1) {
            ss << no;
        }
        finalName = ss.str();
        if ( getHolder()->getOtherKnobByName(finalName, this) ) {
            foundItem = true;
        } else {
            foundItem = false;
        }
        ++no;
    } while (foundItem);

    _imp->name = finalName;
    getHolder()->onKnobRenamed(this, oldName);
#ifndef NATRON_RUN_WITHOUT_PYTHON
    EffectInstance* effect = dynamic_cast<EffectInstance*>(_imp->holder);
    const NodePtr node = effect ? effect->getNode() : NodePtr();
    if (node) {
        // Another Python attribute of the node with that name (a node of its group, a method of Effect such as
        // getParam), also when the name does not change: a parameter that the parameter dialog creates is named after
        // its label first, and has no attribute yet. The name looked up lacked the "." after the app, so that nothing
        // was ever found and the parameter dialog never refused a name (#2615).
        if (node->getPythonAttribute(finalName, finalName) == Node::ePythonAttributeOther) {
            // A name that the user types in the parameter dialog is refused (see also AddKnobDialog::onOkClicked()).
            if (throwExceptions) {
                _imp->name = oldName;
                _imp->originalName = oldOriginalName;
                getHolder()->onKnobRenamed(this, finalName);
                throw std::runtime_error( tr("A Python attribute with the name %1 already exists in %2.").arg( QString::fromUtf8( finalName.c_str() ) ).arg( QString::fromUtf8( node->getFullyQualifiedName().c_str() ) ).toStdString() );
            }
            // The names that projects and scripts give their parameters are kept, as in Natron 2.5: the parameter then
            // gets no attribute (Node::declarePythonFields()). Its attribute under its old name goes.
            node->movePythonAttributeOfParam(oldName, std::string(), finalName);
        } else {
            // The attribute of a renamed parameter follows it: the one under its old name, if it is this parameter
            // (whose script name is now the new one), moves to the new name. It stayed under the old name.
            node->movePythonAttributeOfParam(oldName, finalName, finalName);
        }
    }
#endif // NATRON_RUN_WITHOUT_PYTHON
    if (finalName == oldName) {
        return;
    }
    // The expressions of the parameter are compiled with its name (thisParam, and the attribute that gets their
    // function, Natron 2.5's app1.Node.param.expression0): compile them again, else they still read the parameter under
    // its old name, which is gone or another object's (#2615). The parameter dialog sets them again on the parameter
    // that it re-creates, but a rename by setName() did not.
    const int ndims = getDimension();
    std::vector<std::pair<std::string, bool> > expressions(ndims);
    {
        std::lock_guard<std::mutex> k(_imp->expressionMutex);
        for (int i = 0; i < ndims; ++i) {
            expressions[i] = std::make_pair(_imp->expressions[i].originalExpression, _imp->expressions[i].hasRet);
        }
    }
    for (int i = 0; i < ndims; ++i) {
        if ( !expressions[i].first.empty() ) {
            setExpressionInternal(i, expressions[i].first, expressions[i].second, true /*clearResults*/, false /*failIfInvalid*/);
        }
    }
} // KnobHelper::setName

const std::string &
KnobHelper::getName() const
{
    return _imp->name;
}

const std::string &
KnobHelper::getOriginalName() const
{
    return _imp->originalName;
}

// main thread only, while the node is created or its Python attributes are declared (Node::declarePythonFields());
// other threads only read it
void
KnobHelper::setPythonName(const std::string & name)
{
    _imp->pythonName = (name == _imp->name) ? std::string() : name;
}

const std::string &
KnobHelper::getPythonName() const
{
    return _imp->pythonName.empty() ? _imp->name : _imp->pythonName;
}

void
KnobHelper::resetParent()
{
    KnobIPtr parent = _imp->parentKnob.lock();

    if (parent) {
        KnobGroup* isGrp =  dynamic_cast<KnobGroup*>( parent.get() );
        KnobPage* isPage = dynamic_cast<KnobPage*>( parent.get() );
        if (isGrp) {
            isGrp->removeKnob(this);
        } else if (isPage) {
            isPage->removeKnob(this);
        } else {
            assert(false);
        }
        _imp->parentKnob.reset();
    }
}

void
KnobHelper::setParentKnob(KnobIPtr knob)
{
    _imp->parentKnob = knob;
}

KnobIPtr
KnobHelper::getParentKnob() const
{
    return _imp->parentKnob.lock();
}

bool
KnobHelper::getIsSecret() const
{
    QMutexLocker k(&_imp->stateMutex);

    return _imp->IsSecret;
}

bool
KnobHelper::getIsSecretRecursive() const
{
    if ( getIsSecret() ) {
        return true;
    }
    KnobIPtr parent = getParentKnob();
    if (parent) {
        return parent->getIsSecretRecursive();
    }

    return false;
}

bool
KnobHelper::getDefaultIsSecret() const
{
    QMutexLocker k(&_imp->stateMutex);

    return _imp->defaultIsSecret;
}

void
KnobHelper::setStateSetByPlugin()
{
    QMutexLocker k(&_imp->stateMutex);

    _imp->stateSetByPlugin = true;
}

bool
KnobHelper::isStateSetByPlugin() const
{
    QMutexLocker k(&_imp->stateMutex);

    return _imp->stateSetByPlugin;
}

void
KnobHelper::setEnabledByPlugin(bool b)
{
    // a linked dimension stays disabled (slaveTo()); unSlave() gives it this state back
    const int nDims = getDimension();
    std::vector<bool> slaved(nDims);
    for (int i = 0; i < nDims; ++i) {
        slaved[i] = ( getMaster(i).second != nullptr );
    }
    bool changed;
    {
        QMutexLocker k(&_imp->stateMutex);
        changed = ( _imp->enabledByPlugin != (b ? 1 : 0) );
        _imp->enabledByPlugin = b ? 1 : 0;
        for (int i = 0; i < nDims && i < (int)_imp->enabled.size(); ++i) {
            const bool enabled = b && !slaved[i];
            if (_imp->enabled[i] != enabled) {
                _imp->enabled[i] = enabled;
                changed = true;
            }
        }
    }
    if (changed && _signalSlotHandler) {
        _signalSlotHandler->s_enabledChanged();
    }
}

bool
KnobHelper::getEnabledByPlugin(bool defaultValue) const
{
    QMutexLocker k(&_imp->stateMutex);

    return (_imp->enabledByPlugin < 0) ? defaultValue : (_imp->enabledByPlugin != 0);
}

void
KnobHelper::setIsFrozen(bool frozen)
{
    if (_signalSlotHandler) {
        _signalSlotHandler->s_setFrozen(frozen);
    }
}

bool
KnobHelper::isEnabled(int dimension) const
{
    assert( 0 <= dimension && dimension < getDimension() );

    QMutexLocker k(&_imp->stateMutex);

    return _imp->enabled[dimension];
}

bool
KnobHelper::isDefaultEnabled(int dimension) const
{
    assert( 0 <= dimension && dimension < getDimension() );

    QMutexLocker k(&_imp->stateMutex);

    return _imp->defaultEnabled[dimension];
}

void
KnobHelper::setDirty(bool d)
{
    if (_signalSlotHandler) {
        _signalSlotHandler->s_setDirty(d);
    }
}

void
KnobHelper::setEvaluateOnChange(bool b)
{
    KnobPage* isPage = dynamic_cast<KnobPage*>(this);
    KnobGroup* isGrp = dynamic_cast<KnobGroup*>(this);

    if (isPage || isGrp) {
        b = false;
    }
    {
        QMutexLocker k(&_imp->evaluateOnChangeMutex);
        _imp->evaluateOnChange = b;
    }
    if (_signalSlotHandler) {
        _signalSlotHandler->s_evaluateOnChangeChanged(b);
    }
}

bool
KnobHelper::getIsPersistent() const
{
    return _imp->IsPersistent;
}

void
KnobHelper::setIsPersistent(bool b)
{
    _imp->IsPersistent = b;
}

void
KnobHelper::setCanUndo(bool val)
{
    _imp->CanUndo = val;
    _imp->canUndoSet = true;
}

bool
KnobHelper::getCanUndo() const
{
    // The Natron knobs that don't evaluate on change (e.g. GUI-only settings) are not undoable, unless setCanUndo() says
    // otherwise. For OpenFX parameters, setCanUndo() is kOfxParamPropCanUndo: kOfxParamPropEvaluateOnChange is about
    // rendering, not undo.
    if (!_imp->canUndoSet) {
        return getEvaluateOnChange();
    }

    return _imp->CanUndo;
}

void
KnobHelper::setIsMetadataSlave(bool slave)
{
    _imp->isClipPreferenceSlave = slave;
}

bool
KnobHelper::getIsMetadataSlave() const
{
    return _imp->isClipPreferenceSlave;
}

bool
KnobHelper::getEvaluateOnChange() const
{
    QMutexLocker k(&_imp->evaluateOnChangeMutex);

    return _imp->evaluateOnChange;
}

void
KnobHelper::setHintToolTip(const std::string & hint)
{
    _imp->tooltipHint = hint;
    if (_signalSlotHandler) {
        _signalSlotHandler->s_helpChanged();
    }
}

const std::string &
KnobHelper::getHintToolTip() const
{
    return _imp->tooltipHint;
}

bool
KnobHelper::isHintInMarkdown() const
{
    return _imp->hintIsMarkdown;
}

void
KnobHelper::setHintIsMarkdown(bool b)
{
    _imp->hintIsMarkdown = b;
}

void
KnobHelper::setCustomInteract(const OfxParamOverlayInteractPtr & interactDesc)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->customInteract = interactDesc;
    // Only when an interact is set: removing one (OfxEffectInstance::destroyInteracts(), from the destructor of an
    // effect that may outlive the holder of the knob) leaves the knob in the holder's list, harmlessly
    // (KnobHolder::onKnobCustomInteractChanged()).
    KnobHolder* holder = getHolder();
    if (interactDesc && holder) {
        holder->onKnobCustomInteractChanged();
    }
}

OfxParamOverlayInteractPtr KnobHelper::getCustomInteract() const
{
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->customInteract;
}

void
KnobHelper::swapOpenGLBuffers()
{
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (hasGui) {
        hasGui->swapOpenGLBuffers();
    }
}

void
KnobHelper::redraw()
{
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (hasGui) {
        hasGui->redraw();
    }
}

void
KnobHelper::getViewportSize(double &width,
                            double &height) const
{
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (hasGui) {
        hasGui->getViewportSize(width, height);
    } else {
        width = 0;
        height = 0;
    }
}

void
KnobHelper::getPixelScale(double & xScale,
                          double & yScale) const
{
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (hasGui) {
        hasGui->getPixelScale(xScale, yScale);
    } else {
        xScale = 0;
        yScale = 0;
    }
}

#ifdef OFX_EXTENSIONS_NATRON
double
KnobHelper::getScreenPixelRatio() const
{
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (hasGui) {
        return hasGui->getScreenPixelRatio();
    } else {
        return 1.;
    }
}
#endif

void
KnobHelper::getBackgroundColour(double &r,
                                double &g,
                                double &b) const
{
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (hasGui) {
        hasGui->getBackgroundColour(r, g, b);
    } else {
        r = 0;
        g = 0;
        b = 0;
    }
}

int
KnobHelper::getWidgetFontHeight() const
{
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (hasGui) {
        return hasGui->getWidgetFontHeight();
    }

    return 0;
}

int
KnobHelper::getStringWidthForCurrentFont(const std::string& string) const
{
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (hasGui) {
        return hasGui->getStringWidthForCurrentFont(string);
    }

    return 0;
}

void
KnobHelper::toWidgetCoordinates(double *x,
                                double *y) const
{
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (hasGui) {
        hasGui->toWidgetCoordinates(x, y);
    }
}

void
KnobHelper::toCanonicalCoordinates(double *x,
                                   double *y) const
{
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (hasGui) {
        hasGui->toCanonicalCoordinates(x, y);
    }
}

RectD
KnobHelper::getViewportRect() const
{
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (hasGui) {
        return hasGui->getViewportRect();
    } else {
        return RectD();
    }
}

void
KnobHelper::getCursorPosition(double& x,
                              double& y) const
{
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (hasGui) {
        return hasGui->getCursorPosition(x, y);
    } else {
        x = 0;
        y = 0;
    }
}

void
KnobHelper::saveOpenGLContext()
{
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (hasGui) {
        hasGui->saveOpenGLContext();
    }
}

void
KnobHelper::restoreOpenGLContext()
{
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (hasGui) {
        hasGui->restoreOpenGLContext();
    }
}

bool
KnobI::shouldDrawOverlayInteract() const
{
    // If there is one dimension disabled, don't draw it
    int nDims = getDimension();
    for (int i = 0; i < nDims; ++i) {
        if (!isEnabled(i)) {
            return false;
        }
    }

    // If this knob is secret, don't draw it
    if (getIsSecretRecursive()) {
        return false;
    }

    KnobPagePtr page = getTopLevelPage();
    if (!page) {
        return false;
    }
    // Only draw overlays for knobs in the current page
    return page->isEnabled(0);
}

void
KnobHelper::setOfxParamHandle(void* ofxParamHandle)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->ofxParamHandle = ofxParamHandle;
}

void*
KnobHelper::getOfxParamHandle() const
{
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->ofxParamHandle;
}

bool
KnobHelper::isMastersPersistenceIgnored() const
{
    QReadLocker l(&_imp->mastersMutex);

    return _imp->ignoreMasterPersistence;
}

void
KnobHelper::copyAnimationToClipboard() const
{
    KnobGuiIPtr hasGui = getKnobGuiPointer();

    if (hasGui) {
        hasGui->copyAnimationToClipboard(-1);
    }
}

bool
KnobHelper::slaveToInternal(int dimension,
                            const KnobIPtr & other,
                            int otherDimension,
                            ValueChangedReasonEnum reason,
                            bool ignoreMasterPersistence)
{
    assert(other.get() != this);
    assert( 0 <= dimension && dimension < (int)_imp->masters.size() );

    // no cycle of links (getValue() and hasAnimation() follow the chain of masters of a dimension): the chain of
    // other's dimension doesn't reach this dimension of this knob, which used to be checked for its first link only.
    // It may go through another dimension of this knob, as projects saved by Natron 2.5 may do: that is no cycle.
    {
        std::set<std::pair<const KnobI*, int> > visited;
        KnobIPtr knob = other;
        int knobDimension = otherDimension;
        while ( knob && (knobDimension >= 0) && visited.insert( std::make_pair(knob.get(), knobDimension) ).second ) {
            if ( (knob.get() == this) && (knobDimension == dimension) ) {
                return false;
            }
            std::pair<int, KnobIPtr> master = knob->getMaster(knobDimension);
            knob = master.second;
            knobDimension = master.first;
        }
    }
    if ( areOfDifferentApps( this, other.get() ) ) {
        // a parameter only follows parameters of its own project
        return false;
    }
    {
        QWriteLocker l(&_imp->mastersMutex);
        // expired(), not lock(): no shared_ptr is made, or released, under mastersMutex (removeListener())
        if ( !_imp->masters[dimension].second.expired() ) {
            return false;
        }
        _imp->ignoreMasterPersistence = ignoreMasterPersistence;
        _imp->masters[dimension].second = other;
        _imp->masters[dimension].first = otherDimension;
        _imp->mayReadOtherParameters.store(true);
        // a parameter of a Roto item: its node walks it (KnobHolder::getAllExpressionDependenciesRecursive()), unless
        // it follows a parameter of the node itself, as the selected items do
        if ( const RotoContextPtr context = _imp->expressionContext.lock() ) {
            if ( other->getHolder() != getExpressionHolder() ) {
                context->onItemKnobMayReadOtherParameters();
            }
        } else if ( KnobHolder * holder = getHolder() ) {
            holder->onKnobMayReadOtherParameters();
        }
    }

    KnobHelper* masterKnob = dynamic_cast<KnobHelper*>( other.get() );
    assert(masterKnob);
    if (!masterKnob) {
        return false;
    }

    if (masterKnob->_signalSlotHandler && _signalSlotHandler) {
        QObject::connect( masterKnob->_signalSlotHandler.get(), SIGNAL(keyFrameSet(double,ViewSpec,int,int,bool)),
                          _signalSlotHandler.get(), SLOT(onMasterKeyFrameSet(double,ViewSpec,int,int,bool)), Qt::UniqueConnection );
        QObject::connect( masterKnob->_signalSlotHandler.get(), SIGNAL(keyFrameRemoved(double,ViewSpec,int,int)),
                          _signalSlotHandler.get(), SLOT(onMasterKeyFrameRemoved(double,ViewSpec,int,int)), Qt::UniqueConnection );
        QObject::connect( masterKnob->_signalSlotHandler.get(), SIGNAL(keyFrameMoved(ViewSpec,int,double,double)),
                          _signalSlotHandler.get(), SLOT(onMasterKeyFrameMoved(ViewSpec,int,double,double)), Qt::UniqueConnection );
        QObject::connect( masterKnob->_signalSlotHandler.get(), SIGNAL(animationRemoved(ViewSpec,int)),
                          _signalSlotHandler.get(), SLOT(onMasterAnimationRemoved(ViewSpec,int)), Qt::UniqueConnection );
    }

    bool hasChanged = cloneAndCheckIfChanged(other.get(), dimension, otherDimension);
    // a knob that doesn't animate keeps no copy of the master's keyframes under the link, which an Unlink without copy
    // would give back (#2341): its own value becomes the first one's
    dropKeyFramesIfNotAnimating();

    //Do not disable buttons when they are slaved
    KnobButton* isBtn = dynamic_cast<KnobButton*>(this);
    if (!isBtn) {
        setEnabled(dimension, false);
    }

    if (_signalSlotHandler) {
        ///Notify we want to refresh
        if (reason == eValueChangedReasonNatronInternalEdited && _signalSlotHandler) {
            _signalSlotHandler->s_knobSlaved(dimension, true);
        }
    }

    if (hasChanged) {
        evaluateValueChange(dimension, getCurrentTime(), ViewIdx(0), reason);
    } else if (isBtn) {
        //For buttons, don't evaluate or the instanceChanged action of the button will be called,
        //just refresh the hasModifications flag so it gets serialized
        isBtn->computeHasModifications();
        //force the aliased parameter to be persistent if it's not, otherwise it will not be saved
        isBtn->setIsPersistent(true);
    }

    ///Register this as a listener of the master
    if (masterKnob) {
        masterKnob->addListener( false, dimension, otherDimension, shared_from_this() );
    }

    return true;
} // KnobHelper::slaveTo

std::pair<int, KnobIPtr> KnobHelper::getMaster(int dimension) const
{
    assert( dimension >= 0 && dimension < (int)_imp->masters.size() );
    // the weak pointer is copied under mastersMutex and locked after it (see removeListener())
    std::pair<int, KnobIWPtr> master;
    {
        QReadLocker l(&_imp->mastersMutex);
        master = _imp->masters[dimension];
    }

    return std::make_pair( master.first, master.second.lock() );
}

void
KnobHelper::resetMaster(int dimension)
{
    assert(dimension >= 0);
    QWriteLocker l(&_imp->mastersMutex);
    _imp->masters[dimension].second.reset();
    _imp->masters[dimension].first = -1;
    // ignoreMasterPersistence applies to the whole knob: only reset it when no dimension is slaved anymore.
    bool hasMaster = false;
    for (std::size_t i = 0; i < _imp->masters.size(); ++i) {
        if ( !_imp->masters[i].second.expired() ) { // as in slaveToInternal()
            hasMaster = true;
            break;
        }
    }
    if (!hasMaster) {
        _imp->ignoreMasterPersistence = false;
    }
}

bool
KnobHelper::isSlave(int dimension) const
{
    assert(dimension >= 0);
    QReadLocker l(&_imp->mastersMutex);

    return !_imp->masters[dimension].second.expired(); // as in slaveToInternal()
}

void
KnobHelper::checkAnimationLevel(ViewSpec view,
                                int dimension)
{
    bool changed = false;

    for (int i = 0; i < _imp->dimension; ++i) {
        if ( (i == dimension) || (dimension == -1) ) {
            AnimationLevelEnum level = eAnimationLevelNone;


            if ( canAnimate() &&
                 isAnimated(i, view) &&
                 getExpression(i).empty() &&
                 getHolder() && getHolder()->getApp() ) {
                CurvePtr c = getCurve(view, i);
                double time = getHolder()->getApp()->getTimeLine()->currentFrame();
                if (c->getKeyFramesCount() > 0) {
                    KeyFrame kf;
                    int nKeys = c->getNKeyFramesInRange(time, time + 1);
                    if (nKeys > 0) {
                        level = eAnimationLevelOnKeyframe;
                    } else {
                        level = eAnimationLevelInterpolatedValue;
                    }
                } else {
                    level = eAnimationLevelNone;
                }
            } else {
                level = eAnimationLevelNone;
            }
            {
                QMutexLocker l(&_imp->animationLevelMutex);
                assert( dimension < (int)_imp->animationLevel.size() );
                if (_imp->animationLevel[i] != level) {
                    changed = true;
                    _imp->animationLevel[i] = level;
                }
            }
        }
    }

    KnobGuiIPtr hasGui = getKnobGuiPointer();
    if ( changed && _signalSlotHandler && hasGui && !hasGui->isGuiFrozenForPlayback() ) {
        _signalSlotHandler->s_animationLevelChanged(view, dimension );
    }
}

AnimationLevelEnum
KnobHelper::getAnimationLevel(int dimension) const
{
    checkDimension(dimension, "KnobHelper::getAnimationLevel");

    ///if the knob is slaved to another knob, returns the other knob value
    std::pair<int, KnobIPtr> master = getMaster(dimension);

    if (master.second) {
        //Make sure it is refreshed
        master.second->checkAnimationLevel(ViewSpec(0), master.first);

        return master.second->getAnimationLevel(master.first);
    }

    QMutexLocker l(&_imp->animationLevelMutex);

    return _imp->animationLevel[dimension];
}

void
KnobHelper::deleteAnimationConditional(double time,
                                       ViewSpec view,
                                       int dimension,
                                       ValueChangedReasonEnum reason,
                                       bool before)
{
    if (!_imp->curves[dimension]) {
        return;
    }
    assert( 0 <= dimension && dimension < getDimension() );

    CurvePtr curve;
    KnobGuiIPtr hasGui = getKnobGuiPointer();
    const bool useGuiCurve = useGuiCurveForKeyframeEdit();

    if (!useGuiCurve) {
        curve = _imp->curves[dimension];
    } else {
        assert(hasGui);
        curve = hasGui->getCurve(view, dimension);
        setGuiCurveHasChanged(view, dimension, true);
    }

    std::list<int> keysRemoved;
    if (before) {
        curve->removeKeyFramesBeforeTime(time, &keysRemoved);
    } else {
        curve->removeKeyFramesAfterTime(time, &keysRemoved);
    }

    if (!useGuiCurve) {
        checkAnimationLevel(view, dimension);
        guiCurveCloneInternalCurve(eCurveChangeReasonInternal, view, dimension, reason);
        evaluateValueChange(dimension, time, view, reason);
    }

    KnobHolder* holder = getHolder();
    if ( holder && holder->getApp() ) {
        holder->getApp()->removeMultipleKeyframeIndicator(keysRemoved, true);
    }
}

void
KnobHelper::deleteAnimationBeforeTime(double time,
                                      ViewSpec view,
                                      int dimension,
                                      ValueChangedReasonEnum reason)
{
    deleteAnimationConditional(time, view, dimension, reason, true);
}

void
KnobHelper::deleteAnimationAfterTime(double time,
                                     ViewSpec view,
                                     int dimension,
                                     ValueChangedReasonEnum reason)
{
    deleteAnimationConditional(time, view, dimension, reason, false);
}

bool
KnobHelper::getKeyFrameTime(ViewSpec view,
                            int index,
                            int dimension,
                            double* time) const
{
    assert( 0 <= dimension && dimension < getDimension() );
    if ( !isAnimated(dimension, view) ) {
        return false;
    }
    CurvePtr curve = getCurve(view, dimension); //< getCurve will return the master's curve if any
    assert(curve);
    KeyFrame kf;
    bool ret = curve->getKeyFrameWithIndex(index, &kf);
    if (ret) {
        *time = kf.getTime();
    }

    return ret;
}

bool
KnobHelper::getLastKeyFrameTime(ViewSpec view,
                                int dimension,
                                double* time) const
{
    assert( 0 <= dimension && dimension < getDimension() );
    if ( !canAnimate() || !isAnimated(dimension, view) ) {
        return false;
    }

    CurvePtr curve = getCurve(view, dimension);  //< getCurve will return the master's curve if any
    assert(curve);
    *time = curve->getMaximumTimeCovered();

    return true;
}

bool
KnobHelper::getFirstKeyFrameTime(ViewSpec view,
                                 int dimension,
                                 double* time) const
{
    return getKeyFrameTime(view, 0, dimension, time);
}

int
KnobHelper::getKeyFramesCount(ViewSpec view,
                              int dimension) const
{
    if ( !canAnimate() || !isAnimated(dimension, view) ) {
        return 0;
    }

    CurvePtr curve = getCurve(view, dimension);  //< getCurve will return the master's curve if any
    assert(curve);

    return curve->getKeyFramesCount();   //< getCurve will return the master's curve if any
}

bool
KnobHelper::getNearestKeyFrameTime(ViewSpec view,
                                   int dimension,
                                   double time,
                                   double* nearestTime) const
{
    assert( 0 <= dimension && dimension < getDimension() );
    if ( !canAnimate() || !isAnimated(dimension, view) ) {
        return false;
    }

    CurvePtr curve = getCurve(view, dimension);  //< getCurve will return the master's curve if any
    assert(curve);
    KeyFrame kf;
    bool ret = curve->getNearestKeyFrameWithTime(time, &kf);
    if (ret) {
        *nearestTime = kf.getTime();
    }

    return ret;
}

int
KnobHelper::getKeyFrameIndex(ViewSpec view,
                             int dimension,
                             double time) const
{
    assert( 0 <= dimension && dimension < getDimension() );
    if ( !canAnimate() || !isAnimated(dimension, view) ) {
        return -1;
    }

    CurvePtr curve = getCurve(view, dimension);  //< getCurve will return the master's curve if any
    assert(curve);

    return curve->keyFrameIndex(time);
}

namespace {
// The knobs and dimensions that a walk of the listeners goes through on this thread, from the change to the current
// one. A listener with two or more dimensions that depend on the change is walked for all its dimensions (-1), so that
// a walk may come back to a knob and dimension that it is on: with scale.y and scale.z linked to s, and s linked to
// scale.x, it went back and forth between scale and s until the stack overflowed (#3031). A knob and dimension that is
// on the path is not entered again; a knob reached by two paths is walked by each.
typedef std::vector<std::pair<const KnobHelper*, int> > ListenerPath;
thread_local ListenerPath tRefreshPath; // KnobHelper::refreshListenersAfterValueChange()
thread_local ListenerPath tClearPath; // KnobHelper::clearListenersExpressionsResults()

// Puts (knob, dimension) on the path until the end of the scope, unless it is on it already
class ListenerPathStep
{
public:
    ListenerPathStep(ListenerPath& path,
                     const KnobHelper* knob,
                     int dimension)
        : _path(path)
        , _entered( std::find( path.begin(), path.end(), std::make_pair(knob, dimension) ) == path.end() )
    {
        if (_entered) {
            _path.push_back( std::make_pair(knob, dimension) );
        }
    }

    ListenerPathStep(const ListenerPathStep&) = delete;
    ListenerPathStep& operator=(const ListenerPathStep&) = delete;

    ~ListenerPathStep()
    {
        if (_entered) {
            _path.pop_back();
        }
    }

    bool entered() const
    {
        return _entered;
    }

private:
    ListenerPath& _path;
    const bool _entered;
};
}

KnobHolder::NewListenerPath::NewListenerPath()
{
    _saved.swap(tRefreshPath);
}

KnobHolder::NewListenerPath::~NewListenerPath()
{
    tRefreshPath.swap(_saved);
}

void
KnobHelper::refreshListenersAfterValueChange(ViewSpec view,
                                             ValueChangedReasonEnum reason,
                                             int dimension)
{
    // its listeners are being refreshed already, on this thread: the walk has come back to it (ListenerPath)
    const ListenerPathStep step(tRefreshPath, this, dimension);
    if ( !step.entered() ) {
        return;
    }

    ListenerDimsMap listeners;

    getListeners(listeners);

    if ( listeners.empty() ) {
        return;
    }

    double time = getCurrentTime();
    for (ListenerDimsMap::iterator it = listeners.begin(); it != listeners.end(); ++it) {
        // kept alive while it is used (its callbacks may run Python), as in clearListenersExpressionsResults()
        const KnobIPtr slave = it->first.lock();
        KnobHelper* slaveKnob = dynamic_cast<KnobHelper*>( slave.get() );
        if (!slaveKnob) {
            continue;
        }


        std::set<int> dimensionsToEvaluate;
        for (std::size_t i = 0; i < it->second.size(); ++i) {
            if ( it->second[i].isListening && ( (it->second[i].targetDim == dimension) || (it->second[i].targetDim == -1) || (dimension == -1) ) ) {
                dimensionsToEvaluate.insert(i);
                if (!it->second[i].isExpr) {
                    ///We still want to clone the master's dimension because otherwise we couldn't edit the curve e.g in the curve editor
                    ///For example we use it for roto knobs where selected beziers have their knobs slaved to the gui knobs
                    slaveKnob->clone(this, i, it->second[i].targetDim);
                }
            }
        }

        if ( dimensionsToEvaluate.empty() ) {
            continue;
        }

        int dimChanged;
        if (dimensionsToEvaluate.size() > 1) {
            dimChanged = -1;
        } else {
            dimChanged = *dimensionsToEvaluate.begin();
        }

        for (int i = 0; i < slaveKnob->getDimension(); ++i) {
            slaveKnob->clearExpressionsResults(i);
        }


        slaveKnob->evaluateValueChangeInternal(dimChanged, time, view, eValueChangedReasonSlaveRefresh, reason);

        //call recursively
        if ( !slaveKnob->isListenersNotificationBlocked() ) {
            slaveKnob->refreshListenersAfterValueChange(view, reason, dimChanged);
        }
    } // for all listeners
} // KnobHelper::refreshListenersAfterValueChange

void
KnobHelper::clearListenersExpressionsResults(int dimension)
{
    // as in refreshListenersAfterValueChange()
    const ListenerPathStep step(tClearPath, this, dimension);
    if ( !step.entered() ) {
        return;
    }

    ListenerDimsMap listeners;

    getListeners(listeners);
    for (ListenerDimsMap::iterator it = listeners.begin(); it != listeners.end(); ++it) {
        // this runs on another thread than the main one, which may delete the listener meanwhile: keep it alive
        KnobIPtr slave = it->first.lock();
        KnobHelper* slaveKnob = dynamic_cast<KnobHelper*>( slave.get() );
        if (!slaveKnob) {
            continue;
        }
        // the dimensions of the listener that refreshListenersAfterValueChange() would refresh
        std::set<int> dimensionsToEvaluate;
        for (std::size_t i = 0; i < it->second.size(); ++i) {
            if ( it->second[i].isListening && ( (it->second[i].targetDim == dimension) || (it->second[i].targetDim == -1) || (dimension == -1) ) ) {
                dimensionsToEvaluate.insert(i);
            }
        }
        if ( dimensionsToEvaluate.empty() ) {
            continue;
        }
        for (int i = 0; i < slaveKnob->getDimension(); ++i) {
            slaveKnob->clearExpressionsResults(i);
        }
        if ( !slaveKnob->isListenersNotificationBlocked() ) {
            slaveKnob->clearListenersExpressionsResults( (dimensionsToEvaluate.size() > 1) ? -1 : *dimensionsToEvaluate.begin() );
        }
    }
}

// A parameter that only shows the expression of the selected Roto item (KnobI::areExpressionsShownOnly()) gives it to
// the items, which evaluate it with themselves (thisItem), and to the node's parameters that show it too: not to a
// parameter of another node that follows it (slaveTo(), unSlave()), which would evaluate it with itself, instead of
// the value that it follows.
bool
KnobHelper::takesExpressionsOf(const KnobI& other) const
{
    return !other.areExpressionsShownOnly() || _imp->expressionsShownOnly || (getExpressionItem() != NULL);
}

void
KnobHelper::cloneExpressions(KnobI* other,
                             int dimension,
                             int otherDimension)
{
    assert( (int)_imp->expressions.size() == getDimension() );
    assert( (dimension == otherDimension) || (dimension != -1) );
    if ( _imp->clonesNoExpressions || !takesExpressionsOf(*other) ) {
        return; // see setClonesNoExpressions()
    }
    if ( !getExpressionHolder() ) {
        return; // no expression without an expression holder (see setExpressionInternal())
    }
    // The results of a Roto item's expression are its own (thisItem, thisParam): not those of the node's parameter
    // that it follows while the item is selected
    const bool sameContext = getExpressionItem() == other->getExpressionItem();
    try {
        if (dimension == -1) {
            int dims = std::min( getDimension(), other->getDimension() );
            for (int i = 0; i < dims; ++i) {
                std::string expr = other->getExpression(i);
                bool hasRet = other->isExpressionUsingRetVariable(i);
                if ( !expr.empty() ) {
                    setExpression(i, expr, hasRet, false);
                    if (sameContext) {
                        cloneExpressionsResults(other, i, i);
                    }
                }
            }
        } else {
            if (otherDimension == -1) {
                otherDimension = dimension;
            }
            assert( dimension >= 0 && dimension < getDimension() &&
                    otherDimension >= 0 && otherDimension < other->getDimension() );
            std::string expr = other->getExpression(otherDimension);
            bool hasRet = other->isExpressionUsingRetVariable(otherDimension);
            if ( !expr.empty() ) {
                setExpression(dimension, expr, hasRet, false);
                if (sameContext) {
                    cloneExpressionsResults(other, dimension, otherDimension);
                }
            }
        }
    } catch (...) {
        ///ignore errors
    }
}

bool
KnobHelper::cloneExpressionsAndCheckIfChanged(KnobI* other,
                                              int dimension,
                                              int otherDimension)
{
    assert( (int)_imp->expressions.size() == getDimension() );
    assert( (dimension == otherDimension) || (dimension != -1) );
    assert(other);
    bool ret = false;
    if ( _imp->clonesNoExpressions || !takesExpressionsOf(*other) ) {
        return false; // see setClonesNoExpressions()
    }
    if ( !getExpressionHolder() ) {
        return ret; // no expression without an expression holder (see setExpressionInternal())
    }
    // The results of a Roto item's expression are its own (thisItem, thisParam): not those of the node's parameter
    // that it follows while the item is selected
    const bool sameContext = getExpressionItem() == other->getExpressionItem();
    try {
        int dims = std::min( getDimension(), other->getDimension() );
        for (int i = 0; i < dims; ++i) {
            if ( (i == dimension) || (dimension == -1) ) {
                std::string expr = other->getExpression(i);
                bool hasRet = other->isExpressionUsingRetVariable(i);
                if ( !expr.empty() && ( (expr != _imp->expressions[i].originalExpression) || (hasRet != _imp->expressions[i].hasRet) ) ) {
                    setExpression(i, expr, hasRet, false);
                    if (sameContext) {
                        cloneExpressionsResults(other, i, otherDimension);
                    }
                    ret = true;
                }
            }
        }
    } catch (...) {
        ///ignore errors
    }

    return ret;
}

void
KnobHelper::cloneOneCurve(KnobI* other,
                          double offset,
                          const RangeD* range,
                          int dimension,
                          int otherDimension)
{
    assert( dimension >= 0 && dimension < getDimension() &&
            otherDimension >= 0 && otherDimension < other->getDimension() );
    // the offset also applies without a range
    const bool plainClone = !range && (offset == 0.);
    CurvePtr thisCurve = getCurve(ViewIdx(0), dimension, true);
    CurvePtr otherCurve = other->getCurve(ViewIdx(0), otherDimension, true);
    if (thisCurve && otherCurve) {
        if (plainClone) {
            thisCurve->clone(*otherCurve);
        } else {
            thisCurve->clone(*otherCurve, offset, range);
        }
    }
    // the knobs' own GUI curves, as for the curves above: a slave's getGuiCurve() is its master's, so a selected Roto
    // shape cloned into the Roto node's parameter would give it the node's former GUI curve (#3142)
    CurvePtr guiCurve = getGuiCurve(ViewIdx(0), dimension, true);
    CurvePtr otherGuiCurve = other->getGuiCurve(ViewIdx(0), otherDimension, true);
    if (guiCurve) {
        if (otherGuiCurve) {
            if (plainClone) {
                guiCurve->clone(*otherGuiCurve);
            } else {
                guiCurve->clone(*otherGuiCurve, offset, range);
            }
        } else {
            if (otherCurve) {
                if (plainClone) {
                    guiCurve->clone(*otherCurve);
                } else {
                    guiCurve->clone(*otherCurve, offset, range);
                }
            }
        }
    }
    checkAnimationLevel(ViewIdx(0), dimension);
}

void
KnobHelper::cloneCurves(KnobI* other,
                        double offset,
                        const RangeD* range,
                        int dimension,
                        int otherDimension)
{
    assert( (dimension == otherDimension) || (dimension != -1) );
    assert(other);
    if (dimension == -1) {
        int dimMin = std::min( getDimension(), other->getDimension() );
        // all the dimensions as one, for readDimensionsAsOne()
        MultiDimensionWriteScope mark(this);
        for (int i = 0; i < dimMin; ++i) {
            cloneOneCurve(other, offset, range, i, i);
        }
    } else {
        if (otherDimension == -1) {
            otherDimension = dimension;
        }
        cloneOneCurve(other, offset, range, dimension, otherDimension);
    }
}

bool
KnobHelper::cloneOneCurveAndCheckIfChanged(KnobI* other,
                                           bool updateGui,
                                           int dimension,
                                           int otherDimension)
{
    assert( dimension >= 0 && dimension < getDimension() &&
            otherDimension >= 0 && otherDimension < other->getDimension() );
    bool cloningCurveChanged = false;
    CurvePtr thisCurve = getCurve(ViewIdx(0), dimension, true);
    CurvePtr otherCurve = other->getCurve(ViewIdx(0), otherDimension, true);
    KeyFrameSet oldKeys;
    if (thisCurve && otherCurve) {
        if (updateGui) {
            oldKeys = thisCurve->getKeyFrames_mt_safe();
        }
        cloningCurveChanged |= thisCurve->cloneAndCheckIfChanged(*otherCurve);
    }

    // the knobs' own GUI curves (see cloneOneCurve())
    CurvePtr guiCurve = getGuiCurve(ViewIdx(0), dimension, true);
    CurvePtr otherGuiCurve = other->getGuiCurve(ViewIdx(0), otherDimension, true);
    if (guiCurve) {
        if (otherGuiCurve) {
            cloningCurveChanged |= guiCurve->cloneAndCheckIfChanged(*otherGuiCurve);
        } else if (otherCurve) {
            cloningCurveChanged |= guiCurve->cloneAndCheckIfChanged(*otherCurve);
        }
    }

    if (updateGui && cloningCurveChanged) {
        // Indicate that old keyframes are removed

        std::list<double> oldKeysList;
        for (KeyFrameSet::iterator it = oldKeys.begin(); it != oldKeys.end(); ++it) {
            oldKeysList.push_back( it->getTime() );
        }
        if ( !oldKeysList.empty() && _signalSlotHandler) {
            _signalSlotHandler->s_multipleKeyFramesRemoved(oldKeysList, ViewSpec::all(), dimension, (int)eValueChangedReasonNatronInternalEdited);
        }

        // Indicate new keyframes

        std::list<double> keysList;
        KeyFrameSet keys;
        if (thisCurve) {
            keys = thisCurve->getKeyFrames_mt_safe();
        }
        for (KeyFrameSet::iterator it = keys.begin(); it != keys.end(); ++it) {
            keysList.push_back( it->getTime() );
        }
        if ( !keysList.empty() && _signalSlotHandler) {
            _signalSlotHandler->s_multipleKeyFramesSet(keysList, ViewSpec::all(), dimension, (int)eValueChangedReasonNatronInternalEdited);
        }
        checkAnimationLevel(ViewIdx(0), dimension);
    } else if (!updateGui) {
        checkAnimationLevel(ViewIdx(0), dimension);
    }

    return cloningCurveChanged;
} // KnobHelper::cloneOneCurveAndCheckIfChanged

bool
KnobHelper::cloneCurvesAndCheckIfChanged(KnobI* other,
                                         bool updateGui,
                                         int dimension,
                                         int otherDimension)
{
    assert( (dimension == otherDimension) || (dimension != -1) );
    assert(other);
    assert( (dimension == otherDimension) || (dimension != -1) );
    assert(other);
    bool hasChanged = false;
    if (dimension == -1) {
        int dimMin = std::min( getDimension(), other->getDimension() );
        for (int i = 0; i < dimMin; ++i) {
            hasChanged |= cloneOneCurveAndCheckIfChanged(other, updateGui, i, i);
        }
    } else {
        if (otherDimension == -1) {
            otherDimension = dimension;
        }
        assert( dimension >= 0 && dimension < getDimension() &&
                otherDimension >= 0 && otherDimension < other->getDimension() );
        hasChanged |= cloneOneCurveAndCheckIfChanged(other, updateGui, dimension, otherDimension);
    }

    return hasChanged;
}

//The knob in parameter will "listen" to this knob. Hence this knob is a dependency of the knob in parameter.
void
KnobHelper::addListener(const bool isExpression,
                        const int listenerDimension,
                        const int listenedToDimension,
                        const KnobIPtr& listener)
{
    assert( listenedToDimension == -1 || (listenedToDimension >= 0 && listenedToDimension < _imp->dimension) );
    KnobHelper* listenerIsHelper = dynamic_cast<KnobHelper*>( listener.get() );
    assert(listenerIsHelper);
    if (!listenerIsHelper) {
        return;
    }
    KnobIPtr thisShared = shared_from_this();
    if (listenerIsHelper->_signalSlotHandler && _signalSlotHandler) {
        //Notify the holder one of its knob is now slaved
        if ( listenerIsHelper->getHolder() ) {
            listenerIsHelper->getHolder()->onKnobSlaved(listener, thisShared, listenerDimension, true );
        }
    }

    // If this knob is already a dependency of the knob, add it to its dimension vector
    {
        QWriteLocker l(&_imp->mastersMutex);
        ListenerDimsMap::iterator foundListening = _imp->listeners.find(listener);
        if ( foundListening != _imp->listeners.end() ) {
            foundListening->second[listenerDimension].isListening = true;
            foundListening->second[listenerDimension].isExpr = isExpression;
            foundListening->second[listenerDimension].targetDim = listenedToDimension;
        } else {
            std::vector<ListenerDim>& dims = _imp->listeners[listener];
            dims.resize( listener->getDimension() );
            dims[listenerDimension].isListening = true;
            dims[listenerDimension].isExpr = isExpression;
            dims[listenerDimension].targetDim = listenedToDimension;
        }
    }

    if (isExpression) {
        // made before expressionMutex: no shared_ptr is made, or released, under it (see removeListener())
        std::pair<KnobIWPtr, int> dependency(thisShared, listenedToDimension);
        std::lock_guard<std::mutex> k(listenerIsHelper->_imp->expressionMutex);
        assert(listenerDimension >= 0 && listenerDimension < listenerIsHelper->_imp->dimension);
        listenerIsHelper->_imp->expressions[listenerDimension].dependencies.push_back( std::move(dependency) );
        listenerIsHelper->_imp->mayReadOtherParameters.store(true);
        // a parameter of a Roto item: its node walks the items (KnobHolder::getAllExpressionDependenciesRecursive())
        if ( const RotoContextPtr context = listenerIsHelper->_imp->expressionContext.lock() ) {
            context->onItemKnobMayReadOtherParameters();
        } else if ( KnobHolder * holder = listenerIsHelper->getHolder() ) {
            holder->onKnobMayReadOtherParameters();
        }
    }
}

void
KnobHelper::removeListener(KnobI* listener,
                           int listenerDimension)
{
    KnobHelper* listenerHelper = dynamic_cast<KnobHelper*>(listener);

    assert(listenerHelper);
    Q_UNUSED(listenerHelper);

    // found by owner (the map is ordered by owner_less): a shared_ptr from lock() that held the last reference would
    // release the listener, and the function of its expression with the GIL, under mastersMutex. The listener is
    // alive (its callers hold it), so its entry can't be expired.
    const std::weak_ptr<KnobI> listenerWeak = listener->weak_from_this();
    QWriteLocker l(&_imp->mastersMutex);
    ListenerDimsMap::iterator it = _imp->listeners.find(listenerWeak);
    if ( it == _imp->listeners.end() ) {
        return;
    }
    assert( listenerDimension >= 0 && listenerDimension < (int)it->second.size() );
    it->second[listenerDimension].isListening = false;

    bool hasDimensionListening = false;
    for (std::size_t i = 0; i < it->second.size(); ++i) {
        if (it->second[i].isListening) {
            hasDimensionListening = true;
            break;
        }
    }
    if (!hasDimensionListening) {
        _imp->listeners.erase(it);
    }
}

void
KnobHelper::getListeners(KnobI::ListenerDimsMap & listeners) const
{
    QReadLocker l(&_imp->mastersMutex);

    listeners = _imp->listeners;
}

namespace {
bool
listenedToByDiskRender(const KnobI* knob,
                       std::set<const KnobI*>* visited)
{
    if ( !visited->insert(knob).second ) {
        return false;
    }
    KnobI::ListenerDimsMap listeners;
    knob->getListeners(listeners);
    for (KnobI::ListenerDimsMap::const_iterator it = listeners.begin(); it != listeners.end(); ++it) {
        bool listening = false;
        for (const KnobI::ListenerDim& dim : it->second) {
            listening |= dim.isListening;
        }
        const KnobIPtr listener = it->first.lock();
        if (!listening || !listener) {
            continue;
        }
        const KnobHolder* holder = listener->getHolder();
        if ( ( holder && holder->isDiskRenderInProgress() ) || listenedToByDiskRender(listener.get(), visited) ) {
            return true;
        }
    }

    return false;
}

// The parameters of holdForDiskRender(), with the number of holds of each (the sets and dequeues that found it held:
// any change keeps the entry, takeKnobsHeldForDiskRender()). The weak pointers are compared by owner and locked outside
// the mutex, so that no knob is destroyed (its last shared pointer released) while it is held (CP.22)
struct KnobHeldForDiskRender
{
    KnobIWPtr knob;
    unsigned holds;
};

std::mutex knobsHeldForDiskRenderMutex;
std::vector<KnobHeldForDiskRender> knobsHeldForDiskRender;
// The renders to disk in progress
std::atomic<int> diskRendersInProgress(0);

bool
sameKnob(const KnobIWPtr& a,
         const KnobIWPtr& b)
{
    return !a.owner_before(b) && !b.owner_before(a);
}
} // anonymous namespace

// static
void
KnobHelper::countDiskRender(bool started)
{
    diskRendersInProgress += started ? 1 : -1;
    assert(diskRendersInProgress >= 0);
}

bool
KnobHelper::isListenedToByDiskRender() const
{
    if (diskRendersInProgress == 0) {
        return false;
    }
    std::set<const KnobI*> visited;

    return listenedToByDiskRender(this, &visited);
}

bool
KnobHelper::holdForDiskRender()
{
    if ( !isListenedToByDiskRender() ) {
        return false;
    }
    const KnobIWPtr self = shared_from_this();
    std::lock_guard<std::mutex> l(knobsHeldForDiskRenderMutex);
    for (KnobHeldForDiskRender& held : knobsHeldForDiskRender) {
        if ( sameKnob(held.knob, self) ) {
            ++held.holds;

            return true;
        }
    }
    knobsHeldForDiskRender.push_back( KnobHeldForDiskRender{self, 1} );

    return true;
}

// static
bool
KnobHelper::hasKnobsHeldForDiskRender()
{
    std::lock_guard<std::mutex> l(knobsHeldForDiskRenderMutex);

    return !knobsHeldForDiskRender.empty();
}

// static
std::vector<KnobIPtr>
KnobHelper::takeKnobsHeldForDiskRender()
{
    std::vector<KnobHeldForDiskRender> held;
    {
        std::lock_guard<std::mutex> l(knobsHeldForDiskRenderMutex);
        held = knobsHeldForDiskRender;
    }
    // gone, or no longer listened to by a render to disk, with the knob (null when gone)
    std::vector<std::pair<KnobHeldForDiskRender, KnobIPtr> > done;
    for (const KnobHeldForDiskRender& entry : held) {
        KnobIPtr knob = entry.knob.lock();
        const KnobHelper* helper = dynamic_cast<const KnobHelper*>( knob.get() );
        if ( helper && helper->isListenedToByDiskRender() ) {
            continue;
        }
        if (!helper) {
            knob.reset();
        }
        done.push_back( std::make_pair(entry, knob) );
    }
    std::vector<KnobIPtr> knobs;
    {
        std::lock_guard<std::mutex> l(knobsHeldForDiskRenderMutex);
        for (const std::pair<KnobHeldForDiskRender, KnobIPtr>& d : done) {
            std::vector<KnobHeldForDiskRender>::iterator it = std::find_if( knobsHeldForDiskRender.begin(), knobsHeldForDiskRender.end(), [&d](const KnobHeldForDiskRender & k) {
                return sameKnob(k.knob, d.first.knob);
            } );
            // A value held since the copy above was held for a render to disk that started meanwhile: the entry stays,
            // for the end of that render, and so do its values
            if ( ( it == knobsHeldForDiskRender.end() ) || (it->holds != d.first.holds) ) {
                continue;
            }
            knobsHeldForDiskRender.erase(it);
            if (d.second) {
                knobs.push_back(d.second);
            }
        }
    }

    return knobs;
}

double
KnobHelper::getCurrentTime() const
{
    KnobHolder* holder = getHolder();

    bool hasExpression = false;
    for (int i = 0; !holder && _imp->expressionItem.load() && !hasExpression && i < getDimension(); ++i) {
        hasExpression = !getExpression(i).empty();
    }
    if (hasExpression) {
        // A parameter of a Roto item with an expression, read without a time: at the timeline's frame, also in a
        // render. The items' tree (RotoDrawableItem::refreshNodesConnections()), which the frames share, is chosen
        // from their parameters at that frame, and a render must read the same ones; the render code reads the
        // per-frame values at its time. Without an expression, at frame 0, as in Natron 2.5, whose projects render
        // the same (an item's parameter had no holder).
        holder = getExpressionHolder();
        const AppInstancePtr app = holder ? holder->getApp() : AppInstancePtr();
        const TimeLinePtr timeline = app ? app->getTimeLine() : TimeLinePtr();

        return timeline ? timeline->currentFrame() : 0;
    }

    return holder && holder->getApp() ? holder->getCurrentTime() : 0;
}

ViewIdx
KnobHelper::getCurrentView() const
{
    // a parameter of a Roto item: the view of its node (of the render, on a render thread)
    KnobHolder* holder = getExpressionHolder();

    return ( holder && holder->getApp() ) ? holder->getCurrentView() : ViewIdx(0);
}

std::optional<KnobHelper::ExpressionResultKey>
KnobHelper::getExpressionResultKey(double time,
                                   ViewIdx view) const
{
    const EffectInstance* effect = dynamic_cast<const EffectInstance*>( getExpressionHolder() );
    AppInstancePtr app = effect ? effect->getApp() : AppInstancePtr();

    if (!app) {
        return std::nullopt;
    }

    ExpressionResultKey key;
    key.time = time;
    key.view = view;
    key.holderTime = effect->getCurrentTime();
    key.holderView = effect->getCurrentView();
    // The other nodes of the render have the same render args (ParallelRenderArgsSetter), and get() reads them at
    // that time and view (EffectInstance::getCurrentTime()); outside a render, at the timeline's frame and view 0
    // (see ExpressionResultKey for the exceptions).
    ParallelRenderArgsPtr renderArgs = effect->getParallelRenderArgsTLS();
    if (renderArgs) {
        key.renderTime = renderArgs->time;
        key.renderView = renderArgs->view;
    } else {
        key.renderTime = app->getTimeLine()->currentFrame();
        key.renderView = ViewIdx(0);
        if (time != key.renderTime) {
            return std::nullopt;
        }
    }

    return key;
}

double
KnobHelper::random(double min,
                   double max,
                   double time,
                   unsigned int seed) const
{
    randomSeed(time, seed);

    return random(min, max);
}

double
KnobHelper::random(double min,
                   double max) const
{
    QMutexLocker k(&_imp->lastRandomHashMutex);

    _imp->lastRandomHash = hashFunction(_imp->lastRandomHash);

    return ( (double)_imp->lastRandomHash / (double)0x100000000LL ) * (max - min)  + min;
}

int
KnobHelper::randomInt(int min,
                      int max,
                      double time,
                      unsigned int seed) const
{
    randomSeed(time, seed);

    return randomInt(min, max);
}

int
KnobHelper::randomInt(int min,
                      int max) const
{
    return (int)random( (double)min, (double)max );
}

void
KnobHelper::randomSeed(double time,
                       unsigned int seed) const
{
    U64 hash = 0;
    KnobHolder* holder = getExpressionHolder();

    if (holder) {
        EffectInstance* effect = dynamic_cast<EffectInstance*>(holder);
        if (effect) {
            hash = effect->getHash();
        }
    }
    U32 hash32 = (U32)hash;
    hash32 += seed;

    // the bits of the time as a float: with memcpy, not a union, which would be undefined behaviour in C++ (#1721)
    const float timeF = (float)time;
    U32 timeBits;
    static_assert(sizeof(timeBits) == sizeof(timeF), "float is not 32 bits");
    std::memcpy( &timeBits, &timeF, sizeof(timeBits) );
    hash32 += timeBits;

    QMutexLocker k(&_imp->lastRandomHashMutex);
    _imp->lastRandomHash = hash32;
}

bool
KnobHelper::hasModifications() const
{
    QMutexLocker k(&_imp->hasModificationsMutex);

    for (int i = 0; i < _imp->dimension; ++i) {
        if (_imp->hasModifications[i]) {
            return true;
        }
    }

    return false;
}

bool
KnobHelper::hasModificationsForSerialization() const
{
    bool enabledChanged = false;
    bool defValueChanged = false;
    for (int i = 0; i < getDimension(); ++i) {
        if ( isEnabled(i) != isDefaultEnabled(i) ) {
            enabledChanged = true;
        }
        if (hasDefaultValueChanged(i)) {
            defValueChanged = true;
        }
    }

    // The visible state of a project parameter is Natron's, not project data: not a change to save, and
    // KnobSerialization saves the default one (a menu's load restores the saved state, KnobChoice::choiceRestoration(),
    // which is then the default; the other parameters' loads copy the values only, Knob<T>::clone()). E.g. "Natron 2.5
    // Alpha to Color", shown in a project that comes from Natron 2.5 (ProjectPrivate::showNatron25AlphaToColorIfOn()), is
    // saved only while it is on (#2792).
    const KnobHolder* holder = getHolder();
    const bool secretChanged = ( getIsSecret() != getDefaultIsSecret() ) && !( holder && holder->isProject() );

    // a value set during a render, which waits for its end (dequeueValuesSet()): a save writes the value that the
    // parameter will have (Knob::getValueWithQueuedSets()), also when it changes the default value (#3143)
    return hasModifications() || hasQueuedValues() || secretChanged || enabledChanged || defValueChanged;
}

bool
KnobHelper::hasModifications(int dimension) const
{
    checkDimension(dimension, "KnobHelper::hasModifications");
    QMutexLocker k(&_imp->hasModificationsMutex);

    return _imp->hasModifications[dimension];
}

bool
KnobHelper::setHasModifications(int dimension,
                                bool value,
                                bool lock)
{
    assert(dimension >= 0 && dimension < _imp->dimension);
    bool ret;
    if (lock) {
        QMutexLocker k(&_imp->hasModificationsMutex);
        ret = _imp->hasModifications[dimension] != value;
        _imp->hasModifications[dimension] = value;
    } else {
        assert( !_imp->hasModificationsMutex.tryLock() );
        ret = _imp->hasModifications[dimension] != value;
        _imp->hasModifications[dimension] = value;
    }

    return ret;
}

void
KnobHolder::getUserPages(std::list<KnobPage*>& userPages) const {
    const KnobsVec& knobs = getKnobs();

    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        if ( (*it)->isUserKnob() ) {
            KnobPage* isPage = dynamic_cast<KnobPage*>( it->get() );
            if (isPage) {
                userPages.push_back(isPage);
            }
        }
    }
}

KnobIPtr
KnobHelper::createDuplicateOnHolder(KnobHolder* otherHolder,
                                    const KnobPagePtr& page,
                                    const KnobGroupPtr& group,
                                    int indexInParent,
                                    bool makeAlias,
                                    const std::string& newScriptName,
                                    const std::string& newLabel,
                                    const std::string& newToolTip,
                                    bool refreshParams,
                                    bool isUserKnob)
{
    ///find-out to which node that master knob belongs to
    if ( !otherHolder || !getHolder()->getApp() ) {
        return KnobIPtr();
    }

    KnobHolder* holder = getHolder();
    EffectInstance* otherIsEffect = dynamic_cast<EffectInstance*>(otherHolder);
    EffectInstance* isEffect = dynamic_cast<EffectInstance*>(holder);
    KnobBool* isBool = dynamic_cast<KnobBool*>(this);
    KnobInt* isInt = dynamic_cast<KnobInt*>(this);
    KnobDouble* isDbl = dynamic_cast<KnobDouble*>(this);
    KnobChoice* isChoice = dynamic_cast<KnobChoice*>(this);
    KnobColor* isColor = dynamic_cast<KnobColor*>(this);
    KnobString* isString = dynamic_cast<KnobString*>(this);
    KnobFile* isFile = dynamic_cast<KnobFile*>(this);
    KnobOutputFile* isOutputFile = dynamic_cast<KnobOutputFile*>(this);
    KnobPath* isPath = dynamic_cast<KnobPath*>(this);
    KnobGroup* isGrp = dynamic_cast<KnobGroup*>(this);
    KnobPage* isPage = dynamic_cast<KnobPage*>(this);
    KnobButton* isBtn = dynamic_cast<KnobButton*>(this);
    KnobParametric* isParametric = dynamic_cast<KnobParametric*>(this);


    //Ensure there is a user page
    KnobPagePtr destPage;
    if (page) {
        destPage = page;
    } else {
        if (otherIsEffect) {
            std::list<KnobPage*> userPages;
            otherIsEffect->getUserPages(userPages);
            if (userPages.empty()) {
                destPage = otherIsEffect->getOrCreateUserPageKnob();
            } else {
                destPage = std::dynamic_pointer_cast<KnobPage>(userPages.front()->shared_from_this());
            }

        }
    }

    // create*Knob() returns NULL if otherHolder has a parameter with that name of another type or with fewer
    // dimensions, and reports why in the Script Editor and the error log (#1787)
    KnobIPtr output;
    if (isBool) {
        KnobBoolPtr newKnob = otherHolder->createBoolKnob(newScriptName, newLabel, isUserKnob);
        output = newKnob;
    } else if (isInt) {
        KnobIntPtr newKnob = otherHolder->createIntKnob(newScriptName, newLabel, getDimension(), isUserKnob);
        if (!newKnob) {
            return KnobIPtr();
        }
        newKnob->setMinimumsAndMaximums( isInt->getMinimums(), isInt->getMaximums() );
        newKnob->setDisplayMinimumsAndMaximums( isInt->getDisplayMinimums(), isInt->getDisplayMaximums() );
        if ( isInt->isSliderDisabled() ) {
            newKnob->disableSlider();
        }
        output = newKnob;
    } else if (isDbl) {
        KnobDoublePtr newKnob = otherHolder->createDoubleKnob(newScriptName, newLabel, getDimension(), isUserKnob);
        if (!newKnob) {
            return KnobIPtr();
        }
        newKnob->setSpatial( isDbl->getIsSpatial() );
        if ( isDbl->isRectangle() ) {
            newKnob->setAsRectangle();
        }
        // the normalisation of the values and of the default values (cloneDefaultValues(), below, copies them as they
        // are stored), so that a reset gives the same value as the param's (a param of a deprecated OpenFX Normalised
        // type, or a default in normalised coordinates): a copy on a group, which a project saves with it, and the
        // Tracker's copies of its Transform and CornerPin knobs (#3160)
        newKnob->setDefaultValuesAreNormalized( isDbl->getDefaultValuesAreNormalized() );
        for (int i = 0; i < getDimension(); ++i) {
            newKnob->setValueIsNormalized( i, isDbl->getValueIsNormalized(i) );
            newKnob->setDefaultValueAxis( i, isDbl->getDefaultValueAxis(i) );
        }
        if ( isDbl->isSliderDisabled() ) {
            newKnob->disableSlider();
        }
        newKnob->setMinimumsAndMaximums( isDbl->getMinimums(), isDbl->getMaximums() );
        newKnob->setDisplayMinimumsAndMaximums( isDbl->getDisplayMinimums(), isDbl->getDisplayMaximums() );
        output = newKnob;
    } else if (isChoice) {
        // a view pair has two dimensions (the alias needs the same dimensions, setKnobAsAliasOfThis())
        KnobChoicePtr newKnob = otherHolder->createChoiceKnob(newScriptName, newLabel, isUserKnob, getDimension());
        if (!newKnob) {
            return KnobIPtr();
        }
        if (!makeAlias) {
            newKnob->populateChoices( isChoice->getEntries_mt_safe(), isChoice->getExplicitDisplayOrder_mt_safe() );
        }
        // e.g. a StrChoice param exported to a group: found again by exact ID (the mode is not saved with user
        // knobs, so a reloaded group uses the default matching)
        newKnob->setOptionRestoration( isChoice->getOptionRestoration() );
        output = newKnob;
    } else if (isColor) {
        KnobColorPtr newKnob = otherHolder->createColorKnob(newScriptName, newLabel, getDimension(), isUserKnob);
        if (!newKnob) {
            return KnobIPtr();
        }
        newKnob->setMinimumsAndMaximums( isColor->getMinimums(), isColor->getMaximums() );
        newKnob->setDisplayMinimumsAndMaximums( isColor->getDisplayMinimums(), isColor->getDisplayMaximums() );
        output = newKnob;
    } else if (isString) {
        KnobStringPtr newKnob = otherHolder->createStringKnob(newScriptName, newLabel, isUserKnob);
        if (!newKnob) {
            return KnobIPtr();
        }
        if ( isString->isLabel() ) {
            newKnob->setAsLabel();
        }
        if ( isString->isCustomKnob() ) {
            newKnob->setAsCustom();
        }
        if ( isString->isMultiLine() ) {
            newKnob->setAsMultiLine();
        }
        if ( isString->usesRichText() ) {
            newKnob->setUsesRichText(true);
        }
        output = newKnob;
    } else if (isFile) {
        KnobFilePtr newKnob = otherHolder->createFileKnob(newScriptName, newLabel, isUserKnob);
        if (!newKnob) {
            return KnobIPtr();
        }
        if ( isFile->isInputImageFile() ) {
            newKnob->setAsInputImage();
        }
        output = newKnob;
    } else if (isOutputFile) {
        KnobOutputFilePtr newKnob = otherHolder->createOuptutFileKnob(newScriptName, newLabel, isUserKnob);
        if (!newKnob) {
            return KnobIPtr();
        }
        if ( isOutputFile->isOutputImageFile() ) {
            newKnob->setAsOutputImageFile();
        }
        output = newKnob;
    } else if (isPath) {
        KnobPathPtr newKnob = otherHolder->createPathKnob(newScriptName, newLabel, isUserKnob);
        if (!newKnob) {
            return KnobIPtr();
        }
        if ( isPath->isMultiPath() ) {
            newKnob->setMultiPath(true);
        }
        output = newKnob;
    } else if (isGrp) {
        KnobGroupPtr newKnob = otherHolder->createGroupKnob(newScriptName, newLabel, isUserKnob);
        if (!newKnob) {
            return KnobIPtr();
        }
        if ( isGrp->isTab() ) {
            newKnob->setAsTab();
        }
        output = newKnob;
    } else if (isPage) {
        KnobPagePtr newKnob = otherHolder->createPageKnob(newScriptName, newLabel, isUserKnob);
        output = newKnob;
    } else if (isBtn) {
        KnobButtonPtr newKnob = otherHolder->createButtonKnob(newScriptName, newLabel, isUserKnob);
        output = newKnob;
    } else if (isParametric) {
        KnobParametricPtr newKnob = otherHolder->createParametricKnob(newScriptName, newLabel, isParametric->getDimension(), isUserKnob);
        if (!newKnob) {
            return KnobIPtr();
        }
        output = newKnob;
        newKnob->setMinimumsAndMaximums( isParametric->getMinimums(), isParametric->getMaximums() );
        newKnob->setDisplayMinimumsAndMaximums( isParametric->getDisplayMinimums(), isParametric->getDisplayMaximums() );
    }
    if (!output) {
        return KnobIPtr();
    }
    for (int i = 0; i < getDimension(); ++i) {
        output->setDimensionName( i, getDimensionName(i) );
    }
    // the name the duplicate was created with (createXKnob() above), kept as in Natron 2.5 when it is another Python
    // attribute of the node: the Tracker makes its duplicates while its node is created
    output->setName(newScriptName);
    output->cloneDefaultValues(this);
    output->clone(this);
    if ( canAnimate() ) {
        output->setAnimationEnabled( isAnimationEnabled() );
    }
    KeyframeTypeEnum interp;
    if ( getDefaultKeyFrameInterpolation(&interp) ) {
        output->setDefaultKeyFrameInterpolation(interp);
    }
    output->setEvaluateOnChange( getEvaluateOnChange() );
    output->setHintToolTip(newToolTip);
    output->setAddNewLine(true);
    if (group) {
        if (indexInParent == -1) {
            group->addKnob(output);
        } else {
            group->insertKnob(indexInParent, output);
        }
    } else if (destPage) {
        if (indexInParent == -1) {
            destPage->addKnob(output);
        } else {
            destPage->insertKnob(indexInParent, output);
        }
    }
    if (isUserKnob && otherIsEffect) {
        otherIsEffect->getNode()->declarePythonFields();
    }
    if (!makeAlias && otherIsEffect && isEffect) {
        NodeCollectionPtr collec;
        collec = isEffect->getNode()->getGroup();

        NodeGroup* isCollecGroup = dynamic_cast<NodeGroup*>( collec.get() );
        std::stringstream ss;
        if (isCollecGroup) {
            ss << NATRON_PYTHON_NAMESPACE::pythonGetAttr("thisGroup", newScriptName);
        } else {
            ss << NATRON_PYTHON_NAMESPACE::pythonGetAttr("app." + otherIsEffect->getNode()->getFullyQualifiedName(), newScriptName);
        }
        // get(frame), not get(): get() returns the value at the current time, so a link
        // to an animated parameter would not be animated (#1336)
        if ( (output->getDimension() > 1) && dynamic_cast<KnobChoice * >( output.get() ) ) {
            // ChoiceParam.get() returns the value of the first dimension only (a view pair has two)
            ss << ".getValueAtTime(frame, dimension)";
        } else if (output->getDimension() > 1) {
            ss << ".get(frame)[dimension]";
        } else {
            ss << ".get(frame)";
        }

        try {
            std::string script = ss.str();
            for (int i = 0; i < getDimension(); ++i) {
                clearExpression(i, true);
                setExpression(i, script, false, false);
            }
        } catch (...) {
        }
    } else {
        setKnobAsAliasOfThis(output, true);
    }
    if (refreshParams) {
        otherHolder->recreateUserKnobs(true);
    }

    return output;
} // KnobHelper::createDuplicateOnNode

// How an expression of a parameter of target names the node source, with the shortest name that its scope
// resolves (see the scope of an expression in Documentation/source/devel/paramExpressions.rst): thisNode for
// target itself, thisGroup for the group that contains target, the path from the group of target for a node
// in that group or in a group inside it (Blur1, Group1.Blur1), else (or without a target node) its path from
// the project of the instance that evaluates the expression (thisApp.Group1.Blur1), the only way to reach a node
// outside the scope of target. Not app1.Group1.Blur1, which reads app1 when the project is in another instance.
static std::string
expressionNodePrefix(const NodePtr& source,
                     const NodePtr& target)
{
    const std::string fromProject = "thisApp." + source->getFullyQualifiedName();
    if (!target) { // e.g. a parameter of the project settings
        return fromProject;
    }
    if (source == target) {
        return "thisNode";
    }
    const NodeCollectionPtr targetGroup = target->getGroup();
    NodeGroup* isGroup = dynamic_cast<NodeGroup*>( targetGroup.get() );
    if ( isGroup && (isGroup->getNode() == source) ) {
        return "thisGroup";
    }
    // the nodes of the group of target are in its scope by their names, and a Group node has its nodes as attributes
    std::string path = source->getScriptName_mt_safe();
    NodeCollectionPtr group = source->getGroup();
    while (group && group != targetGroup) {
        NodeGroup* isParentGroup = dynamic_cast<NodeGroup*>( group.get() );
        if (!isParentGroup) {
            return fromProject; // the project is reached: source is not inside the group of target
        }
        const NodePtr groupNode = isParentGroup->getNode();
        path = groupNode->getScriptName_mt_safe() + "." + path;
        group = groupNode->getGroup();
    }

    return group ? path : fromProject;
}

// static
std::string
KnobI::getLinkExpression(const KnobIPtr& source,
                         int sourceDimension,
                         const KnobIPtr& target,
                         int targetDimension)
{
    EffectInstance* effect = dynamic_cast<EffectInstance*>( source->getHolder() );
    if ( !effect || areOfDifferentApps( source.get(), target.get() ) ) {
        return std::string();
    }
    EffectInstance* targetEffect = dynamic_cast<EffectInstance*>( target->getHolder() );
    if ( !targetEffect && !dynamic_cast<Project * >( target->getHolder() ) ) {
        // e.g. a parameter of a Python panel, or a preference: its expressions have no curve() (see
        // KnobHelperPrivate::declarePythonVariables()), or it cannot have one
        return std::string();
    }
    const NodePtr targetNode = targetEffect ? targetEffect->getNode() : NodePtr();
    std::stringstream ss;
    ss << NATRON_PYTHON_NAMESPACE::pythonGetAttr( expressionNodePrefix( effect->getNode(), targetNode ), source->getName() );
    ss << ".getValue(";
    if (source->getDimension() > 1) {
        if (sourceDimension == -1) {
            ss << "dimension";
        } else {
            ss << sourceDimension;
        }
    }
    ss << ")";
    ss << " * curve(frame,";
    if (targetDimension == -1) {
        ss << "dimension";
    } else {
        ss << targetDimension;
    }
    ss << ")";

    return ss.str();
}

// static
bool
KnobI::areOfDifferentApps(const KnobI* lhs,
                          const KnobI* rhs)
{
    const KnobHolder* lhsHolder = lhs->getHolder();
    const KnobHolder* rhsHolder = rhs->getHolder();

    if (!lhsHolder || !rhsHolder) {
        return false; // a parameter without a holder belongs to no project
    }

    // a holder without an application instance is application-global (the preferences, Settings): it only links to
    // another application-global parameter
    return lhsHolder->getApp() != rhsHolder->getApp();
}

bool
KnobI::areTypesCompatibleForSlave(KnobI* lhs,
                                  KnobI* rhs)
{
    if ( lhs->typeName() == rhs->typeName() ) {
        return true;
    }

    //These are compatible types
    KnobInt* lhsIsInt = dynamic_cast<KnobInt*>(lhs);
    KnobInt* rhsIsInt = dynamic_cast<KnobInt*>(rhs);
    KnobDouble* lhsIsDouble = dynamic_cast<KnobDouble*>(lhs);
    KnobColor* lhsIsColor = dynamic_cast<KnobColor*>(lhs);
    KnobDouble* rhsIsDouble = dynamic_cast<KnobDouble*>(rhs);
    KnobColor* rhsIsColor = dynamic_cast<KnobColor*>(rhs);
    if ( (lhsIsDouble || lhsIsColor || lhsIsInt) && (rhsIsColor || rhsIsDouble || rhsIsInt) ) {
        return true;
    }

    /*  KnobChoice* lhsIsChoice = dynamic_cast<KnobChoice*>(lhs);
       KnobChoice* rhsIsChoice = dynamic_cast<KnobChoice*>(rhs);
       if (lhsIsChoice || rhsIsChoice) {
          return false;
       }
     */


    return false;
}

bool
KnobHelper::setKnobAsAliasOfThis(const KnobIPtr& master,
                                 bool doAlias)
{
    //Sanity check
    if ( !master || ( master->getDimension() != getDimension() ) ||
         ( master->typeName() != typeName() ) || ( doAlias && areOfDifferentApps( this, master.get() ) ) ) {
        return false;
    }

    /*
       For choices, copy exactly the menu entries because they have to be the same
     */
    if (doAlias) {
        master->onKnobAboutToAlias( shared_from_this() );
    }
    KnobChanges_RAII changes( getHolder() );
    for (int i = 0; i < getDimension(); ++i) {
        if ( isSlave(i) ) {
            unSlave(i, false);
        }
        if (doAlias) {
            //master->clone(this, i);
            bool ok = slaveToInternal(i, master, i, eValueChangedReasonNatronInternalEdited, false);
            assert(ok);
            Q_UNUSED(ok);
        }
    }
    for (int i = 0; i < getDimension(); ++i) {
        master->setDimensionName( i, getDimensionName(i) );
    }
    handleSignalSlotsForAliasLink(master, doAlias);

    changes.end();

    // the previous alias master is released after mastersMutex: it may hold the last reference to that knob, and to the
    // function of its expression, which is released with the GIL (see removeListener())
    KnobIPtr previous = doAlias ? master : KnobIPtr();
    {
        QWriteLocker k(&_imp->mastersMutex);
        _imp->slaveForAlias.swap(previous);
    }

    return true;
}

KnobIPtr
KnobHelper::getAliasMaster()  const
{
    QReadLocker k(&_imp->mastersMutex);

    return _imp->slaveForAlias;
}

KnobIPtr
KnobHelper::getAliasedKnob() const
{
    KnobI::ListenerDimsMap listeners;

    getListeners(listeners);
    for (KnobI::ListenerDimsMap::const_iterator it = listeners.begin(); it != listeners.end(); ++it) {
        KnobIPtr listener = it->first.lock();
        if ( listener && (listener->getAliasMaster().get() == this) ) {
            return listener;
        }
    }

    return KnobIPtr();
}

void
KnobHelper::getAllExpressionDependenciesRecursive(std::set<NodePtr>& nodes) const
{
    std::set<const KnobHelper*> visitedKnobs;

    getAllExpressionDependenciesRecursiveInternal(nodes, visitedKnobs);
}

namespace {
// see KnobHolder::getExpressionDependenciesHoldersWalkedCount()
std::atomic<unsigned long long> gExpressionDependenciesHoldersWalkedCount(0);
std::atomic<unsigned long long> gExpressionDependenciesKnobsWalkedCount(0);
}

void
KnobHelper::getAllExpressionDependenciesRecursiveInternal(std::set<NodePtr>& nodes,
                                                          std::set<const KnobHelper*>& visitedKnobs) const
{
    // Most parameters never read another one: no lock, no allocation for them (see mayReadOtherParameters)
    if ( !_imp->mayReadOtherParameters.load() ) {
        return;
    }
    gExpressionDependenciesKnobsWalkedCount.fetch_add(1, std::memory_order_relaxed);

    // the weak pointers are copied under the mutexes and locked after them: no shared_ptr is made, or released,
    // under expressionMutex or mastersMutex (see removeListener())
    std::vector<KnobIWPtr> weakDeps;
    {
        std::lock_guard<std::mutex> k(_imp->expressionMutex);
        for (int i = 0; i < _imp->dimension; ++i) {
            for (std::list<std::pair<KnobIWPtr, int> >::const_iterator it = _imp->expressions[i].dependencies.begin();
                 it != _imp->expressions[i].dependencies.end(); ++it) {
                weakDeps.push_back(it->first);
            }
        }
    }
    {
        QReadLocker k(&_imp->mastersMutex);
        for (int i = 0; i < _imp->dimension; ++i) {
            weakDeps.push_back(_imp->masters[i].second);
        }
    }
    std::set<KnobIPtr> deps;
    for (const KnobIWPtr& weak : weakDeps) {
        KnobIPtr knob = weak.lock();
        if (knob) {
            deps.insert(knob);
        }
    }
    // It reads no other parameter now: nothing to follow, and nothing to remember (no cycle can go through it)
    if ( deps.empty() ) {
        return;
    }

    // Parameters may read each other through their expressions (a.x = b.y, b.y = a.x): follow each one once,
    // otherwise this recursed until the stack overflowed (#1564)
    if ( !visitedKnobs.insert(this).second ) {
        return;
    }

    std::list<KnobIPtr> knobsToInspectRecursive;

    for (std::set<KnobIPtr>::iterator it = deps.begin(); it != deps.end(); ++it) {
        // (a parameter of a Roto shape, of this node or of another one, has no holder: its node is its Roto node)
        EffectInstance* effect  = dynamic_cast<EffectInstance*>( (*it)->getExpressionHolder() );
        if (effect) {
            NodePtr node = effect->getNode();

            nodes.insert(node);
            knobsToInspectRecursive.push_back(*it);
        }
    }


    for (std::list<KnobIPtr>::iterator it = knobsToInspectRecursive.begin(); it != knobsToInspectRecursive.end(); ++it) {
        // every knob is a KnobHelper (getAllExpressionDependenciesRecursive() is final there)
        const KnobHelper* isHelper = dynamic_cast<const KnobHelper*>( it->get() );
        assert(isHelper);
        if (isHelper) {
            isHelper->getAllExpressionDependenciesRecursiveInternal(nodes, visitedKnobs);
        }
    }
}

/***************************KNOB HOLDER******************************************/

namespace {
// the knobs that KnobHolder::getKnobs_mt_safe() copied since the start of the process (KnobHolder::knobsCopied())
std::atomic<unsigned long long> gKnobsCopied(0);
} // anonymous namespace

struct KnobHolder::KnobHolderPrivate
{
    AppInstanceWPtr app;
    mutable QMutex knobsMutex; // (a render clone copies knobs under its original's)
    std::vector<KnobIPtr> knobs;
    // The knobs of knobs by their names (KnobI::getName(), kept by onKnobRenamed()), under knobsMutex: getKnobByName()
    // looks a name up without a pass over knobs, which made the creation and the load of a node with thousands of
    // parameters take seconds. The first of several knobs of the same name in knobs is found by a pass over knobs.
    // Invariant: each knob of knobs is in it once. A knob is told of its renames by its own holder (getHolder()) only,
    // so in another holder that lists it (the decoder or encoder of a Read or Write node, whose knobs the node holds),
    // it stays under the name that it had when it was added: knobNamed() skips such an entry, and
    // removeFromNameIndex() finds it by its pointer. The same holds for a render clone (createRenderClone()), which
    // lists the knobs of its original. Plug-in parameters are named before they are added to another holder.
    std::unordered_multimap<std::string, KnobI*> knobsByName;
    // The parametric knobs of knobs and those with a custom interact, in their order (getParametricKnobs() and
    // getKnobsWithCustomInteract(), which each edit of a parameter reads), under knobsMutex: found again by a pass over
    // knobs only after knobs or a custom interact changed (invalidateKnobsOfKind()), instead of once per edit, which
    // made editing every parameter of a node with thousands of parameters take seconds.
    std::vector<KnobParametricPtr> parametricKnobs;
    bool parametricKnobsValid = false;
    KnobsVec knobsWithCustomInteract; // main thread only, as KnobI::getCustomInteract()
    bool knobsWithCustomInteractValid = false;

    void invalidateKnobsOfKind()
    {
        parametricKnobsValid = false;
        knobsWithCustomInteractValid = false;
    }

    void addToNameIndex(KnobI* knob)
    {
        knobsByName.emplace(knob->getName(), knob);
    }

    void removeFromNameIndex(const KnobI* knob,
                             const std::string& name)
    {
        const auto range = knobsByName.equal_range(name);
        for (auto it = range.first; it != range.second; ++it) {
            if (it->second == knob) {
                knobsByName.erase(it);

                return;
            }
        }
        // a knob renamed without this holder knowing (see knobsByName)
        for (auto it = knobsByName.begin(); it != knobsByName.end(); ++it) {
            if (it->second == knob) {
                knobsByName.erase(it);

                return;
            }
        }
        assert(false); // a knob of knobs is in knobsByName
    }

    void rebuildNameIndex()
    {
        knobsByName.clear();
        for (const KnobIPtr& knob : knobs) {
            addToNameIndex( knob.get() );
        }
    }

    // whether knob is one of knobs (its name is the one under which it was indexed)
    bool hasKnob(const KnobIPtr& knob) const
    {
        const auto range = knobsByName.equal_range( knob->getName() );
        for (auto it = range.first; it != range.second; ++it) {
            if ( it->second == knob.get() ) {
                return true;
            }
        }

        return false;
    }

    // the first knob of knobs named name, other than caller (if not null)
    KnobIPtr knobNamed(const std::string& name,
                       const KnobI* caller) const
    {
        const auto range = knobsByName.equal_range(name);
        KnobI* found = nullptr;
        int count = 0;
        for (auto it = range.first; it != range.second; ++it) {
            // (not a knob renamed without this holder knowing, see knobsByName)
            if ( (it->second != caller) && (it->second->getName() == name) ) {
                found = it->second;
                ++count;
            }
        }
        if (count <= 1) {
            return found ? found->shared_from_this() : KnobIPtr();
        }
        for (const KnobIPtr& knob : knobs) {
            if ( (knob.get() != caller) && (knob->getName() == name) ) {
                return knob;
            }
        }

        return KnobIPtr(); // (not reached)
    }
    // the knobs that retireKnob() keeps alive, main thread only
    std::vector<KnobIPtr> retiredKnobs;

    // True once a parameter of the holder may read another parameter (see KnobHelperPrivate::mayReadOtherParameters);
    // never cleared.
    std::atomic<bool> aKnobMayReadOtherParameters;
    bool knobsInitialized;
    bool isInitializingKnobs;
    bool isSlave;
    std::vector<KnobIWPtr> knobsWithViewerUI;

    ///Count how many times an overlay needs to be redrawn for the instanceChanged/penMotion/penDown etc... actions
    ///to just redraw it once when the recursion level is back to 0
    QMutex overlayRedrawStackMutex;
    int overlayRedrawStack;
    bool isDequeingValuesSet;
    mutable QMutex paramsEditLevelMutex;
    KnobHolder::MultipleParamsEditEnum paramsEditLevel;
    int paramsEditRecursionLevel;
    std::string paramsEditLabel; // the label of the undo command of the outermost block, or empty
    mutable QMutex evaluationBlockedMutex;
    int evaluationBlocked;

    //Set in the begin/endChanges block
    bool canCurrentlySetValue;
    KnobChanges knobChanged;
    int nbSignificantChangesDuringEvaluationBlock;
    int nbChangesDuringEvaluationBlock;
    int nbChangesRequiringMetadataRefresh;
    QMutex knobsFrozenMutex;
    bool knobsFrozen;
    mutable QMutex hasAnimationMutex;
    bool hasAnimation;
    // The DockablePanel (a QObject in Gui) of this holder: a QPointer, because the Gui may delete
    // the panel while this holder lives, e.g. NodeGui::destroyGui(), and does not tell it (#1618).
    QPointer<QObject> settingsPanel;

    KnobHolderPrivate(const AppInstancePtr& appInstance_)
        : app(appInstance_)
        , knobsMutex()
        , knobs()
        , aKnobMayReadOtherParameters(false)
        , knobsInitialized(false)
        , isInitializingKnobs(false)
        , isSlave(false)
        , overlayRedrawStackMutex()
        , overlayRedrawStack(0)
        , isDequeingValuesSet(false)
        , paramsEditLevel(eMultipleParamsEditOff)
        , paramsEditRecursionLevel(0)
        , paramsEditLabel()
        , evaluationBlockedMutex()
        , evaluationBlocked(0)
        , canCurrentlySetValue(true)
        , knobChanged()
        , nbSignificantChangesDuringEvaluationBlock(0)
        , nbChangesDuringEvaluationBlock(0)
        , nbChangesRequiringMetadataRefresh(0)
        , knobsFrozenMutex()
        , knobsFrozen(false)
        , hasAnimationMutex()
        , hasAnimation(false)
        , settingsPanel()

    {
    }

    KnobHolderPrivate(const KnobHolderPrivate& other)
        : app(other.app)
        , knobsMutex()
        , knobs()
        , knobsInitialized(other.knobsInitialized)
        , isInitializingKnobs(other.isInitializingKnobs)
        , isSlave(other.isSlave)
        , overlayRedrawStackMutex()
        , overlayRedrawStack(0)
        , isDequeingValuesSet(other.isDequeingValuesSet)
        , paramsEditLevel(other.paramsEditLevel)
        , paramsEditRecursionLevel(other.paramsEditRecursionLevel)
        , paramsEditLabel(other.paramsEditLabel)
        , evaluationBlockedMutex()
        , evaluationBlocked(0)
        , canCurrentlySetValue(other.canCurrentlySetValue)
        , knobChanged()
        , nbSignificantChangesDuringEvaluationBlock(0)
        , nbChangesDuringEvaluationBlock(0)
        , nbChangesRequiringMetadataRefresh(0)
        , knobsFrozenMutex()
        , knobsFrozen(false)
        , hasAnimationMutex()
        , hasAnimation(other.hasAnimation)
        , settingsPanel() // a render clone, maybe created in a render thread, has no panel
    {
        // a render thread may copy other while the main thread adds a knob to it (a user parameter)
        QMutexLocker k(&other.knobsMutex);
        knobs = other.knobs;
        rebuildNameIndex();
    }

    // null once the panel is being deleted (from its QWidget destructor on)
    DockablePanelI* getPanel() const
    {
        return dynamic_cast<DockablePanelI*>( settingsPanel.data() );
    }
};

KnobHolder::KnobHolder(const AppInstancePtr& appInstance)
    : QObject()
    , _imp( new KnobHolderPrivate(appInstance) )
{
}

KnobHolder::KnobHolder(const KnobHolder& other)
    : QObject()
    , _imp (new KnobHolderPrivate(*other._imp))
{
}

KnobHolder::~KnobHolder()
{
    for (U32 i = 0; i < _imp->knobs.size(); ++i) {
        KnobHelper* helper = dynamic_cast<KnobHelper*>( _imp->knobs[i].get() );
        assert(helper);
        if ( helper && (helper->_imp->holder == this) ) {
            helper->_imp->holder = 0;
        }
    }
}

void
KnobHolder::addKnobToViewerUI(const KnobIPtr& knob)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->knobsWithViewerUI.push_back(knob);
}

bool
KnobHolder::isInViewerUIKnob(const KnobIPtr& knob) const
{
    for (std::vector<KnobIWPtr>::const_iterator it = _imp->knobsWithViewerUI.begin(); it != _imp->knobsWithViewerUI.end(); ++it) {
        KnobIPtr p = it->lock();
        if (p == knob) {
            return true;
        }
    }
    return false;
}

KnobsVec
KnobHolder::getViewerUIKnobs() const
{
    assert( QThread::currentThread() == qApp->thread() );
    KnobsVec ret;
    for (std::vector<KnobIWPtr>::const_iterator it = _imp->knobsWithViewerUI.begin(); it != _imp->knobsWithViewerUI.end(); ++it) {
        KnobIPtr k = it->lock();
        if (k) {
            ret.push_back(k);
        }
    }

    return ret;
}

void
KnobHolder::setIsInitializingKnobs(bool b)
{
    QMutexLocker k(&_imp->knobsMutex);

    _imp->isInitializingKnobs = b;
}

bool
KnobHolder::isInitializingKnobs() const
{
    QMutexLocker k(&_imp->knobsMutex);

    return _imp->isInitializingKnobs;
}

void
KnobHolder::addKnob(const KnobIPtr& k)
{
    assert( QThread::currentThread() == qApp->thread() );
    QMutexLocker kk(&_imp->knobsMutex);
    if ( _imp->hasKnob(k) ) {
        return;
    }
    _imp->knobs.push_back(k);
    _imp->addToNameIndex( k.get() );
    _imp->invalidateKnobsOfKind();
}

void
KnobHolder::insertKnob(int index,
                       const KnobIPtr& k)
{
    if (index < 0) {
        return;
    }
    QMutexLocker kk(&_imp->knobsMutex);
    if ( _imp->hasKnob(k) ) {
        return;
    }
    if ( index >= (int)_imp->knobs.size() ) {
        _imp->knobs.push_back(k);
    } else {
        KnobsVec::iterator it = _imp->knobs.begin();
        std::advance(it, index);
        _imp->knobs.insert(it, k);
    }
    _imp->addToNameIndex( k.get() );
    _imp->invalidateKnobsOfKind();
}

void
KnobHolder::removeKnobFromList(const KnobI* knob)
{
    QMutexLocker kk(&_imp->knobsMutex);

    for (KnobsVec::iterator it = _imp->knobs.begin(); it != _imp->knobs.end(); ++it) {
        if (it->get() == knob) {
            _imp->knobs.erase(it);
            _imp->removeFromNameIndex( knob, knob->getName() );
            _imp->invalidateKnobsOfKind();

            return;
        }
    }
}

void
KnobHolder::onKnobRenamed(const KnobI* knob,
                          const std::string& oldName)
{
    QMutexLocker kk(&_imp->knobsMutex);
    const auto range = _imp->knobsByName.equal_range(oldName);

    for (auto it = range.first; it != range.second; ++it) {
        if (it->second == knob) {
            KnobI* const renamed = it->second;
            _imp->knobsByName.erase(it);
            _imp->addToNameIndex(renamed);

            return;
        }
    }
}

void
KnobHolder::retireKnob(const KnobIPtr& knob)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->retiredKnobs.push_back(knob);
}

void
KnobHolder::setPanelPointer(DockablePanelI* gui)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->settingsPanel = dynamic_cast<QObject*>(gui);
    assert(!gui || _imp->settingsPanel);
}

void
KnobHolder::discardPanelPointer()
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->settingsPanel.clear();
}

void
KnobHolder::recreateUserKnobs(bool keepCurPageIndex)
{
    assert( QThread::currentThread() == qApp->thread() );
    DockablePanelI* panel = _imp->getPanel();
    if (panel) {
        panel->recreateUserKnobs(keepCurPageIndex);
        EffectInstance* isEffect = dynamic_cast<EffectInstance*>(this);
        if (isEffect) {
            isEffect->getNode()->declarePythonFields();
        }
    }
}

void
KnobHolder::recreateKnobs(bool keepCurPageIndex)
{
    assert( QThread::currentThread() == qApp->thread() );
    DockablePanelI* panel = _imp->getPanel();
    if (panel) {
        panel->refreshGuiForKnobsChanges(keepCurPageIndex);
        EffectInstance* isEffect = dynamic_cast<EffectInstance*>(this);
        if (isEffect) {
            isEffect->getNode()->declarePythonFields();
        }
    }
}

void
KnobHolder::deleteKnob(KnobI* knob,
                       bool alsoDeleteGui)
{
    assert( QThread::currentThread() == qApp->thread() );

    KnobsVec knobs;
    {
        QMutexLocker k(&_imp->knobsMutex);
        knobs = _imp->knobs;
    }
    KnobIPtr sharedKnob;
    for (KnobsVec::iterator it = knobs.begin(); it != knobs.end(); ++it) {
        if (it->get() == knob) {
            (*it)->deleteKnob();
            sharedKnob = *it;
            break;
        }
    }

    {
        QMutexLocker k(&_imp->knobsMutex);
        for (KnobsVec::iterator it2 = _imp->knobs.begin(); it2 != _imp->knobs.end(); ++it2) {
            if (it2->get() == knob) {
                _imp->knobs.erase(it2);
                _imp->removeFromNameIndex( knob, knob->getName() );
                _imp->invalidateKnobsOfKind();
                break;
            }
        }
    }
    // the expressions that read it are invalid (KnobHelper::deleteKnob()); checked again now that neither the holder
    // nor Python has it, they no longer find it
    if ( sharedKnob && getApp() ) {
        getApp()->recheckInvalidExpressions();
    }

    DockablePanelI* panel = alsoDeleteGui ? _imp->getPanel() : 0;
    if (panel) {
        panel->deleteKnobGui(sharedKnob);
    }
}

bool
KnobHolder::moveKnobOneStepUp(KnobI* knob)
{
    if ( !knob->isUserKnob() && !dynamic_cast<KnobPage * >(knob) ) {
        return false;
    }
    KnobIPtr parent = knob->getParentKnob();
    KnobGroup* parentIsGrp = dynamic_cast<KnobGroup*>( parent.get() );
    KnobPage* parentIsPage = dynamic_cast<KnobPage*>( parent.get() );

    //the knob belongs to a group/page , change its index within the group instead
    bool moveOk = false;
    if (!parent) {
        moveOk = true;
    }
    try {
        if (parentIsGrp) {
            moveOk = parentIsGrp->moveOneStepUp(knob);
        } else if (parentIsPage) {
            moveOk = parentIsPage->moveOneStepUp(knob);
        }
    } catch (const std::exception& e) {
        qDebug() << e.what();
        assert(false);

        return false;
    }

    if (moveOk) {
        QMutexLocker k(&_imp->knobsMutex);
        int prevInPage = -1;
        if (parent) {
            for (U32 i = 0; i < _imp->knobs.size(); ++i) {
                if (_imp->knobs[i].get() == knob) {
                    if (prevInPage != -1) {
                        KnobIPtr tmp = _imp->knobs[prevInPage];
                        _imp->knobs[prevInPage] = _imp->knobs[i];
                        _imp->knobs[i] = tmp;
                        _imp->invalidateKnobsOfKind();
                    }
                    break;
                } else {
                    if ( _imp->knobs[i]->isUserKnob() && (_imp->knobs[i]->getParentKnob() == parent) ) {
                        prevInPage = i;
                    }
                }
            }
        } else {
            bool foundPrevPage = false;
            for (U32 i = 0; i < _imp->knobs.size(); ++i) {
                if (_imp->knobs[i].get() == knob) {
                    if (prevInPage != -1) {
                        KnobIPtr tmp = _imp->knobs[prevInPage];
                        _imp->knobs[prevInPage] = _imp->knobs[i];
                        _imp->knobs[i] = tmp;
                        _imp->invalidateKnobsOfKind();
                        foundPrevPage = true;
                    }
                    break;
                } else {
                    if ( !_imp->knobs[i]->getParentKnob() ) {
                        prevInPage = i;
                    }
                }
            }
            if (!foundPrevPage) {
                moveOk = false;
            }
        }
    }

    return moveOk;
} // KnobHolder::moveKnobOneStepUp

bool
KnobHolder::moveKnobOneStepDown(KnobI* knob)
{
    if ( !knob->isUserKnob() && !dynamic_cast<KnobPage * >(knob) ) {
        return false;
    }
    KnobIPtr parent = knob->getParentKnob();
    KnobGroup* parentIsGrp = dynamic_cast<KnobGroup*>( parent.get() );
    KnobPage* parentIsPage = dynamic_cast<KnobPage*>( parent.get() );

    //the knob belongs to a group/page , change its index within the group instead
    bool moveOk = false;
    if (!parent) {
        moveOk = true;
    }
    try {
        if (parentIsGrp) {
            moveOk = parentIsGrp->moveOneStepDown(knob);
        } else if (parentIsPage) {
            moveOk = parentIsPage->moveOneStepDown(knob);
        }
    } catch (const std::exception& e) {
        qDebug() << e.what();
        assert(false);

        return false;
    }

    QMutexLocker k(&_imp->knobsMutex);
    int foundIndex = -1;
    for (U32 i = 0; i < _imp->knobs.size(); ++i) {
        if (_imp->knobs[i].get() == knob) {
            foundIndex = i;
            break;
        }
    }
    assert(foundIndex != -1);
    if (foundIndex < 0) {
        return false;
    }
    if (moveOk) {
        //The knob (or page) could be moved inside the group/page, just move it down
        if (parent) {
            for (int i = foundIndex + 1; i < (int)_imp->knobs.size(); ++i) {
                if ( _imp->knobs[i]->isUserKnob() && (_imp->knobs[i]->getParentKnob() == parent) ) {
                    KnobIPtr tmp = _imp->knobs[foundIndex];
                    _imp->knobs[foundIndex] = _imp->knobs[i];
                    _imp->knobs[i] = tmp;
                    _imp->invalidateKnobsOfKind();
                    break;
                }
            }
        } else {
            bool foundNextPage = false;
            for (int i = foundIndex + 1; i < (int)_imp->knobs.size(); ++i) {
                if ( !_imp->knobs[i]->getParentKnob() ) {
                    KnobIPtr tmp = _imp->knobs[foundIndex];
                    _imp->knobs[foundIndex] = _imp->knobs[i];
                    _imp->knobs[i] = tmp;
                    _imp->invalidateKnobsOfKind();
                    foundNextPage = true;
                    break;
                }
            }

            if (!foundNextPage) {
                moveOk = false;
            }
        }
    }

    return moveOk;
} // KnobHolder::moveKnobOneStepDown

KnobPagePtr
KnobHolder::getUserPageKnob() const
{
    {
        QMutexLocker k(&_imp->knobsMutex);
        for (KnobsVec::const_iterator it = _imp->knobs.begin(); it != _imp->knobs.end(); ++it) {
            if (!(*it)->isUserKnob()) {
                continue;
            }
            KnobPagePtr isPage = std::dynamic_pointer_cast<KnobPage>(*it);
            if (isPage) {
                return isPage;
            }
        }
    }

    return KnobPagePtr();
}

KnobPagePtr
KnobHolder::getOrCreateUserPageKnob()
{
    KnobPagePtr ret = getUserPageKnob();

    if (ret) {
        return ret;
    }
    ret = AppManager::createKnob<KnobPage>(this, tr(NATRON_USER_MANAGED_KNOBS_PAGE_LABEL), 1, false);
    ret->setAsUserKnob(true);
    ret->setName(NATRON_USER_MANAGED_KNOBS_PAGE);


    EffectInstance* isEffect = dynamic_cast<EffectInstance*>(this);
    if (isEffect) {
        isEffect->getNode()->declarePythonFields();
    }

    return ret;
}

namespace {
// The create*Knob() functions below: the knob of the holder with that name if there is one, else a new knob.
// A knob with that name but of another type, or with fewer dimensions (e.g. a script calls createIntParam() with
// the name of a DoubleParam, or createInt2DParam() with the name of an IntParam), is not returned: NULL is
// returned, and the reason goes to the Script Editor (or the standard output) and to the error log (#1621).
template <class K>
std::shared_ptr<K>
createUserKnob(KnobHolder* holder,
               const std::string& name,
               const std::string& label,
               int dimension,
               bool userKnob)
{
    // also the script name of an OFX parameter, which Python gives it
    KnobIPtr existingKnob = holder->getKnobByPythonName(name);

    if (existingKnob) {
        std::shared_ptr<K> ret = std::dynamic_pointer_cast<K>(existingKnob);
        // more dimensions is harmless: the extra ones keep their values (e.g. the alpha of an RGBA color)
        if ( !ret || (ret->getDimension() < dimension) ) {
            const NamedKnobHolder* named = dynamic_cast<const NamedKnobHolder*>(holder);
            const QString holderName = QString::fromUtf8( ( named ? named->getFullyQualifiedName() : name ).c_str() );
            const QString message = KnobHolder::tr("Cannot create the %1 parameter \"%2\" with %3 dimension(s): "
                                                   "a %4 parameter with %5 dimension(s) already has that name.")
                                    .arg( QString::fromUtf8( K::typeNameStatic().c_str() ),
                                          QString::fromUtf8( name.c_str() ) )
                                    .arg(dimension)
                                    .arg( QString::fromUtf8( existingKnob->typeName().c_str() ) )
                                    .arg( existingKnob->getDimension() );
            appPTR->writeToErrorLog_mt_safe( holderName, QDateTime::currentDateTime(), message );
            AppInstancePtr app = holder->getApp();
            if (app) {
                app->appendPlainTextToScriptEditor( ( holderName + QString::fromUtf8(": ") + message ).toStdString() );
            }

            return std::shared_ptr<K>();
        }

        return ret;
    }
    std::shared_ptr<K> ret = AppManager::createKnob<K>(holder, label, dimension, false);
    ret->setName(name);
    ret->setAsUserKnob(userKnob);
    EffectInstance* isEffect = dynamic_cast<EffectInstance*>(holder);
    if (isEffect && userKnob) {
        isEffect->getNode()->declarePythonFields();
    }
    // The expressions that a deleted parameter of that name left invalid (KnobHelper::deleteKnob()) read this one:
    // a script that deletes a parameter and creates it again keeps them working, as in Natron 2.5, where they never
    // became invalid. A project being loaded sets its expressions once all its parameters exist.
    const AppInstancePtr app = holder->getApp();
    if ( app && !app->getProject()->isLoadingProject() ) {
        app->recheckInvalidExpressions();
    }

    return ret;
}
} // anonymous namespace

KnobIntPtr
KnobHolder::createIntKnob(const std::string& name,
                          const std::string& label,
                          int dimension,
                          bool userKnob)
{
    return createUserKnob<KnobInt>(this, name, label, dimension, userKnob);
}

KnobDoublePtr
KnobHolder::createDoubleKnob(const std::string& name,
                             const std::string& label,
                             int dimension,
                             bool userKnob)
{
    return createUserKnob<KnobDouble>(this, name, label, dimension, userKnob);
}

KnobColorPtr
KnobHolder::createColorKnob(const std::string& name,
                            const std::string& label,
                            int dimension,
                            bool userKnob)
{
    return createUserKnob<KnobColor>(this, name, label, dimension, userKnob);
}

KnobBoolPtr
KnobHolder::createBoolKnob(const std::string& name,
                           const std::string& label,
                           bool userKnob)
{
    return createUserKnob<KnobBool>(this, name, label, 1, userKnob);
}

KnobChoicePtr
KnobHolder::createChoiceKnob(const std::string& name,
                             const std::string& label,
                             bool userKnob,
                             int dimension)
{
    return createUserKnob<KnobChoice>(this, name, label, dimension, userKnob);
}

KnobButtonPtr
KnobHolder::createButtonKnob(const std::string& name,
                             const std::string& label,
                             bool userKnob)
{
    return createUserKnob<KnobButton>(this, name, label, 1, userKnob);
}

KnobSeparatorPtr
KnobHolder::createSeparatorKnob(const std::string& name,
                                const std::string& label,
                                bool userKnob)
{
    return createUserKnob<KnobSeparator>(this, name, label, 1, userKnob);
}

KnobStringPtr
KnobHolder::createStringKnob(const std::string& name,
                             const std::string& label,
                             bool userKnob)
{
    return createUserKnob<KnobString>(this, name, label, 1, userKnob);
}

KnobFilePtr
KnobHolder::createFileKnob(const std::string& name,
                           const std::string& label,
                           bool userKnob)
{
    return createUserKnob<KnobFile>(this, name, label, 1, userKnob);
}

KnobOutputFilePtr
KnobHolder::createOuptutFileKnob(const std::string& name,
                                 const std::string& label,
                                 bool userKnob)
{
    return createUserKnob<KnobOutputFile>(this, name, label, 1, userKnob);
}

KnobPathPtr
KnobHolder::createPathKnob(const std::string& name,
                           const std::string& label,
                           bool userKnob)
{
    return createUserKnob<KnobPath>(this, name, label, 1, userKnob);
}

KnobGroupPtr
KnobHolder::createGroupKnob(const std::string& name,
                            const std::string& label,
                            bool userKnob)
{
    return createUserKnob<KnobGroup>(this, name, label, 1, userKnob);
}

KnobPagePtr
KnobHolder::createPageKnob(const std::string& name,
                           const std::string& label,
                           bool userKnob)
{
    return createUserKnob<KnobPage>(this, name, label, 1, userKnob);
}

KnobParametricPtr
KnobHolder::createParametricKnob(const std::string& name,
                                 const std::string& label,
                                 int nbCurves,
                                 bool userKnob)
{
    return createUserKnob<KnobParametric>(this, name, label, nbCurves, userKnob);
}

void
KnobHolder::incrHashAndEvaluate(bool isSignificant,
                                bool refreshMetadata)
{
    onSignificantEvaluateAboutToBeCalled(0, true, true);
    evaluate(isSignificant, refreshMetadata);
}

namespace {
// The events below carry what the posting thread wrote (the changes, the call and its captures) to the holder's thread,
// the main one. Qt orders the two with the mutex of its event queue, inside libQt5Core, which ThreadSanitizer doesn't see
// (Global/QtThreadSanitizer.cpp annotates the events of queued signals only, in QObject::event(), which
// KnobHolder::event() doesn't call for these): in a ThreadSanitizer build, the poster releases on the event, and
// KnobHolder::event() acquires on it (eventPostedToHolderThread()) before reading it.
void
postToHolderThread(QObject* holder,
                   QEvent* e)
{
#ifdef NATRON_KNOB_TSAN_ANNOTATIONS
    __tsan_release(e);
#endif
    QCoreApplication::postEvent(holder, e);
}

void
eventPostedToHolderThread(QEvent* e)
{
#ifdef NATRON_KNOB_TSAN_ANNOTATIONS
    __tsan_acquire(e);
#else
    Q_UNUSED(e);
#endif
}

// What KnobHolder::endChanges() posts to the holder on another thread than the main one: the changes that the outermost
// bracket collected, and what it counted (KnobHolderPrivate::nbChangesDuringEvaluationBlock and
// the others), so that the main thread handles them and makes the render request
class EndChangesEvent
    : public QEvent
{
public:
    static QEvent::Type eventType()
    {
        static const QEvent::Type type = static_cast<QEvent::Type>( QEvent::registerEventType() );

        return type;
    }

    explicit EndChangesEvent(bool discardRendering_)
        : QEvent( eventType() )
        , discardRendering(discardRendering_)
    {
    }

    KnobChanges changes;
    int nbSignificantChanges = 0;
    int nbChanges = 0;
    int nbChangesRequiringMetadataRefresh = 0;
    const bool discardRendering;
};

// What KnobHolder::postToMainThread() posts: a call to run on the main thread
class MainThreadCallEvent
    : public QEvent
{
public:
    static QEvent::Type eventType()
    {
        static const QEvent::Type type = static_cast<QEvent::Type>( QEvent::registerEventType() );

        return type;
    }

    explicit MainThreadCallEvent(const std::function<void()>& call_)
        : QEvent( eventType() )
        , call(call_)
    {
    }

    const std::function<void()> call;
};
} // anonymous namespace

void
KnobHolder::handleChangesPostedToMainThread()
{
    assert( QThread::currentThread() == qApp->thread() );
    // (each type in the order of posting)
    QCoreApplication::sendPostedEvents( nullptr, EndChangesEvent::eventType() );
    QCoreApplication::sendPostedEvents( nullptr, MainThreadCallEvent::eventType() );
}

void
KnobHolder::postToMainThread(const std::function<void()>& call)
{
    // The event is handled on the thread of the holder, which must be the main one
    assert( thread() == qApp->thread() );
    postToHolderThread( this, new MainThreadCallEvent(call) );
}

bool
KnobHolder::event(QEvent* e)
{
    if ( e->type() == MainThreadCallEvent::eventType() ) {
        assert( QThread::currentThread() == qApp->thread() );
        eventPostedToHolderThread(e);
        static_cast<MainThreadCallEvent*>(e)->call();

        return true;
    }
    if ( e->type() != EndChangesEvent::eventType() ) {
        return QObject::event(e);
    }
    assert( QThread::currentThread() == qApp->thread() );
    eventPostedToHolderThread(e);
    EndChangesEvent* changes = static_cast<EndChangesEvent*>(e);
    // A bracket of this thread, as for a change made on it (beginChanges() reads canSetValue() now): the values that
    // the handlers set are evaluated with these changes, once.
    const KnobChanges_RAII bracket(this, changes->discardRendering);
    {
        QMutexLocker l(&_imp->evaluationBlockedMutex);
        _imp->knobChanged.splice(_imp->knobChanged.end(), changes->changes);
        _imp->nbSignificantChangesDuringEvaluationBlock += changes->nbSignificantChanges;
        _imp->nbChangesDuringEvaluationBlock += changes->nbChanges;
        _imp->nbChangesRequiringMetadataRefresh += changes->nbChangesRequiringMetadataRefresh;
    }

    return true;
}

// The knob changed handlers run on the main thread, for every holder: an OpenFX effect's are its
// kOfxActionInstanceChanged, which OFX doesn't list among the actions that "can be called on a render thread"
// (ofxThreadSafety.rst), and Python callbacks. A value set on another thread, e.g. by a Python render callback or an
// expression on a node that is not rendering (a node that renders queues it: Node::dequeueActions()), is set at once;
// its change is handled by an EndChangesEvent (#2698).
// The bracket closes here, on the thread that opened it: else isSetValueCurrentlyPossible() would answer from the
// canCurrentlySetValue of its beginChanges() until the main thread runs, and the holder's evaluation would stay
// blocked. An inner bracket leaves its changes to the outermost one, which posts them all, with what the brackets
// counted (the main thread's endChanges() counts them as it handles them), and decides whether they request a render
// (discardRendering), as on one thread. The outermost bracket is that of the holder, whichever thread opened it.
void
KnobHolder::endChangesOnAnotherThread(bool discardRendering)
{
    std::unique_ptr<EndChangesEvent> posted( new EndChangesEvent(discardRendering) );
    {
        QMutexLocker l(&_imp->evaluationBlockedMutex);
        if (_imp->evaluationBlocked > 0) {
            --_imp->evaluationBlocked;
        }
        if (_imp->evaluationBlocked == 0) {
            posted->changes.swap(_imp->knobChanged);
            posted->nbSignificantChanges = _imp->nbSignificantChangesDuringEvaluationBlock;
            posted->nbChanges = _imp->nbChangesDuringEvaluationBlock;
            posted->nbChangesRequiringMetadataRefresh = _imp->nbChangesRequiringMetadataRefresh;
            _imp->nbSignificantChangesDuringEvaluationBlock = 0;
            _imp->nbChangesDuringEvaluationBlock = 0;
            _imp->nbChangesRequiringMetadataRefresh = 0;
        }
    }
    if ( posted->changes.empty() && (posted->nbChanges == 0) ) {
        return;
    }
    // The event is handled on the thread of the holder, which must be the main one
    assert( thread() == qApp->thread() );
    postToHolderThread( this, posted.release() );
}

void
KnobHolder::requestMetadataRefresh()
{
    QMutexLocker l(&_imp->evaluationBlockedMutex);

    ++_imp->nbChangesRequiringMetadataRefresh;
}

bool
KnobHolder::endChanges(bool discardRendering)
{
    if ( QThread::currentThread() != qApp->thread() ) {
        endChangesOnAnotherThread(discardRendering);

        return true;
    }


    bool thisChangeSignificant = false;
    bool thisBracketHadChange = false;
    // a change of the project: not a knob that follows a link or an expression (its saved state is the link, which
    // didn't change), nor values that leave the project as it was (UnchangedValuesScope)
    bool marksProjectModified = false;
    // the same, and the knobs that follow a link or an expression: they change what the node renders
    bool hasNewValues = false;
    KnobChanges knobChanged;
    {
        QMutexLocker l(&_imp->evaluationBlockedMutex);

        knobChanged = _imp->knobChanged;
        for (KnobChanges::iterator it = knobChanged.begin(); it != knobChanged.end(); ++it) {
            if ( it->knob->getEvaluateOnChange() ) {
                thisChangeSignificant = true;
                if (!it->unchangedValue) {
                    hasNewValues = true;
                    if (it->reason != eValueChangedReasonSlaveRefresh) {
                        marksProjectModified = true;
                    }
                }
            }

            if ( !it->valueChangeBlocked && it->knob->getIsMetadataSlave() ) {
                ++_imp->nbChangesRequiringMetadataRefresh;
            }
        }
        if (thisChangeSignificant) {
            ++_imp->nbSignificantChangesDuringEvaluationBlock;
        }
        if ( !knobChanged.empty() ) {
            ++_imp->nbChangesDuringEvaluationBlock;
            thisBracketHadChange = true;
        }

        _imp->knobChanged.clear();
    }
    KnobIPtr firstKnobChanged;
    ValueChangedReasonEnum firstKnobReason = eValueChangedReasonNatronGuiEdited;
    if ( !knobChanged.empty() ) {
        firstKnobChanged = knobChanged.begin()->knob;
        firstKnobReason = knobChanged.begin()->reason;
    }
    bool isChangeDueToTimeChange = firstKnobReason == eValueChangedReasonTimeChanged;
    bool isLoadingProject = false;
    if ( getApp() ) {
        isLoadingProject = getApp()->getProject()->isLoadingProject();
    }

    // If the node is currently modifying its input, do not ask for a render
    // because at then end of the inputChanged handler, it will ask for a refresh
    // and a rebuild of the inputs tree.
    EffectInstance* isEffect = dynamic_cast<EffectInstance*>(this);
    bool duringInputChangeAction = false;
    if (isEffect) {
        NodePtr node = isEffect->getNode();
        if ( node->duringInputChangedAction() ) {
            duringInputChangeAction = true;
        }
    }


    // Increment hash only if significant
    if (thisChangeSignificant && thisBracketHadChange && !isLoadingProject && !duringInputChangeAction && !isChangeDueToTimeChange) {
        onSignificantEvaluateAboutToBeCalled(firstKnobChanged.get(), marksProjectModified, hasNewValues);
    }

    bool guiFrozen = firstKnobChanged ? getApp() && firstKnobChanged->getKnobGuiPointer() && firstKnobChanged->getKnobGuiPointer()->isGuiFrozenForPlayback() : false;

    // Call instanceChanged on each knob.
    // The consecutive changes with the same reason are a group of value changes
    // (beginKnobsValuesChanged()/endKnobsValuesChanged()), e.g. the changes queued by appendValueChange() while the
    // evaluation of the holder is blocked: an OpenFX effect brackets their kOfxActionInstanceChanged actions with a
    // single pair of kOfxActionBeginInstanceChanged and kOfxActionEndInstanceChanged.
    bool ret = false;
    KnobsValuesChangedGroup_RAII group(this);
    for (KnobChanges::iterator it = knobChanged.begin(); it != knobChanged.end(); ++it) {
        if (it->knob && !it->valueChangeBlocked && !isLoadingProject) {
            group.setReason(it->originalReason);
            // for the handler, also of a change made on another thread (Project::onKnobValueChanged())
            std::optional<UnchangedValuesScope> unchangedScope;
            if (it->unchangedValue) {
                unchangedScope.emplace( it->knob.get() );
            }
            ret |= onKnobValueChanged_public(it->knob.get(), it->originalReason, it->time, it->view, it->originatedFromMainThread);
        }

        it->knob->computeHasModifications();

        int dimension = -1;
        if (it->dimensionChanged.size() == 1) {
            dimension = *it->dimensionChanged.begin();
        }
        if (!guiFrozen) {
            KnobSignalSlotHandlerPtr handler = it->knob->getSignalSlotHandler();
            if (handler) {
                handler->s_valueChanged(it->view, dimension, it->reason);
            }
            it->knob->checkAnimationLevel(it->view, dimension);
        }

        if ( !it->valueChangeBlocked && !it->knob->isListenersNotificationBlocked() && firstKnobReason != eValueChangedReasonTimeChanged) {
            it->knob->refreshListenersAfterValueChange(it->view, it->originalReason, dimension);
        }
    }
    group.end();

    int evaluationBlocked;
    bool hasHadSignificantChange = false;
    bool hasHadAnyChange = false;
    bool mustRefreshMetadata = false;
    // the changes that another thread made in a bracket that it closed while this one was open, after this one took
    // its changes (endChangesOnAnotherThread() left them to this bracket): handled by an EndChangesEvent, with the
    // discardRendering of this bracket, the outermost one, which decides for the brackets nested in it, as it does on
    // one thread
    std::unique_ptr<EndChangesEvent> leftOver;

    {
        QMutexLocker l(&_imp->evaluationBlockedMutex);
        if (_imp->evaluationBlocked > 0) {
            --_imp->evaluationBlocked;
        }
        evaluationBlocked = _imp->evaluationBlocked;
        if (evaluationBlocked == 0) {
            if (_imp->nbSignificantChangesDuringEvaluationBlock) {
                hasHadSignificantChange = true;
            }
            if (_imp->nbChangesRequiringMetadataRefresh) {
                mustRefreshMetadata = true;
            }
            if (_imp->nbChangesDuringEvaluationBlock) {
                hasHadAnyChange = true;
            }
            _imp->nbSignificantChangesDuringEvaluationBlock = 0;
            _imp->nbChangesDuringEvaluationBlock = 0;
            _imp->nbChangesRequiringMetadataRefresh = 0;
            if ( !_imp->knobChanged.empty() ) {
                leftOver.reset( new EndChangesEvent(discardRendering) );
                leftOver->changes.swap(_imp->knobChanged);
            }
        }
    }
    if (leftOver) {
        postToHolderThread( this, leftOver.release() );
    }


    // Call getClipPreferences & render
    if ( hasHadAnyChange && !discardRendering && !isLoadingProject && !duringInputChangeAction && !isChangeDueToTimeChange && (evaluationBlocked == 0) ) {
        evaluate(hasHadSignificantChange, mustRefreshMetadata);
    }

    return ret;
} // KnobHolder::endChanges

// see KnobHolder::ValueChangesRecorder
static thread_local KnobHolder::ValueChanges* gValueChangesRecorded = 0;

void
KnobHolder::appendValueChange(const KnobIPtr& knob,
                              int dimension,
                              bool refreshGui,
                              double time,
                              ViewSpec view,
                              ValueChangedReasonEnum originalReason,
                              ValueChangedReasonEnum reason)
{
    if ( isInitializingKnobs() ) {
        return;
    }
    {
        QMutexLocker l(&_imp->evaluationBlockedMutex);
        // On the main thread, knobChanged holds at most this knob's change: endChanges() clears it at every level, and
        // each change has its own bracket (KnobHelper::reportValueChangeNow()). A bracket on another thread
        // (endChangesOnAnotherThread()) keeps the changes of all its knobs until it closes, so setting N knobs there
        // costs N²/2 steps of this pass.
        KnobChange* foundChange = 0;
        for (KnobChanges::iterator it = _imp->knobChanged.begin(); it != _imp->knobChanged.end(); ++it) {
            if (it->knob == knob) {
                foundChange = &*it;
                break;
            }
        }
        const bool unchangedValue = UnchangedValuesScope::contains( knob.get() );
        if (!foundChange) {
            KnobChange p;
            p.unchangedValue = unchangedValue;
            _imp->knobChanged.push_back(p);
            foundChange = &_imp->knobChanged.back();
        } else if (!unchangedValue) {
            foundChange->unchangedValue = false;
        }
        assert(foundChange);

        if (gValueChangesRecorded) {
            if ( knob->getEvaluateOnChange() || knob->getIsMetadataSlave() ) {
                gValueChangesRecorded->significant.insert(this);
            }
            if ( knob->getIsPersistent() ) {
                gValueChangesRecorded->persistent.insert(this);
            }
        }
        foundChange->reason = reason;
        foundChange->originalReason = originalReason;
        foundChange->originatedFromMainThread = QThread::currentThread() == qApp->thread();
        foundChange->refreshGui |= refreshGui;
        foundChange->time = time;
        foundChange->view = view;
        foundChange->knob = knob;
        foundChange->valueChangeBlocked = knob->isValueChangesBlocked();
        if (dimension == -1) {
            for (int i = 0; i < knob->getDimension(); ++i) {
                foundChange->dimensionChanged.insert(i);
            }
        } else {
            foundChange->dimensionChanged.insert(dimension);
        }

        if ( !foundChange->valueChangeBlocked && knob->getIsMetadataSlave() ) {
            ++_imp->nbChangesRequiringMetadataRefresh;
        }

        if ( knob->getEvaluateOnChange() ) {
            ++_imp->nbSignificantChangesDuringEvaluationBlock;
        }
        ++_imp->nbChangesDuringEvaluationBlock;

        //We do not call instanceChanged now since the hash did not change!
        //Make sure to call it after

        /*if (reason == eValueChangedReasonTimeChanged) {
            return;
           }*/
    }
    // On another thread than the main one, the listeners are refreshed later, on the main thread (endChanges(),
    // refreshListenersAfterValueChange()), but an expression that this thread reads next must not return its result
    // from before the change (#2698).
    if ( ( QThread::currentThread() != qApp->thread() ) && !knob->isValueChangesBlocked() && !knob->isListenersNotificationBlocked() &&
         (reason != eValueChangedReasonTimeChanged) ) {
        knob->clearListenersExpressionsResults(dimension);
    }
} // KnobHolder::appendValueChange

KnobHolder::ValueChangesRecorder::ValueChangesRecorder(ValueChanges* changes)
    : _previous(gValueChangesRecorded)
{
    gValueChangesRecorded = changes;
}

KnobHolder::ValueChangesRecorder::~ValueChangesRecorder()
{
    gValueChangesRecorded = _previous;
}

KnobHolder::ValueChanges*
KnobHolder::ValueChangesRecorder::current()
{
    return gValueChangesRecorded;
}

void
KnobHolder::beginChanges()
{
    /*
     * Start a begin/end block, actually blocking all evaluations (renders) but not value changed callback.
     */
    bool canSet = canSetValue();
    QMutexLocker l(&_imp->evaluationBlockedMutex);

    ++_imp->evaluationBlocked;
    if (_imp->evaluationBlocked == 1) {
        _imp->canCurrentlySetValue = canSet;
    }
    //std::cout <<"INCR: " << _imp->evaluationBlocked << std::endl;
}

bool
KnobHolder::isEvaluationBlocked() const
{
    QMutexLocker l(&_imp->evaluationBlockedMutex);

    return _imp->evaluationBlocked > 0;
}

bool
KnobHolder::isSetValueCurrentlyPossible() const
{
    {
        QMutexLocker l(&_imp->evaluationBlockedMutex);
        if (_imp->evaluationBlocked > 0) {
            return _imp->canCurrentlySetValue;
        }
    }

    return canSetValue();
}

void
KnobHolder::onKnobMayReadOtherParameters()
{
    _imp->aKnobMayReadOtherParameters.store(true);
}

void
KnobHolder::getAllExpressionDependenciesRecursive(std::set<NodePtr>& nodes) const
{
    // This is called for each node upstream each time the render args of a tree are set up (ParallelRenderArgsSetter):
    // do not go through the parameters of a node that has no expression and no link, which is most of them. Each of
    // them took two locks and allocated a set node, about 70 per node for a Grade.
    if ( !_imp->aKnobMayReadOtherParameters.load() ) {
        return;
    }
    gExpressionDependenciesHoldersWalkedCount.fetch_add(1, std::memory_order_relaxed);

    {
        QMutexLocker k(&_imp->knobsMutex);

        for (KnobsVec::const_iterator it = _imp->knobs.begin(); it != _imp->knobs.end(); ++it) {
            (*it)->getAllExpressionDependenciesRecursive(nodes);
        }
    }
    // The parameters of the shapes and strokes of a Roto node, which have no holder: their expressions are evaluated
    // in the node's renders (KnobHelper::getExpressionHolder()). Walked only once one may read another node
    // (RotoContext::onItemKnobMayReadOtherParameters()), not for the selection, which links them to the node's own.
    const EffectInstance* effect = dynamic_cast<const EffectInstance*>(this);
    const NodePtr node = effect ? effect->getNode() : NodePtr();
    const RotoContextPtr roto = node ? node->getRotoContext() : RotoContextPtr();
    if ( roto && roto->mayItemKnobsReadOtherParameters() ) {
        const std::list<RotoDrawableItemPtr> items = roto->getAllDrawableItems();
        for (std::list<RotoDrawableItemPtr>::const_iterator it = items.begin(); it != items.end(); ++it) {
            const std::list<KnobIPtr>& knobs = (*it)->getKnobs();
            for (std::list<KnobIPtr>::const_iterator k = knobs.begin(); k != knobs.end(); ++k) {
                (*k)->getAllExpressionDependenciesRecursive(nodes);
            }
        }
    }
}

// static
unsigned long long
KnobHolder::getExpressionDependenciesHoldersWalkedCount()
{
    return gExpressionDependenciesHoldersWalkedCount.load(std::memory_order_relaxed);
}

// static
unsigned long long
KnobHolder::getExpressionDependenciesKnobsWalkedCount()
{
    return gExpressionDependenciesKnobsWalkedCount.load(std::memory_order_relaxed);
}

KnobHolder::MultipleParamsEditEnum
KnobHolder::getMultipleParamsEditLevel() const
{
    QMutexLocker l(&_imp->paramsEditLevelMutex);

    return _imp->paramsEditLevel;
}

void
KnobHolder::setMultipleParamsEditLevel(KnobHolder::MultipleParamsEditEnum level,
                                       const std::string& label)
{
    // beginChanges() and endChanges() are called without holding paramsEditLevelMutex: endChanges() calls the knob
    // changed handlers (e.g. kOfxActionInstanceChanged), whose setValue() calls getMultipleParamsEditLevel().
    if ( appPTR->isBackground() ) {
        QMutexLocker l(&_imp->paramsEditLevelMutex);
        _imp->paramsEditLevel = KnobHolder::eMultipleParamsEditOff;

        return;
    }
    if (level == KnobHolder::eMultipleParamsEditOff) {
        bool endedBlock = false;
        {
            QMutexLocker l(&_imp->paramsEditLevelMutex);
            // An end without a matching start (e.g. an unmatched paramEditEnd() of an OpenFX plug-in) changes nothing:
            // in particular, it must not end a beginChanges() bracket of someone else.
            if (_imp->paramsEditRecursionLevel > 0) {
                --_imp->paramsEditRecursionLevel;
                if (_imp->paramsEditRecursionLevel == 0) {
                    _imp->paramsEditLevel = KnobHolder::eMultipleParamsEditOff;
                    _imp->paramsEditLabel.clear();
                }
                endedBlock = true;
            }
        }
        if (endedBlock) {
            // matches the beginChanges() of eMultipleParamsEditOnCreateNewCommand
            endChanges();
        }
    } else if (level == KnobHolder::eMultipleParamsEditOn) {
        QMutexLocker l(&_imp->paramsEditLevelMutex);
        _imp->paramsEditLevel = level;
    } else {
        assert(level == KnobHolder::eMultipleParamsEditOnCreateNewCommand);
        beginChanges();
        QMutexLocker l(&_imp->paramsEditLevelMutex);
        if (_imp->paramsEditLevel == KnobHolder::eMultipleParamsEditOff) {
            _imp->paramsEditLevel = KnobHolder::eMultipleParamsEditOnCreateNewCommand;
            // the label of the outermost block
            _imp->paramsEditLabel = label;
        }
        ++_imp->paramsEditRecursionLevel;
    }
}

std::string
KnobHolder::getMultipleParamsEditLabel() const
{
    QMutexLocker l(&_imp->paramsEditLevelMutex);

    return _imp->paramsEditLabel;
}

KnobHolder::MultipleParamsEditEnum
KnobHolder::takeMultipleParamsEditCreateNewCommand()
{
    QMutexLocker l(&_imp->paramsEditLevelMutex);
    KnobHolder::MultipleParamsEditEnum level = _imp->paramsEditLevel;

    if (level == KnobHolder::eMultipleParamsEditOnCreateNewCommand) {
        _imp->paramsEditLevel = KnobHolder::eMultipleParamsEditOn;
    }

    return level;
}

AppInstancePtr
KnobHolder::getApp() const
{
    return _imp->app.lock();
}

void
KnobHolder::initializeKnobsPublic()
{
    {
        InitializeKnobsFlag_RAII __isInitializingKnobsFlag__(this);
        initializeKnobs();
    }
    _imp->knobsInitialized = true;
}

void
KnobHolder::refreshAfterTimeChange(bool isPlayback,
                                   double time)
{
    assert( QThread::currentThread() == qApp->thread() );
    AppInstancePtr app = getApp();
    if ( !app || app->isGuiFrozen() ) {
        return;
    }
    for (std::size_t i = 0; i < _imp->knobs.size(); ++i) {
        _imp->knobs[i]->onTimeChanged(isPlayback, time);
    }
    refreshExtraStateAfterTimeChanged(isPlayback, time);
}

void
KnobHolder::refreshAfterTimeChangeOnlyKnobsWithTimeEvaluation(double time)
{
    assert( QThread::currentThread() == qApp->thread() );
    for (std::size_t i = 0; i < _imp->knobs.size(); ++i) {
        if ( _imp->knobs[i]->evaluateValueChangeOnTimeChange() ) {
            _imp->knobs[i]->onTimeChanged(false, time);
        }
    }
}

void
KnobHolder::refreshInstanceSpecificKnobsOnly(bool isPlayback,
                                             double time)
{
    assert( QThread::currentThread() == qApp->thread() );
    if ( !getApp() || getApp()->isGuiFrozen() ) {
        return;
    }
    for (U32 i = 0; i < _imp->knobs.size(); ++i) {
        if ( _imp->knobs[i]->isInstanceSpecific() ) {
            _imp->knobs[i]->onTimeChanged(isPlayback, time);
        }
    }
}

KnobIPtr
KnobHolder::getKnobByName(const std::string & name) const
{
    QMutexLocker k(&_imp->knobsMutex);

    return _imp->knobNamed(name, nullptr);
}

KnobIPtr
KnobHolder::getKnobByPythonName(const std::string & name) const
{
    KnobIPtr knob = getKnobByName(name);

    if (knob) {
        return knob;
    }
    QMutexLocker k(&_imp->knobsMutex);
    for (U32 i = 0; i < _imp->knobs.size(); ++i) {
        if (_imp->knobs[i]->getPythonName() == name) {
            return _imp->knobs[i];
        }
    }

    return KnobIPtr();
}

// Same as getKnobByName expect that if we find the caller, we skip it
KnobIPtr
KnobHolder::getOtherKnobByName(const std::string & name,
                               const KnobI* caller) const
{
    QMutexLocker k(&_imp->knobsMutex);

    return _imp->knobNamed(name, caller);
}

const std::vector<KnobIPtr> &
KnobHolder::getKnobs() const
{
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->knobs;
}

std::vector<KnobIPtr>
KnobHolder::getKnobs_mt_safe() const
{
    QMutexLocker k(&_imp->knobsMutex);

    gKnobsCopied.fetch_add(_imp->knobs.size(), std::memory_order_relaxed);

    return _imp->knobs;
}

unsigned long long
KnobHolder::knobsCopied()
{
    return gKnobsCopied.load(std::memory_order_relaxed);
}

std::vector<KnobParametricPtr>
KnobHolder::getParametricKnobs() const
{
    QMutexLocker k(&_imp->knobsMutex);

    if (!_imp->parametricKnobsValid) {
        _imp->parametricKnobs.clear();
        for (const KnobIPtr& knob : _imp->knobs) {
            if ( KnobParametricPtr parametric = std::dynamic_pointer_cast<KnobParametric>(knob) ) {
                _imp->parametricKnobs.push_back(parametric);
            }
        }
        _imp->parametricKnobsValid = true;
    }

    return _imp->parametricKnobs;
}

KnobsVec
KnobHolder::getKnobsWithCustomInteract() const
{
    assert( QThread::currentThread() == qApp->thread() ); // (getCustomInteract())
    QMutexLocker k(&_imp->knobsMutex);

    if (!_imp->knobsWithCustomInteractValid) {
        _imp->knobsWithCustomInteract.clear();
        for (const KnobIPtr& knob : _imp->knobs) {
            if ( knob->getCustomInteract() ) {
                _imp->knobsWithCustomInteract.push_back(knob);
            }
        }
        _imp->knobsWithCustomInteractValid = true;
    }

    return _imp->knobsWithCustomInteract;
}

void
KnobHolder::onKnobCustomInteractChanged()
{
    QMutexLocker k(&_imp->knobsMutex);

    _imp->invalidateKnobsOfKind();
}

void
KnobHolder::slaveAllKnobs(KnobHolder* other,
                          bool restore)
{
    assert( QThread::currentThread() == qApp->thread() );
    if (_imp->isSlave) {
        return;
    }
    ///Call it prior to slaveTo: it will set the master pointer as pointing to other
    onAllKnobsSlaved(true, other);

    ///When loading a project, we don't need to slave all knobs here because the serialization of each knob separately
    ///will reslave it correctly if needed
    if (!restore) {
        const KnobChanges_RAII changes(this);

        const KnobsVec & otherKnobs = other->getKnobs();
        const KnobsVec & thisKnobs = getKnobs();
        for (U32 i = 0; i < otherKnobs.size(); ++i) {
            if ( otherKnobs[i]->isDeclaredByPlugin() || otherKnobs[i]->isUserKnob() ) {
                KnobIPtr foundKnob;
                for (U32 j = 0; j < thisKnobs.size(); ++j) {
                    if ( thisKnobs[j]->getName() == otherKnobs[i]->getName() ) {
                        foundKnob = thisKnobs[j];
                        break;
                    }
                }
                assert(foundKnob);
                if (!foundKnob) {
                    continue;
                }
                int dims = foundKnob->getDimension();
                for (int j = 0; j < dims; ++j) {
                    foundKnob->slaveTo(j, otherKnobs[i], j);
                }
            }
        }
    }
    _imp->isSlave = true;
}

bool
KnobHolder::isSlave() const
{
    return _imp->isSlave;
}

void
KnobHolder::unslaveAllKnobs()
{
    if (!_imp->isSlave) {
        return;
    }
    const KnobsVec & thisKnobs = getKnobs();
    KnobChanges_RAII changes(this);
    for (U32 i = 0; i < thisKnobs.size(); ++i) {
        int dims = thisKnobs[i]->getDimension();
        for (int j = 0; j < dims; ++j) {
            if ( thisKnobs[i]->isSlave(j) ) {
                thisKnobs[i]->unSlave(j, true);
            }
        }
    }
    changes.end();
    _imp->isSlave = false;
    onAllKnobsSlaved(false, (KnobHolder*)NULL);
}

void
KnobHolder::beginKnobsValuesChanged_public(ValueChangedReasonEnum reason)
{
    ///cannot run in another thread.
    assert( QThread::currentThread() == qApp->thread() );

    RECURSIVE_ACTION();
    beginKnobsValuesChanged(reason);
}

void
KnobHolder::endKnobsValuesChanged_public(ValueChangedReasonEnum reason)
{
    ///cannot run in another thread.
    assert( QThread::currentThread() == qApp->thread() );

    RECURSIVE_ACTION();
    const NewListenerPath newPath;
    endKnobsValuesChanged(reason);
}

bool
KnobHolder::onKnobValueChanged_public(KnobI* k,
                                      ValueChangedReasonEnum reason,
                                      double time,
                                      ViewSpec view,
                                      bool originatedFromMainThread)
{
    // Main thread only: a value set on another thread is handled there (endChanges()). EffectInstance overrides this
    // without the assertion, for the tracker's pattern-matching threads (TrackMarkerPM::trackMarker()).
    assert( QThread::currentThread() == qApp->thread() );
    if (!_imp->knobsInitialized) {
        return false;
    }
    RECURSIVE_ACTION();
    const NewListenerPath newPath;

    return onKnobValueChanged(k, reason, time, view, originatedFromMainThread);
}

void
KnobHolder::checkIfRenderNeeded()
{
    ///cannot run in another thread.
    assert( QThread::currentThread() == qApp->thread() );
    if ( (getRecursionLevel() == 0) ) {
        endChanges();
    }
}

void
KnobHolder::incrementRedrawNeededCounter()
{
    {
        QMutexLocker k(&_imp->overlayRedrawStackMutex);
        ++_imp->overlayRedrawStack;
    }
}

bool
KnobHolder::checkIfOverlayRedrawNeeded()
{
    {
        QMutexLocker k(&_imp->overlayRedrawStackMutex);
        bool ret = _imp->overlayRedrawStack > 0;
        _imp->overlayRedrawStack = 0;

        return ret;
    }
}

void
KnobHolder::resetKnobsToDefaultValues(const std::list<KnobIPtr>& knobs,
                                      int dimension,
                                      double time)
{
    assert( QThread::currentThread() == qApp->thread() );

    // First reset all the knobs, with their value changes blocked: the knob changed handlers (e.g. the
    // kOfxActionInstanceChanged of an OpenFX effect) are called once per knob below, when all the knobs have their
    // default value, rather than also for each knob whose value changes here.
    for (std::list<KnobIPtr>::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        const KnobIPtr& knob = *it;
        if (!knob) {
            continue;
        }
        const KnobChanges_RAII changes(knob->getHolder(), true);
        knob->blockValueChanges();
        for (int d = 0; d < knob->getDimension(); ++d) {
            if ( (d == dimension) || (dimension == -1) ) {
                knob->resetToDefaultValue(d);
            }
        }
        knob->unblockValueChanges();
    }

    // Then call the knob changed handlers; the value changes were blocked above, so the listeners (slaves,
    // expressions) were not refreshed either
    callKnobsChangedHandlers(knobs, eValueChangedReasonRestoreDefault, time, true, dimension);
}

void
KnobHolder::callKnobsChangedHandlers(const std::list<KnobIPtr>& knobs,
                                     ValueChangedReasonEnum reason,
                                     double time,
                                     bool refreshListeners,
                                     int dimension)
{
    assert( QThread::currentThread() == qApp->thread() );

    // In one group of value changes: an OpenFX effect gets a single
    // kOfxActionBeginInstanceChanged/kOfxActionEndInstanceChanged pair around the kOfxActionInstanceChanged actions of
    // its parameters. In a block, declared first and ended last: what the plug-in sets in its
    // kOfxActionEndInstanceChanged is evaluated once the action has returned (#2102).
    KnobChanges_RAII changes(this);
    KnobsValuesChangedGroup_RAII group(this);
    group.setReason(reason);
    for (std::list<KnobIPtr>::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        const KnobIPtr& knob = *it;
        if (!knob) {
            continue;
        }
        KnobHolder* holder = knob->getHolder();
        if (holder) {
            holder->onKnobValueChanged_public(knob.get(), reason, time, ViewIdx(0), true);
        }
        if ( refreshListeners && !knob->isListenersNotificationBlocked() ) {
            knob->refreshListenersAfterValueChange(ViewSpec::all(), reason, dimension);
        }
    }
}

void
KnobHolder::restoreDefaultValues()
{
    assert( QThread::currentThread() == qApp->thread() );

    aboutToRestoreDefaultValues();

    const KnobChanges_RAII changes(this);

    for (U32 i = 0; i < _imp->knobs.size(); ++i) {
        KnobButton* isBtn = dynamic_cast<KnobButton*>( _imp->knobs[i].get() );
        KnobSeparator* isSeparator = dynamic_cast<KnobSeparator*>( _imp->knobs[i].get() );

        ///Don't restore buttons and the node label
        if ( ( !isBtn || isBtn->getIsCheckable() ) && !isSeparator && (_imp->knobs[i]->getName() != kUserLabelKnobName) ) {
            for (int d = 0; d < _imp->knobs[i]->getDimension(); ++d) {
                _imp->knobs[i]->resetToDefaultValue(d);
            }
        }
    }
}

void
KnobHolder::setKnobsFrozen(bool frozen)
{
    {
        QMutexLocker l(&_imp->knobsFrozenMutex);
        if (frozen == _imp->knobsFrozen) {
            return;
        }
        _imp->knobsFrozen = frozen;
    }
    KnobsVec knobs = getKnobs_mt_safe();

    for (U32 i = 0; i < knobs.size(); ++i) {
        knobs[i]->setIsFrozen(frozen);
    }
}

bool
KnobHolder::areKnobsFrozen() const
{
    QMutexLocker l(&_imp->knobsFrozenMutex);

    return _imp->knobsFrozen;
}

bool
KnobHolder::isDequeueingValuesSet() const
{
    {
        QMutexLocker k(&_imp->overlayRedrawStackMutex);

        return _imp->isDequeingValuesSet;
    }
}

// the knobs of the scopes of this thread, the innermost last
static thread_local std::vector<const KnobI*> gUnchangedValuesKnobs;

KnobHolder::UnchangedValuesScope::UnchangedValuesScope(const KnobI* knob)
{
    gUnchangedValuesKnobs.push_back(knob);
}

KnobHolder::UnchangedValuesScope::~UnchangedValuesScope()
{
    gUnchangedValuesKnobs.pop_back();
}

bool
KnobHolder::UnchangedValuesScope::contains(const KnobI* knob)
{
    return std::find(gUnchangedValuesKnobs.begin(), gUnchangedValuesKnobs.end(), knob) != gUnchangedValuesKnobs.end();
}

bool
KnobHolder::dequeueValuesSet()
{
    assert( QThread::currentThread() == qApp->thread() );
    const KnobChanges_RAII changes(this);
    {
        QMutexLocker k(&_imp->overlayRedrawStackMutex);
        _imp->isDequeingValuesSet = true;
    }
    bool ret = false;
    for (U32 i = 0; i < _imp->knobs.size(); ++i) {
        ret |= _imp->knobs[i]->dequeueValuesSet(false);
    }
    {
        QMutexLocker k(&_imp->overlayRedrawStackMutex);
        _imp->isDequeingValuesSet = false;
    }

    return ret;
}

double
KnobHolder::getCurrentTime() const
{
    return getApp() ? getApp()->getTimeLine()->currentFrame() : 0;
}

int
KnobHolder::getPageIndex(const KnobPage* page) const
{
    QMutexLocker k(&_imp->knobsMutex);
    int pageIndex = 0;

    for (std::size_t i = 0; i < _imp->knobs.size(); ++i) {
        KnobPage* ispage = dynamic_cast<KnobPage*>( _imp->knobs[i].get() );
        if (ispage) {
            if (page == ispage) {
                return pageIndex;
            } else {
                ++pageIndex;
            }
        }
    }

    return -1;
}

bool
KnobHolder::getHasAnimation() const
{
    QMutexLocker k(&_imp->hasAnimationMutex);

    return _imp->hasAnimation;
}

void
KnobHolder::setHasAnimation(bool hasAnimation)
{
    QMutexLocker k(&_imp->hasAnimationMutex);

    _imp->hasAnimation = hasAnimation;
}

void
KnobHolder::updateHasAnimation()
{
    bool hasAnimation = false;
    {
        QMutexLocker l(&_imp->knobsMutex);

        for (KnobsVec::const_iterator it = _imp->knobs.begin(); it != _imp->knobs.end(); ++it) {
            if ( (*it)->hasAnimation() ) {
                hasAnimation = true;
                break;
            }
        }
    }
    QMutexLocker k(&_imp->hasAnimationMutex);

    _imp->hasAnimation = hasAnimation;
}

/***************************STRING ANIMATION******************************************/
AnimatingKnobStringHelper::AnimatingKnobStringHelper(KnobHolder* holder,
                                                     const std::string &description,
                                                     int dimension,
                                                     bool declaredByPlugin)
    : KnobStringBase(holder, description, dimension, declaredByPlugin)
    , _animation( new StringAnimationManager(this) ) // scoped_ptr
{
}

AnimatingKnobStringHelper::~AnimatingKnobStringHelper()
{
}

void
AnimatingKnobStringHelper::stringToKeyFrameValue(double /*time*/,
                                                 ViewSpec /*view*/,
                                                 const std::string & v,
                                                 double* returnValue)
{
    *returnValue = StringAnimationManager::stringToKeyFrameValue(v);
}

bool
AnimatingKnobStringHelper::stringFromKeyFrameValue(double value,
                                                   std::string* returnValue) const
{
    return StringAnimationManager::keyFrameValueToString(value, returnValue);
}

bool
AnimatingKnobStringHelper::getStringFromCurve(const Curve& curve,
                                              double time,
                                              std::string* ret) const
{
    // Do not interpolate the keyframe values, which are not numbers (see StringAnimationManager)
    KeyFrame prev, next;
    bool hasNext = false;
    if (curve.getKeyFramesAround(time, &prev, &next, &hasNext) < 0) {
        // before the first keyframe, or no keyframe
        return hasNext && stringFromKeyFrameValue(next.getValue(), ret);
    }
    if (prev.getTime() == time) {
        return stringFromKeyFrameValue(prev.getValue(), ret);
    }
    if ( hasNext && _animation->hasCustomInterp() ) {
        // in-between 2 keyframes
        std::string prevValue, nextValue;
        if ( !stringFromKeyFrameValue(prev.getValue(), &prevValue) ||
             !stringFromKeyFrameValue(next.getValue(), &nextValue) ) {
            return false;
        }
        try {
            if ( _animation->customInterpolation(time, prev.getTime(), prevValue, next.getTime(), nextValue, ret) ) {
                return true;
            }
        } catch (...) {
        }
        // the interpolation function is plug-in code, which failed: fall back to the value of the last keyframe
        // before time, as without a custom interpolation
        *ret = prevValue;

        return true;
    }

    // the value of the last keyframe before time
    return stringFromKeyFrameValue(prev.getValue(), ret);
}

void
AnimatingKnobStringHelper::setCustomInterpolation(customParamInterpolationV1Entry_t func,
                                                  void* ofxParamSetHandle)
{
    _animation->setCustomInterpolation(func, ofxParamSetHandle);
}

void
AnimatingKnobStringHelper::loadAnimation(const KeyframeStrings& keyframes)
{
    // Projects store the string of each keyframe by time (see saveAnimation()). The values of the keyframes in the
    // curve are indices, which were wrong in projects saved by older versions if a keyframe was added before or removed
    // between existing keyframes (issue #1290): ignore them.
    for (int dim = 0; dim < getDimension(); ++dim) {
        CurvePtr curve = getCurve(ViewIdx(0), dim, true /*byPassMaster*/);
        if ( !curve || (curve->getKeyFramesCount() == 0) ) {
            continue;
        }
        const std::map<double, std::string> empty;
        const std::map<double, std::string>& strings = ( dim < (int)keyframes.size() ) ? keyframes[dim] : empty;
        KeyFrameSet keys = curve->getKeyFrames_mt_safe();
        KeyFrameSet newKeys;
        for (KeyFrameSet::const_iterator it = keys.begin(); it != keys.end(); ++it) {
            std::string v;
            if ( !strings.empty() ) {
                // the string saved at the time of the keyframe; a file edited by hand may not have it: the last saved
                // time before, as older projects have it (loadLegacyAnimation())
                std::map<double, std::string>::const_iterator found = strings.upper_bound( it->getTime() );
                if ( found != strings.begin() ) {
                    --found;
                }
                v = found->second;
            }
            KeyFrame k(*it);
            k.setValue( StringAnimationManager::stringToKeyFrameValue(v) );
            newKeys.insert(k);
        }
        curve->setKeyframes(newKeys, false);
    }
}

void
AnimatingKnobStringHelper::loadLegacyAnimation(const std::map<int, std::string> & keyframes)
{
    // The times were saved as integers, of the first dimension only: each keyframe of each dimension gets the string of
    // the last saved time at or before its time (if several keyframes had the same integer part, only the first one
    // was saved).
    KeyframeStrings strings( getDimension() );
    for (int dim = 0; dim < getDimension() && !keyframes.empty(); ++dim) {
        CurvePtr curve = getCurve(ViewIdx(0), dim, true /*byPassMaster*/);
        if (!curve) {
            continue;
        }
        const KeyFrameSet keys = curve->getKeyFrames_mt_safe();
        for (KeyFrameSet::const_iterator it = keys.begin(); it != keys.end(); ++it) {
            std::map<int, std::string>::const_iterator found = keyframes.upper_bound( (int)it->getTime() );
            if ( found != keyframes.begin() ) {
                --found;
            }
            strings[dim][it->getTime()] = found->second;
        }
    }
    loadAnimation(strings);
}

void
AnimatingKnobStringHelper::saveAnimation(KeyframeStrings* keyframes) const
{
    keyframes->clear();
    for (int dim = 0; dim < getDimension(); ++dim) {
        CurvePtr curve = getCurve(ViewIdx(0), dim, true /*byPassMaster*/);
        if ( !curve || (curve->getKeyFramesCount() == 0) ) {
            continue;
        }
        keyframes->resize( getDimension() );
        const KeyFrameSet keys = curve->getKeyFrames_mt_safe();
        for (KeyFrameSet::const_iterator it = keys.begin(); it != keys.end(); ++it) {
            std::string v;
            stringFromKeyFrameValue(it->getValue(), &v);
            // the exact time: older projects saved it as an integer (loadLegacyAnimation())
            (*keyframes)[dim][it->getTime()] = v;
        }
    }
}

void
AnimatingKnobStringHelper::getCurveForSerialization(int dimension,
                                                    Curve* curve) const
{
    CurvePtr internalCurve = getCurve(ViewIdx(0), dimension, true /*byPassMaster*/);

    assert(internalCurve);
    // Keyframe values are only valid within this process (see StringAnimationManager). Save the index of
    // each keyframe, which is what older versions read from projects.
    curve->setKeyframes(internalCurve->getKeyFramesForDisplay_mt_safe(), false);
}

/***************************KNOB EXPLICIT TEMPLATE INSTANTIATION******************************************/


template class Knob<int>;
template class Knob<double>;
template class Knob<bool>;
template class Knob<std::string>;

void
KnobI::restoreSecretAndEnabled(const KnobI& saved)
{
    setSecret( saved.getIsSecret() );
    if ( getDimension() == saved.getDimension() ) {
        for (int i = 0; i < getDimension(); ++i) {
            setEnabled( i, saved.isEnabled(i) );
        }
    }
}

bool
setKnobExpressionIfDifferent(KnobI& knob,
                             int dimension,
                             const std::string& expression,
                             bool hasRetVariable)
{
    if ( expression.empty() ) {
        if ( knob.getExpression(dimension).empty() ) {
            return false;
        }
        knob.clearExpression(dimension, true);

        return true;
    }
    if ( ( knob.getExpression(dimension) == expression ) && ( knob.isExpressionUsingRetVariable(dimension) == hasRetVariable ) ) {
        return false;
    }
    try {
        knob.setExpression(dimension, expression, hasRetVariable, false);
    } catch (const std::exception& e) {
        qDebug() << "could not restore an expression:" << e.what();
    }

    return true;
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_Knob.cpp"
