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

#ifndef NATRON_ENGINE_EFFECTINSTANCE_H
#define NATRON_ENGINE_EFFECTINSTANCE_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <memory>
#include <bitset>
#include <new> // std::bad_alloc
#include <optional>
#include <vector>

#include <QReadWriteLock>

#include "Global/GlobalDefines.h"
#include "Global/KeySymbols.h"

#include "Engine/ImagePlaneDesc.h"
#include "Engine/ImageLocker.h"
#include "Engine/Knob.h" // for KnobHolder
#include "Engine/GPUChain.h"
#include "Engine/RectD.h"
#include "Engine/RectI.h"
#include "Engine/RenderScale.h"
#include "Engine/RenderStats.h"
#include "Engine/EngineFwd.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/PluginActionShortcut.h"
#include "Engine/ViewIdx.h"

// Various useful plugin IDs, @see EffectInstance::getPluginID()
#define PLUGINID_OFX_MERGE        "net.sf.openfx.MergePlugin"
#define PLUGINID_OFX_TRACKERPM    "net.sf.openfx.TrackerPM"
#define PLUGINID_OFX_DOTEXAMPLE   "net.sf.openfx.dotexample"
#define PLUGINID_OFX_RADIAL       "net.sf.openfx.Radial"
#define PLUGINID_OFX_SENOISE      "net.sf.openfx.SeNoise"
#define PLUGINID_OFX_READOIIO     "fr.inria.openfx.ReadOIIO"
#define PLUGINID_OFX_WRITEOIIO    "fr.inria.openfx.WriteOIIO"
#define PLUGINID_OFX_ROTO         "net.sf.openfx.RotoPlugin"
#define CLIP_OFX_ROTO             "Roto" // The Roto input clip from the Roto plugin
#define PLUGINID_OFX_TRANSFORM    "net.sf.openfx.TransformPlugin"
#define PLUGINID_OFX_GRADE        "net.sf.openfx.GradePlugin"
#define PLUGINID_OFX_COLORCORRECT "net.sf.openfx.ColorCorrectPlugin"
#define PLUGINID_OFX_COLORLOOKUP  "net.sf.openfx.ColorLookupPlugin"
#define PLUGINID_OFX_BLURCIMG     "net.sf.cimg.CImgBlur"
#define PLUGINID_OFX_SHARPENCIMG  "net.sf.cimg.CImgSharpen"
#define PLUGINID_OFX_CORNERPIN    "net.sf.openfx.CornerPinPlugin"
#define PLUGINID_OFX_CONSTANT     "net.sf.openfx.ConstantPlugin"
#define PLUGINID_OFX_TIMEOFFSET   "net.sf.openfx.timeOffset"
#define PLUGINID_OFX_FRAMEHOLD    "net.sf.openfx.FrameHold"
#define PLUGINID_OFX_RETIME       "net.sf.openfx.Retime"
#define PLUGINID_OFX_SWITCH       "net.sf.openfx.switchPlugin"
#define PLUGINID_OFX_FRAMERANGE   "net.sf.openfx.FrameRange"
#define PLUGINID_OFX_RUNSCRIPT    "fr.inria.openfx.RunScript"
#define PLUGINID_OFX_READFFMPEG   "fr.inria.openfx.ReadFFmpeg"

// The persistent parameter of openfx-io's GenericReader and GenericWriter that says whether the plug-in already set its
// parameters from its file: a Python project uses it to tell a saved Read from one written by hand
// (AppInstance::runPythonProjectScript(), exportKnobValues())
#define kOfxIOParamExistingInstance "ParamExistingInstance"
#define PLUGINID_OFX_SHUFFLE      "net.sf.openfx.ShufflePlugin"
#define PLUGINID_OFX_TIMEDISSOLVE "net.sf.openfx.TimeDissolvePlugin"
#define PLUGINID_OFX_WRITEFFMPEG  "fr.inria.openfx.WriteFFmpeg"
#define PLUGINID_OFX_READPFM      "fr.inria.openfx.ReadPFM"
#define PLUGINID_OFX_WRITEPFM     "fr.inria.openfx.WritePFM"
#define PLUGINID_OFX_READMISC     "fr.inria.openfx.ReadMisc"
#define PLUGINID_OFX_READPSD      "net.fxarena.openfx.ReadPSD"
#define PLUGINID_OFX_READKRITA    "fr.inria.openfx.ReadKrita"
#define PLUGINID_OFX_READSVG      "net.fxarena.openfx.ReadSVG"
#define PLUGINID_OFX_READORA      "fr.inria.openfx.OpenRaster"
#define PLUGINID_OFX_READCDR      "fr.inria.openfx.ReadCDR"
#define PLUGINID_OFX_READPNG      "fr.inria.openfx.ReadPNG"
#define PLUGINID_OFX_WRITEPNG     "fr.inria.openfx.WritePNG"
#define PLUGINID_OFX_READPDF      "fr.inria.openfx.ReadPDF"
#define PLUGINID_OFX_READBRAW     "net.sf.openfx.BlackmagicRAW"

#define PLUGINID_NATRON_VIEWER    (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.Viewer")
#define PLUGINID_NATRON_DISKCACHE (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.DiskCache")
#define PLUGINID_NATRON_DOT       (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.Dot")
#define PLUGINID_NATRON_READQT    (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.ReadQt")
#define PLUGINID_NATRON_WRITEQT   (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.WriteQt")
#define PLUGINID_NATRON_GROUP     (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.Group")
#define PLUGINID_NATRON_INPUT     (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.Input")
#define PLUGINID_NATRON_OUTPUT    (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.Output")
#define PLUGINID_NATRON_BACKDROP  (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.BackDrop") // DO NOT change the capitalization, even if it's wrong
#define PLUGINID_NATRON_ROTOPAINT (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.RotoPaint")
#define PLUGINID_NATRON_ROTO (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.Roto")
#define PLUGINID_NATRON_ROTOSMEAR (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.RotoSmear")
#define PLUGINID_NATRON_RENDERTIMEHOLD (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.RenderTimeHold")
#define PLUGINID_NATRON_PRECOMP     (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.Precomp")
#define PLUGINID_NATRON_TRACKER   (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.Tracker")
#define PLUGINID_NATRON_JOINVIEWS     (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.JoinViews")
#define PLUGINID_NATRON_READ    (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.Read")
#define PLUGINID_NATRON_WRITE    (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.Write")
#define PLUGINID_NATRON_ONEVIEW    (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.OneView")

#define kReaderParamNameOriginalFrameRange "originalFrameRange"

NATRON_NAMESPACE_ENTER

class RenderLock; // EffectInstanceRenderRoI.cpp

/**
 * @brief An input of an OpenGL render couldn't be given to it (#1945): the base of GPURenderWouldWait
 * (EffectInstanceRenderRoI.cpp, #1998). It is a std::bad_alloc, which HostSupport's clipLoadTexture returns as
 * kOfxStatErrMemory; renderRoI() catches it to render the frame again without OpenGL.
 **/
class OpenGLTextureAllocationError
    : public std::bad_alloc
{
public:
    virtual const char* what() const noexcept OVERRIDE
    {
        return "the OpenGL texture could not be allocated";
    }
};

/**
 * @brief This is the base class for visual effects.
 * A live instance is always living throughout the lifetime of a Node and other copies are
 * created on demand when a render is needed.
 **/
class EffectInstance
    : public NamedKnobHolder
      , public LockManagerI<Image>
      , public std::enable_shared_from_this<EffectInstance>
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:
    typedef std::map<int, std::list<ImagePtr> > InputImagesMap;
    typedef std::map<int, std::list<ImagePlaneDesc> > ComponentsNeededMap;
    typedef std::shared_ptr<ComponentsNeededMap> ComponentsNeededMapPtr;

    struct RenderRoIArgs
    {
        // Developer note: the fields were reordered to optimize packing.
        // see http://www.catb.org/esr/structure-packing/

        double time; //< the time at which to render
        RenderScale scale; //< the scale at which to render
        unsigned int mipmapLevel; //< the mipmap level (redundant with the scale, stored here to avoid refetching it everytimes)
        ViewIdx view; //< the view to render
        RectI roi; //< the renderWindow (in pixel coordinates) , watch out OpenFX action getRegionsOfInterest expects canonical coords!
        RectD preComputedRoD; //<  pre-computed region of definition in canonical coordinates for this effect to speed-up the call to renderRoi
        std::list<ImagePlaneDesc> components; //< the requested image components (per plane)

        ///When called from getImage() the calling node  will have already computed input images, hence the image of this node
        ///might already be in this list
        EffectInstance::InputImagesMap inputImagesList;
        const EffectInstance* caller;
        ImageBitDepthEnum bitdepth; //< the requested bit depth
        bool byPassCache;
        bool calledFromGetImage;

        // the caller renders with a GPU API, or could have: it takes the image on the GPU if it can (GPUChain.h). Not
        // set: the caller reads the image in RAM
        std::optional<GPUTarget> gpuTarget;

        // Set to false if you don't want the node to render using the GPU at all
        bool allowGPURendering;

        // the GPU APIs whose render of this node failed (GPURender.h): the next one, or the CPU (the CPU retry)
        unsigned int excludedGPUApis;

        // why the last of them was excluded, for the log: Failed, NoContext or InputBusy
        GPUChainBreak excludedGPUApiReason;

        // the time that was passed to the original renderRoI call of the caller node
        double callerRenderTime;

        // how many times renderRoI called itself again because pixels that another thread was rendering
        // were released without being rendered
        int renderAgainCount;

        RenderRoIArgs()
            : time(0)
            , scale()
            , mipmapLevel(0)
            , view(0)
            , roi()
            , preComputedRoD()
            , components()
            , inputImagesList()
            , caller(0)
            , bitdepth(eImageBitDepthFloat)
            , byPassCache(false)
            , calledFromGetImage(false)
            , gpuTarget()
            , allowGPURendering(true)
            , excludedGPUApis(0)
            , excludedGPUApiReason(GPUChainBreak::Failed)
            , callerRenderTime(0.)
            , renderAgainCount(0)
        {
        }

        RenderRoIArgs( double time_,
                       const RenderScale & scale_,
                       unsigned int mipmapLevel_,
                       ViewIdx view_,
                       bool byPassCache_,
                       const RectI & roi_,
                       const RectD & preComputedRoD_,
                       const std::list<ImagePlaneDesc> & components_,
                       ImageBitDepthEnum bitdepth_,
                       bool calledFromGetImage,
                       const EffectInstance* caller,
                       double callerRenderTime,
                       const EffectInstance::InputImagesMap & inputImages = EffectInstance::InputImagesMap() )
            : time(time_)
            , scale(scale_)
            , mipmapLevel(mipmapLevel_)
            , view(view_)
            , roi(roi_)
            , preComputedRoD(preComputedRoD_)
            , components(components_)
            , inputImagesList(inputImages)
            , caller(caller)
            , bitdepth(bitdepth_)
            , byPassCache(byPassCache_)
            , calledFromGetImage(calledFromGetImage)
            , gpuTarget()
            , allowGPURendering(true)
            , excludedGPUApis(0)
            , excludedGPUApiReason(GPUChainBreak::Failed)
            , callerRenderTime(callerRenderTime)
            , renderAgainCount(0)
        {
        }
    };

    enum SupportsEnum
    {
        eSupportsMaybe = -1,
        eSupportsNo = 0,
        eSupportsYes = 1
    };

public:
    // TODO: enable_shared_from_this
    // constructors should be privatized in any class that derives from std::enable_shared_from_this<>

    /**
     * @brief Constructor used once for each node created. Its purpose is to create the "live instance".
     * You shouldn't do any heavy processing here nor lengthy initialization as the constructor is often
     * called just to be able to call a few virtuals functions.
     * The constructor is always called by the main thread of the application.
     **/
    explicit EffectInstance(NodePtr node);

protected:
    EffectInstance(const EffectInstance& other);

public:

    // dtor
    virtual ~EffectInstance();

    /**
     * @brief Returns true once the effect has been fully initialized and is ready to have its actions called apart from
     * the createInstanceAction
     **/
    virtual bool isEffectCreated() const
    {
        return true;
    }

    /**
     * @brief Returns a pointer to the node holding this effect.
     **/
    NodePtr getNode() const WARN_UNUSED_RETURN
    {
        return _node.lock();
    }

    /**
     * @brief Keeps the node of this effect alive until this effect is destroyed: the renders that hold this effect
     * reach the node through getNode(), also once the node is destroyed (the decoder of a Read node,
     * ReadNodePrivate::destroyReadNode()). The node no longer holds this effect then, so neither keeps the other
     * forever. Main thread.
     **/
    void keepNodeAlive();

    /**
     * @brief Returns the "real" hash of the node synchronized with the gui state
     **/
    U64 getHash() const WARN_UNUSED_RETURN;

    /**
     * @brief Returns the hash the node had at the start of renderRoI. This will return the same value
     * at any time during the same render call.
     * @returns This function returns true if case of success, false otherwise.
     **/
    U64 getRenderHash() const WARN_UNUSED_RETURN;

    U64 getKnobsAge() const WARN_UNUSED_RETURN;

    /**
     * @brief Set the knobs age of this node to be 'age'. Note that this can be called
     * for 2 reasons:
     * - loading a project
     * - If this node is a clone and the master node changed its hash.
     **/
    void setKnobsAge(U64 age);

    /**
     * @brief Forwarded to the node's name
     **/
    const std::string & getScriptName() const WARN_UNUSED_RETURN;
    virtual std::string getScriptName_mt_safe() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual std::string getFullyQualifiedName() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void onScriptNameChanged(const std::string& /*fullyQualifiedName*/) {}

    /**
     * @brief Returns the node output format
     **/
    RectI getOutputFormat() const;

    /**
     * @brief Forwarded to the node's render views count
     **/
    int getRenderViewsCount() const WARN_UNUSED_RETURN;

    /**
     * @brief Returns input n. It might be NULL if the input is not connected.
     * MT-Safe
     **/
    EffectInstancePtr getInput(int n) const WARN_UNUSED_RETURN;

    /**
     * @brief Forwarded to the node holding the effect
     **/
    bool hasOutputConnected() const WARN_UNUSED_RETURN;

    /**
     * @brief Must return the plugin's major version.
     **/
    virtual int getMajorVersion() const WARN_UNUSED_RETURN = 0;

    /**
     * @brief Must return the plugin's minor version.
     **/
    virtual int getMinorVersion() const WARN_UNUSED_RETURN = 0;

    /**
     * @brief Is this node an input node ? An input node means
     * it has no input.
     **/
    virtual bool isGenerator() const WARN_UNUSED_RETURN
    {
        return false;
    }

    /**
     * @brief Is the node a reader ?
     **/
    virtual bool isReader() const WARN_UNUSED_RETURN
    {
        return false;
    }

    /**
     * @brief For Readers: true if the output format of the last computed metadata was set by the
     * decoder from the file, false if there is no file, no decoder, or the file could not be decoded.
     * Main thread only.
     **/
    virtual bool isOutputFormatFromFile() const WARN_UNUSED_RETURN
    {
        return false;
    }

    /**
     * @brief Basically returns true for PLUGINID_OFX_READFFMPEG
     **/
    virtual bool isVideoReader() const WARN_UNUSED_RETURN
    {
        return false;
    }

    /**
     * @brief Is the node a writer ?
     **/
    virtual bool isWriter() const WARN_UNUSED_RETURN
    {
        return false;
    }

    /**
     * @brief Whether the node renders to disk: a writer or a DiskCache node, whose renders are not interactive and
     * not aborted by a value change upstream.
     **/
    bool isDiskRenderNode() const WARN_UNUSED_RETURN;

    /**
     * @brief Set by the scheduler of a render to disk of this node (a writer, a Write node or a DiskCache node) from
     * the start of the render (after beforeRender) to its end (OutputEffectInstance::launchRenderIfNothingHeld() on the
     * scheduler thread when no value was held, else OutputEffectInstance::onRenderEnded() on the main thread), on this
     * node and on the Write node that contains it or the writer that it contains: the values that their parameters get
     * meanwhile (e.g. a render callback that changes the file name or the channels) are queued, so that every frame of
     * the render is written with the settings it started with, and they are set when it ends
     * (applyValuesQueuedDuringDiskRender()).
     **/
    void setDiskRenderInProgress(bool inProgress);
    virtual bool isDiskRenderInProgress() const OVERRIDE FINAL WARN_UNUSED_RETURN;

    /**
     * @brief Sets the values queued during a render to disk of this node (setDiskRenderInProgress()), once it ended.
     * Main thread only.
     **/
    void applyValuesQueuedDuringDiskRender();

    /**
     * @brief Whether values set during a render to disk of this node still wait to be set, on this node, the Write
     * node that contains it or the writer that it contains (a viewer renders one of them: they are set at the end of
     * its render, Node::dequeueActions())
     **/
    bool hasValuesHeldDuringDiskRender() const WARN_UNUSED_RETURN;

    /**
     * @brief Called once the values of this node are set (Node::dequeueActions()): a render of this node, or of the
     * Read or Write node that contains it, that waits for them starts
     * (OutputEffectInstance::launchRenderWaitingForHeldValues()).
     * Main thread only.
     **/
    void startRenderWaitingForHeldValues();

    /**
     * @brief Basically returns true for PLUGINID_OFX_WRITEFFMPEG
     **/
    virtual bool isVideoWriter() const WARN_UNUSED_RETURN
    {
        return false;
    }

    /**
     * @brief Is this node an output node ? An output node means
     * it has no output.
     **/
    virtual bool isOutput() const WARN_UNUSED_RETURN
    {
        return false;
    }

    /**
     * @brief Returns true if this node is a tracker
     **/
    virtual bool isTrackerNodePlugin() const WARN_UNUSED_RETURN
    {
        return false;
    }

    /**
     * @brief Returns true if this is our tracking node.
     **/
    virtual bool isBuiltinTrackerNode() const WARN_UNUSED_RETURN
    {
        return false;
    }

    /**
     * @brief Returns true if this node is a tracker
     **/
    virtual bool isRotoPaintNode() const WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual bool isPaintingOverItselfEnabled() const WARN_UNUSED_RETURN;

    /**
     * @brief Returns true if the node is capable of processing data from its input
     **/
    virtual bool isFilter() const WARN_UNUSED_RETURN
    {
        return false;
    }

    /**
     * @brief Is this node an OpenFX node?
     **/
    virtual bool isOpenFX() const WARN_UNUSED_RETURN
    {
        return false;
    }

    /**
     * @brief How many input can we have at most. (i.e: how many input arrows)
     * This function should be MT-safe and should never change the value returned.
     **/
    virtual int getNInputs() const WARN_UNUSED_RETURN = 0;

    /**
     * @brief Is inputNb optional ? In which case the render can be made without it.
     **/
    virtual bool isInputOptional(int inputNb) const WARN_UNUSED_RETURN = 0;

    /**
     * @brief Is inputNb a mask ? In which case the effect will have an additional mask parameter.
     **/
    virtual bool isInputMask(int /*inputNb*/) const WARN_UNUSED_RETURN
    {
        return false;
    };

    /**
     * @brief Is the input a roto brush ?
     **/
    virtual bool isInputRotoBrush(int /*inputNb*/) const WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual int getRotoBrushInputIndex() const WARN_UNUSED_RETURN
    {
        return -1;
    }

    /**
     * @brief The inputs whose components the output has, if the node mandates it (getDefaultMetadata()): by default
     * the output and these inputs get the union of their components (the most components, except that Alpha and
     * colour make RGBA), whatever the other inputs. Empty (the default): the output gets the union of the
     * components of all the inputs.
     **/
    virtual std::vector<int> getInputsWithOutputComponents() const WARN_UNUSED_RETURN
    {
        return std::vector<int>();
    }

    /**
     * @brief True if the output and the non-optional inputs always have the same pixel depth, even if the node
     * supports multiple clip depths (getDefaultMetadata()): the deepest of the inputs, as the node supports it.
     * False (the default): with multiple clip depths, each input keeps its own depth.
     **/
    virtual bool mandatedClipsHaveTheSameDepth() const WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual bool getMakeSettingsPanel() const { return true; }


    virtual bool getCreateChannelSelectorKnob() const;

    /**
     * @brief Returns the index of the channel to use to produce the mask and the components.
     * None = -1
     * R = 0
     * G = 1
     * B = 2
     * A = 3
     **/
    int getMaskChannel(int inputNb, const std::list<ImagePlaneDesc>& availableLayers, ImagePlaneDesc* comps) const;

    /**
     * @brief Returns whether masking is enabled or not
     **/
    bool isMaskEnabled(int inputNb) const;

    /**
     * @brief Routine called after the creation of an effect. This function must
     * fill for the given input what image components we can feed it with.
     * This function is also called to specify what image components this effect can output.
     * In that case inputNb equals -1.
     **/
    virtual void addAcceptedComponents(int inputNb, std::list<ImagePlaneDesc>* comps) = 0;
    virtual void addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const = 0;

    /**
     * @brief Must return the deepest bit depth that this plug-in can support.
     * If 32 float is supported then return eImageBitDepthFloat, otherwise
     * return eImageBitDepthShort if 16 bits is supported, and as a last resort, return
     * eImageBitDepthByte. At least one must be returned.
     **/
    ImageBitDepthEnum getBestSupportedBitDepth() const;

    bool isSupportedBitDepth(ImageBitDepthEnum depth) const;

    /**
     * @brief Returns true if the given input supports the given components. If inputNb equals -1
     * then this function will check whether the effect can produce the given components.
     **/
    bool isSupportedComponent(int inputNb, const ImagePlaneDesc & comp) const;

    /**
     * @brief Returns the most appropriate components that can be supported by the inputNb.
     * If inputNb equals -1 then this function will check the output components.
     **/
    ImagePlaneDesc findClosestSupportedComponents(int inputNb, const ImagePlaneDesc & comp) const WARN_UNUSED_RETURN;

    /**
     * @brief Can be derived to give a more meaningful label to the input 'inputNb'
     **/
    virtual std::string getInputLabel(int inputNb) const WARN_UNUSED_RETURN;

    /**
     * @brief Return a string indicating the purpose of the given input. It is used for the user documentation.
     **/
    virtual std::string getInputHint(int inputNb) const WARN_UNUSED_RETURN;

    /**
     * @brief Must be implemented to give the plugin internal id(i.e: net.sf.openfx:invertPlugin)
     **/
    virtual std::string getPluginID() const WARN_UNUSED_RETURN = 0;

    /**
     * @brief Must be implemented to give the plugin a label that will be used by the graphical
     * user interface.
     **/
    virtual std::string getPluginLabel() const WARN_UNUSED_RETURN = 0;

    /**
     * @brief The grouping of the plug-in. For instance Views/Stereo/MyStuff
     * Each string being one level of the grouping. The first one being the name
     * of one group that will appear in the user interface.
     **/
    virtual void getPluginGrouping(std::list<std::string>* grouping) const = 0;

    /**
     * @brief Must be implemented to give a description of the effect that this node does. This is typically
     * what you'll see displayed when the user clicks the '?' button on the node's panel in the user interface.
     **/
    virtual std::string getPluginDescription() const WARN_UNUSED_RETURN = 0;

    /**
     * @brief Returns whether the plugin  description is written in markdown or not
     **/
    virtual bool isPluginDescriptionInMarkdown() const
    {
        return false;
    }

    /**
     * @brief Must returns the shortcuts that are going to be used for this plug-in. Each shortcut
     * will be added to the shortcut editor and must have an ID and a description label.
     * Make sure that within the same plug-in there are no conflicting shortcuts.
     * Each shortcut ID can then be set to KnobButton used to indicate they have a shortcut.
     **/
    virtual void getPluginShortcuts(std::list<PluginActionShortcut>* /*shortcuts*/) {}


    /**
     * @bried Returns the effect render order preferences:
     * eSequentialPreferenceNotSequential: The effect does not need to be run in a sequential order
     * eSequentialPreferenceOnlySequential: The effect can only be run in a sequential order (i.e like the background render would do)
     * eSequentialPreferencePreferSequential: This indicates that the effect would work better by rendering sequential. This is merely
     * a hint to Natron but for now we just consider it as eSequentialPreferenceNotSequential.
     **/
    virtual SequentialPreferenceEnum getSequentialPreference() const
    {
        return eSequentialPreferenceNotSequential;
    }

    enum RenderRoIRetCode
    {
        eRenderRoIRetCodeOk = 0,
        eRenderRoIRetCodeAborted,
        eRenderRoIRetCodeFailed
    };

    /**
     * @brief Renders the image planes at the given time,scale and for the given view & render window.
     * This returns a list of all planes requested in the args.
     * @param args See the definition of the class for comments on each argument.
     * The return code indicates whether the render succeeded or failed. Note that this function may succeed
     * and return 0 plane if the RoI does not intersect the RoD of the effect.
     **/
    RenderRoIRetCode renderRoI(const RenderRoIArgs & args,
                               std::map<ImagePlaneDesc, ImagePtr>* outputPlanes) WARN_UNUSED_RETURN;


    void getImageFromCacheAndConvertIfNeeded(bool useCache,
                                             StorageModeEnum storage,
                                             const ImageKey & key,
                                             unsigned int mipmapLevel,
                                             const RectI* boundsParam,
                                             const RectD* rodParam,
                                             ImageBitDepthEnum bitdepth,
                                             const ImagePlaneDesc & components,
                                             const EffectInstance::InputImagesMap & inputImages,
                                             const RenderStatsPtr & stats,
                                             ImagePtr* image,
                                             bool lookupPersistentCache = true); //< if false, only look in inputImages



    /**
     * @brief This function is to be called by getImage() when the plug-ins renders more planes than the ones suggested
     * by the render action. We allocate those extra planes and cache them so they were not rendered for nothing.
     * Note that the plug-ins may call this only while in the render action, and there must be other planes to render.
     **/
    ImagePtr allocateImagePlaneAndSetInThreadLocalStorage(const ImagePlaneDesc & plane);


    class NotifyRenderingStarted_RAII
    {
        Node* _node;
        bool _didEmit;
        bool _didGroupEmit;

public:

        NotifyRenderingStarted_RAII(Node* node);

        ~NotifyRenderingStarted_RAII();
    };
    typedef std::shared_ptr<NotifyRenderingStarted_RAII> NotifyRenderingStarted_RAIIPtr;

    class NotifyInputNRenderingStarted_RAII
    {
        Node* _node;
        int _inputNumber;
        bool _didEmit;

public:

        NotifyInputNRenderingStarted_RAII(Node* node,
                                          int inputNumber);

        ~NotifyInputNRenderingStarted_RAII();
    };
    typedef std::shared_ptr<NotifyInputNRenderingStarted_RAII> NotifyInputNRenderingStarted_RAIIPtr;



    /**
     * @brief Sets render preferences for the rendering of a frame for the current thread.
     * This is thread-local storage. This is NOT local to a call to renderRoI
     **/
    void setParallelRenderArgsTLS(double time,
                                  ViewIdx view,
                                  bool isRenderUserInteraction,
                                  bool isSequential,
                                  U64 nodeHash,
                                  const AbortableRenderInfoPtr& abortInfo,
                                  const NodePtr & treeRoot,
                                  int visitsCount,
                                  const NodeFrameRequestPtr & nodeRequest,
                                  const OpenGLFrameLease* glLease,
                                  int textureIndex,
                                  const TimeLine* timeline,
                                  bool isAnalysis,
                                  bool isDuringPaintStrokeCreation,
                                  const NodesList & rotoPaintNodes,
                                  RenderSafetyEnum currentThreadSafety,
                                  PluginOpenGLRenderSupport currentOpenGLSupport,
                                  bool doNanHandling,
                                  bool draftMode,
                                  const RenderStatsPtr & stats);

    /**
     * @brief Pushes on this thread a copy of the current render args of this effect (getParallelRenderArgsTLS()) with
     * another time and node hash, and without their frame request (which the request pass made for the time and hash of
     * the frame), for the renders of this effect at other times than that of the frame with other inputs (e.g. the tree
     * of a RotoPaint node rendered at each time of its Global motion blur, its background held at the time of the
     * frame by a RenderTimeHold node). Removed by invalidateParallelRenderArgsTLS(). Use ParallelRenderArgsPusher, which
     * pops them when it goes out of scope, also on an exception.
     *
     * The image cache keys the images of this effect by (nodeHash, time): an image rendered with pushed args that
     * depends on the time of the frame too (it is downstream of a RenderTimeHold) needs a nodeHash unique to the node,
     * the time of the frame and the pushed time, e.g. the node's hash mixed with both times (Hash64).
     *
     * The push acts on this thread only: the threads that render tiles or frames see it only if they copy the
     * thread-local storage of this thread after the push (the host's thread pool does when it spawns them).
     *
     * The pushed copy has no RotoPaint tree nodes (ParallelRenderArgs::rotoPaintNodes): invalidateParallelRenderArgsTLS()
     * would remove their render args too. Pushed on a RotoPaint node itself, its getThreadLocalRotoPaintTreeNodes() is
     * then empty: push on the nodes of its tree instead.
     * @returns false, and pushes nothing, if this effect has no render args on this thread.
     **/
    bool pushParallelRenderArgsTLS(double time, U64 nodeHash) WARN_UNUSED_RETURN;

    void setDuringPaintStrokeCreationThreadLocal(bool duringPaintStroke);

    void setNodeRequestThreadLocal(const NodeFrameRequestPtr & nodeRequest);

    /**
     * @brief Removes the render args that the last setParallelRenderArgsTLS() call set on this thread (and those of
     * the RotoPaint nodes they list).
     **/
    void invalidateParallelRenderArgsTLS();

    ParallelRenderArgsPtr getParallelRenderArgsTLS() const;

    // The color channels of an alpha-only image converted to RGB or RGBA in the current render: those of its render
    // args (ParallelRenderArgs::alphaToColor), else the project's (Project::getAlphaToColor())
    AlphaToColorEnum getAlphaToColorOfRender() const;

    // What unlicensed OpenFX plug-ins are told to do in the current render: the value its render args captured
    // (ParallelRenderArgs::unlicensedRenderContinued), else the preference (Settings::isUnlicensedRenderContinued(), for
    // an action outside a render tree, such as the BeginSequenceRender of a sequential writer)
    bool isUnlicensedRenderContinuedOfRender() const;

    //Implem in ParallelRenderArgs.cpp
    static StatusEnum getInputsRoIsFunctor(bool useTransforms,
                                           double time,
                                           ViewIdx view,
                                           unsigned originalMipmapLevel,
                                           const NodePtr & node,
                                           const NodePtr& callerNode,
                                           const NodePtr & treeRoot,
                                           const RectD & canonicalRenderWindow,
                                           FrameRequestMap & requests);

    /**
     * @brief Visit recursively the compositing tree and computes required information about region of interests for each node and
     * for each frame/view pair. This helps to call render a single time per frame/view pair for a node.
     * Implem is in ParallelRenderArgs.cpp
     **/
    static StatusEnum computeRequestPass(double time,
                                         ViewIdx view,
                                         unsigned int mipmapLevel,
                                         const RectD & renderWindow,
                                         const NodePtr & treeRoot,
                                         FrameRequestMap & request);

    // Implem is in ParallelRenderArgs.cpp
    /// Why this effect, which renders with a GPU API, takes the image of its input inputNb in RAM (GPUTarget::broken): the
    /// planes at this depth, asked at another time than the render's or not, and hostStep: GPUTarget::hostStep
    std::optional<GPUChainBreak> whyInputInRAM(int inputNb, const std::list<ImagePlaneDesc>& planes, ImageBitDepthEnum depth,
                                               bool atOtherTime, const std::optional<GPUChainBreak>& hostStep) const;

    static EffectInstance::RenderRoIRetCode treeRecurseFunctor(bool isRenderFunctor,
                                                               const NodePtr & node,
                                                               const FramesNeededMap & framesNeeded,
                                                               const RoIMap & inputRois,
                                                               const InputMatrixMapPtr & reroutesMap,
                                                               bool useTransforms,         // roi functor specific
                                                               const std::optional<GPUTarget>& gpuTarget, // render functor specific: how this render takes its inputs
                                                               unsigned int originalMipmapLevel,         // roi functor specific
                                                               double time,
                                                               ViewIdx view,
                                                               const NodePtr & treeRoot,
                                                               FrameRequestMap* requests,          // roi functor specific
                                                               FrameViewRequest* fvRequest,          // roi functor specific: the render that asks
                                                               EffectInstance::InputImagesMap* inputImages,         // render functor specific
                                                               const EffectInstance::ComponentsNeededMap* neededComps,         // render functor specific
                                                               bool useScaleOneInputs,         // render functor specific
                                                               bool byPassCache);         // render functor specific


    /**
     * @brief Don't override this one, override onKnobValueChanged instead.
     **/
    virtual bool onKnobValueChanged_public(KnobI* k, ValueChangedReasonEnum reason, double time, ViewSpec view, bool originatedFromMainThread) OVERRIDE FINAL;

    /**
     * @brief Returns a pointer to the first non disabled upstream node, following from each disabled node its input B
     * (A for the Shuffle before version 3), else the other one of A and B, else its first non optional input, else its
     * first optional input. If this node is not disabled, it will return a pointer to this; if a disabled node has no
     * input, a pointer to it.
     **/
    EffectInstancePtr getNearestNonDisabled() const;

    /**
     * @brief Returns the input that this node passes through when it is disabled: its main input (B of a Merge), else its
     * first connected input that is not optional, else its first connected input, which can then be a mask. NULL if no
     * input is connected.
     **/
    EffectInstancePtr getInputPassedWhenDisabled() const;

    /**
     * @brief Same as getNearestNonDisabled except that it looks for the nearest non identity node, following the
     * identity input of each identity node.
     * This function calls the action isIdentity and getRegionOfDefinition and can be expensive!
     **/
    EffectInstancePtr getNearestNonIdentity(double time);

    /**
     * @brief This is purely for the OfxEffectInstance derived class, but passed here for the sake of abstraction
     **/
    bool refreshMetadata_public(bool recurse);

    virtual void onChannelsSelectorRefreshed() {}

    void setDefaultMetadata();

protected:

    bool refreshMetadata_internal();

    bool setMetadataInternal(const NodeMetadata& metadata);

    virtual void onMetadataRefreshed(const NodeMetadata& /*metadata*/) {}

    /**
     * @brief Refreshes the metadata of this node and of every node downstream (Node::getInputRelatedDataOutputs()), each
     * once, in a depth-first walk. As long as the outputs of a node are refreshed, its ClipPreferencesRunning_RAII guard
     * stays set, and a node whose guard is set is skipped. Returns whether the metadata of this node changed.
     **/
    bool refreshMetadata_recursive();

    friend class ClipPreferencesRunning_RAII;
    void setClipPreferencesRunning(bool running);

public:


    ///////////////////////Metadatas related////////////////////////

    /**
     * @brief Returns the preferred metadata to render with
     * This should only be called to compute the clip preferences, call the appropriate
     * getters to get the actual values.
     * The default implementation gives reasonable values appropriate to the context of the node (the inputs)
     * and the values reported by the supported components/bitdepth
     *
     * This should not be reimplemented except for OpenFX which already has its default specification
     * for clip Preferences, see setDefaultClipPreferences()
     * Returns eStatusOK on success, eStatusFailed on failure.
     *
     **/
    StatusEnum getPreferredMetadata_public(NodeMetadata& metadata);

protected:

    virtual StatusEnum getPreferredMetadata(NodeMetadata& /*metadata*/) { return eStatusOK; }

private:

    StatusEnum getDefaultMetadata(NodeMetadata& metadata);

public:



    /**
     * @brief Returns whether the effect is frame-varying (i.e: a Reader with different images in the sequence)
     **/
    bool isFrameVarying() const;

    /**
     * @brief Returns whether the current node and/or the tree upstream is frame varying or animated.
     * It is frame varying/animated if at least one of the node is animated/varying
     **/
    bool isFrameVaryingOrAnimated_Recursive() const;

    /**
     * @brief Returns the preferred output frame rate to render with
     **/
    double getFrameRate() const;

    /**
     * @brief Returns the preferred premultiplication flag for the output image
     **/
    ImagePremultiplicationEnum getPremult() const;

    /**
     * @brief If true, the plug-in knows how to render frames at non integer times. If false
     * this is the hint indicating that the plug-ins can only render integer frame times (such as a Reader)
     **/
    bool canRenderContinuously() const;

    /**
     * @brief Returns the field ordering of images produced by this plug-in
     **/
    ImageFieldingOrderEnum getFieldingOrder() const;

    /**
     * @brief Returns the pixel aspect ratio, depth and components for the given input.
     * If inputNb equals -1 then this function will check the output components.
     **/
    double getAspectRatio(int inputNb) const;
    void getMetadataComponents(int inputNb, ImagePlaneDesc* plane, ImagePlaneDesc* pairedPlane) const;
    int getMetadataNComps(int inputNb) const;

    ImageBitDepthEnum getBitDepth(int inputNb) const;


    ///////////////////////End Metadatas related////////////////////////


    virtual void lock(const std::shared_ptr<Image> & entry) OVERRIDE FINAL;
    virtual bool tryLock(const std::shared_ptr<Image> & entry) OVERRIDE FINAL;
    virtual void unlock(const std::shared_ptr<Image> & entry) OVERRIDE FINAL;
    virtual bool canSetValue() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void abortAnyEvaluation(bool keepOldestRender = true) OVERRIDE FINAL;
    virtual void abortAnyEvaluationForValueChange() OVERRIDE FINAL;
    virtual double getCurrentTime() const OVERRIDE WARN_UNUSED_RETURN;
    virtual ViewIdx getCurrentView() const OVERRIDE WARN_UNUSED_RETURN;
    virtual bool getCanTransform() const
    {
        return false;
    }

    RenderScale getOverlayInteractRenderScale() const;

    SequenceTime getFrameRenderArgsCurrentTime() const;

    ViewIdx getFrameRenderArgsCurrentView() const;

    virtual bool getInputsHoldingTransform(std::list<int>* /*inputs*/) const
    {
        return false;
    }

    bool getThreadLocalRegionsOfInterests(RoIMap & roiMap) const;

    /// the OpenGL slot of the frame render on this thread (ParallelRenderArgs::openGLLease), nullptr if none
    const OpenGLFrameLease* getThreadLocalOpenGLFrameLease() const;

    /**
     * @brief Called on the thread of a GPU render action when an input could not be given to the API (OpenGL: it
     * could not be loaded into a texture, clipLoadTexture failed with kOfxStatErrMemory, #1945; a buffer API:
     * GPURenderSession::failed()): the frame is then rendered again without the API, whatever the action returns.
     * Nothing outside a GPU render.
     **/
    void setThreadLocalGPUInputFailed();

    /**
     * @brief True if this thread renders upstream of a GPU render action whose input could not be rendered without
     * waiting for another render (#1998, see GPURenderAction in EffectInstanceRenderRoI.cpp): the failures of the
     * renders on the way are not theirs (no persistent message), and the GPU effect renders again on the CPU.
     **/
    static bool isUpstreamOfRefusedGPUWait();

    /// The calling thread holds a render lock (the lock of a node or of an Unsafe plug-in, see RenderLock in
    /// EffectInstanceRenderRoI.cpp)
    static bool isRenderLockHeldByThisThread();

    /**
     * @brief Locks lock for reading, around an action on this thread (the clip preferences of an OFX effect, which
     * the main thread writes in OfxEffectInstance::onMetadataRefreshed()). In an OpenGL render action of this thread,
     * or upstream of one, where the thread holds an OpenGL context and nothing may wait (see GPURenderAction in
     * EffectInstanceRenderRoI.cpp), the lock is only tried (#2701): when it is not free (a writer holds it, or waits
     * for it, which blocks the new readers), the GPU render action renders the frame again without the GPU, as when
     * an input can't be rendered without waiting; this throws then (a std::bad_alloc, as GPURenderAction::refuseWait()).
     * Unlock it with lock->unlock().
     **/
    static void lockForReadInAction(QRecursiveReadWriteLock* lock) ACQUIRE_SHARED(lock);

    /**
     * @brief The lock that the actions of the effect take for reading (lockForReadInAction()), around its clip
     * preferences (OfxEffectInstance), or NULL. A render holds it from before its OpenGL context to the end of its
     * OpenGL action, and, upstream of an OpenGL action, from before the Begin Sequence Render action to after the End
     * one, so that the actions in between take it again at once (it is recursive) and are never refused (#2701).
     **/
    virtual QRecursiveReadWriteLock* getClipPreferencesLock() const
    {
        return nullptr;
    }

    /// The lock of the Unsafe plug-in that the render action of the calling thread holds, for the threads of the
    /// multi-thread suite that the action starts (SpawnedThreadRenderLock): NULL if it holds none
    static RenderLock* getRenderLockForSpawnedThreads();

    /**
     * @brief On a thread of the multi-thread suite, while it runs a thread function (OfxHost::multiThread()): the
     * thread holds the lock of the Unsafe plug-in whose render action started it, for that action, with the action's
     * thread (#2697), and its renders upstream release it and take it again, as on the action's thread (see RenderLock
     * in EffectInstanceRenderRoI.cpp). Constructed while the action's thread holds the lock, from
     * getRenderLockForSpawnedThreads() on that thread (NULL: nothing).
     **/
    class SpawnedThreadRenderLock
    {
    public:
        explicit SpawnedThreadRenderLock(RenderLock* spawnerLock);
        ~SpawnedThreadRenderLock();
        SpawnedThreadRenderLock(const SpawnedThreadRenderLock&) = delete;
        SpawnedThreadRenderLock& operator=(const SpawnedThreadRenderLock&) = delete;

    private:
        const std::unique_ptr<RenderLock> _lock;
    };

    /**
     * @brief On the thread of a render action, while it waits for the threads of the multi-thread suite that it
     * started: releases the hold of this thread on lock, the lock of the Unsafe plug-in that the threads hold for the
     * action (getRenderLockForSpawnedThreads() on this thread, given to their SpawnedThreadRenderLock; NULL: nothing),
     * and takes it again when destroyed (#2697).
     **/
    class SpawnerRenderLockRelease
    {
    public:
        explicit SpawnerRenderLockRelease(RenderLock* lock);
        ~SpawnerRenderLockRelease();
        SpawnerRenderLockRelease(const SpawnerRenderLockRelease&) = delete;
        SpawnerRenderLockRelease& operator=(const SpawnerRenderLockRelease&) = delete;

    private:
        RenderLock* const _lock;
        const bool _released;
    };

    void getThreadLocalInputImages(InputImagesMap* images) const;

    void addThreadLocalInputImageTempPointer(int inputNb, const ImagePtr & img);

    bool getThreadLocalRotoPaintTreeNodes(NodesList* nodes) const;


    virtual bool isMultiPlanar() const
    {
        return false;
    }

    // the result of getComponentsNeededAndProduced()
    enum ComponentsNeededStatusEnum
    {
        eComponentsNeededStatusOK, // the outputs are set, and may be cached
        eComponentsNeededStatusDefault, // the outputs are the defaults (an OFX plug-in returned kOfxStatFailed): not cached
        eComponentsNeededStatusFailed, // the effect failed: the outputs are left as they were
        eComponentsNeededStatusOutOfMemory // the same, because the effect ran out of memory (kOfxStatErrMemory)
    };

    enum PassThroughEnum
    {
        ePassThroughBlockNonRenderedPlanes,
        ePassThroughPassThroughNonRenderedPlanes,
        ePassThroughRenderAllRequestedPlanes
    };

    virtual EffectInstance::PassThroughEnum isPassThroughForNonRenderedPlanes() const
    {
        return ePassThroughPassThroughNonRenderedPlanes;
    }

    virtual bool isViewAware() const
    {
        return false;
    }

    enum ViewInvarianceLevel
    {
        eViewInvarianceAllViewsVariant,
        eViewInvarianceOnlyPassThroughPlanesVariant,
        eViewInvarianceAllViewsInvariant,
    };

    virtual ViewInvarianceLevel isViewInvariant() const
    {
        return eViewInvarianceAllViewsVariant;
    }



    struct RenderActionArgs
    {
        double time;
        RenderScale originalScale;
        RenderScale mappedScale;
        RectI roi;
        std::list<std::pair<ImagePlaneDesc, ImagePtr> > outputPlanes;
        EffectInstance::InputImagesMap inputImages;
        ViewIdx view;
        bool isSequentialRender;
        bool isRenderResponseToUserInteraction;
        bool byPassCache;
        bool draftMode;
        bool useOpenGL;
        void* glContextData; ///< the plug-in's kNatronOfxImageEffectPropOpenGLContextData on this context, if any
        std::bitset<4> processChannels;
        int gpuAttempt = 1; ///< see ImagePlanesToRender
        bool fixNaNs = false; ///< the NaNs of the output are to be converted (convertNaNs()), when its pixels are in RAM
    };

protected:
    /**
     * @brief Must fill the image 'output' for the region of interest 'roi' at the given time and
     * at the given scale.
     * Pre-condition: render() has been called for all inputs so the portion of the image contained
     * in output corresponding to the roi is valid.
     * Note that this function can be called concurrently for the same output image but with different
     * rois, depending on the threading-affinity of the plug-in.
     **/
    virtual StatusEnum render(const RenderActionArgs & /*args*/) WARN_UNUSED_RETURN
    {
        return eStatusOK;
    }

    // transformEdges: set to the edge handling of the transform (kNatronOfxImageEffectPropTransformEdges, ofxNatron.h:
    // 0 none, 1 black outside, 2 extend edges) when it returns eStatusOK. It is never null (getTransform_public() passes
    // a local), and it is 0 on entry
    virtual StatusEnum getTransform(double /*time*/,
                                    const RenderScale & /*renderScale*/,
                                    bool /*draftRender*/,
                                    ViewIdx /*view*/,
                                    EffectInstancePtr* /*inputToTransform*/,
                                    Transform::Matrix3x3* /*transform*/,
                                    int* /*transformEdges*/) WARN_UNUSED_RETURN
    {
        return eStatusReplyDefault;
    }

public:


    StatusEnum render_public(const RenderActionArgs & args) WARN_UNUSED_RETURN;
    // transformEdges, if not null: the edge handling of the transform (see getTransform())
    StatusEnum getTransform_public(double time,
                                   const RenderScale & renderScale,
                                   bool draftRender,
                                   ViewIdx view,
                                   EffectInstancePtr* inputToTransform,
                                   Transform::Matrix3x3* transform,
                                   int* transformEdges = nullptr) WARN_UNUSED_RETURN;

protected:
/**
 * @brief Can be overloaded to indicates whether the effect is an identity, i.e it doesn't produce
 * any change in output.
 * @param time The time of interest
 * @param scale The scale of interest
 * @param rod The image region of definition, in canonical coordinates
 * @param view The view we 're interested in
 * @param inputTime[out] the input time to which this plugin is identity of
 * @param inputNb[out] the input number of the effect that is identity of.
 * The special value of -2 indicates that the plugin is identity of itself at another time
 **/
    virtual bool isIdentity(double /*time*/,
                            const RenderScale & /*scale*/,
                            const RectI & /*roi*/,
                            ViewIdx /*view*/,
                            double* /*inputTime*/,
                            ViewIdx* /*inputView*/,
                            int* /*inputNb*/) WARN_UNUSED_RETURN
    {
        return false;
    }

public:


    bool isIdentity_public(bool useIdentityCache, // only set to true when calling for the whole image (not for a subrect)
                           U64 hash,
                           double time,
                           const RenderScale & scale,
                           const RectI & renderWindow,
                           ViewIdx view,
                           double* inputTime,
                           ViewIdx* inputView,
                           int* inputNb) WARN_UNUSED_RETURN;

    /**
     * @brief Indicates how many simultaneous renders the plugin can deal with.
     * RenderSafetyEnum::eRenderSafetyUnsafe - indicating that only a single 'render' call can be made at any time among all instances,
     * RenderSafetyEnum::eRenderSafetyInstanceSafe - indicating that any instance can have a single 'render' call at any one time,
     * RenderSafetyEnum::eRenderSafetyFullySafe - indicating that any instance of a plugin can have multiple renders running simultaneously
     * RenderSafetyEnum::eRenderSafetyFullySafeFrame - Same as eRenderSafetyFullySafe but the plug-in also flagged  kOfxImageEffectPluginPropHostFrameThreading to true.
     **/
    virtual RenderSafetyEnum renderThreadSafety() const WARN_UNUSED_RETURN = 0;

    /*@brief The derived class should query this to abort any long process
       in the engine function.*/
    bool aborted() const WARN_UNUSED_RETURN;


    /** @brief Returns the image computed by the input 'inputNb' at the given time and scale for the given view.
     * @param dontUpscale If the image is retrieved is downscaled but the plug-in doesn't support the user of
     * downscaled images by default we upscale the image. If dontUpscale is true then we don't do this upscaling.
     *
     * @param roiPixel If non NULL will be set to the render window used to render the image, that is, either the
     * region of interest of this effect on the input effect we want to render or the optionalBounds if set, but
     * converted to pixel coordinates
     * @param transform If non NULL will be set to the folded transform of the input (see tryConcatenateTransforms()),
     * or to NULL
     * @param transformEdges If non NULL will be set to the edge handling of that folded transform
     * (kNatronOfxImageEffectPropTransformEdges, ofxNatron.h), or to 0
     */
    ImagePtr getImage(int inputNb,
                                      const double time,
                                      const RenderScale & scale,
                                      const ViewIdx view,
                                      const RectD *optionalBounds, //!< optional region in canonical coordinates
                                      const ImagePlaneDesc* layer, //< if set, fetch this specific layer, otherwise use what's in the clip pref
                                      const bool mapToClipPrefs,
                                      const bool dontUpscale,
                                      const ImageBitDepthEnum* textureDepth,
                                      RectI* roiPixel,
                                      Transform::Matrix3x3Ptr* transform = 0,
                                      int* transformEdges = nullptr) WARN_UNUSED_RETURN;
    virtual void aboutToRestoreDefaultValues() OVERRIDE FINAL;
    virtual bool shouldCacheOutput(bool isFrameVaryingOrAnimated, double time, ViewIdx view, int visitsCount) const;

    /**
     * @brief Can be derived to get the region that the plugin is capable of filling.
     * This is meaningful for plugins that generate images or transform images.
     * By default it returns in rod the union of all inputs RoD and eStatusReplyDefault is returned.
     * @param isProjectFormat[out] If set to true, then rod is taken to be equal to the current project format.
     * In case of failure the plugin should return eStatusFailed.
     * @returns eStatusOK, eStatusReplyDefault, or eStatusFailed. rod is set except if return value is eStatusOK or eStatusReplyDefault.
     **/
    virtual StatusEnum getRegionOfDefinition(U64 hash, double time, const RenderScale & scale, ViewIdx view, RectD* rod) WARN_UNUSED_RETURN;

protected:


    virtual void calcDefaultRegionOfDefinition(U64 hash, double time, const RenderScale & scale, ViewIdx view, RectD *rod);

    /**
     * @brief If the instance rod is infinite, returns the union of all connected inputs. If there's no input this returns the
     * project format.
     * @returns true if the rod is set to the project format.
     **/
    bool ifInfiniteApplyHeuristic(U64 hash,
                                  double time,
                                  const RenderScale & scale,
                                  ViewIdx view,
                                  RectD* rod); //!< input/output

    /**
     * @brief Can be derived to indicate for each input node what is the region of interest
     * of the node at time 'time' and render scale 'scale' given a render window.
     * For example a blur plugin would specify what it needs
     * from inputs in order to do a blur taking into account the size of the blurring kernel.
     * By default, it returns renderWindow for each input.
     **/
    virtual void getRegionsOfInterest(double time,
                                      const RenderScale & scale,
                                      const RectD & outputRoD,   //!< the RoD of the effect, in canonical coordinates
                                      const RectD & renderWindow,   //!< the region to be rendered in the output image, in Canonical Coordinates
                                      ViewIdx view,
                                      RoIMap* ret);

    /**
     * @brief Can be derived to indicate for each input node what is the frame range(s) (which can be discontinuous)
     * that this effects need in order to render the frame at the given time.
     **/
    virtual FramesNeededMap getFramesNeeded(double time, ViewIdx view) WARN_UNUSED_RETURN;


    /**
     * @brief Can be derived to get the frame range wherein the plugin is capable of producing frames.
     * By default it is the union of the frame ranges of the connected inputs but the masks
     * (getUnionOfInputFrameRanges()).
     * In case of failure the plugin should return eStatusFailed.
     **/
    virtual void getFrameRange(double *first, double *last);

    // the inputs that getUnionOfInputFrameRanges() counts
    enum FrameRangeInputsEnum
    {
        eFrameRangeInputsAll, // every input: the default of OpenFX effects in the contexts other than General
        eFrameRangeInputsNotMasks, // the inputs but the masks: Natron's default for its built-in nodes
        eFrameRangeInputsNotOptional, // the non-optional inputs: the OpenFX default in the General context
    };

    /**
     * @brief The union of the frame ranges of the connected inputs that count: the first of the firsts and the last of
     * the lasts, so an infinite input makes it infinite. Infinite if no connected input counts.
     **/
    void getUnionOfInputFrameRanges(FrameRangeInputsEnum counted, double *first, double *last);

    /**
     * @brief Returns true if the value of renderScale is supported for the given the value of supportsRS.
     **/
    static bool isSupportedRenderScale(SupportsEnum supportsRS, const RenderScale renderScale)
    {
        return (supportsRS != eSupportsNo) || (renderScale == RenderScale::identity);
    }

public:

    StatusEnum getRegionOfDefinition_public(U64 hash,
                                            double time,
                                            const RenderScale & scale,
                                            ViewIdx view,
                                            RectD* rod,
                                            bool* isProjectFormat) WARN_UNUSED_RETURN;

    StatusEnum getRegionOfDefinitionFromCache(U64 hash,
                                              double time,
                                              const RenderScale & scale,
                                              ViewIdx view,
                                              RectD* rod,
                                              bool* isProjectFormat) WARN_UNUSED_RETURN;

public:


    void getRegionsOfInterest_public(double time,
                                     const RenderScale & scale,
                                     const RectD & outputRoD,
                                     const RectD & renderWindow,   //!< the region to be rendered in the output image, in Canonical Coordinates
                                     ViewIdx view,
                                     RoIMap* ret);

    FramesNeededMap getFramesNeeded_public(U64 hash, double time, ViewIdx view, unsigned int mipmapLevel) WARN_UNUSED_RETURN;

    void getFrameRange_public(U64 hash, double *first, double *last, bool bypasscache = false);

    /**
     * @brief Override to initialize the overlay interact. It is called only on the
     * live instance.
     **/
    virtual void initializeOverlayInteract()
    {
    }

    void setCurrentViewportForOverlays_public(OverlaySupport* viewport);
    OverlaySupport* getCurrentViewportForOverlays() const;

    /**
     * @brief The viewport is being destroyed (its viewer is deleted): if it is the calling viewport of the overlays
     * (setCurrentViewportForOverlays_public()), they have none any more, instead of a pointer to the destroyed
     * viewport. The viewers set it before each overlay action, but a plug-in also reads it outside the actions (the
     * interact properties from a parameter change, or a timer), and so do the built-in overlays (#2753).
     **/
    void forgetViewportForOverlays(OverlaySupport* viewport);

protected:

    virtual void setCurrentViewportForOverlays(OverlaySupport* /*viewport*/)
    {
    }

public:


    /**
     * @brief Overload this and return true if your operator should display a preview image by default.
     **/
    virtual bool makePreviewByDefault() const WARN_UNUSED_RETURN
    {
        return isReader();
    }

    /**
     * @brief Called on generator effects upon creation if they have an image input file field.
     **/
    void openImageFileKnob();


    /**
     * @brief Used to bracket a series of call to onKnobValueChanged(...) in case many complex changes are done
     * at once. If not called, onKnobValueChanged() will call automatically bracket its call be a begin/end
     * but this can lead to worse performance. You can overload this to make all changes to params at once.
     **/
    virtual void beginKnobsValuesChanged(ValueChangedReasonEnum /*reason*/) OVERRIDE
    {
    }

    /**
     * @brief Used to bracket a series of call to onKnobValueChanged(...) in case many complex changes are done
     * at once. If not called, onKnobValueChanged() will call automatically bracket its call be a begin/end
     * but this can lead to worse performance. You can overload this to make all changes to params at once.
     **/
    virtual void endKnobsValuesChanged(ValueChangedReasonEnum /*reason*/) OVERRIDE
    {
    }

    /**
     * @brief Can be overloaded to clear any cache the plugin might be
     * handling on his side.
     **/
    virtual void purgeCaches()
    {
    };
    virtual void clearLastRenderedImage();

    void clearActionsCache();

    /**
     * @brief Use this function to post a transient message to the user. It will be displayed using
     * a dialog. The message can be of 4 types...
     * INFORMATION_MESSAGE : you just want to inform the user about something.
     * eMessageTypeWarning : you want to inform the user that something important happened.
     * eMessageTypeError : you want to inform the user an error occurred.
     * eMessageTypeQuestion : you want to ask the user about something.
     * The function will return true always except for a message of type eMessageTypeQuestion, in which
     * case it returns true only if the user pressed the 'Yes' button: false if the user answered 'No', or could not
     * be asked (use question() to tell these apart).
     * @param content The message you want to pass.
     **/
    bool message(MessageTypeEnum type, const std::string & content) const;

    /**
     * @brief Ask the user a yes/no question (see Node::question()): eStandardButtonYes, eStandardButtonNo, or
     * eStandardButtonNoButton if the user could not be asked.
     **/
    StandardButtonEnum question(const std::string & content) const;

    /**
     * @brief Use this function to post a persistent message to the user. It will be displayed on the
     * node's graphical interface and on any connected viewer. The message can be of 3 types...
     * INFORMATION_MESSAGE : you just want to inform the user about something.
     * eMessageTypeWarning : you want to inform the user that something important happened.
     * eMessageTypeError : you want to inform the user an error occurred.
     * @param content The message you want to pass.
     **/
    void setPersistentMessage(MessageTypeEnum type, const std::string & content);

    /**
     * @brief Test if a persistent message is set.
     **/
    bool hasPersistentMessage();

    /**
     * @brief Clears any message posted previously by setPersistentMessage.
     **/
    void clearPersistentMessage(bool recurse);

    /**
     * @brief Does this effect supports tiling ?
     * http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxImageEffectPropSupportsTiles
     * If a clip or plugin does not support tiled images, then the host should supply
     * full RoD images to the effect whenever it fetches one.
     **/
    virtual bool supportsTiles() const
    {
        return false;
    }

    /**
     * @brief Does this effect supports multiresolution ?
     * http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxImageEffectPropSupportsMultiResolution
     * Multiple resolution images mean...
     * input and output images can be of any size
     * input and output images can be offset from the origin
     **/
    virtual bool supportsMultiResolution() const
    {
        return true;
    }

    /**
     * @brief Does this effect supports rendering at a different scale than 1 ?
     * There is no OFX property for this purpose. The only solution found for OFX is that if a render
     * or isIdentity with renderscale != 1 fails, the host retries with renderscale = 1 (and upscaled images).
     * If the renderScale support was not set, this throws an exception.
     **/
    bool supportsRenderScale() const;

    SupportsEnum supportsRenderScaleMaybe() const;

    /// should be set during effect initialization, but may also be set by the first getRegionOfDefinition with scale != 1 that succeeds
    void setSupportsRenderScaleMaybe(EffectInstance::SupportsEnum s) const;

    virtual bool supportsRenderQuality() const { return false; }

    /**
     * @brief Does this effect can support multiple clips PAR ?
     * http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxImageEffectPropSupportsMultipleClipPARs
     * If a plugin does not accept clips of differing PARs, then the host must resample all images fed to that effect to agree with the output's PAR.
     * If a plugin does accept clips of differing PARs, it will need to specify the output clip's PAR in the kOfxImageEffectActionGetClipPreferences action.
     **/
    virtual bool supportsMultipleClipPARs() const
    {
        return false;
    }

    virtual bool supportsMultipleClipDepths() const
    {
        return false;
    }

    virtual bool supportsMultipleClipFPSs() const
    {
        return false;
    }

    virtual bool doesTemporalClipAccess() const
    {
        return false;
    }

    virtual PluginOpenGLRenderSupport supportsOpenGLRender() const
    {
        return ePluginOpenGLRenderSupportNone;
    }

    /// The instance's support of a buffer GPU API (OpenCL, Metal, CUDA: GPURender.h); OpenGL's is supportsOpenGLRender()
    virtual GPUSupport supportsGPURender(GPUApi api) const;

    /// The instance can render on the CPU: kOfxImageEffectPropCPURenderSupported isn't "false", and it needs no OpenGL
    /// unless it set kOfxImageEffectPropCPURenderSupported to "true" itself (OfxEffectInstance::canRenderOnCPU())
    virtual bool canRenderOnCPU() const
    {
        return true;
    }

    /// The instance asks to render on the GPU only between nodes that render there
    /// (kNatronOfxImageEffectPropGPUOnlyInChain, GPUOnlyInChain.h); Node::isGPUOnlyInChain() tells whether it does
    virtual bool isGPUOnlyInChain() const
    {
        return false;
    }

    /**
     * @brief If this effect is a writer then the file path corresponding to the output images path will be fed
     * with the content of pattern.
     **/
    void setOutputFilesForWriter(const std::string & pattern);

    /**
     * @brief Constructs a new memory holder, with nBytes allocated. If the allocation failed, bad_alloc is thrown
     **/
    PluginMemoryPtr newMemoryInstance(size_t nBytes) WARN_UNUSED_RETURN;

    /// used to count the memory used by a plugin
    /// Don't call these, they're called by PluginMemory automatically
    void registerPluginMemory(size_t nBytes);
    void unregisterPluginMemory(size_t nBytes);

    void addPluginMemoryPointer(const PluginMemoryPtr& mem);
    void removePluginMemoryPointer(const PluginMemory* mem);

    void clearPluginMemoryChunks();

    /**
     * @brief Called when the user opens the settings panel of the node (the first time, right after
     * each param had its default value set, and each time it is opened again).
     * Calls to beginEditKnobs() and endEditKnobs() alternate: a second beginEditKnobs() does nothing.
     **/
    virtual void beginEditKnobs()
    {
    }

    /**
     * @brief Called when the last editor of the node is gone: its settings panel was closed, or the node
     * was deactivated or is being destroyed. Does nothing if beginEditKnobs() was not called.
     **/
    virtual void endEditKnobs()
    {
    }

    /**
     * @brief True between beginEditKnobs() and endEditKnobs().
     **/
    virtual bool isEditingKnobs() const
    {
        return false;
    }

    /**
     * @brief Called everytimes an input connection is changed
     **/
    virtual void onInputChanged(int inputNo);

    /**
     * @brief Called once on each node of a project that was just loaded, when all its nodes, links and input
     * connections are restored and the clip preferences are computed, before the first render
     * (see Node::onInputsRestoredAfterProjectLoad()), if wantsInputsRestoredAfterProjectLoad().
     **/
    virtual void onInputsRestoredAfterProjectLoad() {}

    /**
     * @brief Whether onInputsRestoredAfterProjectLoad() does something: if not, the render thread storage it needs is
     * not set up.
     **/
    virtual bool wantsInputsRestoredAfterProjectLoad() const
    {
        return false;
    }

    /**
     * @brief If the plug-in calls gotoTime (OfxTimeLineSuiteV1) in an instance changed action, the knobs read their
     * values without a time (getValue()) at the time of the render args of that action (getCurrentTime()): this sets
     * that time, so that they read them at the new time of the timeline. Other render args keep their time.
     **/
    void updateThreadLocalRenderTime(double time);

    bool isDuringPaintStrokeCreationThreadLocal() const;

    /**
     * @brief Whether this thread renders a thumbnail of this effect: the output of a node preview (see
     * ParallelRenderArgs::isThumbnailRender). Its actions then don't use the actions cache, and its images are cached
     * apart (ImageKey), since the plug-in may answer differently.
     **/
    bool isThumbnailRenderThreadLocal() const;

    /**
     * @brief Whether the results of the actions of this effect (isIdentity, getRegionOfDefinition, getFramesNeeded,
     * getComponentsNeeded) depend on its render args on this thread, not only on its hash and the time asked
     * (RenderTimeHold: the time it holds). They are then neither taken from nor put into the actions cache, which is
     * keyed by hash and time.
     **/
    virtual bool actionsDependOnRenderArgs() const { return false; }

    struct PlaneToRender
    {
        //Points to the fullscale image if render scale is not supported by the plug-in, or downscaleImage otherwise
        ImagePtr fullscaleImage;

        //Points to the image to be rendered
        ImagePtr downscaleImage;

        //Points to the image that the plug-in can render (either fullScale or downscale)
        ImagePtr renderMappedImage;

        //Points to a temporary image that the plug-in will render
        ImagePtr tmpImage;

        /*
           In the event where the fullScaleImage is in the cache but we must resize it to render a portion unallocated yet and
           if the render is issues directly from getImage() we swap image in cache instead of taking the write lock of fullScaleImage
         */
        ImagePtr cacheSwapImage;
        void* originalCachedImage;

        /**
         * This is set to true if this plane is allocated with allocateImagePlaneAndSetInThreadLocalStorage()
         **/
        bool isAllocatedOnTheFly;

        PlaneToRender()
            : fullscaleImage()
            , downscaleImage()
            , renderMappedImage()
            , tmpImage()
            , cacheSwapImage()
            , originalCachedImage(0)
            , isAllocatedOnTheFly(false)
        {
        }
    };

    struct RectToRender
    {
        EffectInstancePtr identityInput;
        RectI rect;
        RoIMap inputRois;
        EffectInstance::InputImagesMap imgs;
        double identityTime;
        bool isIdentity;
        ViewIdx identityView;
    };

    struct ImagePlanesToRender
    {
        std::list<RectToRender> rectsToRender;
        std::map<ImagePlaneDesc, PlaneToRender> planes;
        std::map<int, ImagePremultiplicationEnum> inputPremult;
        ImagePremultiplicationEnum outputPremult;
        bool useOpenGL;
        /// rendered with a GPU API, OpenGL or another one (GPURender.h): the render window in one action, on the frame's
        /// thread, not cached
        bool useGPU;
        void* glContextData; ///< see RenderActionArgs::glContextData
        /// 1, or more if the render failed with this number of GPU APIs less one: for the log
        int gpuAttempt = 1;

        ImagePlanesToRender()
            : rectsToRender()
            , planes()
            , inputPremult()
            , outputPremult(eImagePremultiplicationPremultiplied)
            , useOpenGL(false)
            , useGPU(false)
            , glContextData(nullptr)
        {
        }
    };

    typedef std::shared_ptr<ImagePlanesToRender> ImagePlanesToRenderPtr;

    /**
     * @brief If the caller thread is currently rendering an image, it will return a pointer to it
     * otherwise it will return NULL.
     * This function also returns the current renderWindow that is being rendered on that image
     * To be called exclusively on a render thread.
     *
     * WARNING: This call isexpensive and this function should not be called many times.
     **/
    bool getThreadLocalRenderedPlanes(std::map<ImagePlaneDesc, EffectInstance::PlaneToRender >*  planes,
                                      ImagePlaneDesc* planeBeingRendered,
                                      RectI* renderWindow) const;

    /**
     * @brief If the caller thread is currently rendering an image, returns the plane being rendered (set only
     * for an effect that is not multi-planar, else empty), without copying the planes.
     * To be called exclusively on a render thread.
     **/
    bool getThreadLocalPlaneBeingRendered(ImagePlaneDesc* planeBeingRendered) const;

    bool getThreadLocalNeededComponents(ComponentsNeededMapPtr* neededComps) const;

    /**
     * @brief Called when the associated node's hash has changed.
     * This is always called on the main-thread.
     **/
    void onNodeHashChanged(U64 hash);


    virtual void initializeData()
    {
    }

#ifdef DEBUG
    void checkCanSetValueAndWarn() const;
#endif

protected:


#ifdef DEBUG

    /*
       Debug helper to track plug-in that do setValue calls that are forbidden

       http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#SettingParams
       Officially, setValue calls are allowed during the following actions:

       The Create Instance Action
       The The Begin Instance Changed Action
       The The Instance Changed Action
       The The End Instance Changed Action
       The The Sync Private Data Action


     */

    void setCanSetValue(bool can);

    void invalidateCanSetValueFlag();


    bool isDuringActionThatCanSetValue() const;

    class CanSetSetValueFlag_RAII
    {
        EffectInstance* effect;

public:

        CanSetSetValueFlag_RAII(EffectInstance* effect,
                                bool canSetValue)
            : effect(effect)
        {
            effect->setCanSetValue(canSetValue);
        }

        ~CanSetSetValueFlag_RAII()
        {
            effect->invalidateCanSetValueFlag();
        }
    };

    bool checkCanSetValue() const
    {
        return isDuringActionThatCanSetValue();
    }

#define SET_CAN_SET_VALUE(canSetValue) EffectInstance::CanSetSetValueFlag_RAII canSetValueSetter(this, canSetValue)
#else
#define SET_CAN_SET_VALUE(canSetValue) ( (void)0 )
#endif // DEBUG

    /**
     * @brief Called whenever a param changes. It calls the virtual
     * portion paramChangedByUser(...) and brackets the call by a begin/end if it was
     * not done already.
     **/
    virtual bool knobChanged(KnobI* /*k*/,
                             ValueChangedReasonEnum /*reason*/,
                             ViewSpec /*view*/,
                             double /*time*/,
                             bool /*originatedFromMainThread*/)
    {
        return false;
    }

    virtual StatusEnum beginSequenceRender(double /*first*/,
                                           double /*last*/,
                                           double /*step*/,
                                           bool /*interactive*/,
                                           const RenderScale & /*scale*/,
                                           bool /*isSequentialRender*/,
                                           bool /*isRenderResponseToUserInteraction*/,
                                           bool /*draftMode*/,
                                           ViewIdx /*view*/,
                                           bool /*isOpenGLRender*/,
                                           void* /*glContextData*/)
    {
        return eStatusOK;
    }

    virtual StatusEnum endSequenceRender(double /*first*/,
                                         double /*last*/,
                                         double /*step*/,
                                         bool /*interactive*/,
                                         const RenderScale & /*scale*/,
                                         bool /*isSequentialRender*/,
                                         bool /*isRenderResponseToUserInteraction*/,
                                         bool /*draftMode*/,
                                         ViewIdx /*view*/,
                                         bool /*isOpenGLRender*/,
                                         void* /*glContextData*/)
    {
        return eStatusOK;
    }

public:

    /**
     * @brief Push a new undo command to the undo/redo stack associated to this node.
     * The stack takes ownership of the shared pointer, so you should not hold a strong reference to the passed pointer.
     * If no undo/redo stack is present, the command will just be redone once then destroyed.
     **/
    void pushUndoCommand(const UndoCommandPtr& command);

    // Same as the version above, do NOT dereference command after this call as it will be destroyed already, usually this call is
    // made as such: pushUndoCommand(new MyCommand(...))
    void pushUndoCommand(UndoCommand* command);

    /**
     * @brief Set the cursor to be one of the default cursor.
     * @returns True if it successfully set the cursor, false otherwise.
     * Note: this can only be called during an overlay interact action.
     **/
    bool setCurrentCursor(CursorEnum defaultCursor);
    bool setCurrentCursor(const QString& customCursorFilePath);

    ///Doesn't do anything, instead we overridden onKnobValueChanged_public
    virtual bool onKnobValueChanged(KnobI* k,
                                    ValueChangedReasonEnum reason,
                                    double time,
                                    ViewSpec view,
                                    bool originatedFromMainThread) OVERRIDE FINAL;
    StatusEnum beginSequenceRender_public(double first, double last,
                                          double step, bool interactive, const RenderScale & scale,
                                          bool isSequentialRender, bool isRenderResponseToUserInteraction,
                                          bool draftMode,
                                          ViewIdx view,
                                          bool isOpenGLRender,
                                          void* glContextData);
    StatusEnum endSequenceRender_public(double first, double last,
                                        double step, bool interactive, const RenderScale & scale,
                                        bool isSequentialRender, bool isRenderResponseToUserInteraction,
                                        bool draftMode,
                                        ViewIdx view,
                                        bool isOpenGLRender,
                                        void* glContextData);

    virtual bool canHandleRenderScaleForOverlays() const { return true; }


    void drawOverlay_public(double time, const RenderScale & renderScale, ViewIdx view);

    bool onOverlayPenDown_public(double time, const RenderScale & renderScale, ViewIdx view, const QPointF & viewportPos, const QPointF & pos, double pressure, double timestamp, PenType pen, KeyboardModifiers modifiers) WARN_UNUSED_RETURN;

    bool onOverlayPenMotion_public(double time, const RenderScale & renderScale, ViewIdx view, const QPointF & viewportPos, const QPointF & pos, double pressure, double timestamp, KeyboardModifiers modifiers) WARN_UNUSED_RETURN;

    bool onOverlayPenDoubleClicked_public(double time, const RenderScale & renderScale, ViewIdx view, const QPointF & viewportPos, const QPointF & pos) WARN_UNUSED_RETURN;

    bool onOverlayPenUp_public(double time, const RenderScale & renderScale, ViewIdx view, const QPointF & viewportPos, const QPointF & pos, double pressure, double timestamp, KeyboardModifiers modifiers) WARN_UNUSED_RETURN;

    bool onOverlayKeyDown_public(double time, const RenderScale & renderScale, ViewIdx view, Key key, KeyboardModifiers modifiers, const QString& keyText) WARN_UNUSED_RETURN;

    bool onOverlayKeyUp_public(double time, const RenderScale & renderScale, ViewIdx view, Key key, KeyboardModifiers modifiers, const QString& keyText) WARN_UNUSED_RETURN;

    bool onOverlayKeyRepeat_public(double time, const RenderScale & renderScale, ViewIdx view, Key key, KeyboardModifiers modifiers, const QString& keyText) WARN_UNUSED_RETURN;

    bool onOverlayFocusGained_public(double time, const RenderScale & renderScale, ViewIdx view) WARN_UNUSED_RETURN;

    bool onOverlayFocusLost_public(double time, const RenderScale & renderScale, ViewIdx view) WARN_UNUSED_RETURN;

    void setInteractColourPicker_public(const OfxRGBAColourD& color, bool setColor, bool hasColor);

    virtual bool isDoingInteractAction() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    /**
     * @brief Called when the viewer's selection rectangle is cleared or updated.
     * @param modifiers The keyboard modifiers of the input event: for a clear, the pen down that
     * starts the selection rectangle (or the key press that clears it).
     **/
    virtual void onInteractViewportSelectionCleared(KeyboardModifiers /*modifiers*/) {}

    virtual void onInteractViewportSelectionUpdated(const RectD& /*rectangle*/,
                                                    bool /*onRelease*/,
                                                    KeyboardModifiers /*modifiers*/) {}

    void setDoingInteractAction(bool doing);

    /* @brief Overlay support:
     * Just overload this function in your operator.
     * No need to include any OpenGL related header.
     * The coordinate space is  defined by the displayWindow
     * (i.e: (0,0) = bottomLeft and  width() and height() being
     * respectively the width and height of the frame.)
     */
    virtual bool hasOverlay() const
    {
        return false;
    }

    /**
     * @brief The cursor currently requested by the overlay interact of this effect
     * (OFX interact cursors, NatronGitHub/openfx#4).
     * Returns false if the overlay requests the default cursor (or there is no overlay).
     * If customImage is not empty, it is the name (without directory) of a PNG file in the plug-in
     * resources, and hotSpotX/Y are in pixels of the 1x image; otherwise cursor is set.
     * The viewer polls this after each event dispatched to the overlays: unlike change
     * notifications, this also works when several overlays or viewers share the cursor.
     **/
    virtual bool getOverlayCursor(CursorEnum* /*cursor*/,
                                  std::string* /*customImage*/,
                                  int* /*hotSpotX*/,
                                  int* /*hotSpotY*/) const
    {
        return false;
    }

    virtual void redrawOverlayInteract();

    /**
     * @brief Flag that the overlays should be redrawn when this knob changes.
     **/
    void addOverlaySlaveParam(const KnobIPtr& knob);

    void clearOverlaySlaveParams();

    bool isOverlaySlaveParam(const KnobI* knob) const;


    /**
     * @brief Reimplement to control how the host adds the RGBA checkboxes.
     * @returns True if you want the host to add the RGBA checkboxes, false otherwise.
     **/
    virtual bool isHostChannelSelectorSupported(bool* defaultR,
                                                bool* defaultG,
                                                bool* defaultB,
                                                bool* defaultA) const
    {
        *defaultR = true;
        *defaultG = true;
        *defaultB = true;
        *defaultA = true;

        return true;
    }

    /**
     * @brief Reimplement to activate host masking
     * Note that in this case this is expected that getNInputs returns the number of inputs *with* the mask.
     * The function getInputLabel should also return the appropriate label for the mask.
     * The function isInputMask should also return true for this mask index.
     * The mask will be the last input, i.e its index will be getNInputs() - 1.
     **/
    virtual bool isHostMaskingEnabled() const
    {
        return false;
    }

    /**
     * @brief Reimplement to activate host mixing
     **/
    virtual bool isHostMixingEnabled() const
    {
        return false;
    }

    virtual void onKnobsAboutToBeLoaded(const NodeSerializationPtr& /*serialization*/) {}

    /**
     * @brief A knob named name for a link of slave to this effect, which doesn't have such a knob (see
     * KnobI::restoreLinks()): none, but a placeholder (PlaceholderNode) makes one.
     **/
    virtual KnobIPtr createKnobForLink(const KnobIPtr& /*slave*/, const std::string& /*name*/) { return KnobIPtr(); }

    virtual void onKnobsLoaded() {}

    /**
     * @brief knob, a knob that a file of Natron 2.5 didn't save, of a node that the file creates (a project, a copy, the
     * clipboard, or the script of a PyPlug exported by Natron 2.5): reimplement to give it the value that Natron 2.5
     * gave it where the default changed in Natron 2.6, while it is at its default (Node::loadKnobs(),
     * AppInstance::createNodeInternal())
     **/
    virtual void keepNatron25DefaultValue(const KnobIPtr& /*knob*/) {}

    /**
     * @brief Called after all knobs have been loaded and the nod ehas been created
     **/
    virtual void onEffectCreated(bool /*mayCreateFileDialog*/,
                                 const CreateNodeArgs& /*args*/) {}

    virtual void onKnobSlaved(const KnobIPtr& slave, const KnobIPtr& master,
                              int dimension,
                              bool isSlave) OVERRIDE FINAL;

    /**
     * @brief The OpenGL contexts this effect is attached to (kOfxActionOpenGLContextAttached), and its context data:
     * HostSupport's Attachment of the OFX instance, nullptr for an effect that doesn't render with OpenGL.
     **/
    virtual OFX::Host::OpenGL::Attachment* getOpenGLAttachment() { return nullptr; }

    /// the OpenGL context the effect is attached to (its first one), nullptr if none; doesn't create the attachment
    virtual const OFX::Host::OpenGL::Context* getAttachedOpenGLContext() const { return nullptr; }

    /**
     * @brief Sends kOfxActionOpenGLContextDetached on the contexts the effect is attached to (when the effect is
     * deactivated). Called on a thread that holds no OpenGL context.
     **/
    virtual void dettachAllOpenGLContexts() {}

    /**
     * @brief Must return whether the plug-in handles concurrent OpenGL renders or not.
     * By default the OpenFX OpenGL render suite cannot support concurrent OpenGL renders, but version 2 specified by Natron allows for this.
     **/
    virtual bool supportsConcurrentOpenGLRenders() const { return true; }

    /// the plug-in gave context data (kNatronOfxImageEffectPropOpenGLContextData): it renders on several contexts at once
    virtual void setSupportsConcurrentOpenGLRenders() {}


    /// destroys the render clones; with deferOpenGLDetach, those attached to an OpenGL context are detached later, by
    /// a render thread (GPUContextPool::deferDetach()), else now (before the effect is destroyed)
    void clearRenderInstances(bool deferOpenGLDetach = true);

    /// the main instance of a render clone (createRenderClone()), nullptr for a main instance
    const EffectInstance* getMainInstance() const;

    /// For the tests only (Tests/ProjectLoadManyParams_Test.cpp): the knobs whose parameter interact the changes of
    /// parameters looked at (onKnobValueChanged_public()), in all the effects, since the start of the process
    static unsigned long long paramInteractsChecked();

    /// For the tests only (Tests/RenderTLSLifetime_Test.cpp): hook is called once, on this thread, when the next tile
    /// that this thread renders ends, after its render action, before its render args are cleared (nullptr: none).
    static void setTileEndHookOfThisThreadForTesting( void (*hook)() );

    /// For the tests only (Tests/InputImagesLookup_Test.cpp): the conversion of an input image to the planes and depth
    /// of a render (convertPlanesFormatsIfNeeded()), and the key that it gives the converted image.
    static ImagePtr convertPlanesFormatsIfNeededForTesting(const AppInstancePtr& app,
                                                           const ImagePtr& inputImage,
                                                           const RectI& roi,
                                                           const ImagePlaneDesc& targetComponents,
                                                           ImageBitDepthEnum targetDepth,
                                                           bool useAlpha0ForRGBToRGBAConversion,
                                                           AlphaToColorEnum alphaToColor,
                                                           ImagePremultiplicationEnum outputPremult,
                                                           int channelForAlpha)
    {
        return convertPlanesFormatsIfNeeded(app, inputImage, roi, targetComponents, targetDepth, useAlpha0ForRGBToRGBAConversion,
                                            alphaToColor, outputPremult, channelForAlpha);
    }

protected:


    /**
     * @brief Plug-ins that are flagged eRenderSafetyInstanceSafe or lower can implement this function to make a copy
     * of the effect that will be used to render. The copy should be as fast as possible, meaning any clip or parameter should
     * share pointers (since internally these classes are thread-safe) and ensure that any private data member is copied.
     * The clones are kept for the next renders; if they share state that the subclass owns, its destructor must call
     * clearRenderInstances() first: ~EffectInstance() destroys them too late (#1801).
     **/
    virtual EffectInstancePtr createRenderClone() { return EffectInstancePtr(); }

    /**
     * @brief Called on the main instance before a render clone made by createRenderClone() is used to
     * render, to bring the state that the clone doesn't share with the main instance up to date.
     **/
    virtual void refreshRenderCloneState(const EffectInstancePtr& /*clone*/) {}


    /**
    * @brief Must be implemented to evaluate a value change
    * made to a knob(e.g: force a new render).
    * @param knob[in] The knob whose value changed.
    **/
    virtual void evaluate(bool isSignificant, bool refreshMetadatas) OVERRIDE;

private:

    /// an instance to render with: the main one if it isn't rendering, else a render clone; for an OpenGL render on
    /// glContext, one that isn't attached to another context if there is one
    EffectInstancePtr getOrCreateRenderInstance(const OFX::Host::OpenGL::Context* glContext = nullptr);


    void releaseRenderInstance(const EffectInstancePtr& instance);




public:

    // eStatusFailed (eStatusOutOfMemory if it ran out of memory) if the getClipComponents action of a
    // multi-planar effect failed: the outputs are then left as they were, and nothing is cached. A result
    // that isn't eComponentsNeededStatusOK isn't cached either (#2063). This eStatusOutOfMemory is not the
    // "render again on the CPU" status of render(): a caller must not return it from render().
    StatusEnum getComponentsNeededAndProduced_public(U64 hash,
                                                     double time, ViewIdx view,
                                                     EffectInstance::ComponentsNeededMap* comps,
                                                     std::list<ImagePlaneDesc>* passThroughPlanes,
                                                     bool* processAllRequested,
                                                     double* passThroughTime,
                                                     int* passThroughView,
                                                     std::bitset<4> *processChannels,
                                                     int* passThroughInput) WARN_UNUSED_RETURN;


    void getAvailableLayers(double time, ViewIdx view, int inputNb, std::list<ImagePlaneDesc>* availableLayers) ;

private:
    void computeComponentsNeededUpstreamFirst(double time, ViewIdx view);

public:

    const std::vector<std::string>& getUserPlanes() const;

private:

    void getComponentsNeededDefault(double time, ViewIdx view,
                                    EffectInstance::ComponentsNeededMap* comps,
                                    std::list<ImagePlaneDesc>* passThroughPlanes,
                                    bool* processAllRequested,
                                    double* passThroughTime,
                                    int* passThroughView,
                                    std::bitset<4> *processChannels,
                                    int* passThroughInput);

public:


    /**
     * @brief Check if Transform effects concatenation is possible on the current node and node upstream.
     **/
    void tryConcatenateTransforms(double time,
                                  bool draftRender,
                                  ViewIdx view,
                                  const RenderScale & scale,
                                  InputMatrixMap* inputTransforms);


    // clampRoIToRoDEdges() with the RoD of source (at time, scale, view) and a strip 2 source pixels thick (at the render
    // scale and pixel aspect ratio): the pixels that a render repeating the edges of source reads. A null roi
    // (canonical), or a null or failed RoD, is left alone (#2564).
    static void clampRoIToSourceEdges(const EffectInstancePtr& source,
                                      double time,
                                      const RenderScale & scale,
                                      ViewIdx view,
                                      RectD* roi);

    // The rule of openfx-supportext's ofxsTransformRoIToNearestEdge (openfx-supportext#363), which this clamp replaces
    // on Natron. On each side of each axis of srcRoD (not null), where the near end of roi is before that edge plus the
    // strip (stripX or stripY thick, clipped to srcRoD), roi gets that strip added: its far end reaches at least the end
    // of the strip, and its near end at least the edge (it starts at the edge when it misses srcRoD on that side or only
    // touches it). A larger roi never gives fewer pixels once clipped to srcRoD. Elsewhere roi is unchanged.
    // Keep in step with openfx-supportext's ofxsTransformRoIToNearestEdge, with the documentation of
    // kNatronOfxImageEffectHostPropSupportsTransformEdges in ofxNatron.h, and with the copy of this rule in
    // openfx-supportext's tests (hostClampRoI(), tests/cmake/functional/transform3x3_roi.cpp).
    static void clampRoIToRoDEdges(const RectD& srcRoD,
                                   double stripX,
                                   double stripY,
                                   RectD* roi);

    // The input whose edges this effect's own transform repeats, or -1:
    // - an effect that can transform: the input of its transform action when that action succeeds in a non-draft render
    //   and its edge value isn't Black Outside (kNatronOfxImageEffectPropTransformEdges);
    // - an effect that only applies transforms on some inputs (getInputsHoldingTransform(), a masked Transform3x3): the
    //   input of its transform action, unless that action succeeds with Black Outside; if it fails (a blur, no inverse),
    //   the edge handling isn't known and counts as repeating, on its first input that holds transforms.
    // openfx-supportext's Transform3x3 skips its own edge clamp exactly when Natron clamps
    // (Transform3x3Plugin::hostClampsRoIToEdges(): masked, or the action succeeds in a non-draft render), so these must
    // stay in step; with a Black Outside edge value nothing needs a clamp, unless a folded Extend Edges repeats the
    // edges (InputMatrix::repeatsEdges). Natron tells the two kinds apart by kFnOfxImageEffectCanTransform, SupportExt
    // by its masked variant: an unmasked effect that turns kFnOfxImageEffectCanTransform off at run time (Reformat
    // without Preserve BBox) is one that only applies transforms here. The two still agree while its transform action
    // succeeds, which it does unless a format is empty.
    int getOwnTransformRepeatedEdgesInput(double time,
                                          const RenderScale & scale,
                                          ViewIdx view);

    // Clamps, in inputsRoi, the RoI of the input ownInput (getOwnTransformRepeatedEdgesInput(), -1: none) to that input's
    // edges (clampRoIToSourceEdges()), unless it is folded (in foldedTransforms, which may be null: transformInputRois()
    // clamps it then). The plug-in leaves its RoI where its transform maps it, which may miss the input on an axis
    // (openfx-supportext leaves that clamp to a host that sets kNatronOfxImageEffectHostPropSupportsTransformEdges and
    // can transform the effect). Both the request pass and a render without one (renderInputImagesForRoI()) call it.
    void clampOwnTransformInputRoI(int ownInput,
                                   const InputMatrixMapPtr& foldedTransforms,
                                   double time,
                                   const RenderScale & scale,
                                   ViewIdx view,
                                   RoIMap* inputsRoi);

    // Adds roi to the RoI of effect in rois: the union with the RoI that effect already has (two inputs read it). A
    // null roi is stored if effect has no RoI yet (it needs nothing, where no RoI means its whole region of definition)
    // and adds nothing to one it has.
    static void mergeRoI(RoIMap* rois, const EffectInstancePtr& effect, const RectD& roi);

    // Maps the RoIs of the inputs that hold a folded transform by the inverse of its matrix, onto the source of
    // the fold. When the receiver repeats the source's edges (InputMatrix::repeatsEdges), a mapped RoI that misses
    // the source's RoD (at time, view) on an axis is clamped to the source's edge there instead (#2564). A source
    // that already has a RoI (another input reads it directly) gets the union (mergeRoI()). The folded input keeps its
    // own RoI when another input of self that isn't folded (a mask) reads it directly. Called by the request pass
    // (getInputsRoIsFunctor()) and by a render without one (renderInputImagesForRoI()).
    static void transformInputRois(const EffectInstance* self,
                                   const InputMatrixMapPtr& inputTransforms,
                                   double par,
                                   const RenderScale & scale,
                                   double time,
                                   ViewIdx view,
                                   RoIMap* inputRois,
                                   std::map<int, EffectInstancePtr>* reroutesMap);
    struct RenderArgs
    {
        RectD rod; //!< the effect's RoD in CANONICAL coordinates
        RoIMap regionOfInterestResults; //< the input RoI's in CANONICAL coordinates
        RectI renderWindowPixel; //< the current renderWindow in PIXEL coordinates
        double time; //< the time to render
        ViewIdx view; //< the view to render
        bool validArgs; //< are the args valid ?
        bool isIdentity;
        double identityTime;
        EffectInstancePtr identityInput;
        EffectInstance::InputImagesMap inputImages;
        std::map<ImagePlaneDesc, PlaneToRender> outputPlanes;

        //This is set only when the plug-in has set ePassThroughRenderAllRequestedPlanes
        ImagePlaneDesc outputPlaneBeingRendered;
        ComponentsNeededMapPtr  compsNeeded;
        double firstFrame, lastFrame;
        InputMatrixMapPtr transformRedirections;
        /// rendered with a GPU API, OpenGL or a buffer API (ImagePlanesToRender::useGPU)
        bool isDoingGPURender;
        /// rendered with OpenGL: at the render scale asked, even by a plug-in without render scale support
        bool isDoingOpenGLRender;
        // an input could not be given to the GPU API during its render action: an OpenGL texture (#1945), a buffer
        // API's image (GPURenderSession::failed())
        bool gpuInputFailed;

        RenderArgs();

        RenderArgs(const RenderArgs & o);

        RenderArgs& operator=(const RenderArgs& other); // copy assignment
    };

    //these are per-node thread-local data
    struct EffectTLSData
    {
        //Used to count the begin/endRenderAction recursion
        int beginEndRenderCount;


        ///Used to count the recursion in the function calls
        /* The image effect actions which may trigger a recursive action call on a single instance are...

           kOfxActionBeginInstanceChanged
           kOfxActionInstanceChanged
           kOfxActionEndInstanceChanged
           The interact actions which may trigger a recursive action to be called on the associated plugin instance are...

           kOfxInteractActionGainFocus
           kOfxInteractActionKeyDown
           kOfxInteractActionKeyRepeat
           kOfxInteractActionKeyUp
           kOfxInteractActionLoseFocus
           kOfxInteractActionPenDown
           kOfxInteractActionPenMotion
           kOfxInteractActionPenUp

           The image effect actions which may be called recursively are...

           kOfxActionBeginInstanceChanged
           kOfxActionInstanceChanged
           kOfxActionEndInstanceChanged
           kOfxImageEffectActionGetClipPreferences
           The interact actions which may be called recursively are...

           kOfxInteractActionDraw

         */
        int actionRecursionLevel;
#ifdef DEBUG
        std::list<bool> canSetValue;
#endif

        ///Recursive because it may be set recursively in such situation:
        ///knobChanged : set ParallelRenderArgs TLS for analysis
        ///timelineGoTo calls getRenderviewerArgs on the MT which overrides this TLS
        std::list<ParallelRenderArgsPtr> frameArgs;
        EffectInstance::RenderArgs currentRenderArgs;

        std::vector<std::string> userPlaneStrings;

        EffectTLSData()
            : beginEndRenderCount(0)
            , actionRecursionLevel(0)
#ifdef DEBUG
            , canSetValue()
#endif
            , frameArgs()
            , currentRenderArgs()
            , userPlaneStrings()
        {
        }
    };

    typedef std::shared_ptr<EffectTLSData> EffectTLSDataPtr;

protected:

    /**
     * @brief Equivalent to assert(actionsRecursionLevel == 0).
     * In release mode an exception is thrown instead.
     * This should be called in all actions except in the following recursive actions...
     *
     * kOfxActionBeginInstanceChanged
     * kOfxActionInstanceChanged
     * kOfxActionEndInstanceChanged
     * kOfxImageEffectActionGetClipPreferences
     * kOfxInteractActionDraw
     *
     * We also allow recursion in some other actions such as getRegionOfDefinition or isIdentity
     **/
    virtual void assertActionIsNotRecursive() const OVERRIDE FINAL;

    /**
     * @brief Should be called in the beginning of an action.
     * Right after assertActionIsNotRecursive() for non recursive actions.
     **/
    virtual void incrementRecursionLevel() OVERRIDE FINAL;

    /**
     * @brief Should be called at the end of an action.
     **/
    virtual void decrementRecursionLevel() OVERRIDE FINAL;

public:

    virtual int getRecursionLevel() const OVERRIDE FINAL WARN_UNUSED_RETURN;

protected:

    virtual void refreshExtraStateAfterTimeChanged(bool isPlayback, double time)  OVERRIDE;

    /**
     * @brief Must be implemented to initialize any knob using the
     * KnobFactory.
     **/
    virtual void initializeKnobs() OVERRIDE
    {
    };


    /**
     * @brief Returns a map of the components produced by this effect and the components needed by the inputs of this effect.
     * The output is mapped against -1. For all components not produced and if this effect is passthrough, it should use the
     * passThroughInput to fetch the components needed.
     * Returns eComponentsNeededStatusFailed or eComponentsNeededStatusOutOfMemory if the effect failed to give
     * them, and then leaves the outputs as they were.
     **/
    virtual ComponentsNeededStatusEnum getComponentsNeededAndProduced(double time, ViewIdx view,
                                                                      EffectInstance::ComponentsNeededMap* comps,
                                                                      double* passThroughTime,
                                                                      int* passThroughView,
                                                                      int* passThroughInput) WARN_UNUSED_RETURN;


    virtual void setInteractColourPicker(const OfxRGBAColourD& /*color*/, bool /*setColor*/, bool /*hasColor*/)
    {

    }

    virtual bool shouldPreferPluginOverlayOverHostOverlay() const
    {
        return true;
    }

    virtual bool shouldDrawHostOverlay() const
    {
        return true;
    }

    virtual void drawOverlay(double /*time*/,
                             const RenderScale & /*renderScale*/,
                             ViewIdx /*view*/)
    {
    }

    virtual bool onOverlayPenDown(double /*time*/,
                                  const RenderScale & /*renderScale*/,
                                  ViewIdx /*view*/,
                                  const QPointF & /*viewportPos*/,
                                  const QPointF & /*pos*/,
                                  double /*pressure*/,
                                  double /*timestamp*/,
                                  PenType /*pen*/,
                                  KeyboardModifiers /*modifiers*/) WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual bool onOverlayPenDoubleClicked(double /*time*/,
                                           const RenderScale & /*renderScale*/,
                                           ViewIdx /*view*/,
                                           const QPointF & /*viewportPos*/,
                                           const QPointF & /*pos*/) WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual bool onOverlayPenMotion(double /*time*/,
                                    const RenderScale & /*renderScale*/,
                                    ViewIdx /*view*/,
                                    const QPointF & /*viewportPos*/,
                                    const QPointF & /*pos*/,
                                    double /*pressure*/,
                                    double /*timestamp*/,
                                    KeyboardModifiers /*modifiers*/) WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual bool onOverlayPenUp(double /*time*/,
                                const RenderScale & /*renderScale*/,
                                ViewIdx /*view*/,
                                const QPointF & /*viewportPos*/,
                                const QPointF & /*pos*/,
                                double /*pressure*/,
                                double /*timestamp*/,
                                KeyboardModifiers /*modifiers*/) WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual bool onOverlayKeyDown(double /*time*/,
                                  const RenderScale & /*renderScale*/,
                                  ViewIdx /*view*/,
                                  Key /*key*/,
                                  KeyboardModifiers /*modifiers*/,
                                  const QString& /*keyText*/) WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual bool onOverlayKeyUp(double /*time*/,
                                const RenderScale & /*renderScale*/,
                                ViewIdx /*view*/,
                                Key /*key*/,
                                KeyboardModifiers /*modifiers*/,
                                const QString& /*keyText*/) WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual bool onOverlayKeyRepeat(double /*time*/,
                                    const RenderScale & /*renderScale*/,
                                    ViewIdx /*view*/,
                                    Key /*key*/,
                                    KeyboardModifiers /*modifiers*/,
                                    const QString& /*keyText*/) WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual bool onOverlayFocusGained(double /*time*/,
                                      const RenderScale & /*renderScale*/,
                                      ViewIdx /*view*/) WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual bool onOverlayFocusLost(double /*time*/,
                                    const RenderScale & /*renderScale*/,
                                    ViewIdx /*view*/) WARN_UNUSED_RETURN
    {
        return false;
    }

    NodeWPtr _node; //< the node holding this effect

private:

    class Implementation;
    std::unique_ptr<Implementation> _imp; // PIMPL: hide implementation details

    friend class ReadNode;
    friend class WriteNode;
    friend class ImageBitMapMarker_RAII;

    // abortAnyEvaluation() and abortAnyEvaluationForValueChange(): the latter keeps the renders to disk (keepDiskRenders)
    void abortOutputRenders(bool keepOldestRender, bool keepDiskRenders);

    enum RenderRoIStatusEnum
    {
        eRenderRoIStatusImageAlreadyRendered = 0, // there was nothing left to render
        eRenderRoIStatusImageRendered, // we rendered what was missing
        eRenderRoIStatusRenderFailed, // render failed
        eRenderRoIStatusRenderOutOfGPUMemory, // The render failed because the GPU did not have enough memory
    };


    /**
     * @brief The internal of renderRoI, mainly it calls render and handles the thread safety of the effect.
     * @param time The time at which to render
     * @param scale The scale at which to render
     * @param mipmapLevel Redundant with scale
     * @param view The view on which to render
     * @param renderWindow The rectangle to render of the image, in pixel coordinates
     * @param cachedImgParams The parameters of the image to render as they are in the cache.
     * @param image This is the "full-scale" image, if the effect does support the render scale, then
     * image and downscaledImage are pointing to the SAME image.
     * @param downscaledImage If the effect doesn't support the render scale, then this is a pointer to the
     * downscaled image. If the effect doesn't support render scale then it will render in the "image" parameter
     * and then downscale the results into downscaledImage.
     * @param isSequentialRender True when the render is sequential
     * @param isRenderMadeInResponseToUserInteraction True when the render is made due to user interaction
     * @param byPassCache Cache look-ups have been already handled by renderRoI(...) but we pass it here because
     * we need to call renderRoI() on the input effects with this parameter too.
     * @param nodeHash The hash of the node used to render. This might no longer be equal to the value returned by
     * getHash() because the user might have changed something in the project (parameters...links..)
     * @param channelForAlpha This is passed here so that we can remember it later when converting the mask
     * which channel we wanted for the alpha channel.
     * @param renderFullScaleThenDownscale means that rendering should be done at full resolution and then
     * downscaled, because the plugin does not support render scale.
     * @returns True if the render call succeeded, false otherwise.
     **/
    static RenderRoIStatusEnum renderRoIInternal(EffectInstance* self,
                                                 double time,
                                                 const ParallelRenderArgsPtr & frameArgs,
                                                 RenderSafetyEnum safety,
                                                 unsigned int mipmapLevel,
                                                 ViewIdx view,
                                                 const RectD & rod, //!< rod in canonical coordinates
                                                 const double par,
                                                 const ImagePlanesToRenderPtr & planes,
                                                 bool isSequentialRender,
                                                 bool isRenderMadeInResponseToUserInteraction,
                                                 U64 nodeHash,
                                                 bool renderFullScaleThenDownscale,
                                                 bool byPassCache,
                                                 ImageBitDepthEnum outputClipPrefDepth,
                                                 const ImagePlaneDesc& outputClipPrefsComps,
                                                 const ComponentsNeededMapPtr & compsNeeded,
                                                 std::bitset<4> processChannels);


    /// \returns false if rendering was aborted
    RenderRoIRetCode renderInputImagesForRoI(const FrameViewRequest* request,
                                             bool useTransforms,
                                             const std::optional<GPUTarget>& gpuTarget,
                                             double time,
                                             ViewIdx view,
                                             const RectD & rod,
                                             const RectD & canonicalRenderWindow,
                                             const InputMatrixMapPtr & transformMatrix,
                                             unsigned int mipmapLevel,
                                             const RenderScale & renderMappedScale,
                                             bool useScaleOneInputImages,
                                             bool byPassCache,
                                             const FramesNeededMap & framesNeeded,
                                             const EffectInstance::ComponentsNeededMap & compsNeeded,
                                             EffectInstance::InputImagesMap *inputImages,
                                             RoIMap* inputsRoI);

    /**
     * @brief The first step that Natron does in RAM after the render of this effect for its output of nComps components,
     * if any: its host mask (HostMask), its host mix (HostMix), or the channels that it doesn't process (HostChannels).
     * It reads the output, the preferred input, and the host's mask input.
     **/
    std::optional<GPUChainBreak> stepInRAMAfterRender(double time, ViewIdx view, const std::bitset<4>& processChannels, int nComps) const;

public:

    /// Converts the NaNs of roi in image, an output of this effect, to 1, with a warning on the node if there are any
    void convertNaNs(const ImagePtr& image, const RectI& roi);

private:

    static ImagePtr convertPlanesFormatsIfNeeded(const AppInstancePtr& app,
                                                                 const ImagePtr& inputImage,
                                                                 const RectI& roi,
                                                                 const ImagePlaneDesc& targetComponents,
                                                                 ImageBitDepthEnum targetDepth,
                                                                 bool useAlpha0ForRGBToRGBAConversion,
                                                                 AlphaToColorEnum alphaToColor,
                                                                 ImagePremultiplicationEnum outputPremult,
                                                                 int channelForAlpha);


    /**
     * @brief Called by getImage when the thread-storage was not set by the caller thread (mostly because this is a thread that is not
     * a thread controlled by Natron).
     **/
    // TODO: shouldn't this be documented a bit more? (parameters?)
    bool retrieveGetImageDataUponFailure(const double time,
                                         const ViewIdx view,
                                         const RenderScale & scale,
                                         const RectD* optionalBoundsParam,
                                         U64* nodeHash_p,
                                         bool* isIdentity_p,
                                         EffectInstancePtr* identityInput_p,
                                         bool* duringPaintStroke_p,
                                         RectD* rod_p,
                                         RoIMap* inputRois_p, //!< output, only set if optionalBoundsParam != NULL
                                         RectD* optionalBounds_p); //!< output, only set if optionalBoundsParam != NULL


    bool allocateImagePlane(const ImageKey & key,
                            const RectD & rod,
                            const RectI & downscaleImageBounds,
                            const RectI & fullScaleImageBounds,
                            bool isProjectFormat,
                            const ImagePlaneDesc & components,
                            ImageBitDepthEnum depth,
                            ImagePremultiplicationEnum premult,
                            ImageFieldingOrderEnum fielding,
                            double par,
                            unsigned int mipmapLevel,
                            bool renderFullScaleThenDownscale,
                            StorageModeEnum storage,
                            bool createInCache,
                            ImagePtr* fullScaleImage,
                            ImagePtr* downscaleImage);


    virtual void onSignificantEvaluateAboutToBeCalled(KnobI* knob, bool marksProjectModified, bool hasNewValues) OVERRIDE FINAL;
    virtual void onAllKnobsSlaved(bool isSlave, KnobHolder* master) OVERRIDE FINAL;
    enum RenderingFunctorRetEnum
    {
        eRenderingFunctorRetFailed, //< must stop rendering
        eRenderingFunctorRetOK, //< ok, move on
        eRenderingFunctorRetAborted, // we were aborted
        eRenderingFunctorRetOutOfGPUMemory
    };


    /**
     * @brief Returns the index of the input if inputEffect is a valid input connected to this effect, otherwise returns -1.
     **/
    int getInputNumber(const EffectInstance* inputEffect) const;
};

class ClipPreferencesRunning_RAII
{
    EffectInstance* _effect;

public:

    ClipPreferencesRunning_RAII(EffectInstance* effect)
        : _effect(effect)
    {
        _effect->setClipPreferencesRunning(true);
    }

    ~ClipPreferencesRunning_RAII()
    {
        _effect->setClipPreferencesRunning(false);
    }
};


/**
 * @brief While an object of this class lives, EffectInstance::getRegionOfDefinition_public() remembers the RoD failures
 * found on this thread, so that an effect whose RoD fails (a Read without its file) is asked once per hash, time, view
 * and scale, not once per node downstream that asks for it. A failure is not kept in the actions cache (#1602, #1649):
 * the failures are forgotten when the outermost scope of the thread ends, so that the next request asks again (the
 * file may be there now). getRegionOfDefinition_public() opens one per request (#1834), the project loader one around
 * each of the refresh of the trees and the "inputs restored" actions after a load, which ask again for each node
 * (#1850). A nested scope uses the
 * failures of the outermost one. A local variable only: the scopes of a thread must end in the reverse order.
 **/
class RoDFailureScope
{
public:
    struct Key;

    RoDFailureScope();
    ~RoDFailureScope();

    RoDFailureScope(const RoDFailureScope&) = delete;
    RoDFailureScope& operator=(const RoDFailureScope&) = delete;

    // whether the RoD for key failed since the outermost scope of this thread began (false outside any scope)
    static bool hasFailed(const Key& key);

    // inside a scope only
    static void setFailed(const Key& key);

private:
    struct Failures;

    // the failures, in the outermost scope only, made at the first one (most requests find none)
    std::unique_ptr<Failures> _failures;
};

/**
 * @typedef Any plug-in should have a static function called BuildEffect with the following signature.
 * It is used to build a new instance of an effect. Basically it should just call the constructor.
 **/
typedef EffectInstance* (*EffectBuilder)(NodePtr);

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_EFFECTINSTANCE_H
