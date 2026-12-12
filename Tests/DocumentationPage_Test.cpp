/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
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

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <QtCore/QString>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/DocumentationPage.h"
#include "Engine/EffectInstance.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"

// The plain page of the documentation that Natron writes at run time (Engine/DocumentationPage.h):
// the plug-in pages, the Preferences page and the node group pages of the documentation server.

NATRON_NAMESPACE_USING

namespace {

QString
s(const char* utf8)
{
    return QString::fromUtf8(utf8);
}

// a page of the plain frame: the shared style sheet, the search form, no Sphinx theme
void
expectPlainPage(const QString& html,
                const QString& root)
{
    EXPECT_TRUE( html.startsWith( s("<!DOCTYPE html>") ) );
    EXPECT_TRUE( html.contains( s("<body class=\"natron-plain\">") ) );
    EXPECT_TRUE( html.contains( s("href=\"%1_static/natron.css\"").arg(root) ) );
    EXPECT_TRUE( html.contains( s("<form class=\"natron-search\" action=\"%1search.html\" method=\"get\"").arg(root) ) );
    EXPECT_TRUE( html.contains( s("<input type=\"search\" name=\"q\"") ) );
    EXPECT_TRUE( html.contains( s("<input type=\"hidden\" name=\"check_keywords\" value=\"yes\" />") ) );
    EXPECT_TRUE( html.contains( s("<input type=\"hidden\" name=\"area\" value=\"default\" />") ) );
    EXPECT_TRUE( html.contains( s("<a href=\"%1index.html\">Docs</a> &raquo; ").arg(root) ) );
    EXPECT_TRUE( html.trimmed().endsWith( s("</html>") ) );
    // nothing of the Read the Docs theme, and no script
    EXPECT_FALSE( html.contains( s("wy-") ) );
    EXPECT_FALSE( html.contains( s("_static/css/theme.css") ) );
    EXPECT_FALSE( html.contains( s("<script") ) );
}

} // anon namespace

TEST(DocumentationPage, HeaderAndFooter)
{
    QString html = DocumentationPage::header( s("../"), s("Merge node"),
                                              DocumentationPage::breadcrumb( s("../_nodes.html"), s("Nodes") ) + s("Merge node") )
                   + DocumentationPage::footer();

    expectPlainPage( html, s("../") );
    EXPECT_TRUE( html.contains( s("<title>Merge node &mdash; NATRON_DOCUMENTATION</title>") ) );
    EXPECT_TRUE( html.contains( s("<a href=\"../_nodes.html\">Nodes</a> &raquo; Merge node") ) );
    EXPECT_TRUE( html.contains( s("<a href=\"../_group.html\">Reference Guide</a>") ) );
}

// the title and the breadcrumbs may contain "%1": they are not expanded again
TEST(DocumentationPage, PercentSignsAreKept)
{
    QString html = DocumentationPage::header( s(""), s("100% %1 %3"), s("%2") );

    EXPECT_TRUE( html.contains( s("<title>100% %1 %3 &mdash;") ) );
    EXPECT_TRUE( html.contains( s("<a href=\"index.html\">Docs</a> &raquo; %2\n") ) );
    EXPECT_TRUE( html.contains( s("href=\"_static/natron.css\"") ) );
}

TEST(DocumentationPage, Breadcrumb)
{
    EXPECT_EQ( DocumentationPage::breadcrumb( s("/_group.html?id=GMIC"), s("G&#39;MIC nodes") ),
               s("<a href=\"/_group.html?id=GMIC\">G&#39;MIC nodes</a> &raquo; ") );
}

TEST(DocumentationPage, PreferencesPage)
{
    QString html = appPTR->getCurrentSettings()->makeHTMLDocumentation(true);

    expectPlainPage( html, QString() );
    EXPECT_TRUE( html.contains( s("<title>Preferences &mdash; NATRON_DOCUMENTATION</title>") ) );
    EXPECT_TRUE( html.contains( s("<a href=\"_group.html\">Reference Guide</a> &raquo; Preferences") ) );
}

TEST(DocumentationPage, PluginPage)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    CreateNodeArgs args( PLUGINID_NATRON_DOT, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropSilent, true);
    args.setProperty<bool>(kCreateNodeArgsPropOutOfProject, true);
    args.setProperty<bool>(kCreateNodeArgsPropNoNodeGUI, true);
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );

    QString html = node->makeDocumentation(true);

    expectPlainPage( html, s("/") );
    EXPECT_TRUE( html.contains( s("<title>Dot node &mdash; NATRON_DOCUMENTATION</title>") ) );
    EXPECT_TRUE( html.contains( s("<a href=\"/_group.html\">Reference Guide</a> &raquo; <a href=\"/_nodes.html\">Nodes</a> &raquo; ") ) );
    EXPECT_TRUE( html.contains( s("<a href=\"/_group.html?id=Other\">") ) );
    node->destroyNode(false, false);
}
