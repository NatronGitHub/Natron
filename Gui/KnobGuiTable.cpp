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

#include "KnobGuiTable.h"

#include <algorithm> // sort
#include <functional> // greater
#include <sstream> // stringstream

#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QItemSelectionModel>
#include <QHeaderView>
#include <QPainter>
#include <QStyle>
#include <QApplication>
#include <QStyledItemDelegate>


#include "Engine/AppManager.h"
#include "Engine/KnobTypes.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"
#include "Engine/Utils.h" // convertFromPlainText

#include "Gui/Button.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/KnobUndoCommand.h"
#include "Gui/NewLayerDialog.h"
#include "Gui/TableModelView.h"
#include "Gui/ThemeColors.h"

NATRON_NAMESPACE_ENTER


NATRON_NAMESPACE_ANONYMOUS_ENTER

struct Row
{
    std::vector<TableItem*> items;
};

typedef std::vector<Row> Variables;

NATRON_NAMESPACE_ANONYMOUS_EXIT


struct KnobGuiTablePrivate
{
    std::string encodeTable(const KnobTablePtr& knob) const;

    void createItem(const KnobTablePtr& knob, int row, const QStringList& values);

    QWidget* mainContainer;
    TableView *table;
    TableModel* model;
    Button *addPathButton;
    Button* removePathButton;
    Button* editPathButton;
    bool isInsertingItem;
    Variables items;
    bool dragAndDropping;

    KnobGuiTablePrivate()
        : mainContainer(0)
        , table(0)
        , model(0)
        , addPathButton(0)
        , removePathButton(0)
        , editPathButton(0)
        , isInsertingItem(false)
        , items()
        , dragAndDropping(false)
    {
    }
};

KnobGuiTable::KnobGuiTable(KnobIPtr knob,
                           KnobGuiContainerI *container)
    : KnobGui(knob, container)
    , _imp( new KnobGuiTablePrivate() )
{
}

KnobGuiTable::~KnobGuiTable()
{
}

void
KnobGuiTable::removeSpecificGui()
{
    if (_imp->mainContainer) {
        _imp->mainContainer->deleteLater();
    }
}

int
KnobGuiTable::rowCount() const
{
    return _imp->model->rowCount();
}

////////////// TableView delegate

class KnobTableItemDelegate
    : public QStyledItemDelegate
{
    TableView* _view;
    KnobTableWPtr _knob;

public:

    explicit KnobTableItemDelegate(const KnobTablePtr& knob,
                                   TableView* view);

private:

    virtual void paint(QPainter * painter, const QStyleOptionViewItem & option, const QModelIndex & index) const OVERRIDE FINAL;
};

KnobTableItemDelegate::KnobTableItemDelegate(const KnobTablePtr& knob,
                                             TableView* view)
    : QStyledItemDelegate(view)
    , _view(view)
    , _knob(knob)
{
}

void
KnobTableItemDelegate::paint(QPainter * painter,
                             const QStyleOptionViewItem & option,
                             const QModelIndex & index) const
{
    if (!index.isValid() || option.state & QStyle::State_Selected) {
        QStyledItemDelegate::paint(painter, option, index);

        return;
    }

    KnobTablePtr knob = _knob.lock();
    if (!knob) {
        return;
    }


    TableModel* model = dynamic_cast<TableModel*>( _view->model() );
    assert(model);
    if (!model) {
        // coverity[dead_error_begin]
        QStyledItemDelegate::paint(painter, option, index);

        return;
    }
    TableItem* item = model->item(index);
    if (!item) {
        QStyledItemDelegate::paint(painter, option, index);

        return;
    }
    QPen pen;
    // light grey text, black when disabled, on the dark tables of the Dark theme; in a light theme (where light grey
    // doesn't show), the text colour of the preferences, and grey when disabled, as the stylesheet's disabled text
    const bool light = appPTR->getCurrentSettings()->isLightAppearance();
    if ( !item->flags().testFlag(Qt::ItemIsEnabled) ) {
        pen.setColor( ThemeColors::disabledTextColor(light) );
    } else if (light) {
        pen.setColor( ThemeColors::settingsColor(&Settings::getTextColor) );
    } else {
        pen.setColor( QColor(200, 200, 200) );
    }
    painter->setPen(pen);

    // get the proper subrect from the style
    QStyle *style = QApplication::style();
    QRect geom = style->subElementRect(QStyle::SE_ItemViewItemText, &option);

    ///Draw the item name column
    if (option.state & QStyle::State_Selected) {
        painter->fillRect( geom, option.palette.highlight() );
    }
    QRect r;
    QString str = item->data(Qt::DisplayRole).toString();
    bool decorateWithBrackets =  knob->isCellBracketDecorated( index.row(), index.column() );

    if (decorateWithBrackets) {
        ///Env vars are used between brackets
        str.prepend( QLatin1Char('[') );
        str.append( QLatin1Char(']') );
    }
    painter->drawText(geom, Qt::TextSingleLine, str, &r);
} // KnobTableItemDelegate::paint

void
KnobGuiTable::createWidget(QHBoxLayout* layout)
{
    KnobTablePtr knob = std::dynamic_pointer_cast<KnobTable>( getKnob() );

    assert(knob);

    _imp->mainContainer = new QWidget( layout->parentWidget() );
    QVBoxLayout* mainLayout = new QVBoxLayout(_imp->mainContainer);
    mainLayout->setContentsMargins(0, 0, 0, 0);

    _imp->table = new TableView(_imp->mainContainer);
    QObject::connect( _imp->table, SIGNAL(aboutToDrop()), this, SLOT(onItemAboutToDrop()) );
    QObject::connect( _imp->table, SIGNAL(itemDropped()), this, SLOT(onItemDropped()) );
    QObject::connect( _imp->table, SIGNAL(itemDoubleClicked(TableItem*)), this, SLOT(onItemDoubleClicked(TableItem*)) );

    layout->parentWidget()->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

    _imp->table->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    _imp->table->setAttribute(Qt::WA_MacShowFocusRect, 0);
    _imp->table->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    // the rows of a single-column table move by drag and drop (createItem()); TableView accepts only its own drags
    _imp->table->setDragDropMode(QAbstractItemView::DragDrop);
    _imp->table->header()->setStretchLastSection(true);
    _imp->table->setUniformRowHeights(true);
    _imp->table->setItemDelegate( new KnobTableItemDelegate(knob, _imp->table) );

    _imp->model = new TableModel(0, 0, _imp->table);
    QObject::connect( _imp->model, SIGNAL(s_itemChanged(TableItem*)), this, SLOT(onItemDataChanged(TableItem*)) );


    _imp->table->setTableModel(_imp->model);
    const int numCols = knob->getColumnsCount();
    _imp->table->setColumnCount(numCols);
    if (numCols == 1) {
        _imp->table->header()->hide();
    }
    QStringList headers;
    for (int i = 0; i < numCols; ++i) {
        headers.push_back( QString::fromUtf8( knob->getColumnLabel(i).c_str() ) );
    }
    _imp->table->setHorizontalHeaderLabels(headers);

    ///set the copy/link actions in the right click menu
    enableRightClickMenu(_imp->table, 0);

    QWidget* buttonsContainer = new QWidget(_imp->mainContainer);
    QHBoxLayout* buttonsLayout = new QHBoxLayout(buttonsContainer);
    buttonsLayout->setContentsMargins(0, 0, 0, 0);

    _imp->addPathButton = new Button( tr("Add..."), buttonsContainer );
    _imp->addPathButton->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Add a new value"), NATRON_NAMESPACE::WhiteSpaceNormal) );

    QObject::connect( _imp->addPathButton, SIGNAL(clicked()), this, SLOT(onAddButtonClicked()) );

    _imp->removePathButton = new Button( tr("Remove"), buttonsContainer);
    QObject::connect( _imp->removePathButton, SIGNAL(clicked()), this, SLOT(onRemoveButtonClicked()) );
    _imp->removePathButton->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Remove selected values"), NATRON_NAMESPACE::WhiteSpaceNormal) );

    _imp->editPathButton = new Button( tr("Edit..."), buttonsContainer);
    QObject::connect( _imp->editPathButton, SIGNAL(clicked()), this, SLOT(onEditButtonClicked()) );
    _imp->editPathButton->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Click to edit selected value."), NATRON_NAMESPACE::WhiteSpaceNormal) );


    buttonsLayout->addWidget(_imp->addPathButton);
    buttonsLayout->addWidget(_imp->removePathButton);
    buttonsLayout->addWidget(_imp->editPathButton);
    buttonsLayout->addStretch();

    mainLayout->addWidget(_imp->table);
    mainLayout->addWidget(buttonsContainer);

    if ( !knob->useEditButton() ) {
        _imp->editPathButton->hide();
    }

    layout->addWidget(_imp->mainContainer);
} // KnobGuiTable::createWidget

std::string
KnobGuiTablePrivate::encodeTable(const KnobTablePtr& knob) const
{
    std::stringstream ss;

    for (Variables::const_iterator it = items.begin(); it != items.end(); ++it) {
        // In order to use XML tags, the text inside the tags has to be escaped.
        for (std::size_t c = 0; c < it->items.size(); ++c) {
            std::string label = knob->getColumnLabel(c);
            ss << "<" << label << ">";
            ss << Project::escapeXML( it->items[c]->text().toStdString() );
            ss << "</" << label << ">";
        }
    }

    return ss.str();
}

void
KnobGuiTablePrivate::createItem(const KnobTablePtr& knob,
                                int row,
                                const QStringList& values)
{
    assert( values.size() == knob->getColumnsCount() );
    int col = 0;
    Row r;

    for (QStringList::const_iterator it = values.begin(); it != values.end(); ++it, ++col) {
        Qt::ItemFlags flags;
        if ( knob->isCellEnabled(row, col, values) ) {
            flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
            if ( knob->isColumnEditable(col) ) {
                flags |= Qt::ItemIsEditable;
            }

            if (values.size() == 1) {
                // dragged to reorder the rows; a drop goes between the rows, not onto a cell (TableView::dropEvent())
                flags |= Qt::ItemIsDragEnabled;
            }
        }
        TableItem* cell = new TableItem;
        cell->setText(*it);
        cell->setFlags(flags);
        r.items.push_back(cell);
    }

    if ( row >= (int)items.size() ) {
        items.push_back(r);
    } else {
        std::vector<Row>::iterator it = items.begin();
        std::advance(it, row);
        items.insert(it, r);
    }
    int modelRowCount = model->rowCount();
    if (row >= modelRowCount) {
        model->insertRow(row);
    }
    isInsertingItem = true;
    for (std::size_t i = 0; i < r.items.size(); ++i) {
        table->setItem(row, i, r.items[i]);
        table->resizeColumnToContents(i);
    }
    isInsertingItem = false;
}

void
KnobGuiTable::onAddButtonClicked()
{
    KnobTablePtr knob = std::dynamic_pointer_cast<KnobTable>( getKnob() );

    assert(knob);

    const int numCols = knob->getColumnsCount();
    std::string oldTable = knob->getValue();
    QStringList row;

    if (numCols == 1) {
        QStringList existingEntries;
        for (Variables::iterator it = _imp->items.begin(); it != _imp->items.end(); ++it) {
            existingEntries.push_back( it->items[0]->text() );
        }

        QString newItemName = QString::fromUtf8("Placeholder");
        int i = 1;
        while ( existingEntries.contains(newItemName) ) {
            newItemName = QString::fromUtf8("Placeholder") + QString::number(i);
            ++i;
        }
        row.push_back(newItemName);
    } else {
        if ( !addNewUserEntry(row) ) {
            return;
        }
    }

    int rowCount = (int)_imp->items.size();

    _imp->createItem(knob, rowCount, row);
    std::string newTable = _imp->encodeTable(knob);
    // a row added, edited or removed: its own undo step
    KnobUndoCommand<std::string>* command = new KnobUndoCommand<std::string>( shared_from_this(), oldTable, newTable);
    command->setMergeable(false);
    pushUndoCommand(command);
}

void
KnobGuiTable::onEditButtonClicked()
{
    KnobTablePtr knob = std::dynamic_pointer_cast<KnobTable>( getKnob() );

    assert(knob);
    std::string oldTable = knob->getValue();
    QModelIndexList selection = _imp->table->selectionModel()->selectedRows();

    if (selection.size() != 1) {
        return;
    }

    if ( (selection[0].row() >= 0) && ( selection[0].row() < (int)_imp->items.size() ) ) {
        Row& r = _imp->items[selection[0].row()];
        QStringList row;
        for (std::size_t i = 0; i < r.items.size(); ++i) {
            row.push_back( r.items[i]->text() );
        }
        if ( !editUserEntry(row) ) {
            return;
        }

        for (std::size_t i = 0; i < r.items.size(); ++i) {
            r.items[i]->setText(row[i]);
        }

        std::string newTable = _imp->encodeTable(knob);
        // a row added, edited or removed: its own undo step
        KnobUndoCommand<std::string>* command = new KnobUndoCommand<std::string>( shared_from_this(), oldTable, newTable);
        command->setMergeable(false);
        pushUndoCommand(command);
    }
}

void
KnobGuiTable::onRemoveButtonClicked()
{
    KnobTablePtr knob = std::dynamic_pointer_cast<KnobTable>( getKnob() );

    assert(knob);
    QModelIndexList selection = _imp->table->selectionModel()->selectedRows();

    if (selection.size() < 1) {
        return;
    }


    // the selected rows from the last one, so that the rows before each are still in place: a selection may have
    // gaps, and selectedRows() is in the order of the selection
    std::vector<int> rows;
    rows.reserve( selection.size() );
    for (QModelIndexList::const_iterator it = selection.begin(); it != selection.end(); ++it) {
        rows.push_back( it->row() );
    }
    std::sort( rows.begin(), rows.end(), std::greater<int>() );
    for (std::vector<int>::const_iterator it = rows.begin(); it != rows.end(); ++it) {
        QStringList removedRow;
        if ( (*it >= 0) && ( *it < static_cast<int>( _imp->items.size() ) ) ) {
            Row& r = _imp->items[*it];
            for (std::size_t i = 0; i < r.items.size(); ++i) {
                removedRow.push_back( r.items[i]->text() );
            }
            _imp->items.erase( _imp->items.begin() + *it );
            _imp->model->removeRows(*it);
        }

        entryRemoved(removedRow);
    }


    std::string oldTable = knob->getValue();
    std::string newTable = _imp->encodeTable(knob);
    // a row added, edited or removed: its own undo step
    KnobUndoCommand<std::string>* command = new KnobUndoCommand<std::string>( shared_from_this(), oldTable, newTable);
    command->setMergeable(false);
    pushUndoCommand(command);
}

void
KnobGuiTable::updateGUI(int /*dimension*/)
{
    KnobTablePtr knob = std::dynamic_pointer_cast<KnobTable>( getKnob() );

    assert(knob);

    std::list<std::vector<std::string> > table;
    knob->getTable(&table);

    _imp->model->clear();
    // clear() keeps the rows: a shorter table (an undone Add..., a value set by a script) kept empty rows at its end
    _imp->model->setRowCount(0);
    _imp->items.clear();
    int i = 0;
    for (std::list<std::vector<std::string> >::const_iterator it = table.begin(); it != table.end(); ++it, ++i) {
        QStringList row;
        for (std::size_t j = 0; j < it->size(); ++j) {
            row.push_back( QString::fromUtf8( (*it)[j].c_str() ) );
        }
        _imp->createItem(knob, i, row);
    }
}

void
KnobGuiTable::_hide()
{
    if (_imp->mainContainer) {
        _imp->mainContainer->hide();
    }
}

void
KnobGuiTable::_show()
{
    if (_imp->mainContainer) {
        _imp->mainContainer->show();
    }
}

void
KnobGuiTable::setEnabled()
{
    // not editable under an expression
    const bool enabled = getKnob()->isEnabled(0) && getKnob()->getExpression(0).empty();

    if (_imp->table) {
        _imp->table->setEnabled(enabled);
        _imp->addPathButton->setEnabled(enabled);
        _imp->removePathButton->setEnabled(enabled);
        _imp->editPathButton->setEnabled(enabled);
    }
}

void
KnobGuiTable::setReadOnly(bool readOnly,
                          int /*dimension*/)
{
    if (!readOnly) {
        setEnabled(); // not under an expression
    } else if (_imp->table) {
        _imp->table->setEnabled(false);
        _imp->addPathButton->setEnabled(false);
        _imp->removePathButton->setEnabled(false);
        _imp->editPathButton->setEnabled(false);
    }
}

void
KnobGuiTable::reflectExpressionState(int /*dimension*/,
                                     bool /*hasExpr*/)
{
    setEnabled();
}

void
KnobGuiTable::onItemAboutToDrop()
{
    _imp->dragAndDropping = true;
}

void
KnobGuiTable::onItemDropped()
{
    // the rows in their new order
    const int rowCount = _imp->table->rowCount();
    const int colCount = _imp->table->columnCount();

    _imp->items.assign( rowCount, Row() );
    for (int i = 0; i < rowCount; ++i) {
        Row& r = _imp->items[i];
        r.items.resize(colCount);
        for (int j = 0; j < colCount; ++j) {
            r.items[j] = _imp->table->item(i, j);
            assert(r.items[j]);
        }
    }
    _imp->dragAndDropping = false;

    KnobTablePtr knob = std::dynamic_pointer_cast<KnobTable>( getKnob() );
    assert(knob);
    if (!knob) {
        return;
    }
    std::string oldTable = knob->getValue();
    std::string newTable = _imp->encodeTable(knob);
    if (newTable == oldTable) {
        return;
    }
    // rows moved: their own undo step
    KnobUndoCommand<std::string>* command = new KnobUndoCommand<std::string>( shared_from_this(), oldTable, newTable);
    command->setMergeable(false);
    pushUndoCommand(command);
}

void
KnobGuiTable::onItemDoubleClicked(TableItem* item)
{
    int row = -1;
    int col = -1;

    for (std::size_t i = 0; i < _imp->items.size(); ++i) {
        for (std::size_t j = 0; j < _imp->items[i].items.size(); ++j) {
            if (_imp->items[i].items[j] == item) {
                row = i;
                col = j;
                break;
            }
        }
        if (row != -1) {
            break;
        }
    }
    assert(row >= 0 && col >= 0);
    KnobTablePtr knob = std::dynamic_pointer_cast<KnobTable>( getKnob() );
    assert(knob);
    if ( !knob || (row < 0) || (col < 0) ) {
        return;
    }

    Row& r = _imp->items[row];
    QStringList values;
    for (std::size_t i = 0; i < r.items.size(); ++i) {
        values.push_back( r.items[i]->text() );
    }

    // Not enabled
    if ( !knob->isCellEnabled(row, col, values) ) {
        return;
    }

    // Let the standard editor
    if ( knob->isColumnEditable(col) ) {
        return;
    }
    if ( !editUserEntry(values) ) {
        return;
    }

    for (std::size_t i = 0; i < r.items.size(); ++i) {
        r.items[i]->setText(values[i]);
    }

    std::string oldTable = knob->getValue();
    std::string newTable = _imp->encodeTable(knob);
    // a row added, edited or removed: its own undo step
    KnobUndoCommand<std::string>* command = new KnobUndoCommand<std::string>( shared_from_this(), oldTable, newTable);
    command->setMergeable(false);
    pushUndoCommand(command);
} // KnobGuiTable::onItemDoubleClicked

void
KnobGuiTable::onItemDataChanged(TableItem* item)
{
    if (_imp->isInsertingItem || _imp->dragAndDropping) {
        return;
    }

    int row = -1;
    int col = -1;
    for (std::size_t i = 0; i < _imp->items.size(); ++i) {
        for (std::size_t j = 0; j < _imp->items[i].items.size(); ++j) {
            if (_imp->items[i].items[j] == item) {
                row = i;
                col = j;
                break;
            }
        }
        if (row != -1) {
            break;
        }
    }

    if (row != -1) {
        KnobTablePtr knob = std::dynamic_pointer_cast<KnobTable>( getKnob() );
        assert(knob);

        std::string oldValue = knob->getValue();
        std::string newValue = _imp->encodeTable(knob);
        if (oldValue != newValue) {
            tableChanged(row, col, &newValue);
            // a cell typed and committed: its own undo step, as a value typed in a field
            KnobUndoCommand<std::string>* command = new KnobUndoCommand<std::string>( shared_from_this(), oldValue, newValue);
            command->setMergeable(false);
            pushUndoCommand(command);
        }
    }
}

void
KnobGuiTable::updateToolTip()
{
    if ( hasToolTip() ) {
        QString tt = toolTip();
        _imp->table->setToolTip(tt);
    }
}

KnobGuiLayers::KnobGuiLayers(KnobIPtr knob,
                             KnobGuiContainerI *container)
    : KnobGuiTable(knob, container)
{
    _knob = std::dynamic_pointer_cast<KnobLayers>(knob);
}

KnobGuiLayers::~KnobGuiLayers()
{
}

bool
KnobGuiLayers::addNewUserEntry(QStringList& row)
{
    NewLayerDialog dialog( ImagePlaneDesc::getNoneComponents(), getGui() );

    if ( GuiApplicationManager::execModalDialog(&dialog) ) {
        ImagePlaneDesc comps = dialog.getComponents();
        if ( comps == ImagePlaneDesc::getNoneComponents() ) {
            Dialogs::errorDialog( tr("Layer").toStdString(), tr("A layer must contain at least 1 channel and channel names must be "
                                                                "Python compliant.").toStdString() );

            return false;
        }
        row.push_back( QString::fromUtf8( comps.getPlaneLabel().c_str() ) );

        std::list<std::vector<std::string> > table;
        KnobLayersPtr knob = _knob.lock();
        if (!knob) {
            return false;
        }
        knob->getTable(&table);
        for (std::list<std::vector<std::string> >::iterator it = table.begin(); it != table.end(); ++it) {
            if ( (*it)[0] == comps.getPlaneLabel() ) {
                Dialogs::errorDialog( tr("Layer").toStdString(), tr("A Layer with the same name already exists").toStdString() );

                return false;
            }
        }

        std::string channelsStr;
        const std::vector<std::string>& channels = comps.getChannels();
        for (std::size_t i = 0; i < channels.size(); ++i) {
            channelsStr += channels[i];
            if ( i < (channels.size() - 1) ) {
                channelsStr += ' ';
            }
        }
        row.push_back( QString::fromUtf8( channelsStr.c_str() ) );

        return true;
    }

    return false;
}

bool
KnobGuiLayers::editUserEntry(QStringList& row)
{
    std::vector<std::string> channels;
    QStringList splits = row[1].split( QLatin1Char(' ') );

    for (int i = 0; i < splits.size(); ++i) {
        channels.push_back( splits[i].toStdString() );
    }
    ImagePlaneDesc original(row[0].toStdString(), row[0].toStdString(), std::string(), channels);;
    NewLayerDialog dialog( original, getGui() );
    if ( GuiApplicationManager::execModalDialog(&dialog) ) {
        ImagePlaneDesc comps = dialog.getComponents();
        if ( comps == ImagePlaneDesc::getNoneComponents() ) {
            Dialogs::errorDialog( tr("Layer").toStdString(), tr("A layer must contain at least 1 channel and channel names must be "
                                                                "Python compliant.").toStdString() );

            return false;
        }

        std::string oldLayerName = row[0].toStdString();
        row[0] = ( QString::fromUtf8( comps.getPlaneLabel().c_str() ) );

        KnobLayersPtr knob = _knob.lock();
        if (!knob) {
            return false;
        }
        std::list<std::vector<std::string> > table;
        knob->getTable(&table);
        for (std::list<std::vector<std::string> >::iterator it = table.begin(); it != table.end(); ++it) {
            if ( ( (*it)[0] == comps.getPlaneLabel() ) && ( (*it)[0] != oldLayerName ) ) {
                Dialogs::errorDialog( tr("Layer").toStdString(), tr("A Layer with the same name already exists").toStdString() );

                return false;
            }
        }

        std::string channelsStr;
        const std::vector<std::string>& channels = comps.getChannels();
        for (std::size_t i = 0; i < channels.size(); ++i) {
            channelsStr += channels[i];
            if ( i < (channels.size() - 1) ) {
                channelsStr += ' ';
            }
        }
        row[1] = ( QString::fromUtf8( channelsStr.c_str() ) );

        return true;
    }

    return false;
}

void
KnobGuiLayers::tableChanged(int row,
                            int col,
                            std::string* newEncodedValue)
{
    if (col != 0) {
        return;
    }
    KnobLayersPtr knob = std::dynamic_pointer_cast<KnobLayers>( getKnob() );
    assert(knob);
    std::list<std::vector<std::string> > table;
    knob->decodeFromKnobTableFormat(*newEncodedValue, &table);

    if ( row < (int)table.size() ) {
        std::list<std::vector<std::string> >::iterator it = table.begin();
        std::advance(it, row);
        std::string copy = NATRON_PYTHON_NAMESPACE::makeNameScriptFriendlyWithDots( (*it)[0] );
        if (copy != (*it)[0]) {
            (*it)[0] = copy;
            *newEncodedValue = knob->encodeToKnobTableFormat(table);
        }
    }
}

KnobIPtr
KnobGuiLayers::getKnob() const
{
    return _knob.lock();
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_KnobGuiTable.cpp"
