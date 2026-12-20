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

#include <memory>
#include <vector>

#include <QString>
#include <QStringList>

#include "Engine/AppManager.h"
#include "Engine/DocumentationGroups.h"
#include "Engine/Plugin.h"

NATRON_NAMESPACE_USING

static QString
groupingId(const char* grouping)
{
    return Plugin::makeGroupingId( QString::fromUtf8(grouping).split( QLatin1Char('/') ) );
}

TEST(PluginGrouping,
     MakeGroupingId)
{
    // ASCII punctuation and spaces are dropped: both spellings of G'MIC are the same group
    EXPECT_EQ( QString::fromUtf8("GMIC"), groupingId("GMIC") );
    EXPECT_EQ( QString::fromUtf8("GMIC"), groupingId("G'MIC") );
    EXPECT_EQ( QString::fromUtf8("GMIC_BlackWhite"), groupingId("G'MIC/Black & White") );
    EXPECT_EQ( QString::fromUtf8("Color_Math"), groupingId("Color/Math") );
    // non-ASCII characters are encoded, so that different names give different ids
    EXPECT_EQ( QString::fromUtf8("Fax00E7ade"), groupingId("Façade") );
    EXPECT_NE( groupingId("Façade"), groupingId("Faade") );
    EXPECT_NE( groupingId("Цвет 2"), groupingId("Фильтр 2") );
    // a level made only of punctuation still gives a non-empty id
    EXPECT_FALSE( groupingId("&").isEmpty() );
    // ids are safe in file names and URLs, and never contain '-'
    QString id = groupingId("A b/C'd/É-f?g#h");
    for (int i = 0; i < id.size(); ++i) {
        const QChar c = id.at(i);
        EXPECT_TRUE( ( c >= QLatin1Char('a') && c <= QLatin1Char('z') ) ||
                     ( c >= QLatin1Char('A') && c <= QLatin1Char('Z') ) ||
                     ( c >= QLatin1Char('0') && c <= QLatin1Char('9') ) ||
                     c == QLatin1Char('_') );
    }
}

TEST(PluginGrouping,
     NormalizeGrouping)
{
    // empty levels are removed, and an empty grouping goes to "Other"
    EXPECT_EQ( QStringList( QString::fromUtf8(PLUGIN_GROUP_OTHER) ), DocumentationGroups::normalizeGrouping( QStringList() ) );
    EXPECT_EQ( QStringList( QString::fromUtf8(PLUGIN_GROUP_OTHER) ), DocumentationGroups::normalizeGrouping( QStringList( QString() ) ) );
    EXPECT_EQ( QStringList( QString::fromUtf8("Foo") ), DocumentationGroups::normalizeGrouping( QString::fromUtf8("/Foo/ ").split( QLatin1Char('/') ) ) );
}

TEST(PluginGrouping,
     GroupLabel)
{
    // both spellings are displayed G'MIC
    EXPECT_EQ( QString::fromUtf8("G'MIC / Colors"), DocumentationGroups::makeGroupLabel( QString::fromUtf8("GMIC/Colors").split( QLatin1Char('/') ) ) );
    EXPECT_EQ( QString::fromUtf8("G'MIC / Colors"), DocumentationGroups::makeGroupLabel( QString::fromUtf8("G'MIC/Colors").split( QLatin1Char('/') ) ) );
}

static void
restoreDefaultFlagsAfterClearing(bool isDeprecated)
{
    Plugin plugin( 0, QString(), QString::fromUtf8("net.natron.test.Flags"), QString::fromUtf8("Flags"), QString(), QStringList(), QStringList(),
                   0, 1, 0, false, false, isDeprecated );

    plugin.setActivated(isDeprecated);
    plugin.setRenderScaleEnabled(false);
    plugin.setMultiThreadingEnabled(false);
    plugin.setOpenGLEnabled(false);
    plugin.restoreDefaultFlags();
    EXPECT_EQ( !isDeprecated, plugin.isActivated() );
    EXPECT_TRUE( plugin.isRenderScaleEnabled() );
    EXPECT_TRUE( plugin.isMultiThreadingEnabled() );
    EXPECT_TRUE( plugin.isOpenGLEnabled() );
}

// Preferences > Restore Defaults resets the plug-in flags (#1773); deprecated plug-ins stay deactivated (#171)
TEST(PluginGrouping,
     RestoreDefaultFlags)
{
    restoreDefaultFlagsAfterClearing(false);
    restoreDefaultFlagsAfterClearing(true);
}

namespace {
// the plug-ins of a PluginsMap, which owns them
class PluginsMapFixture
{
public:
    Plugin* add(const char* id,
                const char* label,
                const char* grouping,
                int majorVersion = 1)
    {
        _owned.push_back( std::make_unique<Plugin>( nullptr, QString(), QString::fromUtf8(id), QString::fromUtf8(label), QString(), QStringList(),
                                                    QString::fromUtf8(grouping).split( QLatin1Char('/') ), nullptr, majorVersion, 0, false, false, false ) );
        Plugin* plugin = _owned.back().get();
        plugins[id].insert(plugin);

        return plugin;
    }

    PluginsMap plugins;

private:
    std::vector<std::unique_ptr<Plugin> > _owned;
};
}

// The labels of the plug-in menus and of the Tab dialog, and the default node names (AppManager::onAllPluginsLoaded(),
// https://github.com/NatronGitHub/Natron/issues/2966): the "OFX", "CImg" or "OIIO" suffix is removed, except when
// another listed plug-in has the same label without suffix in the same grouping
TEST(PluginGrouping,
     LabelWithoutSuffix)
{
    PluginsMapFixture f;
    // same label and grouping: both keep their suffix
    Plugin* blurCImg = f.add("a.BlurCImg", "BlurCImg", "Filter");
    Plugin* blurOFX = f.add("b.BlurOFX", "BlurOFX", "Filter");
    // same label, different groupings: no suffix
    Plugin* sharpenCImg = f.add("a.SharpenCImg", "SharpenCImg", "Filter");
    Plugin* sharpenOFX = f.add("b.SharpenOFX", "SharpenOFX", "Other");
    // the first plug-in (in plug-in ID order) with the same label is in another grouping, a later one is in the same
    // grouping: GlowCImg and GlowOFX keep their suffix (a search that stops at the first plug-in with the same label,
    // a.Glow, removes it and gives two "Glow" in Filter)
    Plugin* glow = f.add("a.Glow", "Glow", "Other");
    Plugin* glowCImg = f.add("b.GlowCImg", "GlowCImg", "Filter");
    Plugin* glowOFX = f.add("c.GlowOFX", "GlowOFX", "Filter");
    // a plug-in that is not listed (deactivated, or for internal use only) keeps its label and doesn't count
    Plugin* edgeCImg = f.add("a.EdgeCImg", "EdgeCImg", "Filter");
    Plugin* edgeOFX = f.add("b.EdgeOFX", "EdgeOFX", "Filter");
    edgeOFX->setActivated(false);
    Plugin* edgeOIIO = f.add("c.EdgeOIIO", "EdgeOIIO", "Filter");
    edgeOIIO->setForInternalUseOnly(true);
    // readers and writers keep their label
    Plugin* readOFX = f.add("a.ReadOFX", "ReadOFX", "Image/Readers");
    // every listed version gets the label of the highest version, listed or not, without suffix; the versions that
    // are not listed keep their own label
    Plugin* tint1 = f.add("a.Tint", "TintOld", "Color", 1);
    Plugin* tint2 = f.add("a.Tint", "TintMid", "Color", 2);
    Plugin* tint3 = f.add("a.Tint", "TintOFX", "Color", 3);
    tint3->setActivated(false);
    // a plug-in counts as a duplicate when one of its versions is listed, with the label and grouping of its highest
    // version
    Plugin* fade1 = f.add("a.Fade", "FadeOld", "Color", 1);
    Plugin* fade2 = f.add("a.Fade", "FadeOFX", "Color", 2);
    fade2->setActivated(false);
    Plugin* fadeCImg = f.add("b.FadeCImg", "FadeCImg", "Color");

    AppManager::makePluginLabelsWithoutSuffix(f.plugins);

    EXPECT_EQ( QString::fromUtf8("BlurCImg"), blurCImg->getLabelWithoutSuffix() );
    EXPECT_EQ( QString::fromUtf8("BlurOFX"), blurOFX->getLabelWithoutSuffix() );
    EXPECT_EQ( QString::fromUtf8("Sharpen"), sharpenCImg->getLabelWithoutSuffix() );
    EXPECT_EQ( QString::fromUtf8("Sharpen"), sharpenOFX->getLabelWithoutSuffix() );
    EXPECT_EQ( QString::fromUtf8("Glow"), glow->getLabelWithoutSuffix() );
    EXPECT_EQ( QString::fromUtf8("GlowCImg"), glowCImg->getLabelWithoutSuffix() );
    EXPECT_EQ( QString::fromUtf8("GlowOFX"), glowOFX->getLabelWithoutSuffix() );
    EXPECT_EQ( QString::fromUtf8("Edge"), edgeCImg->getLabelWithoutSuffix() );
    EXPECT_EQ( QString::fromUtf8("EdgeOFX"), edgeOFX->getLabelWithoutSuffix() );
    EXPECT_EQ( QString::fromUtf8("EdgeOIIO"), edgeOIIO->getLabelWithoutSuffix() );
    EXPECT_EQ( QString::fromUtf8("ReadOFX"), readOFX->getLabelWithoutSuffix() );
    EXPECT_EQ( QString::fromUtf8("Tint"), tint1->getLabelWithoutSuffix() );
    EXPECT_EQ( QString::fromUtf8("Tint"), tint2->getLabelWithoutSuffix() );
    EXPECT_EQ( QString::fromUtf8("TintOFX"), tint3->getLabelWithoutSuffix() );
    EXPECT_EQ( QString::fromUtf8("FadeOFX"), fade1->getLabelWithoutSuffix() );
    EXPECT_EQ( QString::fromUtf8("FadeOFX"), fade2->getLabelWithoutSuffix() );
    EXPECT_EQ( QString::fromUtf8("FadeCImg"), fadeCImg->getLabelWithoutSuffix() );
}

// The Reference Guide lists every plug-in of a group, under the label of the menus: NoiseCImg, whose label without
// suffix is Noise's, keeps its suffix and its page, and two plug-ins with the same label are both listed
TEST(PluginGrouping,
     DocumentationGroupsListEveryPlugin)
{
    PluginsMapFixture f;
    f.add("a.Noise", "Noise", "Draw");
    f.add("b.NoiseCImg", "NoiseCImg", "Draw");
    f.add("c.Ramp", "Ramp", "Draw");
    f.add("d.Ramp", "Ramp", "Draw");
    AppManager::makePluginLabelsWithoutSuffix(f.plugins);
    std::vector<const Plugin*> plugins;
    for (PluginsMap::const_iterator it = f.plugins.begin(); it != f.plugins.end(); ++it) {
        plugins.insert( plugins.end(), it->second.begin(), it->second.end() );
    }

    DocumentationGroups groups(plugins);
    const DocumentationGroups::Group* draw = groups.getGroup( QString::fromUtf8("Draw") );
    ASSERT_TRUE(draw != nullptr);
    QStringList listed;
    for (QMultiMap<QString, QString>::const_iterator i = draw->pluginsByLabel.constBegin(); i != draw->pluginsByLabel.constEnd(); ++i) {
        listed << i.key() + QLatin1Char(' ') + i.value();
    }
    listed.sort();
    EXPECT_EQ( std::string("Noise a.Noise|NoiseCImg b.NoiseCImg|Ramp c.Ramp|Ramp d.Ramp"), listed.join( QLatin1Char('|') ).toStdString() );
}
