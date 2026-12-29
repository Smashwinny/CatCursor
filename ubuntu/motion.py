"""Run upstream motion unchanged and decode its two vector layers."""
import ctypes
import json
import math
from pathlib import Path

import cairo
import gi

gi.require_version("JavaScriptCore", "4.0")
from gi.repository import JavaScriptCore

ROOT = Path(__file__).resolve().parents[1]


# Introspection only exposes the out-length of jsc_value_typed_array_get_data.
# Borrow the GObject while its Python wrapper lives and copy before the next VM call.
_pointer = ctypes.pythonapi.PyCapsule_GetPointer
_pointer.argtypes = [ctypes.py_object, ctypes.c_char_p]
_pointer.restype = ctypes.c_void_p
_data = ctypes.CDLL("libjavascriptcoregtk-4.0.so.18").jsc_value_typed_array_get_data
_data.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_size_t)]
_data.restype = ctypes.POINTER(ctypes.c_double)


def copy_layer(value):
    if value.typed_array_get_type() != JavaScriptCore.TypedArrayType.FLOAT64:
        raise ValueError("Expected Float64Array")
    length = ctypes.c_size_t()
    data = _data(_pointer(value.__gpointer__, None), ctypes.byref(length))
    if not data or length.value < 5 or not 5 <= data[0] <= length.value:
        raise ValueError("Invalid layer length")
    return data[:int(data[0])]


class Motion:
    def __init__(self):
        self.vm = JavaScriptCore.Context.new()
        for name in ("macOS/animals.js", "Resources/yarn.js", "macOS/Geometry.js"):
            self.evaluate((ROOT / name).read_text())

    def evaluate(self, source):
        result = self.vm.evaluate(source, -1)
        error = self.vm.get_exception()
        if error:
            raise RuntimeError(error.to_string())
        return result

    def frame(self, *args):
        pet = copy_layer(self.evaluate("updatePet(..." + json.dumps(args) + ")"))
        ball = copy_layer(self.evaluate("ballFrame()"))
        return self.evaluate("cat.state").to_string(), pet, ball


def paint(ctx, data):
    ctx.save()
    ctx.set_line_cap(cairo.LINE_CAP_ROUND)
    ctx.set_line_join(cairo.LINE_JOIN_ROUND)
    values = iter(data[5:])
    read = values.__next__

    def pair():
        return read(), read()

    def color():
        rgb, alpha = pair()
        rgb = int(rgb)
        ctx.set_source_rgba((rgb >> 16) / 255, ((rgb >> 8) & 255) / 255,
                            (rgb & 255) / 255, alpha)

    for op in values:
        if op == 1:
            ctx.save()
        elif op == 2:
            ctx.restore()
        elif op == 3:
            ctx.translate(*pair())
        elif op == 4:
            ctx.scale(*pair())
        elif op == 5:
            ctx.rotate(read())
        elif op == 6:
            ctx.transform(cairo.Matrix(*pair(), *pair(), *pair()))
        elif op == 7:
            ctx.new_path()
        elif op == 8:
            ctx.move_to(*pair())
        elif op == 9:
            ctx.line_to(*pair())
        elif op == 10:
            ctx.close_path()
        elif op == 11:
            x, y = ctx.get_current_point()
            a, b = pair()
            u, v = pair()
            ctx.curve_to((x+2*a)/3, (y+2*b)/3, (u+2*a)/3, (v+2*b)/3, u, v)
        elif op == 12:
            ctx.curve_to(*pair(), *pair(), *pair())
        elif op == 13:
            center = pair()
            radius = read()
            angles = pair()
            arc = ctx.arc_negative if read() else ctx.arc
            arc(*center, radius, *angles)
        elif op == 14:
            ctx.save()
            ctx.translate(*pair())
            axes = pair()
            ctx.rotate(read())
            if min(axes) > 0:
                ctx.scale(*axes)
                ctx.new_sub_path()
                ctx.arc(0, 0, 1, 0, math.tau)
                ctx.close_path()
            ctx.restore()
        elif op in (15, 16):
            ctx.set_fill_rule(cairo.FILL_RULE_EVEN_ODD if read() else cairo.FILL_RULE_WINDING)
            if op == 15:
                ctx.clip_preserve()
            else:
                color()
                ctx.fill_preserve()
        elif op == 17:
            ctx.set_line_width(read())
            color()
            ctx.stroke_preserve()
        elif op == 18:
            ctx.rectangle(*pair(), *pair())
        else:
            raise ValueError(f"Unknown drawing command {op}")
    ctx.new_path()
    ctx.restore()
