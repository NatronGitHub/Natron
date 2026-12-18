#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Convert the Markdown documentation pages that NatronRenderer exports to reStructuredText.

Used by genStaticDocs.sh. It replaces pandoc 2.3.1 (``pandoc -f markdown -t rst --columns=9000``,
with grid tables), whose output it reproduces for the Markdown that Natron and the bundled plug-ins
write: Natron's escaped plain text, pipe tables (a cell continues on the next line after a
backslash, which is a line break), and the Markdown descriptions of some plug-ins (headers, lists,
code blocks, emphasis, code, links, images, smart quotes and dashes). It reads Markdown the way
pandoc's Markdown reader does, and writes reST the way pandoc 2.3.1's reST writer does.

It also reads, as pandoc does, TeX math ($...$, written as :math: roles or math directives),
subscripts (~x~), superscripts (^x^), strikeout (~~x~~) and horizontal rules.

Where pandoc 2.3.1 wrote invalid or wrong reST, the output differs: every backslash in the text is
escaped, and *_|` are also escaped inside a word next to a non-alphanumeric character (see
escape_string); block-level HTML is written as a raw HTML block (pandoc made a <div> a container).

Not supported, their characters kept as they are: footnotes, citations, raw TeX, definition lists,
block quotes, reference-style links ([text][ref] with a [ref]: url line), implicit figures (an
image alone in a paragraph stays an inline image), and the simple, multiline and grid tables of
the Markdown input (pipe tables are supported). Brackets or emphasis nested hundreds deep exceed
Python's recursion limit.

Usage: md2rst.py input.md output.rst
"""

import html
import re
import sys
import unicodedata

# pandoc's data/abbreviations: with the smart extension, a following space becomes a no-break space
ABBREVIATIONS = set("""al. Apr. Aug. Bros. Capt. cf. ch. Co. Corp. cp. Dec. Dr. e.g. esp. Feb. Gen. Gov. Hon. i.e.
Inc. Jan. Jr. Jul. Jun. Ltd. M.A. M.D. Mar. Mr. Mrs. Ms. No. Nov. Oct. p. Ph.D. pp. Pres. Prof. Rep. Rev.
sec. Sen. Sep. Sept. Sgt. Sr. St. vol. vs.""".split())

NBSP = '\u00a0'
CODE_BLANK = '\x00'  # an empty line inside a code block (not a collapsible blank line)
MATH_END = '\x01'  # the end of a display math directive, inside a paragraph


def is_hs_space(c):
    """Haskell's isSpace (Latin-1 spaces, and Unicode space separators)."""
    return c in ' \t\n\r\f\v ' or unicodedata.category(c) == 'Zs'


# ---------------------------------------------------------------------------------------------
# Inline AST: ('Str', s), ('Space',), ('SoftBreak',), ('LineBreak',), ('Emph', [..]),
# ('Strong', [..]), ('Code', s), ('Link', [..], url), ('Image', [..], url, attrs),
# ('Quoted', 'S'|'D', [..]), ('RawRst', s), ('RawHtml', s)


def meld(lst, x):
    """Append x to lst like pandoc's Inlines monoid (adjacent Str merge, spaces collapse)."""
    if lst:
        y = lst[-1]
        a, b = y[0], x[0]
        if a == 'Str' and b == 'Str':
            lst[-1] = ('Str', y[1] + x[1])
            return
        if a == 'Space' and b == 'Space':
            return
        if (a, b) in (('Space', 'SoftBreak'), ('SoftBreak', 'Space'), ('SoftBreak', 'SoftBreak')):
            lst[-1] = ('SoftBreak',)
            return
        if (a, b) in (('Space', 'LineBreak'), ('LineBreak', 'Space'), ('SoftBreak', 'LineBreak'),
                      ('LineBreak', 'SoftBreak')):
            lst[-1] = ('LineBreak',)
            return
        if a == b and a in ('Emph', 'Strong', 'Strikeout', 'Subscript', 'Superscript'):
            merged = list(y[1])
            for z in x[1]:
                meld(merged, z)
            lst[-1] = (a, merged)
            return
    lst.append(x)


def concat(*lists):
    out = []
    for lst in lists:
        for x in lst:
            meld(out, x)
    return out


def trim_inlines(lst):
    sp = ('Space', 'SoftBreak', 'LineBreak')
    i, j = 0, len(lst)
    while i < j and lst[i][0] in sp:
        i += 1
    while j > i and lst[j - 1][0] in sp:
        j -= 1
    return lst[i:j]


ENTITY_RE = re.compile(r'&(#[0-9]+|#[xX][0-9a-fA-F]+|[A-Za-z][A-Za-z0-9]*);')
HTML_TAG_RE = re.compile(r'<(/?[A-Za-z][A-Za-z0-9-]*(\s+[A-Za-z_:][-A-Za-z0-9_.:]*(\s*=\s*("[^"]*"|\'[^\']*\'|[^\s"\'=<>`]+))?)*\s*/?|!--.*?--)>', re.S)
AUTOLINK_RE = re.compile(r'<([A-Za-z][A-Za-z0-9.+-]{1,31}:[^\s<>]*)>')
EMAIL_AUTOLINK_RE = re.compile(r'<([A-Za-z0-9.!#$%&\'*+/=?^_`{|}~-]+@[A-Za-z0-9-]+(\.[A-Za-z0-9-]+)*)>')


def char_ref(s, pos):
    """A character reference at pos: (char, newpos) or None."""
    m = ENTITY_RE.match(s, pos)
    if not m:
        return None
    u = html.unescape(m.group(0))
    if u == m.group(0) or len(u) != 1:
        return None
    return u, m.end()


def escape_uri(src):
    out = []
    for c in src:
        if is_hs_space(c) or c in '<>|"{}[]^`':
            out.extend('%%%02X' % b for b in c.encode('utf-8'))
        else:
            out.append(c)
    return ''.join(out)


class InlineParser:
    """A port of the inline parsers of pandoc 2.3.1's Markdown reader (the parts Natron needs)."""

    def __init__(self, s):
        self.s = s
        self.n = len(s)
        self.last_str_pos = None
        self.quote_ctx = None
        self.allow_links = True

    # -- helpers
    def at(self, pos, k=0):
        p = pos + k
        return self.s[p] if 0 <= p < self.n else ''

    def is_blankline_at(self, pos):
        """A blank line starts at pos (spaces, then a newline or the end)."""
        p = pos
        while p < self.n and self.s[p] in ' \t':
            p += 1
        return p >= self.n or self.s[p] == '\n'

    def save(self):
        return (self.last_str_pos, self.quote_ctx, self.allow_links)

    def restore(self, st):
        self.last_str_pos, self.quote_ctx, self.allow_links = st

    # -- entry points
    def inlines(self, pos=0):
        """many inline, up to the end (or until the parser fails)."""
        out = []
        while pos < self.n:
            r = self.inline(pos)
            if r is None:
                break
            nodes, pos = r
            for x in nodes:
                meld(out, x)
        return out, pos

    def inline(self, pos):
        """One inline at pos (pandoc's inline): (inlines, next position), or None."""
        if pos >= self.n:
            return None
        for p in (self.p_whitespace, self.p_str, self.p_endline, self.p_code, self.p_strong_or_emph,
                  self.p_link, self.p_image, self.p_math, self.p_strikeout, self.p_subscript,
                  self.p_superscript, self.p_autolink, self.p_raw_html,
                  self.p_escaped_newline, self.p_escaped_char, self.p_smart, self.p_charref,
                  self.p_symbol, self.p_lt):
            st = self.save()
            r = p(pos)
            if r is not None:
                return r
            self.restore(st)
        return None

    # -- parsers
    def p_whitespace(self, pos):
        """Spaces (pandoc's whitespace): a Space, or a LineBreak before a newline after two spaces."""
        if self.at(pos) not in (' ', '\t'):
            return None
        p = pos + 1
        if self.at(p) in (' ', '\t'):
            while self.at(p) in (' ', '\t'):
                p += 1
            st = self.save()
            r = self.p_endline(p)
            if r is not None:
                return [('LineBreak',)], r[1]
            self.restore(st)
            return [('Space',)], p
        while self.at(p) in (' ', '\t'):
            p += 1
        return [('Space',)], p

    def p_str(self, pos):
        """A word (pandoc's str): letters, digits and inner dots.

        An abbreviation ("e.g.") followed by a space and a word gets a no-break space.
        """
        p = pos
        while p < self.n:
            c = self.s[p]
            if c.isalnum():
                p += 1
            elif c == '.' and self.at(p + 1) != '.':
                p += 1
            else:
                break
        if p == pos:
            return None
        result = self.s[pos:p]
        self.last_str_pos = p
        if result.endswith('.') and result in ABBREVIATIONS:
            st = self.save()
            r = self.p_whitespace(p)
            if r is None:
                r = self.p_endline(p)
            if r is not None and self.at(r[1]).isalnum():
                ils = r[0]
                if ils == [('Space',)]:
                    return [('Str', result), ('Str', NBSP)], r[1]
                return ils + [('Str', result), ('Str', NBSP)], r[1]
            self.restore(st)
        return [('Str', result)], p

    def p_endline(self, pos):
        """A newline inside a paragraph (pandoc's endline): a SoftBreak, unless a blank line or a fence follows."""
        if self.at(pos) != '\n':
            return None
        p = pos + 1
        if self.is_blankline_at(p):
            return None
        if self.fenced_start(p):
            return None
        if p >= self.n:
            return [], p
        while self.at(p) in (' ', '\t'):
            p += 1
        return [('SoftBreak',)], p

    def fenced_start(self, p):
        q = p
        while self.at(q) == ' ' and q - p < 3:
            q += 1
        return self.s.startswith('```', q) or self.s.startswith('~~~', q)

    def p_code(self, pos):
        """A code span (pandoc's code): backticks, up to the same number of backticks."""
        if self.at(pos) != '`':
            return None
        p = pos
        while self.at(p) == '`':
            p += 1
        k = p - pos
        while self.at(p) in (' ', '\t'):
            p += 1
        content = []
        while True:
            if p >= self.n:
                return None
            # end: spaces, k backticks, not followed by a backtick
            q = p
            while self.at(q) in (' ', '\t'):
                q += 1
            if self.s.startswith('`' * k, q) and self.at(q + k) != '`':
                p = q + k
                break
            c = self.s[p]
            if c == '`':
                q = p
                while self.at(q) == '`':
                    q += 1
                content.append(self.s[p:q])
                p = q
            elif c == '\n':
                if self.is_blankline_at(p + 1):
                    return None
                content.append(' ')
                p += 1
            else:
                q = p
                while q < self.n and self.s[q] not in '`\n':
                    q += 1
                content.append(self.s[p:q])
                p = q
        code = ''.join(content).strip(' \t\n')
        # inline code attributes {...}
        if self.at(p) == '{':
            m = re.match(r'\{[^}\n]*\}', self.s[p:])
            if m:
                p += m.end()
        return [('Code', code)], p

    def ender(self, c, k, pos):
        if not self.s.startswith(c * k, pos):
            return None
        if c == '_' and self.at(pos + k).isalnum():
            return None
        return pos + k

    def many_until_ender(self, c, k, pos):
        """Inlines up to the closing delimiter of c repeated k times (pandoc's many1Till inline (ender c k))."""
        out = []
        while pos < self.n:
            if self.ender(c, k, pos) is not None:
                break
            r = self.inline(pos)
            if r is None:
                break
            for x in r[0]:
                meld(out, x)
            pos = r[1]
        return out, pos

    def p_strong_or_emph(self, pos):
        """Emphasis or strong emphasis with * or _ (pandoc's strongOrEmph)."""
        c = self.at(pos)
        if c not in ('*', '_'):
            return None
        if c == '_' and self.last_str_pos == pos:
            return None
        p = pos
        while self.at(p) == c:
            p += 1
        cs = self.s[pos:p]
        st = self.save()
        r = self.p_whitespace(p)
        if r is not None:
            return concat([('Str', cs)], r[0]), r[1]
        self.restore(st)
        if len(cs) == 3:
            return self.three(c, p)
        if len(cs) == 2:
            return self.two(c, [], p)
        if len(cs) == 1:
            return self.one(c, [], p)
        return [('Str', cs)], p

    def three(self, c, pos):
        """After three delimiters (pandoc's three): strong, emphasis or both, in the order they close."""
        contents, pos = self.many_until_ender(c, 1, pos)
        e = self.ender(c, 3, pos)
        if e is not None:
            self.last_str_pos = e
            return [('Strong', [('Emph', contents)])], e
        e = self.ender(c, 2, pos)
        if e is not None:
            self.last_str_pos = e
            return self.one(c, [('Strong', contents)], e)
        e = self.ender(c, 1, pos)
        if e is not None:
            self.last_str_pos = e
            return self.two(c, [('Emph', contents)], e)
        return concat([('Str', c * 3)], contents), pos

    def two(self, c, prefix, pos):
        """After two delimiters (pandoc's two): strong emphasis."""
        contents = []
        while pos < self.n:
            if self.ender(c, 2, pos) is not None:
                break
            st = self.save()
            r = self.inline(pos)
            if r is None:
                self.restore(st)
                break
            for x in r[0]:
                meld(contents, x)
            pos = r[1]
        e = self.ender(c, 2, pos)
        if e is not None:
            self.last_str_pos = e
            return [('Strong', concat(prefix, contents))], e
        return concat([('Str', c * 2)], prefix, contents), pos

    def one(self, c, prefix, pos):
        """After one delimiter (pandoc's one): emphasis, which may contain strong emphasis."""
        contents = []
        while pos < self.n:
            if self.ender(c, 1, pos) is None:
                r = self.inline(pos)
                if r is None:
                    break
                for x in r[0]:
                    meld(contents, x)
                pos = r[1]
                continue
            # try (string [c,c] >> notFollowedBy (ender c 1) >> two c mempty)
            if self.s.startswith(c * 2, pos) and self.ender(c, 1, pos + 2) is None:
                r = self.two(c, [], pos + 2)
                for x in r[0]:
                    meld(contents, x)
                pos = r[1]
                continue
            break
        e = self.ender(c, 1, pos)
        if e is not None:
            self.last_str_pos = e
            return [('Emph', concat(prefix, contents))], e
        return concat([('Str', c)], prefix, contents), pos

    def balanced_brackets(self, pos):
        """pos is at '[': the position after the matching ']' and the raw text inside, or None."""
        p = pos + 1
        depth = 1
        while True:
            if p >= self.n:
                return None
            c = self.s[p]
            if c == '\\' and p + 1 < self.n and not self.s[p + 1].isalnum():
                p += 2
                continue
            if c == '`':
                st = self.save()
                r = self.p_code(p)
                self.restore(st)
                if r is not None:
                    p = r[1]
                    continue
            if c == '<':
                m = HTML_TAG_RE.match(self.s, p)
                if m:
                    p = m.end()
                    continue
            if c == ']':
                depth -= 1
                p += 1
                if depth == 0:
                    return p, self.s[pos + 1:p - 1]
                continue
            if c == '[':
                depth += 1
            p += 1

    def parse_sub(self, text):
        sub = InlineParser(text)
        sub.quote_ctx = self.quote_ctx
        sub.allow_links = self.allow_links
        nodes, _ = sub.inlines()
        return nodes

    def source(self, pos):
        """A link destination at pos ('('): (url, newpos) or None."""
        if self.at(pos) != '(':
            return None
        p = pos + 1
        while self.at(p) in (' ', '\t'):
            p += 1
        if self.at(p) == '<':
            q = self.s.find('>', p + 1)
            if q < 0:
                return None
            src = self.s[p + 1:q]
            p = q + 1
        else:
            chunks = []
            while p < self.n:
                c = self.s[p]
                if c == '(':
                    depth, q = 0, p
                    while q < self.n:
                        if self.s[q] == '\\':
                            q += 2
                            continue
                        if self.s[q] == '(':
                            depth += 1
                        elif self.s[q] == ')':
                            depth -= 1
                            if depth == 0:
                                break
                        q += 1
                    if q >= self.n:
                        return None
                    chunks.append(self.s[p:q + 1])
                    p = q + 1
                elif c in ' \t\n':
                    q = p
                    while q < self.n and self.s[q] in ' \t\n':
                        q += 1
                    if self.at(q) in ('"', "'", ')'):
                        break
                    chunks.append(self.s[p:q])
                    p = q
                elif c == ')':
                    break
                elif c == '\\' and p + 1 < self.n and not self.s[p + 1].isalnum():
                    chunks.append(self.s[p + 1])
                    p += 2
                else:
                    chunks.append(c)
                    p += 1
            src = ' '.join(''.join(chunks).split())
        # optional title
        q = p
        while self.at(q) in (' ', '\t', '\n'):
            q += 1
        if self.at(q) in ('"', "'"):
            quote = self.at(q)
            r = self.s.find(quote, q + 1)
            while r >= 0 and self.s[r - 1] == '\\':
                r = self.s.find(quote, r + 1)
            if r >= 0:
                p = r + 1
        while self.at(p) in (' ', '\t'):
            p += 1
        if self.at(p) != ')':
            return None
        return escape_uri(src.rstrip()), p + 1

    def attributes(self, pos):
        if self.at(pos) != '{':
            return None, pos
        q = self.s.find('}', pos)
        if q < 0 or '\n\n' in self.s[pos:q]:
            return None, pos
        attrs = {}
        for m in re.finditer(r'([A-Za-z][-A-Za-z0-9_]*)=("[^"]*"|\S+)', self.s[pos + 1:q]):
            attrs[m.group(1)] = m.group(2).strip('"')
        return attrs, q + 1

    def link_like(self, pos, is_image):
        """A link or an image (pandoc's link and image): a bracketed label, then a source or a reference."""
        b = self.balanced_brackets(pos)
        if b is None:
            return None
        after, raw = b
        if raw.startswith('^') or raw.startswith('@'):
            return None
        label = trim_inlines(self.parse_sub(raw))
        src = self.source(after)
        if src is not None:
            url, p = src
            attrs, p = self.attributes(p)
            if is_image:
                return [('Image', label, url, attrs or {})], p
            return [('Link', label, url)], p
        # reference link without a reference: the text between brackets
        return concat([('Str', '[')], self.parse_sub(raw), [('Str', ']')]), after

    def p_link(self, pos):
        if self.at(pos) != '[' or not self.allow_links:
            return None
        return self.link_like(pos, False)

    def p_image(self, pos):
        if self.at(pos) != '!' or self.at(pos + 1) != '[':
            return None
        return self.link_like(pos + 1, True)

    def p_math(self, pos):
        """TeX math (pandoc's math): $...$ inline, $$...$$ display, with pandoc's rules for the dollar signs."""
        if self.at(pos) != '$':
            return None
        if self.s.startswith('$$', pos):
            # display math: $$...$$, newlines allowed but no blank line
            p = pos + 2
            q = p
            while q < self.n:
                if self.s.startswith('$$', q) and q > p:
                    return [('Math', 'D', self.s[p:q])], q + 2
                if self.s[q] == '\n' and self.is_blankline_at(q + 1):
                    break
                q += 1
        p = pos + 1
        if p >= self.n or is_hs_space(self.s[p]):
            return None
        words = []
        while True:
            if p >= self.n:
                return None
            if self.s[p] == '$' and words:
                if self.at(p + 1).isdigit():
                    return None
                return [('Math', 'I', ''.join(words).strip(' \t\n'))], p + 1
            c = self.s[p]
            if c == '\\':
                if p + 1 >= self.n:
                    return None
                words.append(self.s[p:p + 2])
                p += 2
            elif c in ' \t\n':
                if c == '\n':
                    if self.is_blankline_at(p + 1):
                        return None
                    p += 1
                else:
                    while self.at(p) in (' ', '\t'):
                        p += 1
                if self.at(p) == '$':
                    return None
                words.append(' ')
            else:
                words.append(c)
                p += 1

    def inlines_till(self, pos, end, first_check=True, inner=None):
        """many1Till inline end: (contents, newpos) or None."""
        contents = []
        first = True
        while True:
            if not first or not first_check:
                e = end(pos)
                if e is not None and not first:
                    return contents, e
            if pos >= self.n:
                return None
            r = (inner or self.inline)(pos)
            if r is None:
                return None
            first = False
            for x in r[0]:
                meld(contents, x)
            pos = r[1]

    def p_strikeout(self, pos):
        """Strikeout (pandoc's strikeout): ~~text~~."""
        if not self.s.startswith('~~', pos) or self.at(pos + 2) in ('', ' ', '\t', '\n', '~'):
            return None

        def end(p):
            return p + 2 if self.s.startswith('~~', p) else None

        def inner(p):
            if self.at(p) in (' ', '\t'):
                st = self.save()
                r = self.p_whitespace(p)
                if r is not None and end(r[1]) is None:
                    return r
                self.restore(st)
                return None
            return self.inline(p)
        r = self.inlines_till(pos + 2, end, inner=inner)
        if r is None:
            return None
        return [('Strikeout', trim_inlines(r[0]))], r[1]

    def p_sub_or_sup(self, pos, c, kind):
        """A subscript (~x~) or a superscript (^x^): no unescaped space inside (pandoc's subscript, superscript)."""
        if self.at(pos) != c:
            return None

        def end(p):
            return p + 1 if self.at(p) == c else None

        def inner(p):
            if self.at(p) in (' ', '\t'):
                return None
            return self.inline(p)
        r = self.inlines_till(pos + 1, end, inner=inner)
        if r is None:
            return None
        return [(kind, r[0])], r[1]

    def p_subscript(self, pos):
        return self.p_sub_or_sup(pos, '~', 'Subscript')

    def p_superscript(self, pos):
        return self.p_sub_or_sup(pos, '^', 'Superscript')

    def p_autolink(self, pos):
        if self.at(pos) != '<':
            return None
        m = AUTOLINK_RE.match(self.s, pos) or EMAIL_AUTOLINK_RE.match(self.s, pos)
        if not m:
            return None
        return [('RawRst', m.group(1))], m.end()

    def p_raw_html(self, pos):
        if self.at(pos) != '<':
            return None
        m = HTML_TAG_RE.match(self.s, pos)
        if not m:
            return None
        return [('RawHtml', m.group(0))], m.end()

    def p_escaped_newline(self, pos):
        if self.at(pos) == '\\' and self.at(pos + 1) == '\n':
            return [('LineBreak',)], pos + 1
        return None

    def p_escaped_char(self, pos):
        if self.at(pos) != '\\':
            return None
        c = self.at(pos + 1)
        if c == '' or c.isalnum():
            return None
        return [('Str', NBSP if c == ' ' else c)], pos + 2

    def quote_char(self, pos, chars, names):
        c = self.at(pos)
        if c and c in chars:
            return pos + 1
        m = ENTITY_RE.match(self.s, pos)
        if m and m.group(1) in names:
            return m.end()
        return None

    def p_smart(self, pos):
        for p in (self.p_double_quoted, self.p_single_quoted, self.p_apostrophe, self.p_dash, self.p_ellipses):
            st = self.save()
            r = p(pos)
            if r is not None:
                return r
            self.restore(st)
        return None

    def p_double_quoted(self, pos):
        """A smart double-quoted span (pandoc's doubleQuoted)."""
        if self.quote_ctx == 'D':
            return None
        p = self.quote_char(pos, '"“\u0093', ('quot', '#8220', '#147', '#34', 'ldquo'))
        if p is None or self.at(p) in (' ', '\t', '\n'):
            return None
        old = self.quote_ctx
        self.quote_ctx = 'D'
        contents = []
        first = True  # pandoc's many1Till: an empty "" stays text
        while True:
            if not first:
                e = self.quote_char(p, '"”\u0094', ('quot', '#8221', '#148', '#34', 'rdquo'))
                if e is not None:
                    self.quote_ctx = old
                    return [('Quoted', 'D', contents)], e
            r = self.inline(p)
            if r is None:
                self.quote_ctx = old
                return None
            first = False
            for x in r[0]:
                meld(contents, x)
            p = r[1]

    def p_single_quoted(self, pos):
        """A smart single-quoted span (pandoc's singleQuoted): not after a word, not closed before a letter."""
        if self.quote_ctx == 'S' or self.last_str_pos == pos:
            return None
        p = self.quote_char(pos, "'‘\u0091", ('#8216', '#145', '#39', 'lsquo'))
        if p is None or self.at(p) in (' ', '\t', '\n'):
            return None
        old = self.quote_ctx
        self.quote_ctx = 'S'
        contents = []
        first = True
        while True:
            if not first:
                e = self.quote_char(p, "'’\u0092", ('#8217', '#146', '#39', 'rsquo'))
                if e is not None and not self.at(e).isalnum():
                    self.quote_ctx = old
                    return [('Quoted', 'S', contents)], e
            r = self.inline(p)
            if r is None:
                self.quote_ctx = old
                return None
            first = False
            for x in r[0]:
                meld(contents, x)
            p = r[1]

    def p_apostrophe(self, pos):
        if self.at(pos) in ("'", '’'):
            return [('Str', '’')], pos + 1
        return None

    def p_dash(self, pos):
        if self.s.startswith('---', pos):
            return [('Str', '—')], pos + 3
        if self.s.startswith('--', pos):
            return [('Str', '–')], pos + 2
        return None

    def p_ellipses(self, pos):
        if self.s.startswith('...', pos):
            return [('Str', '…')], pos + 3
        return None

    def p_charref(self, pos):
        if self.at(pos) != '&':
            return None
        r = char_ref(self.s, pos)
        if r is None:
            return None
        return [('Str', r[0])], r[1]

    def p_symbol(self, pos):
        c = self.at(pos)
        if c == '' or c in '<\n\t ':
            return None
        return [('Str', c)], pos + 1

    def p_lt(self, pos):
        if self.at(pos) == '<':
            return [('Str', '<')], pos + 1
        return None


def parse_inlines(text):
    nodes, _ = InlineParser(text).inlines()
    return trim_inlines(nodes)


# ---------------------------------------------------------------------------------------------
# Block parsing

LIST_BULLET_RE = re.compile(r'^( {0,3})([-*+])([ \t]+|$)')
LIST_ORDERED_RE = re.compile(r'^( {0,3})([0-9]+)([.)])([ \t]+|$)')
ATX_RE = re.compile(r'^(#{1,6})([ \t]+(.*?))?[ \t]*$')
FENCE_RE = re.compile(r'^( {0,3})(`{3,}|~{3,})[ \t]*([^`\s]*)[^`]*$')
HTML_BLOCK_RE = re.compile(r'^ {0,3}</?([A-Za-z][A-Za-z0-9]*)[\s/>]')
# pandoc's blockHtmlTags
HTML_BLOCK_TAGS = set('''address article aside blockquote body button canvas caption center col colgroup dd
details dir div dl dt embed fieldset figcaption figure footer form h1 h2 h3 h4 h5 h6 head header hgroup hr
html iframe isindex legend li link map menu meta nav noframes noscript object ol optgroup option p pre
progress script section source style table tbody td textarea tfoot th thead title tr ul video'''.split())
HRULE_RE = re.compile(r'^ {0,3}([-*_])([ \t]*\1){2,}[ \t]*$')
PIPE_SEP_CELL_RE = re.compile(r'^[ \t]*:?-+:?[ \t]*$')


def is_blank(line):
    return line.strip(' \t') == ''


def expand_tabs(line):
    return line.expandtabs(4)


def list_marker(line):
    """Return (kind, delimiter, width, start) if line starts a list item (pandoc's listStart), else None."""
    m = LIST_BULLET_RE.match(line)
    if m:
        # a horizontal rule is not a list
        if re.match(r'^ {0,3}([-*_])([ \t]*\1){2,}[ \t]*$', line):
            return None
        return ('bullet', m.group(2), len(m.group(0)) if m.group(3) else len(m.group(0)) + 1, None)
    m = LIST_ORDERED_RE.match(line)
    if m:
        return ('ordered', m.group(3), len(m.group(0)) if m.group(4) else len(m.group(0)) + 1, int(m.group(2)))
    return None


def split_pipe_row(row):
    """Split a pipe table row into the raw text of its cells (code spans, escapes and HTML kept)."""
    p = InlineParser(row)
    s = row
    i = 0
    n = len(s)
    while i < n and s[i] in ' \t':
        i += 1
    open_pipe = i < n and s[i] == '|'
    if open_pipe:
        i += 1
    cells = []
    start = i
    while i < n:
        c = s[i]
        if c == '`':
            r = p.p_code(i)
            if r is not None:
                i = r[1]
                continue
            i += 1
            continue
        if c == '<':
            m = HTML_TAG_RE.match(s, i)
            if m:
                i = m.end()
                continue
        if c == '\\' and i + 1 < n and not s[i + 1].isalnum():
            i += 2
            continue
        if c == '|':
            cells.append(s[start:i])
            i += 1
            start = i
            continue
        i += 1
    last = s[start:]
    if last.strip(' \t') != '' or not cells:
        cells.append(last)
    return [c.strip(' \t\n') for c in cells], open_pipe


def header_ident(inlines):
    """pandoc's auto identifier (auto_identifiers extension)."""
    text = stringify(inlines)
    s = ''.join(c for c in text if c.isalnum() or c in '_-. ' or is_hs_space(c))
    # words joined by hyphens, lowercased
    s = '-'.join(s.split()).lower()
    # drop everything before the first letter
    i = 0
    while i < len(s) and not s[i].isalpha():
        i += 1
    s = s[i:]
    return s or 'section'


def stringify(inlines):
    """The plain text of inlines (pandoc's stringify), for header identifiers."""
    out = []
    for x in inlines:
        t = x[0]
        if t == 'Str':
            out.append(x[1])
        elif t in ('Space', 'SoftBreak', 'LineBreak'):
            out.append(' ')
        elif t in STYLES:
            out.append(stringify(x[1]))
        elif t == 'Math':
            out.append(x[2])
        elif t == 'Code':
            out.append(x[1])
        elif t in ('Link', 'Image'):
            out.append(stringify(x[1]))
        elif t == 'Quoted':
            q = ('‘', '’') if x[1] == 'S' else ('“', '”')
            out.append(q[0] + stringify(x[2]) + q[1])
        elif t == 'RawRst':
            out.append(x[1])
    return ''.join(out)


class BlockParser:
    """Markdown blocks, as pandoc 2.3.1's Markdown reader parses them (Text.Pandoc.Readers.Markdown)."""
    def __init__(self, used_ids=None):
        self.used_ids = used_ids if used_ids is not None else {}

    def parse(self, lines, in_list=False):
        """Parse lines into blocks (pandoc's parseBlocks). in_list: the lines of a list item, where a list marker ends a
        paragraph and a paragraph not followed by a blank line or a fence is a Plain."""
        blocks = []
        i = 0
        n = len(lines)
        while i < n:
            line = lines[i]
            if is_blank(line):
                i += 1
                continue
            # fenced code block
            m = FENCE_RE.match(line)
            if m:
                fence = m.group(2)
                j = i + 1
                body = []
                while j < n and not re.match(r'^ {0,3}' + re.escape(fence[0]) + '{%d,}[ \t]*$' % len(fence), lines[j]):
                    body.append(lines[j])
                    j += 1
                if j < n:
                    indent = len(m.group(1))
                    body = [b[min(indent, len(b) - len(b.lstrip(' '))):] for b in body]
                    blocks.append(('CodeBlock', m.group(3) or None, '\n'.join(body)))
                    i = j + 1
                    continue
            # HTML comment block
            if line.lstrip(' ').startswith('<!--'):
                j = i
                text = [line]
                while '-->' not in lines[j] and j + 1 < n:
                    j += 1
                    text.append(lines[j])
                blocks.append(('RawBlock', 'html', '\n'.join(text).strip(' \t\n')))
                i = j + 1
                continue
            # block-level HTML: passed through, up to the next blank line
            m = HTML_BLOCK_RE.match(line)
            if m and m.group(1).lower() in HTML_BLOCK_TAGS:
                j = i
                while j < n and not is_blank(lines[j]):
                    j += 1
                blocks.append(('RawBlock', 'html', '\n'.join(lines[i:j]).strip(' \t\n')))
                i = j
                continue
            # ATX header
            m = ATX_RE.match(line)
            if m and line.startswith('#'):
                text = m.group(3) or ''
                text = re.sub(r'[ \t]+#+[ \t]*$', '', text)
                text = re.sub(r'^#+$', '', text)
                blocks.append(self.header(len(m.group(1)), text))
                i += 1
                continue
            # setext header
            if i + 1 < n and not is_blank(line) and re.match(r'^(=+|-+)[ \t]*$', lines[i + 1]) \
                    and not list_marker(line):
                level = 1 if lines[i + 1][0] == '=' else 2
                blocks.append(self.header(level, line.strip(' \t')))
                i += 2
                continue
            # pipe table
            if '|' in line and i + 1 < n and self.is_pipe_sep(lines[i + 1]):
                j, table = self.pipe_table(lines, i)
                if table is not None:
                    blocks.append(table)
                    i = j
                    continue
            # indented code block
            if expand_tabs(line).startswith('    '):
                j = i
                body = []
                while j < n and (expand_tabs(lines[j]).startswith('    ') or is_blank(lines[j])):
                    body.append(expand_tabs(lines[j])[4:])
                    j += 1
                while body and is_blank(body[-1]):
                    body.pop()
                    j -= 1
                blocks.append(('CodeBlock', None, '\n'.join(body)))
                i = j
                continue
            # horizontal rule (before lists: "* * *" and "- - -" are rules)
            if HRULE_RE.match(line):
                blocks.append(('HorizontalRule',))
                i += 1
                continue
            # lists
            lm = list_marker(line)
            if lm:
                i, lst = self.parse_list(lines, i, lm)
                blocks.append(lst)
                continue
            # paragraph
            j = i
            para = []
            while j < n and not is_blank(lines[j]):
                if j > i and (FENCE_RE.match(lines[j]) or lines[j].lstrip(' ').startswith('<!--')):
                    break
                if j > i and in_list and list_marker(lines[j]):
                    break
                para.append(lines[j])
                j += 1
            text = '\n'.join(para)
            # pandoc's para: a Para if a blank line or a fence follows, else a Plain (only in a list
            # item, where the raw text can end without a blank line)
            para_kind = 'Para'
            if in_list and not (j < n and (is_blank(lines[j]) or FENCE_RE.match(lines[j]))):
                para_kind = 'Plain'
            blocks.append((para_kind, parse_inlines(text)))
            i = j
        return blocks

    @staticmethod
    def is_pipe_sep(line):
        cells, _ = split_pipe_row(line)
        return bool(cells) and all(PIPE_SEP_CELL_RE.match(c) for c in cells) and ('|' in line)

    def pipe_table(self, lines, i):
        """A pipe table at lines[i] (pandoc's pipeTable): return (next line, Table), or (i, None)."""
        n = len(lines)

        def read_row(j):
            # a row continues on the next line after an escaped newline (a backslash at the end)
            row = lines[j]
            while True:
                k = len(row) - len(row.rstrip('\\'))
                if k % 2 == 1 and j + 1 < n:
                    j += 1
                    row = row + '\n' + lines[j]
                else:
                    break
            return row, j + 1

        head, j = read_row(i)
        heads, _ = split_pipe_row(head)
        seps, _ = split_pipe_row(lines[j])
        ncols = len(seps)

        def pad(cells):
            # as many cells as the separator line has columns (pandoc pads or cuts a row)
            return cells[:ncols] + [''] * (ncols - len(cells))

        j += 1
        rows = []
        while j < n and not is_blank(lines[j]) and '|' in lines[j]:
            row, j = read_row(j)
            cells, _ = split_pipe_row(row)
            rows.append(pad(cells))

        def to_cell(text):
            inlines = parse_inlines(text)
            return [('Plain', inlines)] if inlines else []

        return j, ('Table', [to_cell(c) for c in pad(heads)], [[to_cell(c) for c in r] for r in rows])

    def header(self, level, text):
        """A Header block with pandoc's auto identifier, made unique with a -1, -2... suffix."""
        inlines = parse_inlines(text)
        base = header_ident(inlines)
        ident = base
        if ident in self.used_ids:
            k = self.used_ids[base]
            while True:
                ident = '%s-%d' % (base, k)
                k += 1
                if ident not in self.used_ids:
                    break
            self.used_ids[base] = k
        self.used_ids.setdefault(ident, 1)
        if ident == base:
            self.used_ids[base] = self.used_ids.get(base, 1)
        return ('Header', level, ident, inlines)

    def parse_list(self, lines, i, lm):
        """A bullet or ordered list at lines[i] (pandoc's bulletList, orderedList, listItem and compactify)."""
        kind, delim, _, start = lm
        n = len(lines)
        items = []
        j = i
        while j < n:
            m = list_marker(lines[j])
            if not m or m[0] != kind or (kind == 'bullet' and m[1] != delim) or (kind == 'ordered' and m[1] != delim):
                break
            width = m[2]
            first = lines[j][width:] if len(lines[j]) >= width else ''
            body = [first]
            j += 1
            while j < n:
                ln = lines[j]
                if is_blank(ln):
                    # blank line: the item continues if the next non-blank line is indented
                    k = j
                    while k < n and is_blank(lines[k]):
                        k += 1
                    if k < n and len(expand_tabs(lines[k])) - len(expand_tabs(lines[k]).lstrip(' ')) >= width:
                        body.extend([''] * (k - j))
                        j = k
                        continue
                    break
                exp = expand_tabs(ln)
                ind = len(exp) - len(exp.lstrip(' '))
                if ind < width and list_marker(ln):
                    break
                body.append(exp[min(ind, width):] if ind >= width else exp.lstrip(' '))
                j += 1
            # the blank lines after the item belong to it (pandoc's rawListItem)
            k = j
            while k < n and is_blank(lines[k]):
                k += 1
            body.extend([''] * (k - j))
            nxt = list_marker(lines[k]) if k < n else None
            if k > j and nxt and nxt[0] == kind and nxt[1] == delim:
                j = k
            items.append(body)
        parsed = [self.parse(body, in_list=True) for body in items]
        # pandoc's compactify: the last item's final Para becomes a Plain if it is the only Para
        if parsed and parsed[-1] and parsed[-1][-1][0] == 'Para' \
                and sum(b[0] == 'Para' for bl in parsed for b in bl) == 1:
            parsed[-1][-1] = ('Plain', parsed[-1][-1][1])
        if kind == 'bullet':
            return j, ('BulletList', parsed)
        return j, ('OrderedList', start, delim, parsed)


# ---------------------------------------------------------------------------------------------
# reST writer (pandoc 2.3.1's Text.Pandoc.Writers.RST)


def escape_string(s):
    """Escape reST markup characters in a Str.

    pandoc 2.3.1 escapes \\`*_| only as the first or last character of the Str, which leaves invalid
    or wrong reST. Here a backslash is always escaped (reST would take it as an escape), and `*_|
    inside the Str are escaped next to a character that is not alphanumeric, where reST would read
    them as the start or end of inline markup ("(|x|)", "Exif:*)", "[*10000]",
    "Juan_Gris_-_Portrait"). Between two alphanumerics ("Size*max", "num_cores") they stay.
    """
    out = []
    n = len(s)
    for i, c in enumerate(s):
        at_edge = i == 0 or i == n - 1
        if c == '\\' or (c in '`*_|' and (at_edge or not (s[i - 1].isalnum() and s[i + 1].isalnum()))):
            out.append('\\')
        out.append(c)
    return ''.join(out)


STYLES = ('Emph', 'Strong', 'Strikeout', 'Subscript', 'Superscript')
COMPLEX = STYLES + ('Link', 'Image', 'Code', 'Math')


def ok_after_complex(y):
    """Whether y can follow a complex inline without an escaped space (pandoc's okAfterComplex)."""
    t = y[0]
    if t in ('Space', 'SoftBreak', 'LineBreak'):
        return True
    if t == 'Str' and y[1]:
        c = y[1][0]
        return is_hs_space(c) or c in "-.,:;!?\\/'\")]}>–—"
    return False


def ok_before_complex(x):
    """Whether x can precede a complex inline without an escaped space (pandoc's okBeforeComplex)."""
    t = x[0]
    if t in ('Space', 'SoftBreak', 'LineBreak'):
        return True
    if t == 'Str' and x[1]:
        c = x[1][0]   # (sic: pandoc 2.3.1 looks at the first character)
        return is_hs_space(c) or c in "-:/'\"<([{–—"
    return False


def surround_complex(x, z):
    if x[0] == 'Str' and z[0] == 'Str' and x[1] and z[1]:
        return (x[1][-1], z[1][0]) in (("'", "'"), ('"', '"'), ('<', '>'), ('[', ']'), ('{', '}'))
    return False


def children(x):
    t = x[0]
    if t in STYLES:
        return x[1]
    if t in ('Link', 'Image'):
        return x[1]
    if t == 'Quoted':
        return x[2]
    return None


def set_children(x, ch):
    """A copy of the inline x with the children ch."""
    t = x[0]
    if t in STYLES:
        return (t, ch)
    if t == 'Link':
        return (t, ch, x[2])
    if t == 'Image':
        return (t, ch, x[2], x[3])
    if t == 'Quoted':
        return (t, x[1], ch)
    return x


def strip_space(lst):
    sp = ('Space', 'SoftBreak', 'LineBreak')
    i, j = 0, len(lst)
    while i < j and lst[i][0] in sp:
        i += 1
    while j > i and lst[j - 1][0] in sp:
        j -= 1
    return lst[i:j]


def flatten(outer):
    """Lift inlines nested in a styled inline out of it, as reST can't nest them (pandoc's flatten)."""
    contents = children(outer)
    if not contents:
        return [outer]

    def empty_parent(i):
        return set_children(i, []) if children(i) is not None else i

    def append_to_last(f, to_append):
        if not f:
            return [set_children(outer, to_append)]
        last = f[-1]
        if children(last) is not None and empty_parent(last) == empty_parent(outer):
            return f[:-1] + [set_children(last, children(last) + to_append)]
        return f + [set_children(outer, to_append)]

    f = []
    for i in contents:
        if outer[0] == 'Quoted' or i[0] == 'Quoted':
            f = append_to_last(f, [i])
        elif outer[0] == 'Link' and i[0] == 'Image':
            f = append_to_last(f, [i])
        elif i[0] == 'Link':
            f = f + [i]
        elif outer[0] == 'Emph' and i[0] == 'Strong':
            f = f + [i]
        else:
            ch = children(i)
            f = append_to_last(f, ch if ch is not None else [i])
    return f


def has_contents(x):
    t = x[0]
    if t == 'Str' and x[1] == '':
        return False
    if (t in STYLES or t == 'Quoted') and not children(x):
        return False
    return True


def transform_inlines(lst):
    """Insert escaped spaces around complex inlines and flatten nesting (pandoc's transformInlines)."""
    out = []
    for x in lst:
        for y in flatten(x):
            ch = children(y)
            if ch is not None:
                y = set_children(y, strip_space(ch))
            out.append(y)
    out = [x for x in out if has_contents(x)]
    # insertBS
    res = []
    k = 0
    n = len(out)
    while k < n:
        x = out[k]
        if k + 2 < n and out[k + 1][0] in COMPLEX and surround_complex(x, out[k + 2]):
            res.append(x)
            res.append(out[k + 1])
            k += 2
            continue
        if k + 1 < n:
            y = out[k + 1]
            if x[0] in COMPLEX and not ok_after_complex(y):
                res.append(x)
                res.append(('RawRst', '\\ '))
                k += 1
                continue
            if y[0] in COMPLEX and not ok_before_complex(x):
                res.append(x)
                res.append(('RawRst', '\\ '))
                k += 1
                continue
        res.append(x)
        k += 1
    return res


def walk_transform(lst):
    """walk transformInlines: bottom-up over every inline list."""
    new = []
    for x in lst:
        ch = children(x)
        if ch is not None:
            x = set_children(x, walk_transform(ch))
        new.append(x)
    return transform_inlines(new)


class Writer:
    """reST output, as pandoc 2.3.1's reST writer (Text.Pandoc.Writers.RST) writes it, with --columns=9000."""
    def __init__(self):
        self.images = []   # (label inlines, url, attrs, link target or None)

    def inlines(self, lst):
        text = self.write_inlines(walk_transform(lst))
        # a line break is pandoc's cr: a new line, unless the line is empty (no blank lines)
        if '.. math::' not in text:
            text = re.sub(r' *\n[ \n]*', '\n', text).lstrip('\n')
        else:
            # text that follows display math starts with an escaped space, as in pandoc, so that
            # it is not read as the directive's content
            text = re.sub(MATH_END + r' +(?=[^ \n])', r'\\ ', text).lstrip('\n')
        return text.replace(MATH_END, '')

    def write_inlines(self, lst):
        out = []
        for x in lst:
            out.append(self.inline(x))
        return ''.join(out)

    def inline(self, x):
        """The reST of one inline (pandoc's inlineToRST)."""
        t = x[0]
        if t == 'Str':
            return escape_string(x[1])
        if t == 'Space':
            return ' '
        if t == 'SoftBreak':
            return ' '
        if t == 'LineBreak':
            return '\n'
        if t == 'Emph':
            return '*' + self.write_inlines(x[1]) + '*'
        if t == 'Strong':
            return '**' + self.write_inlines(x[1]) + '**'
        if t == 'Strikeout':
            return '[STRIKEOUT:' + self.write_inlines(x[1]) + ']'
        if t == 'Superscript':
            return ':sup:`' + self.write_inlines(x[1]) + '`'
        if t == 'Subscript':
            return ':sub:`' + self.write_inlines(x[1]) + '`'
        if t == 'Math':
            if x[1] == 'I':
                return ':math:`' + x[2] + '`'
            if '\n' in x[2]:
                return '\n\n.. math::\n\n' + '\n'.join('   ' + line for line in x[2].split('\n')) + '\n\n' + MATH_END
            return '\n\n.. math:: ' + x[2] + '\n\n' + MATH_END
        if t == 'Code':
            s = x[1].strip(' \t\n')
            if '`' in s:
                return ':literal:`' + escape_string(s) + '`'
            return '``' + s + '``'
        if t == 'Quoted':
            q = ('‘', '’') if x[1] == 'S' else ('“', '”')
            return q[0] + self.write_inlines(x[2]) + q[1]
        if t == 'RawRst':
            return x[1]
        if t == 'RawHtml':
            return ''
        if t == 'Link':
            label, src = x[1], x[2]
            if len(label) == 1 and label[0][0] == 'Str':
                s = label[0][1]
                if src == escape_uri(s) or (src.startswith('mailto:') and src == escape_uri('mailto:' + s)):
                    return src[len('mailto:'):] if src.startswith('mailto:') else src
            if len(label) == 1 and label[0][0] == 'Image':
                return '|' + self.register_image(label[0], src) + '|'
            return '`' + self.write_inlines(strip_space(label)) + ' <' + src + '>`__'
        if t == 'Image':
            return '|' + self.register_image(x) + '|'
        return ''

    def register_image(self, img, target=None):
        """Return the substitution label of an image (pandoc's registerImage)."""
        _, alt, src, attrs = img
        for lab, s, a, t in self.images:
            if lab == alt and s == src and a == attrs and t == target:
                return self.inlines(alt)
        if not alt or alt == [('Str', '')]:
            alt = [('Str', 'image%d' % len(self.images))]
        self.images.append((alt, src, attrs, target))
        return self.inlines(alt)

    # -- blocks: each returns a list of lines, with None for a (collapsible) blank line
    def blocks(self, blocks):
        out = []
        for b in blocks:
            out.extend(self.block(b))
        return out

    def block(self, b):
        """The lines of a block (pandoc's blockToRST), None for a blank line."""
        t = b[0]
        if t == 'Plain':
            return [line.rstrip(' ') for line in self.inlines(b[1]).split('\n')]
        if t == 'Para':
            inl = b[1]
            if any(x[0] == 'LineBreak' for x in inl):
                parts, cur = [], []
                for x in inl:
                    if x[0] == 'LineBreak':
                        parts.append(cur)
                        cur = []
                    else:
                        cur.append(x)
                parts.append(cur)
                lines = []
                for p in parts:
                    sub = self.inlines(p).split('\n')
                    lines.append(('| ' + sub[0]).rstrip())
                    lines.extend(('  ' + s).rstrip() for s in sub[1:])
                return lines + [None]
            return [line.rstrip(' ') for line in self.inlines(inl).split('\n')] + [None]
        if t == 'Header':
            _, level, ident, inl = b
            contents = self.inlines(inl)
            lines = []
            base = header_ident(inl)
            if ident and ident != base:
                lines += ['.. _' + ident + ':', None]
            ch = "=-~^'"[level - 1] if level <= 5 else ' '
            return lines + [contents, ch * text_width(contents), None]
        if t == 'RawBlock':
            return [None, '.. raw:: ' + b[1], None] + ['   ' + line if line else '' for line in b[2].split('\n')] + [None]
        if t == 'CodeBlock':
            lang = b[1]
            head = '.. code:: ' + lang if lang else '::'
            return [head, None] + [('   ' + line) if line.strip(' ') else CODE_BLANK for line in b[2].split('\n')] + [None]
        if t == 'Table':
            return self.grid_table(b[1], b[2]) + [None]
        if t == 'HorizontalRule':
            return [None, '--------------', None]
        if t == 'BulletList':
            items = [self.list_item('-  ', 3, item) for item in b[1]]
            return [None] + chomp(sum(items, [])) + [None]
        if t == 'OrderedList':
            _, start, delim, items = b
            markers = ['%d%s' % (start + k, delim) for k in range(len(items))]
            ml = max(len(m) for m in markers)
            markers = [m.ljust(ml) for m in markers]
            res = [self.list_item(m + ' ', len(m) + 1, item) for m, item in zip(markers, items)]
            return [None] + chomp(sum(res, [])) + [None]
        raise ValueError(t)

    def list_item(self, marker, ind, item):
        """The lines of a list item: the marker, then its blocks indented by ind (pandoc's hang)."""
        lines = self.blocks(item)
        lines = collapse(lines)
        out = []
        for k, line in enumerate(lines):
            if k == 0:
                out.append((marker + (line or '')).rstrip() if line is not None else marker.rstrip())
            elif line is None:
                out.append(None)
            else:
                out.append((' ' * ind + line) if line else '')
        return out

    def cell_lines(self, cell):
        lines = chomp(self.blocks(cell))
        lines = [line for line in collapse(lines)]
        return [('' if line is None else line) for line in lines]

    def grid_table(self, headers, rows):
        """A grid table (pandoc's gridTable): columns as wide as their widest line, one line per line break."""
        raw_headers = [self.cell_lines(c) for c in headers]
        raw_rows = [[chomp_lines(self.cell_lines(c)) for c in r] for r in rows]
        ncols = max([len(raw_headers)] + [len(r) for r in raw_rows])
        widths = []
        for k in range(ncols):
            w = 0
            for r in [raw_headers] + raw_rows:
                if k < len(r):
                    for line in r[k]:
                        w = max(w, text_width(line))
            widths.append(w)

        def make_row(cells):
            cells = list(zip(widths, cells))
            h = max([1] + [len(c) for _, c in cells])
            out = []
            for li in range(h):
                parts = []
                for w, c in cells:
                    cell_line = c[li] if li < len(c) else ''
                    parts.append(cell_line + ' ' * (w - text_width(cell_line)))
                line = '| ' + ' | '.join(parts) + ' |'
                out.append(line)
            return out

        def border(ch):
            return '+' + ch + (ch + '+' + ch).join(ch * w for w in widths) + ch + '+'

        out = [border('-')]
        if not all(len(c) == 0 for c in headers):
            out += make_row(raw_headers)
            out.append(border('='))
        for k, r in enumerate(raw_rows):
            if k > 0:
                out.append(border('-'))
            out += make_row(r)
        out.append(border('-'))
        return out

    def document(self, blocks):
        """The whole page (pandoc's writeRST): the blocks, then the image substitutions."""
        body = collapse(self.blocks(blocks))
        pics = []
        for lab, src, attrs, target in self.images:
            pics.append('.. |' + self.inlines(lab) + '| image:: ' + src)
            w = attrs.get('width') if attrs else None
            if w:
                pics.append('   :width: ' + show_dim(w))
            h = attrs.get('height') if attrs else None
            if h and not h.endswith('%'):
                pics.append('   :height: ' + show_dim(h))
            if target is not None:
                pics.append('   :target: ' + target)
        lines = body
        if pics:
            lines = chomp(lines) + [None] + pics
        lines = collapse(lines)
        # strip leading blank lines
        while lines and lines[0] is None:
            lines.pop(0)
        while lines and lines[-1] is None:
            lines.pop()
        return '\n'.join('' if line is None else line.rstrip(' ').replace(CODE_BLANK, '') for line in lines) + '\n'


def show_dim(v):
    """An image dimension as pandoc's showInPixel/showFl writes it (10% gives 10.0%)."""
    m = re.match(r'^([0-9.]+)(%|px|cm|mm|in|inch|em)?$', v)
    if not m:
        return v
    num = float(m.group(1))
    unit = m.group(2) or 'px'
    if unit == 'inch':
        unit = 'in'
    s = repr(num)
    if unit == 'px' and num == int(num):
        s = str(int(num))
    return s + unit


def text_width(s):
    w = 0
    for c in s:
        if unicodedata.combining(c):
            continue
        w += 2 if unicodedata.east_asian_width(c) in ('W', 'F') else 1
    return w


def chomp(lines):
    lines = list(lines)
    while lines and (lines[-1] is None):
        lines.pop()
    return lines


def chomp_lines(lines):
    lines = list(lines)
    while lines and lines[-1].strip(' ') == '':
        lines.pop()
    return lines


def collapse(lines):
    """Merge consecutive blank lines (None) into one."""
    out = []
    for line in lines:
        if line is None and out and out[-1] is None:
            continue
        out.append(line)
    return out


def convert(md):
    md = md.replace('\r\n', '\n').replace('\r', '\n')
    lines = md.split('\n') + ['', '']  # pandoc reads the input with "\n\n" appended
    blocks = BlockParser().parse(lines)
    return Writer().document(blocks)


def main(argv):
    if len(argv) != 3:
        sys.stderr.write(__doc__)
        return 2
    with open(argv[1], encoding='utf-8') as f:
        md = f.read()
    rst = convert(md)
    with open(argv[2], 'w', encoding='utf-8', newline='\n') as f:
        f.write(rst)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
