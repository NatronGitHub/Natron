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

#ifndef NATRON_ENGINE_KNOBTYPES_H
#define NATRON_ENGINE_KNOBTYPES_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <atomic>
#include <functional>
#include <vector>
#include <string>
#include <map>
#include <set>

CLANG_DIAG_OFF(deprecated)
#include <QCoreApplication>
#include <QObject>
CLANG_DIAG_ON(deprecated)
GCC_ONLY_DIAG_OFF(class-memaccess)
#include <QVector>
GCC_ONLY_DIAG_ON(class-memaccess)
#include <QMutex>
#include <QString>

#include "Global/GlobalDefines.h"
#include "Engine/Knob.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"
#include "Engine/ChoiceOption.h"

#define kFontSizeTag "<font size=\""
#define kFontColorTag "color=\""
#define kFontFaceTag "face=\""
#define kFontEndTag "</font>"
#define kBoldStartTag "<b>"
#define kBoldEndTag "</b>"
#define kItalicStartTag "<i>"
#define kItalicEndTag "</i>"

NATRON_NAMESPACE_ENTER

/******************************KnobInt**************************************/

class KnobInt
    : public QObject, public KnobIntBase
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:

    static KnobHelper * BuildKnob(KnobHolder* holder,
                                  const std::string &label,
                                  int dimension,
                                  bool declaredByPlugin = true)
    {
        return new KnobInt(holder, label, dimension, declaredByPlugin);
    }

    KnobInt(KnobHolder* holder,
            const std::string &label,
            int dimension,
            bool declaredByPlugin);

    KnobInt(KnobHolder* holder,
            const QString &label,
            int dimension,
            bool declaredByPlugin);

    void disableSlider();

    bool isSliderDisabled() const;

    bool isAutoFoldDimensionsEnabled() const { return false; };

    static const std::string & typeNameStatic();

    void setAsRectangle()
    {
        if (getDimension() == 4) {
            _isRectangle = true;
            disableSlider();
        }
    }

    bool isRectangle() const
    {
        return _isRectangle;
    }

public:

    virtual bool supportsInViewerContext() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return true;
    }

    void setIncrement(int incr, int index = 0);

    void setIncrement(const std::vector<int> &incr);

    const std::vector<int> &getIncrements() const;


Q_SIGNALS:


    void incrementChanged(double incr, int index = 0);

private:


    virtual bool canAnimate() const OVERRIDE FINAL;
    virtual const std::string & typeName() const OVERRIDE FINAL;

private:

    std::vector<int> _increments;
    bool _disableSlider;
    bool _isRectangle;
    static const std::string _typeNameStr;
};

/******************************KnobBool**************************************/

class KnobBool
    :  public KnobBoolBase
{
public:

    static KnobHelper * BuildKnob(KnobHolder* holder,
                                  const std::string &label,
                                  int dimension,
                                  bool declaredByPlugin = true)
    {
        return new KnobBool(holder, label, dimension, declaredByPlugin);
    }

    KnobBool(KnobHolder* holder,
             const std::string &label,
             int dimension,
             bool declaredByPlugin);

    KnobBool(KnobHolder* holder,
             const QString &label,
             int dimension,
             bool declaredByPlugin);

    /// Can this type be animated?
    /// BooleanParam animation may not be quite perfect yet,
    /// @see Curve::getValueAt() for the animation code.
    static bool canAnimateStatic()
    {
        return true;
    }

    static const std::string & typeNameStatic();
    virtual bool supportsInViewerContext() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return true;
    }

private:

    virtual bool canAnimate() const OVERRIDE FINAL;
    virtual const std::string & typeName() const OVERRIDE FINAL;

private:
    static const std::string _typeNameStr;
};

/******************************KnobDouble**************************************/

class KnobDouble
    :  public QObject, public KnobDoubleBase
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:


    static KnobHelper * BuildKnob(KnobHolder* holder,
                                  const std::string &label,
                                  int dimension,
                                  bool declaredByPlugin = true)
    {
        return new KnobDouble(holder, label, dimension, declaredByPlugin);
    }

    KnobDouble(KnobHolder* holder,
               const std::string &label,
               int dimension,
               bool declaredByPlugin );

    KnobDouble(KnobHolder* holder,
               const QString &label,
               int dimension,
               bool declaredByPlugin );

    virtual ~KnobDouble();

    virtual bool supportsInViewerContext() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return true;
    }

    void disableSlider();

    bool isSliderDisabled() const;

    void setCanAutoFoldDimensions(bool v) { _autoFoldEnabled = v; }

    bool isAutoFoldDimensionsEnabled() const { return _autoFoldEnabled; };

    const std::vector<double> &getIncrements() const;
    const std::vector<int> &getDecimals() const;

    void setIncrement(double incr, int index = 0);

    void setDecimals(int decis, int index = 0);

    void setIncrement(const std::vector<double> &incr);

    void setDecimals(const std::vector<int> &decis);

    static const std::string & typeNameStatic();

    Natron::ValueIsNormalizedEnum getValueIsNormalized(int dimension) const
    {
        return _valueIsNormalized[dimension];
    }

    void setValueIsNormalized(int dimension,
                              Natron::ValueIsNormalizedEnum state)
    {
        _valueIsNormalized[dimension] = state;
    }

    /**
     * @brief The axis along which a normalised default value of a dimension whose value is not normalised
     * (setDefaultValuesAreNormalized()) is denormalized: by default X for dimension 0 and Y for dimension 1.
     * A 1D size or position in Y (kOfxParamDoubleTypeY, kOfxParamDoubleTypeYAbsolute) sets eValueIsNormalizedY.
     **/
    void setDefaultValueAxis(int dimension,
                             Natron::ValueIsNormalizedEnum axis)
    {
        _defaultValueAxis[dimension] = axis;
    }

    Natron::ValueIsNormalizedEnum getDefaultValueAxis(int dimension) const
    {
        return _defaultValueAxis[dimension];
    }

    /**
     * @brief The axis that the default value of a dimension is normalised against, eValueIsNormalizedNone if the
     * default values are not normalised (getDefaultValuesAreNormalized()) or the dimension has no axis: the axis of the
     * value if it is normalised (getValueIsNormalized(): a param of a deprecated OpenFX Normalised type, whose default
     * is normalised as its value), else getDefaultValueAxis(). What a project saves for a user knob, a copy of a
     * plug-in's param (createDuplicateOnHolder()).
     **/
    Natron::ValueIsNormalizedEnum getDefaultValueIsNormalized(int dimension) const
    {
        if (!_defaultValuesAreNormalized) {
            return Natron::eValueIsNormalizedNone;
        }
        const Natron::ValueIsNormalizedEnum valueAxis = getValueIsNormalized(dimension);

        return (valueAxis != Natron::eValueIsNormalizedNone) ? valueAxis : _defaultValueAxis[dimension];
    }

    /**
     * @brief The default values are normalised (setDefaultValuesAreNormalized()), the one of dimension against axis
     * (setDefaultValueAxis()). eValueIsNormalizedNone makes the default values of every dimension not normalised,
     * unless dimension has no axis already (getDefaultValueIsNormalized()): then it changes nothing, so that the
     * states of a knob copied one dimension at a time are kept.
     **/
    void setDefaultValueIsNormalized(int dimension,
                                     Natron::ValueIsNormalizedEnum axis)
    {
        if (axis != Natron::eValueIsNormalizedNone) {
            _defaultValuesAreNormalized = true;
            _defaultValueAxis[dimension] = axis;
        } else if (getDefaultValueIsNormalized(dimension) != Natron::eValueIsNormalizedNone) {
            _defaultValuesAreNormalized = false;
        }
    }

    void setSpatial(bool spatial)
    {
        _spatial = spatial;
    }

    bool getIsSpatial() const
    {
        return _spatial;
    }

    /**
     * @brief Normalize the default values, set the _defaultValuesAreNormalized to true and
     * calls setDefaultValue with the good parameters.
     * Later when restoring the default values, this flag will be used to know whether we need
     * to denormalize the default stored values to the set the "live" values.
     * Hence this SHOULD NOT bet set for old deprecated < OpenFX 1.2 normalized parameters otherwise
     * they would be denormalized before being passed to the plug-in.
     *
     * If *all* the following conditions hold:
     * - this is a double value
     * - this is a non normalised spatial double parameter, i.e. kOfxParamPropDoubleType is set to one of
     *   - kOfxParamDoubleTypeX
     *   - kOfxParamDoubleTypeXAbsolute
     *   - kOfxParamDoubleTypeY
     *   - kOfxParamDoubleTypeYAbsolute
     *   - kOfxParamDoubleTypeXY
     *   - kOfxParamDoubleTypeXYAbsolute
     * - kOfxParamPropDefaultCoordinateSystem is set to kOfxParamCoordinatesNormalised
     * Knob<T>::resetToDefaultValue should denormalize
     * the default value, using the input size.
     * Input size be defined as the first available of:
     * - the RoD of the "Source" clip
     * - the RoD of the first non-mask non-optional input clip (in case there is no "Source" clip) (note that if these clips are not connected, you get the current project window, which is the default value for GetRegionOfDefinition)

     * see http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxParamPropDefaultCoordinateSystem
     * and http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#APIChanges_1_2_SpatialParameters
     **/
    void setDefaultValuesAreNormalized(bool normalized)
    {
        _defaultValuesAreNormalized = normalized;
    }

    /**
     * @brief Returns whether the default values are stored normalized or not.
     **/
    bool getDefaultValuesAreNormalized() const
    {
        return _defaultValuesAreNormalized;
    }

    /**
     * @brief Denormalize the given value according to the RoD of the attached effect's input's RoD.
     * WARNING: Can only be called once setValueIsNormalized has been called!
     **/
    double denormalize(int dimension, double time, double value) const;

    /**
     * @brief Normalize the given value according to the RoD of the attached effect's input's RoD.
     * WARNING: Can only be called once setValueIsNormalized has been called!
     **/
    double normalize(int dimension, double time, double value) const;

    void setHasHostOverlayHandle(bool handle);

    bool getHasHostOverlayHandle() const;

    virtual bool useHostOverlayHandle() const OVERRIDE { return getHasHostOverlayHandle(); }

    void setAsRectangle()
    {
        if (getDimension() == 4) {
            _isRectangle = true;
        }
    }

    bool isRectangle() const
    {
        return _isRectangle;
    }

Q_SIGNALS:

    void incrementChanged(double incr, int index = 0);

    void decimalsChanged(int deci, int index = 0);

private:

    virtual bool computeValuesHaveModifications(int dimension,
                                                const double& value,
                                                const double& defaultValue) const OVERRIDE FINAL;
    virtual bool canAnimate() const OVERRIDE FINAL;
    virtual const std::string & typeName() const OVERRIDE FINAL;

private:

    bool _spatial;
    bool _isRectangle;
    std::vector<double>  _increments;
    std::vector<int> _decimals;
    bool _disableSlider;
    bool _autoFoldEnabled;

    /// to support ofx deprecated normalizd params:
    /// the first and second dimensions of the double param( hence a pair ) have a normalized state.
    /// BY default they have eValueIsNormalizedNone
    /// if the double type is one of
    /// - kOfxParamDoubleTypeNormalisedX - normalised size wrt to the project's X dimension (1D only),
    /// - kOfxParamDoubleTypeNormalisedXAbsolute - normalised absolute position on the X axis (1D only)
    /// - kOfxParamDoubleTypeNormalisedY - normalised size wrt to the project's Y dimension(1D only),
    /// - kOfxParamDoubleTypeNormalisedYAbsolute - normalised absolute position on the Y axis (1D only)
    /// - kOfxParamDoubleTypeNormalisedXY - normalised to the project's X and Y size (2D only),
    /// - kOfxParamDoubleTypeNormalisedXYAbsolute - normalised to the projects X and Y size, and is an absolute position on the image plane,
    std::vector<Natron::ValueIsNormalizedEnum> _valueIsNormalized;
    // see setDefaultValueAxis()
    std::vector<Natron::ValueIsNormalizedEnum> _defaultValueAxis;

    ///For double params respecting the kOfxParamCoordinatesNormalised
    ///This tells us that only the default value is stored normalized.
    ///This SHOULD NOT bet set for old deprecated < OpenFX 1.2 normalized parameters.
    bool _defaultValuesAreNormalized;
    bool _hasHostOverlayHandle;
    static const std::string _typeNameStr;
};

/******************************KnobButton**************************************/

class KnobButton
    : public KnobBoolBase
{
public:

    static KnobHelper * BuildKnob(KnobHolder* holder,
                                  const std::string &label,
                                  int dimension,
                                  bool declaredByPlugin = true)
    {
        return new KnobButton(holder, label, dimension, declaredByPlugin);
    }

    KnobButton(KnobHolder* holder,
               const std::string &label,
               int dimension,
               bool declaredByPlugin);

    KnobButton(KnobHolder* holder,
               const QString &label,
               int dimension,
               bool declaredByPlugin);
    static const std::string & typeNameStatic();

    void setAsRenderButton()
    {
        _renderButton = true;
    }

    bool isRenderButton() const
    {
        return _renderButton;
    }

    // Trigger the knobChanged handler for this knob
    // Returns true if the knobChanged handler was caught and an action was done
    bool trigger();

    virtual bool supportsInViewerContext() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return true;
    }

    void setCheckable(bool b)
    {
        _checkable = b;
    }

    bool getIsCheckable() const
    {
        return _checkable;
    }

    void setAsToolButtonAction(bool b)
    {
        _isToolButtonAction = b;
    }

    bool getIsToolButtonAction() const
    {
        return _isToolButtonAction;
    }

private:


    virtual bool canAnimate() const OVERRIDE FINAL;
    virtual const std::string & typeName() const OVERRIDE FINAL;

private:
    static const std::string _typeNameStr;
    bool _renderButton;
    bool _checkable;
    bool _isToolButtonAction;
};

/******************************KnobChoice**************************************/

class KnobChoice
    : public QObject, public KnobIntBase
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:


    static KnobHelper * BuildKnob(KnobHolder* holder,
                                  const std::string &label,
                                  int dimension,
                                  bool declaredByPlugin = true)
    {
        return new KnobChoice(holder, label, dimension, declaredByPlugin);
    }

    KnobChoice(KnobHolder* holder,
               const std::string &label,
               int dimension,
               bool declaredByPlugin);

    KnobChoice(KnobHolder* holder,
               const QString &label,
               int dimension,
               bool declaredByPlugin);

    virtual ~KnobChoice();

    virtual bool supportsInViewerContext() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return true;
    }

    /**
     * @brief Fills-up the menu with the given entries and optionnally their tooltip.
     * @param entriesHelp Can either be empty, meaning no-tooltip or must be of the size of the entries.
     * @param mergingFunctor If not set, the internal menu will be completely reset and replaced with the given entries.
     * Otherwise the internal menu entries will be merged with the given entries according to this equality functor.
     * @param mergingData Can be passed when mergingFunctor is not null to speed up the comparisons.
     *
     * @param displayOrder The order in which menus show the entries: the indices of entries, each once
     * (OFX kOfxParamPropChoiceOrder). Empty, 0..n-1, or not such a permutation: the natural order. It only affects
     * the menus: the value of the knob is still the index in entries.
     *
     * @returns true if something changed, false otherwise.
     **/
    bool populateChoices(const std::vector<ChoiceOption> &entries,
                         const std::vector<int>& displayOrder = std::vector<int>());

    void resetChoices();

    /// The new entry is displayed last.
    void appendChoice( const ChoiceOption& entry);

    /// Change the display order of the current entries (see populateChoices()); emits populated() if it changed.
    void setDisplayOrder(const std::vector<int>& displayOrder);

    /// The indices of the entries, in the order in which menus show them (0..n-1 unless a display order is set).
    std::vector<int> getDisplayOrder_mt_safe() const;

    /// The display order that was set (populateChoices(), setDisplayOrder()), empty if there is none or if it
    /// is the natural order 0..n-1: the order to copy to another knob (a copy of a knob without an order has
    /// none either).
    std::vector<int> getExplicitDisplayOrder_mt_safe() const;

    bool isActiveEntryPresentInEntries() const;

    /**
     * @brief The saved option of a menu whose options come from the inputs or the host (not hasFixedOptions(), not a
     * StrChoice param or a view param, e.g. a layer menu), or of a menu with fixed options that has none yet (an option
     * that a script set before the plug-in's create instance action), which the menu doesn't have yet: the active entry,
     * selected once the options have it (findAndSetOldChoice()). Empty if there is none. The project files keep it:
     * ChoiceLabel in a .ntp (KnobSerialization), param.set() in a .py.
     **/
    std::string getPendingOptionID() const;

    std::vector<ChoiceOption> getEntries_mt_safe() const;
    ChoiceOption getEntry(int v) const;
    /// the ID of the entry index, empty if there is no such entry
    std::string getEntryID_mt_safe(int index) const;
    /// The option that the menu shows: the active entry (the one of the master if the knob is slaved), else the option at
    /// the value's index, without making it the active entry (a menu that was never set stays at its index when its
    /// options change). Not const: it reads the value (getValue()).
    ChoiceOption getActiveEntry();
    /// The active entry (the one of the master if the knob is slaved), empty if the menu was never set: what a copy of
    /// the knob gets (the clone functions), so that the copy of a menu that was never set isn't set either.
    ChoiceOption getActiveEntryIfSet() const;
    void setActiveEntry(const ChoiceOption& opt);
    /// A script (a Python project, a PyPlug) sets option, which the menu doesn't have, as an .ntp load restores a saved
    /// option (choiceRestorationId()): a menu restored by its saved index (eOptionRestorationSavedIndex) whose value is
    /// one of its options keeps the option at that index, and gets option back if the plug-in sets other options while
    /// the node is loaded (restoreSavedOption()); another menu keeps option as its active entry, which the options found
    /// later select (findAndSetOldChoice()), and gets the default value (or the first option) if its value is not one of
    /// its options. A menu that keeps a missing option (appendsMissingOptionAtLoad()) appends it and selects it instead,
    /// unless appends is false (any script that creates nodes but a Python project's, ChoiceParam::set()).
    void setMissingOptionFromScript(const ChoiceOption& option, bool appends = true);
    /// Gives the menu back an active entry that a value set has replaced (an undo, a reset: see ChoiceActiveEntryState).
    /// A set queued during a render makes the option of its value the active entry when the render is over: opt then
    /// replaces it again, unless more values were queued after this call, or the value is then other than
    /// valueAfterQueuedValues (-1: any value) (see onQueuedValuesDequeued()).
    void restoreActiveEntry(const ChoiceOption& opt, int valueAfterQueuedValues = -1);

    int getNumEntries() const;

    /// Can this type be animated?
    /// ChoiceParam animation may not be quite perfect yet,
    /// @see Curve::getValueAt() for the animation code.
    static bool canAnimateStatic()
    {
        return true;
    }

    static const std::string & typeNameStatic();
    std::string getHintToolTipFull() const;

    static int choiceMatch(const std::string& choice, const std::vector<ChoiceOption>& entries, ChoiceOption* matchedEntry);

    /**
     * @brief How a loaded project finds the saved option (choiceRestorationId(), choiceRestoration()).
     **/
    enum OptionRestorationEnum
    {
        // choiceMatch(): the option ID, else a similar ID or label. An option that is not found stays the active
        // entry (shown as missing in the menu), which the options set later select (e.g. a layer menu, whose options
        // come from the inputs). A missing option gives the default value (or the first option, if the default is
        // not one), as for a StrChoice param, so that the plug-in reads neither another option nor an index that is
        // not an option: when the plug-in or Natron sets options that don't have the selected one
        // (findAndSetOldChoice()), and at the load if the saved index is not an option. A load keeps a saved index
        // that is an option, as Natron 2.5, but only until the options are set again (the instance, the inputs):
        // then the missing option gives the default too.
        eOptionRestorationMatch = 0,
        // OFX StrChoice params, whose value is the option ID: "finds and selects the option with the
        // corresponding enum". An option that is not found (removed by the plug-in) gives the default
        // value, as the spec recommends. The default is not loaded from the project: it is an option index.
        // The saved ID matches exactly, else the only option ID that differs from it by letter case only (#2953), as
        // setValueFromID() matches it. When the options are set again (populateChoices()...), the selected option
        // and those of the keyframes match exactly: an option that the plug-in removed from an instance gives the
        // default too, and gets selected again if the plug-in appends it.
        eOptionRestorationExactIDOrDefault,
        // The value is an index that keeps its meaning when the options change: the view params of the Nuke
        // OFX extension (OfxViewChooserInstance, OfxViewPairInstance), whose options are the project's views
        // and whose value is a view index. A loaded project restores every dimension as a choice is restored, by
        // the saved option ID (the view name) and the saved index (restoreIndices()); a file that saved the
        // indices only keeps them. Setting the options again does not change the value: the owner remaps it
        // when the views change. An index that is not an option is shown and read as the first option (the
        // main view).
        eOptionRestorationIndex,
        // OFX Choice params whose plug-in gives no option IDs (kOfxParamPropChoiceEnum), with fixed options
        // (hasFixedOptions()): "plugins can change the *text* of options strings in new versions with no
        // compatibility impact, since the host should only store the index" (ofxParameter.rst). A loaded project
        // restores the saved index, whatever the text of its option now (#1876); a saved index that is not an option
        // falls back to the match of the saved option, as eOptionRestorationMatch, and to the default if that option
        // is missing (the plug-in removed options). The knobs are loaded before the
        // plug-in creates its instance and before the inputs are connected, and the plug-in may then set other
        // options: the saved option is kept (restoreSavedOption()) until the load has finished
        // (forgetSavedOption()), or until a value that the load didn't set. Setting the options again follows the
        // selected option as eOptionRestorationMatch does.
        eOptionRestorationSavedIndex
    };

    void setOptionRestoration(OptionRestorationEnum restoration)
    {
        _optionRestoration = restoration;
    }

    OptionRestorationEnum getOptionRestoration() const
    {
        return _optionRestoration;
    }

    /**
     * @brief The plug-in keeps the selected option when its new options lack it, appended after them (an OpenFX
     * Choice param with kNatronOfxParamPropChoiceKeepsMissingOption, as the layer menus of the Support library's
     * keepMissingOption): a load of eOptionRestorationMatch whose saved option is missing appends it to the options
     * and selects it, so that the plug-in reads that option and keeps it, as when the input loses the layer
     * (choiceRestoration(), setMissingOptionFromScript()). The options that the plug-in sets then replace it, and the
     * missing option stays the active entry if they lack it (findAndSetOldChoice()); if the plug-in sets none before
     * the load has finished, the option is removed again (removeMissingOptionAppendedAtLoad()). Off by default: the
     * value is then always one of the plug-in's options.
     **/
    void setAppendsMissingOptionAtLoad(bool append)
    {
        _appendsMissingOptionAtLoad = append;
    }

    bool appendsMissingOptionAtLoad() const
    {
        return _appendsMissingOptionAtLoad;
    }

    /**
     * @brief Keep the value when the options that the plug-in sets lack the selected option, as Natron 2.5 did, instead
     * of the default (findAndSetOldChoice()): for a menu of a project of Natron 2.5 or older (Node::loadKnob()), or that
     * a script other than a Python project's (a PyPlug, a toolset, loadPythonScript()) sets to an option that it lacks
     * (ChoiceParam::set()). The missing option stays the active entry, which the plug-in's options may have, until
     * selectOptionAtKeptValue().
     **/
    void setKeepsValueOfMissingOption(bool keep);

    /**
     * @brief On a node whose inputs are connected, once the plug-in has set its options (the end of a project load,
     * Node::forgetSavedChoiceOptions(), and the plug-in's getClipPreferences action after it): a menu that keeps its
     * value (setKeepsValueOfMissingOption()) and whose options come from its inputs selects the option at its value
     * if its option is still missing, as Natron 2.5 rendered it, so that a save keeps that option; a value that is not
     * an option gets the default; the menu no longer keeps its value. The keyframes whose index a script kept
     * (keepKeyframeIndex()), or an older file's keyframes on a node loaded without its input (forgetSavedOption()),
     * follow their options again, and get the default if their index is not an option. If onceOptionsSet, only once
     * the plug-in has set options while the node's inputs are connected (findAndSetOldChoice()): a plug-in may set
     * them in another action than getClipPreferences.
     **/
    void selectOptionAtKeptValue(bool onceOptionsSet = false);

    /**
     * @brief The keyframe of dimension at time keeps its index when the options change, as Natron 2.5 kept every
     * keyframe of a menu, until selectOptionAtKeptValue() on a node whose inputs are connected: for a keyframe that a
     * PyPlug or a Python project sets by its index while an input of the node is not connected (ChoiceParam), whose
     * index is that of the option of the plug-in's options for the connected inputs (a layer menu).
     **/
    void keepKeyframeIndex(int dimension, double time);

    /**
     * @brief index if it is the index of an option, else 0, the first option (for eOptionRestorationIndex: the main
     * view of a view param).
     **/
    int optionIndexOrFirst(int index) const;

    /// The option ID of each keyframe of each dimension, by keyframe time (ChoiceExtraData::_keyframeChoiceStrings)
    typedef KeyframeStrings KeyframeOptionIDs;

    /**
     * @brief The option ID of every keyframe, which a project saves next to the index curves: empty if no dimension is
     * animated, and for a view param (eOptionRestorationIndex), whose keyframes are view indices; "" for a keyframe
     * whose index is not an option.
     **/
    KeyframeOptionIDs getKeyframeOptionIDs() const;

    /**
     * @brief The inverse of getKeyframeOptionIDs(), for the keyframes whose time is in ids, as an undo puts them back:
     * a keyframe whose ID is not the option of its index keeps that ID (the option is missing), and gets its option if
     * the menu has it now. Nothing for a menu whose keyframes keep their indices (keyframesFollowOptionIDs()).
     * This is an edit (an undo, a paste): if a keyframe gets another index, the param changes, as for any set.
     **/
    void setKeyframeOptionIDs(const KeyframeOptionIDs& ids);

    /// The option of a keyframe, as a copy of the keyframe takes it to another param (copyKeyframeOptions())
    struct KeyframeOption
    {
        std::string id; // "" if its index is not an option
        bool missing = false; // the option is missing: the keyframe keeps it (it has another index meanwhile)

        bool operator==(const KeyframeOption& other) const
        {
            return (id == other.id) && (missing == other.missing);
        }
    };
    /// The options of the keyframes of a dimension, by keyframe time
    typedef std::map<double, KeyframeOption> KeyframeOptions;

    /**
     * @brief The option of each keyframe of dimension, which a copy of the keyframes to another param takes with their
     * indices (Paste Animation, the Curve Editor and Dope Sheet clipboards, OpenFX paramCopy), and gives to it with
     * pasteKeyframeOptions(). Empty if dimension is not animated, and for a view param, as getKeyframeOptionIDs().
     **/
    KeyframeOptions copyKeyframeOptions(int dimension) const;

    /**
     * @brief The keyframes of dimension at the times of options were copied from another param with their indices: each
     * one gets the option that it had there, if this param has it, and keeps it while it is missing if the other param
     * kept it so (copyKeyframeOptions()). A keyframe whose option this param doesn't have keeps its index. Nothing for a
     * menu whose keyframes keep their indices (setKeyframeOptionIDs()).
     **/
    void pasteKeyframeOptions(const KeyframeOptions& options, int dimension);

    /**
     * @brief A keyframe at time whose option optionID is not one of the options, as a loaded project has it (a Python
     * project, ChoiceParam.setValueAtTime()): the keyframe gets the default, or the first option, keeps optionID
     * (it gets the option if the plug-in adds it), and a warning goes to the load log: when the load has finished if an
     * input of the node is not connected (the option may come with it), as in an .ntp load (restoreKeyframeOptions()),
     * else now. For a menu whose options are known when the project loads (hasKnownOptions()).
     **/
    void setKeyframeOfMissingOption(double time, int dimension, const std::string& optionID);

    int choiceRestorationId(KnobChoice* knob, const std::string& optionID);
    /**
     * @brief The index of the only option whose label is exactly label; -1 if no option or several options have that
     * label. Natron 2.2 and older saved the label of a Choice option, not its enum (kOfxParamPropChoiceEnum): a
     * StrChoice param finds such a saved value by it (kNatronOfxParamHostPropRestoresChoiceAsStrChoice in ofxNatron.h:
     * "the option whose label equals it exactly, if exactly one option has that label").
     **/
    int uniqueLabelIndex_mt_safe(const std::string& label) const;
    // dimensionOptionIDs: the saved option ID of every dimension, for eOptionRestorationIndex (restoreIndices());
    // keyframeOptionIDs: the saved option IDs of the keyframes (restoreKeyframeOptions())
    void choiceRestoration( KnobChoice* knob, const std::string& optionID, int id,
                            const std::vector<std::string>& dimensionOptionIDs = std::vector<std::string>(),
                            const KeyframeOptionIDs& keyframeOptionIDs = KeyframeOptionIDs() );

    /**
     * @brief eOptionRestorationIndex: the values (indices) of every dimension, the animation, the visibility and the
     * enabled state of a loaded knob, a choice (choiceRestoration()) or an Int (the fallback of a view param on
     * hosts without view params), of the same dimension. optionIDs, if not empty, are the saved option IDs of the
     * dimensions (ChoiceExtraData::_dimensionChoiceStrings): each dimension that is not animated gets the option
     * that a choice gets from its saved option ID and index (restorationIndex_locked()), and keeps the saved
     * index if no option matches.
     **/
    void restoreIndices( KnobI* knob, const std::vector<std::string>& optionIDs = std::vector<std::string>() );

    /**
     * @brief The index of the option optionID, as setValueFromID() and the .ntp loader match it, or -1.
     **/
    int matchOption_mt_safe(const std::string& optionID) const;

    /**
     * @brief Whether optionID is one of the options, as setValueFromID() matches it.
     **/
    bool hasOption_mt_safe(const std::string& optionID) const
    {
        return matchOption_mt_safe(optionID) >= 0;
    }

    enum MissingOptionEnum
    {
        eMissingOptionUsingDefault = 0, // the default replaces it
        eMissingOptionUsingFirst, // the first option replaces it: the default is not one of the options
        eMissingOptionUnchanged, // the value stays used
        eMissingOptionUsingMainView // a view param (eOptionRestorationIndex): the main view replaces a removed view
    };

    /**
     * @brief The option optionID, from a project or Python, does not exist (#2072): print a warning, and write it in
     * the log, naming the node, the parameter, optionID and the option used instead (what).
     **/
    void warnMissingOption(const std::string& optionID, MissingOptionEnum what, const ChoiceOption& used,
                           bool inputNotConnected = false) const;

    /**
     * @brief As warnMissingOption(), for the keyframe at time of a loaded project: its option optionID does not exist,
     * or, if optionID is empty (a file that saved no option IDs), its index savedIndex is not an option. what is
     * eMissingOptionUsingDefault or eMissingOptionUsingFirst. inputNotConnected (for both): an input of the node is
     * not connected, the option may come with it, which the warning says instead of "does not exist".
     **/
    void warnMissingKeyframeOption(double time, const std::string& optionID, int savedIndex, MissingOptionEnum what,
                                   const ChoiceOption& used, bool inputNotConnected = false) const;

    /**
     * @brief When set the menu will have a "New" entry which the user can select to create a new entry on its own.
     **/
    void setHostCanAddOptions(bool add);

    bool getHostCanAddOptions() const;

    void setCascading(bool cascading)
    {
        _isCascading = cascading;
    }

    bool isCascading() const
    {
        return _isCascading;
    }

    /**
     * @brief Whether the options are fixed: an OpenFX Choice param whose options the plug-in only set when it described
     * it (not changed on the instance through kOfxParamPropChoiceOption, and without
     * kNatronOfxParamPropChoiceHostCanAddOptions). The options of other menus may come from the inputs (layer menus,
     * Shuffle) or from the host, and may not be there yet when a project is loaded. False by default, so also for
     * StrChoice params and Natron's own menus.
     **/
    void setFixedOptions(bool fixed)
    {
        _fixedOptions = fixed;
    }

    bool hasFixedOptions() const
    {
        return _fixedOptions;
    }

    /// An input of the node of the knob, neither a mask nor optional, is not connected: the options that the plug-in
    /// sets may still change (#3152)
    bool hasUnconnectedInput() const;

    /**
     * @brief Whether the options are known when a project loads: a StrChoice param
     * (eOptionRestorationExactIDOrDefault), or a menu with option IDs and fixed options (eOptionRestorationMatch,
     * hasFixedOptions()). A saved option that is not one of them was removed. The loader (restoreKeyframeOptions()),
     * the Python exporter (which writes the keyframes of such a menu by option ID) and ChoiceParam.setValueAtTime()
     * (which then calls setKeyframeOfMissingOption()) decide it here.
     **/
    bool hasKnownOptions() const
    {
        return (_optionRestoration == eOptionRestorationExactIDOrDefault) ||
               ( (_optionRestoration == eOptionRestorationMatch) && _fixedOptions );
    }

    /**
     * @brief eOptionRestorationSavedIndex: the menu was restored by its saved index, among the options that the
     * plug-in described; the plug-in now sets other options while the node is loaded: the saved option becomes the
     * active entry again, so that the new options find it as eOptionRestorationMatch does.
     **/
    void restoreSavedOption();

    /// The saved option that restoreSavedOption() gives back (a menu restored by its saved index, during a load, or
    /// set by a script to an option that it doesn't have, setMissingOptionFromScript()), empty if there is none.
    std::string getSavedOptionID() const;

    /**
     * @brief The load (of a project, a PyPlug, a pasted node...) has finished, its inputs connected: the saved option
     * of eOptionRestorationSavedIndex is not needed any more (Node::forgetSavedChoiceOptions()), nor are the saved
     * options of the keyframes that the load kept for the options that the plug-in sets (restoreKeyframeOptions()).
     * A keyframe whose saved option is still missing then gets the default, with a warning in the load log
     * (MissingKeyframeOption::defaultAtLoadEnd). A menu with fixed options whose active entry is still missing (the
     * load gave it the default, choiceRestoration()) gets a warning too. With removeAppendedOption, the missing option
     * that the load appended is removed first if the plug-in didn't keep it (removeMissingOptionAppendedAtLoad());
     * without, it stays, with its flag (a disabled instance: Node::isNodeDisabledIgnoringLifetime()). True if the value
     * changed: the caller tells the plug-in, which saw the old value.
     **/
    bool forgetSavedOption(bool removeAppendedOption);

    /**
     * @brief The load has finished (forgetSavedOption()), or it loaded the knobs of an instance that the plug-in has
     * already created and the plug-in has been told (a preset, Node::removeMissingOptionsNotKeptAfterLoad()): the
     * missing option that the load appended (setAppendsMissingOptionAtLoad()) is removed if the options are fixed (the
     * plug-in set none on the instance meanwhile), and the value is then the saved index if it is an option, else the
     * default, as when the load doesn't append it. Otherwise it stays one of the options until the plug-in sets them
     * again. True if the value changed, without telling the plug-in (a restoration): the caller tells it.
     **/
    bool removeMissingOptionAppendedAtLoad();

    // whether the load appended a missing option that removeMissingOptionAppendedAtLoad() hasn't handled yet
    bool hasMissingOptionAppendedAtLoad() const;

    /// set the KnobChoice value from the label
    ValueChangedReturnCodeEnum setValueFromID(const std::string & value,
                                                 int dimension,
                                                 bool turnOffAutoKeying = false);

    /// set the KnobChoice default value from the label
    void setDefaultValueFromID(const std::string & value, int dimension = 0);
    void setDefaultValueFromIDWithoutApplying(const std::string & value, int dimension = 0);

public Q_SLOTS:

    void onOriginalKnobPopulated();
    void onOriginalKnobEntriesReset();
    void onOriginalKnobEntryAppend();

Q_SIGNALS:

    void populated();
    void entriesReset();
    void entryAppended();

private:

    virtual void onKnobAboutToAlias(const KnobIPtr& slave) OVERRIDE FINAL;

    void findAndSetOldChoice();

    // Appends optionID, the missing saved option, to the options and returns its index, when the knob appends a
    // missing option at the load (setAppendsMissingOptionAtLoad()); savedIndex is the value that the load restored.
    // -1 otherwise. The caller holds _entriesMutex, emits entryAppended() once it has released it, then sets the value.
    int appendMissingOptionAtLoad_locked(const std::string& optionID, int savedIndex);
    // The options that the plug-in sets, or that the host copies, replace the option that the load appended. The
    // caller holds _entriesMutex.
    void forgetMissingOptionAppendedAtLoad_locked()
    {
        _missingOptionAppendedAtLoad = false;
        _savedIndexAtLoad = -1;
    }

    // the index of the entry that matches optionID (choiceMatch(), or for eOptionRestorationExactIDOrDefault the exact
    // ID, else, if caseInsensitive, the only ID that differs by letter case only), -1 if none; the caller holds
    // _entriesMutex
    int matchOption_locked(const std::string& optionID, ChoiceOption* matchedEntry, bool caseInsensitive = true) const;

    // isActiveEntryPresentInEntries(); the caller holds _entriesMutex
    bool isActiveEntryPresentInEntries_locked() const;

    // Whether the menu keeps an active entry that is not one of its options as pending (getPendingOptionID()): not a
    // menu restored by its index or a StrChoice param, and not a menu with fixed options, except one that has no option
    // yet; the caller holds _entriesMutex
    bool keepsPendingOption_locked() const;

    // restoreIndices(): each dimension that is not animated gets the option of its ID in optionIDs, if any
    // (restorationIndex_locked()), and keeps its index otherwise
    void restoreOptions(const std::vector<std::string>& optionIDs);

    // choiceRestoration(): each keyframe gets the option of its saved ID (keyframeOptionIDs), as the static value does
    // (choiceRestorationId()). A saved ID that is not an option is kept by the keyframe (_missingKeyframeOptions),
    // which, as the static value (choiceRestoration()), keeps the saved index if it is an option and gets the default
    // otherwise; a keyframe of a StrChoice param, whose value is its option ID, gets the default. If the options are
    // known when the project loads (a StrChoice param, or hasFixedOptions()), the default comes with a warning;
    // otherwise (the options may come later, e.g. from the inputs) the keyframe gets its option when they come
    // (remapKeyframeOptions()). A keyframe without a saved ID (an older file) keeps its index,
    // except in a StrChoice param, where an index that is not an option gives the default, with a warning. The
    // plug-in may set other options while the node loads (restoreSavedOption()): until the load has finished
    // (forgetSavedOption()), those indices are kept, and the keyframe of a menu restored by its saved index
    // (eOptionRestorationSavedIndex) finds its saved option, as the static value does; a kept index of an older file
    // that is still not an option then gets the default, with a warning (#2486).
    void restoreKeyframeOptions(const KeyframeOptionIDs& keyframeOptionIDs);

    // Whether the keyframes follow their option IDs when the options change (remapKeyframeOptions()): a menu whose
    // options have IDs (eOptionRestorationExactIDOrDefault, eOptionRestorationMatch). The keyframes of a menu restored
    // by its saved index (eOptionRestorationSavedIndex, "the host should only store the index") keep their indices,
    // while its static value follows its option when the plug-in sets the options again.
    bool keyframesFollowOptionIDs() const;

    // populateChoices() and resetChoices() of a menu whose keyframes follow their option IDs, whose options were
    // oldEntries: each keyframe gets the option of its ID (keyframeOptionID_locked()). If the new options don't have
    // it, the keyframe keeps its ID (_missingKeyframeOptions), so that it gets the option again when the plug-in adds
    // it back; meanwhile it has the default, as the value (findAndSetOldChoice()), or the first option, or keeps its
    // index while there are no options. A keyframe whose index was not an option keeps it. The curves get the new indices at once,
    // also during a render, where a set would be queued (the next change of the options must read them).
    // A restoration (the options changed, a load) changes the param silently; an edit (setKeyframeOptionIDs())
    // changes it as a set does: the plug-in, the callbacks and the expressions that read it get the new options.
    void remapKeyframeOptions(const std::vector<ChoiceOption>& oldEntries, bool isEdit = false);

    // The option ID of the keyframe of the dimension dim at time, whose value is index: the option that it keeps if it
    // has one, else the ID of entries[index] ("" if index is not an option); the caller holds _entriesMutex
    std::string keyframeOptionID_locked(int dim, double time, int index, const std::vector<ChoiceOption>& entries) const;
    // provisional, defaultAtLoadEnd: MissingKeyframeOption
    void setMissingKeyframeOption_locked(int dim, double time, const std::string& optionID, int index,
                                         bool provisional = false, bool defaultAtLoadEnd = false);
    void eraseMissingKeyframeOption_locked(int dim, double time);
    // MissingKeyframeOption::defaultAtLoadEnd of the keyframe of dim at time
    bool defaultAtLoadEnd_locked(int dim, double time) const;

    // the curve of the keyframes of dim: the GUI curve on the main thread while the sets are queued (it has their
    // keyframes, addQueuedKeyFrameToGuiCurve()), else the internal curve
    CurvePtr keyframeCurve(int dim) const;

    // _missingKeyframeOptions of other (dimension otherDimension, or each one if -1) in dimension (each one if -1), its
    // keyframe times shifted by offset, only those in range if not NULL: a copy of the keyframes of other. Whether it
    // changed.
    bool cloneMissingKeyframeOptions(KnobI* other, double offset, const RangeD* range, int dimension, int otherDimension);

    // How a loaded choice finds its option: savedIndex if its option is optionID, else the option that matches
    // optionID (matchOption_locked()), -1 if none; the caller holds _entriesMutex
    int restorationIndex_locked(int savedIndex, const std::string& optionID, ChoiceOption* matchedEntry) const;
    // whether index is the index of an option; the caller holds _entriesMutex
    bool isOption_locked(int index) const
    {
        return (index >= 0) && ( index < (int)_entries.size() );
    }
    // The option that replaces a missing one, as for an OFX StrChoice param ("it is recommended that the host use the
    // default value"): defaultIndex if it is an option, else the first option (what, if not NULL, says which one); -1
    // if there are no options. The caller holds _entriesMutex.
    int replacementIndex_locked(int defaultIndex, MissingOptionEnum* what) const;

    // A menu without an active option whose value is one of its options, and is not animated, gets the option at its
    // value, which it keeps when its options change: a group param made the alias of a node's menu (the Output Layer of
    // the ZMask PyPlug, which its script sets before the Invert node inside has its layers), when the alias is made and
    // when the node's menu first gets its options. Without an active entry, a refresh of the node's layers (an input
    // connected) kept the index, which then selected another layer (#2542).
    void selectOptionAtValueIfUnset();

    // displayOrder if it is a permutation of 0..nEntries-1 other than the identity, else an empty vector (the
    // natural order)
    static std::vector<int> validDisplayOrder(const std::vector<int>& displayOrder, std::size_t nEntries);

    virtual bool canAnimate() const OVERRIDE FINAL;
    virtual const std::string & typeName() const OVERRIDE FINAL;
    virtual void handleSignalSlotsForAliasLink(const KnobIPtr& alias, bool connect) OVERRIDE FINAL;
    virtual void onInternalValueChanged(int dimension, double time, ViewSpec view) OVERRIDE FINAL;
    virtual void cloneExtraData(KnobI* other, int dimension = -1, int otherDimension = -1) OVERRIDE FINAL;
    // a menu reset to its default is as a new one: never set if its default is the first option, else set to its
    // default option
    virtual void onDefaultValueRestored(int dimension) OVERRIDE FINAL;
    // onDefaultValueRestored() on the main thread
    void restoreDefaultActiveEntry();
    virtual void onQueuedValuesDequeued(std::size_t queuedCount) OVERRIDE FINAL;
    // the value of the first dimension, not a master's
    int getOwnValue();
    // the active entry of a clone (the clone functions): returns whether it changed
    bool cloneActiveEntry(const KnobChoice* other, int dimension, int otherDimension);

    virtual bool cloneExtraDataAndCheckIfChanged(KnobI* other, int dimension = -1, int otherDimension = -1) OVERRIDE FINAL;
    virtual void cloneExtraData(KnobI* other, double offset, const RangeD* range, int dimension = -1, int otherDimension = -1) OVERRIDE FINAL;
    virtual void keyframeSet_virtual(int dimension, double time) OVERRIDE FINAL;
    virtual void keyframeRemoved_virtual(int dimension, double time) OVERRIDE FINAL;
    virtual void animationRemoved_virtual(int dimension) OVERRIDE FINAL;
    virtual void keyframeMoved_virtual(int dimension, double oldTime, const KeyFrame& newKey) OVERRIDE FINAL;
    virtual void keyframesCloned_virtual(int dimension, const Curve& curve) OVERRIDE FINAL;

private:

    // protects _entries and the members below that say so. Never the _entriesMutex of two menus at once (cloning
    // another menu reads its state first)
    mutable QMutex _entriesMutex;
    std::vector<ChoiceOption> _entries;
    std::vector<int> _displayOrder; // protected by _entriesMutex; empty: the natural order (never the identity)
    ChoiceOption _currentEntry; // protected by _entriesMutex
    // restoreActiveEntry() during a render: the entry, and the number of values queued then (0: none), protected by
    // _entriesMutex
    ChoiceOption _entryAfterQueuedValues;
    int _valueAfterQueuedValues = -1; // the value for which it is given back (-1: any)
    std::size_t _queuedValuesAtRestore = 0;
    bool _addNewChoice;
    static const std::string _typeNameStr;
    bool _isCascading;
    bool _fixedOptions; // setFixedOptions()
    std::string _savedOptionID; // restoreSavedOption(), protected by _entriesMutex
    // the load replaced the missing active entry by the default (choiceRestoration(), setMissingOptionFromScript()):
    // a warning when the load has finished if it is still missing in fixed options (forgetSavedOption()); protected by
    // _entriesMutex
    bool _missingAtLoad = false;
    bool _appendsMissingOptionAtLoad = false; // setAppendsMissingOptionAtLoad()
    bool _keepsValueOfMissingOption = false; // setKeepsValueOfMissingOption(); protected by _entriesMutex
    // a keyframe keeps its index (keepKeyframeIndex(), forgetSavedOption()) until selectOptionAtKeptValue(); protected
    // by _entriesMutex
    bool _hasKeptKeyframeIndices = false;
    // findAndSetOldChoice() ran while the node's inputs were connected, since the last selectOptionAtKeptValue();
    // protected by _entriesMutex
    bool _optionsSetWithInputsConnected = false;
    // the last entry is the missing option that the load appended (appendMissingOptionAtLoad_locked()), and the value
    // that the load restored; protected by _entriesMutex
    bool _missingOptionAppendedAtLoad = false;
    int _savedIndexAtLoad = -1;
    bool _restoringValue; // the value is set by a restoration (RestoringValueScope), main thread only

    // A keyframe whose option is missing (the plug-in removed it, or a loaded project has an option that the menu
    // doesn't have, yet) keeps the ID of its option, as the value keeps _currentEntry: by dimension and keyframe time,
    // that ID and the index that the keyframe has meanwhile. The entry follows its keyframe when it moves or is copied
    // (keyframeMoved_virtual(), cloneMissingKeyframeOptions()), and goes when the keyframe is removed or set, whatever
    // the value, except by a restoration (keyframeSet_virtual(), keyframeRemoved_virtual()); when the curve is replaced
    // (keyframesCloned_virtual()), it stays if the new curve has the same keyframe. It is only used while the keyframe
    // has that index.
    struct MissingKeyframeOption
    {
        std::string id;
        int index = -1;
        // The load keeps the saved option of a keyframe, or its index if id is empty (an older file), for the options
        // that the plug-in may set while the node loads (restoreKeyframeOptions()): the option may not be missing.
        // Not copied to another knob; forgetSavedOption() removes it.
        bool provisional = false;
        // The saved index of a menu restored by its saved index is not an option of the describe: the keyframe keeps
        // it while the node loads, and gets the default, with a warning, if the option is still missing when the load
        // has finished (forgetSavedOption()), as a removed option does.
        bool defaultAtLoadEnd = false;
        // The load gave the keyframe the default, as its option is not one of the options of the menu, while an input
        // was not connected (restoreKeyframeOptions(), setKeyframeOfMissingOption()): the warning comes when the load
        // has finished (forgetSavedOption()), if the option is still missing then, as for the value. Not copied to
        // another knob.
        bool warnAtLoadEnd = false;

        bool operator==(const MissingKeyframeOption& other) const
        {
            return (id == other.id) && (index == other.index) && (provisional == other.provisional) &&
                   (defaultAtLoadEnd == other.defaultAtLoadEnd) && (warnAtLoadEnd == other.warnAtLoadEnd);
        }
    };
    std::vector<std::map<double, MissingKeyframeOption> > _missingKeyframeOptions; // protected by _entriesMutex

    // the value changes in the scope are a restoration's: they keep _savedOptionID
    class RestoringValueScope
    {
    public:
        explicit RestoringValueScope(KnobChoice* knob)
            : _knob(knob)
            , _previous(knob->_restoringValue)
        {
            _knob->_restoringValue = true;
        }

        ~RestoringValueScope()
        {
            _knob->_restoringValue = _previous;
        }

        RestoringValueScope(const RestoringValueScope&) = delete;
        RestoringValueScope& operator=(const RestoringValueScope&) = delete;

    private:
        KnobChoice* _knob;
        bool _previous;
    };
    OptionRestorationEnum _optionRestoration; // set when the knob is created
};

/**
 * @brief The option IDs of the keyframes of choice params (KnobChoice::getKeyframeOptionIDs()), which an undo command
 * records before it changes their keyframes, and gives back after it has put the keyframes back: a keyframe keeps the
 * option that is missing, as it does when it is moved.
 **/
class ChoiceKeyframeOptionStates
{
public:
    /// Records the option IDs of the keyframes of knob, if it is a choice param that it has not recorded yet
    void record(const KnobIPtr& knob);

    /// KnobChoice::setKeyframeOptionIDs() of each recorded knob that still exists
    void restore() const;

private:
    struct Record
    {
        KnobIWPtr knob;
        KnobChoice::KeyframeOptionIDs ids;
    };
    std::vector<Record> _records;
};

/**
 * @brief The active entry of a choice param as it is (KnobChoice::getActiveEntryIfSet(), empty if the menu was never
 * set), which an undo command records before it changes the value, and gives back after it has set the old value back:
 * setValue() makes the option of the value the active entry (KnobChoice::onInternalValueChanged()), so that a menu that
 * was never set would become a set one, and a menu would lose the missing option that it keeps (e.g. a layer of an
 * input that is not connected).
 **/
class ChoiceActiveEntryState
{
public:
    /// Records the active entry of knob, if it is a choice param, unless it was recorded already
    void record(const KnobIPtr& knob);

    /// Gives the recorded knob, if it still exists and is not animated, its recorded active entry
    void restore() const;

private:
    KnobIWPtr _knob;
    ChoiceOption _entry;
    bool _recorded = false;
};

/******************************KnobSeparator**************************************/

class KnobSeparator
    : public KnobBoolBase
{
public:

    static KnobHelper * BuildKnob(KnobHolder* holder,
                                  const std::string &label,
                                  int dimension,
                                  bool declaredByPlugin = true)
    {
        return new KnobSeparator(holder, label, dimension, declaredByPlugin);
    }

    KnobSeparator(KnobHolder* holder,
                  const std::string &label,
                  int dimension,
                  bool declaredByPlugin);

    KnobSeparator(KnobHolder* holder,
                  const QString &label,
                  int dimension,
                  bool declaredByPlugin);
    static const std::string & typeNameStatic();
    virtual bool supportsInViewerContext() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return true;
    }

private:


    virtual bool canAnimate() const OVERRIDE FINAL;
    virtual const std::string & typeName() const OVERRIDE FINAL;

private:
    static const std::string _typeNameStr;
};

/******************************RGBA_KNOB**************************************/

/**
 * @brief A color knob with of variable dimension. Each color is a double ranging in [0. , 1.]
 * In dimension 1 the knob will have a single channel being a gray-scale
 * In dimension 3 the knob will have 3 channel R,G,B
 * In dimension 4 the knob will have R,G,B and A channels.
 **/
class KnobColor
    :  public QObject, public KnobDoubleBase
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:

    static KnobHelper * BuildKnob(KnobHolder* holder,
                                  const std::string &label,
                                  int dimension,
                                  bool declaredByPlugin = true)
    {
        return new KnobColor(holder, label, dimension, declaredByPlugin);
    }

    KnobColor(KnobHolder* holder,
              const std::string &label,
              int dimension,
              bool declaredByPlugin);

    KnobColor(KnobHolder* holder,
              const QString &label,
              int dimension,
              bool declaredByPlugin);
    static const std::string & typeNameStatic();

    bool areAllDimensionsEnabled() const;

    void activateAllDimensions()
    {
        Q_EMIT mustActivateAllDimensions();
    }

    void setPickingEnabled(bool enabled)
    {
        Q_EMIT pickingEnabled(enabled);
    }

    /**
     * @brief When simplified, the GUI of the knob should not have any spinbox and sliders but just a label to click and openup a color dialog
     **/
    void setSimplified(bool simp);
    bool isSimplified() const;

    virtual bool supportsInViewerContext() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return true;
    }

public Q_SLOTS:

    void onDimensionSwitchToggled(bool b);

Q_SIGNALS:

    void pickingEnabled(bool);

    void minMaxChanged(double mini, double maxi, int index = 0);

    void displayMinMaxChanged(double mini, double maxi, int index = 0);

    void mustActivateAllDimensions();

private:


    virtual bool canAnimate() const OVERRIDE FINAL;
    virtual const std::string & typeName() const OVERRIDE FINAL;

private:
    bool _allDimensionsEnabled;
    bool _simplifiedMode;
    static const std::string _typeNameStr;
};

/******************************KnobString**************************************/


class KnobString
    : public AnimatingKnobStringHelper
{
public:


    static KnobHelper * BuildKnob(KnobHolder* holder,
                                  const std::string &label,
                                  int dimension,
                                  bool declaredByPlugin = true)
    {
        return new KnobString(holder, label, dimension, declaredByPlugin);
    }

    KnobString(KnobHolder* holder,
               const std::string &label,
               int dimension,
               bool declaredByPlugin);

    KnobString(KnobHolder* holder,
               const QString &label,
               int dimension,
               bool declaredByPlugin);

    virtual ~KnobString();

    /// Can this type be animated?
    /// String animation consists in setting constant strings at
    /// each keyframe, which are valid until the next keyframe.
    /// It can be useful for titling/subtitling.
    static bool canAnimateStatic()
    {
        return true;
    }

    static const std::string & typeNameStatic();

    void setAsMultiLine()
    {
        _multiLine = true;
    }

    void setUsesRichText(bool useRichText)
    {
        _richText = useRichText;
    }

    bool isMultiLine() const
    {
        return _multiLine;
    }

    bool usesRichText() const
    {
        return _richText;
    }

    void setAsCustomHTMLText(bool custom)
    {
        _customHtmlText = custom;
    }

    bool isCustomHTMLText() const
    {
        return _customHtmlText;
    }

    void setAsLabel();

    bool isLabel() const
    {
        return _isLabel;
    }

    void setAsCustom()
    {
        _isCustom = true;
    }

    bool isCustomKnob() const
    {
        return _isCustom;
    }

    virtual bool supportsInViewerContext() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return !_multiLine;
    }

    /// What is wrong in a value that a script sets, "" if nothing: then the Python API raises ValueError
    typedef std::function<std::string(const std::string& value)> ValueError;
    void setValueError(const ValueError& valueError)
    {
        _valueError = valueError;
    }

    std::string getValueError(const std::string& value) const
    {
        return _valueError ? _valueError(value) : std::string();
    }

    /// The value is a GPU API order (GPUApiList), which the GUI edits as a list
    void setAsGPUApiOrder(const ValueError& valueError)
    {
        _isGPUApiOrder = true;
        _valueError = valueError;
    }

    bool isGPUApiOrder() const
    {
        return _isGPUApiOrder;
    }

    /**
     * @brief Whether the text, as a Python callback (onParamChanged...), must be a function name: it was read from a
     * file that Natron 2.6 or later saved (a project, a node copy, a preset, a PyPlug), and it is then never run
     * otherwise. Any other text runs as in Natron 2.5, which evaluated any expression: one from a file of Natron 2.5
     * or older, or set from the GUI or the Python API (NATRON_PYTHON_NAMESPACE::getFunctionArguments()).
     **/
    bool isCallbackNameOnly() const
    {
        return _callbackNameOnly;
    }

    void setCallbackNameOnly(bool nameOnly)
    {
        _callbackNameOnly = nameOnly;
    }

    /// The text, as a Python callback, and in nameOnly (if not null) isCallbackNameOnly()
    std::string getCallback(bool* nameOnly)
    {
        if (nameOnly) {
            *nameOnly = _callbackNameOnly;
        }

        return getValue();
    }

private:

    virtual bool canAnimate() const OVERRIDE FINAL;
    virtual const std::string & typeName() const OVERRIDE FINAL;

private:
    static const std::string _typeNameStr;
    bool _multiLine;
    bool _richText;
    bool _customHtmlText;
    bool _isLabel;
    bool _isCustom;
    bool _isGPUApiOrder = false;
    ValueError _valueError;
    std::atomic<bool> _callbackNameOnly{false}; // read on render threads (the render callbacks)
};

/******************************KnobBytes**************************************/

/**
 * @brief Opaque binary data: the value of an OFX 1.5 Bytes parameter (kOfxParamTypeBytes), "a Plug-in defined
 * opaque data parameter". The value is a std::string used as a byte container: it holds any bytes, including NUL
 * bytes, and is not text (never convert it to a QString). Storing it in a Knob<std::string> gives the knob's value
 * mutex, undo, copy/paste, clone and links, as for the other knobs. The knob doesn't animate, has no expression
 * in practice (the value is not text), and has its own serialization (base64 in the project, see
 * ValueSerialization).
 **/
class KnobBytes
    : public KnobStringBase
{
public:

    static KnobHelper * BuildKnob(KnobHolder* holder,
                                  const std::string &label,
                                  int dimension,
                                  bool declaredByPlugin = true)
    {
        return new KnobBytes(holder, label, dimension, declaredByPlugin);
    }

    KnobBytes(KnobHolder* holder,
              const std::string &label,
              int dimension,
              bool declaredByPlugin);

    virtual ~KnobBytes();

    static bool canAnimateStatic()
    {
        return false;
    }

    static const std::string & typeNameStatic();

    /**
     * @brief The largest value, in bytes. Larger values are refused (kOfxStatErrMemory for OFX): the undo
     * commands hold the value in a QByteArray, and the project holds it in base64, whose size must fit in
     * a Qt 5 QByteArray (less than INT_MAX bytes).
     **/
    static std::size_t maxLength();

    /**
     * @brief The largest total of the values that a Python script (PyPlug export) holds: in hexadecimal, in a QString
     * (2 characters per byte, 2 bytes per character), which must fit in less than INT_MAX bytes with the rest of the
     * script.
     **/
    static std::size_t maxExportLength();

    /**
     * @brief The text that holds a value in the project: kSerializationPrefix, then the data in base64. The knob
     * is saved as a String knob with this value (see KnobSerialization::save()), the knob layout of Natron 2.5.
     **/
    static std::string encodeForSerialization(const std::string& data);

    /// true if text was made by encodeForSerialization() (it starts with its prefix)
    static bool isSerializedBytes(const std::string& text);

    /// the value held by the text of a project, or false if the text was not made by encodeForSerialization() or is
    /// not valid base64 (data is then empty)
    static bool decodeFromSerialization(const std::string& text, std::string* data);

    /// A value of a string knob in a Variant (undo commands): a QByteArray for KnobBytes (the raw bytes),
    /// a QString for the other string knobs.
    static void stringToVariant(const KnobI* knob, const std::string& value, Variant* variant);
    static std::string stringFromVariant(const KnobI* knob, const Variant& variant);

private:

    virtual bool canAnimate() const OVERRIDE FINAL;
    virtual const std::string & typeName() const OVERRIDE FINAL;

private:
    static const std::string _typeNameStr;
    static const std::string _serializationPrefix;
};

/******************************KnobGroup**************************************/
class KnobGroup
    :  public QObject, public KnobBoolBase
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

    std::vector<KnobIWPtr> _children;
    bool _isTab;
    bool _isToolButton;
    bool _isDialog;

public:

    static KnobHelper * BuildKnob(KnobHolder* holder,
                                  const std::string &label,
                                  int dimension,
                                  bool declaredByPlugin = true)
    {
        return new KnobGroup(holder, label, dimension, declaredByPlugin);
    }

    KnobGroup(KnobHolder* holder,
              const std::string &label,
              int dimension,
              bool declaredByPlugin);

    KnobGroup(KnobHolder* holder,
              const QString &label,
              int dimension,
              bool declaredByPlugin);

    void addKnob(const KnobIPtr& k);
    void removeKnob(KnobI* k);

    bool moveOneStepUp(KnobI* k);
    bool moveOneStepDown(KnobI* k);

    void insertKnob(int index, const KnobIPtr& k);

    std::vector<KnobIPtr> getChildren() const;

    void setAsTab();

    bool isTab() const;

    void setAsToolButton(bool b);
    bool getIsToolButton() const;

    void setAsDialog(bool b);
    bool getIsDialog() const;

    static const std::string & typeNameStatic();

private:

    virtual bool canAnimate() const OVERRIDE FINAL;
    virtual const std::string & typeName() const OVERRIDE FINAL;

private:

    static const std::string _typeNameStr;
};


/******************************PAGE_KNOB**************************************/

class KnobPage
    :  public QObject, public KnobBoolBase
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:

    static KnobHelper * BuildKnob(KnobHolder* holder,
                                  const std::string &label,
                                  int dimension,
                                  bool declaredByPlugin = true)
    {
        return new KnobPage(holder, label, dimension, declaredByPlugin);
    }

    KnobPage(KnobHolder* holder,
             const std::string &label,
             int dimension,
             bool declaredByPlugin);

    KnobPage(KnobHolder* holder,
             const QString &label,
             int dimension,
             bool declaredByPlugin);

    void addKnob(const KnobIPtr& k);

    void setAsToolBar(bool b)
    {
        _isToolBar = b;
    }

    bool getIsToolBar() const
    {
        return _isToolBar;
    }

    bool moveOneStepUp(KnobI* k);
    bool moveOneStepDown(KnobI* k);

    void removeKnob(KnobI* k);

    void insertKnob(int index, const KnobIPtr& k);

    std::vector<KnobIPtr>  getChildren() const;
    static const std::string & typeNameStatic();

private:
    virtual bool canAnimate() const OVERRIDE FINAL;
    virtual const std::string & typeName() const OVERRIDE FINAL;

private:

    bool _isToolBar;
    std::vector<KnobIWPtr> _children;
    static const std::string _typeNameStr;
};


/******************************KnobParametric**************************************/

class KnobParametric
    :  public QObject, public KnobDoubleBase
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

    // protects the brackets of changes of the curves (beginCurvesChanges()): _curvesChangesBrackets and
    // _curvesChangedInBrackets; not held while the curves are called (each curve has its own lock)
    mutable QMutex _curvesMutex;
    std::vector<CurvePtr> _curves, _defaultCurves;
    std::vector<RGBAColourD> _curvesColor;
    // The brackets of beginCurvesChanges() and the curves changed in them, whose curveChanged() signal is emitted when
    // the outermost bracket ends. Unlike the value changes that KnobHelper collects, which are only those of the thread
    // that opened the bracket, the signal is deferred on every thread: it only tells the interface to redraw the
    // curves, which it does once, at the end.
    int _curvesChangesBrackets;
    std::set<int> _curvesChangedInBrackets;
public:

    static KnobHelper * BuildKnob(KnobHolder* holder,
                                  const std::string &label,
                                  int dimension,
                                  bool declaredByPlugin = true)
    {
        return new KnobParametric(holder, label, dimension, declaredByPlugin);
    }

    KnobParametric(KnobHolder* holder,
                   const std::string &label,
                   int dimension,
                   bool declaredByPlugin );

    KnobParametric(KnobHolder* holder,
                   const QString &label,
                   int dimension,
                   bool declaredByPlugin );

    void setPeriodic(bool periodic);
    void setCurveColor(int dimension, double r, double g, double b);

    void getCurveColor(int dimension, double* r, double* g, double* b);

    void setParametricRange(double min, double max);

    void setDefaultCurvesFromCurves();

    std::pair<double, double> getParametricRange() const WARN_UNUSED_RETURN;
    CurvePtr getParametricCurve(int dimension) const;
    CurvePtr getDefaultParametricCurve(int dimension) const;
    Natron::StatusEnum addControlPoint(Natron::ValueChangedReasonEnum reason, int dimension, double key, double value, Natron::KeyframeTypeEnum interpolation = Natron::KeyframeTypeEnum::eKeyframeTypeSmooth) WARN_UNUSED_RETURN;
    Natron::StatusEnum addControlPoint(Natron::ValueChangedReasonEnum reason, int dimension, double key, double value, double leftDerivative, double rightDerivative, Natron::KeyframeTypeEnum interpolation = Natron::KeyframeTypeEnum::eKeyframeTypeSmooth) WARN_UNUSED_RETURN;
    Natron::StatusEnum getValue(int dimension, double parametricPosition, double *returnValue) const WARN_UNUSED_RETURN;
    Natron::StatusEnum getNControlPoints(int dimension, int *returnValue) const WARN_UNUSED_RETURN;
    Natron::StatusEnum getNthControlPoint(int dimension,
                                  int nthCtl,
                                  double *key,
                                  double *value) const WARN_UNUSED_RETURN;
    Natron::StatusEnum getNthControlPoint(int dimension,
                                  int nthCtl,
                                  double *key,
                                  double *value,
                                  double *leftDerivative,
                                  double *rightDerivative) const WARN_UNUSED_RETURN;

    Natron::StatusEnum setNthControlPointInterpolation(Natron::ValueChangedReasonEnum reason,
                                               int dimension,
                                               int nThCtl,
                                               Natron::KeyframeTypeEnum interpolation) WARN_UNUSED_RETURN;

    Natron::StatusEnum setNthControlPoint(Natron::ValueChangedReasonEnum reason,
                                  int dimension,
                                  int nthCtl,
                                  double key,
                                  double value) WARN_UNUSED_RETURN;

    Natron::StatusEnum setNthControlPoint(Natron::ValueChangedReasonEnum reason,
                                  int dimension,
                                  int nthCtl,
                                  double key,
                                  double value,
                                  double leftDerivative,
                                  double rightDerivative) WARN_UNUSED_RETURN;


    Natron::StatusEnum deleteControlPoint(Natron::ValueChangedReasonEnum reason, int dimension, int nthCtl) WARN_UNUSED_RETURN;
    Natron::StatusEnum deleteAllControlPoints(Natron::ValueChangedReasonEnum reason, int dimension) WARN_UNUSED_RETURN;
    static const std::string & typeNameStatic() WARN_UNUSED_RETURN;

    void saveParametricCurves(std::list<Curve >* curves) const;

    void loadParametricCurves(const std::list<Curve > & curves);

    /**
     * @brief A bracket of changes of the control points (see KnobI::beginCurvesChanges()): until the outermost bracket
     * ends, the derivatives of the curves are refreshed once, and curveChanged() is emitted once for each curve that
     * changed, at the end (a curve sampled from an image may set one control point per pixel).
     **/
    virtual void beginCurvesChanges() OVERRIDE FINAL;
    virtual bool endCurvesChanges() OVERRIDE FINAL;

Q_SIGNALS:


    ///emitted when the state of a curve changed at the indicated dimension
    void curveChanged(int);

    void curveColorChanged(int);

private:

    virtual void onKnobAboutToAlias(const KnobIPtr& slave) OVERRIDE FINAL;
    virtual void resetExtraToDefaultValue(int dimension) OVERRIDE FINAL;
    virtual bool hasModificationsVirtual(int dimension) const OVERRIDE FINAL;
    virtual bool canAnimate() const OVERRIDE FINAL;
    virtual const std::string & typeName() const OVERRIDE FINAL;
    virtual void cloneExtraData(KnobI* other, int dimension = -1, int otherDimension = -1) OVERRIDE FINAL;
    virtual bool cloneExtraDataAndCheckIfChanged(KnobI* other, int dimension = -1, int otherDimension = -1) OVERRIDE FINAL;
    virtual void cloneExtraData(KnobI* other, double offset, const RangeD* range, int dimension = -1, int otherDimension = -1) OVERRIDE FINAL;
    /// emits curveChanged(dimension), or, in a bracket of changes (beginCurvesChanges()), at its end
    void notifyCurveChanged(int dimension);
    static const std::string _typeNameStr;
};

/**
 * @brief A Table containing strings. The number of columns is static.
 **/
class KnobTable
    : public QObject, public KnobStringBase
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:
    KnobTable(KnobHolder* holder,
              const std::string &description,
              int dimension,
              bool declaredByPlugin);

    KnobTable(KnobHolder* holder,
              const QString &description,
              int dimension,
              bool declaredByPlugin);

    virtual ~KnobTable();

    void getTable(std::list<std::vector<std::string> >* table);
    void getTableSingleCol(std::list<std::string>* table);

    void decodeFromKnobTableFormat(const std::string& value, std::list<std::vector<std::string> >* table);
    std::string encodeToKnobTableFormat(const std::list<std::vector<std::string> >& table);
    std::string encodeToKnobTableFormatSingleCol(const std::list<std::string>& table);

    void setTable(const std::list<std::vector<std::string> >& table);
    void setTableSingleCol(const std::list<std::string>& table);
    void appendRow(const std::vector<std::string>& row);
    void appendRowSingleCol(const std::string& row);
    void insertRow(int index, const std::vector<std::string>& row);
    void insertRowSingleCol(int index, const std::string& row);
    void removeRow(int index);

    virtual int getColumnsCount() const = 0;
    virtual std::string getColumnLabel(int col) const = 0;
    virtual bool isCellEnabled(int row, int col, const QStringList& values) const = 0;
    virtual bool isCellBracketDecorated(int /*row*/,
                                        int /*col*/) const
    {
        return false;
    }

    virtual bool isColumnEditable(int /*col*/)
    {
        return true;
    }

    virtual bool useEditButton() const
    {
        return true;
    }

private:


    virtual bool canAnimate() const OVERRIDE FINAL
    {
        return false;
    }
};

class KnobLayers
    : public KnobTable
{
    Q_DECLARE_TR_FUNCTIONS(KnobLayers)

public:

    static KnobHelper * BuildKnob(KnobHolder* holder,
                                  const std::string &label,
                                  int dimension,
                                  bool declaredByPlugin = true)
    {
        return new KnobLayers(holder, label, dimension, declaredByPlugin);
    }

    KnobLayers(KnobHolder* holder,
               const std::string &description,
               int dimension,
               bool declaredByPlugin)
        : KnobTable(holder, description, dimension, declaredByPlugin)
    {
    }

    virtual ~KnobLayers()
    {
    }

    virtual int getColumnsCount() const OVERRIDE FINAL
    {
        return 2;
    }

    virtual std::string getColumnLabel(int col) const OVERRIDE FINAL
    {
        if (col == 0) {
            return tr("Name").toStdString();
        } else if (col == 1) {
            return tr("Channels").toStdString();
        } else {
            return std::string();
        }
    }

    virtual bool isCellEnabled(int /*row*/,
                               int /*col*/,
                               const QStringList& /*values*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return true;
    }

    virtual bool isColumnEditable(int col) OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        if (col == 1) {
            return false;
        }

        return true;
    }

    static const std::string & typeNameStatic() WARN_UNUSED_RETURN;

private:

    virtual const std::string & typeName() const OVERRIDE FINAL
    {
        return typeNameStatic();
    }

    static const std::string _typeNameStr;
};

/**
 * @brief A copy of the values, animation and expressions of a knob that holds values (int, bool, double,
 * choice, string, bytes, parametric, color, path, layers, file), with no holder, made with KnobI::clone(): the
 * undo commands restore it with KnobI::cloneAndUpdateGui(). Returns NULL for another type of knob.
 **/
KnobIPtr createKnobCopy(const KnobIPtr & originalKnob);

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_KNOBTYPES_H
