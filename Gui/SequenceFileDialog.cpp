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

#include "SequenceFileDialog.h"

#include <QtGlobal> // for Q_OS_*
#if defined(Q_OS_UNIX)
#include <pwd.h>
#include <unistd.h> // for pathconf() on OS X
#elif defined(Q_OS_WIN)
#  include <qt_windows.h>
#endif
#include <cassert>
#include <locale>
#include <algorithm>
#include <stdexcept>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QMessageBox>
#include <QPainter>
#include <QListView>
#include <QHeaderView>
#include <QCheckBox>
#include <QFileIconProvider>
#include <QFileSystemModel>
//#include <QInputDialog>
#include <QSplitter>
#include <QIcon>
#include <QDialog>
#include <QScrollBar>
#include <QFileDialog>
#include <QStyleFactory>
#include <QFileIconProvider>
GCC_DIAG_UNUSED_PRIVATE_FIELD_OFF
// /opt/local/include/QtGui/qmime.h:119:10: warning: private field 'type' is not used [-Wunused-private-field]
#include <QKeyEvent>
GCC_DIAG_UNUSED_PRIVATE_FIELD_ON
#include <QColor>
#include <QAction>
#include <QApplication>
#include <QPointer>
#include <QStylePainter>
#include <QStyleOptionViewItem>
#include <QStandardPaths>
#include <QDebug>
#include <QEvent>
#include <QMimeData>
#include <QtConcurrentRun> // QtConcurrent
#include <QSettings>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include <SequenceParsing.h>

#include "Global/QtCompat.h"
#include "Global/StrUtils.h"

#include "Gui/GuiDefines.h"

#include "Engine/CreateNodeArgs.h"
#include "Engine/KnobFile.h"
#include "Engine/MemoryInfo.h" // printAsRAM
#include "Engine/NatronQSettings.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/PyParameter.h" // StringParam
#include "Engine/Settings.h"
#include "Engine/Utils.h" // convertFromPlainText
#include "Engine/ViewerInstance.h"

#include "Gui/Button.h"
#include "Gui/LineEdit.h"
#include "Gui/ComboBox.h"
#include "Gui/DialogButtonBox.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/Gui.h"
#include "Gui/GuiAppInstance.h"
#include "Gui/GuiTest.h"
#include "Gui/NodeGui.h"
#include "Gui/PythonPanels.h"
#include "Gui/ViewerTab.h"
#include "Gui/ViewerGL.h"
#include "Gui/TabWidget.h"
#include "Gui/Label.h"
#include "Gui/Menu.h"
#include "Global/QtCompat.h" // removeFileExtension

NATRON_NAMESPACE_ENTER

static void removeTrailingSlash(QString& str) {
    // (as withoutTrailingSlash(), with the backslashes of Windows too)
    if ( (str.size() > 1) && ( str.endsWith( QLatin1Char('/') ) || str.endsWith( QLatin1Char('\\') ) ) &&
         (str[str.size() - 2] != QLatin1Char(':')) ) {
        str = str.remove(str.size() - 1, 1);
    }
}

// path with the project variables (e.g. [Project]) expanded, as the caller of the dialog expands them
static QString expandProjectVariables(Gui* gui, const QString& path) {
    std::map<std::string, std::string> envVars;
    gui->getApp()->getProject()->getEnvironmentVariables(envVars);
    std::string expanded = path.toStdString();
    Project::expandVariable(envVars, expanded);

    return QString::fromUtf8( expanded.c_str() );
}

static QString urlToPathString(const QUrl& url) {
    return url.toLocalFile();
}

static QString bookmarkToUrlPath(const QUrl& bookmark) {
    QString urlPath = urlToPathString(bookmark);
    if (urlPath.isEmpty()) {
        return QString();
    }

    removeTrailingSlash(urlPath);

    return urlPath;
}

///////////////////////// SequenceFileDialog

SequenceFileDialog::SequenceFileDialog( QWidget* parent, // necessary to transmit the stylesheet to the dialog
                                        const std::vector<std::string> & filters, // the user accepted file types
                                        bool isSequenceDialog, // true if this dialog can display sequences
                                        FileDialogModeEnum mode, // if it is an open or save dialog
                                        const std::string & currentDirectory, // the directory to show first
                                        Gui* gui,
                                        bool allowRelativePaths)
    : QDialog(parent)
    , _filters()
    , _view(0)
    , _itemDelegate( new SequenceItemDelegate(this) )
    , _model()
    , _favoriteViewModel( new QFileSystemModel() )
    , _lookinViewModel( new QFileSystemModel() )
    , _mainLayout(0)
    , _requestedDir()
    , _lookInLabel(0)
    , _lookInCombobox(0)
    , _previousButton(0)
    , _nextButton(0)
    , _upButton(0)
    , _createDirButton(0)
    , _openButton(0)
    , _cancelButton(0)
    , _addFavoriteButton(0)
    , _removeFavoriteButton(0)
    , _selectionLineEdit(0)
    , _relativeLabel(0)
    , _relativeChoice(0)
    , _sequenceButton(0)
    , _filterLabel(0)
    , _filterLineEdit(0)
    , _filterDropDown(0)
    , _fileExtensionCombo(0)
    , _buttonsLayout(0)
    , _centerLayout(0)
    , _favoriteLayout(0)
    , _favoriteButtonsLayout(0)
    , _selectionLayout(0)
    , _filterLineLayout(0)
    , _filterLayout(0)
    , _buttonsWidget(0)
    , _favoriteWidget(0)
    , _favoriteButtonsWidget(0)
    , _selectionWidget(0)
    , _filterLineWidget(0)
    , _filterWidget(0)
    , _favoriteView(0)
    , _centerSplitter(0)
    , _history()
    , _currentHistoryLocation(-1)
    , _showHiddenAction(0)
    , _newFolderAction(0)
    , _dialogMode(mode)
    , _centerArea(0)
    , _centerAreaLayout(0)
    , _togglePreviewButton(0)
    , _preview()
    , _wasAutosetProjectFormatEnabled(false)
    , _gui(gui)
    , _relativePathsAllowed(allowRelativePaths)
{
    for (U32 i = 0; i < filters.size(); ++i) {
        _filters.push_back( QString::fromUtf8( filters[i].c_str() ) );
    }

    std::string directoryArgs = currentDirectory;
    if ( !directoryArgs.empty() ) {
        // through its symbolic links, as written: the file chosen in it keeps them ([Project]/latest/a.exr); a
        // folder with "..", which the dialog would remove as text, with them resolved, as the system finds it
        if ( Project::hasParentFolderName(directoryArgs) ) {
            gui->getApp()->getProject()->canonicalizePath(directoryArgs);
        } else {
            gui->getApp()->getProject()->makeAbsolute(directoryArgs);
        }
    }

    setWindowFlags(Qt::Window);
    _mainLayout = new QVBoxLayout(this);
    setLayout(_mainLayout);

    _buttonsWidget = new QWidget(this);
    _buttonsLayout = new QHBoxLayout(_buttonsWidget);
    _buttonsWidget->setLayout(_buttonsLayout);
    if (mode == eFileDialogModeOpen) {
        _lookInLabel = new Label(tr("Look in:"), _buttonsWidget);
    } else {
        _lookInLabel = new Label(tr("Save in:"), _buttonsWidget);
    }
    _buttonsLayout->addWidget(_lookInLabel);

    _lookInCombobox = new FileDialogComboBox(this, _buttonsWidget);
    _lookInCombobox->setMinimumWidth(200);
    _buttonsLayout->addWidget(_lookInCombobox);
    QObject::connect( _lookInCombobox, SIGNAL(activated(QString)), this, SLOT(onLookingComboboxChanged(QString)) );
    _lookInCombobox->setInsertPolicy(QComboBox::NoInsert);
    _lookInCombobox->setDuplicatesEnabled(false);

    _buttonsLayout->addStretch();


    QSize buttonSize( TO_DPIX(NATRON_MEDIUM_BUTTON_SIZE), TO_DPIY(NATRON_MEDIUM_BUTTON_SIZE) );
    QSize buttonIconSize( TO_DPIX(NATRON_MEDIUM_BUTTON_ICON_SIZE), TO_DPIY(NATRON_MEDIUM_BUTTON_ICON_SIZE) );

    _previousButton = new Button(style()->standardIcon(QStyle::SP_ArrowBack), QString(), _buttonsWidget);
    _previousButton->setFixedSize(buttonSize);
    _previousButton->setIconSize(buttonIconSize);
    _previousButton->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Go back in the directory history."), NATRON_NAMESPACE::WhiteSpaceNormal) );
    _buttonsLayout->addWidget(_previousButton);
    QObject::connect( _previousButton, SIGNAL(clicked()), this, SLOT(previousFolder()) );

    _nextButton = new Button(style()->standardIcon(QStyle::SP_ArrowForward), QString(), _buttonsWidget);
    _nextButton->setFixedSize(buttonSize);
    _nextButton->setIconSize(buttonIconSize);
    _nextButton->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Go forward in the directory history."), NATRON_NAMESPACE::WhiteSpaceNormal) );
    _buttonsLayout->addWidget(_nextButton);
    QObject::connect( _nextButton, SIGNAL(clicked()), this, SLOT(nextFolder()) );

    _upButton = new Button(style()->standardIcon(QStyle::SP_ArrowUp), QString(), _buttonsWidget);
    _upButton->setIconSize(buttonIconSize);
    _upButton->setFixedSize(buttonSize);
    _upButton->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Go to the parent directory."), NATRON_NAMESPACE::WhiteSpaceNormal) );
    _buttonsLayout->addWidget(_upButton);
    QObject::connect( _upButton, SIGNAL(clicked()), this, SLOT(parentFolder()) );

    _createDirButton = new Button(style()->standardIcon(QStyle::SP_FileDialogNewFolder), QString(), _buttonsWidget);
    _createDirButton->setIconSize(buttonIconSize);
    _createDirButton->setFixedSize(buttonSize);
    _createDirButton->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Create a new directory here."), NATRON_NAMESPACE::WhiteSpaceNormal) );
    _buttonsLayout->addWidget(_createDirButton);
    QObject::connect( _createDirButton, SIGNAL(clicked()), this, SLOT(createDir()) );

    _mainLayout->addWidget(_buttonsWidget);

    _centerArea = new QWidget(this);
    _centerAreaLayout = new QHBoxLayout(_centerArea);
    _centerAreaLayout->setContentsMargins(0, 0, 0, 0);

    _centerSplitter = new QSplitter(_centerArea);
    _centerSplitter->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    _favoriteWidget = new QWidget(this);
    _favoriteLayout = new QVBoxLayout(_favoriteWidget);
    _favoriteWidget->setLayout(_favoriteLayout);
    _favoriteView = new FavoriteView(_gui, this);
    _favoriteView->setFocusPolicy(Qt::NoFocus);
    QObject::connect( _favoriteView, SIGNAL(urlRequested(QUrl)), this, SLOT(seekUrl(QUrl)) );
    _favoriteLayout->setSpacing(0);
    _favoriteLayout->setContentsMargins(0, 0, 0, 0);
    _favoriteLayout->addWidget(_favoriteView);

    _favoriteButtonsWidget = new QWidget(_favoriteView);
    _favoriteButtonsLayout = new QHBoxLayout(_favoriteButtonsWidget);
    _favoriteButtonsLayout->setContentsMargins(0, 0, 0, 0);
    _favoriteButtonsWidget->setLayout(_favoriteButtonsLayout);

    _addFavoriteButton = new Button(QString::fromUtf8(" + "), this);
    _addFavoriteButton->setMaximumSize(20, 20);
    _addFavoriteButton->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Add the current directory to the favorites list."), NATRON_NAMESPACE::WhiteSpaceNormal) );
    _favoriteButtonsLayout->addWidget(_addFavoriteButton);
    QObject::connect( _addFavoriteButton, SIGNAL(clicked()), this, SLOT(addFavorite()) );

    _removeFavoriteButton = new Button(QString::fromUtf8(" - "), this);
    _removeFavoriteButton->setMaximumSize(20, 20);
    _removeFavoriteButton->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Remove the selected directory from the favorites list."), NATRON_NAMESPACE::WhiteSpaceNormal) );
    _favoriteButtonsLayout->addWidget(_removeFavoriteButton);
    QObject::connect( _removeFavoriteButton, SIGNAL(clicked()), _favoriteView, SLOT(removeEntry()) );

    _favoriteButtonsLayout->addStretch();

    _favoriteLayout->addWidget(_favoriteButtonsWidget);


    _centerSplitter->addWidget(_favoriteWidget);


    _selectionWidget = new QWidget(this);
    _selectionLayout = new QHBoxLayout(_selectionWidget);
    _selectionLayout->setContentsMargins(0, 0, 0, 0);
    _selectionWidget->setLayout(_selectionLayout);

    _relativeLabel = new Label(tr("Relative to:"), _selectionWidget);
    _selectionLayout->addWidget(_relativeLabel);

    _relativeChoice = new ComboBox(_selectionWidget);
    QObject::connect( _relativeChoice, SIGNAL(currentIndexChanged(int)), this, SLOT(onRelativeChoiceChanged(int)) );
    _relativeChoice->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("This controls how the selected file path is referred to. It can be either Absolute, or relative to one of the project paths. Note that the [Project] path exists only once the project is saved, so it is best to save an empty project before opening any external file."), NATRON_NAMESPACE::WhiteSpaceNormal) );
    _selectionLayout->addWidget(_relativeChoice);
    _relativeChoice->addItem( tr("Absolute") );
    std::map<std::string, std::string> projectPaths;
    gui->getApp()->getProject()->getEnvironmentVariables(projectPaths);
    int i = 1;
    for (std::map<std::string, std::string>::iterator it = projectPaths.begin(); it != projectPaths.end(); ++it) {
        std::string varName = '[' + it->first + ']';
        // [Project], or a path defined through it, has no value until the project is saved (see the tooltip)
        if ( gui->getApp()->getProject()->usesUnsetProjectPath(varName) ) {
            continue;
        }
        _relativeChoice->addItem( QString::fromUtf8( varName.c_str() ) );
        if ( allowRelativePaths && !currentDirectory.compare(0, varName.size(), varName) ) {
            _relativeChoice->setCurrentIndex_no_emit(i);
        }
        ++i;
    }
    if (!allowRelativePaths) {
        _relativeLabel->hide();
        _relativeChoice->hide();
    }

    _sequenceButton = new ComboBox(_selectionWidget);
    _sequenceButton->addItem( tr("Sequence:") );
    _sequenceButton->addItem( tr("File:") );
    _sequenceButton->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Control whether to select a file sequence or a single file."), NATRON_NAMESPACE::WhiteSpaceNormal) );


    if (isSequenceDialog) {
        _sequenceButton->setCurrentIndex(0);
    } else {
        _sequenceButton->setCurrentIndex(1);
    }
    QObject::connect( _sequenceButton, SIGNAL(currentIndexChanged(int)), this, SLOT(sequenceComboBoxSlot(int)) );
    _selectionLayout->addWidget(_sequenceButton);

    if ( !isSequenceDialog || (_dialogMode == eFileDialogModeDir) ) {
        _sequenceButton->setVisible(false);
    }

    _view =  new SequenceDialogView(this);

    _model.reset( new FileSystemModel() );
    _model->initialize(this);

    _model->setSequenceModeEnabled(isSequenceDialog ? true : false);

    _view->setModel( _model.get() );
    _view->setItemDelegate( _itemDelegate.get() );

    QObject::connect( _model.get(), SIGNAL(directoryLoaded(QString)), this, SLOT(updateView(QString)) );
    QObject::connect( _view, SIGNAL(doubleClicked(QModelIndex)), this, SLOT(doubleClickOpen(QModelIndex)) );

    _centerSplitter->addWidget(_view);

    _centerAreaLayout->addWidget(_centerSplitter);

    if ( (mode == eFileDialogModeOpen) && isSequenceDialog ) {
        QPixmap pixPreviewButtonEnabled, pixPreviewButtonDisabled;
        appPTR->getIcon(NATRON_PIXMAP_PLAYER_PLAY_ENABLED, &pixPreviewButtonEnabled);
        appPTR->getIcon(NATRON_PIXMAP_PLAYER_PLAY_DISABLED, &pixPreviewButtonDisabled);
        QIcon icPreview;
        icPreview.addPixmap(pixPreviewButtonEnabled, QIcon::Normal, QIcon::On);
        icPreview.addPixmap(pixPreviewButtonDisabled, QIcon::Normal, QIcon::Off);
        _togglePreviewButton = new Button(icPreview, QString(), _centerArea);
        _togglePreviewButton->setIconSize(buttonIconSize);
        QObject::connect( _togglePreviewButton, SIGNAL(clicked(bool)), this, SLOT(onTogglePreviewButtonClicked(bool)) );
        _togglePreviewButton->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
        _togglePreviewButton->setCheckable(true);
        _togglePreviewButton->setChecked(false);
        _centerAreaLayout->addWidget(_togglePreviewButton);
        assert(gui);
        _preview = gui->getApp()->getPreviewProvider();
        _wasAutosetProjectFormatEnabled = gui->getApp()->getProject()->isAutoSetProjectFormatEnabled();
    }

    _mainLayout->addWidget(_centerArea);


    _selectionLineEdit = new FileDialogLineEdit(_selectionWidget);
    _selectionLineEdit->setObjectName( QString::fromUtf8("fileNameLineEdit") ); // for the GUI tests
    _selectionLayout->addWidget(_selectionLineEdit);

    if (_dialogMode == eFileDialogModeSave) {
        _fileExtensionCombo = new ComboBox(_selectionWidget);
        for (int i = 0; i < _filters.size(); ++i) {
            _fileExtensionCombo->addItem( _filters[i] );
        }
        _selectionLayout->addWidget(_fileExtensionCombo);
        QObject::connect( _fileExtensionCombo, SIGNAL(currentIndexChanged(int)), this, SLOT(onFileExtensionComboChanged(int)) );
        if (isSequenceDialog) {
            int idx = _fileExtensionCombo->itemIndex( QString::fromUtf8("exr") );
            if (idx >= 0) {
                _fileExtensionCombo->setCurrentIndex(idx);
            }
        }
    }

    _mainLayout->addWidget(_selectionWidget);

    /*creating filter zone*/
    _filterLineWidget = new QWidget(this);
    _filterLineLayout = new QHBoxLayout(_filterLineWidget);
    _filterLineLayout->setContentsMargins(0, 0, 0, 0);
    _filterLineWidget->setLayout(_filterLineLayout);

    _filterLabel = new Label(tr("Filter:"), _filterLineWidget);
    _filterLineLayout->addWidget(_filterLabel);

    _filterWidget = new QWidget(_filterLineWidget);
    _filterLayout = new QHBoxLayout(_filterWidget);
    _filterWidget->setLayout(_filterLayout);
    _filterLayout->setContentsMargins(0, 0, 0, 0);
    _filterLayout->setSpacing(0);

    if (_dialogMode != eFileDialogModeDir) {
        _filterLineEdit = new FileDialogLineEdit(_filterWidget);
        _filterLayout->addWidget(_filterLineEdit);
        QSize buttonSize( 15, _filterLineEdit->sizeHint().height() );
        QPixmap pixDropDown;
        appPTR->getIcon(NATRON_PIXMAP_COMBOBOX, &pixDropDown);
        _filterDropDown = new Button(QIcon(pixDropDown), QString(), _filterWidget);
        _filterDropDown->setFixedSize(buttonSize);
        _filterLayout->addWidget(_filterDropDown);
        QObject::connect( _filterDropDown, SIGNAL(clicked()), this, SLOT(showFilterMenu()) );
        QObject::connect( _filterLineEdit, SIGNAL(textEdited(QString)), this, SLOT(applyFilter(QString)) );
    } else {
        _filterLineLayout->addStretch();
    }


    _filterLineLayout->addWidget(_filterWidget);

    if ( (mode == SequenceFileDialog::eFileDialogModeOpen) || (mode == SequenceFileDialog::eFileDialogModeDir) ) {
        _openButton = new Button(tr("Open"), _filterLineWidget);
    } else {
        _openButton = new Button(tr("Save"), _filterLineWidget);
    }
    _openButton->setFocusPolicy(Qt::TabFocus);
    _filterLineLayout->addWidget(_openButton);

    if (_dialogMode != eFileDialogModeDir) {
        QObject::connect( _openButton, SIGNAL(clicked()), this, SLOT(openSelectedFiles()) );
    } else {
        QObject::connect( _openButton, SIGNAL(clicked()), this, SLOT(selectDirectory()) );
    }

    _cancelButton = new Button(tr("Cancel"), _filterLineWidget);
    _filterLineLayout->addWidget(_cancelButton);
    QObject::connect( _cancelButton, SIGNAL(clicked()), this, SLOT(cancelSlot()) );

    _mainLayout->addWidget(_filterLineWidget);

    resize( TO_DPIX(900), TO_DPIY(400) );

    std::vector<QUrl> initialBookmarks;
    initialBookmarks.push_back( QUrl::fromLocalFile( QDir::homePath() ) );
#ifndef __NATRON_WIN32__
    initialBookmarks.push_back( QUrl::fromLocalFile( QLatin1String("/") ) );
#else
    initialBookmarks.push_back( QUrl::fromLocalFile( QLatin1String("") ) );
#endif

    _favoriteView->setModelAndUrls(_favoriteViewModel.get(), initialBookmarks);


    QItemSelectionModel *selectionModel = _view->selectionModel();
    QObject::connect( selectionModel, SIGNAL(selectionChanged(QItemSelection,QItemSelection)), this, SLOT(onSelectionChanged()) );
    QObject::connect( _selectionLineEdit, SIGNAL(textChanged(QString)), this, SLOT(autoCompleteFileName(QString)) );
    if (_dialogMode == eFileDialogModeSave) {
        QObject::connect( _selectionLineEdit, SIGNAL(textEdited(QString)), this, SLOT(onSelectionLineEditing(QString)) );
    }
    QObject::connect( _view, SIGNAL(customContextMenuRequested(QPoint)),
                      this, SLOT(showContextMenu(QPoint)) );
    QObject::connect( _model.get(), SIGNAL(rootPathChanged(QString)),
                      this, SLOT(pathChanged(QString)) );
    QObject::connect( _view->header(), SIGNAL(sortIndicatorChanged(int,Qt::SortOrder)), this,
                      SLOT(onHeaderViewSortIndicatorChanged(int,Qt::SortOrder)) );

    createMenuActions();

    if (_dialogMode == eFileDialogModeOpen) {
        if (isSequenceDialog) {
            setWindowTitle( tr("Open Sequence") );
        } else {
            setWindowTitle( tr("Open File") );
        }
    } else if (_dialogMode == eFileDialogModeSave) {
        if (isSequenceDialog) {
            setWindowTitle( tr("Save Sequence") );
        } else {
            setWindowTitle( tr("Save File") );
        }
    } else {
        setWindowTitle( tr("Select Directory") );
    }
    bool hasRestoredDir = false;
    QList<QUrl> savedBookmarks;
    // With --no-settings, the dialog starts with its default state, as with fresh settings
    if ( !appPTR->getCurrentSettings()->isUsingDefaultSettings() ) {
        NatronQSettings settings;
        restoreState( settings.value( QLatin1String("FileDialog") ).toByteArray(), directoryArgs.empty(), &hasRestoredDir, &savedBookmarks );
    }
    // the project paths are bookmarks also without saved settings, or when they can't be restored
    addBookmarks(savedBookmarks);

    // An empty directory would be the "Computer" level, where a typed file name has no directory to go to (#825)
    if ( !hasRestoredDir && !directoryArgs.empty() ) {
        hasRestoredDir = setDirectory( QString::fromUtf8( directoryArgs.c_str() ) );
    }

    if (!hasRestoredDir) {
        // try to go up until we find a directory that exists or we have reached a drive name.
        // Stopping at the drive name is important because cleanPath() does not guarantee that
        // applying a "/.." to all drive names will return an empty string. (e.g. network shares //somehost/)
        QString dir = QString::fromUtf8( directoryArgs.c_str() );
        //qDebug() << "dir=" << dir;
        while (!dir.isEmpty() && !FileSystemModel::isDriveName(dir) && !hasRestoredDir) {
            dir = FileSystemModel::cleanPath(dir + QString::fromUtf8("/.."));
            if ( isDirectory(dir) ) {
                hasRestoredDir = setDirectory(dir);
                break;
            }
        }
    }

    if (!hasRestoredDir) {
        // No directory given or restored (e.g. fresh settings), or all calls to setDirectory failed:
        // default to the home directory, else to something that can always succeed: the root (#825)
        hasRestoredDir = setDirectory( QDir::homePath() );
    }
    if (!hasRestoredDir) {
        setDirectory( QDir::rootPath() );
    }

    if (!isSequenceDialog) {
        enableSequenceMode(false);
    }
    _selectionLineEdit->setFocus();

    setDefaultFilter();
}

SequenceFileDialog::~SequenceFileDialog()
{
    // here, on the main thread: the listing of a directory holds the model, and would otherwise destroy it
    _model->quitGatherer();
    _model->resetCompletly(false);

    // Scripts and tests (--no-dialogs), a GUI test (Natron --test), or a session with the default
    // settings (--no-settings): do not overwrite the user's dialog state (as GuiPrivate::saveGuiGeometry())
    if ( appPTR->isDialogsDisabled() || appPTR->isTestMode() || appPTR->getCurrentSettings()->isUsingDefaultSettings() ) {
        return;
    }
    NatronQSettings settings;

    settings.setValue( QLatin1String("FileDialog"), saveState() );
}

void
FileDialogLineEdit::keyPressEvent(QKeyEvent* e)
{
    ///Ignore these keypress so that the view gets the key_up/down
    if ( (e->key() == Qt::Key_Down) || (e->key() == Qt::Key_Up) ) {
        e->ignore();
    } else {
        LineEdit::keyPressEvent(e);
    }
}

void
SequenceFileDialog::onFileExtensionComboChanged(int index)
{
    setFileExtensionOnLineEdit( _fileExtensionCombo->itemText(index) );
}

QByteArray
SequenceFileDialog::saveState() const
{
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);

    QList<QUrl> urls;
    std::vector<QUrl> stdUrls = _favoriteView->urls();
    for (unsigned int i = 0; i < stdUrls.size(); ++i) {
        urls.push_back(stdUrls[i]);
    }
    stream << _centerSplitter->saveState();
    stream << urls;
    stream << history();
    stream << currentDirectory().path();
    stream << _view->header()->saveState();
    stream << _relativeChoice->itemText( _relativeChoice->activeIndex() );
    stream << _sequenceButton->activeIndex();

    return data;
}

bool
SequenceFileDialog::restoreState(const QByteArray & state,
                                 bool restoreDirectory,
                                 bool* directoryRestored,
                                 QList<QUrl>* savedBookmarks)
{
    QByteArray sd = state;
    QDataStream stream(&sd, QIODevice::ReadOnly);

    *directoryRestored = false;
    if ( stream.atEnd() ) {
        return false;
    }
    QByteArray splitterState;
    QByteArray headerData;
    QList<QUrl> bookmarks;
    QStringList history;
    QString currentDirectory;
    QString relativeChoice;
    int sequenceMode_i;
    stream >> splitterState
           >> bookmarks
           >> history
           >> currentDirectory
           >> headerData
           >> relativeChoice
           >> sequenceMode_i;
    if ( !_centerSplitter->restoreState(splitterState) ) {
        return false;
    }
    QList<int> list = _centerSplitter->sizes();
    if ( (list.count() >= 2) && (list.at(0) == 0) && (list.at(1) == 0) ) {
        for (int i = 0; i < list.count(); ++i) {
            list[i] = _centerSplitter->widget(i)->sizeHint().width();
        }
        _centerSplitter->setSizes(list);
    }


    for (int i = 0; i < _relativeChoice->count(); ++i) {
        if (_relativeChoice->itemText(i) == relativeChoice) {
            _relativeChoice->setCurrentIndex(i);
            break;
        }
    }

    _sequenceButton->setCurrentIndex(sequenceMode_i);

    *savedBookmarks = bookmarks;
    while (history.count() > 5) {
        history.pop_front();
    }
    setHistory(history);
    QHeaderView *headerView = _view->header();
    if ( !headerView->restoreState(headerData) ) {
        return false;
    }
    if (restoreDirectory) {
        *directoryRestored = setDirectory(currentDirectory);
    }

    QList<QAction*> actions = headerView->actions();
    QAbstractItemModel *abstractModel = _model.get();
    int total = qMin(abstractModel->columnCount( QModelIndex() ), actions.count() + 1);
    for (int i = 1; i < total; ++i) {
        actions.at(i - 1)->setChecked( !headerView->isSectionHidden(i) );
    }

    return true;
} // restoreState

void
SequenceFileDialog::addBookmarks(const QList<QUrl>& savedBookmarks)
{
    // the project paths, expanded (a path may be defined through another one, #3123); not [Project], or a path
    // defined through it, until the project is saved, as in "Relative to"
    std::map<std::string, std::string> folders;
    _gui->getApp()->getProject()->getProjectPathFolders(folders);

    std::vector<QUrl> stdBookMarks;
    std::set<QString> stdBookMarkUrlPaths;
    QStringList expandedVars;
    for (std::map<std::string, std::string>::const_iterator it = folders.begin(); it != folders.end(); ++it) {
        if ( (it->first != NATRON_OCIO_ENV_VAR_NAME) && !it->second.empty() ) {
            QString var( QString::fromUtf8( it->second.c_str() ) );
            expandedVars.push_back(var);
            QUrl url = QUrl::fromLocalFile(var);
            if ( isDirectory(var) ) {
                stdBookMarks.push_back(url);
                stdBookMarkUrlPaths.emplace(bookmarkToUrlPath(url));
            }
        }
    }

    // Add bookmarks to paths that are not already covered by the environment variables.
    for (int i = 0; i < savedBookmarks.count(); ++i) {
        const QString urlPath = bookmarkToUrlPath(savedBookmarks[i]);
        if (!urlPath.isEmpty() &&
            stdBookMarkUrlPaths.find(urlPath) == stdBookMarkUrlPaths.end() &&
            isDirectory(urlPath)) {
            stdBookMarks.push_back(savedBookmarks[i]);
            stdBookMarkUrlPaths.emplace(urlPath);
        }
    }


    if ( !stdBookMarks.empty() ) {
        _favoriteView->addUrls( stdBookMarks, _favoriteView->getNUrls() );
    }
} // addBookmarks

void
SequenceFileDialog::setFileExtensionOnLineEdit(const QString & ext)
{
    assert(_dialogMode == eFileDialogModeSave);

    QString str  = _selectionLineEdit->text();
    if ( str.isEmpty() ) {
        return;
    }

    if ( isDirectory( pathInCurrentDirectory(str) ) ) {
        // a folder, of the directory shown (#1539): name a file in it
        QString text = str;
        StrUtils::ensureLastPathSeparator(text);
        text += tr("Untitled");
        if ( sequenceModeEnabled() ) {
            text.append( QLatin1Char('#') );
        }
        _selectionLineEdit->setText(text + QLatin1Char('.') + ext);

        return;
    } else {
        int pos = str.lastIndexOf( QLatin1Char('.') );
        if (pos == 0) {
            // Do not modify filenames that start with a period.
            return;
        } else if (pos != -1) {
            if ( str.at(pos - 1) == QLatin1Char('#') ) {
                --pos;
            }
            str = str.left(pos);
        }
        if ( sequenceModeEnabled() ) {
            //find out if there's already a # character
            std::string unpathed = str.toStdString();
            SequenceParsing::removePath(unpathed);
            pos = unpathed.find_first_of('#');
            if ( (size_t)pos == std::string::npos ) {
                str.append( QLatin1Char('#') );
            }
        }
        str.append( QLatin1Char('.') );
        str.append(ext);
        _selectionLineEdit->setText(str);
    }
}

void
SequenceFileDialog::sequenceComboBoxSlot(int index)
{
    if (index == 1) {
        enableSequenceMode(false);
    } else {
        enableSequenceMode(true);
    }
}

void
SequenceFileDialog::showContextMenu(const QPoint & position)
{
    Menu menu(_view);

    menu.addAction(_showHiddenAction);
    if ( _createDirButton->isVisible() ) {
        _newFolderAction->setEnabled( _createDirButton->isEnabled() );
        menu.addAction(_newFolderAction);
    }
    menu.exec( _view->viewport()->mapToGlobal(position) );
}

void
SequenceFileDialog::createMenuActions()
{
    QAction *goHomeAction =  new QAction(this);

    goHomeAction->setShortcut(Qt::CTRL | Qt::SHIFT | Qt::Key_H);
    QObject::connect( goHomeAction, SIGNAL(triggered()), this, SLOT(goHome()) );
    addAction(goHomeAction);


    QAction *goToParent =  new QAction(this);
    goToParent->setShortcut(Qt::CTRL | Qt::Key_Up);
    QObject::connect( goToParent, SIGNAL(triggered()), this, SLOT(parentFolder()) );
    addAction(goToParent);

    _showHiddenAction = new QAction(this);
    _showHiddenAction->setCheckable(true);
    _showHiddenAction->setText( tr("Show hidden files") );
    QObject::connect( _showHiddenAction, SIGNAL(triggered()), this, SLOT(showHidden()) );

    _newFolderAction = new QAction(this);
    _newFolderAction->setText( tr("New folder") );
    QObject::connect( _newFolderAction, SIGNAL(triggered()), this, SLOT(createDir()) );
}

void
SequenceFileDialog::enableSequenceMode(bool b)
{
    _model->setSequenceModeEnabled(b);
}

bool
SequenceFileDialog::getRelativeChoiceProjectPath(std::string& varName,
                                                 std::string& varValue) const
{
    int choice = _relativeChoice->activeIndex();

    if (choice <= 0) {
        return false; //< absolute
    }
    // the item is "[Name]" (the menu leaves out the paths that use an unset [Project])
    const QString item = _relativeChoice->itemText(choice);
    const std::string name = item.mid( 1, item.size() - 2 ).toStdString();
    std::map<std::string, std::string> projectPaths;
    _gui->getApp()->getProject()->getEnvironmentVariables(projectPaths);
    std::map<std::string, std::string>::iterator it = projectPaths.find(name);
    if ( it == projectPaths.end() ) {
        return false;
    }
    varName = it->first;
    // a path defined through another one, such as [Project]/shots, is made relative to the folder it names (#3123)
    varValue = it->second;
    Project::expandVariable(projectPaths, varValue);

    return true;
}

Qt::SortOrder
SequenceFileDialog::sortIndicatorOrder() const
{
    return _view->header()->sortIndicatorOrder();
}

int
SequenceFileDialog::sortIndicatorSection() const
{
    return _view->header()->sortIndicatorSection();
}

void
SequenceFileDialog::onHeaderViewSortIndicatorChanged(int logicalIndex,
                                                     Qt::SortOrder order)
{
    onSortIndicatorChanged(logicalIndex, order);
}

void
SequenceFileDialog::onSortIndicatorChanged(int logicalIndex,
                                           Qt::SortOrder order)
{
    _model->onSortIndicatorChanged(logicalIndex, order);
}

void
SequenceFileDialog::onRelativeChoiceChanged(int /*index*/)
{
    ///Update the line edit text
    std::string text = _selectionLineEdit->text().toStdString();
    std::map<std::string, std::string> env;

    _gui->getApp()->getProject()->getEnvironmentVariables(env);
    Project::expandVariable(env, text);

    proxyAndSetLineEditText( QString::fromUtf8( text.c_str() ) );
}

void
SequenceFileDialog::onSelectionChanged()
{
    QStringList allFiles;
    QModelIndexList indexes = _view->selectionModel()->selectedRows();

    assert(indexes.size() <= 1);
    ///if a parsed sequence exists with the
    if ( indexes.empty() ) {
        return;
    }

    QModelIndex mappedIndex = indexes[0];
    FileSystemItem* item = _model->getFileSystemItem(mappedIndex);
    assert(item);

    ///if the selected item is a directory, just set the line edit accordingly
    QString absolutePath = item->absoluteFilePath();

    proxyAndSetLineEditText(absolutePath);

    if ( !item->isDir() && _dialogMode == eFileDialogModeSave) {
        updateFileExtensionCombo(item->fileExtension());
    }

    ///refrsh preview if any
    if ( _preview && _preview->viewerUI && _preview->viewerUI->isVisible() ) {
        refreshPreviewAfterSelectionChange();
    }
} // onSelectionChanged

void
SequenceFileDialog::updateFileExtensionCombo(const QString& extension) {
    for (int i = 0; i < _fileExtensionCombo->count(); ++i) {
        if (_fileExtensionCombo->itemText(i) == extension) {
            _fileExtensionCombo->setCurrentIndex_no_emit(i);
            break;
        }
    }
}

void
SequenceFileDialog::enterDirectory(const QModelIndex & index)
{
    QString path = index.data(FileSystemModel::FilePathRole).toString();

    if ( path.isEmpty() || _model->isDir(index) ) {
        setDirectory(path);
    }
}

bool
SequenceFileDialog::setDirectory(const QString &directory)
{
    // the file system model needs the real path, not [Project]/folder (#1744)
    QString newDirectory = expandProjectVariables(_gui, directory);

#ifdef __NATRON_WIN32__
    newDirectory = appPTR->mapUNCPathToPathWithDriveLetter(newDirectory);
#endif

    if ( !newDirectory.isEmpty() && !isDirectory(newDirectory) ) {
        return false;
    }

    _view->selectionModel()->clear();
    _view->verticalScrollBar()->setValue(0);
    //we remove .. and . from the given path if exist
    if ( !newDirectory.isEmpty() ) {
        newDirectory = FileSystemModel::cleanPath(newDirectory);
    }

    if ( !directory.isEmpty() && newDirectory.isEmpty() ) {
        return false;
    }


#ifdef __NATRON_WIN32__
    newDirectory = appPTR->mapUNCPathToPathWithDriveLetter(newDirectory);
#endif


    if ( !newDirectory.isEmpty() && !FileSystemModel::startsWithDriveName(newDirectory) ) {
        return false;
    }

    _requestedDir = newDirectory;
    if ( !_model->setRootPath(newDirectory) ) {
        return false;
    }
    _createDirButton->setEnabled(_dialogMode != eFileDialogModeOpen);
    if ( !newDirectory.isEmpty() ) {
        StrUtils::ensureLastPathSeparator(newDirectory);
    }

    _selectionLineEdit->blockSignals(true);

    if ( (_dialogMode == eFileDialogModeOpen) || (_dialogMode == eFileDialogModeDir) ) {
        proxyAndSetLineEditText(newDirectory);
    } else {
        ///find out if there's already a filename typed by the user
        ///and append it to the new path
        std::string unpathed = _selectionLineEdit->text().toStdString();
        SequenceParsing::removePath(unpathed);
        proxyAndSetLineEditText( newDirectory + QString::fromUtf8( unpathed.c_str() ) );
    }

    _selectionLineEdit->blockSignals(false);

    updateView(newDirectory);

    return true;
} // SequenceFileDialog::setDirectory

void
SequenceFileDialog::proxyAndSetLineEditText(const QString& text)
{
    std::string stdText = text.toStdString();

    if (_relativePathsAllowed) {
        std::string varName, varPath;
        bool relative = getRelativeChoiceProjectPath(varName, varPath);
        if (relative) {
            Project::makeRelativeToVariable(varName, varPath, stdText);
        }
    }
    _selectionLineEdit->setText( QString::fromUtf8( stdText.c_str() ) );
}

/*This function is called when a directory has successfully been loaded (i.e
   when the filesystem finished to load thoroughly the directory requested)*/
void
SequenceFileDialog::updateView(const QString &directory)
{
    FileSystemItemPtr directoryItem = _model->getFileSystemItem(directory);

    assert(directoryItem);

    QModelIndex index = _model->index( directoryItem.get() );
    /*update the view to show the newly loaded directory*/
    setRootIndex(index);

    /*clearselection*/
    _view->selectionModel()->clear();
}

bool
SequenceFileDialog::sequenceModeEnabled() const
{
    return _model->isSequenceModeEnabled();
}

void
SequenceFileDialog::setRootIndex(const QModelIndex & index)
{
    _view->setRootIndex(index);
    _view->update();
}

SequenceDialogView::SequenceDialogView(SequenceFileDialog* fd)
    : QTreeView(fd), _fd(fd)
{
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setRootIsDecorated(false);
    setItemsExpandable(false);
    setSortingEnabled(true);
    header()->setSortIndicator(0, Qt::AscendingOrder);
    header()->setStretchLastSection(false);
    setTextElideMode(Qt::ElideMiddle);
    setEditTriggers(QAbstractItemView::EditKeyPressed);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragOnly);
    setAttribute(Qt::WA_MacShowFocusRect, 0);
    setAcceptDrops(true);
}

void
SequenceDialogView::paintEvent(QPaintEvent* e)
{
    QTreeView::paintEvent(e);
}

void
SequenceDialogView::keyPressEvent(QKeyEvent* e)
{
    //Since the SequenceFileDialog will send us the events, make sure we do not send it back if it does not gets processed
    QTreeView::keyPressEvent(e);

    if ( (e->key() == Qt::Key_Up) || (e->key() == Qt::Key_Down) ) {
        e->accept();

        return;
    }
}

void
SequenceDialogView::dropEvent(QDropEvent* e)
{
    if ( !e->mimeData()->hasUrls() ) {
        return;
    }

    QStringList filesList;
    QList<QUrl> urls = e->mimeData()->urls();
    QString path;
    if (urls.size() > 0) {
        path = urlToPathString( urls.at(0) );
    }
    if ( !path.isEmpty() ) {
        _fd->setDirectory(path);
    }
}

void
SequenceDialogView::dragEnterEvent(QDragEnterEvent* e)
{
    e->accept();
}

void
SequenceDialogView::dragMoveEvent(QDragMoveEvent* e)
{
    e->accept();
}

void
SequenceDialogView::dragLeaveEvent(QDragLeaveEvent* e)
{
    e->accept();
}

void
SequenceDialogView::resizeEvent(QResizeEvent* e)
{
    expandColumnsToFullWidth( e->size().width() );
    // repaint(); //< seems to make Qt crash on windows
    QTreeView::resizeEvent(e);
}

void
SequenceDialogView::expandColumnsToFullWidth(int w)
{
    setColumnWidth(0, w * 0.65);
    setColumnWidth(1, w * 0.1);
    setColumnWidth(2, w * 0.1);
    setColumnWidth(3, w * 0.15);
}

SequenceItemDelegate::SequenceItemDelegate(SequenceFileDialog* fd)
    : QStyledItemDelegate()
    , _fd(fd)
{
}

void
SequenceItemDelegate::paint(QPainter * painter,
                            const QStyleOptionViewItem &option,
                            const QModelIndex & index) const
{
    assert( index.isValid() );


    // get the proper subrect from the style
    QStyle *style = QApplication::style();
    QRect geom = style->subElementRect(QStyle::SE_ItemViewItemText, &option);
    FileSystemModel* model = _fd->getFileSystemModel();
    QModelIndex nameColumnIndex;
    if (index.column() == FileSystemModel::Name) {
        nameColumnIndex = index;
    } else {
        ///To get the file-path, first retrieve the item in the column 0
        nameColumnIndex = model->index( index.row(), 0, index.parent() );
    }

    if ( !index.isValid() ) {
        return QStyledItemDelegate::paint(painter, option, index);
    }

    FileSystemItem* item = model->getFileSystemItem(nameColumnIndex);
    if (!item) {
        return QStyledItemDelegate::paint(painter, option, index);
    }

    //QFont f(appFont,appFontSize);
    //painter->setFont(f);
    if (option.state & QStyle::State_Selected) {
        painter->fillRect( geom, option.palette.highlight() );
    }

    QRect r;
    QRect textRect( geom.x() + 5, geom.y(), geom.width() - 5, geom.height() );


    if ( (index.column() == FileSystemModel::Type) || (index.column() == FileSystemModel::DateModified) ) {
        ///Draw the item name column
        QString data = index.data().toString();
        if ( data.isEmpty() ) {
            data = QString::fromUtf8("--");
        }
        painter->drawText(textRect, Qt::TextSingleLine, data, &r);

        return;
    }

    bool isDir = item->isDir();

    if (index.column() == FileSystemModel::Size) {
        quint64 size = index.data().toULongLong();
        QString itemSizeText;
        if (!isDir) {
            itemSizeText = printAsRAM(size);
        } else {
            itemSizeText = QString::fromUtf8("--");
        }
        painter->drawText(geom, Qt::TextSingleLine | Qt::AlignRight, itemSizeText, &r);
    } else {
        QString filename = item->getUserFriendlyFilename();
        if (isDir) {
            StrUtils::ensureLastPathSeparator(filename);
        }
        // FIXME: with the default delegate (QStyledItemDelegate), there is a margin
        // of a few more pixels between border and icon, and between icon and text, not with this one

        QRect textRect( geom.x() + 5, geom.y(), geom.width() - 5, geom.height() );
        QFont f = painter->font();
        if (isDir) {
            //change the font to bold
            f.setBold(true);
        } else {
            f.setBold(false);
        }
        painter->setFont(f);
        painter->drawText(textRect, Qt::TextSingleLine, filename, &r);
    }
} // paint

bool
SequenceFileDialog::isDirectory(const QString & name) const
{
    // a typed [Project]/folder is a folder too (#1744)
    return QDir( expandProjectVariables(_gui, name) ).exists();
}

QString
SequenceFileDialog::rootPath() const
{
    return _model->rootPath();
}

QFileSystemModel*
SequenceFileDialog::getFavoriteSystemModel() const
{
    return _favoriteViewModel.get();
}

QFileSystemModel*
SequenceFileDialog::getLookingFileSystemModel() const
{
    return _lookinViewModel.get();
}

QSize
SequenceItemDelegate::sizeHint(const QStyleOptionViewItem & option,
                               const QModelIndex & index) const
{
    if (index.column() != 0) {
        return QStyledItemDelegate::sizeHint(option, index);
    }
    QString str =  index.data(FileSystemModel::FilePathRole).toString();
    QFontMetrics metric(option.font);

    return QSize( metric.horizontalAdvance(str), metric.height() );
}

void
SequenceFileDialog::previousFolder()
{
    if ( !_history.isEmpty() && (_currentHistoryLocation > 0) ) {
        --_currentHistoryLocation;
        QString previousHistory = _history.at(_currentHistoryLocation);
        setDirectory(previousHistory);
    }
}

void
SequenceFileDialog::nextFolder()
{
    if ( !_history.isEmpty() && (_currentHistoryLocation < _history.size() - 1) ) {
        ++_currentHistoryLocation;
        QString nextHistory = _history.at(_currentHistoryLocation);
        setDirectory(nextHistory);
    }
}

void
SequenceFileDialog::parentFolder()
{
    QString newDir;
    QString rootPath = _model->rootPath();

    if ( FileSystemModel::isDriveName(rootPath) ) {
        newDir = QString();
    } else {
        QDir dir(rootPath);
        dir.cdUp();
        newDir = dir.absolutePath();

        if (!FileSystemModel::startsWithDriveName(newDir)) {
            // QDir always provides a trailing slash to drives, but
            // leaves it off for network shares. If the new
            // directory does not start with a drive name anymore
            // assume it just needs a trailing slash appended.
            StrUtils::ensureLastPathSeparator(newDir);
        }

        assert(FileSystemModel::startsWithDriveName(newDir));
    }

    updateUpButton(newDir);

    setDirectory(newDir);
}

void
SequenceFileDialog::showHidden()
{
    QDir::Filters dirFilters = _model->filter();

    if ( _showHiddenAction->isChecked() ) {
        dirFilters |= QDir::Hidden;
    } else {
        dirFilters &= ~QDir::Hidden;
    }
    _model->setFilter(dirFilters);
    // options->setFilter(dirFilters);
    _showHiddenAction->setChecked( (dirFilters & QDir::Hidden) );
}

void
SequenceFileDialog::goHome()
{
    setDirectory( QDir::homePath() );
}

void
SequenceFileDialog::createDir()
{
    _favoriteView->clearSelection();

    NATRON_PYTHON_NAMESPACE::PyModalDialog dialog(_gui);
    dialog.setWindowTitle( tr("New Folder") );
    NATRON_PYTHON_NAMESPACE::StringParamPtr folderName( dialog.createStringParam( QString::fromUtf8("folderName"), QString::fromUtf8("Folder Name") ) );
    dialog.refreshUserParamsGUI();
    if ( dialog.exec() ) {
        QString newFolderString = folderName->getValue();
        if ( !newFolderString.isEmpty() ) {
            QString folderName = newFolderString;
            QString prefix  = currentDirectory().absolutePath();
            StrUtils::ensureLastPathSeparator(prefix);
            if ( QFile::exists(prefix + folderName) ) {
                qlonglong suffix = 2;
                while ( QFile::exists(prefix + folderName) ) {
                    folderName = newFolderString + QString::number(suffix);
                    ++suffix;
                }
            }
            QModelIndex index = _model->mkdir(_view->rootIndex(), folderName);
            if ( !index.isValid() ) {
                return;
            }
            enterDirectory(index);
        }
    }
}


void
SequenceFileDialog::addFavorite()
{
    // add the current directory
    QString newFav = currentDirectory().absolutePath();
    addFavorite(newFav, newFav);
}

void
SequenceFileDialog::addFavorite(const QString & name,
                                const QString & path)
{
    if ( !isDirectory(path) ) {
        return;
    }

    if ( !name.isEmpty() && !path.isEmpty() ) {
        std::vector<QUrl> list;
        list.push_back( QUrl::fromLocalFile(path) );
        _favoriteView->addUrls(list, -1);
    }
}

void
SequenceFileDialog::selectDirectory()
{
    const QString dir = pathInCurrentDirectory( _selectionLineEdit->text() );

    if ( isDirectory(dir) ) {
        setDirectory(dir);
        QDialog::accept();
    }
}

void
SequenceFileDialog::openSelectedFiles()
{
    QString str = _selectionLineEdit->text();
    // A typed folder name is a folder of the directory shown, not of the working directory (#1534, #1539)
    const QString typedPath = pathInCurrentDirectory(str);

    if (_dialogMode != eFileDialogModeDir) {
        if ( !isDirectory(typedPath) ) {
            if (_dialogMode == eFileDialogModeOpen) {
                std::string pattern = selectedFiles();
                if ( !pattern.empty() && !refuseUnsetProjectPath(pattern) ) {
                    teardownPreview();
                    QDialog::accept();
                }
            } else {
                // Append the selected extension unless the name already has it or another one of the
                // filters, e.g. "comp.v003" -> "comp.v003.ntp", so that the check below sees the file
                // that the caller writes (Save Project and Export layout append it otherwise) (#825)
                {
                    const QString name = removeFrameRange(str);
                    const QString withExt = FileSystemModel::addFileExtension(name, _fileExtensionCombo->getCurrentIndexText(), _filters);
                    if (withExt != name) {
                        str = withExt;
                        _selectionLineEdit->blockSignals(true);
                        _selectionLineEdit->setText(str);
                        _selectionLineEdit->blockSignals(false);
                    }
                }

                // Check the file that filesToSave() returns, i.e. what the caller writes, with the
                // project variables (e.g. [Project]) expanded (#825)
                std::string toSave = filesToSave();
                if ( refuseUnsetProjectPath(toSave) ) {
                    return;
                }
                {
                    std::map<std::string, std::string> envVars;
                    _gui->getApp()->getProject()->getEnvironmentVariables(envVars);
                    Project::expandVariable(envVars, toSave);
                }
                SequenceParsing::SequenceFromPattern sequence;
                FileSystemModel::filesListFromPattern(toSave, &sequence);
                if (sequence.size() > 0) {
                    QString text;
                    if (sequence.size() == 1) {
                        std::map<int, std::string> & views = sequence.begin()->second;
                        assert( !views.empty() );

                        text = tr("The file %1 already exists.\nWould you like to replace it?").arg( QString::fromUtf8( views.begin()->second.c_str() ) );
                    } else {
                        text = tr("The sequence %1 already exists.\nWould you like to replace it?").arg( QString::fromUtf8( toSave.c_str() ) );
                    }

                    QMessageBox ques(QMessageBox::Question, tr("Existing file"), text, QMessageBox::Yes | QMessageBox::No,
                                     this, Qt::Dialog | Qt::MSWindowsFixedSizeDialogHint | Qt::WindowStaysOnTopHint);
                    Gui::setQMessageBoxAppropriateFont(&ques);
                    GuiTest::setMessageBoxTitle( &ques, tr("Existing file") );
                    ques.setDefaultButton(QMessageBox::Yes);
                    ques.setWindowFlags(ques.windowFlags() | Qt::WindowStaysOnTopHint);
                    QMessageBox::StandardButton ret = QMessageBox::No;
                    if ( GuiApplicationManager::execModalDialog(&ques) ) {
                        ret = ques.standardButton( ques.clickedButton() );
                    }


                    if (ret != QMessageBox::Yes) {
                        return;
                    }
                }
                QDialog::accept();
            }
        } else {
            enterTypedDirectory(typedPath);
        }
    } else {
        if ( isDirectory(typedPath) ) {
            _selectionLineEdit->setText(str);
            setDirectory(typedPath);
        }
    }
} // openSelectedFiles

bool
SequenceFileDialog::refuseUnsetProjectPath(const std::string& path)
{
    if ( !_relativePathsAllowed || !_gui->getApp()->getProject()->usesUnsetProjectPath(path) ) {
        return false;
    }
    // ("Relative to" doesn't offer the paths that use an unset [Project]: the path was typed)
    QString message = Project::unsetProjectPathMessage(path);
    Dialogs::errorDialog( tr("File Path").toStdString(), message.toStdString() );

    return true;
}

void
SequenceFileDialog::enterTypedDirectory(const QString& directory)
{
    // The typed text is the folder's name, not a file name that setDirectory() keeps in Save mode (#1534)
    _selectionLineEdit->blockSignals(true);
    _selectionLineEdit->clear();
    _selectionLineEdit->blockSignals(false);
    setDirectory(directory);
}

void
SequenceFileDialog::cancelSlot()
{
    teardownPreview();
    reject();
}

void
SequenceFileDialog::keyPressEvent(QKeyEvent* e)
{
    if ( (e->key() == Qt::Key_Return) || (e->key() == Qt::Key_Enter) ) {
        const QString typedPath = pathInCurrentDirectory( _selectionLineEdit->text() );
        if ( !isDirectory(typedPath) ) {
            if (_dialogMode != eFileDialogModeDir) {
                openSelectedFiles();
            } else {
                QDialog::accept();
            }
        } else {
            enterTypedDirectory(typedPath);
        }

        return;
    } else if ( (e->key() == Qt::Key_Up) || (e->key() == Qt::Key_Down) ) {
        QKeyEvent ev( QEvent::KeyPress, e->key(), e->modifiers() ); // notify() doesn't take it
        qApp->notify(_view, &ev);
        e->accept();

        return;
    }
    QDialog::keyPressEvent(e);
}

void
SequenceFileDialog::resizeEvent(QResizeEvent* e)
{
    QDialog::resizeEvent(e);
}

QStringList
SequenceFileDialog::typedFiles() const
{
    QStringList files;
    QString editText = _selectionLineEdit->text();

    if ( !editText.contains( QLatin1Char('"') ) ) {
#ifdef Q_OS_UNIX
        const QString prefix = currentDirectory().absolutePath() + QDir::separator();
        if ( QFile::exists(prefix + editText) ) {
            files << editText;
        } else {
            files << AppManager::qt_tildeExpansion(editText);
        }
#else
        files << editText;
#endif
    } else {
        // " is used to separate files like so: "file1" "file2" "file3" ...
        // ### need escape character for filenames with quotes (")
        QStringList tokens = editText.split( QLatin1Char('\"') );
        for (int i = 0; i < tokens.size(); ++i) {
            if ( (i % 2) == 0 ) {
                continue; // Every even token is a separator
            }
#ifdef Q_OS_UNIX
            const QString token = tokens.at(i);
            const QString prefix = currentDirectory().absolutePath() + QDir::separator();
            if ( QFile::exists(prefix + token) ) {
                files << token;
            } else {
                files << AppManager::qt_tildeExpansion(token);
            }
#else
            files << toInternal( tokens.at(i) );
#endif
        }
    }

    return files;
}

void
SequenceFileDialog::autoCompleteFileName(const QString & text)
{
    if ( text.startsWith( QLatin1String("//") ) || text.startsWith( QLatin1Char('\\') ) ) {
        _view->selectionModel()->clearSelection();

        return;
    }
    QStringList multipleFiles = typedFiles();
    if (multipleFiles.count() > 0) {
        QModelIndexList oldFiles = _view->selectionModel()->selectedRows();
        QModelIndexList newFiles;
        for (int i = 0; i < multipleFiles.count(); ++i) {
            QModelIndex idx = _model->index( multipleFiles.at(i) );
            if ( oldFiles.contains(idx) ) {
                oldFiles.removeAll(idx);
            } else {
                newFiles.append(idx);
            }
        }

        _view->selectionModel()->blockSignals(true);

        if ( _selectionLineEdit->hasFocus() ) {
            for (int i = 0; i < oldFiles.count(); ++i) {
                _view->selectionModel()->select(oldFiles.at(i), QItemSelectionModel::Toggle | QItemSelectionModel::Rows);
            }
        }

        for (int i = 0; i < newFiles.count(); ++i) {
            select( newFiles.at(i) );
        }
        _view->selectionModel()->blockSignals(false);
    }
}

void
SequenceFileDialog::onLookingComboboxChanged(const QString & /*path*/)
{
    QModelIndex index = _lookInCombobox->model()->index( _lookInCombobox->currentIndex(),
                                                         _lookInCombobox->modelColumn(),
                                                         _lookInCombobox->rootModelIndex() );

    if ( !index.isValid() ) {
        return;
    }

    QUrl url = index.data(UrlModel::UrlRole).toUrl();
    setDirectory(urlToPathString(url));
}

QString
SequenceFileDialog::getEnvironmentVariable(const QString &string)
{
#ifdef Q_OS_UNIX
    if ( (string.size() > 1) && string.startsWith( QLatin1Char('$') ) ) {
        return QString::fromLocal8Bit( getenv( string.mid(1).toStdString().c_str() ) );
    }
#else
    if ( (string.size() > 2) && string.startsWith( QLatin1Char('%') ) && string.endsWith( QLatin1Char('%') ) ) {
        // (from the wide environment: a path with a character that is not ASCII, e.g. %USERPROFILE%, keeps it)
        return qEnvironmentVariable( string.mid(1, string.size() - 2).toStdString().c_str() );
    }
#endif

    return string;
}

void
SequenceFileDialog::pathChanged(const QString &newPath)
{
    updateUpButton(newPath);

    _favoriteView->selectUrl( QUrl::fromLocalFile(newPath) );
    setHistory( _lookInCombobox->history() );

    const QString nativeNewPath = QDir::toNativeSeparators(newPath);
    if ( (_currentHistoryLocation < 0) || ( _history.value(_currentHistoryLocation) != nativeNewPath ) ) {
        while ( _currentHistoryLocation >= 0 && _currentHistoryLocation + 1 < _history.count() ) {
            _history.removeLast();
        }
        _history.append( nativeNewPath );
        ++_currentHistoryLocation;
    }
    _nextButton->setEnabled(_history.size() - _currentHistoryLocation > 1);
    _previousButton->setEnabled(_currentHistoryLocation > 0);
}

void
SequenceFileDialog::updateUpButton(const QString &newPath) {
    if (newPath.isEmpty()) {
        _upButton->setEnabled(false);
        return;
    }

#ifndef __NATRON_WIN32__
    // On non-Windows platforms the up button should be disabled for the rootPath (i.e. "/").
    // On Windows we don't want to stop here because the rootPath is typically "C:/" and
    // we want to be able to "go up one more" so that the drives and network shares can
    // be seen.
    if (newPath == QDir::rootPath()) {
        _upButton->setEnabled(false);
        return;
    }
#endif

    _upButton->setEnabled(true);
}

void
SequenceFileDialog::setHistory(const QStringList &paths)
{
    _lookInCombobox->setHistory(paths);
}

QStringList
SequenceFileDialog::history() const
{
    QStringList currentHistory = _lookInCombobox->history();
    //On windows the popup display the "C:\", convert to nativeSeparators
    QString newHistory = QDir::toNativeSeparators( _view->rootIndex().data(FileSystemModel::FilePathRole).toString() );

    if ( !currentHistory.contains(newHistory) ) {
        currentHistory << newHistory;
    }

    return currentHistory;
}

std::string
SequenceFileDialog::selectedFiles()
{
    QModelIndexList indexes = _view->selectionModel()->selectedRows();

    if (indexes.count() > 1) {
        return std::string();
    }


    std::string selection;
    bool remapSelection = false;

    if (indexes.count() == 1) {
        FileSystemItem* item = _model->getFileSystemItem(indexes[0]);

        if (!item) {
            return selection;
        }
        SequenceParsing::SequenceFromFilesPtr sequence = item->getSequence();
        if (sequence) {
            selection = sequence->generateValidSequencePattern();
        } else {
            selection = item->absoluteFilePath().toStdString();
        }
        remapSelection = true;
    } else {
        // If nothing is selected, pick whatever the line edit tells us, in the directory shown, not in the
        // working directory of the process (#1534)
        selection = absoluteFilePathInCurrentDirectory( _selectionLineEdit->text() ).toStdString();
    }


    if (remapSelection && _relativePathsAllowed) {
        std::string varName, varPath;
        bool relative = getRelativeChoiceProjectPath(varName, varPath);
        if (relative) {
            Project::makeRelativeToVariable(varName, varPath, selection);
        }
    }

#ifdef __NATRON_WIN32__
    if (appPTR->getCurrentSettings()->isDriveLetterToUNCPathConversionEnabled()) {
        QString ret = FileSystemModel::mapPathWithDriveLetterToPathWithNetworkShareName( QString::fromUtf8( selection.c_str() ) );
        selection = ret.toStdString();
    }
#endif
    return selection;
}

void
SequenceFileDialog::addSelectionLineWidget(QWidget* widget)
{
    widget->setParent(_selectionWidget);
    _selectionLayout->addWidget(widget);
}

std::string
SequenceFileDialog::filesToSave()
{
    assert(_dialogMode == eFileDialogModeSave);
    // Remove everything after the extension which we might have added on the line edit, then save a bare
    // file name in the directory shown by the dialog, not in the working directory of the process (#825)
    QString ret = absoluteFilePathInCurrentDirectory( removeFrameRange( _selectionLineEdit->text() ) );

#ifdef __NATRON_WIN32__
    if (appPTR->getCurrentSettings()->isDriveLetterToUNCPathConversionEnabled()) {
        ret = FileSystemModel::mapPathWithDriveLetterToPathWithNetworkShareName(ret);
    }
#endif

    return ret.toStdString();
}

QString
SequenceFileDialog::removeFrameRange(const QString& text) const
{
    // Only a sequence can show a frame range: elsewhere "notes.v2 1-3" is a name
    if ( !sequenceModeEnabled() || ( _fileExtensionCombo->getCurrentIndexText() == QString::fromUtf8("*") ) ) {
        return text;
    }

    return FileSystemModel::removeTextAfterExtension(text);
}

QString
SequenceFileDialog::pathInCurrentDirectory(const QString& filePath) const
{
    std::map<std::string, std::string> envVars;
    _gui->getApp()->getProject()->getEnvironmentVariables(envVars);
    QStringList varNames;
    for (std::map<std::string, std::string>::const_iterator it = envVars.begin(); it != envVars.end(); ++it) {
        varNames.push_back( QString::fromUtf8( it->first.c_str() ) );
    }
    // A new project has no [Project] row until it is saved: [Project]/out.exr is still a [Project] path, which
    // refuseUnsetProjectPath() refuses, not a folder named "[Project]" in the directory shown (#1539)
    const QString projectVarName = QString::fromUtf8(NATRON_PROJECT_ENV_VAR_NAME);
    if ( !varNames.contains(projectVarName) ) {
        varNames.push_back(projectVarName);
    }
    // At the "Computer" level (Windows drive list), there is no directory: use the home directory
    const QString directory = _requestedDir.isEmpty() ? QDir::homePath() : _requestedDir;

    return FileSystemModel::absoluteFilePath(directory, filePath, varNames);
}

QString
SequenceFileDialog::absoluteFilePathInCurrentDirectory(const QString& filePath) const
{
    QString ret = pathInCurrentDirectory(filePath);

    if ( (ret == filePath) || !_relativePathsAllowed ) {
        return ret;
    }
    // The name was resolved against the directory: honour the "relative to" choice, as setDirectory() does
    std::string stdRet = ret.toStdString();
    std::string varName, varPath;
    if ( getRelativeChoiceProjectPath(varName, varPath) ) {
        Project::makeRelativeToVariable(varName, varPath, stdRet);
    } else {
        // "Absolute": a bare name in a file parameter (e.g. of a Write node) of a saved project used to
        // go to the project directory, through Project::canonicalizePath(). Keep it portable: store a
        // path inside the project directory as [Project]/...
        std::map<std::string, std::string> envVars;
        _gui->getApp()->getProject()->getEnvironmentVariables(envVars);
        std::map<std::string, std::string>::const_iterator project = envVars.find(NATRON_PROJECT_ENV_VAR_NAME);
        if ( ( project != envVars.end() ) && !project->second.empty() ) {
            QString projectDir = FileSystemModel::cleanPath( QString::fromUtf8( project->second.c_str() ) );
            StrUtils::ensureLastPathSeparator(projectDir);
#ifdef __NATRON_WIN32__
            const Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
            const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
            // a [Project] written with ".." is not compared clean: after a symbolic link, the system reads ".."
            // as the parent of the link's target, which removing it as text doesn't name
            if ( !Project::hasParentFolderName(project->second) && ret.startsWith(projectDir, cs) ) {
                stdRet = std::string("[" NATRON_PROJECT_ENV_VAR_NAME "]/") + ret.mid( projectDir.size() ).toStdString();
            } else {
                // the directory as the dialog gives it, the folder of [Project] as written (or with ".."): compared
                // through their symbolic links
                std::map<std::string, std::string> projectOnly;
                projectOnly[NATRON_PROJECT_ENV_VAR_NAME] = project->second;
                Project::findReplaceVariable(projectOnly, stdRet);
            }
        }
    }

    return QString::fromUtf8( stdRet.c_str() );
}

QDir
SequenceFileDialog::currentDirectory() const
{
    return _requestedDir;
}

std::string
SequenceFileDialog::withoutTrailingSlash(const std::string& path)
{
    const std::size_t n = path.size();

    if ( (n > 1) && (path[n - 1] == '/') && (path[n - 2] != ':') ) {
        return path.substr(0, n - 1);
    }

    return path;
}

std::string
SequenceFileDialog::selectedDirectory() const
{
    std::string path = _requestedDir.toStdString();

    if (_relativePathsAllowed) {
        std::string pathName, pathValue;
        bool relative = getRelativeChoiceProjectPath(pathName, pathValue);
        if (relative) {
            Project::makeRelativeToVariable(pathName, pathValue, path);
        }
    }


#ifdef __NATRON_WIN32__
    if (appPTR->getCurrentSettings()->isDriveLetterToUNCPathConversionEnabled()) {
        QString ret = FileSystemModel::mapPathWithDriveLetterToPathWithNetworkShareName( QString::fromUtf8( path.c_str() ) );
        path = ret.toStdString();
    }
#endif

    return path;
}

QModelIndex
SequenceFileDialog::select(const QModelIndex & index)
{
    if ( index.isValid() && !_view->selectionModel()->isSelected(index) ) {
        _view->selectionModel()->select(index, QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }

    return index;
}

void
SequenceFileDialog::doubleClickOpen(const QModelIndex & /*index*/)
{
    QModelIndexList indexes = _view->selectionModel()->selectedRows();

    for (int i = 0; i < indexes.count(); ++i) {
        QModelIndex sourceIndex = indexes[i];
        if ( _model->isDir(  sourceIndex ) ) {
            _selectionLineEdit->setText( sourceIndex.data(FileSystemModel::FilePathRole).toString() + QLatin1Char('/') );
            break;
        }
    }

    openSelectedFiles();
}

void
SequenceFileDialog::seekUrl(const QUrl & url)
{
    setDirectory(urlToPathString(url));
}

void
SequenceFileDialog::showFilterMenu()
{
    assert( _filterLineEdit->parentWidget() );
    QPoint position( _filterLineEdit->parentWidget()->mapToGlobal( _filterLineEdit->pos() ) );

    position.ry() += _filterLineEdit->height();
    QList<QAction *> actions;

    //QFont font(appFont,appFontSize);
    QFontMetrics fm( font() );

    QStringList filters = _filters;
    if (filters.size() > 1) {
        // make sure the filter with all the extensions and *.* come first if we got multiple filters (for easy access)
        filters.prepend( QString::fromUtf8("*.*") );
        filters.prepend( combinedFilter() );
    } else {
        filters << QString::fromUtf8("*.*");
    }
    filters << QString::fromUtf8("*/") << QString::fromUtf8("*") << QString::fromUtf8(".*");

    for (int i = 0; i < filters.size(); ++i) {
        QString filter = filters[i];
        if ( !filter.contains( QString::fromUtf8("*") ) ) {
            filter.prepend( QString::fromUtf8("*.") );
        }
        // the filter with all the extensions may be very long (e.g. all the formats a Read node can read)
        QAction *filterAction = new QAction(fm.elidedText(filter, Qt::ElideRight, 400), this);
        filterAction->setData(filter);
        QObject::connect( filterAction, SIGNAL(triggered()), this, SLOT(handleFilterSlot()) );
        actions.append(filterAction);
    }

    if (actions.count() > 0) {
        Menu menu(_filterLineEdit);
        //menu.setFont(font);
        menu.addActions(actions);
        //  menu.setFixedSize( _filterLineEdit->width(),menu.sizeHint().height() );
        menu.exec(position);
    }
}

void
SequenceFileDialog::handleFilterSlot()
{
    QAction *action = qobject_cast<QAction*>( sender() );
    if (!action) {
        return;
    }

    QString filter = action->data().toString();
    if ( filter.isEmpty() ) {
        return;
    }

    _filterLineEdit->setText(filter);
    applyFilter(filter);
}

void
SequenceFileDialog::setDefaultFilter()
{
    if (!_filterLineEdit) { // some instances don't use this widget (add dir dialogs)
        return;
    }

    QString filter = QString::fromUtf8("*.*");
    if (_filters.size() == 1) { // only set if we got a single filter (ntp/nl/nps etc)
        filter = QString::fromUtf8("*.%1").arg( _filters.at(0) );
    } else if ( (_filters.size() > 1) && (_dialogMode == eFileDialogModeOpen) ) {
        // several extensions: show the files that have any of them (the filter is a space-separated list of patterns)
        filter = combinedFilter();
    }
    _filterLineEdit->setText(filter);
    applyFilter(filter);
}

QString
SequenceFileDialog::combinedFilter() const
{
    QStringList patterns;

    for (int i = 0; i < _filters.size(); ++i) {
        const QString& f = _filters[i];
        if ( f == QString( QLatin1Char('*') ) ) {
            // any file: FileSystemModel::setRegexpFilters() ignores a "*" pattern, so the other patterns
            // would hide the files that only "*" matches. Use what a single "*" filter gives (setDefaultFilter()).
            return QString::fromUtf8("*.*");
        }
        if ( f.contains( QLatin1Char('*') ) ) {
            patterns << f;
        } else {
            patterns << QString::fromUtf8("*.") + f;
        }
    }

    return patterns.join( QLatin1Char(' ') );
}

void
SequenceFileDialog::applyFilter(QString filter)
{
    _model->setRegexpFilters(filter);
    QString currentDir = _requestedDir;
    setDirectory(currentDir);
}

UrlModel::UrlModel(const std::map<std::string, std::string>& vars,
                   QObject *parent)
    : QStandardItemModel(parent)
    , fileSystemModel(0)
    , envVars(vars)
{
}

bool
UrlModel::setData(const QModelIndex &index,
                  const QVariant &value,
                  int role)
{
    if (value.userType() == QMetaType::QUrl) {
        QUrl url = value.toUrl();
        QModelIndex dirIndex = fileSystemModel->index( urlToPathString(url) );
        QStandardItemModel::setData(index, QDir::toNativeSeparators( fileSystemModel->data(dirIndex, QFileSystemModel::FilePathRole).toString() ), Qt::ToolTipRole);
        //  QStandardItemModel::setData(index, fileSystemModel->data(dirIndex).toString());
        QVariant deco = fileSystemModel->data(dirIndex, Qt::DecorationRole);
        QStandardItemModel::setData(index, deco, Qt::DecorationRole);
        QStandardItemModel::setData(index, url, UrlRole);

        return true;
    }

    return QStandardItemModel::setData(index, value, role);
}

void
UrlModel::setUrl(const QModelIndex &index,
                 const QUrl &url,
                 const QModelIndex &dirIndex)
{
    setData(index, url, UrlRole);
    if ( urlToPathString(url).isEmpty() ) {
        const char* myComputer = "Computer";
        setData(index, tr(myComputer));
        setData(index, tr(myComputer), Qt::DecorationRole);
    } else {
        QString newName = QDir::toNativeSeparators( dirIndex.data(QFileSystemModel::FilePathRole).toString() ); //dirIndex.data().toString();
        QIcon newIcon;
        if ( !dirIndex.isValid() ) {
            newIcon = fileSystemModel->iconProvider()->icon(QFileIconProvider::Folder);
            newName = QFileInfo(urlToPathString(url)).fileName();
            invalidUrls.emplace(url);

            //The bookmark is invalid then we set to false the EnabledRole
            setData(index, false, EnabledRole);
        } else {
            newIcon = qvariant_cast<QIcon>( dirIndex.data(Qt::DecorationRole) );
            //The bookmark is valid then we set to true the EnabledRole
            setData(index, true, EnabledRole);
        }

        // Make sure that we have at least 32x32 images
        // (at the size scaled to the screen, #770)
        const int iconSize = TO_DPIX(NATRON_MEDIUM_BUTTON_ICON_SIZE);
        const QSize size = newIcon.actualSize( QSize(iconSize, iconSize) );
        if (size.width() != iconSize) {
            QPixmap smallPixmap = newIcon.pixmap( QSize(iconSize, iconSize) );
            newIcon.addPixmap( smallPixmap.scaledToWidth(iconSize, Qt::SmoothTransformation) );
        }
        newName = mapPathToDisplayName(newName);

        if (index.data().toString() != newName) {
            setData(index, newName);
        }
        QIcon oldIcon = qvariant_cast<QIcon>( index.data(Qt::DecorationRole) );
        if ( oldIcon.cacheKey() != newIcon.cacheKey() ) {
            setData(index, newIcon, Qt::DecorationRole);
        }
    }
}

void
UrlModel::setUrls(const std::vector<QUrl> &urls)
{
    removeRows( 0, rowCount() );
    invalidUrls.clear();
    watching.clear();
    addUrls(urls, 0);
}

void
UrlModel::addUrls(const std::vector<QUrl> &list,
                  int startRow,
                  bool removeExisting)
{
    if (startRow == -1) {
        startRow = rowCount();
    }
    startRow = qMin( startRow, rowCount() );

    ///Remove already existent URLS
    ///Result is a pair new Url, clean url path
    std::vector<std::pair<QUrl, QString> > realList;
    for (U32 i = 0; i < list.size(); ++i) {
        QUrl url = list[i];
        if ( !url.isValid() || ( url.scheme() != QLatin1String("file") ) ) {
            continue;
        }

        const QString cleanUrlPath = FileSystemModel::cleanPath( urlToPathString(url) );
        QModelIndex idx = fileSystemModel->index(cleanUrlPath);
        if ( !cleanUrlPath.isEmpty() && !fileSystemModel->isDir(idx) ) {
            continue;
        }

        bool found = false;
        int rc = rowCount();
        for (int j = 0; j < rc; ++j) {
            if (urlToPathString(index(j, 0).data(UrlRole).toUrl()) == cleanUrlPath) {
                if (removeExisting) {
                    if (j < startRow) {
                        --startRow;
                    }
                    removeRow(j);
                    ///remove it from watching too
                    for (U32 k = 0; k < watching.size(); ++k) {
                        if (watching[k].second == cleanUrlPath) {
                            watching.erase(watching.begin() + k);
                            break;
                        }
                    }
                } else {
                    found = true;
                }
                break;
            }
        }
        if (!found) {
            // If not found, make sure it is not already in the realList
            for (std::size_t k = 0; k < realList.size(); ++k) {
                if (realList[k].second == cleanUrlPath) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                realList.push_back( std::make_pair(QUrl::fromLocalFile(cleanUrlPath), cleanUrlPath) );
            }
        }
    }
    if ( realList.empty() ) {
        return;
    }

    int rc = rowCount();
    if ( startRow < ( rc + (int)realList.size() ) ) {
        insertRows( startRow, realList.size() );
    }

    int row = startRow;
    for (int i = 0; i < (int)realList.size(); ++i) {
        if ( row >= rowCount() ) {
            insertRow(row);
        }
        QModelIndex idx = fileSystemModel->index(realList[i].second);

        setUrl(index(row, 0), realList[i].first, idx);
        watching.push_back( std::make_pair(idx, realList[i].second) );
        ++row;
    }
} // UrlModel::addUrls

std::vector<QUrl>
UrlModel::urls() const
{
    std::vector<QUrl> list;

    for (int i = 0; i < rowCount(); ++i) {
        list.push_back( data(index(i, 0), UrlRole).toUrl() );
    }

    return list;
}

void
UrlModel::setFileSystemModel(QFileSystemModel *model)
{
    if (model == fileSystemModel) {
        return;
    }
    if (fileSystemModel != 0) {
        disconnect( model, SIGNAL(dataChanged(QModelIndex,QModelIndex)),
                    this, SLOT(dataChanged(QModelIndex,QModelIndex)) );
        disconnect( model, SIGNAL(layoutChanged()),
                    this, SLOT(layoutChanged()) );
        disconnect( model, SIGNAL(rowsRemoved(QModelIndex,int,int)),
                    this, SLOT(layoutChanged()) );
    }
    fileSystemModel = model;
    if (fileSystemModel != 0) {
        connect( model, SIGNAL(dataChanged(QModelIndex,QModelIndex)),
                 this, SLOT(dataChanged(QModelIndex,QModelIndex)) );
        connect( model, SIGNAL(layoutChanged()),
                 this, SLOT(layoutChanged()) );
        connect( model, SIGNAL(rowsRemoved(QModelIndex,int,int)),
                 this, SLOT(layoutChanged()) );
    }
    clear();
    insertColumns(0, 1);
}

void
UrlModel::dataChanged(const QModelIndex &topLeft,
                      const QModelIndex &bottomRight)
{
    QModelIndex parent = topLeft.parent();

    for (int i = 0; i < (int)watching.size(); ++i) {
        QModelIndex index = watching[i].first;
        if ( ( index.row() >= topLeft.row() )
             && ( index.row() <= bottomRight.row() )
             && ( index.column() >= topLeft.column() )
             && ( index.column() <= bottomRight.column() )
             && ( index.parent() == parent) ) {
            changed(watching[i].second);
        }
    }
}

void
UrlModel::layoutChanged()
{
    QStringList paths;

    for (int i = 0; i < (int)watching.size(); ++i) {
        paths.append(watching[i].second);
    }
    watching.clear();
    for (int i = 0; i < paths.count(); ++i) {
        QString path = paths.at(i);
        QModelIndex newIndex = fileSystemModel->index(path);
        watching.push_back( std::pair<QModelIndex, QString>(newIndex, path) );
        if ( newIndex.isValid() ) {
            changed(path);
        }
    }
}

void
UrlModel::changed(const QString &path)
{
    for (int i = 0; i < rowCount(); ++i) {
        const QModelIndex idx = index(i, 0);
        const QUrl url = idx.data(UrlRole).toUrl();
        if (urlToPathString(url) == path) {
            setData(idx, url);
        }
    }
}

void
UrlModel::removeRowIndex(const QModelIndex& index)
{
    QString urlPath = urlToPathString(index.data(UrlRole).toUrl());

    if ( !urlPath.isEmpty() ) {
        removeRow( index.row() );
        for (U32 j = 0; j < watching.size(); ++j) {
            if (watching[j].second == urlPath) {
                watching.erase(watching.begin() + j);
                break;
            }
        }
    }
}

FavoriteItemDelegate::FavoriteItemDelegate()
    : QStyledItemDelegate()
{
}

QString
UrlModel::mapPathToDisplayName(const QString& originalName)
{
    QString str = originalName;

#ifdef __NATRON_WIN32__
    //On Windows strings are stored with backslashes
    str.replace( QLatin1Char('\\'), QLatin1Char('/') );
#endif

    removeTrailingSlash(str);

    for (std::map<std::string, std::string>::const_iterator it = envVars.begin(); it != envVars.end(); ++it) {
        ///if it->second ends with '/' remove it
        std::string stdVar = it->second;
        Project::expandVariable(envVars, stdVar);
        QString var = QString::fromUtf8( stdVar.c_str() );
        removeTrailingSlash(var);
        if (var == str) {
            str.clear();
            str.append( QLatin1Char('[') );
            str.append( QString::fromUtf8( it->first.c_str() ) );
            str.append( QLatin1Char(']') );
            return str;
        }
    }

    QModelIndex modelIndex = fileSystemModel->index(str);
    if ( modelIndex.isValid() ) {
        return modelIndex.data().toString();
    }

    return originalName;
}

void
FavoriteItemDelegate::paint(QPainter * painter,
                            const QStyleOptionViewItem & option,
                            const QModelIndex & index) const
{
    assert( index.isValid() );

    return QStyledItemDelegate::paint(painter, option, index);

    /*
       The code below is deactivated because it crashes on Windows when trying to call drawPixmap and drawText
       if the QModelIndex is internally pointing to a UNC path. The only viable solution found was to use the
       default implementation.

       if (index.column() == 0) {
        QString str = index.data().toString();

        QFileInfo fileInfo(str);
        QIcon icon = _model->iconProvider()->icon(fileInfo);
        int totalSize = option.rect.width();
        int iconSize = 0;
        QRect r;
        if (!icon.isNull()) {

            iconSize = option.decorationSize.width();
            QRect iconRect( option.rect.x(),option.rect.y(),iconSize,option.rect.height() );

            if (option.state & QStyle::State_Selected) {
                painter->fillRect( option.rect, option.palette.highlight() );
            }

            QPixmap pix = icon.pixmap(icon.actualSize(QSize(iconRect.width(),iconRect.height())));
            if (!pix.isNull()) {
                painter->drawPixmap(iconRect,pix);
            }
        }
        int textSize = totalSize - iconSize;
        QRect textRect( option.rect.x() + iconSize,option.rect.y(),textSize,option.rect.height() );
        painter->drawText(textRect,Qt::TextSingleLine,str,&r);
       } else {
        QStyledItemDelegate::paint(painter,option,index);
       }*/
}

FavoriteView::FavoriteView(Gui* gui,
                           QWidget *parent)
    : QListView(parent)
    , _gui(gui)
    , urlModel(0)
    , _itemDelegate(0)
{
    // setAttribute(Qt::WA_MacShowFocusRect,0);
}

void
FavoriteView::setModelAndUrls(QFileSystemModel *model,
                              const std::vector<QUrl> &newUrls)
{
    setIconSize( QSize(appFontSize, appFontSize) ); // setIconSize resets the font of the QListView AND the QComboBox!!!
    setFont( QFont(appFont, appFontSize) );

    setUniformItemSizes(true);
    assert(!urlModel);

    std::map<std::string, std::string> envVars;
    _gui->getApp()->getProject()->getEnvironmentVariables(envVars);

    urlModel = new UrlModel(envVars, this);
    urlModel->setFileSystemModel(model);
    assert(!_itemDelegate);
    _itemDelegate = new FavoriteItemDelegate();
    setItemDelegate(_itemDelegate);
    setModel(urlModel);
    setEditTriggers(QAbstractItemView::NoEditTriggers);

    setDragDropMode(QAbstractItemView::DragDrop);

    urlModel->setUrls(newUrls);
    setCurrentIndex( this->model()->index(0, 0) );
    connect( selectionModel(), SIGNAL(currentChanged(QModelIndex,QModelIndex)),
             this, SLOT(clicked(QModelIndex)) );
}

FavoriteView::~FavoriteView()
{
    delete urlModel;
    delete _itemDelegate;
}

QSize
FavoriteView::sizeHint() const
{
    return QSize( 150, QListView::sizeHint().height() ); //QListView::sizeHint();
}

void
FavoriteView::selectUrl(const QUrl &url)
{
    disconnect( selectionModel(), SIGNAL(currentChanged(QModelIndex,QModelIndex)),
                this, SLOT(clicked(QModelIndex)) );

    selectionModel()->clear();

    QString urlPath = urlToPathString(url);

    for (int i = 0; i < model()->rowCount(); ++i) {
        QUrl otherUrl = model()->index(i, 0).data(UrlModel::UrlRole).toUrl();
        QString otherUrlPath =  urlToPathString(otherUrl);

        if (otherUrlPath == urlPath) {
            selectionModel()->select(model()->index(i, 0), QItemSelectionModel::Select);
            break;
        }
    }

    connect( selectionModel(), SIGNAL(currentChanged(QModelIndex,QModelIndex)),
             this, SLOT(clicked(QModelIndex)) );
}

void
FavoriteView::removeEntry()
{
    QList<QModelIndex> idxs = selectionModel()->selectedIndexes();
    QList<QPersistentModelIndex> indexes;
    for (int i = 0; i < idxs.count(); ++i) {
        indexes.append( idxs.at(i) );
    }

    for (int i = 0; i < indexes.count(); ++i) {
        urlModel->removeRowIndex(indexes[i]);
    }
}

void
FavoriteView::clicked(const QModelIndex &index)
{
    QUrl url = model()->index(index.row(), 0).data(UrlModel::UrlRole).toUrl();
    Q_EMIT urlRequested(url);

    selectUrl(url);
}

void
FavoriteView::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Backspace) {
        removeEntry();
    }
    QListView::keyPressEvent(e);
}

QStringList
UrlModel::mimeTypes() const
{
    return QStringList( QLatin1String("text/uri-list") );
}

Qt::ItemFlags
UrlModel::flags(const QModelIndex &index) const
{
    Qt::ItemFlags flags = QStandardItemModel::flags(index);

    if ( index.isValid() ) {
        flags &= ~Qt::ItemIsEditable;
        // ### some future version could support "moving" urls onto a folder
        flags &= ~Qt::ItemIsDropEnabled;
    }

    if ( index.data(Qt::DecorationRole).isNull() ) {
        flags &= ~Qt::ItemIsEnabled;
    }

    return flags;
}

QMimeData*
UrlModel::mimeData(const QModelIndexList &indexes) const
{
    QList<QUrl> list;
    for (int i = 0; i < indexes.count(); ++i) {
        if (indexes.at(i).column() == 0) {
            list.append( indexes.at(i).data(UrlRole).toUrl() );
        }
    }
    QMimeData *data = new QMimeData();
    data->setUrls(list);

    return data;
}

bool
UrlModel::canDrop(QDragEnterEvent* e)
{
    if ( !e->mimeData()->formats().contains( mimeTypes().first() ) ) {
        return false;
    }

    const QList<QUrl> list = e->mimeData()->urls();
    for (const QUrl& url : list) {
        QModelIndex idx = fileSystemModel->index( urlToPathString(url) );
        if ( !fileSystemModel->isDir(idx) ) {
            return false;
        }
    }

    return true;
}

bool
UrlModel::dropMimeData(const QMimeData *data,
                       Qt::DropAction,
                       int row,
                       int,
                       const QModelIndex &)
{
    if ( !data->formats().contains( mimeTypes().first() ) ) {
        return false;
    }
    std::vector<QUrl> urls;
    for (int i = 0; i < data->urls().count(); ++i) {
        urls.push_back( data->urls().at(i) );
    }
    addUrls(urls, row, true);

    return true;
}

void
FavoriteView::dragEnterEvent(QDragEnterEvent* e)
{
    if ( urlModel->canDrop(e) ) {
        QListView::dragEnterEvent(e);
    }
}

FileDialogComboBox::FileDialogComboBox(SequenceFileDialog *p,
                                       QWidget *parent)
    : QComboBox(parent)
    , urlModel( new UrlModel(std::map<std::string, std::string>(), this) )
    , dialog(p)
    , doResize(false)
{
    setIconSize( QSize(appFontSize, appFontSize) ); // setIconSize resets the font of the QListView AND the QComboBox!!!
    setFont( QFont(appFont, appFontSize) );
    urlModel->setFileSystemModel( p->getLookingFileSystemModel() );
    setModel(urlModel);
    QObject::connect( this, SIGNAL(currentIndexChanged(int)), this, SLOT(onCurrentIndexChanged(int)) );
}

void
FileDialogComboBox::onCurrentIndexChanged(int index)
{
    if ( doResize && (index >= 0) && ( index < count() ) ) {
        updateGeometry();
        doResize = false;
    }
}

QSize
FileDialogComboBox::sizeHint() const
{
    int index = currentIndex();

    if ( (index >= 0) && ( index < count() ) ) {
        QFontMetrics fm = fontMetrics();
        QString txt = itemText(index);
        int w = fm.horizontalAdvance(txt);
        return QSize(w + 10, fm.height() * 1.5);
    }

    return QComboBox::sizeHint();
}

void
FileDialogComboBox::showPopup()
{
    if (model()->rowCount() > 1) {
        QComboBox::showPopup();
    }
    urlModel->setUrls( std::vector<QUrl>() );
    std::vector<QUrl> list;
    QModelIndex idx = dialog->getFileSystemModel()->index( dialog->rootPath() );
    while ( idx.isValid() ) {
        QUrl url = QUrl::fromLocalFile( idx.data(QFileSystemModel::FilePathRole).toString() );
        if ( url.isValid() ) {
            list.push_back(url);
        }
        idx = idx.parent();
    }
    // add "my computer"
    list.push_back( QUrl::fromLocalFile( QLatin1String("") ) );
    urlModel->addUrls(list, 0);
    idx = model()->index(model()->rowCount() - 1, 0);

    // append history
    QList<QUrl> urls;
    for (int i = 0; i < m_history.count(); ++i) {
        QUrl path = QUrl::fromLocalFile( m_history.at(i) );
        if ( !urls.contains(path) ) {
            urls.prepend(path);
        }
    }
    if (urls.count() > 0) {
        model()->insertRow( model()->rowCount() );
        idx = model()->index(model()->rowCount() - 1, 0);
        // ### TODO maybe add a horizontal line before this
        model()->setData( idx, tr("Recent Places") );
        QStandardItemModel *m = qobject_cast<QStandardItemModel*>( model() );
        if (m) {
            Qt::ItemFlags flags = m->flags(idx);
            flags &= ~Qt::ItemIsEnabled;
            m->item( idx.row(), idx.column() )->setFlags(flags);
        }
        std::vector<QUrl> stdUrls;
        for (int i = 0; i < urls.count(); ++i) {
            stdUrls.push_back( urls.at(i) );
        }
        urlModel->addUrls(stdUrls, -1);
    }
    setCurrentIndex(0);

    doResize = true;
    QComboBox::showPopup();
} // showPopup

void
FileDialogComboBox::setHistory(const QStringList &paths)
{
    m_history = paths;
    // Only populate the first item, showPopup will populate the rest if needed
    std::vector<QUrl> list;
    QModelIndex idx = dialog->getFileSystemModel()->index( dialog->rootPath() );
    //On windows the popup display the "C:\", convert to nativeSeparators
    QUrl url = QUrl::fromLocalFile( QDir::toNativeSeparators( idx.data(QFileSystemModel::FilePathRole).toString() ) );
    if ( url.isValid() ) {
        list.push_back(url);
    }
    urlModel->setUrls(list);
}

void
FileDialogComboBox::paintEvent(QPaintEvent* /*e*/)
{
    QStylePainter painter(this);
    QColor c(255, 255, 255, 255);

    painter.setPen(c);
    // draw the combobox frame, focusrect and selected etc.
    QStyleOptionComboBox opt;
    initStyleOption(&opt);

    QRect editRect = style()->subControlRect(QStyle::CC_ComboBox, &opt,
                                             QStyle::SC_ComboBoxEditField, this);
    int size = editRect.width() - opt.iconSize.width() - 4;
    opt.currentText = opt.fontMetrics.elidedText(opt.currentText, Qt::ElideMiddle, size);
    painter.drawComplexControl(QStyle::CC_ComboBox, opt);

    // draw the icon and text
    painter.drawControl(QStyle::CE_ComboBoxLabel, opt);
}

std::vector<SequenceParsing::SequenceFromFilesPtr>
SequenceFileDialog::fileSequencesFromFilesList(const QStringList & files,
                                               const QStringList & supportedFileTypes)
{
    std::vector<SequenceParsing::SequenceFromFilesPtr> sequences;

    for (int i = 0; i < files.size(); ++i) {
        SequenceParsing::FileNameContent fileContent( files.at(i).toStdString() );

        if ( !supportedFileTypes.contains(QString::fromUtf8( fileContent.getExtension().c_str() ), Qt::CaseInsensitive) ) {
            continue;
        }

        bool found = false;

        for (U32 j = 0; j < sequences.size(); ++j) {
            if ( sequences[j]->tryInsertFile(fileContent) ) {
                found = true;
                break;
            }
        }
        if (!found) {
            SequenceParsing::SequenceFromFilesPtr seq( new SequenceParsing::SequenceFromFiles(fileContent, false) );
            sequences.push_back(seq);
        }
    }

    return sequences;
}

void
SequenceFileDialog::appendFilesFromDirRecursively(QDir* currentDir,
                                                  QStringList* files)
{
    QStringList entries = currentDir->entryList();

    for (int i = 0; i < entries.size(); ++i) {
        const QString & e = entries.at(i);

        //ignore dot and dotdot
        if ( ( e == QString::fromUtf8(".") ) || ( e == QString::fromUtf8("..") ) ) {
            continue;
        }

        QString entryWithPath = currentDir->absoluteFilePath(e);

        //if it is a file, recurse
        QDir d(entryWithPath);
        if ( d.exists() ) {
            appendFilesFromDirRecursively(&d, files);
            continue;
        }


        files->append(entryWithPath);

    }
}

void
SequenceFileDialog::onSelectionLineEditing(const QString & text)
{
    if (_dialogMode != eFileDialogModeSave) {
        return;
    }
    QString textCpy = text;
    updateFileExtensionCombo(QtCompat::removeFileExtension(textCpy));
}

void
SequenceFileDialog::onTogglePreviewButtonClicked(bool toggled)
{
    _togglePreviewButton->setDown(toggled);
    assert(_preview);
    if (!_preview->viewerNode) {
        createViewerPreviewNode();
    }
    if (toggled) {
        if ( !_preview->viewerUI->parentWidget() ) {
            _centerAreaLayout->addWidget(_preview->viewerUI);
        }
        if ( !_preview->viewerUI->isVisible() ) {
            _preview->viewerUI->setVisible(true);
        }
        refreshPreviewAfterSelectionChange();
    } else {
        if ( _preview->viewerUI->isVisible() ) {
            _preview->viewerUI->setVisible(false);
        }
    }
}

void
SequenceFileDialog::createViewerPreviewNode()
{
    CreateNodeArgs args( PLUGINID_NATRON_VIEWER, NodeCollectionPtr() );
    args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, NATRON_FILE_DIALOG_PREVIEW_VIEWER_NAME);
    args.setProperty<bool>(kCreateNodeArgsPropOutOfProject, true);

    _preview->viewerNodeInternal = _gui->getApp()->createNode(args);
    assert(_preview->viewerNodeInternal);
    NodeGuiIPtr viewerNodeGui = _preview->viewerNodeInternal->getNodeGui();
    _preview->viewerNode = std::dynamic_pointer_cast<NodeGui>(viewerNodeGui);
    assert(_preview->viewerNode);
    _preview->viewerNode->hideGui();

    ViewerInstance* viewerInstance = _preview->viewerNodeInternal->isEffectViewer();
    assert(viewerInstance);
    if (!viewerInstance) {
        // coverity[dead_error_line]
        return;
    }
    ViewerGL* viewerGL = dynamic_cast<ViewerGL*>( viewerInstance->getUiContext() );
    assert(viewerGL);
    if (!viewerGL) {
        // coverity[dead_error_line]
        return;
    }
    _preview->viewerUI = viewerGL->getViewerTab();
    assert(_preview->viewerUI);
    if (!_preview->viewerUI) {
        return;
    }
    _preview->viewerUI->setAsFileDialogViewer();

    ///Set a custom timeline so that it is not in synced with the rest of the viewers of the app
    TimeLinePtr newTimeline( new TimeLine(NULL) );
    _preview->viewerUI->setCustomTimeline(newTimeline);
    _preview->viewerUI->setClipToProject(false);
    _preview->viewerUI->setLeftToolbarVisible(false);
    _preview->viewerUI->setRightToolbarVisible(false);
    _preview->viewerUI->setTopToolbarVisible(false);
    _preview->viewerUI->setInfobarVisible(false);
    _preview->viewerUI->setPlayerVisible(false);
    TabWidget* parent = dynamic_cast<TabWidget*>( _preview->viewerUI->parentWidget() );
    if (parent) {
        parent->removeTab(_preview->viewerUI, true);
    }
    _preview->viewerUI->setParent(NULL);
}

NodePtr
SequenceFileDialog::findOrCreatePreviewReader(const std::string& filetype)
{
    if (_preview->readerNode) {
        return _preview->readerNode;
    }
    Q_UNUSED(filetype);
    CreateNodeArgs args( PLUGINID_NATRON_READ, NodeCollectionPtr() );
    args.setProperty<bool>(kCreateNodeArgsPropOutOfProject, true);
    args.setProperty<bool>(kCreateNodeArgsPropNoNodeGUI, true);
    args.setProperty<bool>(kCreateNodeArgsPropSilent, true);
    args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, NATRON_FILE_DIALOG_PREVIEW_READER_NAME);
    NodePtr reader = _gui->getApp()->createNode(args);
    if (reader) {
        _preview->readerNode = reader;
    }

    return _preview->readerNode;
}

void
SequenceFileDialog::refreshPreviewAfterSelectionChange()
{
    if ( !_preview->viewerUI->isVisible() ) {
        return;
    }

    std::string pattern = selectedFiles();
    QString qpattern = QString::fromUtf8( pattern.c_str() );
    std::string ext = QtCompat::removeFileExtension(qpattern).toLower().toStdString();
    assert(_preview->viewerNode);

    NodePtr currentInput = _preview->viewerNode->getNode()->getInput(0);
    if (currentInput) {
        _preview->viewerNode->getNode()->disconnectInput(0);
    }

    _gui->getApp()->getProject()->setAutoSetProjectFormatEnabled(false);

    NodePtr reader = findOrCreatePreviewReader(ext);
    if (reader) {
        KnobIPtr foundFileKnob = reader->getKnobByName(kOfxImageEffectFileParamName);
        KnobFile* fileKnob = dynamic_cast<KnobFile*>( foundFileKnob.get() );
        if (fileKnob) {
            fileKnob->setValue(pattern);
        }
        _preview->viewerNode->getNode()->connectInput(reader, 0);

        double firstFrame, lastFrame;
        reader->getEffectInstance()->getFrameRange_public(reader->getHashValue(), &firstFrame, &lastFrame);
        _preview->viewerUI->setTimelineBounds(firstFrame, lastFrame);
        _preview->viewerUI->centerOn(firstFrame, lastFrame);
    }
    _preview->viewerUI->getInternalNode()->renderCurrentFrame(true);
}

///Reset everything as it was prior to the dialog being opened, also avoid the nodes being deleted
void
SequenceFileDialog::teardownPreview()
{
    if (_preview && _preview->viewerUI) {
        ///Don't delete the viewer when closing the dialog!
        _centerAreaLayout->removeWidget(_preview->viewerUI);
        _preview->viewerUI->setParent(NULL);
        _preview->viewerUI->hide();
        assert(_gui);
        bool autoSetProjectFormatEnabled = _gui->getApp()->getProject()->isAutoSetProjectFormatEnabled();
        if (autoSetProjectFormatEnabled != _wasAutosetProjectFormatEnabled) {
            _gui->getApp()->getProject()->setAutoSetProjectFormatEnabled(_wasAutosetProjectFormatEnabled);
        }
    }
}

void
SequenceFileDialog::closeEvent(QCloseEvent* e)
{
    teardownPreview();
    QDialog::closeEvent(e);
}

void
SequenceFileDialog::done(int r)
{
    teardownPreview();
    QDialog::done(r);
}

int
SequenceFileDialog::exec()
{
    QPointer<QWidget> previous = QApplication::activeWindow(); // (the dialog isn't shown yet)
    const int ret = QDialog::exec();

    GuiApplicationManager::activateWindowAfterModalDialog(previous);

    return ret;
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_SequenceFileDialog.cpp"
