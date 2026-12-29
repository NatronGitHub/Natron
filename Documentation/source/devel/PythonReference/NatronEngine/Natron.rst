.. currentmodule:: NatronEngine
.. _Natron:

Natron
******


Detailed Description
--------------------

This class contains enumerations that are used by some functions of the API to return status
that are more complicated than a simple boolean value.


.. attribute:: Natron.StandardButtonEnum

   Can have the following values:

   - eStandardButtonNoButton           = 0x00000000,
   - eStandardButtonEscape             = 0x00000200,            // obsolete
   - eStandardButtonOk                 = 0x00000400,
   - eStandardButtonSave               = 0x00000800,
   - eStandardButtonSaveAll            = 0x00001000,
   - eStandardButtonOpen               = 0x00002000,
   - eStandardButtonYes                = 0x00004000,
   - eStandardButtonYesToAll           = 0x00008000,
   - eStandardButtonNo                 = 0x00010000,
   - eStandardButtonNoToAll            = 0x00020000,
   - eStandardButtonAbort              = 0x00040000,
   - eStandardButtonRetry              = 0x00080000,
   - eStandardButtonIgnore             = 0x00100000,
   - eStandardButtonClose              = 0x00200000,
   - eStandardButtonCancel             = 0x00400000,
   - eStandardButtonDiscard            = 0x00800000,
   - eStandardButtonHelp               = 0x01000000,
   - eStandardButtonApply              = 0x02000000,
   - eStandardButtonReset              = 0x04000000,
   - eStandardButtonRestoreDefaults    = 0x08000000

.. attribute:: Natron.ImageBitDepthEnum

   Can have the following values:

   - eImageBitDepthNone = 0,
   - eImageBitDepthByte,
   - eImageBitDepthShort,
   - eImageBitDepthFloat

.. attribute:: Natron.KeyframeTypeEnum

   Can have the following values:

   - eKeyframeTypeConstant = 0,
   - eKeyframeTypeLinear = 1,
   - eKeyframeTypeSmooth = 2,
   - eKeyframeTypeCatmullRom = 3,
   - eKeyframeTypeCubic = 4,
   - eKeyframeTypeHorizontal = 5,
   - eKeyframeTypeFree = 6,
   - eKeyframeTypeBroken = 7,
   - eKeyframeTypeNone = 8

.. attribute:: Natron.ValueChangedReasonEnum

   Can have the following values:

   - eValueChangedReasonUserEdited = 0,
     A user change to the param triggered the call, gui will not be refreshed but onParamChanged will be called
   - eValueChangedReasonPluginEdited ,
     A plugin change triggered the call, gui will be refreshed but onParamChanged not called
   - eValueChangedReasonNatronGuiEdited,
     Natron gui called setValue itself, onParamChanged will be called (with a reason of User edited) AND param gui refreshed
   - eValueChangedReasonNatronInternalEdited,
     Natron engine called setValue itself, onParamChanged will be called (with a reason of plugin edited) AND param gui refreshed
   - eValueChangedReasonTimeChanged ,
     A time-line seek changed the call, called when timeline time changes
   - eValueChangedReasonSlaveRefresh ,
     A master parameter ordered the slave to refresh its value
   - eValueChangedReasonRestoreDefault ,
     The param value has been restored to its defaults

.. attribute:: Natron.AnimationLevelEnum

   Can have the following values:

   - eAnimationLevelNone = 0,
   - eAnimationLevelInterpolatedValue = 1,
   - eAnimationLevelOnKeyframe = 2

.. attribute:: Natron.OrientationEnum

   Can have the following values:

   - eOrientationHorizontal = 0x1,
   - eOrientationVertical = 0x2

.. attribute:: Natron.ImagePremultiplicationEnum

   Can have the following values:

   - eImagePremultiplicationOpaque = 0,
   - eImagePremultiplicationPremultiplied,
   - eImagePremultiplicationUnPremultiplied,

.. attribute:: Natron.StatusEnum

   Can have the following values:

   - eStatusOK = 0,
   - eStatusFailed = 1,
   - eStatusReplyDefault = 14

.. attribute:: Natron.ViewerCompositingOperatorEnum

   How the viewer shows its inputs A and B together: the entries of the viewer's menu, given in
   brackets (W- with the wipe, S- stacked), whose tooltips describe them.

   - eViewerCompositingOperatorNone (-): A only,
   - eViewerCompositingOperatorWipeUnder (W-Under),
   - eViewerCompositingOperatorWipeOver (W-Over),
   - eViewerCompositingOperatorWipeMinus (W-Minus),
   - eViewerCompositingOperatorWipeOnionSkin (W-OnionSkin),
   - eViewerCompositingOperatorStackUnder (S-Under),
   - eViewerCompositingOperatorStackOver (S-Over),
   - eViewerCompositingOperatorStackMinus (S-Minus),
   - eViewerCompositingOperatorStackOnionSkin (S-OnionSkin)

.. attribute:: Natron.PlaybackModeEnum

   Can have the following values:

   - ePlaybackModeLoop = 0,
   - ePlaybackModeBounce,
   - ePlaybackModeOnce

.. attribute:: Natron.ProjectFileFormatEnum

   The format of a project file (see :meth:`App.getProjectFormat<NatronEngine.App.getProjectFormat>`).
   Can have the following values:

   - eProjectFileFormatNone = -1, (a project that was never saved; when saving: the format of the project)
   - eProjectFileFormatText = 0, (XML text, human-readable)
   - eProjectFileFormatBinary = 1, (portable binary, Natron 2.6 and later)
   - eProjectFileFormatPython = 2 (a Python script, Natron 2.6 and later, see :meth:`App.saveProjectAsPython<NatronEngine.App.saveProjectAsPython>`)

   .. versionadded:: 2.6

.. attribute:: Natron.MissingPluginsActionEnum

   What :meth:`App.loadProject<NatronEngine.App.loadProject>` does with the nodes of a project
   whose plug-in is missing or unsupported on this machine (not installed, or it needs OpenGL
   rendering, which is not available).
   Can have the following values:

   - eMissingPluginsActionFail = 0, (the project does not load, and the error lists these nodes)
   - eMissingPluginsActionDelete = 1, (these nodes are deleted, and the rest of the project is loaded)
   - eMissingPluginsActionPlaceholder = 2 (each one is a placeholder node, which keeps the
     parameters and the connections of the node, so that saving the project keeps them, and is
     disabled: it passes its input through, and its error message names the plug-in; opened where
     the plug-in is installed, the project has the node again)

   In Python, a placeholder's :meth:`getPluginID()<NatronEngine.Effect.getPluginID>` is
   ``fr.inria.built-in.Placeholder`` (its ``missingPlugin`` parameter names the missing plug-in).
   Its parameters have the saved values, and other nodes' links and expressions read them, but a
   value set on them is not saved: the project saves the node as it was loaded, with the links
   and expressions its parameters have.

   .. versionadded:: 2.6

.. attribute:: Natron.RotoStrokeType

   The brush of a paint stroke (see :meth:`Roto.createStroke<NatronEngine.Roto.createStroke>`).
   Can have the following values:

   - eRotoStrokeTypeSolid = 0,
   - eRotoStrokeTypeEraser,
   - eRotoStrokeTypeClone,
   - eRotoStrokeTypeReveal,
   - eRotoStrokeTypeBlur,
   - eRotoStrokeTypeSharpen,
   - eRotoStrokeTypeSmear,
   - eRotoStrokeTypeDodge,
   - eRotoStrokeTypeBurn

   .. versionadded:: 2.6

.. attribute:: Natron.PixmapEnum

    See `here <https://github.com/NatronGitHub/Natron/blob/master/Global/Enums.h>`_ for
    potential values of this enumeration.

.. attribute:: Natron.ViewerColorSpaceEnum

   Can have the following values:

   - eViewerColorSpaceSRGB = 0,
   - eViewerColorSpaceLinear,
   - eViewerColorSpaceRec709,
   - eViewerColorSpaceBT1886

   .. versionchanged:: 2.6
      The value eViewerColorSpaceBT1886.


.. attribute:: Natron.MergingFunctionEnum

   The compositing operators of :func:`BezierCurve.setCompositingOperator()<NatronEngine.BezierCurve.setCompositingOperator>`.
   Can have the following values:

   - eMergeATop = 0,
   - eMergeAverage,
   - eMergeColor,
   - eMergeColorBurn,
   - eMergeColorDodge,
   - eMergeConjointOver,
   - eMergeCopy,
   - eMergeDifference,
   - eMergeDisjointOver,
   - eMergeDivide,
   - eMergeExclusion,
   - eMergeFreeze,
   - eMergeFrom,
   - eMergeGeometric,
   - eMergeGrainExtract,
   - eMergeGrainMerge,
   - eMergeHardLight,
   - eMergeHue,
   - eMergeHypot,
   - eMergeIn,
   - eMergeLuminosity,
   - eMergeMask,
   - eMergeMatte,
   - eMergeMax,
   - eMergeMin,
   - eMergeMinus,
   - eMergeMultiply,
   - eMergeOut,
   - eMergeOver,
   - eMergeOverlay,
   - eMergePinLight,
   - eMergePlus,
   - eMergeReflect,
   - eMergeSaturation,
   - eMergeScreen,
   - eMergeSoftLight,
   - eMergeStencil,
   - eMergeUnder,
   - eMergeXOR

.. attribute:: Natron.DisplayChannelsEnum

   The channels displayed by a Viewer (:func:`PyViewer.setChannels()<NatronGui.PyViewer.setChannels>`).
   Can have the following values:

   - eDisplayChannelsRGB = 0,
   - eDisplayChannelsR,
   - eDisplayChannelsG,
   - eDisplayChannelsB,
   - eDisplayChannelsA,
   - eDisplayChannelsY,
   - eDisplayChannelsMatte

.. attribute:: Natron.ValueIsNormalizedEnum

   The axis that the values of a dimension of a
   :class:`DoubleParam<NatronEngine.DoubleParam>` are normalised against
   (:func:`DoubleParam.setValueIsNormalized()<NatronEngine.DoubleParam.setValueIsNormalized>`):
   the width or the height of the image at the node's input, or of the project format if the
   node has no input. Can have the following values:

   - eValueIsNormalizedNone = 0, (the values are not normalised)
   - eValueIsNormalizedX = 1, (normalised against the width)
   - eValueIsNormalizedY = 2 (normalised against the height)

   .. versionadded:: 2.6
