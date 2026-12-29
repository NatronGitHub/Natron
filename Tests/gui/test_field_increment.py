# The step of the numeric fields of the parameters when "Value increments based on cursor position" is off in the
# preferences: "the value fields are incremented given what the plug-in decided it should be. You can alter this
# increment by holding Shift (x10) or Control (/10) while incrementing" (its tooltip). The parameters of
# net.natron.test.GuiConformance (Tests/OfxTestPlugin/NatronTestPluginGuiConformance.cpp):
# - "step" (double) has the increment 0.5 (kOfxParamPropIncrement, "The granularity of a slider used to represent a
#   numeric parameter", ofxParam.h). The fields ignored it, and always stepped by 1.
# - "normX" (double, kOfxParamDoubleTypeNormalisedX, deprecated since OFX 1.2) has the increment 2 and the default 0.25
#   (a quarter of the project width). Its field shows its value in pixels, and its increment is in pixels too:
#   "Normalised parameters specify their increments in canonical coordinates, rather than in normalised coordinates.
#   So an increment of '1' means 1 pixel, not '1 project width', otherwise sliders would be a bit wild"
#   (ofxParameter.rst). The field steps by 2 pixels, not by 2 project widths.
# - "count" (integer) has the increment 1: Control+Up steps by a tenth of it, so that ten of them step by 1. The field
#   kept the steps it had not applied yet in wheel units without the Control factor, which hit an assertion at the
#   first Control+Up (Debug builds), and stepped by 1 at every Control+Up after the tenth one. The tenths not applied
#   yet are dropped when the direction changes (three Control+Up, then Down steps by -1, not 0) and when the value
#   changes from elsewhere (a typed value).
from natrontest import *

PLUGIN = "net.natron.test.GuiConformance"
require_plugin(PLUGIN)


def steps(name, keys):
    """The values that the field of the parameter name shows before and after each key of keys."""
    field = click_param_field(name, count=1)
    values = [float(field.text())]
    for key in keys:
        field_keys(field, key)
        values.append(float(field.text()))
    print("%s: %r after %r" % (name, values, keys))
    return values


def check_steps(name, keys, expected_steps):
    values = steps(name, keys)
    for i, (key, expected) in enumerate(zip(keys, expected_steps)):
        check_close(values[i + 1] - values[i], expected, 1e-6, "%s: the step of the %s key" % (name, key))


# the plug-in's increment, not the digit at the cursor
cursor_increments = natron.getSettings().getParam("cursorPositionAwareFields")
saved_cursor_increments = cursor_increments.getValue()
try:
    cursor_increments.setValue(False)
    node = app.createNode(PLUGIN)
    check(node is not None, "createNode(%s) failed" % PLUGIN)
    open_settings_panel(node)
    check_steps("step", ("Up", "Shift+Up", "Down", "Shift+Down"), (0.5, 5.0, -0.5, -5.0))
    check_steps("count", ("Up", "Shift+Up") + ("Ctrl+Up",) * 20 + ("Ctrl+Down",) * 5 + ("Down",),
                (1, 10) + (0,) * 9 + (1,) + (0,) * 9 + (1,) + (0,) * 5 + (-1,))
    check_steps("count", ("Ctrl+Up",) * 3 + ("Down", "Up"), (0, 0, 0, -1, 1))
    check_steps("count", ("Ctrl+Up",) * 9, (0,) * 9)
    set_field(param_field("count"), "50")
    check_steps("count", ("Ctrl+Up",) * 9 + ("Ctrl+Up",), (0,) * 9 + (1,))
    check_steps("normX", ("Up", "Down"), (2.0, -2.0))
finally:
    cursor_increments.setValue(saved_cursor_increments)
