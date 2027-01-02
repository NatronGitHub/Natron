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

#include "ExportGroupTemplateDialog.h"

#include <cassert>
#include <algorithm> // min, max
#include <stdexcept>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QGridLayout>
#include <QTextEdit>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/NodeGroup.h"
#include "Engine/Node.h"
#include "Engine/PyPlugExport.h"
#include "Engine/Settings.h"
#include "Engine/Utils.h" // convertFromPlainText

#include "Gui/Button.h"
#include "Gui/DialogButtonBox.h"
#include "Gui/Gui.h"
#include "Gui/Label.h"
#include "Gui/LineEdit.h"
#include "Gui/SequenceFileDialog.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/SpinBox.h"
#include "Gui/GuiDefines.h"

NATRON_NAMESPACE_ENTER

class PlaceHolderTextEdit
    : public QTextEdit
{
    QString placeHolder;

public:


    PlaceHolderTextEdit(QWidget* parent)
        : QTextEdit(parent)
        , placeHolder()
    {
    }

    void setPlaceHolderText(const QString& ph)
    {
        placeHolder = ph;
    }

    QString getText() const
    {
        QString ret = toPlainText();

        if (ret == placeHolder) {
            return QString();
        }

        return ret;
    }

private:

    virtual void focusInEvent(QFocusEvent *e)
    {
        if ( !placeHolder.isNull() ) {
            QString t = toPlainText();
            if ( t.isEmpty() || (t == placeHolder) ) {
                clear();
            }
        }
        QTextEdit::focusInEvent(e);
    }

    virtual void focusOutEvent(QFocusEvent *e)
    {
        if ( !placeHolder.isEmpty() ) {
            if ( toPlainText().isEmpty() ) {
                setText(placeHolder);
            }
        }
        QTextEdit::focusOutEvent(e);
    }
};


struct ExportGroupTemplateDialogPrivate
{
    Gui* gui;
    NodeCollection* group;
    QGridLayout* mainLayout;
    Label* labelLabel;
    LineEdit* labelEdit;
    Label* idLabel;
    LineEdit* idEdit;
    Label* groupingLabel;
    LineEdit* groupingEdit;
    Label* versionLabel;
    SpinBox* versionSpinbox;
    Label* fileLabel;
    LineEdit* fileEdit;
    Button* openButton;
    Label* iconPathLabel;
    LineEdit* iconPath;
    Label* descriptionLabel;
    PlaceHolderTextEdit* descriptionEdit;
    DialogButtonBox *buttons;
    // the PyPlug file that the group was made from (empty: none), and its version: see PyPlugExportTarget
    QString fromFilePath;
    int fromVersion;

    ExportGroupTemplateDialogPrivate(NodeCollection* group,
                                     Gui* gui)
        : gui(gui)
        , group(group)
        , mainLayout(0)
        , labelLabel(0)
        , labelEdit(0)
        , idLabel(0)
        , idEdit(0)
        , groupingLabel(0)
        , groupingEdit(0)
        , versionLabel(0)
        , versionSpinbox(0)
        , fileLabel(0)
        , fileEdit(0)
        , openButton(0)
        , iconPathLabel(0)
        , iconPath(0)
        , descriptionLabel(0)
        , descriptionEdit(0)
        , buttons(0)
        , fromFilePath()
        , fromVersion(0)
    {
    }
};

ExportGroupTemplateDialog::ExportGroupTemplateDialog(NodeCollection* group,
                                                     Gui* gui,
                                                     QWidget* parent)
    : QDialog(parent)
    , _imp( new ExportGroupTemplateDialogPrivate(group, gui) )
{
    _imp->mainLayout = new QGridLayout(this);



    _imp->idLabel = new Label(tr("Unique ID"), this);
    QString idTt = NATRON_NAMESPACE::convertFromPlainText(tr("Used by %1 to identify the plug-in in various "
                                                     "places in the application.\n"
                                                     "Generally, this contains domain and sub-domains names "
                                                     "such as fr.inria.group.XXX.\n"
                                                     "If two plug-ins or more happen to have the same ID, they will be "
                                                     "gathered by version.\n"
                                                     "If two plug-ins or more have the same ID and version, the first loaded in the"
                                                     " search-paths will take precedence over the other.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ), NATRON_NAMESPACE::WhiteSpaceNormal);
    _imp->idEdit = new LineEdit(this);
    _imp->idEdit->setPlaceholderText( QString::fromUtf8("org.organization.pyplugs.XXX") );
    _imp->idEdit->setToolTip(idTt);


    _imp->labelLabel = new Label(tr("Label"), this);
    QString labelTt = NATRON_NAMESPACE::convertFromPlainText(tr("Group label as seen in the user interface."), NATRON_NAMESPACE::WhiteSpaceNormal);
    _imp->labelLabel->setToolTip(labelTt);
    _imp->labelEdit = new LineEdit(this);
    _imp->labelEdit->setPlaceholderText( QString::fromUtf8("MyPlugin") );
    QObject::connect( _imp->labelEdit, SIGNAL(editingFinished()), this, SLOT(onLabelEditingFinished()) );
    _imp->labelEdit->setToolTip(labelTt);


    _imp->groupingLabel = new Label(tr("Grouping"), this);
    QString groupingTt = NATRON_NAMESPACE::convertFromPlainText(tr("Where the plug-in will be located in the menus, "
                                                           "e.g. \"Color/Transform\", or \"Draw\". Each sub-level must be separated by a '/'."), NATRON_NAMESPACE::WhiteSpaceNormal);
    _imp->groupingLabel->setToolTip(groupingTt);

    _imp->groupingEdit = new LineEdit(this);
    _imp->groupingEdit->setPlaceholderText( QString::fromUtf8("Color/Transform") );
    _imp->groupingEdit->setToolTip(groupingTt);


    _imp->versionLabel = new Label(tr("Version"), this);
    QString versionTt = NATRON_NAMESPACE::convertFromPlainText(tr("The version number can be incremented when changing the behaviour of the plug-in. "
                                                          "If a user is using and old version of this plug-in in a project, if a newer version "
                                                          "of this plug-in is available, upon opening the project a dialog will ask whether "
                                                          "the plug-in should update to the newer version in the project or not."), NATRON_NAMESPACE::WhiteSpaceNormal);
    _imp->versionLabel->setToolTip(versionTt);

    _imp->versionSpinbox = new SpinBox(this, SpinBox::eSpinBoxTypeInt);
    _imp->versionSpinbox->setMinimum(1);
    // setMinimum() doesn't clamp the value (0), which "Export project as group" would write
    _imp->versionSpinbox->setValue(1);
    _imp->versionSpinbox->setToolTip(versionTt);

    _imp->iconPathLabel = new Label(tr("Icon relative path"), this);
    QString iconTt = NATRON_NAMESPACE::convertFromPlainText(tr("File path of an optional icon to identify the plug-in. "
                                                       "The path is relative to the Python script."), NATRON_NAMESPACE::WhiteSpaceNormal);
    _imp->iconPathLabel->setToolTip(iconTt);
    _imp->iconPath = new LineEdit(this);
    _imp->iconPath->setPlaceholderText( QString::fromUtf8("Label.png") );
    _imp->iconPath->setToolTip(iconTt);

    _imp->descriptionLabel = new Label(tr("Description"), this);
    QString descTt =  NATRON_NAMESPACE::convertFromPlainText(tr("Plug-in description, as seen when clicking the "
                                                        "\"?\" button on the settings panel of the node (optional)."), NATRON_NAMESPACE::WhiteSpaceNormal);
    _imp->descriptionEdit = new PlaceHolderTextEdit(this);
    _imp->descriptionEdit->setToolTip(descTt);
    _imp->descriptionEdit->setPlaceHolderText( tr("This plug-in can be used to produce XXX effect...") );

    _imp->fileLabel = new Label(tr("Directory"), this);
    QString fileTt  = NATRON_NAMESPACE::convertFromPlainText(tr("Directory where to export the Python script."), NATRON_NAMESPACE::WhiteSpaceNormal);
    _imp->fileLabel->setToolTip(fileTt);
    _imp->fileEdit = new LineEdit(this);


    _imp->fileEdit->setToolTip(fileTt);


    QPixmap openPix;
    // scaled to the screen, as the open-file button of a File parameter (#770)
    const int openIconSize = TO_DPIX(NATRON_MEDIUM_BUTTON_ICON_SIZE);
    appPTR->getIcon(NATRON_PIXMAP_OPEN_FILE, openIconSize, &openPix);
    _imp->openButton = new Button(QIcon(openPix), QString(), this);
    _imp->openButton->setFocusPolicy(Qt::NoFocus);
    _imp->openButton->setFixedSize( TO_DPIX(NATRON_MEDIUM_BUTTON_SIZE), TO_DPIY(NATRON_MEDIUM_BUTTON_SIZE) );
    _imp->openButton->setIconSize( QSize(openIconSize, openIconSize) );
    QObject::connect( _imp->openButton, SIGNAL(clicked()), this, SLOT(onButtonClicked()) );

    _imp->buttons = new DialogButtonBox(QDialogButtonBox::StandardButtons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel),
                                         Qt::Horizontal, this);
    QObject::connect( _imp->buttons, SIGNAL(accepted()), this, SLOT(onOkClicked()) );
    QObject::connect( _imp->buttons, SIGNAL(rejected()), this, SLOT(reject()) );


    _imp->mainLayout->addWidget(_imp->idLabel, 0, 0, 1, 1);
    _imp->mainLayout->addWidget(_imp->idEdit, 0, 1,  1, 2);
    _imp->mainLayout->addWidget(_imp->labelLabel, 1, 0, 1, 1);
    _imp->mainLayout->addWidget(_imp->labelEdit, 1, 1,  1, 2);
    _imp->mainLayout->addWidget(_imp->groupingLabel, 2, 0,  1, 1);
    _imp->mainLayout->addWidget(_imp->groupingEdit, 2, 1,  1, 2);
    _imp->mainLayout->addWidget(_imp->versionLabel, 3, 0,  1, 1);
    _imp->mainLayout->addWidget(_imp->versionSpinbox, 3, 1,  1, 1);
    _imp->mainLayout->addWidget(_imp->iconPathLabel, 4, 0, 1, 1);
    _imp->mainLayout->addWidget(_imp->iconPath, 4, 1, 1, 2);
    _imp->mainLayout->addWidget(_imp->descriptionLabel, 5, 0, 1, 1);
    _imp->mainLayout->addWidget(_imp->descriptionEdit, 5, 1, 1, 2);
    _imp->mainLayout->addWidget(_imp->fileLabel, 6, 0, 1, 1);
    _imp->mainLayout->addWidget(_imp->fileEdit, 6, 1, 1, 1);
    _imp->mainLayout->addWidget(_imp->openButton, 6, 2, 1, 1);
    _imp->mainLayout->addWidget(_imp->buttons, 7, 0, 1, 3);

    // If this node is already a PyPlug, pre-fill the dialog with existing information
    NodeGroup* isGroupNode = dynamic_cast<NodeGroup*>(group);
    if (isGroupNode) {
        NodePtr pyPlug = isGroupNode->getNode();
        std::string pluginID = pyPlug->getPyPlugID();
        // This is a pyplug for sure
        std::string description = pyPlug->getPyPlugDescription();
        std::string label = pyPlug->getPyPlugLabel();
        std::string iconFilePath = pyPlug->getPyPlugIconFilePath();
        std::string grouping = pyPlug->getPyPlugGroupingString();
        // Not getMajorVersion(), which is the version of the Group plug-in (1) once the PyPlug was converted to a
        // Group (as it must be to be exported): re-exporting an installed v2 PyPlug would then write it as v1 (#1527).
        // A Group that was never a PyPlug has no PyPlug version (0).
        const int version = std::max( 1, pyPlug->getPyPlugMajorVersion() );
        std::string pluginPath = pyPlug->getPluginPythonModule();
        _imp->fromFilePath = QString::fromUtf8( pluginPath.c_str() );
        _imp->fromVersion = pyPlug->getPyPlugMajorVersion();
        {
            std::size_t foundLastSlash = pluginPath.find_last_of("/");
            if (foundLastSlash != std::string::npos) {
                pluginPath = pluginPath.substr(0, foundLastSlash);
            }
        }
        {
            std::size_t foundLastSlash = iconFilePath.find_last_of("/");
            if (foundLastSlash != std::string::npos) {
                iconFilePath = iconFilePath.substr(foundLastSlash + 1);
            }
            if (iconFilePath == "group_icon.png") {
                iconFilePath.clear();
            }
        }
        _imp->idEdit->setText(QString::fromUtf8(pluginID.c_str()));
        _imp->labelEdit->setText(QString::fromUtf8(label.c_str()));
        _imp->groupingEdit->setText(QString::fromUtf8(grouping.c_str()));
        _imp->descriptionEdit->setText(QString::fromUtf8(description.c_str()));
        _imp->iconPath->setText(QString::fromUtf8(iconFilePath.c_str()));
        _imp->fileEdit->setText(QString::fromUtf8(pluginPath.c_str()));
        _imp->versionSpinbox->setValue(version);

    }

    resize( 400, sizeHint().height() );
}

ExportGroupTemplateDialog::~ExportGroupTemplateDialog()
{
}

void
ExportGroupTemplateDialog::onButtonClicked()
{
    std::vector<std::string> filters;
    const QString& path = _imp->gui->getLastPluginDirectory();
    SequenceFileDialog dialog(this, filters, false, SequenceFileDialog::eFileDialogModeDir, path.toStdString(), _imp->gui, false);

    if ( dialog.exec() ) {
        std::string selection = dialog.selectedFiles();
        _imp->fileEdit->setText( QString::fromUtf8( selection.c_str() ) );
        QDir d = dialog.currentDirectory();
        _imp->gui->updateLastPluginDirectory( d.absolutePath() );
    }
}

void
ExportGroupTemplateDialog::onLabelEditingFinished()
{
    if ( _imp->idEdit->text().isEmpty() ) {
        _imp->idEdit->setText( _imp->labelEdit->text() );
    }
}

void
ExportGroupTemplateDialog::onOkClicked()
{
    // "/" or "C:/" keeps its "/": without it, the PyPlug would go to the working folder
    const std::string typedDir = SequenceFileDialog::withoutTrailingSlash( _imp->fileEdit->text().toStdString() );
    const QString dirPath = QString::fromUtf8( typedDir.c_str() );
    QDir d(dirPath);

    // (QDir("") is the working folder, which exists)
    if ( dirPath.isEmpty() || !d.exists() ) {
        Dialogs::errorDialog( tr("Error").toStdString(), tr("Specify a directory where to save the script").toStdString() );

        return;
    }
    QString pluginLabel = _imp->labelEdit->text();
    if ( pluginLabel.isEmpty() ) {
        Dialogs::errorDialog( tr("Error").toStdString(), tr("Specify a label to name the script").toStdString() );

        return;
    } else {
        pluginLabel = QString::fromUtf8( NATRON_PYTHON_NAMESPACE::makeNameScriptFriendly( pluginLabel.toStdString() ).c_str() );
    }

    QString pluginID = _imp->idEdit->text();
    if ( pluginID.isEmpty() ) {
        Dialogs::errorDialog( tr("Error").toStdString(), tr("Specify a unique ID to identify the script").toStdString() );

        return;
    }

    QString iconPath = _imp->iconPath->text();
    QString grouping = _imp->groupingEdit->text();
    QString description = _imp->descriptionEdit->getText();
    int version = _imp->versionSpinbox->value();
    // over the PyPlug file of another version, a file of its own next to it, which is kept
    PyPlugExportTarget target;
    try {
        target = PyPlugExportTarget::get(d.absolutePath(), pluginID, pluginLabel, version, _imp->fromFilePath, _imp->fromVersion);
    } catch (const std::exception& e) {
        Dialogs::errorDialog( tr("Error").toStdString(), e.what() );

        return;
    }
    if ( QFile::exists(target.filePath) ) {
        StandardButtonEnum rep = Dialogs::questionDialog(tr("Existing plug-in").toStdString(),
                                                         tr("A group plug-in with the name \"%1\" already exists "
                                                            "would you like to "
                                                            "overwrite it?").arg(target.moduleName).toStdString(), false);
        if (rep != eStandardButtonYes) { // also when closed without an answer (#1730)
            return;
        }
    }

    // the search path of the next start: a directory that natron.appendToNatronPath() added after startup is only in
    // the search path of this session
    bool foundInPath = false;
    QStringList groupSearchPath = appPTR->getAllNonOFXPluginsPaths(false);
    for (QStringList::iterator it = groupSearchPath.begin(); it != groupSearchPath.end(); ++it) {
        if (QString::fromUtf8( SequenceFileDialog::withoutTrailingSlash( it->toStdString() ).c_str() ) == dirPath) {
            foundInPath = true;
        }
    }

    if (!foundInPath) {
        QString message = tr("Directory \"%1\" is not in the group plug-in search path, would you like to add it?").arg(dirPath);
        StandardButtonEnum rep = Dialogs::questionDialog(tr("Plug-in path").toStdString(),
                                                         message.toStdString(), false);

        if  (rep == eStandardButtonYes) {
            appPTR->getCurrentSettings()->appendPythonGroupsPath( dirPath.toStdString() );
        }
    }

    PyPlugExportReport report;
    try {
        report = exportGroupToPyPlugFile(_imp->group, target, pluginID, pluginLabel, description, iconPath, grouping, version);
    } catch (const std::exception& e) {
        Dialogs::errorDialog( tr("Error").toStdString(), e.what() );

        return;
    }

    if ( !target.previousFilePath.isEmpty() ) {
        QString message = tr("Version %1 was written to %2, next to %3, which is kept: the nodes of projects that use "
                             "the other version keep calling its own callbacks.")
                          .arg(version).arg(target.filePath, target.previousFilePath);
        if ( !report.extCopiedTo.isEmpty() ) {
            message += QLatin1Char('\n') + tr("Its extension file %1 is a copy of %2.").arg(report.extCopiedTo, report.extCopiedFrom);
        } else if ( !report.extKept.isEmpty() ) {
            message += QLatin1Char('\n') + tr("Its extension file %1 was kept as it is.").arg(report.extKept);
        }
        if ( !report.renamed.isEmpty() ) {
            message += QLatin1Char('\n') + tr("These callback and expression names were renamed:");
            for (const QString& r : report.renamed) {
                message += QString::fromUtf8("\n    ") + r;
            }
        }
        message += QLatin1Char('\n') + tr("Only the names of functions defined with def at the top of the old PyPlug or "
                                          "extension file are renamed, and only inside strings; names built while a script "
                                          "runs are not renamed, and an extension file elsewhere on the Python path is not "
                                          "copied.");
        Dialogs::informationDialog( tr("Export as PyPlug").toStdString(), message.toStdString() );
    }

    accept();
} // ExportGroupTemplateDialog::onOkClicked

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_ExportGroupTemplateDialog.cpp"
