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

#include "Gui.h"

#include <cassert>
#include <sstream> // stringstream
#include <algorithm> // min, max, find
#include <cstdlib> // atoi
#include <initializer_list>
#include <map>
#include <vector>
#include <iostream>
#include <list>
#include <optional>
#include <utility>
#include <stdexcept>

#include <QDateTime>
#include <QThread>
#include <QTextStream>
#include <QSettings>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTemporaryDir>

#include <QAction>
#include <QApplication>
#include <QHBoxLayout>
#include <QMenu>
#include <QToolBar>
#include <QToolButton>

#include "Engine/CLArgs.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/KnobSerialization.h" // createDefaultValueForParam
#include "Engine/Lut.h" // Color, floatToInt
#include "Engine/Node.h"
#include "Engine/NodeGroup.h" // NodeGroup, NodeCollection, NodesList
#include "Engine/Project.h"
#include "Engine/ProjectGuiSerialization.h"
#include "Engine/Settings.h"
#include "Engine/Utils.h" // convertFromPlainText
#include "Engine/ViewerInstance.h"

#include "Gui/ComboBox.h"
#include "Gui/CurveEditor.h"
#include "Gui/GuiAppInstance.h"
#include "Gui/GuiApplicationManager.h" // appPTR
#include "Gui/GuiPrivate.h"
#include "Gui/Histogram.h"
#include "Gui/Label.h"
#include "Gui/Menu.h"
#include "Gui/NodeGraph.h"
#include "Gui/NodeGui.h"
#include "Gui/ProjectGui.h"
#include "Gui/PropertiesBinWrapper.h"
#include "Gui/SequenceFileDialog.h"
#include "Gui/SpinBox.h" // KnobSpinBox::endKeptEditsOfProject()
#include "Gui/Splitter.h"
#include "Gui/TabWidget.h"
#include "Gui/ThemeColors.h"
#include "Gui/ToolButton.h"
#include "Gui/ProgressPanel.h"
#include "Gui/ScriptEditor.h"
#include "Gui/ViewerGL.h"
#include "Gui/ViewerTab.h"

#include "Global/QtCompat.h" // removeFileExtension
#ifdef DEBUG
#include "Global/FloatingPointExceptions.h"
#endif

#include <SequenceParsing.h> // for removePath

#define NAMED_PLUGIN_GROUP_NO 15

#define PLUGIN_GROUP_DEFAULT_ICON_PATH NATRON_IMAGES_PATH "GroupingIcons/Set" NATRON_ICON_SET_NUMBER "/other_grouping_" NATRON_ICON_SET_NUMBER ".png"

NATRON_NAMESPACE_ENTER

// Group ordering is set at every place in the code where GROUP_ORDER appears in the comments
static std::string namedGroupsOrdered[NAMED_PLUGIN_GROUP_NO] = {
    PLUGIN_GROUP_IMAGE,
    PLUGIN_GROUP_PAINT,
    PLUGIN_GROUP_TIME,
    PLUGIN_GROUP_CHANNEL,
    PLUGIN_GROUP_COLOR,
    PLUGIN_GROUP_FILTER,
    PLUGIN_GROUP_KEYER,
    PLUGIN_GROUP_MERGE,
    PLUGIN_GROUP_TRANSFORM,
    PLUGIN_GROUP_3D,
    PLUGIN_GROUP_DEEP,
    PLUGIN_GROUP_MULTIVIEW,
    PLUGIN_GROUP_TOOLSETS,
    PLUGIN_GROUP_OTHER,
    PLUGIN_GROUP_DEFAULT
};
NATRON_NAMESPACE_ANONYMOUS_ENTER

static void
getPixmapForGrouping(QPixmap* pixmap,
                     int size,
                     const QString & grouping)
{
    PixmapEnum e = NATRON_PIXMAP_OTHER_PLUGINS;

    // Group ordering is set at every place in the code where GROUP_ORDER appears in the comments
    if ( grouping == QString::fromUtf8(PLUGIN_GROUP_IMAGE) ) {
        e = NATRON_PIXMAP_IO_GROUPING;
    } else if ( grouping == QString::fromUtf8(PLUGIN_GROUP_PAINT) ) {
        e = NATRON_PIXMAP_PAINT_GROUPING;
    } else if ( grouping == QString::fromUtf8(PLUGIN_GROUP_TIME) ) {
        e = NATRON_PIXMAP_TIME_GROUPING;
    } else if ( grouping == QString::fromUtf8(PLUGIN_GROUP_CHANNEL) ) {
        e = NATRON_PIXMAP_CHANNEL_GROUPING;
    } else if ( grouping == QString::fromUtf8(PLUGIN_GROUP_COLOR) ) {
        e = NATRON_PIXMAP_COLOR_GROUPING;
    } else if ( grouping == QString::fromUtf8(PLUGIN_GROUP_FILTER) ) {
        e = NATRON_PIXMAP_FILTER_GROUPING;
    } else if ( grouping == QString::fromUtf8(PLUGIN_GROUP_KEYER) ) {
        e = NATRON_PIXMAP_KEYER_GROUPING;
    } else if ( grouping == QString::fromUtf8(PLUGIN_GROUP_MERGE) ) {
        e = NATRON_PIXMAP_MERGE_GROUPING;
    } else if ( grouping == QString::fromUtf8(PLUGIN_GROUP_TRANSFORM) ) {
        e = NATRON_PIXMAP_TRANSFORM_GROUPING;
    } else if ( grouping == QString::fromUtf8(PLUGIN_GROUP_3D) ) {
        e = NATRON_PIXMAP_3D_GROUPING;
    } else if ( grouping == QString::fromUtf8(PLUGIN_GROUP_DEEP) ) {
        e = NATRON_PIXMAP_DEEP_GROUPING;
    } else if ( grouping == QString::fromUtf8(PLUGIN_GROUP_MULTIVIEW) ) {
        e = NATRON_PIXMAP_MULTIVIEW_GROUPING;
    } else if ( grouping == QString::fromUtf8(PLUGIN_GROUP_TOOLSETS) ) {
        e = NATRON_PIXMAP_TOOLSETS_GROUPING;
    } else if ( grouping == QString::fromUtf8(PLUGIN_GROUP_OTHER) ) {
        e = NATRON_PIXMAP_MISC_GROUPING;
    }
    appPTR->getIcon(e, size, pixmap);
}

// Shows the busy cursor while saving: a save may first wait for a running auto-save (#825).
class SaveWaitCursor
{
public:
    SaveWaitCursor()
    {
        assert( QThread::currentThread() == qApp->thread() );
        QApplication::setOverrideCursor(Qt::WaitCursor);
    }

    ~SaveWaitCursor()
    {
        QApplication::restoreOverrideCursor();
    }
};

// fileName with the extension of a project file of this format if it has the extension of the other kind
// ("comp.ntp" -> "comp.py" for a Python project, "comp.py" -> "comp.ntp" else), else fileName
QString
withProjectFileExtension(const QString& fileName,
                         ProjectFileFormatEnum format)
{
    const bool python = (format == eProjectFileFormatPython);
    const QString wanted = QString::fromUtf8(python ? "py" : NATRON_PROJECT_FILE_EXT);
    const QString other = QString::fromUtf8(python ? NATRON_PROJECT_FILE_EXT : "py");
    const QString suffix = QFileInfo(fileName).suffix();

    if ( suffix.compare(other, Qt::CaseInsensitive) != 0 ) {
        return fileName;
    }

    return fileName.left(fileName.size() - suffix.size()) + wanted;
}

// fileName first in the recent files menus. From another thread (App.saveProject() in a render callback), later on the
// main thread, which has the menus.
void
updateRecentFiles(const QString & filename)
{
    if ( QThread::currentThread() != qApp->thread() ) {
        QMetaObject::invokeMethod(qApp, [filename]() { updateRecentFiles(filename); }, Qt::QueuedConnection);

        return;
    }
    QSettings settings;
    QStringList recentFiles = settings.value( QString::fromUtf8("recentFileList") ).toStringList();
    // one entry per file, whatever the spelling of its path (isSameRecentFile())
    const QString file = QDir::cleanPath(filename);

    for (int i = recentFiles.size() - 1; i >= 0; --i) {
        if ( isSameRecentFile(recentFiles[i], file) ) {
            recentFiles.removeAt(i);
        }
    }
    recentFiles.prepend(file);
    while (recentFiles.size() > NATRON_MAX_RECENT_FILES) {
        recentFiles.removeLast();
    }

    settings.setValue(QString::fromUtf8("recentFileList"), recentFiles);
    appPTR->updateAllRecentFileMenus();
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

void
Gui::reloadStylesheet()
{
    Gui::loadStyleSheet();
    // the icons of the plug-in groups and plug-ins (the toolbar on the left, its menus): those made of light greys are
    // dark greys in a light theme (GuiApplicationManager::adjustIconToAppearance())
    const bool light = appPTR->getCurrentSettings()->isLightAppearance();
    if (light != _imp->_lightToolButtonIcons) {
        _imp->_lightToolButtonIcons = light;
        refreshToolButtonIcons();
    }

    if (_imp->_scriptEditor) {
        _imp->_scriptEditor->reloadHighlighter();
    }
    // the status texts of the Progress panel follow the theme
    if (_imp->_progressPanel) {
        _imp->_progressPanel->refreshStatusColors();
    }
    // the frame of the selected nodes, in the main node graph and those of the groups, follows the theme
    // (NodeGui::selectedColor()) at once, not only at the next tick of the render-state timer of their graph
    // (NodeGraph::onRefreshNodesRenderStateTimerTimeout(), every 300 ms); their links take it when painted
    std::list<NodeGraph*> graphs = _imp->_groups;
    graphs.push_front( getNodeGraph() );
    for (NodeGraph * graph : graphs) {
        if (!graph) {
            continue;
        }
        for (const NodeGuiPtr& node : graph->getSelectedNodes()) {
            node->refreshStateIndicator();
        }
    }
}

static
QString
qcolor_to_qstring(const QColor& col)
{
    return QString::fromUtf8("rgb(%1,%2,%3)").arg( col.red() ).arg( col.green() ).arg( col.blue() );
}

static inline
QColor
to_qcolor(double r,
          double g,
          double b)
{
    return QColor( Color::floatToInt<256>(r), Color::floatToInt<256>(g), Color::floatToInt<256>(b) );
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

// The stylesheet of a light theme: its images made of light greys (tab close buttons, group boxes, tree view
// branches...), drawn for dark backgrounds, replaced by copies in dark greys (adjustIconToAppearance()), written once to
// a temporary folder that lives as long as the application
QString
lightThemeImages(const QString& styleSheet)
{
    static QTemporaryDir dir( QDir::tempPath() + QString::fromUtf8("/NatronLightTheme-XXXXXX") );
    static std::map<QString, QString> copies; // resource -> copy, or the resource itself if it stays
    if ( !dir.isValid() ) {
        return styleSheet;
    }
    QString result = styleSheet;
    const QRegularExpression urlRe( QString::fromUtf8("url\\((:/Resources/Images/[^)]+\\.png)\\)") );
    QRegularExpressionMatchIterator it = urlRe.globalMatch(styleSheet);
    while ( it.hasNext() ) {
        const QString resource = it.next().captured(1);
        std::map<QString, QString>::iterator found = copies.find(resource);
        if ( found == copies.end() ) {
            QString copy = resource;
            QPixmap pix(resource);
            const QImage before = pix.toImage();
            GuiApplicationManager::adjustIconToAppearance(&pix);
            if ( pix.toImage() != before ) {
                const QString path = dir.filePath( QFileInfo(resource).fileName() );
                if ( pix.save(path, "PNG") ) {
                    copy = path;
                }
            }
            found = copies.insert( std::make_pair(resource, copy) ).first;
        }
        if (found->second != resource) {
            // quoted: the temporary folder's path may have spaces
            result.replace( QString::fromUtf8("url(") + resource + QLatin1Char(')'), QString::fromUtf8("url(\"") + found->second + QString::fromUtf8("\")") );
        }
    }

    return result;
}

// color, darkened (lightened on dark backgrounds) as needed for the contrast of text (4.5:1, WCAG 2) with each of the
// backgrounds, which are all light or all dark
QColor
readableText(const QColor& color,
             std::initializer_list<QColor> backgrounds)
{
    QColor result = color;

    for (const QColor& background : backgrounds) {
        result = ThemeColors::readableOn(result, background, 4.5);
    }

    return result;
}

// sheet with its colour markers %1 ... %count replaced by colors[0] ... colors[count - 1] (a marker is not followed by
// a digit: %12 is not %1)
QString
substituteColorMarkers(const QString& sheet,
                       const QString colors[],
                       int count)
{
    static const QRegularExpression marker( QString::fromUtf8("%([0-9]+)(?![0-9])") );
    QString result;
    int last = 0;
    QRegularExpressionMatchIterator it = marker.globalMatch(sheet);

    while ( it.hasNext() ) {
        const QRegularExpressionMatch m = it.next();
        const int n = m.captured(1).toInt();
        if ( (n < 1) || (n > count) ) {
            continue;
        }
        result += sheet.mid( last, m.capturedStart() - last );
        result += colors[n - 1];
        last = m.capturedEnd();
    }
    result += sheet.mid(last);

    return result;
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

void
Gui::loadStyleSheet()
{
    SettingsPtr settings = appPTR->getCurrentSettings();
    const bool light = settings->isLightAppearance();
    QColor selCol, sunkCol, baseCol, raisedCol, txtCol, intCol, kfCol, disCol, eCol, altCol, lightSelCol;

    //settings->
    {
        double r, g, b;
        settings->getSelectionColor(&r, &g, &b);
        selCol = to_qcolor(r, g, b);
    }
    {
        double r, g, b;
        r = 1;
        g = 0.75;
        b = 0.47;
        lightSelCol = to_qcolor(r, g, b);
    }
    {
        double r, g, b;
        settings->getBaseColor(&r, &g, &b);
        baseCol = to_qcolor(r, g, b);
    }
    {
        double r, g, b;
        settings->getRaisedColor(&r, &g, &b);
        raisedCol = to_qcolor(r, g, b);
    }
    {
        double r, g, b;
        settings->getSunkenColor(&r, &g, &b);
        sunkCol = to_qcolor(r, g, b);
    }
    {
        double r, g, b;
        settings->getTextColor(&r, &g, &b);
        txtCol = to_qcolor(r, g, b);
    }
    {
        double r, g, b;
        settings->getInterpolatedColor(&r, &g, &b);
        intCol = to_qcolor(r, g, b);
    }
    {
        double r, g, b;
        settings->getKeyframeColor(&r, &g, &b);
        kfCol = to_qcolor(r, g, b);
    }
    {
        double r, g, b;
        r = g = b = 0.;
        disCol = to_qcolor(r, g, b);
    }
    {
        double r, g, b;
        settings->getExprColor(&r, &g, &b);
        eCol = to_qcolor(r, g, b);
    }
    {
        double r, g, b;
        settings->getAltTextColor(&r, &g, &b);
        altCol = to_qcolor(r, g, b);
    }

    // First, the application palette, with the colours of the stylesheet: what draws from the palette and not from
    // the stylesheet (the widgets and delegates that no rule styles, the links of rich text, the panels and
    // stylesheets of Python scripts, the colour triangle) then follows the theme too
    QPalette p = qApp->palette();
    const QColor extremeBg = light ? Qt::white : Qt::black;
    const QColor extremeTxt = light ? Qt::black : Qt::white;
    const QColor disabledTxt = ThemeColors::disabledTextColor(light);
    const QColor linkCol = readableText(selCol, {baseCol, sunkCol, raisedCol});

    for (int g = 0; g < 2; ++g) {
        // the Active and Inactive groups: an inactive window looks as an active one, as with the stylesheet
        const QPalette::ColorGroup group = (g == 0) ? QPalette::Active : QPalette::Inactive;
        p.setBrush( group, QPalette::Window, baseCol ); // the background of every QWidget in the stylesheet
        p.setBrush( group, QPalette::WindowText, txtCol );
        p.setBrush( group, QPalette::Base, baseCol );
        p.setBrush( group, QPalette::AlternateBase, baseCol );
        p.setBrush( group, QPalette::Text, txtCol );
        p.setBrush( group, QPalette::Button, baseCol );
        p.setBrush( group, QPalette::ButtonText, txtCol );
        p.setBrush( group, QPalette::Light, raisedCol );
        p.setBrush( group, QPalette::Midlight, raisedCol );
        p.setBrush( group, QPalette::Mid, baseCol );
        p.setBrush( group, QPalette::Dark, sunkCol );
        p.setBrush( group, QPalette::Shadow, Qt::black );
        p.setBrush( group, QPalette::BrightText, extremeTxt );
        p.setBrush( group, QPalette::Highlight, selCol );
        p.setBrush( group, QPalette::HighlightedText, disCol ); // %8, the text of a selection
        p.setBrush( group, QPalette::ToolTipBase, extremeBg );
        p.setBrush( group, QPalette::ToolTipText, txtCol );
        // the links of rich text (can only be set via palette): the selection colour, readable as text
        p.setBrush( group, QPalette::Link, linkCol );
        p.setBrush( group, QPalette::LinkVisited, linkCol );
#if QT_VERSION >= QT_VERSION_CHECK(5, 12, 0)
        p.setBrush( group, QPalette::PlaceholderText, altCol );
#endif
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        // the platform themes of macOS and Windows set the system accent colour there: the selection colour, as Qt 5,
        // which has no such role, draws the accents with Highlight
        p.setBrush( group, QPalette::Accent, selCol );
#endif
    }
    // the Disabled group: the same backgrounds, the disabled text of the stylesheet
    for (int r = 0; r < QPalette::NColorRoles; ++r) {
        const QPalette::ColorRole role = static_cast<QPalette::ColorRole>(r);
        p.setBrush( QPalette::Disabled, role, p.brush(QPalette::Active, role) );
    }
    p.setBrush( QPalette::Disabled, QPalette::WindowText, disabledTxt );
    p.setBrush( QPalette::Disabled, QPalette::Text, disabledTxt );
    p.setBrush( QPalette::Disabled, QPalette::ButtonText, disabledTxt );
    p.setBrush( QPalette::Disabled, QPalette::HighlightedText, disabledTxt );
    // Qt restyles every widget of the application even when the palette or the stylesheet is the same
    const bool paletteChanged = ( p != qApp->palette() );
    if (paletteChanged) {
#ifdef DEBUG
        boost_adaptbx::floating_point::exception_trapping trap(0);
#endif
        qApp->setPalette( p );
    }

    QFile qss;
    std::string userQss = settings->getUserStyleSheetFilePath();
    if ( !userQss.empty() ) {
        qss.setFileName( QString::fromUtf8( userQss.c_str() ) );
    } else {
        qss.setFileName( QString::fromUtf8(":/Resources/Stylesheets/mainstyle.qss") );
    }

    if ( qss.open(QIODevice::ReadOnly
                  | QIODevice::Text) ) {
        QTextStream in(&qss);
        QString content = QString::fromUtf8("QWidget { font-family: \"%1\"; font-size: %2pt; }\n"
                                            "QListView { font-family: \"%1\"; font-size: %2pt; }\n" // .. or the items in the QListView get the wrong font
                                            "QComboBox::drop-down { font-family: \"%1\"; font-size: %2pt; }\n" // ... or the drop-down doesn't get the right font
                                            "QInputDialog { font-family: \"%1\"; font-size: %2pt; }\n" // ... or the label doesn't get the right font
                                            ).arg(appFont).arg(appFontSize);
        content += in.readAll();
#ifdef DEBUG
        boost_adaptbx::floating_point::exception_trapping trap(0);
#endif
        // %1 ... %11: the colours of the users' stylesheets of Natron 2.5; mainstyle.qss uses palette() for the first
        // ones, so that QString::arg(), which replaces the lowest-numbered marker left, can't be used
        const QString colors[] = {
            qcolor_to_qstring(selCol), // %1: selection-color
            qcolor_to_qstring(baseCol), // %2: medium background
            qcolor_to_qstring(raisedCol), // %3: soft background
            qcolor_to_qstring(sunkCol), // %4: strong background
            qcolor_to_qstring(txtCol), // %5: text colour
            qcolor_to_qstring(intCol), // %6: interpolated value color
            qcolor_to_qstring(kfCol), // %7: keyframe value color
            qcolor_to_qstring(disCol), // %8: the text of a selection
            qcolor_to_qstring(eCol), // %9: expression background color
            qcolor_to_qstring(altCol), // %10 = altered text color
            qcolor_to_qstring(lightSelCol), // %11 = mouse over selection color
        };
        QString styleSheet = substituteColorMarkers( content, colors, static_cast<int>( sizeof(colors) / sizeof(colors[0]) ) )
                             // the colours farthest from the background and from the text: black and white,
                             // the other way round in a light theme
                             .replace( QString::fromUtf8("@extremeBackground@"), QString::fromUtf8(light ? "white" : "black") )
                             .replace( QString::fromUtf8("@extremeText@"), QString::fromUtf8(light ? "black" : "white") )
                             // black is the colour of the text in a light theme: grey there
                             .replace( QString::fromUtf8("@disabledText@"), qcolor_to_qstring( ThemeColors::disabledTextColor(light) ) )
                             // the text on the animation colours: black or white, whichever reads better on them
                             .replace( QString::fromUtf8("@onInterpolatedText@"), qcolor_to_qstring( ThemeColors::blackOrWhiteOn(intCol) ) )
                             .replace( QString::fromUtf8("@onKeyframeText@"), qcolor_to_qstring( ThemeColors::blackOrWhiteOn(kfCol) ) )
                             // colours drawn as text, made readable where they are drawn: the selection on the tabs
                             // and the fields, the mouse-over selection on the tabs, the animation colours of a
                             // multiple selection on the extreme background
                             .replace( QString::fromUtf8("@selectionText@"), qcolor_to_qstring(linkCol) )
                             .replace( QString::fromUtf8("@mouseOverText@"), qcolor_to_qstring( readableText(lightSelCol, {baseCol, sunkCol}) ) )
                             .replace( QString::fromUtf8("@interpolatedText@"), qcolor_to_qstring( readableText(intCol, {extremeBg}) ) )
                             .replace( QString::fromUtf8("@keyframeText@"), qcolor_to_qstring( readableText(kfCol, {extremeBg}) ) )
                             .replace( QString::fromUtf8("@expressionText@"), qcolor_to_qstring( readableText(eCol, {extremeBg}) ) );
        if (light) {
            styleSheet = lightThemeImages(styleSheet);
        }
        // palette() in a stylesheet is read when Qt polishes a widget, from the application palette, and kept: a
        // change of the palette alone (e.g. of the text colour of the Custom theme) restyles too
        if ( paletteChanged || ( styleSheet != qApp->styleSheet() ) ) {
            // Qt applies a changed application stylesheet (QStyleSheetStyle::repolish(QApplication*)) by
            // polishing each widget once for itself and once more for each widget that contains it: the 6000
            // widgets of the Preferences window, nested up to 20 deep, were polished 6 times each on average,
            // which took seconds. Removing the stylesheet, then setting the new one, goes twice through
            // QApplication::setStyle(), which polishes each widget once, and a few times more the widgets inside
            // a widget with a stylesheet of its own: about 2.5 times per widget on average. Nothing is painted in
            // between.
            if ( !qApp->styleSheet().isEmpty() ) {
                qApp->setStyleSheet( QString() );
            }
            qApp->setStyleSheet(styleSheet);
        }
    } else {
        Dialogs::errorDialog( tr("Stylesheet").toStdString(), tr("Failure to load stylesheet file ").toStdString() + qss.fileName().toStdString() );
    }
} // Gui::loadStyleSheet

void
Gui::maximize(TabWidget* what)
{
    assert(what);
    if ( what->isFloatingWindowChild() ) {
        return;
    }

    QMutexLocker l(&_imp->_panesMutex);
    for (std::list<TabWidget*>::iterator it = _imp->_panes.begin(); it != _imp->_panes.end(); ++it) {
        //if the widget is not what we want to maximize and it is not floating , hide it
        if ( (*it != what) && !(*it)->isFloatingWindowChild() ) {
            // also if we want to maximize the workshop pane, don't hide the properties pane

            bool hasProperties = false;
            for (int i = 0; i < (*it)->count(); ++i) {
                // the Properties bin itself: its object name is "PropertiesBin", its script name kPropertiesBinName
                if ( (*it)->tabAt(i)->getWidget() == _imp->_propertiesBin ) {
                    hasProperties = true;
                    break;
                }
            }

            bool hasNodeGraphOrCurveEditor = false;
            for (int i = 0; i < what->count(); ++i) {
                QWidget* tab = what->tabAt(i)->getWidget();
                assert(tab);
                NodeGraph* isGraph = dynamic_cast<NodeGraph*>(tab);
                CurveEditor* isEditor = dynamic_cast<CurveEditor*>(tab);
                if (isGraph || isEditor) {
                    hasNodeGraphOrCurveEditor = true;
                    break;
                }
            }

            if (hasProperties && hasNodeGraphOrCurveEditor) {
                continue;
            }
            (*it)->hide();
        }
    }
}

void
Gui::minimize()
{
    QMutexLocker l(&_imp->_panesMutex);

    for (std::list<TabWidget*>::iterator it = _imp->_panes.begin(); it != _imp->_panes.end(); ++it) {
        (*it)->show();
    }
}

ViewerTab*
Gui::addNewViewerTab(ViewerInstance* viewer,
                     TabWidget* where)
{
    if (!viewer) {
        return 0;
    }

    NodesGuiList activeNodeViewerUi, nodeViewerUi;

    //Don't create tracker & roto interface for file dialog preview viewer
    NodeCollectionPtr group = viewer->getNode()->getGroup();
    if (group) {
        if ( !_imp->_viewerTabs.empty() ) {
            ( *_imp->_viewerTabs.begin() )->getNodesViewerInterface(&nodeViewerUi, &activeNodeViewerUi);
        } else {
            NodeGraph* graph = dynamic_cast<NodeGraph*>( group->getNodeGraph() );
            if (!graph) {
                graph = _imp->_nodeGraphArea;
            }

            if (graph) {
                const NodesGuiList & allNodes = graph->getAllActiveNodes();
                std::set<std::string> activeNodesPluginID;

                for (NodesGuiList::const_iterator it = allNodes.begin(); it != allNodes.end(); ++it) {
                    nodeViewerUi.push_back( *it );
                    std::string pluginID = (*it)->getNode()->getPluginID();
                    std::set<std::string>::iterator found = activeNodesPluginID.find(pluginID);
                    if ( found == activeNodesPluginID.end() ) {
                        activeNodesPluginID.insert(pluginID);
                        activeNodeViewerUi.push_back(*it);
                    }
                }
            }
        }
    }

    ViewerTab* tab = new ViewerTab(nodeViewerUi, activeNodeViewerUi, this, viewer, where);
    QObject::connect( tab->getViewer(), SIGNAL(imageChanged(int,bool)), this, SLOT(onViewerImageChanged(int,bool)) );
    {
        QMutexLocker l(&_imp->_viewerTabsMutex);
        _imp->_viewerTabs.push_back(tab);
    }
    where->appendTab(tab, tab);
    Q_EMIT viewersChanged();

    return tab;
} // Gui::addNewViewerTab

void
Gui::onViewerImageChanged(int texIndex,
                          bool hasImageBackend)
{
    ///notify all histograms a viewer image changed
    ViewerGL* viewer = qobject_cast<ViewerGL*>( sender() );

    if (viewer) {
        QMutexLocker l(&_imp->_histogramsMutex);
        for (std::list<Histogram*>::iterator it = _imp->_histograms.begin(); it != _imp->_histograms.end(); ++it) {
            (*it)->onViewerImageChanged(viewer, texIndex, hasImageBackend);
        }
    }
}

void
Gui::addViewerTab(ViewerTab* tab,
                  TabWidget* where)
{
    assert(tab);
    assert(where);
    {
        QMutexLocker l(&_imp->_viewerTabsMutex);
        std::list<ViewerTab*>::iterator it = std::find(_imp->_viewerTabs.begin(), _imp->_viewerTabs.end(), tab);
        if ( it == _imp->_viewerTabs.end() ) {
            _imp->_viewerTabs.push_back(tab);
        }
    }
    where->appendTab(tab, tab);
    Q_EMIT viewersChanged();
}

void
Gui::registerTab(PanelWidget* tab,
                 ScriptObject* obj)
{
    std::string name = obj->getScriptName();
    RegisteredTabs::iterator registeredTab = _imp->_registeredTabs.find(name);

    if ( registeredTab == _imp->_registeredTabs.end() ) {
        _imp->_registeredTabs.insert( std::make_pair( name, std::make_pair(tab, obj) ) );
    }
}

void
Gui::unregisterTab(PanelWidget* tab)
{
    if (getCurrentPanelFocus() == tab) {
        tab->removeClickFocus();
    }
    for (RegisteredTabs::iterator it = _imp->_registeredTabs.begin(); it != _imp->_registeredTabs.end(); ++it) {
        if (it->second.first == tab) {
            _imp->_registeredTabs.erase(it);
            break;
        }
    }
}

void
Gui::registerFloatingWindow(FloatingWidget* window)
{
    QMutexLocker k(&_imp->_floatingWindowMutex);
    std::list<FloatingWidget*>::iterator found = std::find(_imp->_floatingWindows.begin(), _imp->_floatingWindows.end(), window);

    if ( found == _imp->_floatingWindows.end() ) {
        _imp->_floatingWindows.push_back(window);
    }
}

void
Gui::unregisterFloatingWindow(FloatingWidget* window)
{
    QMutexLocker k(&_imp->_floatingWindowMutex);
    std::list<FloatingWidget*>::iterator found = std::find(_imp->_floatingWindows.begin(), _imp->_floatingWindows.end(), window);

    if ( found != _imp->_floatingWindows.end() ) {
        _imp->_floatingWindows.erase(found);
    }
}

std::list<FloatingWidget*>
Gui::getFloatingWindows() const
{
    QMutexLocker l(&_imp->_floatingWindowMutex);

    return _imp->_floatingWindows;
}

void
Gui::removeViewerTab(ViewerTab* tab,
                     bool initiatedFromNode,
                     bool deleteData)
{
    assert(tab);
    if (!tab) {
        throw std::logic_error("");
    }
    unregisterTab(tab);

    if (tab == _imp->_activeViewer) {
        _imp->_activeViewer = 0;
    }
    tab->abortRendering();
    // Every node graph (the main one, a group's) whose last selected viewer, the one its player shortcuts go to, is
    // this tab gets another viewer of its group, or none: it kept the deleted tab. The tab's group is not known here:
    // on the path that deletes it (ViewerGL::removeGUI(), from ~ViewerInstance), the tab has no viewer node any more.
    // The viewer tabs are searched, not the groups' nodes: the viewer node may be being destroyed under the lock of
    // its group's nodes.
    std::list<NodeGraph*> graphs = _imp->_groups;
    graphs.push_front( getNodeGraph() );
    for (NodeGraph * graph : graphs) {
        if ( !graph || (graph->getLastSelectedViewer() != tab) ) {
            continue;
        }
        ViewerTab* other = 0;
        NodeCollectionPtr group = graph->getGroup();
        if (group) {
            QMutexLocker l(&_imp->_viewerTabsMutex);
            for (ViewerTab * t : _imp->_viewerTabs) {
                ViewerInstance* isViewer = t->getInternalNode();
                NodePtr node = isViewer ? isViewer->getNode() : NodePtr();
                if ( (t != tab) && node && node->isActivated() && (node->getGroup() == group) ) {
                    other = t;
                    break;
                }
            }
        }
        graph->setLastSelectedViewer(other);
    }

    ViewerInstance* internalViewer = tab->getInternalNode();
    if (internalViewer) {
        if (getApp()->getLastViewerUsingTimeline() == internalViewer) {
            getApp()->discardLastViewerUsingTimeline();
        }
    }

    if (!initiatedFromNode) {
        assert(_imp->_nodeGraphArea);
        ///call the deleteNode which will call this function again when the node will be deactivated.
        NodePtr internalNode = tab->getInternalNode()->getNode();
        NodeGuiIPtr guiI = internalNode->getNodeGui();
        NodeGuiPtr gui = std::dynamic_pointer_cast<NodeGui>(guiI);
        assert(gui);
        NodeGraphI* graph_i = internalNode->getGroup()->getNodeGraph();
        assert(graph_i);
        NodeGraph* graph = dynamic_cast<NodeGraph*>(graph_i);
        assert(graph);
        if (graph) {
            graph->removeNode(gui);
        }
    } else {
        // before it is hidden: the overlays that have the keyboard focus from it get LoseFocus
        tab->notifyOverlaysViewerRemoved();
        tab->hide();


        TabWidget* container = dynamic_cast<TabWidget*>( tab->parentWidget() );
        if (container) {
            container->removeTab(tab, false);
        }

        if (deleteData) {
            QMutexLocker l(&_imp->_viewerTabsMutex);
            std::list<ViewerTab*>::iterator it = std::find(_imp->_viewerTabs.begin(), _imp->_viewerTabs.end(), tab);
            if ( it != _imp->_viewerTabs.end() ) {
                _imp->_viewerTabs.erase(it);
            }
            tab->notifyGuiClosingPublic();
            tab->deleteLater();
        }
    }
    Q_EMIT viewersChanged();
} // Gui::removeViewerTab

Histogram*
Gui::addNewHistogram(const std::string& scriptName)
{
    Histogram* h = new Histogram(this);
    QMutexLocker l(&_imp->_histogramsMutex);
    // the name of another histogram, or of any tab (a Viewer, the node graph...), is taken: registerTab() wouldn't
    // register it
    bool used = scriptName.empty() || findExistingTab(scriptName);

    for (std::list<Histogram*>::const_iterator it = _imp->_histograms.begin(); !used && it != _imp->_histograms.end(); ++it) {
        used = (*it)->getScriptName() == scriptName;
    }
    if (used) {
        std::stringstream ss;
        ss << _imp->_nextHistogramIndex;
        h->setScriptName( "histogram" + ss.str() );
        h->setLabel( "Histogram" + ss.str() );
        ++_imp->_nextHistogramIndex;
    } else {
        // the label of histogramN is HistogramN, and the next new histogram is named after it
        const std::string prefix("histogram");
        const std::string suffix = scriptName.compare(0, prefix.size(), prefix) == 0 ? scriptName.substr( prefix.size() ) : std::string();
        const bool numbered = !suffix.empty() && suffix.size() < 9 && suffix.find_first_not_of("0123456789") == std::string::npos;
        h->setScriptName(scriptName);
        h->setLabel( numbered ? "Histogram" + suffix : scriptName );
        if (numbered) {
            _imp->_nextHistogramIndex = std::max( _imp->_nextHistogramIndex, std::atoi( suffix.c_str() ) + 1 );
        }
    }
    _imp->_histograms.push_back(h);

    return h;
}

void
Gui::removeHistogram(Histogram* h)
{
    unregisterTab(h);
    QMutexLocker l(&_imp->_histogramsMutex);
    std::list<Histogram*>::iterator it = std::find(_imp->_histograms.begin(), _imp->_histograms.end(), h);

    assert( it != _imp->_histograms.end() );
    delete *it;
    _imp->_histograms.erase(it);
}

const std::list<Histogram*> &
Gui::getHistograms() const
{
    QMutexLocker l(&_imp->_histogramsMutex);

    return _imp->_histograms;
}

std::list<Histogram*>
Gui::getHistograms_mt_safe() const
{
    QMutexLocker l(&_imp->_histogramsMutex);

    return _imp->_histograms;
}

void
Gui::unregisterPane(TabWidget* pane)
{
    {
        QMutexLocker l(&_imp->_panesMutex);
        std::list<TabWidget*>::iterator found = std::find(_imp->_panes.begin(), _imp->_panes.end(), pane);

        if ( found != _imp->_panes.end() ) {
            if (_imp->_lastEnteredTabWidget == pane) {
                _imp->_lastEnteredTabWidget = 0;
            }
            _imp->_panes.erase(found);
        }

        if ( ( pane->isAnchor() ) && !_imp->_panes.empty() ) {
            _imp->_panes.front()->setAsAnchor(true);
        }
    }
    checkNumberOfNonFloatingPanes();
}

void
Gui::checkNumberOfNonFloatingPanes()
{
    QMutexLocker l(&_imp->_panesMutex);
    ///If dropping to 1 non floating pane, make it non closable:floatable
    int nbNonFloatingPanes;
    TabWidget* nonFloatingPane = _imp->getOnly1NonFloatingPane(nbNonFloatingPanes);

    ///When there's only 1 tab left make it closable/floatable again
    if (nbNonFloatingPanes == 1) {
        assert(nonFloatingPane);
        nonFloatingPane->setClosable(false);
    } else {
        for (std::list<TabWidget*>::iterator it = _imp->_panes.begin(); it != _imp->_panes.end(); ++it) {
            (*it)->setClosable(true);
        }
    }
}

void
Gui::registerPane(TabWidget* pane)
{
    {
        QMutexLocker l(&_imp->_panesMutex);
        bool hasAnchor = false;

        for (std::list<TabWidget*>::iterator it = _imp->_panes.begin(); it != _imp->_panes.end(); ++it) {
            if ( (*it)->isAnchor() ) {
                hasAnchor = true;
                break;
            }
        }
        std::list<TabWidget*>::iterator found = std::find(_imp->_panes.begin(), _imp->_panes.end(), pane);

        if ( found == _imp->_panes.end() ) {
            if ( _imp->_panes.empty() ) {
                _imp->_leftRightSplitter->addWidget(pane);
                pane->setClosable(false);
            }
            _imp->_panes.push_back(pane);

            if (!hasAnchor) {
                pane->setAsAnchor(true);
            }
        }
    }
    checkNumberOfNonFloatingPanes();
}

void
Gui::registerSplitter(Splitter* s)
{
    QMutexLocker l(&_imp->_splittersMutex);
    std::list<Splitter*>::iterator found = std::find(_imp->_splitters.begin(), _imp->_splitters.end(), s);

    if ( found == _imp->_splitters.end() ) {
        _imp->_splitters.push_back(s);
    }
}

void
Gui::unregisterSplitter(Splitter* s)
{
    QMutexLocker l(&_imp->_splittersMutex);
    std::list<Splitter*>::iterator found = std::find(_imp->_splitters.begin(), _imp->_splitters.end(), s);

    if ( found != _imp->_splitters.end() ) {
        _imp->_splitters.erase(found);
    }
}

void
Gui::registerPyPanel(NATRON_PYTHON_NAMESPACE::PyPanel* panel,
                     const std::string & pythonFunction)
{
    QMutexLocker l(&_imp->_pyPanelsMutex);
    std::map<NATRON_PYTHON_NAMESPACE::PyPanel*, std::string>::iterator found = _imp->_userPanels.find(panel);

    if ( found == _imp->_userPanels.end() ) {
        _imp->_userPanels.insert( std::make_pair(panel, pythonFunction) );
    }
}

void
Gui::unregisterPyPanel(NATRON_PYTHON_NAMESPACE::PyPanel* panel)
{
    QMutexLocker l(&_imp->_pyPanelsMutex);
    std::map<NATRON_PYTHON_NAMESPACE::PyPanel*, std::string>::iterator found = _imp->_userPanels.find(panel);

    if ( found != _imp->_userPanels.end() ) {
        _imp->_userPanels.erase(found);
    }
}

std::map<NATRON_PYTHON_NAMESPACE::PyPanel*, std::string>
Gui::getPythonPanels() const
{
    QMutexLocker l(&_imp->_pyPanelsMutex);

    return _imp->_userPanels;
}

PanelWidget*
Gui::findExistingTab(const std::string & name) const
{
    RegisteredTabs::const_iterator it = _imp->_registeredTabs.find(name);

    if ( it != _imp->_registeredTabs.end() ) {
        return it->second.first;
    } else {
        return NULL;
    }
}

void
Gui::findExistingTab(const std::string & name,
                     PanelWidget** w,
                     ScriptObject** o) const
{
    RegisteredTabs::const_iterator it = _imp->_registeredTabs.find(name);

    if ( it != _imp->_registeredTabs.end() ) {
        *w = it->second.first;
        *o = it->second.second;
    } else {
        *w = 0;
        *o = 0;
    }
}

ToolButton*
Gui::findExistingToolButton(const QString & label) const
{
    for (U32 i = 0; i < _imp->_toolButtons.size(); ++i) {
        if (_imp->_toolButtons[i]->getLabel() == label) {
            return _imp->_toolButtons[i];
        }
    }

    return NULL;
}

void
Gui::sortAllPluginsToolButtons()
{
    for (U32 i = 0; i < _imp->_toolButtons.size(); ++i) {
        _imp->_toolButtons[i]->sortChildren();
    }
}

static void
findOrCreateToolButtonRecursive(Gui* gui,
                                const PluginGroupNodePtr& n)
{
    gui->findOrCreateToolButton(n);
    const std::list<PluginGroupNodePtr>& children = n->getChildren();
    for (std::list<PluginGroupNodePtr>::const_iterator it = children.begin(); it != children.end(); ++it) {
        findOrCreateToolButtonRecursive(gui, *it);
    }
}

void
Gui::createPluginsToolButtons()
{
    const std::list<PluginGroupNodePtr>& topLevel = appPTR->getTopLevelPluginsToolButtons();
    for (std::list<PluginGroupNodePtr>::const_iterator it = topLevel.begin(); it != topLevel.end(); ++it) {
        findOrCreateToolButtonRecursive(this, *it);
    }
    sortAllPluginsToolButtons();
}

void
Gui::rebuildPluginsToolButtons()
{
    assert( QThread::currentThread() == qApp->thread() );
    // Deleted later, not now: a caller may be a slot of one of these menus, or run while one is open.
    // The tool bar's buttons (QToolBar::addWidget()'s actions, which delete their button).
    const QList<QAction*> toolBarActions = _imp->_toolBox->actions();
    for (QAction * action : toolBarActions) {
        _imp->_toolBox->removeAction(action);
        action->deleteLater();
    }
    _imp->_toolButtonMenuOpened = 0;
    for (std::size_t i = 0; i < _imp->_toolButtons.size(); ++i) {
        _imp->_toolButtons[i]->deleteMenuAndActionLater();
        _imp->_toolButtons[i]->deleteLater();
    }
    _imp->_toolButtons.clear();
    createPluginsToolButtons();
    addToolButttonsToToolBar();
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

// the icons of the button of a plug-in or plug-in group, in the toolbar and in the menus
void
getToolButtonIcons(const PluginGroupNodePtr & plugin,
                   QIcon* toolButtonIcon,
                   QIcon* menuIcon)
{
    *toolButtonIcon = *menuIcon = QIcon();
    if ( !plugin->getIconPath().isEmpty() && QFile::exists( plugin->getIconPath() ) ) {
        QPixmap pix( plugin->getIconPath() );
        GuiApplicationManager::adjustIconToAppearance(&pix);
        int menuSize = TO_DPIX(NATRON_MEDIUM_BUTTON_ICON_SIZE);
        int toolButtonSize = !plugin->hasParent() ? TO_DPIX(NATRON_TOOL_BUTTON_ICON_SIZE) : TO_DPIX(NATRON_MEDIUM_BUTTON_ICON_SIZE);
        QPixmap menuPix = pix, toolbuttonPix = pix;
        if ( (std::max( menuPix.width(), menuPix.height() ) != menuSize) && !menuPix.isNull() ) {
            menuPix = menuPix.scaled(menuSize, menuSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        if ( (std::max( toolbuttonPix.width(), toolbuttonPix.height() ) != toolButtonSize) && !toolbuttonPix.isNull() ) {
            toolbuttonPix = toolbuttonPix.scaled(toolButtonSize, toolButtonSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        menuIcon->addPixmap(menuPix);
        toolButtonIcon->addPixmap(toolbuttonPix);
    } else {
        //add the default group icon only if it has no parent
        if ( !plugin->hasParent() ) {
            QPixmap toolbuttonPix, menuPix;
            getPixmapForGrouping( &toolbuttonPix, TO_DPIX(NATRON_TOOL_BUTTON_ICON_SIZE), plugin->getLabel() );
            toolButtonIcon->addPixmap(toolbuttonPix);
            getPixmapForGrouping( &menuPix, TO_DPIX(NATRON_TOOL_BUTTON_ICON_SIZE), plugin->getLabel() );
            menuIcon->addPixmap(menuPix);
        }
    }
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

void
Gui::refreshToolButtonIcons()
{
    const QList<QToolButton*> toolbarButtons = _imp->_toolBox ? _imp->_toolBox->findChildren<QToolButton*>() : QList<QToolButton*>();
    for (ToolButton* tool : _imp->_toolButtons) {
        QIcon toolButtonIcon, menuIcon;
        getToolButtonIcons(tool->getPluginToolButton(), &toolButtonIcon, &menuIcon);
        tool->setIcons(toolButtonIcon, menuIcon);
        // a group has a menu (findOrCreateToolButton()), a plug-in an action
        if ( tool->getPluginToolButton()->getChildren().empty() ) {
            if ( tool->getAction() ) {
                tool->getAction()->setIcon(menuIcon);
            }
            continue;
        }
        QMenu* menu = tool->getMenu();
        menu->setIcon(menuIcon);
        for (QToolButton* button : toolbarButtons) {
            if (button->menu() == menu) {
                button->setIcon(toolButtonIcon);
            }
        }
    }
}

ToolButton*
Gui::findOrCreateToolButton(const PluginGroupNodePtr & plugin)
{
    if ( !plugin->getIsUserCreatable() && plugin->getChildren().empty() ) {
        return 0;
    }

    for (U32 i = 0; i < _imp->_toolButtons.size(); ++i) {
        if (_imp->_toolButtons[i]->getPluginToolButton() == plugin) {
            return _imp->_toolButtons[i];
        }
    }

    //first-off create the tool-button's parent, if any
    ToolButton* parentToolButton = NULL;
    if ( plugin->hasParent() ) {
        assert(plugin->getParent() != plugin);
        if (plugin->getParent() != plugin) {
            parentToolButton = findOrCreateToolButton( plugin->getParent() );
        }
    }

    QIcon toolButtonIcon, menuIcon;
    getToolButtonIcons(plugin, &toolButtonIcon, &menuIcon);
    //if the tool-button has no children, this is a leaf, we must create an action
    bool isLeaf = false;
    if ( plugin->getChildren().empty() ) {
        isLeaf = true;
        //if the plugin has no children and no parent, put it in the "others" group
        if ( !plugin->hasParent() ) {
            ToolButton* othersGroup = findExistingToolButton( QString::fromUtf8(PLUGIN_GROUP_DEFAULT) );
            QStringList grouping( QString::fromUtf8(PLUGIN_GROUP_DEFAULT) );
            QStringList iconGrouping( QString::fromUtf8(PLUGIN_GROUP_DEFAULT_ICON_PATH) );
            PluginGroupNodePtr othersToolButton =
                appPTR->findPluginToolButtonOrCreate(grouping,
                                                     QString::fromUtf8(PLUGIN_GROUP_DEFAULT),
                                                     iconGrouping,
                                                     QString::fromUtf8(PLUGIN_GROUP_DEFAULT_ICON_PATH),
                                                     1,
                                                     0,
                                                     true);
            othersToolButton->tryAddChild(plugin);

            //if the othersGroup doesn't exist, create it
            if (!othersGroup) {
                othersGroup = findOrCreateToolButton(othersToolButton);
            }
            parentToolButton = othersGroup;
        }
    }
    ToolButton* pluginsToolButton = new ToolButton(getApp(), plugin, plugin->getID(), plugin->getMajorVersion(),
                                                   plugin->getMinorVersion(),
                                                   plugin->getLabel(), toolButtonIcon, menuIcon);

    if (isLeaf) {
        QString pluginLabelText = plugin->getNotHighestMajorVersion() ? plugin->getLabelVersionMajorEncoded() : plugin->getLabel();
        // see doc of QMenubar: convert & to &&
        pluginLabelText.replace(QString::fromUtf8("&"), QString::fromUtf8("&&"));
        assert(parentToolButton);
        QAction* action = new QAction(this);
        action->setText(pluginLabelText);
        action->setIcon( pluginsToolButton->getMenuIcon() );
        QObject::connect( action, SIGNAL(triggered()), pluginsToolButton, SLOT(onTriggered()) );
        pluginsToolButton->setAction(action);
    } else {
        Menu* menu = new Menu(this);
        //menu->setFont( QFont(appFont,appFontSize) );
        QString pluginsToolButtonTitle = pluginsToolButton->getLabel();
        // see doc of QMenubar: convert & to &&
        pluginsToolButtonTitle.replace(QString::fromUtf8("&"), QString::fromUtf8("&&"));
        menu->setTitle(pluginsToolButtonTitle);
        menu->setIcon(menuIcon);
        pluginsToolButton->setMenu(menu);
        pluginsToolButton->setAction( menu->menuAction() );
    }

    //if it has a parent, add the new tool button as a child
    if (parentToolButton) {
        parentToolButton->tryAddChild(pluginsToolButton);
    }
    _imp->_toolButtons.push_back(pluginsToolButton);

    return pluginsToolButton;
} // findOrCreateToolButton

std::list<ToolButton*>
Gui::getToolButtonsOrdered() const
{
    ///First-off find the tool buttons that should be ordered
    ///and put in another list the rest
    std::list<ToolButton*> namedToolButtons;
    std::list<ToolButton*> otherToolButtons;

    for (int n = 0; n < NAMED_PLUGIN_GROUP_NO; ++n) {
        for (U32 i = 0; i < _imp->_toolButtons.size(); ++i) {
            if ( _imp->_toolButtons[i]->hasChildren() && !_imp->_toolButtons[i]->getPluginToolButton()->hasParent() ) {
                std::string toolButtonName = _imp->_toolButtons[i]->getLabel().toStdString();

                if (n == 0) {
                    ///he first time register unnamed buttons
                    bool isNamedToolButton = false;
                    for (int j = 0; j < NAMED_PLUGIN_GROUP_NO; ++j) {
                        if (toolButtonName == namedGroupsOrdered[j]) {
                            isNamedToolButton = true;
                            break;
                        }
                    }
                    if (!isNamedToolButton) {
                        otherToolButtons.push_back(_imp->_toolButtons[i]);
                    }
                }
                if (toolButtonName == namedGroupsOrdered[n]) {
                    namedToolButtons.push_back(_imp->_toolButtons[i]);
                }
            }
        }
    }
    namedToolButtons.insert( namedToolButtons.end(), otherToolButtons.begin(), otherToolButtons.end() );

    return namedToolButtons;
}

void
Gui::addToolButttonsToToolBar()
{
    std::list<ToolButton*> orederedToolButtons = getToolButtonsOrdered();

    for (std::list<ToolButton*>::iterator it = orederedToolButtons.begin(); it != orederedToolButtons.end(); ++it) {
        _imp->addToolButton(*it);
    }
}

void
Gui::setToolButtonMenuOpened(QToolButton* button)
{
    _imp->_toolButtonMenuOpened = button;
}

QToolButton*
Gui::getToolButtonMenuOpened() const
{
    return _imp->_toolButtonMenuOpened;
}

AppInstancePtr
Gui::createNewProject()
{
    CLArgs cl;
    // GuiAppInstance::load() already runs the onProjectCreated callback for the new project (#489)
    AppInstancePtr app = appPTR->newAppInstance(cl, false);

    return app;
}

void
Gui::newProject()
{
    createNewProject();
}

void
Gui::openProject()
{
    std::vector<std::string> filters;

    filters.push_back(NATRON_PROJECT_FILE_EXT);
    filters.push_back("py"); // a project saved as a Python script (see Project::saveProjectAsPython())
    std::string selectedFile =  popOpenFileDialog( false, filters, _imp->_lastLoadProjectOpenedDir.toStdString(), false );

    if ( !selectedFile.empty() ) {
        std::string patternCpy = selectedFile;
        std::string path = SequenceParsing::removePath(patternCpy);
        _imp->_lastLoadProjectOpenedDir = QString::fromUtf8( path.c_str() );
        AppInstancePtr appInstance = openProjectInternal(selectedFile, true);
        Q_UNUSED(appInstance);
    }
}

AppInstancePtr
Gui::openProject(const std::string & filename,
                 const std::optional<MissingPluginsActionEnum>& missingPluginsAction)
{
    return openProjectInternal(filename, true, missingPluginsAction);
}

AppInstancePtr
Gui::openProjectInternal(const std::string & absoluteFileName,
                         bool attemptToLoadAutosave,
                         const std::optional<MissingPluginsActionEnum>& missingPluginsAction)
{
    QFileInfo file( QString::fromUtf8( absoluteFileName.c_str() ) );

    if ( !file.exists() ) {
        return AppInstancePtr();
    }
    QString fileUnPathed = file.fileName();
    QString path = file.path() + QLatin1Char('/');


    int openedProject = appPTR->isProjectAlreadyOpened(absoluteFileName);

    if (openedProject != -1) {
        AppInstancePtr instance = appPTR->getAppInstance(openedProject);
        if (instance) {
            GuiAppInstance* guiApp = dynamic_cast<GuiAppInstance*>( instance.get() );
            if (guiApp) {
                if ( !GuiApplicationManager::isGuiTestNoFocus() ) {
                    guiApp->getGui()->activateWindow();
                }

                return instance;
            }
        }
    }

    AppInstancePtr ret;
    ProjectPtr project = getApp()->getProject();
    ///if the current graph has no value, just load the project in the same window
    if ( project->isGraphWorthLess() ) {
        bool ok = project->loadProject(path, fileUnPathed, false, attemptToLoadAutosave, missingPluginsAction);
        if (ok) {
            ret = _imp->_appInstance.lock();
        }
    } else {
        ret = GuiAppInstance::loadProjectInNewWindow(path, fileUnPathed, false, attemptToLoadAutosave, missingPluginsAction);
    }

    updateRecentFiles( QString::fromUtf8( absoluteFileName.c_str() ) );

    return ret;
} // Gui::openProjectInternal

bool
Gui::saveProject(ProjectFileFormatEnum format)
{
    // From another thread (App.saveProject() in a render callback, a Python thread), the same save, without what only
    // the main thread may do: the kept edits of the fields and the wait cursor; the recent files are updated later, on
    // the main thread (updateRecentFiles()), and the lock question waits for it (Gui::questionDialog()).
    const bool isMainThread = ( QThread::currentThread() == qApp->thread() );
    if (isMainThread) {
        KnobSpinBox::endKeptEditsOfProject( getApp().get() ); // this project's kept edits are saved
    }
    ProjectPtr project = getApp()->getProject();

    if ( project->hasProjectBeenSavedByUser() ) {
        QString projectFilename = project->getProjectFilename();
        QString projectPath = project->getProjectPath();

        if ( !_imp->checkProjectLockAndWarn(projectPath, projectFilename) ) {
            return false;
        }

        bool ret;
        {
            std::optional<SaveWaitCursor> waitCursor;
            if (isMainThread) {
                waitCursor.emplace();
            }
            ret = project->saveProject(projectPath, projectFilename, 0, format);
        }

        ///update the open recents
        if ( !projectPath.endsWith( QLatin1Char('/') ) ) {
            projectPath.append( QLatin1Char('/') );
        }
        if (ret) {
            QString file = projectPath + projectFilename;
            updateRecentFiles(file);
        }

        return ret;
    } else {
        return saveProjectAs(format);
    }
}

bool
Gui::saveProjectAs(const std::string& filename)
{
    return saveProjectAs(filename, eProjectFileFormatNone);
}

bool
Gui::saveProjectAs(const std::string& filename,
                   ProjectFileFormatEnum format)
{
    // from another thread, as Gui::saveProject()
    const bool isMainThread = ( QThread::currentThread() == qApp->thread() );
    if (isMainThread) {
        KnobSpinBox::endKeptEditsOfProject( getApp().get() ); // this project's kept edits are saved
    }
    std::string fileCopy = filename;
    ProjectPtr project = getApp()->getProject();
    const QString fileName = QString::fromUtf8( fileCopy.c_str() );

    // As the save dialog (FileSystemModel::addFileExtension()): "comp.v003" -> "comp.v003.ntp", "comp.NTP" is kept.
    // A Python project keeps its name, as in NatronRenderer (see Project::getFileFormatForSave()).
    if ( ( project->getFileFormatForSave(fileName, format) != eProjectFileFormatPython ) &&
         ( QFileInfo(fileName).suffix().compare(QString::fromUtf8(NATRON_PROJECT_FILE_EXT), Qt::CaseInsensitive) != 0 ) ) {
        fileCopy.append("." NATRON_PROJECT_FILE_EXT);
    }
    // the folder as the project saves it (absolute, clean): a bare or relative name (App.saveProjectAs("p.ntp") in the
    // Script Editor) is in the working directory, for the lock, the last folder and the recent files too
    std::string path = QDir::cleanPath( QFileInfo( QString::fromUtf8( fileCopy.c_str() ) ).absolutePath() ).toStdString();
    if ( path.empty() || (path[path.size() - 1] != '/') ) {
        path += '/';
    }
    SequenceParsing::removePath(fileCopy);

    if ( !_imp->checkProjectLockAndWarn( QString::fromUtf8( path.c_str() ), QString::fromUtf8( fileCopy.c_str() ) ) ) {
        return false;
    }
    const QString lastDir = QString::fromUtf8( path.c_str() );
    if (isMainThread) {
        _imp->_lastSaveProjectOpenedDir = lastDir;
    } else {
        // read by the dialogs of the main thread
        QMetaObject::invokeMethod(this, [this, lastDir]() { _imp->_lastSaveProjectOpenedDir = lastDir; }, Qt::QueuedConnection);
    }

    bool ret;
    {
        std::optional<SaveWaitCursor> waitCursor;
        if (isMainThread) {
            waitCursor.emplace();
        }
        // the format becomes the format of the project if the save succeeds
        ret = project->saveProject(QString::fromUtf8( path.c_str() ), QString::fromUtf8( fileCopy.c_str() ), 0, format);
    }

    if (ret) {
        QString filePath = QString::fromUtf8( path.c_str() ) + QString::fromUtf8( fileCopy.c_str() );
        updateRecentFiles(filePath);
    }

    return ret;
}

bool
Gui::saveProjectAs(ProjectFileFormatEnum defaultFormat)
{
    if ( QThread::currentThread() != qApp->thread() ) {
        // App.saveProject() of a project that has no file yet, from another thread: no dialog there, nothing saved
        const QString message = tr("The project has no file yet: from another thread than the main thread, it is saved only "
                                   "with a file name (App.saveProjectAs()).");
        std::cerr << "ERROR: " << tr("Save").toStdString() << ": " << message.toStdString() << std::endl;
        appPTR->writeToErrorLog_mt_safe( tr("Save"), QDateTime::currentDateTime(), message, false, LogEntry::LogEntryColor(), true /*printed*/ );

        return false;
    }
    std::vector<std::string> filter;
    ProjectPtr project = getApp()->getProject();
    if (defaultFormat == eProjectFileFormatNone) {
        defaultFormat = project->getFileFormatForSave();
    }

    // the extension of the default format first: the dialog adds it to a name without an extension
    filter.push_back(NATRON_PROJECT_FILE_EXT);
    filter.insert( (defaultFormat == eProjectFileFormatPython) ? filter.begin() : filter.end(), "py" );
    // Start in the directory of the current project if it has one and it is writable (not e.g. a read-only
    // template folder), else in the last directory used to save a project (#343)
    QString initialDir = _imp->_lastSaveProjectOpenedDir;
    if ( project->hasProjectBeenSavedByUser() && !project->getProjectPath().isEmpty() &&
         QFileInfo( project->getProjectPath() ).isWritable() ) {
        initialDir = project->getProjectPath();
    }

    // The file format choice. It defaults to the format of the project, or to the preference for a new project.
    QWidget* formatWidget = new QWidget;
    QHBoxLayout* formatLayout = new QHBoxLayout(formatWidget);
    formatLayout->setContentsMargins(0, 0, 0, 0);
    Label* formatLabel = new Label(tr("File format:"), formatWidget);
    formatLayout->addWidget(formatLabel);
    ComboBox* formatCombo = new ComboBox(formatWidget);
    formatCombo->setObjectName( QString::fromUtf8("projectFileFormat") );
    const QString appName = QString::fromUtf8(NATRON_APPLICATION_NAME);
    const QString binaryHint = tr("Binary: faster to save and to parse, and smaller. Needs %1 2.6 or later.").arg(appName);
    const QString textHint = tr("Text (XML): human-readable and diffable. %1 2.5 and earlier cannot open the projects saved by %1 2.6.").arg(appName);
    const QString pythonHint = tr("Python script (.py): a script that rebuilds the project, easy to read, diff and generate. "
                                  "It keeps the node positions, sizes and colours, but not the window layout, the viewer "
                                  "settings or the node graph zoom. Needs %1 2.6 or later.").arg(appName);
    // the entries, in the order of the menu
    struct FormatEntry
    {
        ProjectFileFormatEnum format;
        QString label;
        QString hint;
    };
    const std::vector<FormatEntry> entries = {
        { eProjectFileFormatBinary, tr("Binary"), binaryHint },
        { eProjectFileFormatText, tr("Text (XML)"), textHint },
        { eProjectFileFormatPython, tr("Python script"), pythonHint },
    };
    QString toolTip = tr("The format of the project file.");
    for (const FormatEntry& entry : entries) {
        formatCombo->addItem( entry.label, QIcon(), QKeySequence(), entry.hint );
        toolTip += QLatin1Char('\n') + entry.hint;
        if (entry.format == defaultFormat) {
            formatCombo->setCurrentIndex_no_emit(formatCombo->count() - 1);
        }
    }
    toolTip += QLatin1Char('\n') + tr("The project keeps this format: later saves use it. Auto-saves are always binary.");
    formatCombo->setToolTip( NATRON_NAMESPACE::convertFromPlainText(toolTip, NATRON_NAMESPACE::WhiteSpaceNormal) );
    formatLayout->addWidget(formatCombo);

    // the dialog owns formatWidget: read the choice before it returns
    ProjectFileFormatEnum format = defaultFormat;
    QObject::connect( formatCombo, static_cast<void (ComboBox::*)(int)>(&ComboBox::currentIndexChanged), formatWidget, [&format, &entries](int i) {
        format = entries[i].format;
    } );
    std::string outFile = popSaveFileDialog( false, filter, initialDir.toStdString(), false, formatWidget );
    if ( outFile.empty() ) {
        return false;
    }
    // The dialog adds the extension of its file type menu, which may be that of the other kind of format
    // ("comp" -> "comp.py" -> "comp.ntp" when Binary is chosen after the dialog opened for a Python project).
    // It asked about replacing the file it showed, not this one, which may be another project.
    const QString shownName = QString::fromUtf8( outFile.c_str() );
    const QString name = withProjectFileExtension(shownName, format);
    if (name != shownName) {
        if ( QFile::exists(name) &&
             ( Dialogs::questionDialog( tr("Save").toStdString(), tr("%1 already exists.\nDo you want to replace it?").arg(name).toStdString(), false,
                                        StandardButtons(eStandardButtonYes | eStandardButtonNo), eStandardButtonNo ) != eStandardButtonYes ) ) {
            return false;
        }
        outFile = name.toStdString();
    }

    return saveProjectAs(outFile, format);
}

void
Gui::saveAndIncrVersion()
{
    KnobSpinBox::endKeptEditsOfProject( getApp().get() ); // this project's kept edits are saved
    ProjectPtr project = getApp()->getProject();
    if ( !project->hasProjectBeenSavedByUser() ) {
        // no file yet, so no version to increment: ask for the file, as Save does (the project path was empty, and
        // Untitled_001.ntp went to the working directory)
        saveProjectAs();

        return;
    }
    QString path = project->getProjectPath();
    QString name = project->getProjectFilename();
    int currentVersion = 0;
    int versionDigits = 3; // at least three digits, else as many as the current version has (comp_0009 -> comp_0010)
    int positionToInsertVersion;
    bool mustAppendFileExtension = false;

    // extension is everything after the last '.'
    int lastDotPos = name.lastIndexOf( QLatin1Char('.') );

    if (lastDotPos == -1) {
        positionToInsertVersion = name.size();
        mustAppendFileExtension = true;
    } else {
        //Extract the current version number if any
        QString versionStr;
        int i = lastDotPos - 1;
        while ( i >= 0 && name.at(i).isDigit() ) {
            versionStr.prepend( name.at(i) );
            --i;
        }

        ++i; //move back the head to the first digit

        if ( !versionStr.isEmpty() ) {
            name.remove( i, versionStr.size() );
            // if the version number is preceded by a '_', remove it too
            if ( (i >= 1) && ( name.at(i - 1) == QLatin1Char('_') ) ) {
                --i;
                name.remove(i, 1);
            }
            currentVersion = versionStr.toInt();
            versionDigits = std::max( versionDigits, (int)versionStr.size() );
        }

        positionToInsertVersion = i;
    }

    // the version after the newest one whose file exists, whatever its number of digits: an existing version (e.g.
    // comp_002.ntp, made from comp_001.ntp before comp_001.ntp was opened again) is never overwritten
    const QString prefix = name.left(positionToInsertVersion) + QLatin1Char('_');
    const QString suffix = name.mid(positionToInsertVersion) + ( mustAppendFileExtension ? QString::fromUtf8("." NATRON_PROJECT_FILE_EXT) : QString() );
    // (no name filter: the brackets of a name such as shot[A]_001.ntp are wildcards there)
    const QStringList existing = QDir(path).entryList(QDir::Files);
    for (const QString& file : existing) {
        if ( ( file.size() <= prefix.size() + suffix.size() ) || !file.startsWith(prefix) || !file.endsWith(suffix) ) {
            continue;
        }
        const QString digits = file.mid( prefix.size(), file.size() - prefix.size() - suffix.size() );
        bool isNumber = true;
        for (const QChar& c : digits) {
            isNumber = isNumber && c.isDigit();
        }
        if (isNumber) {
            currentVersion = std::max( currentVersion, digits.toInt() );
        }
    }
    // and never over a file that exists (e.g. Comp_002.ntp on a file system that ignores case)
    do {
        ++currentVersion;
        name = prefix + QString::number(currentVersion).rightJustified( versionDigits, QLatin1Char('0') ) + suffix;
    } while ( QDir(path).exists(name) );

    bool ret;
    {
        SaveWaitCursor waitCursor;
        ret = project->saveProject(path, name, 0);
    }
    if (ret) {
        // the project path ends with a separator: path + '/' + name gave "dir//comp_001.ntp", a second entry of the
        // file in the recent files once it was saved again
        updateRecentFiles( QDir(path).filePath(name) );
    }
} // Gui::saveAndIncrVersion

void
Gui::createNewViewer()
{
    NodeGraph* graph = _imp->_lastFocusedGraph ? _imp->_lastFocusedGraph : _imp->_nodeGraphArea;

    assert(graph);
    if (!graph) {
        throw std::logic_error("");
    }
    CreateNodeArgs args(PLUGINID_NATRON_VIEWER, graph->getGroup() );
    ignore_result( getApp()->createNode(args) );
}

NodePtr
Gui::createReader()
{
    NodePtr ret;
    std::vector<std::string> filters;

    appPTR->getSupportedReaderFileFormats(&filters);

    std::string pattern = popOpenFileDialog( true, filters, _imp->_lastLoadSequenceOpenedDir.toStdString(), true );
    if ( !pattern.empty() ) {
        NodeGraph* graph = 0;
        if (_imp->_lastFocusedGraph) {
            graph = _imp->_lastFocusedGraph;
        } else {
            graph = _imp->_nodeGraphArea;
        }
        NodeCollectionPtr group = graph->getGroup();
        assert(group);

        CreateNodeArgs args(PLUGINID_NATRON_READ, group);
        ret = getApp()->createReader(pattern, args);
    }

    return ret;
} // Gui::createReader

NodePtr
Gui::createWriter()
{
    NodePtr ret;
    std::vector<std::string> filters;

    appPTR->getSupportedWriterFileFormats(&filters);

    std::string file;
    bool useDialogForWriters = appPTR->getCurrentSettings()->isFileDialogEnabledForNewWriters();
    if (useDialogForWriters) {
        file = popSaveFileDialog( true, filters, _imp->_lastSaveSequenceOpenedDir.toStdString(), true );
        if ( file.empty() ) {
            return NodePtr();
        }
    }


    if ( !file.empty() ) {
        std::string patternCpy = file;
        std::string path = SequenceParsing::removePath(patternCpy);
        _imp->_lastSaveSequenceOpenedDir = QString::fromUtf8( path.c_str() );
    }

    NodeGraph* graph = 0;
    if (_imp->_lastFocusedGraph) {
        graph = _imp->_lastFocusedGraph;
    } else {
        graph = _imp->_nodeGraphArea;
    }
    NodeCollectionPtr group = graph->getGroup();
    assert(group);

    CreateNodeArgs args(PLUGINID_NATRON_WRITE, group);
    ret =  getApp()->createWriter(file, args);


    return ret;
}

std::string
Gui::popOpenFileDialog(bool sequenceDialog,
                       const std::vector<std::string> & initialfilters,
                       const std::string & initialDir,
                       bool allowRelativePaths)
{
    if ( appPTR->isDialogsDisabled() ) {
        // --no-dialogs: the file dialog counts as cancelled
        Dialogs::printDismissedDialog( tr("Open").toStdString(), tr("File dialog not shown, cancelled.").toStdString() );

        return std::string();
    }
    SequenceFileDialog dialog(this, initialfilters, sequenceDialog, SequenceFileDialog::eFileDialogModeOpen, initialDir, this, allowRelativePaths);

    if ( dialog.exec() ) {
        if (sequenceDialog) {
            _imp->_lastLoadSequenceOpenedDir = dialog.currentDirectory().absolutePath();
        } else {
            _imp->_lastLoadProjectOpenedDir = dialog.currentDirectory().absolutePath();
        }
        return dialog.selectedFiles();
    } else {
        return std::string();
    }
}

std::string
Gui::openImageSequenceDialog()
{
    std::vector<std::string> filters;

    appPTR->getSupportedReaderFileFormats(&filters);

    return popOpenFileDialog(true, filters, _imp->_lastLoadSequenceOpenedDir.toStdString(), true);
}

std::string
Gui::saveImageSequenceDialog()
{
    std::vector<std::string> filters;

    appPTR->getSupportedWriterFileFormats(&filters);

    return popSaveFileDialog(true, filters, _imp->_lastSaveSequenceOpenedDir.toStdString(), true);
}

std::string
Gui::popSaveFileDialog(bool sequenceDialog,
                       const std::vector<std::string> & initialfilters,
                       const std::string & initialDir,
                       bool allowRelativePaths,
                       QWidget* extraWidget)
{
    if ( appPTR->isDialogsDisabled() ) {
        // --no-dialogs: the file dialog counts as cancelled (e.g. Save As for an untitled project)
        Dialogs::printDismissedDialog( tr("Save").toStdString(), tr("File dialog not shown, cancelled.").toStdString() );
        delete extraWidget;

        return std::string();
    }
    SequenceFileDialog dialog(this, initialfilters, sequenceDialog, SequenceFileDialog::eFileDialogModeSave, initialDir, this, allowRelativePaths);
    if (extraWidget) {
        dialog.addSelectionLineWidget(extraWidget);
    }

    if ( dialog.exec() ) {
        if (sequenceDialog) {
            _imp->_lastSaveSequenceOpenedDir = dialog.currentDirectory().absolutePath();
        } else {
            _imp->_lastSaveProjectOpenedDir = dialog.currentDirectory().absolutePath();
        }

        return dialog.filesToSave();
    } else {
        return "";
    }
}

void
Gui::autoSave()
{
    getApp()->getProject()->autoSave();
}

int
Gui::saveWarning()
{
    if ( !getApp()->getProject()->isSaveUpToDate() ) {
        if ( appPTR->isDialogsDisabled() ) {
            // --no-dialogs: do not save. The default answer, Save, would open the Save As
            // file dialog for an untitled project, which would block a script.
            Dialogs::printDismissedDialog( NATRON_APPLICATION_NAME, tr("Save changes to %1? Answered Discard.").arg( getApp()->getProject()->getProjectFilename() ).toStdString() );

            return 1;
        }
        StandardButtonEnum ret =  Dialogs::questionDialog(NATRON_APPLICATION_NAME, tr("Save changes to %1?").arg( getApp()->getProject()->getProjectFilename() ).toStdString(),
                                                          false,
                                                          StandardButtons(eStandardButtonSave | eStandardButtonDiscard | eStandardButtonCancel), eStandardButtonSave);
        if ( (ret == eStandardButtonEscape) || (ret == eStandardButtonCancel) ) {
            return 2;
        } else if (ret == eStandardButtonDiscard) {
            return 1;
        } else {
            return 0;
        }
    }

    return -1;
}

void
Gui::loadProjectGui(bool isAutosave, boost::archive::xml_iarchive & obj) const
{
    assert(_imp->_projectGui);
    _imp->_projectGui->load(isAutosave, obj);
}

void
Gui::loadProjectGui(bool isAutosave, PortableBinaryIArchive & obj) const
{
    assert(_imp->_projectGui);
    _imp->_projectGui->load(isAutosave, obj);
}

void
Gui::loadProjectGui(const ProjectGuiSerialization& obj) const
{
    assert(_imp->_projectGui);
    _imp->_projectGui->restore(false, obj);
}

void
Gui::saveProjectGui(boost::archive::xml_oarchive & archive)
{
    assert(_imp->_projectGui);
    _imp->_projectGui->save(archive);
}

void
Gui::saveProjectGui(PortableBinaryOArchive & archive)
{
    assert(_imp->_projectGui);
    _imp->_projectGui->save(archive);
}

bool
Gui::isAboutToClose() const
{
    QMutexLocker l(&_imp->aboutToCloseMutex);

    return _imp->_aboutToClose;
}

NATRON_NAMESPACE_EXIT

