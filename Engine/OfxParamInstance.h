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

#ifndef NATRON_ENGINE_OFXPARAMINSTANCE_H
#define NATRON_ENGINE_OFXPARAMINSTANCE_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <map>
#include <string>
#include <vector>

CLANG_DIAG_OFF(deprecated)
#include <QStringList>
#include <QMutex>
CLANG_DIAG_ON(deprecated)


#include "Global/GlobalDefines.h"

//ofx
#include <ofxInteract.h>
#include <ofxhParametricParam.h>
#include <ofxhInteract.h>

#include "Engine/KnobTypes.h"
#include "Engine/RemovedViewChoices.h"
#include "Engine/ViewIdx.h"
#include "Engine/EffectInstance.h"
#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER

/*This file contains the classes that connect the knobs to the OpenFX params.
   Note that all the get(...) and set(...) functions are called BY PLUGIN and you should
   never call them. When the user interact with a knob, the onInstanceChanged() slot
   is called. In turn, the plug-in will fetch the value that has changed by calling get(...).
 */


class OfxParamToKnob;

class PropertyModified_RAII
{
    OfxParamToKnob* _h;

public:

    PropertyModified_RAII(OfxParamToKnob* h);

    ~PropertyModified_RAII();
};

#define SET_DYNAMIC_PROPERTY_EDITED() PropertyModified_RAII dynamic_prop_edited_raii(this)

#define DYNAMIC_PROPERTY_CHECK() if ( isDynamicPropertyBeingModified() ) { \
        return; \
} \
    SET_DYNAMIC_PROPERTY_EDITED();

class OfxParamToKnob
    : public QObject
{
    Q_OBJECT

    friend class PropertyModified_RAII;

    // Computes kOfxParamPropIsAnimating and kOfxParamPropIsAutoKeying when they are read
    class AnimationPropertiesHook
        : public OFX::Host::Property::GetHook
    {
        const OfxParamToKnob* _param;

    public:
        explicit AnimationPropertiesHook(const OfxParamToKnob* param)
            : _param(param)
        {
        }

        virtual int getIntProperty(const std::string &name, int index = 0) const OFX_EXCEPTION_SPEC OVERRIDE FINAL;
        virtual void getIntPropertyN(const std::string &name, int *values, int count) const OFX_EXCEPTION_SPEC OVERRIDE FINAL;
        virtual int getDimension(const std::string &name) const OFX_EXCEPTION_SPEC OVERRIDE FINAL;
    };

    OFX::Host::Interact::Descriptor interactDesc;
    mutable QMutex dynamicPropModifiedMutex; //< protects _dynamicPropModified
    int _dynamicPropModified;
    EffectInstanceWPtr _effect;
    AnimationPropertiesHook _animationPropertiesHook;
    // a view param: for each dimension, the chosen views that were removed (onProjectViewsChanged()); not saved
    std::vector<RemovedViewChoices> _removedViews;
    // the same for each keyframe of an animated dimension, by the time of the keyframe
    std::vector<std::map<double, RemovedViewChoices> > _removedKeyframeViews;

public:


    OfxParamToKnob(const EffectInstancePtr& effect)
        : dynamicPropModifiedMutex()
        , _dynamicPropModified(0)
        , _effect(effect)
        , _animationPropertiesHook(this)
        , _removedViews()
        , _removedKeyframeViews()
    {
    }

    virtual OfxPluginEntryPoint* getCustomOverlayInteractEntryPoint(const OFX::Host::Param::Instance* param) const
    {
        GCC_DIAG_PEDANTIC_OFF
        return (OfxPluginEntryPoint*)param->getProperties().getPointerProperty(kOfxParamPropInteractV1);
        GCC_DIAG_PEDANTIC_ON
    }

    virtual KnobIPtr getKnob() const = 0;
    virtual OFX::Host::Param::Instance* getOfxParam() = 0;
    OFX::Host::Interact::Descriptor & getInteractDesc()
    {
        return interactDesc;
    }

    EffectInstancePtr getKnobHolder() const;

    void connectDynamicProperties();

    /**
     * @brief Compute kOfxParamPropIsAnimating and kOfxParamPropIsAutoKeying from the knob when the plug-in reads
     * them, with or without a GUI.
     **/
    void connectAnimationProperties();

    /**
     * @brief kOfxParamPropIsAnimating: the value of the parameter may change with time, in any of its dimensions:
     * it has keyframes or an expression, or it is linked to a parameter that has.
     **/
    bool isAnimatingForOfx() const;

    /**
     * @brief kOfxParamPropIsAutoKeying: a value change adds a keyframe, which Natron does in the dimensions that
     * are animated by keyframes.
     **/
    bool isAutoKeyingForOfx() const;

protected:

    /**
     * @brief The dimensions of the knob that hold the parameter: [*first, *first + *count).
     * All of them, except for the parameters that share a knob: the position and the size of a rectangle
     * (OfxDouble2DInstance, OfxInteger2DInstance) and the rows of a 3x3 matrix (OfxDouble3DInstance).
     **/
    virtual void getKnobDimensions(int* first, int* count) const;

    /**
     * @brief Converts *dimension, a dimension of the knob, to the index of the parameter's dimension.
     * Returns false if the knob dimension belongs to another parameter that shares the knob.
     **/
    bool toOfxDimension(int* dimension) const;

public:

    //these are per ofxparam thread-local data
    struct OfxParamTLSData
    {
        //only for string-param for now
        std::string str;
        // the value returned to the plug-in by a Bytes param (OfxBytesInstance)
        std::string bytes;
    };

    static std::string getParamLabel(OFX::Host::Param::Instance* param)
    {
        std::string label = param->getLabel();

        /*if ( label.empty() ) {
            label = param->getShortLabel();
        }
        if ( label.empty() ) {
            label = param->getLongLabel();
        }*/

        return label;
    }

    template <typename TYPE>
    std::shared_ptr<TYPE>checkIfKnobExistsWithNameOrCreate(const std::string& scriptName,
                                                             OFX::Host::Param::Instance* param,
                                                             int dimension)
    {
        EffectInstancePtr holder = getKnobHolder();

        assert(holder);
        std::shared_ptr<TYPE> isType = holder->getKnobByNameAndType<TYPE>(scriptName);
        if (isType) {
            //Remove from the parent if it exists, because it will be added again afterwards
            isType->resetParent();

            return isType;
        }
        std::shared_ptr<TYPE> ret = AppManager::createKnob<TYPE>(holder.get(), getParamLabel(param), dimension);
        ret->setName(scriptName);

        return ret;
    }

public Q_SLOTS:

    /*
       These are called when the properties are changed on the Natron side
     */
    void onEvaluateOnChangeChanged(bool evaluate);
    void onSecretChanged();
    void onHintTooltipChanged();
    void onEnabledChanged();
    void onLabelChanged();
    void onDisplayMinMaxChanged(double min, double max, int index);
    void onMinMaxChanged(double min, double max, int index);
    void onChoiceMenuReset();
    void onChoiceMenuPopulated();
    void onChoiceMenuEntryAppended();
    void onInViewportSecretChanged();
    void onInViewportLabelChanged();

    /*
       The views of the project changed: the menus of a view param (OfxViewParamInstance) list them
     */
    void onProjectViewsChanged();
protected:

    void setDynamicPropertyModified(bool dynamicPropModified)
    {
        QMutexLocker k(&dynamicPropModifiedMutex);

        if (dynamicPropModified) {
            ++_dynamicPropModified;
        } else {
            if (_dynamicPropModified > 0) {
                --_dynamicPropModified;
            }
        }
    }

    bool isDynamicPropertyBeingModified() const
    {
        QMutexLocker k(&dynamicPropModifiedMutex);

        return _dynamicPropModified > 0;
    }

    virtual bool hasDoubleMinMaxProps() const { return true; }
};


class OfxPushButtonInstance
    : public OfxParamToKnob, public OFX::Host::Param::PushbuttonInstance
{
public:
    OfxPushButtonInstance(const OfxEffectInstancePtr& node,
                          OFX::Host::Param::Descriptor & descriptor);

    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;

    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;

    virtual void setHint() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;

    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

private:
    KnobButtonWPtr _knob;
};


class OfxIntegerInstance
    :  public OfxParamToKnob, public OFX::Host::Param::IntegerInstance
{
public:

    OfxIntegerInstance(const OfxEffectInstancePtr& node,
                       OFX::Host::Param::Descriptor & descriptor);
    virtual OfxStatus get(int &) OVERRIDE FINAL;
    virtual OfxStatus get(OfxTime time, int &) OVERRIDE FINAL;
    virtual OfxStatus set(int) OVERRIDE FINAL;
    virtual OfxStatus set(OfxTime time, int) OVERRIDE FINAL;

    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;

    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;
    virtual void setDisplayRange() OVERRIDE FINAL;
    virtual void setRange() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;
    virtual void setHint() OVERRIDE FINAL;
    virtual void setDefault() OVERRIDE FINAL;
    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;


    ///keyframes support
    virtual OfxStatus getNumKeys(unsigned int &nKeys) const OVERRIDE FINAL;
    virtual OfxStatus getKeyTime(int nth, OfxTime & time) const OVERRIDE FINAL;
    virtual OfxStatus getKeyIndex(OfxTime time, int direction, int & index) const OVERRIDE FINAL;
    virtual OfxStatus deleteKey(OfxTime time) OVERRIDE FINAL;
    virtual OfxStatus deleteAllKeys() OVERRIDE FINAL;
    virtual OfxStatus copyFrom(const OFX::Host::Param::Instance &instance, OfxTime offset, const OfxRangeD* range) OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

private:

    virtual bool hasDoubleMinMaxProps() const OVERRIDE FINAL { return false; }

    KnobIntWPtr _knob;
};

class OfxDoubleInstance
    :   public OfxParamToKnob, public OFX::Host::Param::DoubleInstance
{
public:
    OfxDoubleInstance(const OfxEffectInstancePtr& node,
                      OFX::Host::Param::Descriptor & descriptor);
    virtual OfxStatus get(double &) OVERRIDE FINAL;
    virtual OfxStatus get(OfxTime time, double &) OVERRIDE FINAL;
    virtual OfxStatus set(double) OVERRIDE FINAL;
    virtual OfxStatus set(OfxTime time, double) OVERRIDE FINAL;
    virtual OfxStatus derive(OfxTime time, double &) OVERRIDE FINAL;
    virtual OfxStatus integrate(OfxTime time1, OfxTime time2, double &) OVERRIDE FINAL;

    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;
    virtual void setHint() OVERRIDE FINAL;
    virtual void setDefault() OVERRIDE FINAL;
    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;
    virtual void setDisplayRange() OVERRIDE FINAL;
    virtual void setRange() OVERRIDE FINAL;
    /// kOfxParamPropIncrement and kOfxParamPropDigits set on the instance (by the plug-in or the host): to the knob
    virtual void setIncrement() OVERRIDE FINAL;
    virtual void setDigits() OVERRIDE FINAL;

    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;



    ///keyframes support
    virtual OfxStatus getNumKeys(unsigned int &nKeys) const OVERRIDE FINAL;
    virtual OfxStatus getKeyTime(int nth, OfxTime & time) const OVERRIDE FINAL;
    virtual OfxStatus getKeyIndex(OfxTime time, int direction, int & index) const OVERRIDE FINAL;
    virtual OfxStatus deleteKey(OfxTime time) OVERRIDE FINAL;
    virtual OfxStatus deleteAllKeys() OVERRIDE FINAL;
    virtual OfxStatus copyFrom(const OFX::Host::Param::Instance &instance, OfxTime offset, const OfxRangeD* range) OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

    bool isAnimated() const;

private:

    KnobDoubleWPtr _knob;
};

class OfxBooleanInstance
    :   public OfxParamToKnob, public OFX::Host::Param::BooleanInstance
{
public:
    OfxBooleanInstance(const OfxEffectInstancePtr& node,
                       OFX::Host::Param::Descriptor & descriptor);
    virtual OfxStatus get(bool &) OVERRIDE FINAL;
    virtual OfxStatus get(OfxTime time, bool &) OVERRIDE FINAL;
    virtual OfxStatus set(bool) OVERRIDE FINAL;
    virtual OfxStatus set(OfxTime time, bool) OVERRIDE FINAL;


    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;
    virtual void setHint() OVERRIDE FINAL;
    virtual void setDefault() OVERRIDE FINAL;
    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;

    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;
    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;


    ///keyframes support
    virtual OfxStatus getNumKeys(unsigned int &nKeys) const OVERRIDE FINAL;
    virtual OfxStatus getKeyTime(int nth, OfxTime & time) const OVERRIDE FINAL;
    virtual OfxStatus getKeyIndex(OfxTime time, int direction, int & index) const OVERRIDE FINAL;
    virtual OfxStatus deleteKey(OfxTime time) OVERRIDE FINAL;
    virtual OfxStatus deleteAllKeys() OVERRIDE FINAL;
    virtual OfxStatus copyFrom(const OFX::Host::Param::Instance &instance, OfxTime offset, const OfxRangeD* range) OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

private:

    virtual bool hasDoubleMinMaxProps() const OVERRIDE FINAL { return false; }

    KnobBoolWPtr _knob;
};

/// The options of an OFX Choice param, descriptor or instance: the labels kOfxParamPropChoiceOption, the IDs
/// kOfxParamPropChoiceEnum (else the labels), the tooltips kOfxParamPropChoiceLabelOption
std::vector<ChoiceOption> choiceOptionsFromProperties(const OFX::Host::Property::Set& properties);

/// The indices of the options of an OFX Choice param in their display order (kOfxParamPropChoiceOrder), or an empty
/// vector (the natural order)
std::vector<int> choiceDisplayOrderFromProperties(const OFX::Host::Property::Set& properties);

class OfxChoiceInstance
    : public OfxParamToKnob, public OFX::Host::Param::ChoiceInstance
{
public:
    OfxChoiceInstance(const OfxEffectInstancePtr& node,
                      OFX::Host::Param::Descriptor & descriptor);
    virtual OfxStatus get(int &) OVERRIDE FINAL;
    virtual OfxStatus get(OfxTime time, int &) OVERRIDE FINAL;
    virtual OfxStatus set(int) OVERRIDE FINAL;
    virtual OfxStatus set(OfxTime time, int) OVERRIDE FINAL;

    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;

    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;
    virtual void setHint() OVERRIDE FINAL;
    virtual void setDefault() OVERRIDE FINAL;
    // callback which should set option as appropriate
    virtual void setOption(int num) OVERRIDE FINAL;

    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;

    /// overridden from ChoiceInstance: also kOfxParamPropChoiceOrder (setDisplayOrder())
    virtual void notify(const std::string &name, bool single, int num) OFX_EXCEPTION_SPEC OVERRIDE FINAL;


    ///keyframes support
    virtual OfxStatus getNumKeys(unsigned int &nKeys) const OVERRIDE FINAL;
    virtual OfxStatus getKeyTime(int nth, OfxTime & time) const OVERRIDE FINAL;
    virtual OfxStatus getKeyIndex(OfxTime time, int direction, int & index) const OVERRIDE FINAL;
    virtual OfxStatus deleteKey(OfxTime time) OVERRIDE FINAL;
    virtual OfxStatus deleteAllKeys() OVERRIDE FINAL;
    virtual OfxStatus copyFrom(const OFX::Host::Param::Instance &instance, OfxTime offset, const OfxRangeD* range) OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

private:

    virtual bool hasDoubleMinMaxProps() const OVERRIDE FINAL { return false; }

    // kOfxParamPropChoiceOrder changed: the order of the options in the menu
    void setDisplayOrder();

    KnobChoiceWPtr _knob;
};

/**
 * @brief OFX 1.5 StrChoice params (kOfxParamTypeStrChoice): a KnobChoice whose entry IDs are the enums
 * (kOfxParamPropChoiceEnum) and whose labels are the options (kOfxParamPropChoiceOption). The value is the
 * enum of the selected option: the project saves it (the option string of the KnobChoice) and finds it again
 * by exact match, else the default (KnobChoice::eOptionRestorationExactIDOrDefault). They animate if the
 * plug-in asks for it (kOfxParamHostPropSupportsStrChoiceAnimation is 1), with step interpolation: the keyframes
 * of the knob hold option indices, and the project saves the enum of each one, which it finds again as the
 * value (KnobChoice::restoreKeyframeOptions()); the keyframes follow their enums when the plug-in changes the
 * options of an instance (KnobChoice::populateChoices()).
 **/
struct OfxStrChoiceInstancePrivate;
class OfxStrChoiceInstance
    : public OfxParamToKnob, public OFX::Host::Param::StrChoiceInstance
{
public:
    OfxStrChoiceInstance(const OfxEffectInstancePtr& node,
                         OFX::Host::Param::Descriptor & descriptor);

    virtual ~OfxStrChoiceInstance();

    virtual OfxStatus get(std::string &) OVERRIDE FINAL;
    virtual OfxStatus get(OfxTime time, std::string &) OVERRIDE FINAL;
    /// kOfxStatErrValue if the value is not one of the enums
    virtual OfxStatus set(const char*) OVERRIDE FINAL;
    /// a keyframe at time; kOfxStatErrValue if the value is not one of the enums
    virtual OfxStatus set(OfxTime time, const char*) OVERRIDE FINAL;

    /// implementation of var args function
    /// The char* is only valid until the next API call on this param in the same thread.
    virtual OfxStatus getV(va_list arg) OVERRIDE FINAL;

    /// implementation of var args function
    /// The char* is only valid until the next API call on this param in the same thread.
    virtual OfxStatus getV(OfxTime time, va_list arg) OVERRIDE FINAL;

    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;

    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;
    virtual void setHint() OVERRIDE FINAL;
    virtual void setDefault() OVERRIDE FINAL;
    // callback which should set option as appropriate
    virtual void setOption(int num) OVERRIDE FINAL;

    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;

    /// overridden from StrChoiceInstance: also kOfxParamPropChoiceOrder (setDisplayOrder())
    virtual void notify(const std::string &name, bool single, int num) OFX_EXCEPTION_SPEC OVERRIDE FINAL;

    ///keyframes support
    virtual OfxStatus getNumKeys(unsigned int &nKeys) const OVERRIDE FINAL;
    virtual OfxStatus getKeyTime(int nth, OfxTime & time) const OVERRIDE FINAL;
    virtual OfxStatus getKeyIndex(OfxTime time, int direction, int & index) const OVERRIDE FINAL;
    virtual OfxStatus deleteKey(OfxTime time) OVERRIDE FINAL;
    virtual OfxStatus deleteAllKeys() OVERRIDE FINAL;
    /// paramCopy: the enums of the value and of the keyframes (kOfxStatErrValue if this param doesn't have one of them)
    virtual OfxStatus copyFrom(const OFX::Host::Param::Instance &instance, OfxTime offset, const OfxRangeD* range) OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

private:

    virtual bool hasDoubleMinMaxProps() const OVERRIDE FINAL { return false; }

    // kOfxParamPropChoiceOrder changed: the order of the options in the menu
    void setDisplayOrder();

    // the index of the option whose enum is value, -1 if there is none
    int optionIndex(const std::string& value) const;

    // the index of the default option in options (or in the entries of the knob): the enum
    // kOfxParamPropDefault, else the first option
    int defaultOptionIndex(const std::vector<ChoiceOption>& options) const;
    int defaultOptionIndex() const;

    std::unique_ptr<OfxStrChoiceInstancePrivate> _imp;
};

class OfxRGBAInstance
    :  public OfxParamToKnob, public OFX::Host::Param::RGBAInstance
{
public:
    OfxRGBAInstance(const OfxEffectInstancePtr& node,
                    OFX::Host::Param::Descriptor & descriptor);
    virtual OfxStatus get(double &, double &, double &, double &) OVERRIDE FINAL;
    virtual OfxStatus get(OfxTime time, double &, double &, double &, double &) OVERRIDE FINAL;
    virtual OfxStatus set(double, double, double, double) OVERRIDE FINAL;
    virtual OfxStatus set(OfxTime time, double, double, double, double) OVERRIDE FINAL;
    virtual OfxStatus derive(OfxTime time, double &, double &, double &, double &) OVERRIDE FINAL;
    virtual OfxStatus integrate(OfxTime time1, OfxTime time2, double &, double &, double &, double &) OVERRIDE FINAL;

    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;
    virtual void setHint() OVERRIDE FINAL;
    virtual void setDefault() OVERRIDE FINAL;
    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;
    virtual void setDisplayRange() OVERRIDE FINAL;
    virtual void setRange() OVERRIDE FINAL;

    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;

    ///keyframes support
    virtual OfxStatus getNumKeys(unsigned int &nKeys) const OVERRIDE FINAL;
    virtual OfxStatus getKeyTime(int nth, OfxTime & time) const OVERRIDE FINAL;
    virtual OfxStatus getKeyIndex(OfxTime time, int direction, int & index) const OVERRIDE FINAL;
    virtual OfxStatus deleteKey(OfxTime time) OVERRIDE FINAL;
    virtual OfxStatus deleteAllKeys() OVERRIDE FINAL;
    virtual OfxStatus copyFrom(const OFX::Host::Param::Instance &instance, OfxTime offset, const OfxRangeD* range) OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

    bool isAnimated(int dimension) const;
    bool isAnimated() const;

private:
    KnobColorWPtr _knob;
};


class OfxRGBInstance
    :  public OfxParamToKnob,  public OFX::Host::Param::RGBInstance
{
public:
    OfxRGBInstance(const OfxEffectInstancePtr& node,
                   OFX::Host::Param::Descriptor & descriptor);
    virtual OfxStatus get(double &, double &, double &) OVERRIDE FINAL;
    virtual OfxStatus get(OfxTime time, double &, double &, double &) OVERRIDE FINAL;
    virtual OfxStatus set(double, double, double) OVERRIDE FINAL;
    virtual OfxStatus set(OfxTime time, double, double, double) OVERRIDE FINAL;
    virtual OfxStatus derive(OfxTime time, double &, double &, double &) OVERRIDE FINAL;
    virtual OfxStatus integrate(OfxTime time1, OfxTime time2, double &, double &, double &) OVERRIDE FINAL;

    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;
    virtual void setDisplayRange() OVERRIDE FINAL;
    virtual void setRange() OVERRIDE FINAL;

    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;
    virtual void setHint() OVERRIDE FINAL;
    virtual void setDefault() OVERRIDE FINAL;
    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;

    ///keyframes support
    virtual OfxStatus getNumKeys(unsigned int &nKeys) const OVERRIDE FINAL;
    virtual OfxStatus getKeyTime(int nth, OfxTime & time) const OVERRIDE FINAL;
    virtual OfxStatus getKeyIndex(OfxTime time, int direction, int & index) const OVERRIDE FINAL;
    virtual OfxStatus deleteKey(OfxTime time) OVERRIDE FINAL;
    virtual OfxStatus deleteAllKeys() OVERRIDE FINAL;
    virtual OfxStatus copyFrom(const OFX::Host::Param::Instance &instance, OfxTime offset, const OfxRangeD* range) OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

    bool isAnimated(int dimension) const;
    bool isAnimated() const;

private:
    KnobColorWPtr _knob;
};

class OfxDouble2DInstance
    :  public OfxParamToKnob, public OFX::Host::Param::Double2DInstance
{
public:
    OfxDouble2DInstance(const OfxEffectInstancePtr& node,
                        OFX::Host::Param::Descriptor & descriptor);
    virtual OfxStatus get(double &, double &) OVERRIDE FINAL;
    virtual OfxStatus get(OfxTime time, double &, double &) OVERRIDE FINAL;
    virtual OfxStatus set(double, double) OVERRIDE FINAL;
    virtual OfxStatus set(OfxTime time, double, double) OVERRIDE FINAL;
    virtual OfxStatus derive(OfxTime time, double &, double &) OVERRIDE FINAL;
    virtual OfxStatus integrate(OfxTime time1, OfxTime time2, double &, double &) OVERRIDE FINAL;

    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;

    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;
    virtual void setDisplayRange() OVERRIDE FINAL;
    virtual void setRange() OVERRIDE FINAL;
    /// kOfxParamPropIncrement and kOfxParamPropDigits set on the instance (by the plug-in or the host): to the knob
    virtual void setIncrement() OVERRIDE FINAL;
    virtual void setDigits() OVERRIDE FINAL;
    virtual void setHint() OVERRIDE FINAL;
    virtual void setDefault() OVERRIDE FINAL;
    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;

    ///keyframes support
    virtual OfxStatus getNumKeys(unsigned int &nKeys) const OVERRIDE FINAL;
    virtual OfxStatus getKeyTime(int nth, OfxTime & time) const OVERRIDE FINAL;
    virtual OfxStatus getKeyIndex(OfxTime time, int direction, int & index) const OVERRIDE FINAL;
    virtual OfxStatus deleteKey(OfxTime time) OVERRIDE FINAL;
    virtual OfxStatus deleteAllKeys() OVERRIDE FINAL;
    virtual OfxStatus copyFrom(const OFX::Host::Param::Instance &instance, OfxTime offset, const OfxRangeD* range) OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

    //bool isAnimated(int dimension) const;
    bool isAnimated() const;

protected:

    virtual void getKnobDimensions(int* first, int* count) const OVERRIDE FINAL
    {
        *first = _startIndex;
        *count = 2;
    }

private:

    int _startIndex;
    KnobDoubleWPtr _knob;
};


class OfxInteger2DInstance
    :  public OfxParamToKnob, public OFX::Host::Param::Integer2DInstance
{
public:
    OfxInteger2DInstance(const OfxEffectInstancePtr& node,
                         OFX::Host::Param::Descriptor & descriptor);
    virtual OfxStatus get(int &, int &) OVERRIDE FINAL;
    virtual OfxStatus get(OfxTime time, int &, int &) OVERRIDE FINAL;
    virtual OfxStatus set(int, int) OVERRIDE FINAL;
    virtual OfxStatus set(OfxTime time, int, int) OVERRIDE FINAL;

    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;

    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;
    virtual void setHint() OVERRIDE FINAL;
    virtual void setDefault() OVERRIDE FINAL;
    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;
    virtual void setRange() OVERRIDE FINAL;
    virtual void setDisplayRange() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;

    ///keyframes support
    virtual OfxStatus getNumKeys(unsigned int &nKeys) const OVERRIDE FINAL;
    virtual OfxStatus getKeyTime(int nth, OfxTime & time) const OVERRIDE FINAL;
    virtual OfxStatus getKeyIndex(OfxTime time, int direction, int & index) const OVERRIDE FINAL;
    virtual OfxStatus deleteKey(OfxTime time) OVERRIDE FINAL;
    virtual OfxStatus deleteAllKeys() OVERRIDE FINAL;
    virtual OfxStatus copyFrom(const OFX::Host::Param::Instance &instance, OfxTime offset, const OfxRangeD* range) OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

protected:

    virtual void getKnobDimensions(int* first, int* count) const OVERRIDE FINAL
    {
        *first = _startIndex;
        *count = 2;
    }

private:

    virtual bool hasDoubleMinMaxProps() const OVERRIDE FINAL { return false; }

    int _startIndex;
    KnobIntWPtr _knob;
};

class OfxDouble3DInstance
    :  public OfxParamToKnob, public OFX::Host::Param::Double3DInstance
{
public:
    OfxDouble3DInstance(const OfxEffectInstancePtr& node,
                        OFX::Host::Param::Descriptor & descriptor);
    virtual OfxStatus get(double &, double &, double &) OVERRIDE FINAL;
    virtual OfxStatus get(OfxTime time, double &, double &, double &) OVERRIDE FINAL;
    virtual OfxStatus set(double, double, double) OVERRIDE FINAL;
    virtual OfxStatus set(OfxTime time, double, double, double) OVERRIDE FINAL;
    virtual OfxStatus derive(OfxTime time, double &, double &, double &) OVERRIDE FINAL;
    virtual OfxStatus integrate(OfxTime time1, OfxTime time2, double &, double &, double &) OVERRIDE FINAL;

    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;

    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;
    virtual void setHint() OVERRIDE FINAL;
    virtual void setDefault() OVERRIDE FINAL;
    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;
    virtual void setDisplayRange() OVERRIDE FINAL;
    virtual void setRange() OVERRIDE FINAL;
    /// kOfxParamPropIncrement and kOfxParamPropDigits set on the instance (by the plug-in or the host): to the knob
    virtual void setIncrement() OVERRIDE FINAL;
    virtual void setDigits() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;

    ///keyframes support
    virtual OfxStatus getNumKeys(unsigned int &nKeys) const OVERRIDE FINAL;
    virtual OfxStatus getKeyTime(int nth, OfxTime & time) const OVERRIDE FINAL;
    virtual OfxStatus getKeyIndex(OfxTime time, int direction, int & index) const OVERRIDE FINAL;
    virtual OfxStatus deleteKey(OfxTime time) OVERRIDE FINAL;
    virtual OfxStatus deleteAllKeys() OVERRIDE FINAL;
    virtual OfxStatus copyFrom(const OFX::Host::Param::Instance &instance, OfxTime offset, const OfxRangeD* range) OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

    bool isAnimated(int dimension) const;
    bool isAnimated() const;

protected:

    // a row of a 3x3 matrix (kNatronOfxParamPropDoubleTypeMatrix3x3) is 3 dimensions of a 9-dimensional knob
    virtual void getKnobDimensions(int* first, int* count) const OVERRIDE FINAL
    {
        *first = _startIndex;
        *count = 3;
    }

private:

    int _startIndex;
    KnobDoubleWPtr _knob;
};

class OfxInteger3DInstance
    :  public OfxParamToKnob, public OFX::Host::Param::Integer3DInstance
{
public:
    OfxInteger3DInstance(const OfxEffectInstancePtr& node,
                         OFX::Host::Param::Descriptor & descriptor);
    virtual OfxStatus get(int &, int &, int &) OVERRIDE FINAL;
    virtual OfxStatus get(OfxTime time, int &, int &, int &) OVERRIDE FINAL;
    virtual OfxStatus set(int, int, int) OVERRIDE FINAL;
    virtual OfxStatus set(OfxTime time, int, int, int) OVERRIDE FINAL;

    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;

    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;
    virtual void setHint() OVERRIDE FINAL;
    virtual void setDefault() OVERRIDE FINAL;
    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;
    virtual void setRange() OVERRIDE FINAL;
    virtual void setDisplayRange() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;


    ///keyframes support
    virtual OfxStatus getNumKeys(unsigned int &nKeys) const OVERRIDE FINAL;
    virtual OfxStatus getKeyTime(int nth, OfxTime & time) const OVERRIDE FINAL;
    virtual OfxStatus getKeyIndex(OfxTime time, int direction, int & index) const OVERRIDE FINAL;
    virtual OfxStatus deleteKey(OfxTime time) OVERRIDE FINAL;
    virtual OfxStatus deleteAllKeys() OVERRIDE FINAL;
    virtual OfxStatus copyFrom(const OFX::Host::Param::Instance &instance, OfxTime offset, const OfxRangeD* range) OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

private:

    virtual bool hasDoubleMinMaxProps() const OVERRIDE FINAL { return false; }

    KnobIntWPtr _knob;
};

/**
 * @brief The view params of the Nuke OFX extension (nuke/fnOfxExtensions.h, Host::supportsNukeViewParams()):
 * kFnOfxParamTypeViewChooser, a "1D int param" whose value is a view (OfxViewChooserInstance), and
 * kFnOfxParamTypeViewPair, a "2D int param" whose values are a pair of views (OfxViewPairInstance). Each is a
 * KnobChoice of one or two dimensions whose options are the views of the project, and whose value is a view index,
 * read and set by the plug-in as an int: it is saved, animated and driven by expressions as the index of a choice
 * param, and a loaded project keeps the saved index (KnobChoice::eOptionRestorationIndex).
 * The menus follow the views of the project (OfxParamToKnob::onProjectViewsChanged()): a chosen view keeps its
 * index when it is renamed, and its new index when other views are added or removed. A chosen view that is removed
 * is replaced by the main view (index 0), with a warning. The keyframes of an animated dimension follow their views
 * the same way, each with its own memory of a removed view for the undo. A dimension driven by an expression or
 * linked keeps its indices (an alias, a param picked or exported to a group, has its values remapped on the group's
 * param). An index that is not a view of the project (e.g. a default of 1 in a single-view project) is kept, and read
 * by the plug-in, and shown, as the main view. A project saved with an Int param of the same name (the fallback on
 * hosts without view params) loads its value as the view index (Node::loadKnob()).
 **/
template <class OFXPARAM>
class OfxViewParamInstance
    : public OfxParamToKnob, public OFXPARAM
{
public:
    OfxViewParamInstance(const OfxEffectInstancePtr& node,
                         OFX::Host::Param::Descriptor & descriptor,
                         int dimension);

    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;

    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;
    virtual void setHint() OVERRIDE FINAL;
    virtual void setDefault() OVERRIDE FINAL;
    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;

    ///keyframes support
    virtual OfxStatus getNumKeys(unsigned int &nKeys) const OVERRIDE FINAL;
    virtual OfxStatus getKeyTime(int nth, OfxTime & time) const OVERRIDE FINAL;
    virtual OfxStatus getKeyIndex(OfxTime time, int direction, int & index) const OVERRIDE FINAL;
    virtual OfxStatus deleteKey(OfxTime time) OVERRIDE FINAL;
    virtual OfxStatus deleteAllKeys() OVERRIDE FINAL;
    virtual OfxStatus copyFrom(const OFX::Host::Param::Instance &instance, OfxTime offset, const OfxRangeD* range) OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

protected:

    // the views of the dimensions [0, count) at time (the current value if time is NULL), as the plug-in reads them
    OfxStatus getViews(const OfxTime* time, int* views, int count);
    // set by the plug-in (at time if it is not NULL): a view index, which the plug-in reads as the main view while it
    // is not a view of the project
    OfxStatus setViews(const OfxTime* time, const int* views, int count);

private:

    virtual bool hasDoubleMinMaxProps() const OVERRIDE FINAL { return false; }

    KnobChoiceWPtr _knob;
};

class OfxViewChooserInstance
    : public OfxViewParamInstance<OFX::Host::Param::IntegerInstance>
{
public:
    OfxViewChooserInstance(const OfxEffectInstancePtr& node,
                           OFX::Host::Param::Descriptor & descriptor);
    virtual OfxStatus get(int &) OVERRIDE FINAL;
    virtual OfxStatus get(OfxTime time, int &) OVERRIDE FINAL;
    virtual OfxStatus set(int) OVERRIDE FINAL;
    virtual OfxStatus set(OfxTime time, int) OVERRIDE FINAL;
};

class OfxViewPairInstance
    : public OfxViewParamInstance<OFX::Host::Param::Integer2DInstance>
{
public:
    OfxViewPairInstance(const OfxEffectInstancePtr& node,
                        OFX::Host::Param::Descriptor & descriptor);
    virtual OfxStatus get(int &, int &) OVERRIDE FINAL;
    virtual OfxStatus get(OfxTime time, int &, int &) OVERRIDE FINAL;
    virtual OfxStatus set(int, int) OVERRIDE FINAL;
    virtual OfxStatus set(OfxTime time, int, int) OVERRIDE FINAL;
};

class OfxGroupInstance
    : public OfxParamToKnob, public OFX::Host::Param::GroupInstance
{
public:

    OfxGroupInstance(const OfxEffectInstancePtr& node,
                     OFX::Host::Param::Descriptor & descriptor);

    void addKnob(KnobIPtr k);

    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

    virtual ~OfxGroupInstance()
    {
    }

    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;
    virtual void setHint() OVERRIDE FINAL;
    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;
    virtual void setOpen() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;


private:
    KnobGroupWPtr _groupKnob;
};

class OfxPageInstance
    : public OfxParamToKnob, public OFX::Host::Param::PageInstance
{
public:


    OfxPageInstance(const OfxEffectInstancePtr& node,
                    OFX::Host::Param::Descriptor & descriptor);

    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;
    virtual void setHint() OVERRIDE FINAL;
    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;

    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

private:
    KnobPageWPtr _pageKnob;
};


struct OfxStringInstancePrivate;
class OfxStringInstance
    : public OfxParamToKnob, public OFX::Host::Param::StringInstance
{
public:
    OfxStringInstance(const OfxEffectInstancePtr& node,
                      OFX::Host::Param::Descriptor & descriptor);

    virtual ~OfxStringInstance();

    virtual OfxStatus get(std::string &) OVERRIDE FINAL;
    virtual OfxStatus get(OfxTime time, std::string &) OVERRIDE FINAL;
    virtual OfxStatus set(const char*) OVERRIDE FINAL;
    virtual OfxStatus set(OfxTime time, const char*) OVERRIDE FINAL;

    /// implementation of var args function
    /// Be careful: the char* is only valid until next API call
    /// see http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#ArchitectureStrings
    virtual OfxStatus getV(va_list arg) OVERRIDE FINAL;

    /// implementation of var args function
    /// Be careful: the char* is only valid until next API call
    /// see http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#ArchitectureStrings
    virtual OfxStatus getV(OfxTime time, va_list arg) OVERRIDE FINAL;


    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;
    virtual void setHint() OVERRIDE FINAL;
    virtual void setDefault() OVERRIDE FINAL;
    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;

    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;


    ///keyframes support
    virtual OfxStatus getNumKeys(unsigned int &nKeys) const OVERRIDE FINAL;
    virtual OfxStatus getKeyTime(int nth, OfxTime & time) const OVERRIDE FINAL;
    virtual OfxStatus getKeyIndex(OfxTime time, int direction, int & index) const OVERRIDE FINAL;
    virtual OfxStatus deleteKey(OfxTime time) OVERRIDE FINAL;
    virtual OfxStatus deleteAllKeys() OVERRIDE FINAL;
    virtual OfxStatus copyFrom(const OFX::Host::Param::Instance &instance, OfxTime offset, const OfxRangeD* range) OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

private:

    /**
     * @brief Expand any project path contained in str
     **/
    void projectEnvVar_getProxy(std::string& str) const;

    /**
     * @brief Find any project path contained in str and replace it by the associated name
     **/
    void projectEnvVar_setProxy(std::string& str) const;

    std::unique_ptr<OfxStringInstancePrivate> _imp;
};

struct OfxCustomInstancePrivate;
class OfxCustomInstance
    : public OfxParamToKnob, public OFX::Host::Param::CustomInstance
{
public:
    OfxCustomInstance(const OfxEffectInstancePtr& node,
                      OFX::Host::Param::Descriptor & descriptor);

    virtual ~OfxCustomInstance();


    virtual OfxStatus get(std::string &) OVERRIDE FINAL;
    virtual OfxStatus get(OfxTime time, std::string &) OVERRIDE FINAL;
    virtual OfxStatus set(const char*) OVERRIDE FINAL;
    virtual OfxStatus set(OfxTime time, const char*) OVERRIDE FINAL;

    /// implementation of var args function
    /// Be careful: the char* is only valid until next API call
    /// see http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#ArchitectureStrings
    virtual OfxStatus getV(va_list arg) OVERRIDE FINAL;

    /// implementation of var args function
    /// Be careful: the char* is only valid until next API call
    /// see http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#ArchitectureStrings
    virtual OfxStatus getV(OfxTime time, va_list arg) OVERRIDE FINAL;

    virtual void setHint() OVERRIDE FINAL;
    virtual void setDefault() OVERRIDE FINAL;
    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;

    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;

    // whether the custom parameter of param (a descriptor or an instance) has kOfxParamPropInteractV1
    static bool hasInteract(const OFX::Host::Param::Base& param);
    virtual void setLabel() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;

    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

    ///keyframes support
    virtual OfxStatus getNumKeys(unsigned int &nKeys) const OVERRIDE FINAL;
    virtual OfxStatus getKeyTime(int nth, OfxTime & time) const OVERRIDE FINAL;
    virtual OfxStatus getKeyIndex(OfxTime time, int direction, int & index) const OVERRIDE FINAL;
    virtual OfxStatus deleteKey(OfxTime time) OVERRIDE FINAL;
    virtual OfxStatus deleteAllKeys() OVERRIDE FINAL;
    virtual OfxStatus copyFrom(const OFX::Host::Param::Instance &instance, OfxTime offset, const OfxRangeD* range) OVERRIDE FINAL;

    typedef OfxStatus (*customParamInterpolationV1Entry_t)(const void*            handleRaw,
                                                           OfxPropertySetHandle inArgsRaw,
                                                           OfxPropertySetHandle outArgsRaw);

private:

    void getCustomParamAtTime(double time, std::string &str) const;


    std::unique_ptr<OfxCustomInstancePrivate> _imp;
};

struct OfxBytesInstancePrivate;
/**
 * @brief An OFX 1.5 Bytes parameter (kOfxParamTypeBytes): opaque plug-in data, held by a KnobBytes.
 * Like Custom parameters, it has no user interface, and it doesn't animate.
 **/
class OfxBytesInstance
    : public OfxParamToKnob, public OFX::Host::Param::BytesInstance
{
public:
    OfxBytesInstance(const OfxEffectInstancePtr& node,
                     OFX::Host::Param::Descriptor & descriptor);

    virtual ~OfxBytesInstance();

    virtual OfxStatus get(std::vector<unsigned char> &) OVERRIDE FINAL;
    virtual OfxStatus get(OfxTime time, std::vector<unsigned char> &) OVERRIDE FINAL;
    virtual OfxStatus set(const unsigned char *data, size_t length) OVERRIDE FINAL;
    virtual OfxStatus set(OfxTime time, const unsigned char *data, size_t length) OVERRIDE FINAL;

    /// implementation of var args function
    /// The data is only valid until the next API call on this param in the same thread.
    virtual OfxStatus getV(va_list arg) OVERRIDE FINAL;

    /// implementation of var args function
    /// The data is only valid until the next API call on this param in the same thread.
    virtual OfxStatus getV(OfxTime time, va_list arg) OVERRIDE FINAL;

    virtual void setHint() OVERRIDE FINAL;
    virtual void setDefault() OVERRIDE FINAL;
    virtual void setLabel() OVERRIDE FINAL;

    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }

    virtual OfxStatus copyFrom(const OFX::Host::Param::Instance &instance, OfxTime offset, const OfxRangeD* range) OVERRIDE FINAL;

private:

    OfxStatus getAtTime(bool atTime, OfxTime time, va_list arg);

    std::unique_ptr<OfxBytesInstancePrivate> _imp;
};


class OfxParametricInstance
    : public OfxParamToKnob, public OFX::Host::ParametricParam::ParametricInstance
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:

    explicit OfxParametricInstance(const OfxEffectInstancePtr& node,
                                   OFX::Host::Param::Descriptor & descriptor);

    virtual ~OfxParametricInstance();

    virtual OfxPluginEntryPoint* getCustomOverlayInteractEntryPoint(const OFX::Host::Param::Instance* param) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    
    virtual void setHint() OVERRIDE FINAL;
    // callback which should set enabled state as appropriate
    virtual void setEnabled() OVERRIDE FINAL;

    // callback which should set secret state as appropriate
    virtual void setSecret() OVERRIDE FINAL;

    /// callback which should update label
    virtual void setLabel() OVERRIDE FINAL;

    virtual void setInViewportSecret() OVERRIDE FINAL;

    virtual void setInViewportLabel() OVERRIDE FINAL;

    virtual void setRange() OVERRIDE FINAL;

    /// callback which should set
    virtual void setDisplayRange() OVERRIDE FINAL;

    /// callback which should set evaluate on change
    virtual void setEvaluateOnChange() OVERRIDE FINAL;

    void onCurvesDefaultInitialized();

    ///derived from CurveHolder
    virtual OfxStatus getValue(int curveIndex, OfxTime time, double parametricPosition, double *returnValue) OVERRIDE FINAL;
    virtual OfxStatus getNControlPoints(int curveIndex, double time, int *returnValue) OVERRIDE FINAL;
    virtual OfxStatus getNthControlPoint(int curveIndex,
                                         double time,
                                         int nthCtl,
                                         double *key,
                                         double *value) OVERRIDE FINAL;
    virtual OfxStatus setNthControlPoint(int curveIndex,
                                         double time,
                                         int nthCtl,
                                         double key,
                                         double value,
                                         bool addAnimationKey) OVERRIDE FINAL;
    virtual OfxStatus addControlPoint(int curveIndex,
                                      double time,
                                      double key,
                                      double value,
                                      bool addAnimationKey) OVERRIDE FINAL;
    virtual OfxStatus  deleteControlPoint(int curveIndex, int nthCtl) OVERRIDE FINAL;
    virtual OfxStatus  deleteAllControlPoints(int curveIndex) OVERRIDE FINAL;
    virtual OfxStatus copyFrom(const OFX::Host::Param::Instance &instance, OfxTime offset, const OfxRangeD* range) OVERRIDE FINAL;
    virtual KnobIPtr getKnob() const OVERRIDE FINAL;
    virtual OFX::Host::Param::Instance* getOfxParam() OVERRIDE FINAL { return this; }


    KnobParametricWPtr _knob;
};

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_OFXPARAMINSTANCE_H

