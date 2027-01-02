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

#include <vector>

#include "PreferencesPanel.h"

#include <map>
#include <stdexcept>
#include <vector>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QtCore/QVariant>
#include <QVBoxLayout>

#include <QScreen>

#include <QApplication>
#include <QKeyEvent>
#include <QDesktopServices>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QStyledItemDelegate>
#include <QHeaderView>
#include <QPainter>
#include <QRegularExpression>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/KnobTypes.h"
#include "Global/QtCompat.h"
#include "Engine/GPURender.h"
#include "Engine/Node.h" // kGPUApiOrderKnobName
#include "Engine/Settings.h"
#include "Engine/Utils.h" // convertFromPlainText

#include "Gui/ActionShortcuts.h"
#include "Gui/GuiDefines.h"
#include "Gui/DockablePanel.h"
#include "Gui/Button.h"
#include "Gui/DialogButtonBox.h"
#include "Gui/Gui.h"
#include "Gui/LineEdit.h"
#include "Gui/Label.h"
#include "Gui/GPUApiOrderEdit.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/Splitter.h"
#include "Gui/TableModelView.h"

#define COL_PLUGIN_LABEL 0
#define COL_PLUGINID COL_PLUGIN_LABEL + 1
#define COL_VERSION COL_PLUGINID + 1
#define COL_ENABLED COL_VERSION + 1
#define COL_RS_ENABLED COL_ENABLED + 1
#define COL_MT_ENABLED COL_RS_ENABLED + 1
#define COL_GPU COL_MT_ENABLED + 1

Q_DECLARE_METATYPE(NATRON_NAMESPACE::Plugin*)

// The data of the plug-in rows of the Plug-ins page: the Plugin* of the row (column COL_PLUGIN_LABEL)
constexpr int kPluginRole = Qt::UserRole;

NATRON_NAMESPACE_ENTER

NATRON_NAMESPACE_ANONYMOUS_ENTER

// Whether a knob of the settings holds a preference that Discard restores: not a button (whose value is not a
// preference: setting it runs its action, e.g. Wipe Disk Cache), a page, a group or a separator
bool
holdsPreference(KnobI* knob)
{
    return !dynamic_cast<KnobButton*>(knob) && !dynamic_cast<KnobPage*>(knob) && !dynamic_cast<KnobGroup*>(knob) &&
           !dynamic_cast<KnobSeparator*>(knob);
}

// The values of the dimensions of a knob of the settings (string, choice option ID, int, double, bool), for Discard
std::vector<QVariant>
getKnobValues(KnobI* knob)
{
    std::vector<QVariant> values;
    if ( !holdsPreference(knob) ) {
        return values;
    }
    KnobStringBase* isString = dynamic_cast<KnobStringBase*>(knob);
    KnobChoice* isChoice = dynamic_cast<KnobChoice*>(knob);
    KnobIntBase* isInt = dynamic_cast<KnobIntBase*>(knob);
    KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>(knob);
    KnobBoolBase* isBool = dynamic_cast<KnobBoolBase*>(knob);

    for (int i = 0; i < knob->getDimension(); ++i) {
        if (isString) {
            values.push_back( QString::fromUtf8( isString->getValue(i).c_str() ) );
        } else if (isChoice) {
            // the option ID, as Settings::restoreKnobsFromSettings() restores it: if the options are filled again
            // (populateChoices()), the same index may name another option
            values.push_back( QString::fromUtf8( isChoice->getActiveEntry().id.c_str() ) );
        } else if (isInt) {
            values.push_back( isInt->getValue(i) );
        } else if (isDouble) {
            values.push_back( isDouble->getValue(i) );
        } else if (isBool) {
            values.push_back( isBool->getValue(i) );
        }
    }

    return values;
}

// Give a knob of the settings the values that getKnobValues() returned
void
setKnobValues(KnobI* knob,
              const std::vector<QVariant>& values)
{
    KnobStringBase* isString = dynamic_cast<KnobStringBase*>(knob);
    KnobChoice* isChoice = dynamic_cast<KnobChoice*>(knob);
    KnobIntBase* isInt = dynamic_cast<KnobIntBase*>(knob);
    KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>(knob);
    KnobBoolBase* isBool = dynamic_cast<KnobBoolBase*>(knob);

    for (int i = 0; i < (int)values.size(); ++i) {
        if (isString) {
            isString->setValue(values[i].toString().toStdString(), ViewSpec::all(), i);
        } else if (isChoice) {
            isChoice->setValueFromID(values[i].toString().toStdString(), i);
        } else if (isInt) {
            isInt->setValue(values[i].toInt(), ViewSpec::all(), i);
        } else if (isDouble) {
            isDouble->setValue(values[i].toDouble(), ViewSpec::all(), i);
        } else if (isBool) {
            isBool->setValue(values[i].toBool(), ViewSpec::all(), i);
        }
    }
}

struct PreferenceTab
{
    PreferenceTab()
        : treeItem(NULL)
        , tab(NULL)
        , page()
    {
    }

    QTreeWidgetItem* treeItem;
    QFrame* tab;
    KnobPageGuiWPtr page;
};

// The flags of a plug-in that the Plug-ins page edits
struct PluginFlags
{
    bool activated = false;
    bool renderScale = false;
    bool multiThreading = false;

    static PluginFlags read(const Plugin& plugin)
    {
        PluginFlags flags;

        flags.activated = plugin.isActivated();
        flags.renderScale = plugin.isRenderScaleEnabled();
        flags.multiThreading = plugin.isMultiThreadingEnabled();

        return flags;
    }

    void apply(Plugin* plugin) const
    {
        plugin->setActivated(activated);
        plugin->setRenderScaleEnabled(renderScale);
        plugin->setMultiThreadingEnabled(multiThreading);
    }
};

// The checkbox cells of the Plug-ins page are checkable items, not a widget each: with ~1400 plug-ins, the
// ~17,000 widgets took ~1.6 s and ~100 MB to create (#2966).

// A row of the Plug-ins page: a plug-in, with its checkbox cells, or a group (plugin is NULL, no checkboxes)
struct PluginTreeNode
{
    PluginTreeNode()
        : item(NULL)
        , plugin(NULL)
        , shownFlags()
    {
    }

    QTreeWidgetItem* item;
    Plugin* plugin;
    // The plug-in's flags when the panel was shown, restored by Cancel (#1538)
    PluginFlags shownFlags;
};

typedef std::list<PluginTreeNode> PluginTreeNodeList;


struct GuiBoundAction
{
    GuiBoundAction()
        : item(NULL)
        , action(NULL)
    {
    }

    QTreeWidgetItem* item;
    BoundAction* action;
};

struct GuiShortCutGroup
{
    GuiShortCutGroup()
        : actions()
        , item(NULL)
    {
    }

    std::list<GuiBoundAction> actions;
    QTreeWidgetItem* item;
};

NATRON_NAMESPACE_ANONYMOUS_EXIT

// The shortcut that KeybindRecorder shows as text. Qt doesn't parse the native text of a keypad key ("Num1" on macOS)
// back (#195): the keypad part is removed before parsing, then added as the modifier.
static QKeySequence
keySequenceFromNativeText(QString text)
{
    const QString keypad = QKeySequence(Qt::KeypadModifier).toString(QKeySequence::NativeText);

    if ( keypad.isEmpty() || !text.contains(keypad) ) {
        return QKeySequence(text, QKeySequence::NativeText);
    }
    text.remove(keypad);
    QKeySequence seq(text, QKeySequence::NativeText);
    if ( seq.isEmpty() ) {
        return seq;
    }

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return QKeySequence( QKeyCombination(seq[0].keyboardModifiers() | Qt::KeypadModifier, seq[0].key()) );
#else
    return QKeySequence( seq[0] | static_cast<int>(Qt::KeypadModifier) );
#endif
}

static QString
keybindToString(const Qt::KeyboardModifiers & modifiers,
                Qt::Key key)
{
    return makeKeySequence(modifiers, key).toString(QKeySequence::NativeText);
}

static QString
mouseShortcutToString(const Qt::KeyboardModifiers & modifiers,
                      Qt::MouseButton button)
{
    QString ret = makeKeySequence(modifiers, (Qt::Key)0).toString(QKeySequence::NativeText);

    switch (button) {
    case Qt::LeftButton:
        ret.append( QCoreApplication::translate("ShortCutEditor", "LeftButton") );
        break;
    case Qt::MiddleButton:
        ret.append( QCoreApplication::translate("ShortCutEditor", "MiddleButton") );
        break;
    case Qt::RightButton:
        ret.append( QCoreApplication::translate("ShortCutEditor", "RightButton") );
        break;
    default:
        break;
    }

    return ret;
}

typedef std::list<GuiShortCutGroup> GuiAppShorcuts;

///A small hack to the QTreeWidget class to make 2 functions public so we can use them in the ShortcutDelegate class
class HackedTreeWidget
    : public QTreeWidget
{
public:

    HackedTreeWidget(QWidget* parent)
        : QTreeWidget(parent)
    {
    }

    QModelIndex indexFromItem_natron(QTreeWidgetItem * item,
                                     int column = 0) const
    {
        return indexFromItem(item, column);
    }

    QTreeWidgetItem* itemFromIndex_natron(const QModelIndex & index) const
    {
        return itemFromIndex(index);
    }
};


static void
makeItemShortCutText(const BoundAction* action,
                     bool useDefault,
                     QString* shortcutStr,
                     QString* altShortcutStr)
{
    const KeyBoundAction* ka = dynamic_cast<const KeyBoundAction*>(action);
    const MouseAction* ma = dynamic_cast<const MouseAction*>(action);

    if (ka) {
        if (useDefault) {
            if ( !ka->defaultModifiers.empty() ) {
                assert( ka->defaultModifiers.size() == ka->defaultShortcut.size() );
                std::list<Qt::KeyboardModifiers>::const_iterator mit = ka->defaultModifiers.begin();
                std::list<Qt::Key>::const_iterator sit = ka->defaultShortcut.begin();
                *shortcutStr = keybindToString(*mit, *sit);
                if (ka->defaultShortcut.size() > 1) {
                    ++mit;
                    ++sit;
                    *altShortcutStr = keybindToString(*mit, *sit);
                }
            }
        } else {
            if ( !ka->modifiers.empty() ) {
                assert( ka->modifiers.size() == ka->currentShortcut.size() );
                std::list<Qt::KeyboardModifiers>::const_iterator mit = ka->modifiers.begin();
                std::list<Qt::Key>::const_iterator sit = ka->currentShortcut.begin();
                *shortcutStr = keybindToString(*mit, *sit);
                if (ka->currentShortcut.size() > 1) {
                    ++mit;
                    ++sit;
                    *altShortcutStr = keybindToString(*mit, *sit);
                }
            }
        }
    } else if (ma) {
        if (useDefault) {
            if ( !ma->defaultModifiers.empty() ) {
                std::list<Qt::KeyboardModifiers>::const_iterator mit = ma->defaultModifiers.begin();
                *shortcutStr = mouseShortcutToString(*mit, ma->button);
                if (ma->defaultModifiers.size() > 1) {
                    ++mit;
                    *altShortcutStr = mouseShortcutToString(*mit, ma->button);
                }
            }
        } else {
            if ( !ma->modifiers.empty() ) {
                std::list<Qt::KeyboardModifiers>::const_iterator mit = ma->modifiers.begin();
                *shortcutStr = mouseShortcutToString(*mit, ma->button);
                if (ma->modifiers.size() > 1) {
                    ++mit;
                    *altShortcutStr = mouseShortcutToString(*mit, ma->button);
                }
            }
        }
    } else {
        assert(false);
    }
} // makeItemShortCutText

static void
setItemShortCutText(QTreeWidgetItem* item,
                    const BoundAction* action,
                    bool useDefault)
{
    QString sc, altSc;

    makeItemShortCutText(action, useDefault, &sc, &altSc);
    item->setText( 1,  sc);
    item->setText( 2,  altSc);
}

class ShortcutDelegate
    : public QStyledItemDelegate
{
    HackedTreeWidget* tree;

public:

    ShortcutDelegate(HackedTreeWidget* parent)
        : QStyledItemDelegate(parent)
        , tree(parent)
    {
    }

private:

    virtual void paint(QPainter * painter, const QStyleOptionViewItem & option, const QModelIndex & index) const OVERRIDE FINAL;
};

struct PreferencesPanelPrivate
{
    Q_DECLARE_TR_FUNCTIONS(PreferencesPanel)

public:

    PreferencesPanel* _p;
    Gui* gui;
    QVBoxLayout* mainLayout;
    Splitter* splitter;
    QTreeWidget* tree;
    std::vector<PreferenceTab> tabs;
    int currentTabIndex;
    DialogButtonBox* buttonBox;
    Button* restoreDefaultsB;
    Button* prefsHelp;
    Button* cancelB;
    Button* okB;
    std::vector<KnobI*> changedKnobs;
    std::map<KnobI*, std::vector<QVariant> > shownValues; // the values when the window was shown, for Discard
    std::string shownMissingOcioConfig; // Settings::getMissingOcioConfig() when the window was shown, for Discard
    bool pluginSettingsChanged;
    bool defaultsRestored; // Restore defaults was clicked: Save removes the settings file first (#1808)
    bool closeIsOK;
    Label* pluginFilterLabel;
    LineEdit* pluginFilterEdit;
    QTreeWidget* pluginsView;
    Label* pluginGPULabel; // names the plug-in whose GPU API order pluginGPUEdit edits: that of the current row
    GPUApiOrderEdit* pluginGPUEdit;
    PluginTreeNodeList pluginsList;
    QFrame* shortcutsFrame;
    QVBoxLayout* shortcutsLayout;
    HackedTreeWidget* shortcutsTree;
    QWidget* shortcutGroup;
    QHBoxLayout* shortcutGroupLayout;
    Label* shortcutLabel;
    KeybindRecorder* shortcutEditor;
    QWidget* altShortcutGroup;
    QHBoxLayout* altShortcutGroupLayout;
    Label* altShortcutLabel;
    KeybindRecorder* altShortcutEditor;
    Button* validateShortcutButton;
    Button* clearShortcutButton;
    Button* resetShortcutButton;
    QWidget* shortcutButtonsContainer;
    QHBoxLayout* shortcutButtonsLayout;
    Button* restoreShortcutsDefaultsButton;
    GuiAppShorcuts appShortcuts;


    PreferencesPanelPrivate(PreferencesPanel* p,
                            Gui *parent)
        : _p(p)
        , gui(parent)
        , mainLayout(0)
        , splitter(0)
        , tree(0)
        , tabs()
        , currentTabIndex(-1)
        , buttonBox(0)
        , restoreDefaultsB(0)
        , prefsHelp(0)
        , cancelB(0)
        , okB(0)
        , changedKnobs(0)
        , shownValues()
        , shownMissingOcioConfig()
        , pluginSettingsChanged(false)
        , defaultsRestored(false)
        , closeIsOK(false)
        , pluginFilterLabel(0)
        , pluginFilterEdit(0)
        , pluginsView(0)
        , pluginGPULabel(0)
        , pluginGPUEdit(0)
        , pluginsList()
        , shortcutsFrame(0)
        , shortcutsLayout(0)
        , shortcutsTree(0)
        , shortcutGroup(0)
        , shortcutGroupLayout(0)
        , shortcutLabel(0)
        , shortcutEditor(0)
        , altShortcutGroup(0)
        , altShortcutGroupLayout(0)
        , altShortcutLabel(0)
        , altShortcutEditor(0)
        , validateShortcutButton(0)
        , clearShortcutButton(0)
        , resetShortcutButton(0)
        , shortcutButtonsContainer(0)
        , shortcutButtonsLayout(0)
        , restoreShortcutsDefaultsButton(0)
        , appShortcuts()
    {
    }

    void createPreferenceTab(const KnobPageGuiPtr& page, PreferenceTab* tab);

    void setVisiblePage(int index);

    PluginTreeNodeList::iterator buildPluginGroupHierarchy(const QStringList& grouping);

    void showPluginFlags(const PluginTreeNode& node) const;
    BoundAction* getActionForTreeItem(QTreeWidgetItem* item) const
    {
        for (GuiAppShorcuts::const_iterator it = appShortcuts.begin(); it != appShortcuts.end(); ++it) {
            if (it->item == item) {
                return NULL;
            }
            for (std::list<GuiBoundAction>::const_iterator it2 = it->actions.begin(); it2 != it->actions.end(); ++it2) {
                if (it2->item == item) {
                    return it2->action;
                }
            }
        }

        return (BoundAction*)NULL;
    }

    GuiAppShorcuts::iterator buildShortcutsGroupHierarchy(QString grouping);

    void makeGuiActionForShortcut(GuiAppShorcuts::iterator guiGroupIterator, BoundAction* action);
};

PreferencesPanel::PreferencesPanel(Gui *parent)
    : QWidget(parent)
    , KnobGuiContainerHelper( appPTR->getCurrentSettings().get(), QUndoStackPtr() )
    , _imp( new PreferencesPanelPrivate(this, parent) )
{
}

PreferencesPanel::~PreferencesPanel()
{
}

PluginTreeNodeList::iterator
PreferencesPanelPrivate::buildPluginGroupHierarchy(const QStringList& groupingSplit)
{
    if ( groupingSplit.isEmpty() ) {
        return pluginsList.end();
    }

    const QString & lastGroupName = groupingSplit.back();

    // Find out whether the deepest parent group of the action already exist
    PluginTreeNodeList::iterator foundGuiGroup = pluginsList.end();
    for (PluginTreeNodeList::iterator it2 = pluginsList.begin(); it2 != pluginsList.end(); ++it2) {
        if (it2->item->text(0) == lastGroupName) {
            foundGuiGroup = it2;
            break;
        }
    }

    QTreeWidgetItem* groupParent;
    if ( foundGuiGroup != pluginsList.end() ) {
        groupParent = foundGuiGroup->item;
    } else {
        groupParent = 0;
        for (int i = 0; i < groupingSplit.size(); ++i) {
            QTreeWidgetItem* groupingItem;
            bool existAlready = false;
            if (groupParent) {
                for (int j = 0; j < groupParent->childCount(); ++j) {
                    QTreeWidgetItem* child = groupParent->child(j);
                    if (child->text(0) == groupingSplit[i]) {
                        groupingItem = child;
                        existAlready = true;
                        break;
                    }
                }
                if (!existAlready) {
                    groupingItem = new QTreeWidgetItem(groupParent);
                    groupParent->addChild(groupingItem);
                }
            } else {
                for (int j = 0; j < pluginsView->topLevelItemCount(); ++j) {
                    QTreeWidgetItem* topLvlItem = pluginsView->topLevelItem(j);
                    if (topLvlItem->text(0) == groupingSplit[i]) {
                        groupingItem = topLvlItem;
                        existAlready = true;
                        break;
                    }
                }
                if (!existAlready) {
                    groupingItem = new QTreeWidgetItem(pluginsView);
                    pluginsView->addTopLevelItem(groupingItem);
                }
            }
            if (!existAlready) {
                groupingItem->setExpanded(false);
                groupingItem->setFlags(Qt::ItemIsEnabled);
                groupingItem->setText(COL_PLUGIN_LABEL, groupingSplit[i]);
            }
            groupParent = groupingItem;
        }
    }
    PluginTreeNode group;
    group.plugin = 0;
    group.item = groupParent;
    foundGuiGroup = pluginsList.insert(pluginsList.end(), group);

    return foundGuiGroup;
} // PreferencesPanelPrivate::buildPluginGroupHierarchy

void
PreferencesPanel::createPluginsView(QGridLayout* pluginsFrameLayout)
{
    _imp->pluginsView = new QTreeWidget(this);
    _imp->pluginsView->setObjectName( QString::fromUtf8("PreferencesPluginsView") );
    _imp->pluginsView->setAttribute(Qt::WA_MacShowFocusRect, 0);

    // Enabled builds the menus at launch; render scale is read when a node is created (EffectInstance); multi-threading
    // and the GPU API order are read at each render (Node::getCurrentRenderThreadSafety(), Node::getGPUApiOrder())
    Label* restartWarningLabel = new Label(tr("<i>Enabling or disabling a plug-in requires a restart of %1. Render scale "
                                              "support applies to the nodes created after the change, and the other "
                                              "settings apply from the next render.</i>").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ), this);
    restartWarningLabel->setWordWrap(true); // on one line, it makes the page wider than the window
    pluginsFrameLayout->addWidget(restartWarningLabel, pluginsFrameLayout->rowCount(), 0, 1, 2);

    _imp->pluginFilterLabel = new Label(tr("Plugin Filter"), this);

    QString filterTt = tr("Display only plug-ins labels containing the letters in the filter much like the Tab menu in the Node Graph");
    _imp->pluginFilterLabel->setToolTip(filterTt);

    _imp->pluginFilterEdit = new LineEdit(this);
    _imp->pluginFilterEdit->setToolTip(filterTt);
    int row = pluginsFrameLayout->rowCount();
    pluginsFrameLayout->addWidget(_imp->pluginFilterLabel, row, 0, 1, 1);
    pluginsFrameLayout->addWidget(_imp->pluginFilterEdit, row, 1, 1, 1);
    connect( _imp->pluginFilterEdit, SIGNAL(textChanged(QString)), this, SLOT(filterPlugins(QString)) );

    pluginsFrameLayout->addWidget(_imp->pluginsView, pluginsFrameLayout->rowCount(), 0, 1, 2);

    QTreeWidgetItem* treeHeader = new QTreeWidgetItem;
    treeHeader->setToolTip(COL_PLUGIN_LABEL, tr("The label of the plug-in"));
    treeHeader->setText( COL_PLUGIN_LABEL, tr("Label") );
    treeHeader->setToolTip(COL_PLUGINID, tr("The ID of the plug-in"));
    treeHeader->setText( COL_PLUGINID, tr("ID") );
    treeHeader->setToolTip(COL_VERSION, tr("The version of the plug-in"));
    treeHeader->setText( COL_VERSION, tr("Version") );
    treeHeader->setToolTip(COL_ENABLED, tr("If unchecked, the user will not be able to use a node with this plug-in"));
    treeHeader->setText( COL_ENABLED, tr("Enabled") );
    treeHeader->setToolTip(COL_RS_ENABLED, tr("If unchecked, renders will always be made at full image resolution for this plug-in"));
    treeHeader->setText( COL_RS_ENABLED, tr("R-S") );
    treeHeader->setToolTip(COL_MT_ENABLED, tr("If unchecked, there can only be a single render issued at a time for a node of this plug-in. This can alter performances a lot."));
    treeHeader->setText( COL_MT_ENABLED, tr("M-T") );
    treeHeader->setToolTip(COL_GPU, tr("The GPU APIs that the nodes with this plug-in may render with, in the order in which they are tried: edit it below the list. Empty if the plug-in supports no GPU API."));
    treeHeader->setText( COL_GPU, tr("GPU APIs") );
    _imp->pluginsView->setHeaderItem(treeHeader);
    // the arrow keys move between the cells, and Space toggles the checkbox of the current one. SingleSelection,
    // although no cell is selectable (their flags have no Qt::ItemIsSelectable, so none is drawn selected):
    // QAbstractItemView::keyPressEvent() moves the current cell only if selectionCommand() is not NoUpdate, which it
    // always is with NoSelection, or if the style's SH_ItemView_MovementWithoutUpdatingSelection is true, which the
    // macOS style's is not
    _imp->pluginsView->setSelectionMode(QAbstractItemView::SingleSelection);
    _imp->pluginsView->setSelectionBehavior(QAbstractItemView::SelectItems);
    _imp->pluginsView->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    _imp->pluginsView->setSortingEnabled(true);
    const PluginsMap& plugins = appPTR->getPluginsList();


    for (PluginsMap::const_iterator it = plugins.begin(); it != plugins.end(); ++it) {
        if ( it->first.empty() ) {
            continue;
        }
        assert(it->second.size() > 0);

        for (PluginVersionsOrdered::const_reverse_iterator itver = it->second.rbegin(); itver != it->second.rend(); ++itver) {
            Plugin* plugin  = *itver;
            assert(plugin);
            if ( plugin->getIsForInternalUseOnly() ) {
                continue;
            }


            PluginTreeNodeList::iterator foundParent = _imp->buildPluginGroupHierarchy( plugin->getGrouping() );
            PluginTreeNode node;
            node.plugin = plugin;
            if ( foundParent == _imp->pluginsList.end() ) {
                node.item = new QTreeWidgetItem(_imp->pluginsView);
            } else {
                node.item = new QTreeWidgetItem(foundParent->item);
            }
            node.item->setText( COL_PLUGIN_LABEL, plugin->getLabelWithoutSuffix() );
            node.item->setText( COL_PLUGINID, plugin->getPluginID() );
            QString versionString = QString::number( plugin->getMajorVersion() ) + QString::fromUtf8(".") + QString::number( plugin->getMinorVersion() );
            node.item->setText(COL_VERSION, versionString);

            node.item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
            node.item->setData( COL_PLUGIN_LABEL, kPluginRole, QVariant::fromValue(plugin) );
            _imp->showPluginFlags(node);

            _imp->pluginsList.push_back(node);
        }
    }
    // after the rows are made: their checkboxes, set above, are the plug-ins' flags
    QObject::connect( _imp->pluginsView, SIGNAL(itemChanged(QTreeWidgetItem*,int)), this, SLOT(onPluginItemChanged(QTreeWidgetItem*,int)) );

    row = pluginsFrameLayout->rowCount();
    _imp->pluginGPULabel = new Label(this);
    _imp->pluginGPULabel->setWordWrap(true);
    _imp->pluginGPUEdit = new GPUApiOrderEdit(tr("Same as the GPU Rendering page"), this);
    _imp->pluginGPUEdit->setObjectName( QString::fromUtf8("PreferencesPluginGPUApiOrder") );
    _imp->pluginGPUEdit->setToolTip( tr("The GPU APIs that the nodes with this plug-in may render with, in the order in which they are tried. "
                                        "Those below CPU are not used: to avoid a GPU API that has a problem with this plug-in, move it below CPU. "
                                        "A plug-in that can't render on the CPU also uses those below CPU, after the others.\n"
                                        "In grey: what the plug-in can't render with on this computer.") );
    pluginsFrameLayout->addWidget(_imp->pluginGPULabel, row, 0, 1, 1, Qt::AlignTop);
    pluginsFrameLayout->addWidget(_imp->pluginGPUEdit, row, 1, 1, 1, Qt::AlignLeft);
    QObject::connect( _imp->pluginsView, SIGNAL(currentItemChanged(QTreeWidgetItem*,QTreeWidgetItem*)), this, SLOT(refreshPluginGPUApiOrder()) );
    QObject::connect( _imp->pluginGPUEdit, SIGNAL(orderEdited()), this, SLOT(onPluginGPUApiOrderEdited()) );
    refreshPluginGPUApiOrder();
} // PreferencesPanel::createPluginsView

// Shows the GPU API order of the plug-in of the current row in the editor below the list
void
PreferencesPanel::refreshPluginGPUApiOrder()
{
    const QTreeWidgetItem* item = _imp->pluginsView->currentItem();
    const Plugin* plugin = item ? item->data(COL_PLUGIN_LABEL, kPluginRole).value<Plugin*>() : nullptr;
    const bool hasOrder = plugin && plugin->declaresAnyGPUApi();
    _imp->pluginGPUEdit->setEnabled(hasOrder);
    _imp->pluginGPUEdit->setPlugin( plugin, !plugin || plugin->canRenderOnCPU() );
    if (!hasOrder) {
        _imp->pluginGPULabel->setText( plugin ? tr("%1 supports no GPU API").arg( plugin->getLabelWithoutSuffix() ) :
                                       tr("Select a plug-in to edit its GPU API order") );
        _imp->pluginGPUEdit->setOrder( std::string(), std::string() );

        return;
    }
    const SettingsPtr settings = appPTR->getCurrentSettings();
    _imp->pluginGPULabel->setText( tr("GPU API order of %1").arg( plugin->getLabelWithoutSuffix() ) );
    _imp->pluginGPUEdit->setOrder( settings->getPluginGPUApiOrder( plugin->getPluginID().toStdString() ), settings->getGPUApiOrder() );
}

void
PreferencesPanel::onPluginGPUApiOrderEdited()
{
    const QTreeWidgetItem* item = _imp->pluginsView->currentItem();
    const Plugin* plugin = item ? item->data(COL_PLUGIN_LABEL, kPluginRole).value<Plugin*>() : nullptr;
    if (plugin) {
        // (onSettingChanged() shows it in the list)
        appPTR->getCurrentSettings()->setPluginGPUApiOrder( plugin->getPluginID().toStdString(), _imp->pluginGPUEdit->getOrder() );
    }
}

// Check the checkbox cells of a plug-in row as the plug-in's flags (onPluginItemChanged() then changes nothing)
void
PreferencesPanelPrivate::showPluginFlags(const PluginTreeNode& node) const
{
    const Plugin* plugin = node.plugin;
    QTreeWidgetItem* item = node.item;

    item->setCheckState(COL_ENABLED, plugin->isActivated() ? Qt::Checked : Qt::Unchecked);
    item->setCheckState(COL_RS_ENABLED, plugin->isRenderScaleEnabled() ? Qt::Checked : Qt::Unchecked);
    item->setCheckState(COL_MT_ENABLED, plugin->isMultiThreadingEnabled() ? Qt::Checked : Qt::Unchecked);
    if ( plugin->declaresAnyGPUApi() ) {
        const std::string order = appPTR->getCurrentSettings()->getPluginGPUApiOrder( plugin->getPluginID().toStdString() );
        item->setText( COL_GPU, order.empty() ? QCoreApplication::translate("PreferencesPanel", "Same as GPU Rendering") :
                       GPUApiOrderEdit::toText(order, plugin) );
    }
}

void
PreferencesPanel::createShortcutEditor(QTreeWidgetItem* uiPageTreeItem)
{
    _imp->shortcutsFrame = dynamic_cast<QFrame*>( createPageMainWidget(this) );
    _imp->shortcutsLayout = new QVBoxLayout(_imp->shortcutsFrame);
    _imp->shortcutsTree = new HackedTreeWidget(_imp->shortcutsFrame);
    _imp->shortcutsTree->setColumnCount(3);
    QStringList headers;
    headers << tr("Command") << tr("Shortcut") << tr("Alt. Shortcut");
    _imp->shortcutsTree->setHeaderLabels(headers);
    _imp->shortcutsTree->setSelectionMode(QAbstractItemView::SingleSelection);
    _imp->shortcutsTree->setAttribute(Qt::WA_MacShowFocusRect, 0);
    _imp->shortcutsTree->setSortingEnabled(false);
    _imp->shortcutsTree->setToolTip( NATRON_NAMESPACE::convertFromPlainText(
                                         tr("In this table is represented each action of the application that can have a possible keybind/mouse shortcut."
                                            " Note that this table also have some special assignments which also involve the mouse. "
                                            "You cannot assign a keybind to a shortcut involving the mouse and vice versa. "
                                            "Note that internally %1 does an emulation of a three-button mouse "
                                            "if your computer doesn't have one, that is: \n"
                                            "---> Middle mouse button is emulated by holding down Options (alt) coupled with a left click.\n "
                                            "---> Right mouse button is emulated by holding down Command (cmd) coupled with a left click.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ), NATRON_NAMESPACE::WhiteSpaceNormal) );
    _imp->shortcutsTree->setItemDelegate( new ShortcutDelegate(_imp->shortcutsTree) );

    const AppShortcuts & appShortcuts = appPTR->getAllShortcuts();

    for (AppShortcuts::const_iterator it = appShortcuts.begin(); it != appShortcuts.end(); ++it) {
        GuiAppShorcuts::iterator foundGuiGroup = _imp->buildShortcutsGroupHierarchy(it->first);
        assert( foundGuiGroup != _imp->appShortcuts.end() );

        for (GroupShortcuts::const_iterator it2 = it->second.begin(); it2 != it->second.end(); ++it2) {
            _imp->makeGuiActionForShortcut(foundGuiGroup, it2->second);
        }
    }

    _imp->shortcutsTree->resizeColumnToContents(0);
    QObject::connect( _imp->shortcutsTree, SIGNAL(itemSelectionChanged()), this, SLOT(onShortcutsSelectionChanged()) );

    _imp->shortcutsLayout->addWidget(_imp->shortcutsTree);

    _imp->shortcutGroup = new QWidget(_imp->shortcutsFrame);
    _imp->shortcutsLayout->addWidget(_imp->shortcutGroup);

    _imp->shortcutGroupLayout = new QHBoxLayout(_imp->shortcutGroup);
    _imp->shortcutGroupLayout->setContentsMargins(0, 0, 0, 0);

    _imp->shortcutLabel = new Label(_imp->shortcutGroup);
    _imp->shortcutLabel->setText( tr("Sequence:") );
    _imp->shortcutGroupLayout->addWidget(_imp->shortcutLabel);

    _imp->shortcutEditor = new KeybindRecorder(_imp->shortcutGroup);
    _imp->shortcutEditor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    _imp->shortcutEditor->setPlaceholderText( tr("Type to set shortcut") );
    _imp->shortcutGroupLayout->addWidget(_imp->shortcutEditor);

    _imp->altShortcutGroup = new QWidget(this);
    _imp->shortcutsLayout->addWidget(_imp->altShortcutGroup);

    _imp->altShortcutGroupLayout = new QHBoxLayout(_imp->altShortcutGroup);
    _imp->altShortcutGroupLayout->setContentsMargins(0, 0, 0, 0);

    _imp->altShortcutLabel = new Label(_imp->altShortcutGroup);
    _imp->altShortcutLabel->setText( tr("Alternative Sequence:") );
    _imp->altShortcutGroupLayout->addWidget(_imp->altShortcutLabel);

    _imp->altShortcutEditor = new KeybindRecorder(_imp->altShortcutGroup);
    _imp->altShortcutEditor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    _imp->altShortcutEditor->setPlaceholderText( tr("Type to set an alternative shortcut") );
    _imp->altShortcutGroupLayout->addWidget(_imp->altShortcutEditor);


    _imp->validateShortcutButton = new Button(tr("Validate"), _imp->shortcutGroup);
    _imp->validateShortcutButton->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Validates the shortcut on the field editor and set the selected shortcut."), NATRON_NAMESPACE::WhiteSpaceNormal) );
    _imp->shortcutGroupLayout->addWidget(_imp->validateShortcutButton);
    QObject::connect( _imp->validateShortcutButton, SIGNAL(clicked(bool)), this, SLOT(onValidateShortcutButtonClicked()) );

    _imp->clearShortcutButton = new Button(tr("Clear"), _imp->shortcutGroup);
    QObject::connect( _imp->clearShortcutButton, SIGNAL(clicked(bool)), this, SLOT(onClearShortcutButtonClicked()) );
    _imp->shortcutGroupLayout->addWidget(_imp->clearShortcutButton);

    _imp->resetShortcutButton = new Button(tr("Reset"), _imp->shortcutGroup);
    QObject::connect( _imp->resetShortcutButton, SIGNAL(clicked(bool)), this, SLOT(onResetShortcutButtonClicked()) );
    _imp->shortcutGroupLayout->addWidget(_imp->resetShortcutButton);

    _imp->shortcutButtonsContainer = new QWidget(this);
    _imp->shortcutButtonsLayout = new QHBoxLayout(_imp->shortcutButtonsContainer);

    _imp->shortcutsLayout->addWidget(_imp->shortcutButtonsContainer);

    _imp->restoreShortcutsDefaultsButton = new Button(tr("Restore Default Shortcuts"), _imp->restoreShortcutsDefaultsButton);
    QObject::connect( _imp->restoreShortcutsDefaultsButton, SIGNAL(clicked(bool)), this, SLOT(onRestoreDefaultShortcutsButtonClicked()) );
    _imp->shortcutButtonsLayout->addWidget(_imp->restoreShortcutsDefaultsButton);
    _imp->shortcutButtonsLayout->addStretch();

    KnobPageGuiPtr page = std::make_shared<KnobPageGui>();
    page->gridLayout = 0;
    page->tab = _imp->shortcutsFrame;
    PreferenceTab tab;
    tab.tab = _imp->shortcutsFrame;
    tab.tab->hide();
    tab.treeItem = new QTreeWidgetItem(uiPageTreeItem);
    tab.treeItem->setText( 0, tr("Shortcut Editor") );
    tab.page = page;
    _imp->tabs.push_back(tab);
} // PreferencesPanel::createShortcutEditor

Gui*
PreferencesPanel::getGui() const
{
    return _imp->gui;
}

void
PreferencesPanel::createGui()
{
    //setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    setWindowFlags(Qt::Window);
    setWindowTitle( tr("Preferences") );
    _imp->mainLayout = new QVBoxLayout(this);

    _imp->splitter = new Splitter(Qt::Horizontal, this);

    _imp->tree = new QTreeWidget(_imp->splitter);
    _imp->tree->setSelectionMode(QAbstractItemView::SingleSelection);
    _imp->tree->setColumnCount(1);
    _imp->tree->setAttribute(Qt::WA_MacShowFocusRect, 0);
    _imp->tree->header()->close();
    QObject::connect( _imp->tree, SIGNAL(itemSelectionChanged()), this, SLOT(onItemSelectionChanged()) );

    initializeKnobs();

    _imp->splitter->addWidget(_imp->tree);


    int maxLength = 0;
    QFontMetrics fm = fontMetrics();
    QGridLayout* pluginsFrameLayout = 0;
    QTreeWidgetItem* uiTabTreeItem = 0;
    for (std::size_t i = 0; i < _imp->tabs.size(); ++i) {
        KnobPagePtr pageKnob = _imp->tabs[i].page.lock()->pageKnob.lock();
        if (pageKnob->getName() == "plugins") {
            pluginsFrameLayout = _imp->tabs[i].page.lock()->gridLayout;
        } else if (pageKnob->getName() == "userInterfacePage") {
            uiTabTreeItem = _imp->tabs[i].treeItem;
        }
        QString label = QString::fromUtf8( pageKnob->getLabel().c_str() );
        int w = fm.horizontalAdvance(label);
        maxLength = std::max(w, maxLength);
    }
    assert(pluginsFrameLayout);
    assert(uiTabTreeItem);
    _imp->tree->setFixedWidth(maxLength + 100);

    _imp->buttonBox = new DialogButtonBox(Qt::Horizontal);
    _imp->restoreDefaultsB = new Button( tr("Restore Defaults") );
    _imp->restoreDefaultsB->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Restore default values for all preferences."), NATRON_NAMESPACE::WhiteSpaceNormal) );

    _imp->prefsHelp = new Button( tr("Help") );
    _imp->prefsHelp->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Display help for preferences in an external browser."), NATRON_NAMESPACE::WhiteSpaceNormal) );

    _imp->cancelB = new Button( tr("Discard") );
    _imp->cancelB->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Cancel changes that were not saved and close the window."), NATRON_NAMESPACE::WhiteSpaceNormal) );
    _imp->okB = new Button( tr("Save") );
    _imp->okB->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Save changes on disk and close the window."), NATRON_NAMESPACE::WhiteSpaceNormal) );
    _imp->buttonBox->addButton(_imp->restoreDefaultsB, QDialogButtonBox::ResetRole);
    _imp->buttonBox->addButton(_imp->prefsHelp, QDialogButtonBox::HelpRole);
    _imp->buttonBox->addButton(_imp->cancelB, QDialogButtonBox::RejectRole);
    _imp->buttonBox->addButton(_imp->okB, QDialogButtonBox::AcceptRole);

    _imp->mainLayout->addWidget(_imp->splitter);
    _imp->mainLayout->addWidget(_imp->buttonBox);

    QObject::connect( _imp->restoreDefaultsB, SIGNAL(clicked()), this, SLOT(restoreDefaults()) );
    QObject::connect( _imp->prefsHelp, SIGNAL(clicked()), this, SLOT(openHelp()) );
    QObject::connect( _imp->buttonBox, SIGNAL(rejected()), this, SLOT(cancelChanges()) );
    QObject::connect( _imp->buttonBox, SIGNAL(accepted()), this, SLOT(saveChangesAndClose()) );
    QObject::connect( appPTR->getCurrentSettings().get(), SIGNAL(settingChanged(KnobI*)), this, SLOT(onSettingChanged(KnobI*)) );


    // Create plug-ins view
    createPluginsView(pluginsFrameLayout);


    // Create the shortcut Editor
    createShortcutEditor(uiTabTreeItem);


    _imp->tabs[0].treeItem->setSelected(true);
    onItemSelectionChanged();

    resize( TO_DPIX(900), TO_DPIY(600) );
} // PreferencesPanel::createGui

void
PreferencesPanel::filterPlugins(const QString & txt)
{
    if ( txt.isEmpty() ) {
        for (PluginTreeNodeList::iterator it = _imp->pluginsList.begin(); it != _imp->pluginsList.end(); ++it) {
            it->item->setHidden(false);
            it->item->setExpanded(false);
        }
    } else {
        // Match the typed characters in order, with anything in between, as the
        // QRegExp::WildcardUnix pattern "*g*r*d*" did: the typed characters are
        // themselves wildcards ('*', '?', "[...]").
        QString wildcard;
        for (int i = 0; i < txt.size(); ++i) {
            if ( !txt[i].isLowSurrogate() ) { // keep surrogate pairs (e.g. emoji) together
                wildcard.push_back( QLatin1Char('*') );
            }
            wildcard.push_back(txt[i]);
        }
        wildcard.push_back( QLatin1Char('*') );
        // anchored: matching the whole label is the same as the old contains()
        const QString pattern = QtCompat::wildcardToRegularExpression(wildcard);
        QRegularExpression expr(pattern, QRegularExpression::CaseInsensitiveOption);
        std::list<QTreeWidgetItem*> itemsToDisplay;
        for (PluginTreeNodeList::iterator it = _imp->pluginsList.begin(); it != _imp->pluginsList.end(); ++it) {
            if ( it->plugin && it->plugin->getLabelWithoutSuffix().contains(expr) ) {
                itemsToDisplay.push_back(it->item);
            } else {
                it->item->setExpanded(false);
                it->item->setHidden(true);
            }
        }
        // Expand recursively
        for (std::list<QTreeWidgetItem*>::iterator it = itemsToDisplay.begin(); it != itemsToDisplay.end(); ++it) {
            (*it)->setHidden(false);
            QTreeWidgetItem* parent = (*it)->parent();
            while (parent) {
                parent->setExpanded(true);
                parent->setHidden(false);
                parent = parent->parent();
            }
        }
    }
}

// A checkbox cell of the Plug-ins page was toggled (with the mouse, Space, or showPluginFlags()): set the
// plug-in's flag, if it differs
void
PreferencesPanel::onPluginItemChanged(QTreeWidgetItem* item,
                                      int column)
{
    Plugin* plugin = item->data(COL_PLUGIN_LABEL, kPluginRole).value<Plugin*>();
    const QVariant state = item->data(column, Qt::CheckStateRole);

    if ( !plugin || !state.isValid() ) {
        return; // a group row, or a text cell
    }
    const bool checked = (state.toInt() == Qt::Checked);
    if (column == COL_ENABLED) {
        if (plugin->isActivated() == checked) {
            return;
        }
        plugin->setActivated(checked);
    } else if (column == COL_RS_ENABLED) {
        if (plugin->isRenderScaleEnabled() == checked) {
            return;
        }
        plugin->setRenderScaleEnabled(checked);
    } else if (column == COL_MT_ENABLED) {
        if (plugin->isMultiThreadingEnabled() == checked) {
            return;
        }
        plugin->setMultiThreadingEnabled(checked);
    } else {
        return;
    }
    _imp->pluginSettingsChanged = true;
}

void
PreferencesPanelPrivate::setVisiblePage(int index)
{
    if (currentTabIndex != -1) {
        QFrame* frame = tabs[currentTabIndex].tab;
        //frame->setParent(0);
        //splitter->removeWidget(frame);
        frame->hide();
    }
    if (index  != -1) {
        tabs[index].tab->show();
        splitter->addWidget(tabs[index].tab);
        currentTabIndex = index;
    }
    tree->resizeColumnToContents(0);
}

void
PreferencesPanel::onPageActivated(const KnobPageGuiPtr& page)
{
    if (!page) {
        return;
    }
    for (std::size_t i = 0; i < _imp->tabs.size(); ++i) {
        if (_imp->tabs[i].page.lock() == page) {
            _imp->setVisiblePage(i);
        }
    }
}

void
PreferencesPanel::onItemSelectionChanged()
{
    QList<QTreeWidgetItem*> selection = _imp->tree->selectedItems();
    assert(selection.size() <= 1);
    if ( selection.empty() ) {
        setCurrentPage( KnobPageGuiPtr() );
        _imp->setVisiblePage(-1);

        return;
    }

    QTreeWidgetItem* selectedItem = selection.front();

    for (std::size_t i = 0; i < _imp->tabs.size(); ++i) {
        if (_imp->tabs[i].treeItem == selectedItem) {
            setCurrentPage( _imp->tabs[i].page.lock() );
            _imp->setVisiblePage(i);

            return;
        }
    }
}

void
PreferencesPanel::refreshCurrentPage()
{
    QList<QTreeWidgetItem*> selection = _imp->tree->selectedItems();
    assert(selection.size() <= 1);
    if ( selection.empty() ) {
        setCurrentPage( KnobPageGuiPtr() );

        return;
    }

    QTreeWidgetItem* selectedItem = selection.front();

    for (std::size_t i = 0; i < _imp->tabs.size(); ++i) {
        if (_imp->tabs[i].treeItem == selectedItem) {
            setCurrentPage( _imp->tabs[i].page.lock() );
            _imp->setVisiblePage(i);

            return;
        }
    }
}

QWidget*
PreferencesPanel::getPagesContainer() const
{
    return const_cast<PreferencesPanel*>(this);
}

QWidget*
PreferencesPanel::createPageMainWidget(QWidget* parent) const
{
    QFrame* ret = new QFrame(parent);

    ret->setFrameShadow(QFrame::Sunken);
    ret->setFrameShape(QFrame::Box);

    return ret;
}

void
PreferencesPanel::addPageToPagesContainer(const KnobPageGuiPtr& page)
{
    PreferenceTab tab;

    _imp->createPreferenceTab(page, &tab);
    _imp->tabs.push_back(tab);
}

void
PreferencesPanel::removePageFromContainer(const KnobPageGuiPtr& page)
{
    for (std::size_t i = 0; i < _imp->tabs.size(); ++i) {
        if (_imp->tabs[i].tab == page->tab) {
            _imp->tabs.erase(_imp->tabs.begin() + i);

            return;
        }
    }
}

void
PreferencesPanel::refreshUndoRedoButtonsEnabledNess(bool /*canUndo*/,
                                                    bool /*canRedo*/)
{
}

void
PreferencesPanelPrivate::createPreferenceTab(const KnobPageGuiPtr& page,
                                             PreferenceTab* tab)
{
    tab->tab = dynamic_cast<QFrame*>(page->tab);
    assert(tab->tab);
    if (tab->tab) {
        tab->tab->hide();
    }

    QTreeWidgetItem* parentItem = 0;
    KnobPagePtr pageKnob = page->pageKnob.lock();
    if (pageKnob) {
        // In the preferences, there may be sub-pages
        KnobIPtr hasParent = pageKnob->getParentKnob();
        KnobPagePtr parentPage;
        if (hasParent) {
            parentPage = std::dynamic_pointer_cast<KnobPage>(hasParent);
            if (parentPage) {
                // look in the tabs if it is created
                for (std::size_t i = 0; i < tabs.size(); ++i) {
                    if (tabs[i].page.lock()->pageKnob.lock() == parentPage) {
                        parentItem = tabs[i].treeItem;
                        break;
                    }
                }
            }
        }
    }
    if (parentItem) {
        tab->treeItem = new QTreeWidgetItem(parentItem);
    } else {
        tab->treeItem = new QTreeWidgetItem(tree);
    }

    tab->treeItem->setExpanded(true);

    if (pageKnob) {
        QString label = QString::fromUtf8( pageKnob->getLabel().c_str() );
        tab->treeItem->setText(0, label);
    }
    tab->page = page;
}

void
PreferencesPanel::setPagesOrder(const std::list<KnobPageGuiPtr>& order,
                                const KnobPageGuiPtr& curPage,
                                bool restorePageIndex)
{
    for (std::size_t i = 0; i < _imp->tabs.size(); ++i) {
        delete _imp->tabs[i].treeItem;
    }
    _imp->tabs.clear();

    int i = 0;
    for (std::list<KnobPageGuiPtr>::const_iterator it = order.begin(); it != order.end(); ++it, ++i) {
        PreferenceTab tab;
        _imp->createPreferenceTab(*it, &tab);
        _imp->tabs.push_back(tab);

        if ( (*it != curPage) || !restorePageIndex ) {
            tab.treeItem->setSelected(false);
        } else {
            tab.treeItem->setSelected(true);
            setCurrentPage( _imp->tabs[i].page.lock() );
            _imp->setVisiblePage(i);
        }
    }
}

void
PreferencesPanel::onPageLabelChanged(const KnobPageGuiPtr& page)
{
    for (std::size_t i = 0; i < _imp->tabs.size(); ++i) {
        if (_imp->tabs[i].tab == page->tab) {
            QString label = QString::fromUtf8( page->pageKnob.lock()->getLabel().c_str() );
            _imp->tabs[i].treeItem->setText(0, label);

            return;
        }
    }
}

void
PreferencesPanel::onSettingChanged(KnobI* knob)
{
    const std::string& name = knob->getName();
    if ( (name == kGPUApiOrderKnobName) || (name == kPluginGPUApiOrderKnobName) ) {
        for (const PluginTreeNode& node : _imp->pluginsList) {
            if (node.plugin) {
                _imp->showPluginFlags(node);
            }
        }
        refreshPluginGPUApiOrder();
    }
    for (U32 i = 0; i < _imp->changedKnobs.size(); ++i) {
        if (_imp->changedKnobs[i] == knob) {
            return;
        }
    }
    _imp->changedKnobs.push_back(knob);
}

void
PreferencesPanel::openHelp()
{
    int serverPort = appPTR->getDocumentationServerPort();
    QString localUrl = QString::fromUtf8("http://127.0.0.1:") + QString::number(serverPort) + QString::fromUtf8("/_prefs.html");
#ifdef NATRON_DOCUMENTATION_ONLINE
    int docSource = appPTR->getCurrentSettings()->getDocumentationSource();
    QString remoteUrl = QString::fromUtf8(NATRON_DOCUMENTATION_ONLINE);
    if ( (serverPort == 0) && (docSource == 0) ) {
        docSource = 1;
    }

    switch (docSource) {
    case 0:
        QDesktopServices::openUrl( QUrl(localUrl) );
        break;
    case 1:
        QDesktopServices::openUrl( QUrl(remoteUrl) );
        break;
    case 2:
        Dialogs::informationDialog(tr("Missing documentation").toStdString(), tr("Missing documentation, please go to settings and select local or online documentation source.").toStdString(), true);
        break;
    }
#else
    QDesktopServices::openUrl( QUrl(localUrl) );
#endif
}

void
PreferencesPanel::restoreDefaults()
{
    StandardButtonEnum reply = Dialogs::questionDialog( tr("Preferences").toStdString(),
                                                        tr("Restoring the settings will delete any custom configuration, are you sure you want to do this?").toStdString(), false );

    if (reply == eStandardButtonYes) {
        // in memory only: Discard can still restore the saved settings (#1808)
        appPTR->getCurrentSettings()->restoreDefault();
        _imp->defaultsRestored = true;

        // The plug-in settings are not knobs: reset the plug-ins themselves, as clicking each checkbox
        // would, and show their new state (#1744)
        for (PluginTreeNodeList::const_iterator it = _imp->pluginsList.begin(); it != _imp->pluginsList.end(); ++it) {
            Plugin* plugin = it->plugin;
            if (!plugin) {
                continue; // a group row (see buildPluginGroupHierarchy())
            }
            plugin->restoreDefaultFlags();
            _imp->showPluginFlags(*it);
        }
        _imp->pluginSettingsChanged = true;
    }
}

void
PreferencesPanel::cancelChanges()
{
    _imp->closeIsOK = false;
    close();
}

void
PreferencesPanel::saveChangesAndClose()
{
    ///Steal focus from other widgets so that we are sure all LineEdits and Spinboxes get the focusOut event and their editingFinished
    ///signal is emitted.
    _imp->okB->setFocus();
    SettingsPtr settings = appPTR->getCurrentSettings();
    if (settings) {
        if (_imp->defaultsRestored) {
            settings->removeSettingsFile(); // what Restore defaults did before #1808
        }
        settings->saveSettings(_imp->changedKnobs, true, _imp->pluginSettingsChanged);
    }
    appPTR->saveShortcuts();
    _imp->closeIsOK = true;
    close();
}

void
PreferencesPanel::showEvent(QShowEvent* e)
{
    QScreen* desktop = QGuiApplication::primaryScreen();
    const QRect rect = desktop->availableGeometry();

    move( QPoint(rect.width() / 2 - width() / 2, rect.height() / 2 - height() / 2) );

    if ( e->spontaneous() ) {
        return; // e.g. restored after being minimized: the changes made so far can still be cancelled
    }
    for (PluginTreeNodeList::iterator it = _imp->pluginsList.begin(); it != _imp->pluginsList.end(); ++it) {
        if (it->plugin) {
            it->shownFlags = PluginFlags::read(*it->plugin);
        }
    }

    _imp->changedKnobs.clear();
    _imp->shownValues.clear();
    SettingsPtr settings = appPTR->getCurrentSettings();
    if (settings) {
        const KnobsVec& knobs = settings->getKnobs();
        for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
            _imp->shownValues[it->get()] = getKnobValues( it->get() );
        }
        _imp->shownMissingOcioConfig = settings->getMissingOcioConfig();
    }
    _imp->pluginSettingsChanged = false;
    _imp->defaultsRestored = false;
    // set again by Save: closing the window otherwise discards the changes, also after an earlier Save (#841)
    _imp->closeIsOK = false;
}

void
PreferencesPanel::closeEvent(QCloseEvent*)
{
    if ( !_imp->closeIsOK && (!_imp->changedKnobs.empty() || _imp->pluginSettingsChanged) ) {
        SettingsPtr settings = appPTR->getCurrentSettings();
        if ( !_imp->changedKnobs.empty() ) {
            // the values when the window was shown, not those of the settings file: with --no-settings, there
            // is none, and the saved settings may differ from the session's ("Save settings" unchecked)
            KnobChanges_RAII changes( settings.get() );
            // by index: setting a value back can change another setting, which joins the list and is set back too.
            // The Theme last: a colour set back while the theme is not Custom selects Custom
            KnobI* theme = settings->getKnobByName("appearanceTheme").get();
            for (std::size_t i = 0; i < _imp->changedKnobs.size(); ++i) {
                KnobI* knob = _imp->changedKnobs[i];
                std::map<KnobI*, std::vector<QVariant> >::const_iterator found = _imp->shownValues.find(knob);
                if ( (knob != theme) && ( found != _imp->shownValues.end() ) ) {
                    setKnobValues(knob, found->second);
                }
            }
            std::map<KnobI*, std::vector<QVariant> >::const_iterator shownTheme = _imp->shownValues.find(theme);
            if ( theme && ( shownTheme != _imp->shownValues.end() ) ) {
                setKnobValues(theme, shownTheme->second);
            }
            changes.end();
            // selecting another OpenColorIO configuration replaced the missing one: Discard keeps it in the preferences
            settings->restoreMissingOcioConfig(_imp->shownMissingOcioConfig);
        }
        if (_imp->pluginSettingsChanged) {
            // Restore the flags the plug-ins had when the panel was shown, and their checkboxes. Not
            // Settings::restorePluginSettings(): with --no-settings it reads nothing (#1538), and the
            // saved settings may differ from the session's state (e.g. "Save settings" unchecked)
            for (PluginTreeNodeList::iterator it = _imp->pluginsList.begin(); it != _imp->pluginsList.end(); ++it) {
                if (!it->plugin) {
                    continue;
                }
                it->shownFlags.apply(it->plugin);
                _imp->showPluginFlags(*it);
            }
        }
    }
}

void
PreferencesPanel::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Escape) {
        _imp->closeIsOK = false;
        close();
    } else {
        QWidget::keyPressEvent(e);
    }
}

GuiAppShorcuts::iterator
PreferencesPanelPrivate::buildShortcutsGroupHierarchy(QString grouping)
{
    ///Do not allow empty grouping, make them under the Global shortcut
    if ( grouping.isEmpty() ) {
        grouping = QString::fromUtf8(kShortcutGroupGlobal);
    }

    ///Groups are separated by a '/'
    QStringList groupingSplit = grouping.split( QLatin1Char('/') );
    assert(groupingSplit.size() > 0);
    const QString & lastGroupName = groupingSplit.back();

    ///Find out whether the deepest parent group of the action already exist
    GuiAppShorcuts::iterator foundGuiGroup = appShortcuts.end();
    for (GuiAppShorcuts::iterator it2 = appShortcuts.begin(); it2 != appShortcuts.end(); ++it2) {
        if (it2->item->text(0) == lastGroupName) {
            foundGuiGroup = it2;
            break;
        }
    }

    QTreeWidgetItem* groupParent;
    if ( foundGuiGroup != appShortcuts.end() ) {
        groupParent = foundGuiGroup->item;
    } else {
        groupParent = 0;
        for (int i = 0; i < groupingSplit.size(); ++i) {
            QTreeWidgetItem* groupingItem;
            bool existAlready = false;
            if (groupParent) {
                for (int j = 0; j < groupParent->childCount(); ++j) {
                    QTreeWidgetItem* child = groupParent->child(j);
                    if (child->text(0) == groupingSplit[i]) {
                        groupingItem = child;
                        existAlready = true;
                        break;
                    }
                }
                if (!existAlready) {
                    groupingItem = new QTreeWidgetItem(groupParent);
                    groupParent->addChild(groupingItem);
                }
            } else {
                for (int j = 0; j < shortcutsTree->topLevelItemCount(); ++j) {
                    QTreeWidgetItem* topLvlItem = shortcutsTree->topLevelItem(j);
                    if (topLvlItem->text(0) == groupingSplit[i]) {
                        groupingItem = topLvlItem;
                        existAlready = true;
                        break;
                    }
                }
                if (!existAlready) {
                    groupingItem = new QTreeWidgetItem(shortcutsTree);
                    shortcutsTree->addTopLevelItem(groupingItem);
                }
            }
            if (!existAlready) {
                /* expand only top-level groups */
                groupingItem->setExpanded(i == 0);
                groupingItem->setFlags(Qt::ItemIsEnabled);
                groupingItem->setText(0, groupingSplit[i]);
            }
            groupParent = groupingItem;
        }
    }
    GuiShortCutGroup group;
    group.item = groupParent;
    foundGuiGroup = appShortcuts.insert(appShortcuts.end(), group);

    return foundGuiGroup;
} // PreferencesPanel::buildShortcutGroupHierarchy

void
PreferencesPanelPrivate::makeGuiActionForShortcut(GuiAppShorcuts::iterator guiGroupIterator,
                                                  BoundAction* action)
{
    GuiBoundAction guiAction;

    guiAction.action = action;
    guiAction.item = new QTreeWidgetItem(guiGroupIterator->item);
    guiAction.item->setText(0, guiAction.action->description);
    const KeyBoundAction* ka = dynamic_cast<const KeyBoundAction*>(action);
    const MouseAction* ma = dynamic_cast<const MouseAction*>(action);
    QString shortcutStr, altShortcutStr;
    if (ka) {
        if ( !ka->modifiers.empty() ) {
            std::list<Qt::KeyboardModifiers>::const_iterator mit = ka->modifiers.begin();
            std::list<Qt::Key>::const_iterator sit = ka->currentShortcut.begin();
            shortcutStr = keybindToString(*mit, *sit);
            if (ka->modifiers.size() > 1) {
                ++mit;
                ++sit;
                altShortcutStr = keybindToString(*mit, *sit);
            }
        }
    } else if (ma) {
        if ( !ma->modifiers.empty() ) {
            std::list<Qt::KeyboardModifiers>::const_iterator mit = ma->modifiers.begin();
            shortcutStr = mouseShortcutToString(*mit, ma->button);
            if (ma->modifiers.size() > 1) {
                ++mit;
                altShortcutStr = mouseShortcutToString(*mit, ma->button);
            }
        }
    } else {
        assert(false);
    }
    if (!action->editable) {
        guiAction.item->setToolTip( 0, tr("This action is standard and its shortcut cannot be edited.") );
        guiAction.item->setToolTip( 1, tr("This action is standard and its shortcut cannot be edited.") );
        guiAction.item->setDisabled(true);
    }
    guiAction.item->setExpanded(true);
    guiAction.item->setText(1, shortcutStr);
    guiAction.item->setText(2, altShortcutStr);
    guiGroupIterator->actions.push_back(guiAction);
    guiGroupIterator->item->addChild(guiAction.item);
}

void
ShortcutDelegate::paint(QPainter * painter,
                        const QStyleOptionViewItem & option,
                        const QModelIndex & index) const
{
    QTreeWidgetItem* item = tree->itemFromIndex_natron(index);

    if (!item) {
        QStyledItemDelegate::paint(painter, option, index);

        return;
    }

    ///Determine whether the item is top level or not
    bool isTopLevel = false;
    int topLvlCount = tree->topLevelItemCount();
    for (int i = 0; i < topLvlCount; ++i) {
        if (tree->topLevelItem(i) == item) {
            isTopLevel = true;
            break;
        }
    }

    QFont font = painter->font();
    QPen pen;

    // the colours of the theme: the text colour, the disabled text of the application palette for an action
    // that can't be edited, the text of a selection on the selection (fixed greys were unreadable on the light
    // background of the Light theme)
    if (isTopLevel) {
        font.setBold(true);
        font.setPointSize(13);
    } else {
        font.setBold(false);
        font.setPointSize(11);
    }
    if (option.state & QStyle::State_Selected) {
        pen.setColor( option.palette.color(QPalette::HighlightedText) );
    } else if ( !isTopLevel && item->isDisabled() ) {
        pen.setColor( QApplication::palette().color(QPalette::Disabled, QPalette::Text) );
    } else {
        pen.setColor( option.palette.color(QPalette::Text) );
    }
    painter->setFont(font);
    painter->setPen(pen);

    // get the proper subrect from the style
    QStyle *style = QApplication::style();
    QRect geom = style->subElementRect(QStyle::SE_ItemViewItemText, &option);

    ///Draw the item name column
    if (option.state & QStyle::State_Selected) {
        painter->fillRect( geom, option.palette.highlight() );
    }
    QRect r;
    painter->drawText(geom, Qt::TextSingleLine, item->data(index.column(), Qt::DisplayRole).toString(), &r);
} // paint

KeybindRecorder::KeybindRecorder(QWidget* parent)
    : LineEdit(parent)
{
}

KeybindRecorder::~KeybindRecorder()
{
}

void
KeybindRecorder::keyPressEvent(QKeyEvent* e)
{
    if ( !isEnabled() || isReadOnly() ) {
        return;
    }

    QKeySequence *seq;
    if (e->key() == Qt::Key_Control) {
        seq = new QKeySequence(Qt::CTRL);
    } else if (e->key() == Qt::Key_Shift) {
        seq = new QKeySequence(Qt::SHIFT);
    } else if (e->key() == Qt::Key_Meta) {
        seq = new QKeySequence(Qt::META);
    } else if (e->key() == Qt::Key_Alt) {
        seq = new QKeySequence(Qt::ALT);
    } else if ( e->modifiers().testFlag(Qt::KeypadModifier) && (e->key() != Qt::Key_Left) && (e->key() != Qt::Key_Right) &&
                (e->key() != Qt::Key_Up) && (e->key() != Qt::Key_Down) ) {
        // a key of the keypad, which is not the key of the same name (#195); the arrows have the keypad modifier on macOS
        seq = new QKeySequence( e->key() | static_cast<int>(Qt::KeypadModifier) );
    } else {
        seq = new QKeySequence( e->key() );
    }

    QString seqStr = seq->toString(QKeySequence::NativeText);
    delete seq;
    QString txt = text()  + seqStr;
    setText(txt);
}

void
PreferencesPanel::addShortcut(BoundAction* action)
{
    GuiAppShorcuts::iterator foundGuiGroup = _imp->buildShortcutsGroupHierarchy(action->grouping);

    assert( foundGuiGroup != _imp->appShortcuts.end() );

    _imp->makeGuiActionForShortcut(foundGuiGroup, action);
}

void
PreferencesPanel::onShortcutsSelectionChanged()
{
    QList<QTreeWidgetItem*> items = _imp->shortcutsTree->selectedItems();
    if (items.size() > 1) {
        //we do not support selection of more than 1 item
        return;
    }

    if ( items.empty() ) {
        _imp->shortcutEditor->setText( QString() );
        _imp->shortcutEditor->setPlaceholderText( tr("Type to set shortcut") );
        _imp->shortcutEditor->setReadOnly_NoFocusRect(true);

        return;
    }
    QTreeWidgetItem* selection = items.front();
    if ( !selection->isDisabled() ) {
        _imp->shortcutEditor->setReadOnly_NoFocusRect(false);
        _imp->clearShortcutButton->setEnabled(true);
        _imp->resetShortcutButton->setEnabled(true);
    } else {
        _imp->shortcutEditor->setReadOnly_NoFocusRect(true);
        _imp->clearShortcutButton->setEnabled(false);
        _imp->resetShortcutButton->setEnabled(false);
    }

    BoundAction* action = _imp->getActionForTreeItem(selection);
    assert(action);
    QString sc, altSc;
    makeItemShortCutText(action, false, &sc, &altSc);
    _imp->shortcutEditor->setText(sc);
    _imp->altShortcutEditor->setText(altSc);
}

void
PreferencesPanel::onValidateShortcutButtonClicked()
{
    QString text = _imp->shortcutEditor->text();
    QString altText = _imp->altShortcutEditor->text();

    QList<QTreeWidgetItem*> items = _imp->shortcutsTree->selectedItems();
    if ( (items.size() > 1) || items.empty() ) {
        return;
    }

    QTreeWidgetItem* selection = items.front();
    QKeySequence seq = keySequenceFromNativeText(text);
    QKeySequence altseq = keySequenceFromNativeText(altText);
    BoundAction* action = _imp->getActionForTreeItem(selection);
    QTreeWidgetItem* parent = selection->parent();
    while (parent) {
        QTreeWidgetItem* parentUp = parent->parent();
        if (!parentUp) {
            break;
        }
        parent = parentUp;
    }
    assert(parent);

    //only keybinds can be edited...
    KeyBoundAction* ka = dynamic_cast<KeyBoundAction*>(action);
    assert(ka);
    if (!ka) {
        return;
    }
    Qt::KeyboardModifiers modifiers, altmodifiers;
    Qt::Key symbol, altsymbmol;
    extractKeySequence(seq, modifiers, symbol);
    extractKeySequence(altseq, altmodifiers, altsymbmol);

    for (GuiAppShorcuts::iterator it = _imp->appShortcuts.begin(); it != _imp->appShortcuts.end(); ++it) {
        for (std::list<GuiBoundAction>::iterator it2 = it->actions.begin(); it2 != it->actions.end(); ++it2) {
            if ( (it2->action != action) && ( it->item->text(0) == parent->text(0) ) ) {
                KeyBoundAction* keyAction = dynamic_cast<KeyBoundAction*>(it2->action);
                if (keyAction) {
                    assert( keyAction->modifiers.size() == keyAction->currentShortcut.size() );
                    std::list<Qt::KeyboardModifiers>::const_iterator mit = keyAction->modifiers.begin();
                    for (std::list<Qt::Key>::const_iterator it3 = keyAction->currentShortcut.begin(); it3 != keyAction->currentShortcut.end(); ++it3, ++mit) {
                        if ( (*mit == modifiers) && (*it3 == symbol) ) {
                            QString err = QString::fromUtf8("Cannot bind this shortcut because the following action is already using it: %1")
                                          .arg( it2->item->text(0) );
                            _imp->shortcutEditor->clear();
                            Dialogs::errorDialog( tr("Shortcuts Editor").toStdString(), tr( err.toStdString().c_str() ).toStdString() );

                            return;
                        }
                    }
                }
            }
        }
    }

    selection->setText(1, text);
    action->modifiers.clear();
    // the keys go with the modifiers, one of each per shortcut (matchesKeybind()): the old keys went on matching
    ka->currentShortcut.clear();
    if ( !text.isEmpty() ) {
        action->modifiers.push_back(modifiers);
        ka->currentShortcut.push_back(symbol);
    }
    if ( !altText.isEmpty() ) {
        action->modifiers.push_back(altmodifiers);
        ka->currentShortcut.push_back(altsymbmol);
    }

    appPTR->notifyShortcutChanged(ka);
} // PreferencesPanel::onValidateShortcutButtonClicked

void
PreferencesPanel::onClearShortcutButtonClicked()
{
    QList<QTreeWidgetItem*> items = _imp->shortcutsTree->selectedItems();
    if (items.size() > 1) {
        //we do not support selection of more than 1 item
        return;
    }

    if ( items.empty() ) {
        _imp->shortcutEditor->setText( QString() );
        _imp->shortcutEditor->setPlaceholderText( tr("Type to set shortcut") );
        _imp->altShortcutEditor->setText( QString() );
        _imp->altShortcutEditor->setPlaceholderText( tr("Type to set an alternative shortcut") );

        return;
    }

    QTreeWidgetItem* selection = items.front();
    BoundAction* action = _imp->getActionForTreeItem(selection);
    assert(action);
    action->modifiers.clear();
    MouseAction* ma = dynamic_cast<MouseAction*>(action);
    KeyBoundAction* ka = dynamic_cast<KeyBoundAction*>(action);
    if (ma) {
        ma->button = Qt::NoButton;
    } else if (ka) {
        ka->currentShortcut.clear();
    }

    selection->setText( 1, QString() );
    _imp->shortcutEditor->setText( QString() );
    _imp->shortcutEditor->setFocus();
}

void
PreferencesPanel::onResetShortcutButtonClicked()
{
    QList<QTreeWidgetItem*> items = _imp->shortcutsTree->selectedItems();
    if (items.size() > 1) {
        //we do not support selection of more than 1 item
        return;
    }

    if ( items.empty() ) {
        _imp->shortcutEditor->setText( QString() );
        _imp->shortcutEditor->setPlaceholderText( tr("Type to set shortcut") );

        return;
    }

    QTreeWidgetItem* selection = items.front();
    BoundAction* action = _imp->getActionForTreeItem(selection);
    assert(action);
    action->modifiers = action->defaultModifiers;
    KeyBoundAction* ka = dynamic_cast<KeyBoundAction*>(action);
    if (ka) {
        ka->currentShortcut = ka->defaultShortcut;
        appPTR->notifyShortcutChanged(ka);
    }
    setItemShortCutText(selection, action, true);

    QString sc, altsc;
    makeItemShortCutText(action, true, &sc, &altsc);
    _imp->shortcutEditor->setText(sc);
    _imp->altShortcutEditor->setText(altsc);
}

void
PreferencesPanel::onRestoreDefaultShortcutsButtonClicked()
{
    StandardButtonEnum reply = Dialogs::questionDialog( tr("Restore defaults").toStdString(), tr("Restoring default shortcuts "
                                                                                                 "will wipe all the current configuration "
                                                                                                 "are you sure you want to do this?").toStdString(), false );

    if (reply == eStandardButtonYes) {
        appPTR->restoreDefaultShortcuts();
        for (GuiAppShorcuts::const_iterator it = _imp->appShortcuts.begin(); it != _imp->appShortcuts.end(); ++it) {
            for (std::list<GuiBoundAction>::const_iterator it2 = it->actions.begin(); it2 != it->actions.end(); ++it2) {
                setItemShortCutText(it2->item, it2->action, true);
            }
        }
        _imp->shortcutsTree->clearSelection();
    }
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_PreferencesPanel.cpp"
