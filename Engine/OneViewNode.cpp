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

#include "OneViewNode.h"

#include <algorithm> // find

#include "Engine/AppManager.h"
#include "Engine/AppInstance.h"
#include "Engine/Curve.h" // KeyFrame
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/RemovedViewChoices.h"

NATRON_NAMESPACE_ENTER

struct OneViewNodePrivate
{
    KnobChoiceWPtr viewKnob;
    // the chosen views that were removed, chosen again by the undo of their removal; not saved
    RemovedViewChoices removedViews;

    OneViewNodePrivate()
        : viewKnob()
        , removedViews()
    {
    }
};

OneViewNode::OneViewNode(NodePtr n)
    : EffectInstance(n)
    , _imp( new OneViewNodePrivate() )
{
    setSupportsRenderScaleMaybe(eSupportsYes);
    if (n) {
        ProjectPtr project = n->getApp()->getProject();
        QObject::connect( project.get(), SIGNAL(projectViewsChanged()), this, SLOT(onProjectViewsChanged()) );
    }
}

OneViewNode::~OneViewNode()
{
}

std::string
OneViewNode::getPluginID() const
{
    return PLUGINID_NATRON_ONEVIEW;
}

std::string
OneViewNode::getPluginLabel() const
{
    return "OneView";
}

std::string
OneViewNode::getPluginDescription() const
{
    return "Takes one view from the input.";
}

void
OneViewNode::getPluginGrouping(std::list<std::string>* grouping) const
{
    grouping->push_back(PLUGIN_GROUP_MULTIVIEW);
}

std::string
OneViewNode::getInputLabel (int /*inputNb*/) const
{
    return "Source";
}

void
OneViewNode::addAcceptedComponents(int /*inputNb*/,
                                   std::list<ImagePlaneDesc>* comps)
{
    comps->push_back( ImagePlaneDesc::getRGBAComponents() );
    comps->push_back( ImagePlaneDesc::getAlphaComponents() );
    comps->push_back( ImagePlaneDesc::getRGBComponents() );
}

void
OneViewNode::addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const
{
    depths->push_back(eImageBitDepthByte);
    depths->push_back(eImageBitDepthShort);
    depths->push_back(eImageBitDepthFloat);
}

void
OneViewNode::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );

    page->setName("controls");

    KnobChoicePtr viewKnob = AppManager::createKnob<KnobChoice>( this, tr("View") );
    viewKnob->setName("view");
    viewKnob->setHintToolTip( tr("View to take from the input") );
    page->addKnob(viewKnob);

    const std::vector<std::string>& views = getApp()->getProject()->getProjectViewNames();
    std::vector<ChoiceOption> options(views.size());
    for (std::size_t i = 0; i < views.size(); ++i) {
        options[i].id = views[i];
    }
    viewKnob->populateChoices(options);

    _imp->viewKnob = viewKnob;
}

bool
OneViewNode::isIdentity(double time,
                        const RenderScale & /*scale*/,
                        const RectI & /*roi*/,
                        ViewIdx /*view*/,
                        double* inputTime,
                        ViewIdx* inputView,
                        int* inputNb)
{
    KnobChoicePtr viewKnob = _imp->viewKnob.lock();
    int view_i = viewKnob->getValue();

    *inputView = ViewIdx(view_i);
    *inputNb = 0;
    *inputTime = time;

    return true;
}

StatusEnum
OneViewNode::getRegionOfDefinition(U64 /*hash*/,
                                   double time,
                                   const RenderScale & scale,
                                   ViewIdx /*view*/,
                                   RectD* rod)
{
    // Every view is the chosen view of the input (isIdentity()), so its region of definition is the one
    // of the input at that view. The default (EffectInstance::getRegionOfDefinition()) asks the input
    // at the view being rendered.
    EffectInstancePtr input = getInput(0);

    if (!input) {
        // the output is black (an identity of a disconnected input): an empty RoD, not a failure (#1602)
        rod->clear();

        return eStatusOK;
    }
    KnobChoicePtr viewKnob = _imp->viewKnob.lock();
    const ViewIdx inputView( viewKnob ? viewKnob->getValue() : 0 );
    bool isProjectFormat = false;

    return input->getRegionOfDefinition_public(input->getRenderHash(), time, scale, inputView, rod, &isProjectFormat);
}

FramesNeededMap
OneViewNode::getFramesNeeded(double time,
                             ViewIdx /*view*/)
{
    FramesNeededMap ret;
    FrameRangesMap& rangeMap = ret[0];
    KnobChoicePtr viewKnob = _imp->viewKnob.lock();
    int view_i = viewKnob->getValue();
    std::vector<RangeD>& ranges = rangeMap[ViewIdx(view_i)];

    ranges.resize(1);
    ranges[0].min = ranges[0].max = time;

    return ret;
}

void
OneViewNode::onProjectViewsChanged()
{
    const std::vector<std::string>& views = getApp()->getProject()->getProjectViewNames();
    KnobChoicePtr viewKnob = _imp->viewKnob.lock();
    const std::string currentView = viewKnob->getActiveEntry().id;
    const int currentIndex = viewKnob->getValue();
    const std::vector<ChoiceOption> oldOptions = viewKnob->getEntries_mt_safe();
    std::vector<std::string> oldViews( oldOptions.size() );
    for (std::size_t i = 0; i < oldOptions.size(); ++i) {
        oldViews[i] = oldOptions[i].id;
    }

    std::vector<ChoiceOption> options(views.size());
    for (std::size_t i = 0; i < views.size(); ++i) {
        options[i].id = views[i];
    }
    viewKnob->populateChoices(options);
    if ( views.empty() ) {
        return;
    }

    // as the OpenFX view params (OfxParamToKnob::onProjectViewsChanged()): the same view wherever it is now; a
    // renamed view keeps its index; a removed view is replaced by the main view, and chosen again when it comes back
    if ( viewKnob->isAnimated(0) ) {
        // the keyframes follow their views by name (KnobChoice::populateChoices(), as for any menu with option IDs);
        // a set of the value would add a keyframe at the current time
        _imp->removedViews.clear();

        return;
    }
    int index = -1;
    if ( (currentIndex >= 0) && ( currentIndex < static_cast<int>( oldViews.size() ) ) ) {
        std::string removed;
        index = remapChosenView(currentIndex, oldViews, views, &_imp->removedViews, &removed);
        if (index < 0) {
            index = currentIndex;
        }
    } else {
        // not a view: the view of its name if there is one, else the main view
        const std::vector<std::string>::const_iterator found = std::find(views.begin(), views.end(), currentView);
        index = ( found != views.end() ) ? static_cast<int>( found - views.begin() ) : 0;
    }
    // a change even when the index stays (a removed view replaced by the main view at its index): the active entry,
    // the menu and the render follow the new view
    KeyFrame key;
    viewKnob->setValue(index, ViewSpec::all(), 0, eValueChangedReasonNatronInternalEdited, &key,
                       currentView != views[index]);
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING

#include "moc_OneViewNode.cpp"
