# The contrast of what the GUI shows, measured on the rendered pixels (WCAG 2.x contrast ratio), for the GUI tests of
# the themes (test_theme_contrast.py); see Documentation/source/devel/guitesting.rst.
#
# A sample is a piece of text (or a control) in a widget: its background is the most common colour of its rectangle,
# its foreground the colour of that rectangle with the highest contrast with the background (the core of the
# glyphs: anti-aliasing only blends them with the background), or the text colour of its palette when that foreground
# is that colour blended with the background (thin glyphs may not reach it in any pixel). WCAG 2.x asks 4.5:1 for
# text, 3:1 for large text (18 pt, or 14 pt bold) and for graphics; it exempts disabled controls (an inactive part of
# the interface), which judged() leaves out (see is_disabled()), not read-only content such as the values of linked
# parameters.
import collections

from natrontest import qt_modules

QtCore, QtGui, QtWidgets = qt_modules()

TEXT = 4.5
LARGE_TEXT = 3.0
GRAPHICS = 3.0

Sample = collections.namedtuple("Sample", "where kind text fg bg ratio required enabled")


def is_disabled(w):
    """Whether w is a disabled control: disabled for Qt, or a disabled parameter, which Natron draws as a read-only
    widget in the disabled text colour (a read-only widget whose "linked" property is set shows the value of a linked
    parameter, readable content that is judged). A Natron choice draws itself: "enabledNatron" false, which a choice
    with an expression ("animation" 3) also has, as read-only content that is judged."""
    if w.property("linked") is True:
        return False
    if w.property("enabledNatron") is False:
        return w.property("animation") != 3
    for prop in ("readOnly", "readOnlyNatron"):
        if w.property(prop) is True:
            return True
    read_only = getattr(w, "isReadOnly", None)
    if read_only is not None:
        try:
            return bool(read_only())
        except TypeError:
            return False
    return False


def _linear(c):
    c = c / 255.0
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def luminance(rgb):
    """The relative luminance of an (r, g, b) colour of 8-bit sRGB components (WCAG 2)."""
    r, g, b = rgb
    return 0.2126 * _linear(r) + 0.7152 * _linear(g) + 0.0722 * _linear(b)


def contrast(a, b):
    """The contrast ratio of two (r, g, b) colours, from 1 to 21 (WCAG 2)."""
    la, lb = luminance(a), luminance(b)
    return (max(la, lb) + 0.05) / (min(la, lb) + 0.05)


def hex_color(rgb):
    return "#%02x%02x%02x" % tuple(rgb)


class Pixels(object):
    """The RGB pixels of a QImage, read at once (QImage.pixel() for each pixel is slow in Python)."""

    def __init__(self, image):
        if isinstance(image, QtGui.QPixmap):
            image = image.toImage()
        # a grab is in device pixels (twice the widget's size on a Retina display): the rectangles are scaled
        self.ratio = image.devicePixelRatio() or 1.
        image = image.convertToFormat(QtGui.QImage.Format_RGB888)
        self.width, self.height = image.width(), image.height()
        if image.isNull() or self.width == 0 or self.height == 0:
            self.width = self.height = 0
            self.data = b""
            return
        data = QtCore.QByteArray()
        buf = QtCore.QBuffer(data)
        buf.open(QtCore.QIODevice.WriteOnly)
        image.save(buf, "PPM")
        buf.close()
        raw = bytes(data.data())
        # P6 header: "P6\n<width> <height>\n255\n"
        fields, pos = [], 0
        while len(fields) < 4:
            while raw[pos:pos + 1].isspace():
                pos += 1
            end = pos
            while not raw[end:end + 1].isspace():
                end += 1
            fields.append(raw[pos:end])
            pos = end
        self.data = raw[pos + 1:]

    def colors(self, rect):
        """The colours of the pixels of rect (a QRect in the widget's coordinates, clipped to the image), with their
        counts."""
        k = self.ratio
        x0, y0 = max(int(rect.left() * k), 0), max(int(rect.top() * k), 0)
        x1 = min(int((rect.right() + 1) * k) - 1, self.width - 1)
        y1 = min(int((rect.bottom() + 1) * k) - 1, self.height - 1)
        counts = collections.Counter()
        if x1 < x0 or y1 < y0:
            return counts
        for y in range(y0, y1 + 1):
            row = self.data[(y * self.width + x0) * 3:(y * self.width + x1 + 1) * 3]
            counts.update(zip(row[0::3], row[1::3], row[2::3]))
        return counts


def measure(pixels, rect, background=None):
    """(foreground, background, ratio) of rect: the background is the most common colour (or the one given), the
    foreground the colour of at least two pixels with the highest contrast with it. None if rect has one colour."""
    counts = pixels.colors(rect)
    if not counts:
        return None
    bg = background if background is not None else counts.most_common(1)[0][0]
    candidates = [c for c, n in counts.items() if n >= 2 and c != bg] or [c for c in counts if c != bg]
    if not candidates:
        return None
    fg = max(candidates, key=lambda c: contrast(c, bg))
    return fg, bg, contrast(fg, bg)


def required_for(font):
    """The minimum contrast of text in font: 3 for large text (18 pt, or 14 pt bold), else 4.5."""
    size = font.pointSizeF()
    if size <= 0:
        size = font.pixelSize() * 0.75
    return LARGE_TEXT if size >= 18 or (size >= 14 and font.bold()) else TEXT


def class_name(w):
    return w.metaObject().className()


def where(w):
    """A short path that says where a widget is: its window, its pane or panel, its class and object name."""
    parts = []
    a = w.parentWidget()
    while a is not None:
        cls = class_name(a)
        if cls in ("Natron::NodeSettingsPanel", "Natron::TabWidget", "Natron::PreferencesPanel") or a.isWindow():
            title = a.windowTitle() or a.objectName() or cls
            parts.append("%s(%s)" % (cls.split("::")[-1], title))
            if a.isWindow():
                break
        a = a.parentWidget()
    parts.reverse()
    parts.append(class_name(w).split("::")[-1] + ("#" + w.objectName() if w.objectName() else ""))
    return "/".join(parts)


# GL views draw their own content: their grab() is not what is shown; they are measured by the tests themselves
GL_CLASSES = ("Natron::ViewerGL", "Natron::CurveWidget", "Natron::DopeSheetView", "Natron::TimeLineGui",
              "Natron::Histogram", "Natron::CustomParamInteract")


def _text_rect(w):
    """The part of a text widget where its text is, in its own coordinates, without its frame and indicators."""
    r = w.rect()
    if isinstance(w, QtWidgets.QCheckBox) or isinstance(w, QtWidgets.QRadioButton):
        opt = QtWidgets.QStyleOptionButton()
        w.initStyleOption(opt)
        return w.style().subElementRect(QtWidgets.QStyle.SE_CheckBoxContents, opt, w) & r
    if isinstance(w, QtWidgets.QComboBox):
        opt = QtWidgets.QStyleOptionComboBox()
        w.initStyleOption(opt)
        return w.style().subControlRect(QtWidgets.QStyle.CC_ComboBox, opt, QtWidgets.QStyle.SC_ComboBoxEditField, w) & r
    if isinstance(w, QtWidgets.QLabel):
        return w.contentsRect()
    return r.adjusted(3, 3, -3, -3)


def _text_of(w):
    if class_name(w) == "Natron::ComboBox":  # Natron's combo box (a QFrame): its text is not in the bindings
        return "(choice)"
    for getter in ("text", "currentText", "getCurrentIndexText", "title", "toPlainText"):
        f = getattr(w, getter, None)
        if f is not None:
            try:
                t = f()
            except TypeError:
                continue
            if isinstance(t, str):
                return t
    return ""


class Shot(object):
    """The pixels of a window (root.grab()), in which its widgets are measured where they are shown."""

    def __init__(self, root):
        self.root = root
        self.pixels = Pixels(root.grab().toImage())

    def rect(self, w, rect):
        """rect, in the coordinates of w, in those of the shot, clipped to what is shown of w (None if nothing)."""
        shown = w.visibleRegion().boundingRect() & rect
        if shown.isEmpty():
            return None
        return shown.translated(w.mapTo(self.root, QtCore.QPoint(0, 0)))


def widget_samples(w, shot=None):
    """The samples of one widget, measured in shot (a Shot of its window; one is made if None): its text, the items
    of a view, the tabs of a tab bar, the sections of a header, the actions of a menu. Widgets without text, hidden,
    or drawn with OpenGL give none."""
    if not w.isVisible() and not isinstance(w, QtWidgets.QMenu):
        return []
    cls = class_name(w)
    if cls in GL_CLASSES or w.width() < 4 or w.height() < 4:
        return []
    enabled = w.isEnabled() and not is_disabled(w)
    out = []
    if isinstance(w, QtWidgets.QMenuBar):
        px = Pixels(w.grab())
        for a in w.actions():
            if a.isVisible() and a.text():
                m = measure(px, w.actionGeometry(a).adjusted(3, 2, -3, -2))
                if m is not None:
                    fg, bg, ratio = m
                    out.append(Sample(where(w), "menu bar item", a.text().replace("&", ""), hex_color(fg),
                                      hex_color(bg), round(ratio, 2), required_for(w.font()), a.isEnabled()))
        return out
    if isinstance(w, QtWidgets.QMenu):
        w.ensurePolished()
        w.adjustSize()
        px = Pixels(w.grab().toImage())
        for a in w.actions():
            if a.isSeparator() or not a.isVisible() or not a.text():
                continue
            rect = w.actionGeometry(a).adjusted(2, 1, -2, -1)
            m = measure(px, rect)
            if m is not None:
                fg, bg, ratio = m
                out.append(Sample(where(w) + "[" + w.title().replace("&", "") + "]", "menu item",
                                  a.text().replace("&", "")[:40], hex_color(fg), hex_color(bg), round(ratio, 2),
                                  required_for(w.font()), a.isEnabled()))
        return out
    if shot is None:
        shot = Shot(w.window())

    def add(kind, text, rect, font, widget=None):
        r = shot.rect(widget if widget is not None else w, rect)
        if r is None:
            return
        m = measure(shot.pixels, r)
        if m is None:
            return
        fg, bg, ratio = m
        # the text colour of the palette (that of the stylesheet), when the foreground measured is that colour mixed
        # with the background (at least 80 % of the way): the thin glyphs of a short text at a device pixel ratio of 1
        # (the macOS CI runner's screen) may not reach their full colour in any pixel (see graphics_samples())
        source = widget if widget is not None else w
        for role in (source.foregroundRole(), QtGui.QPalette.Text):
            c = source.palette().color(role)
            color = (c.red(), c.green(), c.blue())
            if color != bg and color != fg and _mixed_with(fg, color, bg):
                fg, ratio = color, contrast(color, bg)
                break
        out.append(Sample(where(w), kind, text.strip().replace("\n", " ")[:40], hex_color(fg), hex_color(bg),
                          round(ratio, 2), required_for(font), enabled))

    if isinstance(w, QtWidgets.QTabBar):
        for i in range(w.count()):
            if w.tabText(i):
                r = w.tabRect(i).adjusted(4, 3, -4, -2)
                button = w.tabButton(i, QtWidgets.QTabBar.RightSide)
                if button is not None and button.isVisible():
                    r.setRight(min(r.right(), button.geometry().left() - 1))
                kind = "tab (current)" if i == w.currentIndex() else "tab"
                add(kind, w.tabText(i), r, w.font())
        return out
    if isinstance(w, QtWidgets.QHeaderView):
        model = w.model()
        if model is None:
            return out
        for s in range(w.count()):
            if w.isSectionHidden(s):
                continue
            text = model.headerData(s, w.orientation(), QtCore.Qt.DisplayRole)
            if not text:
                continue
            pos, size = w.sectionViewportPosition(s), w.sectionSize(s)
            if w.orientation() == QtCore.Qt.Horizontal:
                r = QtCore.QRect(pos + 3, 2, size - 6, w.height() - 4)
            else:
                r = QtCore.QRect(2, pos + 2, w.width() - 4, size - 4)
            add("header", str(text), r, w.font(), w.viewport())
        return out
    if isinstance(w, QtWidgets.QAbstractItemView):
        model = w.model()
        if model is None:
            return out
        selection = w.selectionModel()
        rows = []

        def column_count(parent):
            try:
                return model.columnCount(parent)
            except TypeError:  # the model of a QListWidget: private in the bindings, one column
                return 1

        def walk(parent, depth):
            for row in range(min(model.rowCount(parent), 60)):
                for col in range(column_count(parent)):
                    index = model.index(row, col, parent)
                    rows.append(index)
                    if col == 0 and depth < 3 and isinstance(w, QtWidgets.QTreeView) and w.isExpanded(index):
                        walk(index, depth + 1)
        walk(QtCore.QModelIndex(), 0)
        for index in rows[:400]:
            text = index.data(QtCore.Qt.DisplayRole)
            if not isinstance(text, str) or not text.strip():
                continue
            r = w.visualRect(index)
            if r.isEmpty():
                continue
            # the text part of the cell: without the decoration (icon) on its left
            r = r.adjusted(2, 1, -2, -1)
            if index.data(QtCore.Qt.DecorationRole) is not None:
                r.setLeft(r.left() + w.iconSize().width() + 4)
            kind = "item (selected)" if selection is not None and selection.isSelected(index) else "item"
            n = len(out)
            add(kind, text, r, w.font(), w.viewport())
            if len(out) > n and not (index.flags() & QtCore.Qt.ItemIsEnabled):
                out[-1] = out[-1]._replace(enabled=False)
        return out
    text = _text_of(w)
    if not text.strip():
        return out
    if isinstance(w, QtWidgets.QLabel) and (w.pixmap() is not None and not w.pixmap().isNull()):
        return out
    if isinstance(w, (QtWidgets.QTextEdit, QtWidgets.QPlainTextEdit)):
        add("text area", text, w.viewport().rect().adjusted(2, 2, -2, -2), w.font(), w.viewport())
        return out
    add(cls.split("::")[-1], text, _text_rect(w), w.font())
    return out


def samples(roots):
    """The samples of the widgets under the roots (windows, or any widgets), each widget once, measured in a shot of
    each root."""
    seen = set()
    out = []
    for root in roots:
        if isinstance(root, QtWidgets.QMenu):
            out.extend(widget_samples(root))
            continue
        if not root.isVisible():
            continue
        shot = Shot(root)
        for w in [root] + root.findChildren(QtWidgets.QWidget):
            key = id(w)
            if key in seen or isinstance(w, QtWidgets.QMenu):
                continue
            seen.add(key)
            try:
                out.extend(widget_samples(w, shot))
            except RuntimeError:  # deleted while walking
                continue
    return out


def _mixed_with(pixel, color, bg):
    """Whether pixel is color mixed with bg, at least 80 % of the way to color (within 8 levels of the mix in each
    component), as the core of an antialiased glyph of text in color on bg."""
    span = [c - b for c, b in zip(color, bg)]
    main = max(range(3), key=lambda i: abs(span[i]))
    t = (pixel[main] - bg[main]) / float(span[main])
    return 0.8 <= t <= 1.0 and all(abs(p - (b + t * d)) <= 8 for p, b, d in zip(pixel, bg, span))


def _glyphs_drawn(counts, color, bg, others=()):
    """Whether at least two pixels mix color with bg at least 80 % of the way, as the antialiased glyphs of text in
    color on bg (within 8 levels of the mix in each component), leaving out the pixels within 8 levels of a colour of
    others (the colours of the links, one of which crosses its label)."""
    n = 0
    span = [c - b for c, b in zip(color, bg)]
    main = max(range(3), key=lambda i: abs(span[i]))
    for pixel, count in counts.items():
        if any(all(abs(p - o) <= 8 for p, o in zip(pixel, other)) for other in others):
            continue
        t = (pixel[main] - bg[main]) / float(span[main])
        if 0.8 <= t <= 1.05 and all(abs(p - (b + t * d)) <= 8 for p, b, d in zip(pixel, bg, span)):
            n += count
    return n >= 2


def graphics_samples(view):
    """The samples of the text items of a QGraphicsView (e.g. the node graph): the labels of the nodes and of the
    links, on what is drawn under them. The text of a QGraphicsSimpleTextItem is its brush colour when its glyphs are
    drawn in its rectangle, the pixels of the links' colours left out (a link crosses its own label, and small glyphs
    never reach their full colour)."""
    out = []
    px = Pixels(view.viewport().grab())
    # the colours of the links (not through parentItem(): its wrapper would own, and delete, the link)
    links = set()
    for item in view.scene().items():
        if isinstance(item, QtWidgets.QGraphicsLineItem):
            c = item.pen().color()
            links.add((c.red(), c.green(), c.blue()))
    for item in view.scene().items():
        if not item.isVisible():
            continue
        if isinstance(item, QtWidgets.QGraphicsSimpleTextItem):
            text = item.text()
        elif isinstance(item, QtWidgets.QGraphicsTextItem):
            text = item.toPlainText()
        else:
            continue
        if not text.strip():
            continue
        r = view.mapFromScene(item.sceneBoundingRect()).boundingRect().adjusted(1, 1, -1, -1)
        if not view.viewport().rect().contains(r):
            continue
        m = measure(px, r)
        if m is None:
            continue
        fg, bg, ratio = m
        if isinstance(item, QtWidgets.QGraphicsSimpleTextItem):
            brush = item.brush().color()
            text_color = (brush.red(), brush.green(), brush.blue())
            if text_color != bg and _glyphs_drawn(px.colors(r), text_color, bg, links):
                fg, ratio = text_color, contrast(text_color, bg)
        out.append(Sample(where(view), "graph text", text.strip().replace("\n", " ")[:40], hex_color(fg),
                          hex_color(bg), round(ratio, 2), required_for(item.font()), True))
    return out


def judged(s):
    """Whether a sample is judged: an enabled control, with text of at least 3 characters (the core of the glyphs of
    one or two small letters, such as the r g b a of a colour, is not always drawn in the text colour)."""
    return s.enabled and len(s.text.strip()) >= 3


def failures(sample_list):
    """The judged samples below their minimum contrast."""
    return [s for s in sample_list if judged(s) and s.ratio < s.required]


def write_csv(path, theme, sample_list):
    import csv
    with open(path, "a") as f:
        out = csv.writer(f)
        for s in sample_list:
            out.writerow([theme, s.where, s.kind, s.text, s.fg, s.bg, "%.2f" % s.ratio, s.required,
                          "enabled" if s.enabled else "disabled",
                          ("pass" if s.ratio >= s.required else "FAIL") if judged(s) else
                          ("exempt" if not s.enabled else "short")])
