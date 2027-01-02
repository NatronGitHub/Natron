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

#ifndef NATRON_ENGINE_SETTINGS_H
#define NATRON_ENGINE_SETTINGS_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <array>
#include <atomic>
#include <string>
#include <map>
#include <set>
#include <vector>

#include "Global/GlobalDefines.h"

#include "Engine/Knob.h"
#include "Engine/ChoiceOption.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"

class QProcessEnvironment;


#define kQSettingsSoftwareMajorVersionSettingName "SoftwareVersionMajor"

NATRON_NAMESPACE_ENTER

// the default of the "Link thickness" preference (the width of the links of the node graph, in logical pixels), which
// the drawing of thick links also compares with
constexpr double kNodeGraphDefaultLinkWidth = 2.;

/*The current settings in the preferences menu.*/
class Settings
    : public KnobHolder
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:
    enum KnownHostNameEnum
    {
        eKnownHostNameNatron = 0,
        eKnownHostNameNuke,
        eKnownHostNameFusion,
        eKnownHostNameCatalyst,
        eKnownHostNameVegas,
        eKnownHostNameToxik,
        eKnownHostNameScratch,
        eKnownHostNameDustBuster,
        eKnownHostNameResolve,
        eKnownHostNameResolveLite,
        eKnownHostNameMistika,
        eKnownHostNamePablo,
        eKnownHostNameMotionStudio,
        eKnownHostNameShake,
        eKnownHostNameBaselight,
        eKnownHostNameFrameCycler,
        eKnownHostNameNucoda,
        eKnownHostNameAvidDS,
        eKnownHostNameDX,
        eKnownHostNameTitlerPro,
        eKnownHostNameNewBlueOFXBridge,
        eKnownHostNameRamen,
        eKnownHostNameTuttleOfx,
        eKnownHostNameNone,
    };

    /// the values of the GPU Rendering choice (enableGPURendering): option ids "enabled", "disabled", "foreground"
    enum EnableOpenGLEnum
    {
        eEnableOpenGLEnabled = 0,
        eEnableOpenGLDisabled,
        eEnableOpenGLDisabledIfBackground,
    };

    Settings();

    virtual ~Settings()
    {
    }

    virtual bool canKnobsAnimate() const OVERRIDE FINAL
    {
        return false;
    }

    virtual bool onKnobValueChanged(KnobI* k,
                                    ValueChangedReasonEnum reason,
                                    double time,
                                    ViewSpec view,
                                    bool originatedFromMainThread) OVERRIDE FINAL;

    double getRamMaximumPercent() const;

    U64 getMaximumViewerDiskCacheSize() const;

    U64 getMaximumDiskCacheNodeSize() const;

    // The "Disk cache path" preference (may be empty)
    QString getDiskCachePath() const;

    double getUnreachableRamPercent() const;

    bool getColorPickerLinear() const;

    int getNumberOfThreads() const;

    void setNumberOfThreads(int threadsNb);

    int getNumberOfParallelRenders() const;

    void setNumberOfParallelRenders(int nb);

    int getNumberOfThreadsPerEffect() const;

    bool useGlobalThreadPool() const;

    void setUseGlobalThreadPool(bool use);

    void restorePluginSettings();

    /**
     * @brief Gives the families of the system to the font choices: fonts to the interface font, scriptEditorFonts
     * to the Script Editor font. The default Script Editor font is NATRON_SCRIPT_FONT, else fixedPitchFamily (the
     * fixed-pitch family of the system), when they are in scriptEditorFonts.
     **/
    void populateSystemFonts(const QSettings& settings,
                             const std::vector<std::string>& fonts,
                             const std::vector<std::string>& scriptEditorFonts,
                             const std::string& fixedPitchFamily);

    // should settings be saved?
    void setSaveSettings(bool);

    bool getSaveSettings() const;

    ///save the settings to the application's settings
    void saveSettings(const std::vector<KnobI*>& settings, bool doWarnings, bool pluginSettings);

    void savePluginsSettings();

    void saveAllSettings();

    void saveSetting(KnobI* knob)
    {
        std::vector<KnobI*> knobs;

        knobs.push_back(knob);
        saveSettings(knobs, false, false);
    }

    ///restores the settings from disk
    void restoreSettings(bool useDefault);

    void restoreKnobsFromSettings(const KnobsVec& knobs);
    void restoreKnobsFromSettings(const std::vector<KnobI*>& knobs);

    bool isAutoPreviewOnForNewProjects() const;

    void getOpenFXPluginsSearchPaths(std::list<std::string>* paths) const;

    bool getUseStdOFXPluginsLocation() const;

    bool isRenderInSeparatedProcessEnabled() const;

    bool isRenderQueuingEnabled() const;

    void setRenderQueuingEnabled(bool enabled);

    // Resets the settings to their default value, in memory only: the settings file keeps the saved values
    // until removeSettingsFile() or a save (#1808)
    void restoreDefault();

    // Removes the settings file, unless saving the settings is off (#1728)
    void removeSettingsFile();

    int getMaximumUndoRedoNodeGraph() const;

    int getAutoSaveDelayMS() const;

    bool isAutoSaveEnabledForUnsavedProjects() const;

    int saveVersions() const;

    bool saveAsBinary() const;

    bool isSnapToNodeEnabled() const;

    bool isCheckForUpdatesEnabled() const;

    void setCheckUpdatesEnabled(bool enabled);

    int getMaxPanelsOpened() const;

    void setMaxPanelsOpened(int maxPanels);

    bool loadBundledPlugins() const;

    bool preferBundledPlugins() const;

    void getDefaultNodeColor(float *r, float *g, float *b) const;

    void getDefaultBackdropColor(float *r, float *g, float *b) const;

    int getDisconnectedArrowLength() const;

    // whether dragging a node in the node graph shows the connection hints without Ctrl
    bool areConnectionHintsWithoutModifier() const;

    // whether a click on a node in the node graph opens its settings panel
    bool isSingleClickOpeningSettingsPanel() const;

    void getGeneratorColor(float *r, float *g, float *b) const;
    void getReaderColor(float *r, float *g, float *b) const;
    void getWriterColor(float *r, float *g, float *b) const;
    void getColorGroupColor(float *r, float *g, float *b) const;
    void getFilterGroupColor(float *r, float *g, float *b) const;
    void getTransformGroupColor(float *r, float *g, float *b) const;
    void getTimeGroupColor(float *r, float *g, float *b) const;
    void getDrawGroupColor(float *r, float *g, float *b) const;
    void getKeyerGroupColor(float *r, float *g, float *b) const;
    void getChannelGroupColor(float *r, float *g, float *b) const;
    void getMergeGroupColor(float *r, float *g, float *b) const;
    void getViewsGroupColor(float *r, float *g, float *b) const;
    void getDeepGroupColor(float *r, float *g, float *b) const;

    bool getRenderOnEditingFinishedOnly() const;
    void setRenderOnEditingFinishedOnly(bool render);

    bool getIconsBlackAndWhite() const;

    std::string getHostName() const;
    const std::string& getKnownHostName(KnownHostNameEnum e) const
    {
        return _knownHostNames[(int)e].id;
    }

    std::string getDefaultLayoutFile() const;

    bool getLoadProjectWorkspce() const;
#ifdef Q_OS_WIN
    bool getEnableConsoleWindow() const;
#endif

    bool useCursorPositionIncrements() const;

    bool isAutoProjectFormatEnabled() const;

    bool isAutoFixRelativeFilePathEnabled() const;

    ///////////////////////////////////////////////////////
    // "Viewers" pane
    ImageBitDepthEnum getViewersBitDepth() const;
    int getViewerTilesPowerOf2() const;
    int getCheckerboardTileSize() const;
    void getCheckerboardColor1(double* r, double* g, double* b, double* a) const;
    void getCheckerboardColor2(double* r, double* g, double* b, double* a) const;
    bool isAutoWipeEnabled() const;
    bool isAutoProxyEnabled() const;
    unsigned int getAutoProxyMipmapLevel() const;
    bool isViewerPanPastScreenEdgeEnabled() const;
    int getMaxOpenedNodesViewerContext() const;
    bool viewerNumberKeys() const;
    bool viewerOverlaysPath() const;
    bool drawSuiteShadows() const;
    ///////////////////////////////////////////////////////

    bool areRGBPixelComponentsSupported() const;

    bool isTransformConcatenationEnabled() const;

    // What Natron asks an unlicensed OpenFX plug-in to do in a render (kOfxImageEffectPropBehaviourWhenUnlicensed,
    // OFX after 1.5.1): true for kOfxUnlicensedContinue (render, typically watermarked, and the render goes on), false
    // for kOfxUnlicensedFail (the render fails)
    bool isUnlicensedRenderContinued() const;

    bool useInputAForMergeAutoConnect() const;

    /**
     * @brief If the OCIO startup check parameter is set to true, warn the user if the OCIO config is different
     * from the default one, and offer to switch to it. A custom config whose file exists is never questioned.
     * This can only be called once the 1st AppInstance has been loaded otherwise dialogs could not be created.
     * If the saved preferences select a configuration that is not installed, it shows getMissingOcioConfigMessage()
     * instead, whether the check is on or not (unless isMissingOcioConfigReported() is false); its "Do Not Show This
     * Again" calls acceptMissingOcioConfigReplacement().
     **/
    void doOCIOStartupCheckIfNeeded();

    /**
     * @brief The OpenColorIO configuration that the saved preferences select and that is not installed (for example
     * "blender", the default of Natron 2.5, which Natron 2.6 no longer bundles), or an empty string. The preferences
     * keep its name until another configuration is selected (by the user, Python or init.py), and the configuration of
     * the menu's default is used meanwhile.
     **/
    const std::string& getMissingOcioConfig() const
    {
        return _missingOcioConfig;
    }

    /**
     * @brief The message that tells the user that getMissingOcioConfig() is not installed, which configuration is
     * used instead, and how to install it; an empty string if there is no missing configuration.
     **/
    QString getMissingOcioConfigMessage() const;

    /**
     * @brief The same as getMissingOcioConfigMessage(), in one line, for the standard error of a background process
     * (NatronRenderer), which prints it at every start: the missing configuration, the one used instead, how to
     * install it (the OCIO environment variable, which also silences it, or the preferences), and until when it is
     * printed.
     **/
    QString getMissingOcioConfigLine() const;

    /**
     * @brief Whether the user is told about getMissingOcioConfig(): not when the OCIO environment variable was set
     * before Natron started, since it is used instead of the preferences.
     **/
    bool isMissingOcioConfigReported() const;

    /**
     * @brief Whether the OCIO environment variable was set before Natron started (Natron sets it to the configuration
     * of the preferences otherwise).
     **/
    bool isOcioSetByEnvironment() const
    {
        return !_ocioEnvAtStartup.isEmpty();
    }

    /**
     * @brief The value of the OCIO environment variable when Natron started, or an empty string if it was not set (not
     * the value that Natron sets, see setCurrentOcioConfig(); a process that Natron started gets the value of the
     * first Natron process while OCIO is the value that Natron set). It overrides the OpenColorIO configuration of the
     * projects (Project::useOcioConfig()) and of the preferences.
     **/
    const QString& getOcioEnvAtStartup() const
    {
        return _ocioEnvAtStartup;
    }

    /**
     * @brief Whether getOcioEnvAtStartup() is the one of the Natron process that started this one (a render process,
     * NatronRenderer started by a script of Natron) rather than the OCIO variable of this process.
     **/
    bool isOcioEnvAtStartupInherited() const
    {
        return _ocioEnvAtStartupInherited;
    }

    // for the tests: what getOcioEnvAtStartup() and isOcioEnvAtStartupInherited() return
    void setOcioEnvAtStartupForTesting(const QString& value,
                                       bool inherited = false)
    {
        _ocioEnvAtStartup = value;
        _ocioEnvAtStartupInherited = inherited;
    }

    /**
     * @brief The OpenColorIO configuration that new projects use, as a project saves it: getOcioEnvAtStartup() if it
     * was set (which overrides the configuration and is not saved: Project::setOcioConfigOfNewProject()), else the one
     * of the preferences; the name of a bundled configuration (ocioConfigName()), or the custom file or URI. An empty
     * string if "Custom config" is selected without a file.
     **/
    std::string getOcioConfigForNewProjects() const;

    /**
     * @brief The file (or the ocio:// URI) of the OpenColorIO configuration config, as a project saves it (see
     * getOcioConfigForNewProjects()): a name is a bundled configuration, a path is expanded with the project paths of
     * project, if any (relative to [Project]). An empty string, and the reason in *error (empty if there is none to
     * tell), if it is not found.
     **/
    QString resolveOcioConfig(const std::string& config, Project* project, QString* error) const;

    /**
     * @brief The name of the bundled OpenColorIO configuration whose file is file, or file itself.
     **/
    std::string ocioConfigName(const QString& file) const;

    /**
     * @brief Whether a and b, two files or URIs of OpenColorIO configurations, are the same configuration.
     **/
    static bool isSameOcioConfig(const QString& a, const QString& b);

    /**
     * @brief Whether file (or a name, see resolveOcioConfig()) is the blender OpenColorIO configuration, the default of
     * Natron 2.5, which this version doesn't bundle (getBlenderOcioConfigUrl()).
     **/
    bool isBlenderOcioConfig(const QString& file) const;

    /**
     * @brief Sets the OpenColorIO configuration that the plug-ins use, the OCIO environment variable, to file, and the
     * [OCIO] project path of the projects to its folder.
     **/
    void setCurrentOcioConfig(const QString& file);

    /**
     * @brief Makes the OCIO variable of env, the environment of a render process that Natron starts
     * (ProcessHandler), its OCIO at startup (see getOcioEnvAtStartup()): the process renders with the configuration
     * that the nodes of this process use, which a project opened after OpenColorIO nodes were made doesn't change.
     **/
    static void setOcioOfRenderProcess(QProcessEnvironment* env);

    /**
     * @brief The user keeps the configuration that is used instead of getMissingOcioConfig(): it replaces the missing
     * one in the saved preferences.
     **/
    void acceptMissingOcioConfigReplacement();

    /**
     * @brief Sets getMissingOcioConfig() back, after the Preferences panel's Discard has undone the change that
     * cleared it: the preferences keep that name again. An empty name does nothing.
     **/
    void restoreMissingOcioConfig(const std::string& name);

    /**
     * @brief The URL of the download of the blender OpenColorIO configuration, the default of Natron 2.5, which this
     * version doesn't bundle.
     **/
    static QString getBlenderOcioConfigUrl();

    /**
     * @brief Returns true if the QSettings existed prior to loading the settings
     **/
    bool didSettingsExistOnStartup() const;

    /// True if --no-settings was given: the default settings are used
    bool isUsingDefaultSettings() const
    {
        return _usingDefaultSettings;
    }

    bool notifyOnFileChange() const;

    bool isAggressiveCachingEnabled() const;

    bool isAutoTurboEnabled() const;

    void setAutoTurboModeEnabled(bool e);

    bool isFileDialogEnabledForNewWriters() const;

    void setOptionalInputsAutoHidden(bool hidden);
    bool areOptionalInputsAutoHidden() const;

    void getPythonGroupsSearchPaths(std::list<std::string>* templates) const;
    void appendPythonGroupsPath(const std::string& path);

    std::string getOnProjectCreatedCB();
    std::string getDefaultOnProjectLoadedCB();
    std::string getDefaultOnProjectSaveCB();
    std::string getDefaultOnProjectCloseCB();
    std::string getDefaultOnNodeCreatedCB();
    std::string getDefaultOnNodeDeleteCB();

    void setOnProjectCreatedCB(const std::string& func);
    void setOnProjectLoadedCB(const std::string& func);

    bool isLoadFromPyPlugsEnabled() const;

    bool isAutoDeclaredVariablePrintActivated() const;

    void setAutoDeclaredVariablePrintEnabled(bool enabled);

    bool isPluginIconActivatedOnNodeGraph() const;

    bool isNodeGraphAntiAliasingEnabled() const;

    // the links (arrows) of the node graph: their color and width
    void getLinkColor(double* r, double* g, double* b) const;
    double getLinkWidth() const;

    // the diameter of the Dot nodes in the node graph
    int getDotDiameter() const;

    // whether knob is one of the preferences of the links (and Dots) of the node graph, which NodeGraph redraws
    bool isNodeGraphLinkKnob(const KnobI* knob) const;

    void getSunkenColor(double* r, double* g, double* b) const;
    void getBaseColor(double* r, double* g, double* b) const;
    void getRaisedColor(double* r, double* g, double* b) const;
    void getSelectionColor(double* r, double* g, double* b) const;
    void getInterpolatedColor(double* r, double* g, double* b) const;
    void getKeyframeColor(double* r, double* g, double* b) const;
    void getTrackerKeyframeColor(double* r, double* g, double* b) const;
    void getExprColor(double* r, double* g, double* b) const;
    void getTextColor(double* r, double* g, double* b) const;
    void getAltTextColor(double* r, double* g, double* b) const;
    void getTimelinePlayheadColor(double* r, double* g, double* b) const;
    void getTimelineBoundsColor(double* r, double* g, double* b) const;
    void getTimelineBGColor(double* r, double* g, double* b) const;
    void getCachedFrameColor(double* r, double* g, double* b) const;
    void getDiskCachedColor(double* r, double* g, double* b) const;
    void getCurveEditorBGColor(double* r, double* g, double* b) const;
    void getCurveEditorGridColor(double* r, double* g, double* b) const;
    void getCurveEditorScaleColor(double* r, double* g, double* b) const;
    void getDopeSheetEditorBackgroundColor(double* r, double* g, double* b) const;
    void getDopeSheetEditorRootRowBackgroundColor(double* r, double* g, double* b, double *a) const;
    void getDopeSheetEditorKnobRowBackgroundColor(double* r, double* g, double* b, double *a) const;
    void getDopeSheetEditorScaleColor(double* r, double* g, double* b) const;
    void getDopeSheetEditorGridColor(double* r, double* g, double* b) const;
    void getSliderColor(double* r, double* g, double* b) const;


    void getSEKeywordColor(double* r, double* g, double* b) const;
    void getSEOperatorColor(double* r, double* g, double* b) const;
    void getSEBraceColor(double* r, double* g, double* b) const;
    void getSEDefClassColor(double* r, double* g, double* b) const;
    void getSEStringsColor(double* r, double* g, double* b) const;
    void getSECommentsColor(double* r, double* g, double* b) const;
    void getSESelfColor(double* r, double* g, double* b) const;
    void getSENumbersColor(double* r, double* g, double* b) const;
    void getSECurLineColor(double* r, double* g, double* b) const;

    int getSEFontSize() const;
    std::string getSEFontFamily() const;

    void getPluginIconFrameColor(int *r, int *g, int *b) const;
    int getDopeSheetEditorNodeSeparationWith() const;

    bool isNaNHandlingEnabled() const;

    bool isCopyInputImageForPluginRenderEnabled() const;

    bool isDefaultAppearanceOutdated() const;
    void restoreDefaultAppearance();

    // the interface is light (dark text on a light background), as with the Light theme: the colours that the
    // preferences don't give (borders, shadows, text drawn on the interface's backgrounds) are chosen for it
    bool isLightAppearance() const;

    // the colour scheme of the operating system changed (or is first known): the System theme uses the colours of
    // the Dark theme (Dark or Unknown) or of the Light theme
    void applySystemColorScheme(SystemColorScheme scheme);

    // after the colours and the theme are restored (restoreSettings()), with the scheme of the operating system: a
    // settings file with colours and no theme (Natron 2.5) gets Custom if its colours are not the default ones,
    // otherwise Dark; without a settings file read (--no-settings, none yet), the theme stays. The colours can be
    // changed only with Custom
    void restoreAppearanceTheme(SystemColorScheme scheme);

    std::string getUserStyleSheetFilePath() const;

#ifdef NATRON_DOCUMENTATION_ONLINE
    int getDocumentationSource() const;
#endif
    int getServerPort() const;
    void setServerPort(int port) const;

    QString makeHTMLDocumentation(bool genHTML) const;

    bool isAutoScrollEnabled() const;

    /// the Preferences of the OpenGL renderers (GPUContextPool::renderers()), at startup before the settings are restored
    void populateOpenGLRenderers(const std::vector<OpenGLRendererInfo>& renderers);

    /**
     * @brief The Preferences of the devices of a GPU API (GPUApiBackend::devices()), at startup before the settings are
     * restored, or again after AppManager::reprobeGPUApi(): one checkbox per device (secret when there is only one, and
     * not enabled for a software device that the API doesn't accept), and the API's settings hidden if no device can
     * render.
     **/
    void populateGPUDevices(GPUApi api);
    /// the enabled devices of api from its stored keys (<api>Devices), applied to its backend (called by
    /// restoreSettings()); warns about the stored devices that are gone
    void restoreGPUDevices(GPUApi api);
    /// the API has a device that can render, whatever the preferences say
    bool isGPUApiAvailable(GPUApi api) const;
    /// enableGPURendering is Enabled, or Disabled If Background in a GUI session, and the API has a device. The GPU API
    /// order is checked per node (Node::getGPUApiOrder())
    bool isGPURenderingEnabled(GPUApi api) const;
    /// isGPURenderingEnabled() for at least one API (the project's GPU Rendering parameter is enabled then)
    bool isAnyGPURenderingEnabled() const;
    /// the GPU API order of the Preferences, as a list (GPUApiList)
    std::string getGPUApiOrder() const;
    /// the GPU API order of a plug-in in the Preferences, "" if it has none (the one of getGPUApiOrder())
    std::string getPluginGPUApiOrder(const std::string& pluginID) const;
    void setPluginGPUApiOrder(const std::string& pluginID, const std::string& list);

    /// hides the viewer's texture bit depth setting if the viewer's OpenGL has no float textures
    void refreshTexturesModeVisibility();

    /// the OpenGL devices from openGLDevices (and from Natron 2.5's chooseOpenGLRenderer), applied to the GPUContextPool
    /// (called by restoreSettings()); warns about the stored devices that are gone
    void restoreOpenGLDevices();

    bool isOpenGLRenderingEnabled() const;

    /// preferMetalTextures: a plug-in that has both Metal buffers and Metal textures gets textures (default: buffers)
    bool isMetalTexturesPreferred() const;

    int getMaxOpenGLContexts() const;
    /// the images stay on the GPU between two nodes that render there (GPUChain.h): a hidden setting, on by default
    bool isGPURenderChainingEnabled() const;

    bool isDriveLetterToUNCPathConversionEnabled() const;

    // the colours of the Dark or the Light theme, whatever the selected theme: those of each Appearance colour knob,
    // by knob name (the knobs hold the colours of the Custom theme)
    std::map<std::string, std::vector<double> > getThemeColors(bool light) const;

Q_SIGNALS:

    void settingChanged(KnobI* knob);

private:

    virtual void initializeKnobs() OVERRIDE FINAL;

    void initializeKnobsGeneral();
    void initializeKnobsThreading();
    void initializeKnobsRendering();
    void initializeKnobsGPU();
    void initializeKnobsProjectSetup();
    void initializeKnobsDocumentation();
    void initializeKnobsUserInterface();
    void initializeKnobsColorManagement();
    void initializeKnobsCaching();
    void initializeKnobsViewers();
    void initializeKnobsNodeGraph();
    void initializeKnobsPlugins();
    void initializeKnobsPython();
    void initializeKnobsAppearance();

    // the colour knobs of the Appearance page and its sub-pages: the colours of the Custom theme
    std::vector<KnobColor*> getAppearanceColorKnobs() const;
    // the theme whose colours the interface uses: Dark, Light or Custom (System: Dark or Light, as the system's mode)
    int effectiveAppearanceTheme() const;
    // the value of dimension dim of an Appearance colour, as the interface uses it: the theme's colour, or the
    // knob's with the Custom theme
    double appearanceValue(KnobColor* knob, int dim) const;
    // the Appearance colours can be changed only with the Custom theme
    void updateAppearanceColorsEnabled();
    // refreshes what shows the Appearance colours (after a change of the theme)
    void refreshAppearance();
    // the Start from Dark and Start from Light buttons: the theme's colours become the Custom colours, then Custom is
    // selected
    void startCustomThemeFrom(int theme);
    void initializeKnobsGuiColors();
    void initializeKnobsCurveEditorColors();
    void initializeKnobsDopeSheetColors();
    void initializeKnobsNodeGraphColors();
    void initializeKnobsScriptEditorColors();


    void warnChangedKnobs(const std::vector<KnobI*>& knobs);

    void setCachingLabels();
    void setDefaultValues();

    bool tryLoadOpenColorIOConfig();

    // after a change of the OpenColorIO configuration of the preferences
    void onOcioConfigPreferenceChanged();


    KnobBoolPtr _natronSettingsExist;
    KnobBoolPtr _saveSettings;


    // General
    KnobPagePtr _generalTab;
    KnobBoolPtr _checkForUpdates;
    KnobBoolPtr _autoSaveUnSavedProjects;
    KnobIntPtr _autoSaveDelay;
    KnobIntPtr _saveVersions;
    KnobBoolPtr _saveAsBinary;
    KnobChoicePtr _hostName;
    KnobStringPtr _customHostName;

    // General/Threading
    KnobPagePtr _threadingPage;
    KnobIntPtr _numberOfThreads;
    KnobIntPtr _numberOfParallelRenders;
    KnobBoolPtr _useThreadPool;
    KnobIntPtr _nThreadsPerEffect;
    KnobBoolPtr _renderInSeparateProcess;
    KnobBoolPtr _queueRenders;

    // General/Rendering
    KnobPagePtr _renderingPage;
    KnobBoolPtr _convertNaNValues;
    KnobBoolPtr _pluginUseImageCopyForSource;
    KnobBoolPtr _activateRGBSupport;
    KnobBoolPtr _activateTransformConcatenationSupport;
    KnobChoicePtr _unlicensedPlugins; // Continue (0) or Fail (1)

    // General/GPU rendering
    KnobPagePtr _gpuPage;
    KnobChoicePtr _gpuRendering;   ///< all the GPU APIs: Enabled / Disabled / Disabled If Background
    KnobStringPtr _gpuApiOrder;    ///< the GPU API order (GPUApiList)
    KnobStringPtr _pluginGPUApiOrder; ///< those of the plug-ins (GPUApiList::ofPlugin())
    // OpenGL's own: Natron 2.5's choice of renderer (read once), and the number of contexts per device
    KnobChoicePtr _availableOpenGLRenderers;
    KnobIntPtr _nOpenGLContexts;
    KnobBoolPtr _chainGPURenders;  ///< hidden
    // Metal's own: textures rather than buffers for the plug-ins that have both
    KnobBoolPtr _preferMetalTextures;

    /// The Preferences of a GPU API (GPURender.h), the same for each one
    struct GPUApiKnobs
    {
        KnobStringPtr active;   ///< "Active <API> device": the enabled devices (a label)
        std::atomic<bool> available{false}; ///< a device can render (populateGPUDevices()); read by the render threads
        /// the enabled devices: their GPUDeviceInfo::key, one per line (empty: the default device)
        KnobStringPtr devices;
        /// one checkbox per device (not saved: devices is), in the order of GPUApiBackend::devices()
        std::vector<KnobBoolPtr> deviceKnobs;
        bool updating = false;
    };

    std::array<GPUApiKnobs, 4> _gpuApiKnobs;

    GPUApiKnobs& gpuKnobs(GPUApi api) { return _gpuApiKnobs[static_cast<int>(api)]; }
    const GPUApiKnobs& gpuKnobs(GPUApi api) const { return _gpuApiKnobs[static_cast<int>(api)]; }
    void initializeKnobsGPUApi(GPUApi api);
    void initializeKnobsGPUApiOrder();
    void onGPURenderingChanged();
    /// the GPU settings of all the APIs are hidden when no GPU API can render
    void updateGPUSettingsVisibility();
    /// the enabled devices (indices in the backend's devices()) to the checkboxes, the backend and the active label
    void applyGPUDevices(GPUApi api, const std::vector<int>& enabled);
    /// the API of a device checkbox, if k is one
    bool isGPUDeviceKnob(const KnobI* k, GPUApi* api) const;



    // General/Projects setup
    KnobPagePtr _projectsPage;
    KnobBoolPtr _firstReadSetProjectFormat;
    KnobBoolPtr _autoPreviewEnabledForNewProjects;
    KnobBoolPtr _fixPathsOnProjectPathChanged;
    KnobBoolPtr _enableMappingFromDriveLettersToUNCShareNames;

    // General/Documentation
    KnobPagePtr _documentationPage;
    KnobIntPtr _wwwServerPort;
#ifdef NATRON_DOCUMENTATION_ONLINE
    KnobChoicePtr _documentationSource;
#endif

    // General/User Interface
    KnobPagePtr _uiPage;
    KnobBoolPtr _notifyOnFileChange;

    KnobBoolPtr _filedialogForWriters;
    KnobBoolPtr _renderOnEditingFinished;
    KnobBoolPtr _linearPickers;
    KnobIntPtr _maxPanelsOpened;
    KnobBoolPtr _useCursorPositionIncrements;
    KnobFilePtr _defaultLayoutFile;
    KnobBoolPtr _loadProjectsWorkspace;
    KnobBoolPtr _enableConsoleWindow; ///< on every OS, for the documentation; used only on Windows

    // Color-Management
    KnobPagePtr _ocioTab;
    KnobChoicePtr _ocioConfigKnob;
    KnobBoolPtr _warnOcioConfigKnobChanged;
    KnobBoolPtr _ocioStartupCheck;
    KnobFilePtr _customOcioConfigFile;

    // Caching
    KnobPagePtr _cachingTab;
    KnobBoolPtr _aggressiveCaching;
    ///The percentage of the value held by _maxRAMPercent to dedicate to playback cache (viewer cache's in-RAM portion) only
    KnobStringPtr _maxPlaybackLabel;

    ///The percentage of the system total's RAM to dedicate to caching in theory. In practise this is limited
    ///by _unreachableRamPercent that determines how much RAM should be left free for other use on the computer
    KnobIntPtr _maxRAMPercent;
    KnobStringPtr _maxRAMLabel;

    ///The percentage of the system total's RAM you want to keep free from cache usage
    ///When the cache grows and reaches a point where it is about to cross that threshold
    ///it starts freeing the LRU entries regardless of the _maxRAMPercent and _maxPlaybackPercent
    ///A reasonable value should be set for it, allowing Natron's caches to always stay in RAM and
    ///avoid being swapped-out on disk. Assuming the user isn't using many applications at the same time,
    ///10% seems a reasonable value.
    KnobIntPtr _unreachableRAMPercent;
    KnobStringPtr _unreachableRAMLabel;

    ///The total disk space allowed for all Natron's caches
    KnobIntPtr _maxViewerDiskCacheGB;
    KnobIntPtr _maxDiskCacheNodeGB;
    KnobPathPtr _diskCachePath;
    KnobButtonPtr _wipeDiskCache;

    // Viewer
    KnobPagePtr _viewersTab;
    KnobChoicePtr _texturesMode;
    KnobIntPtr _powerOf2Tiling;
    KnobIntPtr _checkerboardTileSize;
    KnobColorPtr _checkerboardColor1;
    KnobColorPtr _checkerboardColor2;
    KnobBoolPtr _autoWipe;
    KnobBoolPtr _autoProxyWhenScrubbingTimeline;
    KnobChoicePtr _autoProxyLevel;
    KnobBoolPtr _viewerPanPastScreenEdge;
    KnobIntPtr _maximumNodeViewerUIOpened;
    KnobBoolPtr _viewerNumberKeys;
    KnobBoolPtr _viewerOverlaysPath;
    KnobBoolPtr _drawSuiteShadows;

    // Nodegraph
    KnobPagePtr _nodegraphTab;
    KnobBoolPtr _autoScroll;
    KnobBoolPtr _autoTurbo;
    KnobBoolPtr _snapNodesToConnections;
    KnobBoolPtr _useBWIcons;
    KnobIntPtr _maxUndoRedoNodeGraph;
    KnobIntPtr _disconnectedArrowLength;
    KnobBoolPtr _singleClickOpensPanel;
    KnobBoolPtr _connectionHintsWithoutModifier;
    KnobBoolPtr _hideOptionalInputsAutomatically;
    KnobBoolPtr _useInputAForMergeAutoConnect;
    KnobBoolPtr _usePluginIconsInNodeGraph;
    KnobBoolPtr _useAntiAliasing;

    // Plugins
    KnobPagePtr _pluginsTab;
    KnobPathPtr _extraPluginPaths;
    KnobBoolPtr _useStdOFXPluginsLocation;
    KnobPathPtr _templatesPluginPaths;
    KnobBoolPtr _preferBundledPlugins;
    KnobBoolPtr _loadBundledPlugins;

    // Python
    KnobPagePtr _pythonPage;
    KnobStringPtr _onProjectCreated;
    KnobStringPtr _defaultOnProjectLoaded;
    KnobStringPtr _defaultOnProjectSave;
    KnobStringPtr _defaultOnProjectClose;
    KnobStringPtr _defaultOnNodeCreated;
    KnobStringPtr _defaultOnNodeDelete;
    KnobBoolPtr _loadPyPlugsFromPythonScript;
    KnobBoolPtr _echoVariableDeclarationToPython;

    // Appearance
    KnobPagePtr _appearanceTab;
    KnobChoicePtr _systemFontChoice;
    KnobIntPtr _fontSize;
    KnobFilePtr _qssFile;
    KnobIntPtr _defaultAppearanceVersion;
    KnobChoicePtr _appearanceTheme; // Dark, Light, System (that of the operating system), or Custom: the colours of the Appearance pages
    KnobButtonPtr _appearanceStartFromDark; // copy the Dark theme's colours to the Custom colours, select Custom
    KnobButtonPtr _appearanceStartFromLight; // the same with the Light theme's colours

    // Appearance/Main Window
    KnobPagePtr _guiColorsTab;
    KnobColorPtr _sunkenColor;
    KnobColorPtr _baseColor;
    KnobColorPtr _raisedColor;
    KnobColorPtr _selectionColor;
    KnobColorPtr _textColor;
    KnobColorPtr _altTextColor;
    KnobColorPtr _timelinePlayheadColor;
    KnobColorPtr _timelineBGColor;
    KnobColorPtr _timelineBoundsColor;
    KnobColorPtr _interpolatedColor;
    KnobColorPtr _keyframeColor;
    KnobColorPtr _trackerKeyframeColor;
    KnobColorPtr _exprColor;
    KnobColorPtr _cachedFrameColor;
    KnobColorPtr _diskCachedFrameColor;
    KnobColorPtr _sliderColor;

    // Apprance/Curve Editor
    KnobPagePtr _curveEditorColorsTab;
    KnobColorPtr _curveEditorBGColor;
    KnobColorPtr _gridColor;
    KnobColorPtr _curveEditorScaleColor;

    // Appearance/Dope Sheet
    KnobPagePtr _dopeSheetEditorColorsTab;
    KnobColorPtr _dopeSheetEditorBackgroundColor;
    KnobColorPtr _dopeSheetEditorRootSectionBackgroundColor;
    KnobColorPtr _dopeSheetEditorKnobSectionBackgroundColor;
    KnobColorPtr _dopeSheetEditorScaleColor;
    KnobColorPtr _dopeSheetEditorGridColor;

    // Appearance/Script Editor
    KnobPagePtr _scriptEditorColorsTab;
    KnobColorPtr _curLineColor;
    KnobColorPtr _keywordColor;
    KnobColorPtr _operatorColor;
    KnobColorPtr _braceColor;
    KnobColorPtr _defClassColor;
    KnobColorPtr _stringsColor;
    KnobColorPtr _commentsColor;
    KnobColorPtr _selfColor;
    KnobColorPtr _numbersColor;
    KnobChoicePtr _scriptEditorFontChoice;
    KnobIntPtr _scriptEditorFontSize;

    // Appearance/Node Graph
    KnobPagePtr _nodegraphColorsTab;
    KnobColorPtr _linkColor;
    KnobDoublePtr _linkWidth;
    KnobIntPtr _dotDiameter;
    KnobColorPtr _defaultNodeColor;
    KnobColorPtr _defaultBackdropColor;
    KnobColorPtr _defaultGeneratorColor;
    KnobColorPtr _defaultReaderColor;
    KnobColorPtr _defaultWriterColor;
    KnobColorPtr _defaultColorGroupColor;
    KnobColorPtr _defaultFilterGroupColor;
    KnobColorPtr _defaultTransformGroupColor;
    KnobColorPtr _defaultTimeGroupColor;
    KnobColorPtr _defaultDrawGroupColor;
    KnobColorPtr _defaultKeyerGroupColor;
    KnobColorPtr _defaultChannelGroupColor;
    KnobColorPtr _defaultMergeGroupColor;
    KnobColorPtr _defaultViewsGroupColor;
    KnobColorPtr _defaultDeepGroupColor;
    std::vector<ChoiceOption> _knownHostNames;
    bool _restoringSettings;
    bool _ocioRestored;
    bool _ocioEnvAtStartupInherited = false; // see isOcioEnvAtStartupInherited(), set before _ocioEnvAtStartup
    QString _ocioEnvAtStartup; // see getOcioEnvAtStartup()
    bool _settingsExisted;
    bool _usingDefaultSettings = false;
    // set by an answer that --no-dialogs gave, for this session only: never saved
    std::set<KnobI*> _sessionOnlyKnobs;
    // the saved OpenColorIO configuration that is not installed (see getMissingOcioConfig())
    std::string _missingOcioConfig;
    bool _defaultAppearanceOutdated;
    bool _loadingSettings = false; // restoreKnobsFromSettings() sets the values of the settings file
    bool _settingsFileHasTheme = false; // the settings file last read has a theme
    bool _settingsFileHasColors = false; // ... Appearance colours (only those changed, as every preference)
    SystemColorScheme _systemColorScheme = SystemColorScheme::Unknown;
};

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_SETTINGS_H
