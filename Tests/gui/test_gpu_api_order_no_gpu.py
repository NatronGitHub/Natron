# test_gpu_api_order.py on a computer that can render with no GPU API: the lists have the same entries as with a GPU, and the
# APIs are grey. Software OpenGL renderers don't count, and the variables below hide the NVIDIA devices, the OpenCL ones,
# and, on Linux, the OpenGL renderers of the renders (not those of the viewer, which doesn't use EGL).
# NatronGuiTest: env NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=0
# NatronGuiTest: env NATRON_OPENCL_ALLOW_CPU_DEVICE=0
# NatronGuiTest: env CUDA_VISIBLE_DEVICES=-1
# NatronGuiTest: env OCL_ICD_VENDORS=/nonexistent
# NatronGuiTest: env __EGL_VENDOR_LIBRARY_FILENAMES=/nonexistent
import os
import runpy
import sys

import natrontest
from natrontest import *

if sys.platform.startswith("linux"):
    # hidden in the Preferences when no GPU API can render (elsewhere, nothing hides the GPU)
    check(not natron.getSettings().getParam("enableGPURendering").getIsVisible(), "the variables of this test don't hide the GPU")
runpy.run_path(os.path.join(os.path.dirname(os.path.abspath(natrontest.__file__)), "test_gpu_api_order.py"))
