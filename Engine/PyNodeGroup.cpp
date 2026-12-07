/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2023 The Natron developers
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

#include "PyNodeGroup.h"

#include <cassert>
#include <stdexcept>

#include "Engine/Node.h"
#include "Engine/AppManager.h"
#include "Engine/NodeGroup.h"
#include "Engine/PyNode.h"
#include "Engine/ReadNode.h"
#include "Engine/ViewerInstance.h"
NATRON_NAMESPACE_ENTER
NATRON_PYTHON_NAMESPACE_ENTER

// The Group functions of the Effect of a destroyed or deleted node raise, as its other functions do (see
// raiseIfNodeDeleted()).
// The project (App) is never deleted.
static bool
raiseIfGroupDeleted(const Group* group)
{
    const Effect* effect = dynamic_cast<const Effect*>(group);

    return effect && raiseIfNodeDeleted(effect->getInternalNode().get(), true);
}

Group::Group()
    : _collection()
{
}

void
Group::init(const NodeCollectionPtr& collection)
{
    _collection = collection;
}

Group::~Group()
{
}

Effect*
Group::getNode(const QString& fullySpecifiedName) const
{
    if ( raiseIfGroupDeleted(this) ) {
        return {};
    }
    if ( !_collection.lock() ) {
        return 0;
    }
    NodePtr node = _collection.lock()->getNodeByFullySpecifiedName( fullySpecifiedName.toStdString() );
    if ( node && node->isActivated() ) {
        return new Effect(node);
    } else {
        return NULL;
    }
}

std::list<Effect*>
Group::getChildren() const
{
    if ( raiseIfGroupDeleted(this) ) {
        return {};
    }
    std::list<Effect*> ret;

    if ( !_collection.lock() ) {
        return ret;
    }

    NodesList nodes = _collection.lock()->getNodes();

    for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( (*it)->isActivated() && (*it)->getParentMultiInstanceName().empty() ) {


#if NATRON_VERSION_ENCODED < NATRON_VERSION_ENCODE(3,0,0)
            // In Natron 2, the meta Read node is NOT a Group, hence the internal decoder node is not a child of the Read node.
            // As a result of it, if the user deleted the meta Read node, the internal decoder is node destroyed
            if ((*it)->getIOContainer()) {
                continue;
            }
#endif

            ret.push_back( new Effect(*it) );
        }
    }

    return ret;
}

bool
Group::setViewerWithoutGui(const QString& name,
                           const std::map<int, QString>& inputs)
{
    return setViewerWithoutGuiInternal(name, inputs, false, 0., 0.);
}

bool
Group::setViewerWithoutGui(const QString& name,
                           const std::map<int, QString>& inputs,
                           double x,
                           double y)
{
    return setViewerWithoutGuiInternal(name, inputs, true, x, y);
}

bool
Group::setViewerWithoutGuiInternal(const QString& name,
                                   const std::map<int, QString>& inputs,
                                   bool hasPosition,
                                   double x,
                                   double y)
{
    if ( raiseIfGroupDeleted(this) ) {
        return false;
    }
    NodeCollectionPtr collection = _collection.lock();
    if (!collection) {
        return false;
    }
    std::map<int, std::string> inputNames;
    for (std::map<int, QString>::const_iterator it = inputs.begin(); it != inputs.end(); ++it) {
        if ( (it->first < 0) || (it->first >= ViewerInstance::kNInputs) ) {
            PyErr_SetString( PyExc_ValueError, QString::fromUtf8("setViewerWithoutGui(): %1 is not an input index of a Viewer (0 to %2)")
                             .arg(it->first).arg(ViewerInstance::kNInputs - 1).toStdString().c_str() );

            return false;
        }
        inputNames[it->first] = it->second.toStdString();
    }

    return collection->setViewerWithoutGui(name.toStdString(), inputNames, hasPosition, x, y);
}

NATRON_PYTHON_NAMESPACE_EXIT
NATRON_NAMESPACE_EXIT
