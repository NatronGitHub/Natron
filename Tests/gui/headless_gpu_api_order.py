"""The GPU API order in scripts: the parameter gpuAPIOrder of the preferences and of a node, pluginGPUAPIOrder.

A list with an entry that isn't a GPU API or CPU, a repeated one, or no CPU raises ValueError, and the value stays. An
empty list is the default order (preferences), or that of the level above (node). Needs the test
plug-ins (net.natron.test.GPUApis).
"""

import natronheadless
from natronheadless import check, check_raises

GPU = "net.natron.test.GPUApis"
DEFAULT = "Metal,CUDA,OpenCL,OpenGL,CPU"


def main(app):
    natronheadless.require_plugins(GPU)
    settings = natronheadless.natron.getSettings()
    order = settings.getParam("gpuAPIOrder")
    plugins = settings.getParam("pluginGPUAPIOrder")
    node = app.createNode(GPU)
    own = node.getParam("gpuAPIOrder")
    check(order.getValue() == DEFAULT, order.getValue())
    check(own.getValue() == "", own.getValue())
    for param in (order, own):
        for value, message in (("Vulkan,CPU", "not a GPU API"), ("OpenCL,OpenCL,CPU", "repeated"), ("OpenCL", "CPU is missing")):
            before = param.getValue()
            check_raises(ValueError, lambda: param.setValue(value), "%r" % value, message)
            check_raises(ValueError, lambda: param.set(value), "%r" % value, message)
            check(param.getValue() == before, param.getValue())
        param.setValue("OpenCL,CPU,CUDA,Metal,OpenGL")
        check(param.getValue() == "OpenCL,CPU,CUDA,Metal,OpenGL", param.getValue())
    check_raises(ValueError, lambda: plugins.setValue(GPU + "=Vulkan,CPU"), "a plug-in", "not a GPU API")
    check_raises(ValueError, lambda: plugins.setValue(GPU), "a line without a list", "expected lines")
    plugins.setValue(GPU + "=OpenGL,CPU")
    own.setValue("")


natronheadless.run(main)
