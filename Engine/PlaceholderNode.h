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

#ifndef Engine_PlaceholderNode_h
#define Engine_PlaceholderNode_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>
#include <vector>

#include <QtCore/QString>

#include "Engine/EffectInstance.h"
#include "Engine/EngineFwd.h"

#define PLUGINID_NATRON_PLACEHOLDER (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.Placeholder")

NATRON_NAMESPACE_ENTER

/**
 * @brief A node of a project whose plug-in is missing or unsupported on this machine (#2174): it stands for that
 * node, with its name, position and connections, and keeps what the project file has for it (parameters, animation,
 * expressions, children), so that saving the project writes it back unchanged. It has a knob for each saved parameter
 * of the node, with its values, so that the links and the expressions of other nodes that read them work. Opened
 * again where the plug-in is available, the project has the real node. It is disabled (Node::isPluginUnavailable()):
 * it passes its input through, as a disabled node does, and shows a message naming the plug-in from the load on. Its
 * parameters can't be edited: their changes would not be saved.
 *
 * Its inputs are the connected inputs of the node, in the order of their labels (the project saves them by label),
 * all optional. The input that it passes through is the preferred input of a disabled node
 * (Node::getPreferredInput()): Source, else B, else A, else the first connected input in the order of the labels,
 * never a mask (an input labelled "Mask" or "...Mask"): with only a mask connected, it outputs nothing.
 *
 * Created by NodeCollectionSerialization::restoreFromSerialization() with the serialization of the node (see
 * Node::load()), which NodeSerialization::NodeSerialization() saves in its place.
 **/
class PlaceholderNode
    : public EffectInstance
{
public:

    static EffectInstance* BuildEffect(NodePtr n)
    {
        return new PlaceholderNode(n);
    }

    explicit PlaceholderNode(NodePtr n);

    virtual ~PlaceholderNode();

    /**
     * @brief Why the plug-in pluginID of a project node, saved with that version, can't be created here, for the
     * messages of the project load and of the placeholder.
     **/
    static QString getMissingPluginReason(const std::string& pluginID, int majorVersion, int minorVersion);

    /**
     * @brief Why the plug-in is not offered on this host (Plugin::isOffered()), with the GPU APIs that it needs; empty
     * if it is offered.
     **/
    static QString getNotOfferedReason(const Plugin& plugin);

    /**
     * @brief Sets the node it stands for, before Node::load() initializes the inputs and the knobs of this node.
     **/
    void setSavedNode(const NodeSerializationPtr& serialization);

    /**
     * @brief The node it stands for, as the project file has it (null if setSavedNode() was not called).
     **/
    NodeSerializationPtr getSavedNode() const
    {
        return _savedNode;
    }

    // The plug-in of the node it stands for.
    const std::string& getMissingPluginID() const;

    /**
     * @brief For a save or a copy of the node it stands for: the links and expressions of the parameters of node, a
     * copy of the saved node with its own knob serializations (NodeSerialization::copyKnobSerializations()), become
     * those of this node's knobs, which were restored from them and may have changed since (e.g. a node they name was
     * renamed). Their values stay as loaded. The saved node itself is not changed: several saves may run at once.
     **/
    void refreshLinksAndExpressions(NodeSerialization* node) const;

    // A knob for a link of another node to a parameter that the project file doesn't have (see KnobI::restoreLinks())
    virtual KnobIPtr createKnobForLink(const KnobIPtr& slave, const std::string& name) OVERRIDE FINAL;

    // The message of the node (Node::getPersistentMessage()), which names the plug-in, and says that the node is
    // disabled.
    QString getDisabledMessage() const;

    virtual int getMajorVersion() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 1;
    }

    virtual int getMinorVersion() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 0;
    }

    virtual std::string getPluginID() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return PLUGINID_NATRON_PLACEHOLDER;
    }

    virtual std::string getPluginLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "Placeholder";
    }

    virtual std::string getPluginDescription() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void getPluginGrouping(std::list<std::string>* grouping) const OVERRIDE FINAL;

    // the connected inputs of the node it stands for (the project file saves only those)
    virtual int getNInputs() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return (int)_inputLabels.size();
    }

    virtual std::string getInputLabel(int inputNb) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool isInputOptional(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return true;
    }

    // the inputs labelled "Mask", or "...Mask", as the OpenFX plug-ins name their masks: the node never passes them
    // through (Node::getPreferredInputInternal())
    virtual bool isInputMask(int inputNb) const OVERRIDE FINAL WARN_UNUSED_RETURN;

    virtual void addAcceptedComponents(int inputNb, std::list<ImagePlaneDesc>* comps) OVERRIDE FINAL;
    virtual void addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const OVERRIDE FINAL;
    virtual RenderSafetyEnum renderThreadSafety() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return eRenderSafetyFullySafeFrame;
    }

    virtual bool getCreateChannelSelectorKnob() const OVERRIDE FINAL WARN_UNUSED_RETURN { return false; }

    virtual bool isHostChannelSelectorSupported(bool* /*defaultR*/,
                                                bool* /*defaultG*/,
                                                bool* /*defaultB*/,
                                                bool* /*defaultA*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return false;
    }

private:

    virtual void initializeKnobs() OVERRIDE FINAL;
    virtual void onKnobsAboutToBeLoaded(const NodeSerializationPtr& serialization) OVERRIDE FINAL;
    virtual void onKnobsLoaded() OVERRIDE FINAL;
    virtual StatusEnum render(const RenderActionArgs& args) OVERRIDE FINAL WARN_UNUSED_RETURN;

    NodeSerializationPtr _savedNode; // set before the knobs are loaded, not changed after (refreshLinksAndExpressions())
    std::vector<std::string> _inputLabels;
};

NATRON_NAMESPACE_EXIT

#endif // Engine_PlaceholderNode_h
