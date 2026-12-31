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

#include "KnobGuiContainerHelper.h"

#include <algorithm> // max
#include <iterator>
#include <memory>
#include <unordered_map>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QScrollArea>
#include <QGridLayout>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPixmap>
#include <QApplication>
#include <QThread>
#include <QUndoStack>
#include <QUndoCommand>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Gui/CurveEditor.h"
#include "Gui/DopeSheetEditor.h"
#include "Gui/Gui.h"
#include "Gui/KnobGui.h"
#include "Gui/ClickableLabel.h"
#include "Gui/KnobGuiGroup.h"
#include "Gui/EditorUndoStep.h"
#include "Gui/NodeGraph.h"
#include "Gui/NodeGui.h"
#include "Gui/NodeSettingsPanel.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/TabGroup.h"

#define NATRON_FORM_LAYOUT_LINES_SPACING 0
#define NATRON_SETTINGS_VERTICAL_SPACING_PIXELS 3


NATRON_NAMESPACE_ENTER

struct KnobGuiContainerHelperPrivate
{
    KnobGuiContainerHelper* _p;
    KnobHolder* holder;

    // Stores our KnobGui referred to by the internal Knob
    KnobsGuiMapping knobsMap;
    // The entry of knobsMap of each knob, by its address: a panel with thousands of params looked them up in the
    // list several times per param when it was built
    std::unordered_map<const KnobI*, KnobsGuiMapping::iterator> knobsIndex;
    KnobPageGuiWPtr currentPage;
    PagesMap pages;
    QUndoStackPtr undoStack; /*!< undo/redo stack*/
    QUndoCommand* cmdBeingPushed;
    bool clearedStackDuringPush;
    std::unique_ptr<KnobGuiContainerSignalsHandler> signals;

    KnobGuiContainerHelperPrivate(KnobGuiContainerHelper* p,
                                  KnobHolder* holder,
                                  const QUndoStackPtr& stack)
        : _p(p)
        , holder(holder)
        , knobsMap()
        , knobsIndex()
        , currentPage()
        , pages()
        , undoStack()
        , cmdBeingPushed(0)
        , clearedStackDuringPush(false)
        , signals( new KnobGuiContainerSignalsHandler(p) )
    {
        if (stack) {
            undoStack = stack;
        } else {
            undoStack = std::make_shared<QUndoStack>();
        }
    }

    KnobGuiPtr createKnobGui(const KnobIPtr &knob);

    KnobsGuiMapping::iterator findKnobGui(const KnobIPtr& knob);

    void eraseKnobGui(const KnobIPtr& knob, KnobsGuiMapping::iterator it);

    void refreshPagesEnabledness();
};

KnobGuiContainerHelper::KnobGuiContainerHelper(KnobHolder* holder,
                                               const QUndoStackPtr& stack)
    : KnobGuiContainerI()
    , DockablePanelI()
    , _imp( new KnobGuiContainerHelperPrivate(this, holder, stack) )
{
}

KnobGuiContainerHelper::~KnobGuiContainerHelper()
{
    ///Delete the knob gui if they weren't before
    ///normally the onKnobDeletion() function should have cleared them
    for (KnobsGuiMapping::const_iterator it = _imp->knobsMap.begin(); it != _imp->knobsMap.end(); ++it) {
        if (it->second) {
            KnobIPtr knob = it->first.lock();
            it->second->setGuiRemoved();
        }
    }
}

const PagesMap&
KnobGuiContainerHelper::getPages() const
{
    return _imp->pages;
}

KnobGuiPtr
KnobGuiContainerHelper::getKnobGui(const KnobIPtr& knob) const
{
    KnobsGuiMapping::iterator found = _imp->findKnobGui(knob);

    return found != _imp->knobsMap.end() ? found->second : KnobGuiPtr();
}

int
KnobGuiContainerHelper::getItemsSpacingOnSameLine() const
{
    return TO_DPIX(15);
}

KnobGuiPtr
KnobGuiContainerHelperPrivate::createKnobGui(const KnobIPtr &knob)
{
    KnobsGuiMapping::iterator found = findKnobGui(knob);

    if ( found != knobsMap.end() ) {
        return found->second;
    }

    KnobGuiPtr ret( appPTR->createGuiForKnob(knob, _p) );
    assert(ret);
    if (!ret) {
        return ret;
    }
    ret->initialize();
    knobsMap.push_back( std::make_pair(knob, ret) );
    knobsIndex[knob.get()] = std::prev( knobsMap.end() );

    return ret;
}

KnobsGuiMapping::iterator
KnobGuiContainerHelperPrivate::findKnobGui(const KnobIPtr& knob)
{
    std::unordered_map<const KnobI*, KnobsGuiMapping::iterator>::const_iterator found = knobsIndex.find( knob.get() );

    // an entry of a deleted knob whose address was given to another one is not that knob's
    if ( knob && ( found != knobsIndex.end() ) && (found->second->first.lock() == knob) ) {
        return found->second;
    }

    return knobsMap.end();
}

void
KnobGuiContainerHelperPrivate::eraseKnobGui(const KnobIPtr& knob,
                                            KnobsGuiMapping::iterator it)
{
    std::unordered_map<const KnobI*, KnobsGuiMapping::iterator>::iterator found = knobsIndex.find( knob.get() );

    if ( ( found != knobsIndex.end() ) && (found->second == it) ) {
        knobsIndex.erase(found);
    }
    knobsMap.erase(it);
}

KnobPageGuiPtr
KnobGuiContainerHelper::getOrCreateDefaultPage()
{
    const std::vector<KnobIPtr> & knobs = getInternalKnobs();

    // Find in all knobs a page param to set this param into
    std::list<KnobPagePtr> pagesNotDeclaredByPlugin;
    for (U32 i = 0; i < knobs.size(); ++i) {
        KnobPagePtr p = std::dynamic_pointer_cast<KnobPage>( knobs[i]);
        if (p) {
            if (p->isDeclaredByPlugin()) {
                return getOrCreatePage(p);
            } else {
                pagesNotDeclaredByPlugin.push_back(p);
            }
        }
    }
    if (!pagesNotDeclaredByPlugin.empty()) {
        return getOrCreatePage(pagesNotDeclaredByPlugin.front());
    }
    // The plug-in didn't specify any page, it should have been caught before in Node::getOrCreateMainPage for nodes
    // Anyway create one.

    KnobPagePtr mainPage = AppManager::createKnob<KnobPage>( _imp->holder, KnobHolder::tr("Settings") );
    if (mainPage) {
        return getOrCreatePage(mainPage);
    }

    return KnobPageGuiPtr();
}

KnobPageGuiPtr
KnobGuiContainerHelper::getCurrentPage() const
{
    return _imp->currentPage.lock();
}

void
KnobGuiContainerHelper::setCurrentPage(const KnobPageGuiPtr& curPage)
{
    _imp->currentPage = curPage;
    _imp->refreshPagesEnabledness();
}

KnobPageGuiPtr
KnobGuiContainerHelper::getOrCreatePage(const KnobPagePtr& page)
{

    if (!page || page->getIsToolBar()) {
        return KnobPageGuiPtr();
    }
    if ( !isPagingEnabled() && (_imp->pages.size() > 0) ) {
        return _imp->pages.begin()->second;
    }

    // If the page is already created, return it
    assert(page);
    PagesMap::iterator found = _imp->pages.find(page);
    if ( found != _imp->pages.end() ) {
        return found->second;
    }


    QWidget* newTab;
    QWidget* layoutContainer;

    // The widget parent of the page
    QWidget* pagesContainer = getPagesContainer();
    assert(pagesContainer);

    // Check If the page main widget should be a scrollarea
    if ( useScrollAreaForTabs() ) {
        QScrollArea* sa = new QScrollArea(pagesContainer);
        layoutContainer = new QWidget(sa);
        layoutContainer->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        sa->setWidgetResizable(true);
        sa->setWidget(layoutContainer);
        newTab = sa;
    } else {
        // Otherwise let the derived class create the main widget
        newTab = createPageMainWidget(pagesContainer);
        layoutContainer = newTab;
    }

    // The container layout is always a grid layout
    QGridLayout *tabLayout = new QGridLayout(layoutContainer);
    tabLayout->setObjectName( QString::fromUtf8("formLayout") );
    layoutContainer->setLayout(tabLayout);
    tabLayout->setColumnStretch(1, 1);
    tabLayout->setSpacing( TO_DPIY(NATRON_FORM_LAYOUT_LINES_SPACING) );

    // Create the page gui
    KnobPageGuiPtr pageGui = std::make_shared<KnobPageGui>();
    pageGui->currentRow = 0;
    pageGui->tab = newTab;
    pageGui->pageKnob = page;
    pageGui->groupAsTab = 0;
    pageGui->gridLayout = tabLayout;

    KnobSignalSlotHandlerPtr handler = page->getSignalSlotHandler();
    QObject::connect( handler.get(), SIGNAL(labelChanged()), _imp->signals.get(), SLOT(onPageLabelChangedInternally()) );
    QObject::connect( handler.get(), SIGNAL(secretChanged()), _imp->signals.get(), SLOT(onPageSecretnessChanged()) );

    // Add the page to the container (most likely a tab widget). A page that is already secret when the panel is built
    // (a loaded project, a plug-in that hides it at instance creation) gets no tab: refreshPagesOrder() adds it once
    // it is visible again.
    if ( isPagingEnabled() && page->getIsSecret() ) {
        newTab->hide();
    } else {
        addPageToPagesContainer(pageGui);
    }

    pageGui->tab->setToolTip( QString::fromUtf8( page->getHintToolTip().c_str() ) );

    _imp->pages.insert( std::make_pair(page, pageGui) );

    return pageGui;
} // KnobGuiContainerHelper::getOrCreatePage

static QPixmap
getStandardIcon(QMessageBox::Icon icon,
                int size,
                QWidget* widget)
{
    QStyle *style = widget ? widget->style() : QApplication::style();
    QIcon tmpIcon;

    switch (icon) {
    case QMessageBox::Information:
        tmpIcon = style->standardIcon(QStyle::SP_MessageBoxInformation, 0, widget);
        break;
    case QMessageBox::Warning:
        tmpIcon = style->standardIcon(QStyle::SP_MessageBoxWarning, 0, widget);
        break;
    case QMessageBox::Critical:
        tmpIcon = style->standardIcon(QStyle::SP_MessageBoxCritical, 0, widget);
        break;
    case QMessageBox::Question:
        tmpIcon = style->standardIcon(QStyle::SP_MessageBoxQuestion, 0, widget);
    default:
        break;
    }
    if ( !tmpIcon.isNull() ) {
        return tmpIcon.pixmap(size, size);
    }

    return QPixmap();
}

/**
 * @brief Given a knob "ref" within a vector of knobs, returns a vector
 * of all knobs that should be on the same horizontal line as this knob.
 * *hint is where ref is looked for first, and is set to the index after it: the knobs are usually
 * given in the order of the vector, which made a group of thousands of params quadratic.
 **/
static void
findKnobsOnSameLine(const KnobsVec& knobs,
                    const KnobIPtr& ref,
                    KnobsVec& knobsOnSameLine,
                    std::size_t* hint)
{
    int idx = -1;

    if ( (*hint < knobs.size()) && (knobs[*hint] == ref) ) {
        idx = static_cast<int>(*hint);
    } else {
        for (U32 k = 0; k < knobs.size(); ++k) {
            if (knobs[k] == ref) {
                idx = k;
                break;
            }
        }
    }
    *hint = static_cast<std::size_t>(idx + 1);
    assert(idx != -1);
    if (idx < 0) {
        return;
    }
    ///find all knobs backward that are on the same line.
    int k = idx - 1;
    KnobIPtr parent = ref->getParentKnob();

    while ( k >= 0 && !knobs[k]->isNewLineActivated() ) {
        if (parent) {
            assert(knobs[k]->getParentKnob() == parent);
            knobsOnSameLine.push_back(knobs[k]);
        } else {
            if ( !knobs[k]->getParentKnob() &&
                 !dynamic_cast<KnobPage*>( knobs[k].get() ) &&
                 !dynamic_cast<KnobGroup*>( knobs[k].get() ) ) {
                knobsOnSameLine.push_back(knobs[k]);
            }
        }
        --k;
    }

    ///find all knobs forward that are on the same line.
    k = idx;
    while ( k < (int)(knobs.size() - 1) && !knobs[k]->isNewLineActivated() ) {
        if (parent) {
            assert(knobs[k + 1]->getParentKnob() == parent);
            knobsOnSameLine.push_back(knobs[k + 1]);
        } else {
            if ( !knobs[k + 1]->getParentKnob() &&
                 !dynamic_cast<KnobPage*>( knobs[k + 1].get() ) &&
                 !dynamic_cast<KnobGroup*>( knobs[k + 1].get() ) ) {
                knobsOnSameLine.push_back(knobs[k + 1]);
            }
        }
        ++k;
    }
}

const KnobsVec&
KnobGuiContainerHelper::getInternalKnobs() const
{
    return _imp->holder->getKnobs();
}

const KnobsGuiMapping&
KnobGuiContainerHelper::getKnobsMapping() const
{
    return _imp->knobsMap;
}

void
KnobGuiContainerHelper::initializeKnobs()
{
    initializeKnobVector( _imp->holder->getKnobs() );
    _imp->refreshPagesEnabledness();
    refreshCurrentPage();

    onKnobsInitialized();
}

void
KnobGuiContainerHelper::initializeKnobVectorInternal(const KnobsVec& siblingsVec,
                                                     KnobsVec* regularKnobsVec)
{
    // A pointer to the container of the last knob created on the same row
    QWidget* lastRowWidget = 0;

    // Hold a pointer to the previous child if the previous child did not want to create a new line
    KnobsVec::const_iterator prev = siblingsVec.end();

    // The children of the parent group of the last knob, and where to look for the next knob in them or in
    // siblingsVec (see findKnobsOnSameLine()): read once per group, not once per knob
    KnobGroup* lastParentGroup = 0;
    KnobsVec groupsiblings;
    std::size_t groupHint = 0;
    std::size_t siblingsHint = 0;

    for (KnobsVec::const_iterator it2 = siblingsVec.begin(); it2 != siblingsVec.end(); ++it2) {
        bool makeNewLine = true;
        int lastKnobSpacing = 0;
        KnobGroup *isGroup = dynamic_cast<KnobGroup*>( it2->get() );

        // A vector of all other knobs on the same line
        KnobsVec knobsOnSameLine;

        // If the knob is dynamic (i:e created after the initial creation of knobs)
        // it can be added as part of a group defined earlier hence we have to insert it at the proper index.
        KnobIPtr parentKnob = (*it2)->getParentKnob();
        KnobGroup* isParentGroup = dynamic_cast<KnobGroup*>( parentKnob.get() );

        // Determine if we should create this knob on a new line or use the one created before
        if (!isGroup) {
            if ( ( prev != siblingsVec.end() ) && !(*prev)->isNewLineActivated() ) {
                makeNewLine = false;
                lastKnobSpacing = (*prev)->getSpacingBetweenitems();
            }
            if (isParentGroup) {
                // If the parent knob is a group, knobs on the same line have to be found in the children
                // of the parent
                if (isParentGroup != lastParentGroup) {
                    groupsiblings = isParentGroup->getChildren();
                    lastParentGroup = isParentGroup;
                    groupHint = 0;
                }
                findKnobsOnSameLine(groupsiblings, *it2, knobsOnSameLine, &groupHint);
            } else {
                // Parent is a page, find the siblings in the children of the page
                findKnobsOnSameLine(siblingsVec, *it2, knobsOnSameLine, &siblingsHint);
            }
        }

        // Create this knob
        KnobGuiPtr newGui = findKnobGuiOrCreate(*it2, makeNewLine, lastKnobSpacing, lastRowWidget, knobsOnSameLine);

        // Childrens cannot be on the same row than their parent
        if (!isGroup && newGui) {
            lastRowWidget = newGui->getFieldContainer();
        }


        if ( prev == siblingsVec.end() ) {
            prev = siblingsVec.begin();
        } else {
            ++prev;
        }

        // Remove it from the "regularKnobs" to mark it as created as we will use them later
        if (regularKnobsVec) {
            std::vector<KnobIPtr>::iterator foundRegular = std::find(regularKnobsVec->begin(), regularKnobsVec->end(), *it2);
            if ( foundRegular != regularKnobsVec->end() ) {
                regularKnobsVec->erase(foundRegular);
            }
        }
    }
} // KnobGuiContainerHelper::initializeKnobVectorInternal

void
KnobGuiContainerHelper::initializeKnobVector(const KnobsVec& knobs)
{
    // Extract pages first and initialize them recursively
    // All other knobs are put in regularKnobs
    std::list<KnobPagePtr> pages;
    KnobsVec regularKnobs;

    for (std::size_t i = 0; i < knobs.size(); ++i) {
        KnobPagePtr isPage = std::dynamic_pointer_cast<KnobPage>(knobs[i]);
        if (isPage) {
            if (!isPage->getIsToolBar()) {
                pages.push_back(isPage);
            }
        } else {
            regularKnobs.push_back(knobs[i]);
        }
    }
    for (std::list<KnobPagePtr>::iterator it = pages.begin(); it != pages.end(); ++it) {
        // Create page
        KnobGuiPtr knobGui = findKnobGuiOrCreate( *it, true /*makeNewLine*/, 0/*lastKnobSpacing*/,  0 /*lastRowWidget*/, KnobsVec() /*knobsOnSameLine*/);
        Q_UNUSED(knobGui);

        // Create its children
        KnobsVec children = (*it)->getChildren();
        initializeKnobVectorInternal(children, &regularKnobs);
    }

    // For knobs that did not belong to a page,  create them
    initializeKnobVectorInternal(regularKnobs, 0);
    refreshTabWidgetMaxHeight();
}

static void
workAroundGridLayoutBug(QGridLayout* layout)
{
    // See http://stackoverflow.com/questions/14033902/qt-qgridlayout-automatically-centers-moves-items-to-the-middle for
    // a bug of QGridLayout: basically all items are centered, but we would like to add stretch in the bottom of the layout.
    // To do this we add an empty widget with an expanding vertical size policy, moved to a new last row after each row.
    // The layout keeps it in a property: looking for it row by row, with one QGridLayout::itemAtPosition() (a walk of
    // all the items) per row, made the panel of a plug-in with thousands of params (most of them secret, each with its
    // own row) take minutes to open. Its item was added before the widgets of the last row, near the end of the items.
    const char* const spacerProperty = "natronBottomSpacer";
    QWidget* foundSpacer = qobject_cast<QWidget*>( layout->property(spacerProperty).value<QObject*>() );

    if (foundSpacer) {
        // as layout->removeWidget(foundSpacer), from the end
        for (int i = layout->count() - 1; i >= 0; --i) {
            if (layout->itemAt(i)->widget() == foundSpacer) {
                delete layout->takeAt(i);
                layout->invalidate();
                break;
            }
        }
    } else {
        foundSpacer = new QWidget( layout->parentWidget() );
        foundSpacer->setObjectName( QString::fromUtf8("emptyWidget") );
        foundSpacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        // the spacer is a child of the widget of the layout: it lives as long as the layout
        layout->setProperty( spacerProperty, QVariant::fromValue<QObject*>(foundSpacer) );
    }

    ///And add our stretch
    layout->addWidget(foundSpacer, layout->rowCount(), 0, 1, 2);
}

// Whether the param has a row in the layout of the panel
static bool
hasKnobRow(const KnobGuiPtr& knobGui)
{
    return knobGui->hasWidgetBeenCreated() || knobGui->areWidgetsDeferred();
}

// The row of the tab group of group in layout, or -1
static int
tabGroupRow(KnobGuiGroup* group,
            QGridLayout* layout)
{
    TabGroup* tabs = group->getTabWidget();
    const int tabsIndex = tabs ? layout->indexOf(tabs) : -1;
    int row = -1;

    if (tabsIndex >= 0) {
        int column, rowSpan, columnSpan;
        layout->getItemPosition(tabsIndex, &row, &column, &rowSpan, &columnSpan);
    }

    return row;
}

// The last row, in layout, of the children of group and of the rows under them, or -1 if none has a row. The rows of
// the children follow their order, except for the tabs, which share the tab group of the group, put at the first tab:
// that is the last row of the children that has one (the last row under it for a group, whose children come after
// it), or the row of the tab group if it is lower. A tab has no row of its own, and a deleted child has none either.
static int
lastRowOfChildren(KnobGuiGroup* group,
                  QGridLayout* layout)
{
    const std::list<KnobGuiWPtr>& children = group->getChildren();
    int last = tabGroupRow(group, layout);

    for (std::list<KnobGuiWPtr>::const_reverse_iterator it = children.rbegin(); it != children.rend(); ++it) {
        KnobGuiPtr child = it->lock();
        if ( !child || !hasKnobRow(child) ) {
            continue;
        }
        KnobGroupPtr childIsGroup = std::dynamic_pointer_cast<KnobGroup>( child->getKnob() );
        if ( childIsGroup && childIsGroup->isTab() ) {
            continue;
        }
        int row = child->getActualIndexInLayout();
        if (row < 0) {
            continue;
        }
        KnobGuiGroup* childGroup = dynamic_cast<KnobGuiGroup*>( child.get() );
        if (childGroup) {
            row = std::max( row, lastRowOfChildren(childGroup, layout) );
        }

        return std::max(last, row);
    }

    return last;
}

// The label of a param and its warning indicator, in labelLayout if it is not 0
static void
createKnobLabel(const KnobGuiPtr& ret,
                QWidget* parent,
                QHBoxLayout* labelLayout,
                KnobClickableLabel** labelOut,
                Label** warningLabelOut)
{
    KnobIPtr knob = ret->getKnob();
    const std::string& labelIconFilePath = knob->getIconLabel();
    KnobClickableLabel* label = new KnobClickableLabel(QString(), ret, parent);
    Label* warningLabel = new Label(parent);
    warningLabel->setVisible(false);
    QFontMetrics fm(label->font(), 0);
    int pixSize = fm.height();
    QPixmap stdErrorPix;
    stdErrorPix = getStandardIcon(QMessageBox::Critical, pixSize, label);
    warningLabel->setPixmap(stdErrorPix);

    bool pixmapSet = false;
    if ( !labelIconFilePath.empty() ) {
        QPixmap pix;

        if (labelIconFilePath == "dialog-warning") {
            pix = getStandardIcon(QMessageBox::Warning, pixSize, label);
        } else if (labelIconFilePath == "dialog-question") {
            pix = getStandardIcon(QMessageBox::Question, pixSize, label);
        } else if (labelIconFilePath == "dialog-error") {
            pix = stdErrorPix;
        } else if (labelIconFilePath == "dialog-information") {
            pix = getStandardIcon(QMessageBox::Information, pixSize, label);
        } else {
            pix.load( QString::fromUtf8( labelIconFilePath.c_str() ) );
            if (pix.width() != pixSize) {
                pix = pix.scaled(pixSize, pixSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            }
        }
        if ( !pix.isNull() ) {
            pixmapSet = true;
            label->setPixmap(pix);
        }
    }
    if (!pixmapSet) {
        QString labelStr( QString::fromUtf8( ret->getDescriptionLabel().c_str() ) );
        /*labelStr += ":";*/
        if ( ret->isLabelBold() ) {
            label->setBold(true);
        }
        label->setText_overload(labelStr );
    }
    QObject::connect( label, SIGNAL(clicked(bool)), ret.get(), SIGNAL(labelClicked(bool)) );

    if (labelLayout) {
        labelLayout->addWidget(warningLabel);
        labelLayout->addWidget(label);
    }
    *labelOut = label;
    *warningLabelOut = warningLabel;
}

// The layout of a row (fieldContainer) or of its label (labelContainer)
static QHBoxLayout*
createKnobRowLayout(QWidget* container)
{
    QHBoxLayout* layout = new QHBoxLayout(container);

    layout->setContentsMargins( TO_DPIX(3), 0, 0, TO_DPIY(NATRON_SETTINGS_VERTICAL_SPACING_PIXELS) );
    layout->setSpacing( TO_DPIY(2) );

    return layout;
}

KnobGuiPtr
KnobGuiContainerHelper::findKnobGuiOrCreate(const KnobIPtr & knob,
                                            bool makeNewLine,
                                            int lastKnobLineSpacing,
                                            QWidget* lastRowWidget,
                                            const KnobsVec& knobsOnSameLine)
{
    assert(knob);

    // Groups and Pages have special cases in the following code as they are containers
    KnobGroupPtr isGroup = std::dynamic_pointer_cast<KnobGroup>(knob);
    KnobPagePtr isPage = std::dynamic_pointer_cast<KnobPage>(knob);

    // Is this knob already described in the gui ?
    {
        KnobsGuiMapping::const_iterator it = _imp->findKnobGui(knob);
        if ( ( it != _imp->knobsMap.end() ) && it->second ) {
            if (isPage) {
                return it->second;
            } else if ( isGroup && ( ( !isGroup->isTab() && it->second->hasWidgetBeenCreated() ) || isGroup->isTab() ) ) {
                return it->second;
            } else if ( it->second->hasWidgetBeenCreated() || it->second->areWidgetsDeferred() ) {
                return it->second;
            }
        }
    }


    // For a page, create it if needed and recursively describe its children
    if (isPage) {
        if ( isPage->getChildren().empty() ) {
            return KnobGuiPtr();
        }
        getOrCreatePage(isPage);
        KnobsVec children = isPage->getChildren();
        initializeKnobVector(children);

        return KnobGuiPtr();
    }

    // Create the actual knob gui object
    KnobGuiPtr ret = _imp->createKnobGui(knob);
    if (!ret) {
        return KnobGuiPtr();
    }

    KnobIPtr parentKnob = knob->getParentKnob();
    assert(parentKnob || !isPagingEnabled());

    KnobGroupPtr parentIsGroup = std::dynamic_pointer_cast<KnobGroup>(parentKnob);
    KnobGuiGroup* parentGui = 0;

    // If this knob is within a group, make sure the group is created so far
    if (parentIsGroup) {
        parentGui = dynamic_cast<KnobGuiGroup*>( findKnobGuiOrCreate( parentKnob, true, 0, 0, KnobsVec() ).get() );
    }

    // So far the knob could have no parent, in which case we force it to be in the default page.
    if (!parentKnob) {
        KnobPageGuiPtr defPage = getOrCreateDefaultPage();
        defPage->pageKnob.lock()->addKnob(knob);
        parentKnob = defPage->pageKnob.lock();
    }

    assert(parentKnob);

    // For group only create the widgets if it is not a tab, otherwise do a special case
    if ( isGroup  && isGroup->isTab() ) {
        KnobPagePtr parentIsPage = std::dynamic_pointer_cast<KnobPage>(parentKnob);
        if (!parentKnob || parentIsPage) {
            KnobPageGuiPtr page = getOrCreatePage(parentIsPage);

            // Create the frame for the group that are set as tabs within this tab
            bool existed = true;
            if (!page->groupAsTab) {
                existed = false;
                page->groupAsTab = new TabGroup( getPagesContainer() );
            }
            page->groupAsTab->addTab( isGroup, QString::fromUtf8( isGroup->getLabel().c_str() ) );
            if (!existed) {
                // the tab bar takes the row, even if its tabs have no params yet (an empty row has no height)
                page->gridLayout->addWidget(page->groupAsTab, page->currentRow, 0, 1, 2);
                ++page->currentRow;
            }

            page->groupAsTab->refreshTabSecretNess( isGroup.get() );
        } else {
            // This is a group inside a group
            assert(parentIsGroup);
            assert(parentGui);
            if (parentGui) {
                // the tab group of a group is put in the layout at its first tab: the later ones would move it
                const bool tabGroupExisted = parentGui->getTabWidget() != 0;
                TabGroup* groupAsTab = parentGui->getOrCreateTabWidget();
                assert(groupAsTab);
                if (groupAsTab) {
                    groupAsTab->addTab( isGroup, QString::fromUtf8( isGroup->getLabel().c_str() ) );

                    if ( parentIsGroup && parentIsGroup->isTab() ) {
                        // Insert the tab in the layout of the parent
                        // Find the page in the parentParent group
                        KnobIPtr parentParent = parentKnob->getParentKnob();
                        assert(parentParent);
                        KnobGroupPtr parentParentIsGroup = std::dynamic_pointer_cast<KnobGroup>(parentParent);
                        KnobPagePtr parentParentIsPage = std::dynamic_pointer_cast<KnobPage>(parentParent);
                        assert(parentParentIsGroup || parentParentIsPage);
                        TabGroup* parentTabGroup = 0;
                        if (parentParentIsPage) {
                            KnobPageGuiPtr page = getOrCreatePage(parentParentIsPage);
                            assert(page);
                            parentTabGroup = page->groupAsTab;
                        } else {
                            KnobsGuiMapping::iterator it = _imp->findKnobGui(parentParent);
                            assert( it != _imp->knobsMap.end() );
                            KnobGuiGroup* parentParentGroupGui = dynamic_cast<KnobGuiGroup*>( it->second.get() );
                            assert(parentParentGroupGui);
                            parentTabGroup = parentParentGroupGui->getOrCreateTabWidget();
                        }

                        QGridLayout* layout = parentTabGroup->addTab( parentIsGroup, QString::fromUtf8( parentIsGroup->getLabel().c_str() ) );
                        assert(layout);
                        layout->addWidget(groupAsTab, 0, 0, 1, 2);
                    } else if (!tabGroupExisted) {
                        KnobPagePtr topLevelPage = knob->getTopLevelPage();
                        KnobPageGuiPtr page = getOrCreatePage(topLevelPage);
                        assert(page);
                        page->gridLayout->addWidget(groupAsTab, page->currentRow, 0, 1, 2);
                        ++page->currentRow;
                    }
                    groupAsTab->refreshTabSecretNess( isGroup.get() );
                }
                // the group shows and hides the tab with its other children, which shows and hides its params
                // (this runs once per tab: the early return above catches the tabs that have a KnobGui)
                parentGui->addKnob(ret);
            }
        }
    }
    // If widgets for the KnobGui have already been created, don't do the following
    else if ( !ret->hasWidgetBeenCreated() ) {
        // Get the top level parent
        KnobPagePtr isTopLevelParentAPage = std::dynamic_pointer_cast<KnobPage>(parentKnob);
        KnobIPtr parentKnobTmp = parentKnob;
        while (parentKnobTmp && !isTopLevelParentAPage) {
            parentKnobTmp = parentKnobTmp->getParentKnob();
            if (parentKnobTmp) {
                isTopLevelParentAPage = std::dynamic_pointer_cast<KnobPage>(parentKnobTmp);
            }
        }

        // Find in which page the knob should be
        assert(isTopLevelParentAPage);

        KnobPageGuiPtr page = getOrCreatePage(isTopLevelParentAPage);
        if (!page) {
            return ret;
        }
        ///retrieve the form layout
        QGridLayout* layout = page->gridLayout;

        // If the knob has specified that it didn't want to trigger a new line, decrement the current row
        // index of the tab
        if (!makeNewLine) {
            --page->currentRow;
        }

        // A secret param that has its own row gets an empty row, and its widgets when it is first shown: most of the
        // params of a plug-in with thousands of them are secret, and their widgets made its panel slow to open
        const bool deferWidgets = makeNewLine && knob->isNewLineActivated() && knobsOnSameLine.empty() && !isGroup &&
                                  !knob->isDynamicallyCreated() && !knob->getCustomInteract() && knob->getIsSecret() &&
                                  !ret->isLabelOnSameColumn() && ret->canCreateWidgetsLater();
        QWidget* fieldContainer = 0;
        QHBoxLayout* fieldLayout = 0;

        if (makeNewLine) {
            ///if new line is not turned off, create a new line
            fieldContainer = createKnobHorizontalFieldContainer(page->tab);
            if (!deferWidgets) {
                fieldLayout = createKnobRowLayout(fieldContainer);
                fieldLayout->setAlignment(Qt::AlignLeft);
            }
        } else {
            ///otherwise re-use the last row's widget and layout
            assert(lastRowWidget);
            fieldContainer = lastRowWidget;
            fieldLayout = dynamic_cast<QHBoxLayout*>( fieldContainer->layout() );
        }

        assert(fieldContainer);
        assert(fieldLayout || deferWidgets);

        ///Create the label if needed
        KnobClickableLabel* label = 0;
        Label* warningLabel = 0;
        QWidget *labelContainer = 0;
        QHBoxLayout *labelLayout = 0;
        const bool hasLabel = ret->shouldCreateLabel();
        if (hasLabel) {
            if (makeNewLine) {
                labelContainer = new QWidget(page->tab);
                if (!deferWidgets) {
                    labelLayout = createKnobRowLayout(labelContainer);
                }
            }
            if (!deferWidgets) {
                createKnobLabel(ret, page->tab, labelLayout, &label, &warningLabel);
            }
        } // hasLabel

        /*
         * Find out in which layout the knob should be: either in the layout of the page or in the layout of
         * the nearest parent group tab in the hierarchy
         */
        KnobGroupPtr closestParentGroupTab;
        KnobIPtr parentTmp = parentKnob;
        assert(parentKnobTmp);
        while (!closestParentGroupTab) {
            KnobGroupPtr parentGroup = std::dynamic_pointer_cast<KnobGroup>(parentTmp);
            if ( parentGroup && parentGroup->isTab() ) {
                closestParentGroupTab = parentGroup;
            }
            parentTmp = parentTmp->getParentKnob();
            if (!parentTmp) {
                break;
            }
        }

        if (closestParentGroupTab) {
            /*
             * At this point we know that the parent group (which is a tab in the TabWidget) will have at least 1 knob
             * so ensure it is added to the TabWidget.
             * There are 2 possibilities, either the parent of the group tab is another group, in which case we have to
             * make sure the TabWidget is visible in the parent TabWidget of the group, otherwise we just add the TabWidget
             * to the on of the page.
             */

            KnobIPtr parentParent = closestParentGroupTab->getParentKnob();
            KnobGroup* parentParentIsGroup = dynamic_cast<KnobGroup*>( parentParent.get() );
            KnobPagePtr parentParentIsPage = std::dynamic_pointer_cast<KnobPage>(parentParent);

            assert(parentParentIsGroup || parentParentIsPage);
            if (parentParentIsGroup) {
                KnobGuiGroup* parentParentGroupGui = dynamic_cast<KnobGuiGroup*>( findKnobGuiOrCreate( parentParent, true, 0,  0, KnobsVec() ).get() );
                assert(parentParentGroupGui);
                if (parentParentGroupGui) {
                    TabGroup* groupAsTab = parentParentGroupGui->getOrCreateTabWidget();
                    assert(groupAsTab);
                    layout = groupAsTab->addTab( closestParentGroupTab, QString::fromUtf8( closestParentGroupTab->getLabel().c_str() ) );
                }
            } else if (parentParentIsPage) {
                KnobPageGuiPtr page = getOrCreatePage(parentParentIsPage);
                assert(page);
                assert(page->groupAsTab);
                layout = page->groupAsTab->addTab( closestParentGroupTab, QString::fromUtf8( closestParentGroupTab->getLabel().c_str() ) );
            }
            assert(layout);
        }

        if (deferWidgets) {
            ret->reserveRowForLaterWidgets(fieldContainer, labelContainer);
        } else {
            // Fill the fieldLayout with the widgets
            ret->createGUI(fieldContainer, labelContainer, label, warningLabel, fieldLayout, makeNewLine, lastKnobLineSpacing,
                           knobsOnSameLine);

            ret->setEnabledSlot();
        }

        // Must add the row to the layout before calling setSecret()
        if (makeNewLine) {
            int rowIndex;
            if (closestParentGroupTab) {
                rowIndex = layout->rowCount();
            } else if ( parentGui && knob->isDynamicallyCreated() ) {
                // after the last row of the group's children and of the rows under them
                rowIndex = lastRowOfChildren(parentGui, layout);
                if (rowIndex < 0) {
                    rowIndex = parentGui->getActualIndexInLayout();
                }
                ++rowIndex;
            } else {
                rowIndex = page->currentRow;
            }


            const bool labelOnSameColumn = ret->isLabelOnSameColumn();
            Qt::Alignment labelAlignment;

            if (isGroup) {
                labelAlignment = Qt::AlignLeft;
            } else {
                labelAlignment = Qt::AlignRight;
            }

            if (!hasLabel) {
                layout->addWidget(fieldContainer, rowIndex, 0, 1, 2);
            } else {
                if (labelContainer) {
                    if (labelOnSameColumn) {
                        labelLayout->addWidget(fieldContainer);
                        layout->addWidget(labelContainer, rowIndex, 0, 1, 2);
                    } else {
                        layout->addWidget(labelContainer, rowIndex, 0, 1, 1, labelAlignment);
                        layout->addWidget(fieldContainer, rowIndex, 1, 1, 1);
                    }
                }
            }

            workAroundGridLayoutBug(layout);
        } // makeNewLine

        ret->setSecret();

        if ( !deferWidgets && knob->isNewLineActivated() && ret->shouldAddStretch() ) {
            fieldLayout->addStretch();
        }


        ///increment the row count
        ++page->currentRow;

        if (parentIsGroup && parentGui) {
            parentGui->addKnob(ret);
        }
    } //  if ( !ret->hasWidgetBeenCreated() && ( !isGroup || !isGroup->isTab() ) ) {


    // If the knob is a group, create all the children
    if (isGroup) {
        KnobsVec children = isGroup->getChildren();
        initializeKnobVector(children);
    }

    return ret;
} // findKnobGuiOrCreate

void
KnobGuiContainerHelper::createDeferredKnobWidgets(const KnobGuiPtr& knobGui)
{
    // as findKnobGuiOrCreate() does for a param that has its own row, in the containers that it reserved
    assert( knobGui->areWidgetsDeferred() );
    QWidget* fieldContainer = knobGui->getFieldContainer();
    QWidget* labelContainer = knobGui->getLabelContainer();
    assert(fieldContainer);
    QHBoxLayout* fieldLayout = createKnobRowLayout(fieldContainer);
    fieldLayout->setAlignment(Qt::AlignLeft);

    KnobClickableLabel* label = 0;
    Label* warningLabel = 0;
    if (labelContainer) {
        createKnobLabel( knobGui, labelContainer, createKnobRowLayout(labelContainer), &label, &warningLabel );
    }
    knobGui->createGUI( fieldContainer, labelContainer, label, warningLabel, fieldLayout, true /*isOnNewLine*/, 0,
                        KnobsVec() );
    knobGui->setEnabledSlot();
    if ( knobGui->shouldAddStretch() ) {
        fieldLayout->addStretch();
    }
}

QWidget*
KnobGuiContainerHelper::createKnobHorizontalFieldContainer(QWidget* parent) const
{
    return new QWidget(parent);
}

void
KnobGuiContainerHelper::deleteKnobGui(const KnobIPtr& knob)
{
    // The undo commands of the Curve Editor hold the curves that they edit, which belong to the GUI of the
    // parameters: a command on a parameter whose GUI is deleted here (Effect.removeParam(), a user parameter edited
    // or made again) would edit a deleted curve, so the Curve Editor forgets the edits of the node; so does the Dope
    // Sheet, whose commands hold the rows of the parameters
    const EffectInstance* effect = dynamic_cast<const EffectInstance*>( knob->getHolder() );
    Gui* gui = getGui();
    if ( effect && gui && gui->getCurveEditor() ) {
        gui->getCurveEditor()->forgetUndoHistoryOf( effect->getNode().get() );
    }
    if ( effect && gui && gui->getDopeSheetEditor() ) {
        gui->getDopeSheetEditor()->forgetUndoHistoryOf( effect->getNode().get() );
    }

    KnobPagePtr isPage = std::dynamic_pointer_cast<KnobPage>(knob);

    if ( isPage && isPagingEnabled() ) {
        // Remove the page and all its children
        PagesMap::iterator found = _imp->pages.find(isPage);
        if ( found != _imp->pages.end() ) {
            _imp->refreshPagesEnabledness();

            KnobsVec children = isPage->getChildren();
            for (U32 i = 0; i < children.size(); ++i) {
                deleteKnobGui(children[i]);
            }

            found->second->tab->deleteLater();
            found->second->currentRow = 0;
            _imp->pages.erase(found);
        }
    } else {
        // This is not a page or paging is disabled

        KnobGroup* isGrp = dynamic_cast<KnobGroup*>( knob.get() );
        if (isGrp) {
            KnobsVec children = isGrp->getChildren();
            for (U32 i = 0; i < children.size(); ++i) {
                deleteKnobGui(children[i]);
            }
        }
        if ( isGrp && isGrp->isTab() ) {
            // Remove the tab from the tab group that holds it, of a page or of a group: the parent of the param is
            // already reset when Effect.removeParam() deletes its GUI (KnobHolder::deleteKnob())
            for (PagesMap::iterator it = _imp->pages.begin(); it != _imp->pages.end(); ++it) {
                TabGroup* groupAsTab = it->second->groupAsTab;
                if ( groupAsTab && groupAsTab->hasTab(isGrp) ) {
                    groupAsTab->removeTab(isGrp);
                    if ( groupAsTab->isEmpty() ) {
                        delete it->second->groupAsTab;
                        it->second->groupAsTab = 0;
                    }
                }
            }
            for (KnobsGuiMapping::iterator it = _imp->knobsMap.begin(); it != _imp->knobsMap.end(); ++it) {
                KnobGuiGroup* groupGui = dynamic_cast<KnobGuiGroup*>( it->second.get() );
                TabGroup* groupAsTab = groupGui ? groupGui->getTabWidget() : 0;
                if ( groupAsTab && groupAsTab->hasTab(isGrp) ) {
                    groupAsTab->removeTab(isGrp);
                    if ( groupAsTab->isEmpty() ) {
                        groupGui->removeTabWidget();
                    }
                }
            }

            KnobsGuiMapping::iterator it  = _imp->findKnobGui(knob);
            if ( it != _imp->knobsMap.end() ) {
                _imp->eraseKnobGui(knob, it);
            }
        } else {
            KnobsGuiMapping::iterator it  = _imp->findKnobGui(knob);
            if ( it != _imp->knobsMap.end() ) {
                it->second->removeGui();
                _imp->eraseKnobGui(knob, it);
            }
        }
    }

    // the Curve Editor and the Dope Sheet have a row for each animated parameter, which holds its GUI: the rows of the
    // node are made again without the deleted one, as in DockablePanel::onKnobsRecreated(), which Effect.removeParam()
    // and the deletion of a parameter in the Manage User Parameters dialog don't call (the row stayed, and in the Dope
    // Sheet a click on the node's row failed an assertion); only while its panel is open, as both hold only those
    // nodes (DockablePanel::setClosedInternal())
    NodePtr node = effect ? effect->getNode() : NodePtr();
    if ( node && gui && knob->canAnimate() && knob->isAnimationEnabled() ) {
        NodeGuiPtr nodeGui = std::dynamic_pointer_cast<NodeGui>( node->getNodeGui() );
        if ( nodeGui && nodeGui->getSettingPanel() && !nodeGui->getSettingPanel()->isClosed() ) {
            if ( gui->getCurveEditor() ) {
                gui->getCurveEditor()->remakeNode(nodeGui);
            }
            gui->removeNodeGuiFromDopeSheetEditor(nodeGui);
            gui->addNodeGuiToDopeSheetEditor(nodeGui);
        }
    }
} // KnobGuiContainerHelper::deleteKnobGui

void
KnobGuiContainerHelper::refreshGuiForKnobsChanges(bool restorePageIndex)
{
    KnobPageGuiPtr curPage;

    if ( isPagingEnabled() ) {
        if (restorePageIndex) {
            curPage = getCurrentPage();
        }
    }

    // Delete all knobs gui
    {
        KnobsGuiMapping mapping = _imp->knobsMap;
        _imp->knobsMap.clear();
        _imp->knobsIndex.clear();
        for (KnobsGuiMapping::iterator it = mapping.begin(); it != mapping.end(); ++it) {
            assert(it->second);
            KnobIPtr knob = it->first.lock();
            if (knob) {
                knob->setKnobGuiPointer( KnobGuiPtr() );
            }
            it->second->removeGui();
            it->second.reset();
        }
    }

    // Now delete all pages
    for (PagesMap::iterator it = _imp->pages.begin(); it != _imp->pages.end(); ++it) {
        removePageFromContainer(it->second);
        it->second->tab->deleteLater();
        it->second->currentRow = 0;
    }
    _imp->pages.clear();

    //Clear undo/Redo stack so that KnobGui pointers are not lying around
    clearUndoRedoStack();

    recreateKnobsInternal(curPage, restorePageIndex);
    _imp->refreshPagesEnabledness();
}

void
KnobGuiContainerHelperPrivate::refreshPagesEnabledness()
{
    KnobPageGuiPtr curPage = _p->getCurrentPage();

    for (PagesMap::const_iterator it = pages.begin(); it != pages.end(); ++it) {
        KnobPagePtr page = it->second->pageKnob.lock();
        if (!page) {
            // pageKnob is a weak pointer: the page knob may be destroyed before its GUI
            continue;
        }
        if (it->second == curPage) {
            if ( !page->isEnabled(0) ) {
                page->setEnabled(0, true);
                page->evaluateValueChange(0, page->getCurrentTime(), ViewIdx(0), eValueChangedReasonUserEdited);
            }
        } else {
            if ( page->isEnabled(0) ) {
                page->setEnabled(0, false);
                page->evaluateValueChange(0, page->getCurrentTime(), ViewIdx(0), eValueChangedReasonUserEdited);
            }
        }
    }
}

void
KnobGuiContainerHelper::refreshPagesOrder(const KnobPageGuiPtr& curTabName,
                                          bool restorePageIndex)
{
    if ( !isPagingEnabled() ) {
        return;
    }
    std::list<KnobPageGuiPtr> orderedPages;
    const KnobsVec& knobs = getInternalKnobs();
    std::list<KnobPagePtr> internalPages;
    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        KnobPagePtr isPage = std::dynamic_pointer_cast<KnobPage>(*it);
        if (isPage) {
            internalPages.push_back(isPage);
        }
    }

    for (std::list<KnobPagePtr>::iterator it = internalPages.begin(); it != internalPages.end(); ++it) {
        PagesMap::const_iterator foundPage = _imp->pages.find(*it);
        if ( foundPage != _imp->pages.end() ) {
            // a page without params, or secret (kOfxParamPropSecret, Python's PageParam.setVisible(False)), has no tab
            if ( ( (*it)->getChildren().size() > 0 ) && !(*it)->getIsSecret() ) {
                foundPage->second->tab->show();
                orderedPages.push_back(foundPage->second);
            } else {
                foundPage->second->tab->hide();
            }
        }
    }

    setPagesOrder(orderedPages, curTabName, restorePageIndex);
}

void
KnobGuiContainerHelper::recreateKnobsInternal(const KnobPageGuiPtr& curPage,
                                              bool restorePageIndex)
{
    // Re-create knobs
    const KnobsVec& knobs = getInternalKnobs();

    initializeKnobVector(knobs);

    refreshPagesOrder(curPage, restorePageIndex);
    refreshCurrentPage();

    onKnobsRecreated();
}

void
KnobGuiContainerHelper::recreateUserKnobs(bool restorePageIndex)
{
    const KnobsVec& knobs = getInternalKnobs();
    std::list<KnobPage*> userPages;

    getUserPages(userPages);

    KnobPageGuiPtr curPage;
    if ( isPagingEnabled() ) {
        if (restorePageIndex) {
            curPage = getCurrentPage();
        }

        for (std::list<KnobPage*>::iterator it = userPages.begin(); it != userPages.end(); ++it) {
            deleteKnobGui( (*it)->shared_from_this() );
        }
    } else {
        for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
            deleteKnobGui(*it);
        }
    }
    recreateKnobsInternal(curPage, restorePageIndex);
}

void
KnobGuiContainerHelper::getUserPages(std::list<KnobPage*>& userPages) const
{
    return _imp->holder->getUserPages(userPages);
}


void
KnobGuiContainerHelper::setPageActiveIndex(const KnobPagePtr& page)
{
    PagesMap::const_iterator foundPage = _imp->pages.find(page);

    if ( foundPage == _imp->pages.end() ) {
        return;
    }
    _imp->refreshPagesEnabledness();

    onPageActivated(foundPage->second);
}


int
KnobGuiContainerHelper::getPagesCount() const
{
    return getPages().size();
}

const QUndoCommand*
KnobGuiContainerHelper::getLastUndoCommand() const
{
    return _imp->undoStack->command(_imp->undoStack->index() - 1);
}

namespace {
// the UndoCommandRunning_RAII objects that are active
int gUndoCommandsRunning = 0;
}

UndoCommandRunning_RAII::UndoCommandRunning_RAII(bool active)
    : _active(active)
{
    assert( QThread::currentThread() == qApp->thread() );
    if (_active) {
        ++gUndoCommandsRunning;
    }
}

UndoCommandRunning_RAII::~UndoCommandRunning_RAII()
{
    if (_active) {
        --gUndoCommandsRunning;
    }
}

bool
UndoCommandRunning_RAII::isRunning()
{
    return gUndoCommandsRunning > 0;
}

void
KnobGuiContainerHelper::pushUndoCommand(QUndoCommand* cmd)
{
    if ( !getGui() ) {
        delete cmd;

        return;
    }
    if ( UndoCommandRunning_RAII::isRunning() ) {
        // an edit made by the undo or the redo of a command: not a step of its own
        const std::unique_ptr<QUndoCommand> applied(cmd);
        applied->redo();

        return;
    }
    // An edit made during the first redo of an edit of a panel, of the Curve Editor, of the Dope Sheet or of the curve
    // view of a parametric parameter, e.g. a plug-in's answer to a preset pick or to a moved key in
    // kOfxActionInstanceChanged, is part of that step (EditorUndoStepCommand)
    EditorUndoStepCommand* step = EditorUndoStepCommand::getPushing( getGui() );
    if (step) {
        step->addEdit(cmd);

        return;
    }
    // An edit made while a node graph of this project pushes a step, e.g. a plug-in's answer to a new input in
    // kOfxActionInstanceChanged during the first redo of a connection, is part of that step (NodeGraph::UndoStep_RAII):
    // the step's undo undoes the connection, then the edit, and its redo redoes them in the reverse order
    NodeGraph* graph = NodeGraph::getGraphPushingUndoCommand();
    if ( graph && (graph->getGui() == getGui()) ) {
        graph->pushUndoCommand(cmd);

        return;
    }
    // with what its first redo makes the panels push (EditorUndoStepCommand), e.g. the plug-in's answer to the edit.
    // The undo group of a Python callback that it runs stays a step of the node graph, as App.undo() documents.
    EditorUndoStepCommand* const newStep = new EditorUndoStepCommand( cmd, getGui() );
    _imp->undoStack->setActive();
    _imp->cmdBeingPushed = newStep;
    _imp->clearedStackDuringPush = false;
    _imp->undoStack->push(newStep);
    // the undo group of a Python callback that the edit ran is a step of the node graph, whose push made its stack the
    // active one: Edit > Undo after the edit undoes the edit
    _imp->undoStack->setActive();

    //We may be in a situation where the command was not pushed because the stack was cleared
    if (!_imp->clearedStackDuringPush) {
        _imp->cmdBeingPushed = 0;
    }
    refreshUndoRedoButtonsEnabledNess( _imp->undoStack->canUndo(), _imp->undoStack->canRedo() );
}

QUndoStackPtr
KnobGuiContainerHelper::getUndoStack() const
{
    return _imp->undoStack;
}

void
KnobGuiContainerHelper::clearUndoRedoStack()
{
    if (_imp->undoStack) {
        _imp->undoStack->clear();
        _imp->clearedStackDuringPush = true;
        _imp->signals->s_deleteCurCmdLater();
        refreshUndoRedoButtonsEnabledNess( _imp->undoStack->canUndo(), _imp->undoStack->canRedo() );
    }
}

void
KnobGuiContainerSignalsHandler::onDeleteCurCmdLaterTriggered()
{
    _container->onDeleteCurCmdLater();
}

void
KnobGuiContainerSignalsHandler::onPageSecretnessChanged()
{
    KnobSignalSlotHandler* handler = qobject_cast<KnobSignalSlotHandler*>(sender());
    if (!handler) {
        return;
    }
    KnobPage* isPage = dynamic_cast<KnobPage*>(handler->getKnob().get());
    if (!isPage) {
        return;
    }
    const PagesMap& pages = _container->getPages();
    for (PagesMap::const_iterator it = pages.begin(); it!=pages.end(); ++it) {
        if (it->first.lock().get() == isPage) {
            if ( _container->isPagingEnabled() ) {
                // the tab widget shows the page as a tab: rebuild the tabs without the secret pages (the first tab
                // becomes the current one if the current page is now secret)
                _container->refreshPagesOrder(_container->getCurrentPage(), true);
            } else {
                it->second->tab->setVisible( !isPage->getIsSecret() );
            }
            break;
        }
    }
}

void
KnobGuiContainerHelper::onDeleteCurCmdLater()
{
    if (_imp->cmdBeingPushed) {
        _imp->undoStack->clear();
        _imp->cmdBeingPushed = 0;
    }
}

void
KnobGuiContainerSignalsHandler::onPageLabelChangedInternally()
{
    KnobSignalSlotHandler* handler = qobject_cast<KnobSignalSlotHandler*>( sender() );

    if (!handler) {
        return;
    }
    KnobIPtr knob = handler->getKnob();
    KnobPagePtr isPage = std::dynamic_pointer_cast<KnobPage>(knob);
    if (!isPage) {
        return;
    }
    const PagesMap& pages = _container->getPages();
    PagesMap::const_iterator found = pages.find(isPage);
    if ( found != pages.end() ) {
        _container->onPageLabelChanged(found->second);
    }
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_KnobGuiContainerHelper.cpp"
