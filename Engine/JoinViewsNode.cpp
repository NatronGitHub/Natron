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

#include "JoinViewsNode.h"

#include <algorithm> // find

#include <QMutex>

#include "Engine/AppInstance.h"
#include "Engine/Project.h"
#include "Engine/Node.h"
#include "Engine/NodeMetadata.h"

NATRON_NAMESPACE_ENTER

struct JoinViewsNodePrivate
{
    QMutex inputsMutex;
    std::vector<std::string> inputs;

    JoinViewsNodePrivate()
        : inputs()
    {
    }
};

JoinViewsNode::JoinViewsNode(NodePtr node)
    : EffectInstance(node)
    , _imp( new JoinViewsNodePrivate() )
{
    setSupportsRenderScaleMaybe(eSupportsYes);
    if (node) {
        ProjectPtr project = node->getApp()->getProject();
        QObject::connect( project.get(), SIGNAL(projectViewsChanged()), this, SLOT(onProjectViewsChanged()) );
    }
}

JoinViewsNode::~JoinViewsNode()
{
}

int
JoinViewsNode::getNInputs() const
{
    QMutexLocker k(&_imp->inputsMutex);

    return (int)_imp->inputs.size();
}

std::string
JoinViewsNode::getInputLabel (int inputNb) const
{
    QMutexLocker k(&_imp->inputsMutex);

    assert( inputNb >= 0 && inputNb < (int)_imp->inputs.size() );

    return _imp->inputs[inputNb];
}

void
JoinViewsNode::addAcceptedComponents(int /*inputNb*/,
                                     std::list<ImagePlaneDesc>* comps)
{
    comps->push_back( ImagePlaneDesc::getRGBAComponents() );
    comps->push_back( ImagePlaneDesc::getRGBComponents() );
    comps->push_back( ImagePlaneDesc::getAlphaComponents() );
}

void
JoinViewsNode::addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const
{
    depths->push_back(eImageBitDepthFloat);
    depths->push_back(eImageBitDepthShort);
    depths->push_back(eImageBitDepthByte);
}

void
JoinViewsNode::initializeKnobs()
{
    onProjectViewsChanged();
}

bool
JoinViewsNode::isHostChannelSelectorSupported(bool* /*defaultR*/,
                                              bool* /*defaultG*/,
                                              bool* /*defaultB*/,
                                              bool* /*defaultA*/) const
{
    return false;
}

bool
JoinViewsNode::isIdentity(double time,
                          const RenderScale & /*scale*/,
                          const RectI & /*roi*/,
                          ViewIdx view,
                          double* inputTime,
                          ViewIdx* inputView,
                          int* inputNb)
{
    *inputTime = time;
    *inputNb = getInputNbOfView(view);
    *inputView = view;

    return true;
}

int
JoinViewsNode::getInputNbOfView(ViewIdx view) const
{
    // the inputs are in the reverse order of the views (onProjectViewsChanged())
    const int nInputs = getNInputs();
    const int inputNb = nInputs - 1 - view.value();

    return (inputNb >= 0 && inputNb < nInputs) ? inputNb : -1;
}

StatusEnum
JoinViewsNode::getRegionOfDefinition(U64 /*hash*/,
                                     double time,
                                     const RenderScale & scale,
                                     ViewIdx view,
                                     RectD* rod)
{
    // Each view is the image of its own input at that view (isIdentity()), so its region of
    // definition is the one of that input. The default (EffectInstance::getRegionOfDefinition())
    // is the union of the inputs: every view had the region of definition of all the views, which
    // OpenFX plug-ins read downstream with clipGetRegionOfDefinition (OfxImageEffectSuiteV1 and the
    // view of FnOfxImageEffectPlaneSuiteV2), unlike the region of definition of the images.
    const int inputNb = getInputNbOfView(view);
    EffectInstancePtr input = (inputNb >= 0) ? getInput(inputNb) : EffectInstancePtr();

    if (!input) {
        // the view is black (an identity of a disconnected input): an empty RoD, not a failure (#1602)
        rod->clear();

        return eStatusOK;
    }
    bool isProjectFormat = false;

    return input->getRegionOfDefinition_public(input->getRenderHash(), time, scale, view, rod, &isProjectFormat);
}

void
JoinViewsNode::onProjectViewsChanged()
{
    std::vector<std::string> oldNames, newNames;
    {
        QMutexLocker k(&_imp->inputsMutex);
        const std::vector<std::string>& views = getApp()->getProject()->getProjectViewNames();

        oldNames = _imp->inputs;
        //Reverse names
        const std::size_t nViews = views.size();
        _imp->inputs.resize(nViews);
        for (std::size_t i = 0; i < nViews; ++i) {
            _imp->inputs[i] = views[nViews - 1 - i];
        }
        newNames = _imp->inputs;
    }
    const int oldNInputs = (int)oldNames.size();
    const int nInputs = (int)newNames.size();
    std::vector<NodePtr> inputs(oldNInputs);
    NodePtr node = getNode();

    for (int i = 0; i < oldNInputs; ++i) {
        inputs[i] = node->getInput(i);
    }
    node->initializeInputs();

    if (oldNInputs == 0) {
        return;
    }
    // Reconnect each input to the node of its view, found by name: the views may have been reordered, or a view
    // other than the last one removed (#3077). A view whose name is new takes the node of the view that had its
    // index, if that view's name is gone (a renamed view).
    node->beginInputEdition();
    for (int i = 0; i < nInputs; ++i) {
        int from = (int)( std::find(oldNames.begin(), oldNames.end(), newNames[i]) - oldNames.begin() );
        if (from == oldNInputs) {
            const int view = nInputs - 1 - i;
            from = oldNInputs - 1 - view;
            if ( (from < 0) || ( std::find(newNames.begin(), newNames.end(), oldNames[from]) != newNames.end() ) ) {
                from = -1;
            }
        }
        node->disconnectInput(i);
        if ( (from >= 0) && inputs[from] ) {
            node->connectInput(inputs[from], i);
        }
    }
    node->endInputEdition(true);
} // JoinViewsNode::onProjectViewsChanged

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_JoinViewsNode.cpp"
