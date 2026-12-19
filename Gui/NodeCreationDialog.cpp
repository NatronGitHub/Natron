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

#include "NodeCreationDialog.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QVBoxLayout>
#include <QStringList>
#include <QKeyEvent>
#include <QResizeEvent>
#include <QScreen>
#include <QAbstractItemView>
#include <QTimer>
#include <QApplication>
#include <QListView>
#include <QSettings>
#include <QRegularExpression>
#include <QApplication>
#include <QStringListModel>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/AppManager.h"
#include "Global/QtCompat.h"
#include "Engine/NatronQSettings.h"
#include "Engine/Plugin.h"
#include "Gui/GuiTest.h"
#include "Gui/LineEdit.h"
#include "Gui/GuiApplicationManager.h"

/*
   If defined, the list will contain matches ordered by increasing match length of the regexp
   otherwise they will be ordered with their score
 */
//#define NODE_TAB_DIALOG_USE_MATCHED_LENGTH

NATRON_NAMESPACE_ENTER


struct CompleterLineEditPrivate
{
    QDialog* dialog;
    QListView* listView;
    QStringListModel* model;
    CompleterLineEdit::PluginsNamesMap names;
    bool quickExitEnabled;

    CompleterLineEditPrivate(const CompleterLineEdit::PluginsNamesMap& plugins,
                             bool quickExit,
                             QDialog* parent)
        : dialog(parent)
        , listView(NULL)
        , model(NULL)
        , names(plugins)
        , quickExitEnabled(quickExit)
    {
    }

    CompleterLineEditPrivate(const QStringList & displayWords,
                             const QStringList & internalIds,
                             bool quickExit,
                             QDialog* parent)
        : dialog(parent)
        , listView(NULL)
        , model(NULL)
        , quickExitEnabled(quickExit)
    {
        assert( displayWords.size() == internalIds.size() );

        for (int i = 0; i < displayWords.size(); ++i) {
            names.insert( std::make_pair( 0, std::make_pair(internalIds[i], displayWords[i]) ) );
        }
    }
};

CompleterLineEdit::CompleterLineEdit(const PluginsNamesMap& plugins,
                                     bool quickExit,
                                     QDialog* parent)
    : LineEdit(parent)
    , _imp( new CompleterLineEditPrivate(plugins, quickExit, parent) )
{
    _imp->listView = new QListView(parent);
    _imp->model = new QStringListModel(this);
    _imp->listView->setWindowFlags(Qt::ToolTip);
    _imp->listView->setModel(_imp->model);

    connect( this, SIGNAL(textChanged(QString)), this, SLOT(filterText(QString)) );
    connect( _imp->listView, SIGNAL(clicked(QModelIndex)), this, SLOT(setTextFromIndex(QModelIndex)) );
}

CompleterLineEdit::CompleterLineEdit(const QStringList & displayWords,
                                     const QStringList & internalIds,
                                     bool quickExit,
                                     QDialog* parent)
    : LineEdit(parent)
    , _imp( new CompleterLineEditPrivate(displayWords, internalIds, quickExit, parent) )
{
    _imp->listView = new QListView(parent);
    _imp->model = new QStringListModel(this);
    _imp->listView->setWindowFlags(Qt::ToolTip);
    _imp->listView->setModel(_imp->model);

    connect( this, SIGNAL(textChanged(QString)), this, SLOT(filterText(QString)) );
    connect( _imp->listView, SIGNAL(clicked(QModelIndex)), this, SLOT(setTextFromIndex(QModelIndex)) );
}

CompleterLineEdit::~CompleterLineEdit()
{
}

QListView*
CompleterLineEdit::getView() const
{
    return _imp->listView;
}

void
CompleterLineEdit::filterText(const QString & txt)
{
    QStringList sl;

    if ( txt.isEmpty() ) {
        for (PluginsNamesMap::iterator it = _imp->names.begin(); it != _imp->names.end(); ++it) {
            sl.push_front(it->second.second);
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

#ifdef NODE_TAB_DIALOG_USE_MATCHED_LENGTH
        std::map<int, QStringList> matchOrdered;
        // exactMatch() used to match the whole name.
        const QRegularExpression& exprWhole = expr; // already anchored
        for (PluginsNamesMap::iterator it = _imp->names.begin(); it != _imp->names.end(); ++it) {
            QRegularExpressionMatch match = exprWhole.match(it->second.first);
            if ( match.hasMatch() ) {
                QStringList& matchedForLength =  matchOrdered[match.capturedLength()];
                matchedForLength.push_front(it->second.second);
            }
        }
        for (std::map<int, QStringList>::iterator it = matchOrdered.begin(); it != matchOrdered.end(); ++it) {
            sl.append(it->second);
        }
#else

        // the labels equal to the typed text first, then those that start with it, then the other matches,
        // each by decreasing score: "dot" and Return creates a Dot, not the first label with d, o and t in it
        QStringList exact, prefix;
        for (PluginsNamesMap::iterator it = _imp->names.begin(); it != _imp->names.end(); ++it) {
            const QString& label = it->second.first;
            if ( label.compare(txt, Qt::CaseInsensitive) == 0 ) {
                exact.push_front(it->second.second);
            } else if ( label.startsWith(txt, Qt::CaseInsensitive) ) {
                prefix.push_front(it->second.second);
            } else if ( label.contains(expr) ) {
                sl.push_front(it->second.second);
            }
        }
        sl = exact + prefix + sl;
#endif
    }
    _imp->model->setStringList(sl);
    _imp->listView->setModel(_imp->model);

    int rowCount = _imp->model->rowCount();
    if (rowCount == 0) {
        _imp->listView->hide();
        fitDialogToList();

        return;
    }

    QPoint p = mapToGlobal( QPoint( 0, height() ) );
    //QDesktopWidget* desktop = QApplication::desktop();
    //QRect screen = desktop->screenGeometry();
    //double maxHeight = ( screen.height() - p.y() ) * 0.8;
    //QFontMetrics fm = _imp->listView->fontMetrics();
    //maxHeight = std::min( maxHeight, ( rowCount * fm.height() * 1.2 + fm.height() ) );

    // Position the text edit
    //   _imp->listView->setFixedSize(width(),maxHeight);

    if ( _imp->listView->isWindow() ) {
        _imp->listView->move(p);
    }
    _imp->listView->show();
    fitDialogToList();
} // CompleterLineEdit::filterText

void
CompleterLineEdit::fitDialogToList()
{
    if ( _imp->listView->isWindow() ) {
        return;
    }
    // the list is inside its dialog (the Tab dialog): the dialog takes the height of the field, and of the list
    // when it is shown (a window's layout only ever raises its minimum size); its width stays, centred on the pointer
    QWidget* dialog = window();
    dialog->resize( dialog->width(), dialog->sizeHint().height() );
}

void
CompleterLineEdit::setTextFromIndex(const QModelIndex & index)
{
    QString text = index.data().toString();

    setText(text);
    Q_EMIT itemCompletionChosen();
    _imp->listView->hide();
    if (_imp->quickExitEnabled) {
        NodeCreationDialog* isNodeDialog = dynamic_cast<NodeCreationDialog*>(_imp->dialog);
        if (isNodeDialog) {
            isNodeDialog->finish(true);
        } else {
            if (_imp->dialog) {
                _imp->dialog->accept();
            }
        }
    }
}

void
CompleterLineEdit::keyPressEvent(QKeyEvent* e)
{
    int key = e->key();
    bool viewVisible = !_imp->listView->isHidden();

    assert( _imp->listView->model() );
    int count = _imp->listView->model()->rowCount();
    QModelIndex currentIndex = _imp->listView->currentIndex();

    if (key == Qt::Key_Escape) {
        if (_imp->quickExitEnabled) {
            NodeCreationDialog* isNodeDialog = dynamic_cast<NodeCreationDialog*>(_imp->dialog);
            if (isNodeDialog) {
                isNodeDialog->finish(false);
            } else {
                if (_imp->dialog) {
                    _imp->dialog->accept();
                }
            }
        } else {
            if ( _imp->listView->isVisible() ) {
                _imp->listView->hide();
            } else {
                _imp->dialog->reject();
            }
        }
        e->accept();
    } else if (key == Qt::Key_Down) {
        if (viewVisible) {
            int row = currentIndex.row() + 1;

            ///Handle circular selection
            if (row >= count) {
                row = 0;
            }

            QModelIndex index = _imp->listView->model()->index(row, 0);
            _imp->listView->setCurrentIndex(index);
        }
    } else if (key == Qt::Key_Up) {
        if (viewVisible) {
            int row = currentIndex.row() - 1;

            ///Handle circular selection
            if (row < 0) {
                row = count - 1;
            }

            QModelIndex index = _imp->listView->model()->index(row, 0);
            _imp->listView->setCurrentIndex(index);
        }
    } else if ( (key == Qt::Key_Enter) || (key == Qt::Key_Return) ) {
        _imp->listView->hide();
        if (_imp->model->rowCount() == 1) {
            setText( _imp->model->index(0).data().toString() );
            Q_EMIT itemCompletionChosen();
            if (_imp->quickExitEnabled) {
                NodeCreationDialog* isNodeDialog = dynamic_cast<NodeCreationDialog*>(_imp->dialog);
                if (isNodeDialog) {
                    isNodeDialog->finish(true);
                } else {
                    if (_imp->dialog) {
                        _imp->dialog->accept();
                    }
                }
            }
            e->accept();
        } else {
            const QItemSelection selection = _imp->listView->selectionModel()->selection();
            QModelIndexList indexes = selection.indexes();
            bool doDialogEnd = false;
            if (indexes.size() == 1) {
                setText( _imp->model->index( indexes[0].row() ).data().toString() );
                doDialogEnd = true;
            } else if ( indexes.isEmpty() ) {
                if (_imp->model->rowCount() > 1) {
                    doDialogEnd = true;
                    setText( _imp->model->index(0).data().toString() );
                }
            }
            if (doDialogEnd) {
                Q_EMIT itemCompletionChosen();
                if (_imp->quickExitEnabled) {
                    NodeCreationDialog* isNodeDialog = dynamic_cast<NodeCreationDialog*>(_imp->dialog);
                    if (isNodeDialog) {
                        isNodeDialog->finish(true);
                    } else {
                        if (_imp->dialog) {
                            _imp->dialog->accept();
                        }
                    }
                }
                e->accept();
            } else {
                QLineEdit::keyPressEvent(e);
            }
        }
    } else {
        QLineEdit::keyPressEvent(e);
    }
} // keyPressEvent

void
CompleterLineEdit::showCompleter()
{
    _imp->listView->setFixedWidth( width() );
    filterText( text() );
}

struct NodeCreationDialogPrivate
{
    QVBoxLayout* layout;
    CompleterLineEdit* textEdit;
    PluginsMap items;
    std::map<QString, Plugin*> pluginsByName; // the plug-in version of each entry of the dialog
    QPoint cursor; // the global position where the dialog was opened
    bool isFinished;

    NodeCreationDialogPrivate()
        : layout(NULL)
        , textEdit(NULL)
        , items( appPTR->getPluginsList() )
        , pluginsByName()
        , cursor()
        , isFinished(false)
    {
    }
};

// The Tab completion ranking of a plug-in version. The caller opens the settings once for all the
// plug-ins: a QSettings per plug-in cost ~75 ms per opening of the dialog with ~1400 plug-ins (#2966).
static int
getPluginWeight(const QSettings& settings,
                const QString& pluginID,
                int majVersion)
{
    QString propName( pluginID + QString::number(majVersion) + QString::fromUtf8("_tab_weight") );
    int curValue = settings.value( propName, QVariant(0) ).toInt();

    return curValue;
}

static void
incrementPluginWeight(const QString& pluginID,
                      int majVersion)
{
    if ( appPTR->isTestMode() ) {
        return; // a test does not change the user's Tab completion ranking
    }
    NatronQSettings settings;
    QString propName( pluginID + QString::number(majVersion) + QString::fromUtf8("_tab_weight") );
    int curValue = settings.value( propName, QVariant(0) ).toInt();

    ++curValue;
    settings.setValue( propName, QVariant(curValue) );
}

NodeCreationDialog::NodeCreationDialog(const QString& initialFilter,
                                       QWidget* parent)
    : QDialog(parent)
    , _imp( new NodeCreationDialogPrivate() )
{
    setWindowTitle( tr("Node Creation Tool") );
    // A popup, not a dialog: some window managers place the dialogs themselves and ignore move()
    setWindowFlags(Qt::Popup);
    setObjectName( QString::fromUtf8("nodeCreationDialog") );
    setAttribute(Qt::WA_DeleteOnClose, true);
    _imp->layout = new QVBoxLayout(this);
    _imp->layout->setContentsMargins(0, 0, 0, 0);


    // The entries: "<label>  [<top-level group>]", for the highest version of each plug-in, and
    // "<label> <major>  [<top-level group>]" for its other major versions (the highest minor of each: getNodeName()
    // gives the major version, and the node gets the highest minor of it)
    struct Entry
    {
        Plugin* plugin;
        bool majorEncoded;
        QString name;
        bool renamed; // its name is not the usual one (a collision)
    };
    std::vector<Entry> entries;
    std::optional<std::size_t> initialEntry; // the plug-in of initialFilter
    bool initialIsLabel = false; // a plug-in with a single version shows its label only
    const std::string stdInitialFilter = initialFilter.toStdString();
    for (PluginsMap::iterator it = _imp->items.begin(); it != _imp->items.end(); ++it) {
        std::set<int> majorsListed;
        for (PluginVersionsOrdered::reverse_iterator it2 = it->second.rbegin(); it2 != it->second.rend(); ++it2) {
            if ( !(*it2)->getIsUserCreatable() ) {
                continue;
            }
            const bool best = ( it2 == it->second.rbegin() );
            if ( !majorsListed.insert( (*it2)->getMajorVersion() ).second ) {
                continue; // a lower minor of a major version that has an entry: it would create the same node
            }
            Entry entry = { *it2, !best, best ? (*it2)->generateUserFriendlyPluginID() : (*it2)->generateUserFriendlyPluginIDMajorEncoded(), false };
            if ( best && (it->first == stdInitialFilter) ) {
                initialEntry = entries.size();
                initialIsLabel = (it->second.size() == 1);
            }
            entries.push_back(entry);
        }
    }
    // The labels are unique within each grouping (AppManager::onAllPluginsLoaded()), not within each top-level
    // group: two plug-ins with the same label in subgroups of one group (e.g. G'MIC/Testing/<author>) would have
    // the same entry, and only the first could be created (#2972). Those show their whole grouping instead, and
    // their ID if that is still not enough; the other entries keep their names.
    for (int pass = 0; pass < 2; ++pass) {
        std::map<QString, int> count;
        for (const Entry& entry : entries) {
            ++count[entry.name];
        }
        for (Entry& entry : entries) {
            if (count[entry.name] < 2) {
                continue;
            }
            entry.renamed = true;
            const QString label = entry.majorEncoded ? entry.plugin->getLabelVersionMajorEncoded() : entry.plugin->getLabelWithoutSuffix();
            if (pass == 0) {
                entry.name = label + QString::fromUtf8("  [") + entry.plugin->getGrouping().join( QLatin1Char('/') ) + QLatin1Char(']');
            } else {
                entry.name = label + QString::fromUtf8("  [") + entry.plugin->getPluginID() + QLatin1Char(']');
            }
        }
    }

    CompleterLineEdit::PluginsNamesMap pluginsMap;
    const NatronQSettings settings;
    QString initialFilterName;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const Entry& entry = entries[i];
        std::pair<QString, QString> idNamePair;
        idNamePair.second = entry.name;
        int indexOfBracket = idNamePair.second.lastIndexOf( QString::fromUtf8("  [") );
        if (indexOfBracket != -1) {
            idNamePair.first = idNamePair.second.left(indexOfBracket);
        }
        int weight = getPluginWeight( settings, entry.plugin->getPluginID(), entry.plugin->getMajorVersion() );
        pluginsMap.insert( std::make_pair(weight, idNamePair) );
        _imp->pluginsByName[entry.name] = entry.plugin;
        if (initialEntry == i) {
            // a renamed entry: its whole name, which the label alone would not choose
            initialFilterName = (initialIsLabel && !entry.renamed) ? idNamePair.first : idNamePair.second;
        }
    }

    _imp->textEdit = new CompleterLineEdit(pluginsMap, true, this);
    _imp->textEdit->setObjectName( QString::fromUtf8("NodeCreationDialogLineEdit") );

    if ( !initialFilterName.isEmpty() ) {
        _imp->textEdit->setText(initialFilterName);
    }

    _imp->layout->addWidget(_imp->textEdit);

    // The list is in the popup, not a window of its own: a popup takes a click on another window as a click
    // outside of it, and closes
    QListView* view = _imp->textEdit->getView();
    view->setWindowFlags(Qt::Widget);
    view->setFocusPolicy(Qt::NoFocus);
    view->setObjectName( QString::fromUtf8("NodeCreationDialogList") );
    _imp->layout->setSpacing(0);
    _imp->layout->addWidget(view);

    // the field is centred on the pointer, with the width of the popup once its list is shown
    _imp->cursor = GuiTest::cursorPos();
    const int width = std::max( sizeHint().width(), view->sizeHint().width() );
    move( _imp->cursor.x() - width / 2, _imp->cursor.y() - _imp->textEdit->sizeHint().height() / 2 );

    _imp->textEdit->setFocus();
    _imp->textEdit->selectAll();
    QTimer::singleShot( 20, _imp->textEdit, SLOT(showCompleter()) );
}

NodeCreationDialog::~NodeCreationDialog()
{
}

QString
NodeCreationDialog::getNodeName(int *major) const
{
    const QString name = _imp->textEdit->text();
    std::map<QString, Plugin*>::const_iterator found = _imp->pluginsByName.find(name);

    if ( found != _imp->pluginsByName.end() ) {
        *major = found->second->getMajorVersion();
        const QString& ret = found->second->getPluginID();
        incrementPluginWeight(ret, *major);

        return ret;
    }

    return QString();
}

void
NodeCreationDialog::keyPressEvent(QKeyEvent* e)
{
    if ( (e->key() == Qt::Key_Return) || (e->key() == Qt::Key_Enter) ) {
        finish(true);
    } else if (e->key() == Qt::Key_Escape) {
        finish(false);
    } else {
        QDialog::keyPressEvent(e);
    }
}

// A popup is not placed by the window manager, which would have kept it on the screen: near an edge of the screen
// under the cursor, the dialog and its list move inside it, as a menu does
void
NodeCreationDialog::resizeEvent(QResizeEvent* e)
{
    QDialog::resizeEvent(e);
    QScreen* screen = QGuiApplication::screenAt(_imp->cursor);
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    if (!screen) {
        return;
    }
    const QRect available = screen->availableGeometry();
    QPoint p = pos();
    p.setX( std::max( available.left(), std::min(p.x(), available.right() + 1 - width()) ) );
    p.setY( std::max( available.top(), std::min(p.y(), available.bottom() + 1 - height()) ) );
    if ( p != pos() ) {
        move(p);
    }
}

void
NodeCreationDialog::changeEvent(QEvent* e)
{
    if (e->type() == QEvent::ActivationChange) {
        if ( !isActiveWindow() ) {
            finish(false);

            return;
        }
    }
    QDialog::changeEvent(e);
}

void
NodeCreationDialog::finish(bool accepted)
{
    if (_imp->isFinished) {
        return;
    }
    _imp->isFinished = true;
    hide(); // the popup grabs the input, and creating the node may open a dialog
    Q_EMIT dialogFinished(accepted);
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_NodeCreationDialog.cpp"
