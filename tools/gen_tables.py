#!/usr/bin/env python3
"""Generate the embedded game tables (src/game/tables/*.hpp, docs/TABLE_MAP.md) from pre2_recon.

    python tools/gen_tables.py [--recon DIR]          write the generated files
    python tools/gen_tables.py [--recon DIR] --check  re-derive everything, verify it against the
                                                      image and fail if a committed file differs

The table list is declarative (tools/tables_spec.py). Inputs, all read-only: the rebuilt original
executable (build/asm/PRE2.EXE, loaded with recon tools/image.py), the generated label offsets
(c/pre2_sym.h), the sources (src/*.ASM, for the reader scan) and the specification
(docs/specification/game-state.md section 8 inventory, proximity-trap-residue.md section 7.3).
Standard library only. Output is deterministic.
"""
import argparse
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import tables_spec as S  # noqa: E402

OUT_DIR = os.path.join(ROOT, 'src', 'game', 'tables')
MAP_PATH = os.path.join(ROOT, 'docs', 'TABLE_MAP.md')

DATA_BASE = 0x9FF0      # image offset of DATA:0000
CODE_BASE = 0x0200      # image offset of CODE:0000
DATA_END = 0xB1BC       # first offset past the DATA image


class GenError(Exception):
    pass


def need(cond, msg):
    if not cond:
        raise GenError(msg)


# ---- inputs -----------------------------------------------------------------------------------

class Recon:
    def __init__(self, path):
        self.path = os.path.abspath(path)
        sys.path.insert(0, os.path.join(self.path, 'tools'))
        from image import mz  # recon's loader (standard library)
        exe = os.path.join(self.path, 'build', 'asm', 'PRE2.EXE')
        need(os.path.exists(exe), 'missing %s (build the reconstruction first)' % exe)
        _, self.image, _, _ = mz(open(exe, 'rb').read())
        self.sym = {'DS': {}, 'CS': {}}
        for line in open(os.path.join(self.path, 'c', 'pre2_sym.h'), encoding='latin-1'):
            m = re.match(r'#define (CS|DS)_(\w+) 0x([0-9A-Fa-f]+)u', line)
            if m:
                self.sym[m.group(1)][m.group(2)] = int(m.group(3), 16)
        need(self.dw(self.sym['DS']['RandomSeed']) == 0x1234, 'image check failed: ds:28C1 != 1234h')
        self.cs_names = {}
        for name, off in sorted(self.sym['CS'].items(), key=lambda kv: (kv[1], kv[0].startswith('loc_'), kv[0])):
            if not name.startswith('loc_'):
                self.cs_names.setdefault(off, name)
        self.asm = self._scan_asm()

    # DATA / CODE bytes
    def db(self, off):
        need(0 <= off < DATA_END, 'ds:%04X outside the DATA image' % off)
        return self.image[DATA_BASE + off]

    def dw(self, off):
        return self.db(off) | self.db(off + 1) << 8

    def dbytes(self, off, n):
        return bytes(self.db(off + i) for i in range(n))

    def cb(self, off):
        return self.image[CODE_BASE + off]

    def cw(self, off):
        return self.cb(off) | self.cb(off + 1) << 8

    def text(self, rel):
        return open(os.path.join(self.path, rel), encoding='utf-8', errors='replace').read()

    def commit(self):
        try:
            return subprocess.check_output(['git', '-C', self.path, 'rev-parse', 'HEAD'],
                                           stderr=subprocess.DEVNULL).decode().strip()
        except (OSError, subprocess.CalledProcessError):
            return None

    def _scan_asm(self):
        """Code lines of the four modules: (routine, operand text, hex immediates)."""
        out = []
        for mod in ('MODULE1.ASM', 'MODULE2.ASM', 'MODULE3.ASM', 'MODULE4.ASM'):
            lines = self.text(os.path.join('src', mod)).splitlines()
            routine = None
            for n, line in enumerate(lines, 1):
                if mod == 'MODULE1.ASM' and re.match(r'^DATA segment', line):
                    break
                m = re.match(r'^([A-Za-z_]\w*):', line)
                if m and not m.group(1).startswith('loc_'):
                    routine = m.group(1)
                code = line.split(';')[0]
                if not code.strip() or code[:1] not in (' ', '\t'):
                    continue
                imms = set()
                for sign, tok in re.findall(r'([-+]?)\s*\b([0-9][0-9A-Fa-f]*)h\b', code):
                    v = int(tok, 16)
                    if sign == '-':
                        imms.add((0x10000 - v) & 0xFFFF)
                    imms.add(v)
                out.append((routine, code, imms))
        return out

    def readers_of(self, labels=(), lo=None, hi=None):
        found = set()
        pats = [re.compile(r'\b%s\b' % re.escape(l)) for l in labels]
        for routine, code, imms in self.asm:
            if routine is None:
                continue
            if any(p.search(code) for p in pats):
                found.add(routine)
            elif lo is not None and any(lo <= v < hi for v in imms):
                found.add(routine)
        return found


# ---- formatting helpers ------------------------------------------------------------------------

SIZES = {'u8': 1, 'i8': 1, 'u16': 2, 'i16': 2, 'char': 1}


def fmt_num(v, t):
    if t == 'u8':
        return '0x%02X' % v
    if t == 'u16':
        return '0x%04X' % v
    if t == 'i8':
        return str(v - 256 if v >= 128 else v)
    if t == 'i16':
        return str(v - 65536 if v >= 32768 else v)
    if t == 'char':
        return fmt_char(v)
    raise GenError('type ' + t)


def fmt_char(v):
    c = chr(v)
    if c == "'":
        return "'\\''"
    if c == '\\':
        return "'\\\\'"
    if 32 <= v < 127:
        return "'%s'" % c
    return "'\\x%02X'" % v


def fmt_str(bs):
    out = []
    for b in bs:
        if b == 0x22:
            out.append('\\"')
        elif b == 0x5C:
            out.append('\\\\')
        elif 32 <= b < 127:
            out.append(chr(b))
        else:
            out.append('\\x%02X' % b)
    return '"%s"' % ''.join(out)


def read_elem(rc, off, t, seg='ds'):
    if seg == 'cs':
        return rc.cb(off) if SIZES[t] == 1 else rc.cw(off)
    return rc.db(off) if SIZES[t] == 1 else rc.dw(off)


def per_line(t):
    return {'u8': 16, 'i8': 16, 'char': 16, 'u16': 8, 'i16': 10}.get(t, 4)


def wrap_items(items, n, indent='    '):
    lines = []
    for i in range(0, len(items), n):
        lines.append(indent + ', '.join(items[i:i + n]) + ',')
    return lines


def comment_block(text, width=100):
    words = text.split()
    lines, cur = [], '//'
    for w in words:
        if len(cur) + 1 + len(w) > width and cur != '//':
            lines.append(cur)
            cur = '//'
        cur += ' ' + w
    if cur != '//':
        lines.append(cur)
    return lines


def ident_ok(name):
    return re.match(r'^[A-Za-z_]\w*$', name) is not None


def tname(t):
    return {'char': 'char'}.get(t, t)


# ---- generation context ------------------------------------------------------------------------

class Gen:
    def __init__(self, rc):
        self.rc = rc
        self.out = {h: [] for h in S.HEADERS}           # header -> list of text blocks
        self.needs_sv = set()                            # headers that use std::string_view
        self.rows = []                                   # TABLE_MAP rows of emitted constants
        self.unlabeled = []                              # TABLE_MAP: unlabeled regions
        self.quirks = []                                 # TABLE_MAP: quirk reads
        self.heap_info = {}                              # heap name -> dict
        self.structs_done = set()
        self.enum_members = {e: [] for e in S.ENUMS}     # enum -> [(name, comment)]
        self.enum_tables = []                            # deferred handler tables
        self.covered = {}                                # label -> constant name
        self.verified = 0

    def emit(self, header, text):
        self.out[header].append(text)

    def struct(self, name):
        if name in self.structs_done:
            return
        self.structs_done.add(name)
        header, doc, fields = S.STRUCTS[name]
        lines = comment_block(doc) + ['struct %s {' % name]
        for t, f, d in fields:
            lines.append('    %s %s;%s' % (t, f, ('  // ' + d) if d else ''))
        lines.append('};')
        self.emit(header, '\n'.join(lines))

    def cover(self, labels, const):
        for l in labels:
            need(l in self.rc.sym['DS'] or l in self.rc.sym['CS'], 'unknown label ' + l)
            self.covered[l] = const

    def readers(self, spec, lo=None, hi=None, labels=None):
        labels = spec.get('labels', []) if labels is None else labels
        found = self.rc.readers_of(labels, lo, hi)
        for r in spec.get('readers', []):
            need(r in self.rc.sym['CS'], '%s: reader %s is not a code label' % (spec['name'], r))
            found.add(r)
        extra = S.EXTRA_READERS.get(spec['name'], [])
        return sorted(found) + [e for e in extra if e.split(' ')[0] not in found]

    def row(self, labels, where, size, const, etype, readers, notes=''):
        self.rows.append((labels, where, size, const, etype, readers, notes))

    def heap_ref(self, heap, ptr, what):
        h = self.heap_info[heap]
        need(h['lo'] <= ptr < h['hi'], '%s: pointer %04X outside %s' % (what, ptr, heap))
        d = ptr - h['lo']
        need(d % h['unit'] == 0, '%s: pointer %04X not on a %s boundary' % (what, ptr, heap))
        return d // h['unit']


# ---- kinds ---------------------------------------------------------------------------------------

def where_of(spec):
    if spec.get('seg') == 'cs':
        return 'cs:%04X' % spec['cs']
    return 'ds:%04X' % spec['ds']


def check_label_offset(g, spec):
    labels = spec.get('labels', [])
    if not labels:
        return
    seg = 'CS' if spec.get('seg') == 'cs' else 'DS'
    off = spec['cs'] if seg == 'CS' else spec.get('ds')
    if isinstance(off, int):
        need(g.rc.sym[seg][labels[0]] == off, '%s: %s is %04X in pre2_sym.h, spec says %04X'
             % (spec['name'], labels[0], g.rc.sym[seg][labels[0]], off))


def k_array(g, spec):
    check_label_offset(g, spec)
    t, n = spec['elem'], spec['count']
    seg = spec.get('seg', 'ds')
    base = spec['cs'] if seg == 'cs' else spec['ds']
    vals = [read_elem(g.rc, base + i * SIZES[t], t, seg) for i in range(n)]
    size = n * SIZES[t]
    lab = spec['labels'][0] if spec['labels'] else '(no label)'
    head = '// %s (%s, %d x %s): %s' % (lab, where_of(spec), n, t, spec['doc'])
    lines = comment_block(head[3:])
    if spec['name'] == 'kBitReverseTable':
        need(vals == [int('{:08b}'.format(i)[::-1], 2) for i in range(256)], 'BitReverseTable is not reverse8')
    lines.append('inline constexpr std::array<%s, %d> %s = {' % (tname(t), n, spec['name']))
    lines += wrap_items([fmt_num(v, t) for v in vals], per_line(t))
    lines.append('};')
    g.emit(spec['header'], '\n'.join(lines))
    g.cover(spec['labels'], spec['name'])
    g.row(spec['labels'], where_of(spec), size, spec['name'], 'std::array<%s, %d>' % (tname(t), n),
          g.readers(spec, base, base + size) if seg == 'ds' else g.readers(spec), spec.get('notes', ''))
    if not spec['labels']:
        g.unlabeled.append((where_of(spec), size, spec['name'], spec.get('notes', spec['doc'])))


def k_rgb(g, spec):
    check_label_offset(g, spec)
    n, blocks = spec['count'], spec.get('blocks')
    nb = blocks or 1
    base = spec['ds']
    raw = g.rc.dbytes(base, 3 * n * nb)
    need(all(b < 0x40 for b in raw), '%s: DAC component above 3Fh' % spec['name'])
    trip = ['{0x%02X, 0x%02X, 0x%02X}' % tuple(raw[i:i + 3]) for i in range(0, len(raw), 3)]
    lab = spec['labels'][0]
    if blocks:
        lines = comment_block('%s (ds:%04X, %d x %d x Rgb6): %s' % (lab, base, blocks, n, spec['doc']))
        lines.append('inline constexpr std::array<std::array<Rgb6, %d>, %d> %s = {{' % (n, blocks, spec['name']))
        for b in range(blocks):
            lines.append('    {{  // block %d, ds:%04X' % (b, base + 48 * b))
            lines += wrap_items(trip[b * n:(b + 1) * n], 4, '        ')
            lines.append('    }},')
        lines.append('}};')
        etype = 'std::array<std::array<Rgb6, %d>, %d>' % (n, blocks)
    else:
        lines = comment_block('%s (ds:%04X, %d x Rgb6): %s' % (lab, base, n, spec['doc']))
        lines.append('inline constexpr std::array<Rgb6, %d> %s = {{' % (n, spec['name']))
        lines += wrap_items(trip, 4)
        lines.append('}};')
        etype = 'std::array<Rgb6, %d>' % n
    g.emit(spec['header'], '\n'.join(lines))
    g.cover(spec['labels'], spec['name'])
    g.row(spec['labels'], 'ds:%04X' % base, len(raw), spec['name'], etype,
          g.readers(spec, base, base + len(raw)), spec.get('notes', ''))


def k_handlers(g, spec):
    check_label_offset(g, spec)
    seg = spec.get('seg', 'ds')
    base = spec['cs'] if seg == 'cs' else spec['ds']
    enum = spec['enum']
    overrides = spec.get('overrides', {})
    members = []
    for i in range(spec['count']):
        w = g.rc.cw(base + 2 * i) if seg == 'cs' else g.rc.dw(base + 2 * i)
        if i in overrides:
            name, why = overrides[i]
            need(w not in g.rc.cs_names or name == 'BareReturn',
                 '%s[%d]: override on a real routine' % (spec['name'], i))
            if name.startswith('Invalid_'):
                need(name == 'Invalid_%04X' % w, '%s[%d]: data word %04X' % (spec['name'], i, w))
            if name == 'BareReturn':
                need(w == 0x454C, '%s[%d]: expected the text word 454Ch' % (spec['name'], i))
            members.append((name, why))
        else:
            need(w in g.rc.cs_names, '%s[%d]: code offset %04X has no label' % (spec['name'], i, w))
            label = g.rc.cs_names[w]
            need(label in S.HANDLER_NAMES, '%s[%d]: no enumerator name for %s (tables_spec.HANDLER_NAMES)'
                 % (spec['name'], i, label))
            members.append((S.HANDLER_NAMES[label], 'Original: ' + label))
    for name, why in members:
        if name not in [m for m, _ in g.enum_members[enum]]:
            g.enum_members[enum].append((name, why))
    n = spec['count']
    lab = spec['labels'][0]
    lines = comment_block('%s (%s, %d x code offset -> %s): %s' % (lab, where_of(spec), n, enum, spec['doc']))
    lines.append('inline constexpr std::array<%s, %d> %s = {' % (enum, n, spec['name']))
    for i, (name, _) in enumerate(members):
        lines.append('    %s::%s,  // %d' % (enum, name, i))
    lines.append('};')
    g.enum_tables.append((spec['header'], '\n'.join(lines)))
    g.cover(spec['labels'], spec['name'])
    g.row(spec['labels'], where_of(spec), 2 * n, spec['name'], 'std::array<%s, %d>' % (enum, n),
          g.readers(spec), spec.get('notes', ''))


def register_heap(g, name, lo, hi, unit, elem, ref, doc):
    g.heap_info[name] = dict(lo=lo, hi=hi, unit=1 if unit == 'byte' else 2, elem=elem, ref=ref, doc=doc)


def check_heap_jumps(g, name, vals, unit):
    """Every jump in a heap must land inside it (and on a word boundary for word heaps)."""
    if unit == 'word':
        for i, w in enumerate(vals):
            if w >= 0x8000:
                d = w - 0x10000
                need(d % 2 == 0, '%s[%d]: odd jump %d' % (name, i, d))
                need(0 <= i + d // 2 < len(vals), '%s[%d]: jump %d leaves the heap' % (name, i, d))
    else:
        for i, b in enumerate(vals):
            if b >= 0x80 and not (name == 'kLevel9Scripts' and b >= 0xFD):
                d = b - 0x100
                need(0 <= i + d < len(vals), '%s[%d]: jump %d leaves the heap' % (name, i, d))


def k_heap(g, spec):
    name = spec['name']
    lo, hi, unit, elem, ref, doc = S.HEAPS[name]
    if spec['labels']:
        need(g.rc.sym['DS'][spec['labels'][0]] in (lo, ) or lo < g.rc.sym['DS'][spec['labels'][0]] < hi,
             '%s: label outside the heap' % name)
    us = 1 if unit == 'byte' else 2
    need((hi - lo) % us == 0, name + ': odd size')
    vals = [read_elem(g.rc, lo + i * us, elem) for i in range((hi - lo) // us)]
    if spec.get('jumps', True):
        check_heap_jumps(g, name, vals, unit)
    register_heap(g, name, lo, hi, unit, elem, ref, doc)
    labs = spec['labels'] or ['(no label)']
    lines = comment_block('%s (ds:%04X..%04X, %d x %s): %s. Script heap: references are %s; an original pointer p maps to (p - %04Xh)%s.'
                          % (labs[0], lo, hi - 1, len(vals), elem, doc, ref,
                             lo, '' if unit == 'byte' else ' / 2'))
    lines.append('inline constexpr std::array<%s, %d> %s = {' % (elem, len(vals), name))
    lines += wrap_items([fmt_num(v, elem) for v in vals], per_line(elem))
    lines.append('};')
    for cname, addr, edoc in spec.get('entries', []):
        idx = g.heap_ref(name, addr, cname)
        lines.append('inline constexpr %s %s{0x%04X};  // ds:%04X: %s' % (ref, cname, idx, addr, edoc))
    g.emit(spec['header'], '\n'.join(lines))
    g.cover(spec['labels'], name)
    g.row(spec['labels'], 'ds:%04X..%04X' % (lo, hi - 1), hi - lo, name,
          'std::array<%s, %d> (heap, %s)' % (elem, len(vals), ref),
          g.readers(spec, lo, hi), spec.get('notes', ''))
    if not spec['labels']:
        g.unlabeled.append(('ds:%04X..%04X' % (lo, hi - 1), hi - lo, name, spec.get('notes', doc)))
    # every immediate the code uses inside the heap must be a named entry
    named = {a for _, a, _ in spec.get('entries', [])} | set(spec.get('not_pointers', {}))
    for routine, code, imms in g.rc.asm:
        for v in imms:
            if lo <= v < hi and v not in named:
                raise GenError('%s: code immediate %04X in %s has no named entry' % (name, v, routine))


def k_refarray(g, spec):
    check_label_offset(g, spec)
    base, n = spec['ds'], spec['count']
    ptrs = [g.rc.dw(base + 2 * i) for i in range(n)]
    lab = spec['labels'][0]
    if 'block' in spec:
        bbase, bsize, bcount, target = spec['block']
        idx = []
        for i, p in enumerate(ptrs):
            need((p - bbase) % bsize == 0 and 0 <= (p - bbase) // bsize < bcount, '%s[%d]: %04X' % (spec['name'], i, p))
            idx.append((p - bbase) // bsize)
        lines = comment_block('%s (ds:%04X, %d x pointer -> u8 block index of %s): %s; block = (p - %04Xh) / %d'
                              % (lab, base, n, target, spec['doc'], bbase, bsize))
        lines.append('inline constexpr std::array<u8, %d> %s = {' % (n, spec['name']))
        lines += wrap_items(['%d' % v for v in idx], 16)
        lines.append('};')
        etype = 'std::array<u8, %d>' % n
    else:
        heap = spec['heap']
        ref = g.heap_info[heap]['ref']
        items = []
        null = spec.get('null')
        for i, p in enumerate(ptrs):
            if null is not None and p == null:
                items.append(spec['null_name'])
            else:
                items.append('%s{0x%04X}' % (ref, g.heap_ref(heap, p, '%s[%d]' % (spec['name'], i))))
        lines = comment_block('%s (ds:%04X, %d x pointer -> %s into %s): %s'
                              % (lab, base, n, ref, heap, spec['doc']))
        if null is not None:
            lines.append('inline constexpr %s %s{0xFFFF};  // the image word %04Xh (no script)' % (ref, spec['null_name'], null))
        lines.append('inline constexpr std::array<%s, %d> %s = {' % (ref, n, spec['name']))
        lines += wrap_items(items, 4)
        lines.append('};')
        etype = 'std::array<%s, %d>' % (ref, n)
    g.emit(spec['header'], '\n'.join(lines))
    g.cover(spec['labels'], spec['name'])
    g.row(spec['labels'], 'ds:%04X' % base, 2 * n, spec['name'], etype,
          g.readers(spec, base, base + 2 * n), spec.get('notes', ''))


def read_cstr(rc, off, term):
    bs = bytearray()
    t = ord(term) if isinstance(term, str) else term
    while True:
        b = rc.db(off + len(bs))
        if b == t:
            return bytes(bs)
        need(len(bs) < 200, 'unterminated string at ds:%04X' % off)
        bs.append(b)


def k_string(g, spec):
    check_label_offset(g, spec)
    off = spec['ds']
    if 'length' in spec:
        bs = g.rc.dbytes(off, spec['length'])
        desc = '%d chars' % len(bs)
    else:
        bs = read_cstr(g.rc, off, spec['term'])
        desc = "%s-terminated" % ('NUL' if spec['term'] == 0 else "'%s'" % spec['term'])
    lab = spec['labels'][0] if spec['labels'] else '(no label)'
    lines = comment_block('%s (ds:%04X, %s): %s' % (lab, off, desc, spec['doc']))
    lines.append('inline constexpr std::string_view %s = %s;' % (spec['name'], fmt_str(bs)))
    g.needs_sv.add(spec['header'])
    g.emit(spec['header'], '\n'.join(lines))
    g.cover(spec['labels'], spec['name'])
    size = len(bs) + (0 if 'length' in spec else 1)
    g.row(spec['labels'], 'ds:%04X' % off, size, spec['name'], 'std::string_view', g.readers(spec, off, off + size),
          spec.get('notes', ''))
    if not spec['labels']:
        g.unlabeled.append(('ds:%04X' % off, size, spec['name'], spec.get('notes', spec['doc'])))


def resource_name_offsets(rc):
    """ResourceNameAt: 18 NUL-terminated names from ds:09E0 (system.c RESOURCE_NAMES)."""
    offs, off = [], 0x09E0
    for _ in range(18):
        offs.append(off)
        off += len(read_cstr(rc, off, 0)) + 1
    need(off == rc.sym['DS']['ResourceSlotList'], 'resource names do not end at ResourceSlotList')
    return offs


def k_strings(g, spec):
    offs = resource_name_offsets(g.rc) if spec['ds'] == 'resource_names' else spec['ds']
    strs = [read_cstr(g.rc, o, 0) for o in offs]
    n = len(strs)
    lines = comment_block('(ds:%04X.., %d NUL-terminated strings): %s' % (offs[0], n, spec['doc']))
    lines.append('inline constexpr std::array<std::string_view, %d> %s = {' % (n, spec['name']))
    for o, s in zip(offs, strs):
        lines.append('    %s,  // ds:%04X' % (fmt_str(s), o))
    lines.append('};')
    g.needs_sv.add(spec['header'])
    g.emit(spec['header'], '\n'.join(lines))
    size = offs[-1] + len(strs[-1]) + 1 - offs[0]
    g.row([], 'ds:%04X..%04X' % (offs[0], offs[0] + size - 1), size, spec['name'],
          'std::array<std::string_view, %d>' % n, g.readers(spec, offs[0], offs[0] + size), spec.get('notes', ''))
    g.unlabeled.append(('ds:%04X..%04X' % (offs[0], offs[0] + size - 1), size, spec['name'], spec['doc']))


def field_value(rc, off, t):
    if t in ('u8', 'i8'):
        return rc.db(off), 1
    return rc.dw(off), 2


def fmt_record(rc, struct, off):
    _, _, fields = S.STRUCTS[struct]
    parts = []
    for t, _, _ in fields:
        v, n = field_value(rc, off, t)
        parts.append(fmt_num(v, t))
        off += n
    return '{%s}' % ', '.join(parts), off


def struct_size(struct):
    return sum(SIZES[t] for t, _, _ in S.STRUCTS[struct][2])


def k_records(g, spec):
    check_label_offset(g, spec)
    st = spec['struct']
    g.struct(st)
    base, n, inner = spec['ds'], spec['count'], spec.get('inner')
    ssz = struct_size(st)
    off = base
    recs = []
    for _ in range(n * (inner or 1)):
        r, off = fmt_record(g.rc, st, off)
        recs.append(r)
    lab = spec['labels'][0] if spec['labels'] else '(no label)'
    if inner:
        lines = comment_block('%s (ds:%04X, %d x %d x %s): %s' % (lab, base, n, inner, st, spec['doc']))
        lines.append('inline constexpr std::array<std::array<%s, %d>, %d> %s = {{' % (st, inner, n, spec['name']))
        for i in range(n):
            lines.append('    {{%s}},' % ', '.join(recs[i * inner:(i + 1) * inner]))
        lines.append('}};')
        etype = 'std::array<std::array<%s, %d>, %d>' % (st, inner, n)
    else:
        lines = comment_block('%s (ds:%04X, %d x %s): %s' % (lab, base, n, st, spec['doc']))
        lines.append('inline constexpr std::array<%s, %d> %s = {{' % (st, n, spec['name']))
        lines += wrap_items(recs, 2 if ssz <= 6 else 1)
        lines.append('}};')
        etype = 'std::array<%s, %d>' % (st, n)
    for cname, t, v, d in spec.get('extra', []):
        lines.append('inline constexpr %s %s = %s;  // %s' % (t, cname, fmt_num(v, t), d))
        if cname == 'kTransformFrameRemapEnd':
            need(g.rc.dw(off) == v, 'ChildFrameRemapTable terminator')
    if spec['name'] == 'kGliderPoseTable':
        need(g.rc.dw(off) == 0, 'AltPoseTable terminator key')
        lines.append('inline constexpr u16 kGliderPoseTableEnd = 0x0000;  // ds:%04X: the key word that ends the search' % off)
    g.emit(spec['header'], '\n'.join(lines))
    g.cover(spec['labels'], spec['name'])
    size = ssz * n * (inner or 1)
    g.row(spec['labels'], 'ds:%04X' % base, size, spec['name'], etype, g.readers(spec, base, base + size),
          spec.get('notes', ''))
    if not spec['labels']:
        g.unlabeled.append(('ds:%04X' % base, size, spec['name'], spec.get('notes', spec['doc'])))


# ---- custom builders ---------------------------------------------------------------------------

def b_idle_windows(g, spec):
    g.struct('IdleFidgetWindow')
    off, wins = 0x79E0, []
    while g.rc.dw(off) <= 0x1FF:
        wins.append((g.rc.dw(off), g.rc.dw(off + 2)))
        off += 4
    need(off == g.rc.sym['DS']['ProjectileKindHandlers'], 'idle windows end at ProjectileKindHandlers')
    lines = comment_block(
        '(ds:79E0, %d x IdleFidgetWindow): UpdatePlayerStateIdle searches k = SlowTickCount & 1FFh: k < start -> '
        'standing frame, k < end -> idle fidget animation 11h, else the next window. quirk: the windows are the last six '
        'words of the JumpArcVelTable label, and the search ends on the next pair, ProjectileKindHandlers, whose first '
        'word (a code offset above 1FFh) every key is below: after the last window the result is the standing frame '
        '(timing.md 7, player.md 3).' % len(wins))
    lines.append('inline constexpr std::array<IdleFidgetWindow, %d> kIdleFidgetWindows = {{' % len(wins))
    lines += wrap_items(['{0x%04X, 0x%04X}' % w for w in wins], 3)
    lines.append('}};')
    g.emit('player', '\n'.join(lines))
    g.row([], 'ds:79E0', 4 * len(wins), 'kIdleFidgetWindows', 'std::array<IdleFidgetWindow, %d>' % len(wins),
          g.readers(spec, 0x79E0, 0x79EC), 'inside the JumpArcVelTable label (words 9..14)')
    g.unlabeled.append(('ds:79E0', 4 * len(wins), 'kIdleFidgetWindows', 'idle fidget windows (literal address in UpdatePlayerStateIdle)'))
    g.quirks.append(('kIdleFidgetWindows', 'UpdatePlayerStateIdle reads word pairs from 79E0h (tail of JumpArcVelTable) until a pair whose first word exceeds every key: that pair is ProjectileKindHandlers (code offsets). Emitted as 3 windows; the end of the list is the terminator.', 'timing.md 7; player.md 3'))


def b_weapons(g, spec):
    rc = g.rc
    for s in ('WeaponOverlayRow', 'ProjectileLaunch', 'WeaponRecord'):
        g.struct(s)
    lo, hi = rc.sym['DS']['WeaponOverlayRows'], rc.sym['DS']['WeaponOverlayTable']
    need(rc.sym['DS']['WeaponRecoveryTime'] == hi + 2 and rc.sym['DS']['WeaponFlags'] == hi + 4, 'weapon record layout')
    rows, weapons, launches, scripts = [], [], [], []
    expect = lo
    for w in range(4):
        rec = hi + 5 * w
        ptr, rec_t, power, flags = rc.dw(rec), rc.db(rec + 2), rc.db(rec + 3), rc.db(rec + 4)
        need(ptr == expect, 'weapon %d overlay table at %04X, expected %04X' % (w, ptr, expect))
        first = len(rows)
        off = ptr
        while rc.dw(off) != 0x55AA:
            rows.append((rc.dw(off), rc.dw(off + 2), rc.dw(off + 4), rc.dw(off + 6)))
            off += 8
        off += 2
        launch = 0xFF
        if flags & 1:
            vx, vy = rc.dw(off), rc.dw(off + 2)
            off += 4
            start = len(scripts)
            sw = []
            while True:
                v = rc.dw(off + 2 * len(sw))
                sw.append(v)
                if v >= 0x8000:
                    break
            d = (sw[-1] - 0x10000) // 2
            need(0 <= len(sw) - 1 + d < len(sw), 'weapon %d projectile script jump leaves the script' % w)
            scripts += sw
            off += 2 * len(sw)
            launch = len(launches)
            launches.append((vx, vy, start))
        weapons.append((first, len(rows) - first, rec_t, power, flags, launch))
        expect = off
    need(expect == hi, 'weapon overlay rows do not end at WeaponOverlayTable (%04X)' % expect)
    register_heap(g, 'kProjectileScripts', None, None, 'word', 'u16', 'ProjectileScriptRef', S.HEAPS['kProjectileScripts'][5])
    L = []
    L += comment_block('WeaponOverlayRows (ds:%04X..%04X, %d x WeaponOverlayRow): the overlay rows of the four weapons, '
                       'concatenated (kWeapons gives each weapon\'s range). In the image each weapon\'s rows end with the word '
                       '55AAh, and a throwing weapon follows it with VelX, VelY and its frame script (kProjectileLaunches); '
                       'the attack overlay search (key = frame word & 1FFFh) stops at that word.' % (lo, hi - 1, len(rows)))
    L.append('inline constexpr std::array<WeaponOverlayRow, %d> kWeaponOverlayRows = {{' % len(rows))
    L += wrap_items(['{0x%04X, 0x%04X, %s, %s}' % (a, b, fmt_num(c, 'i16'), fmt_num(d, 'i16')) for a, b, c, d in rows], 2)
    L.append('}};')
    L += comment_block('(extracted from WeaponOverlayRows, %d x u16): the projectile frame scripts. Script heap: references are '
                       'ProjectileScriptRef (word index); a projectile slot\'s script pointer p maps to its script start plus '
                       '(p - original script start) / 2. Each script ends with a negative word, a relative byte jump back '
                       'into the same script (one jump per step, animation.md 5).' % len(scripts))
    L.append('inline constexpr std::array<u16, %d> kProjectileScripts = {' % len(scripts))
    L += wrap_items([fmt_num(v, 'u16') for v in scripts], 8)
    L.append('};')
    L += comment_block('(words after each throwing weapon\'s 55AAh terminator, %d x ProjectileLaunch): VelX, VelY and the '
                       'frame script of the projectile (UpdatePlayerStateAttack reads them at script - 4 and script - 2).' % len(launches))
    L.append('inline constexpr std::array<ProjectileLaunch, %d> kProjectileLaunches = {{' % len(launches))
    L += wrap_items(['{%s, %s, ProjectileScriptRef{0x%04X}}' % (fmt_num(a, 'i16'), fmt_num(b, 'i16'), c) for a, b, c in launches], 1)
    L.append('}};')
    L.append('inline constexpr u8 kNoLaunch = 0xFF;  // WeaponRecord::launch of a melee weapon')
    L += comment_block('WeaponOverlayTable, WeaponRecoveryTime, WeaponPower, WeaponFlags (ds:%04X, 4 x 5 bytes -> WeaponRecord): '
                       'PlayerWeaponType 0..3 -> weapon. The image\'s overlay-table pointer is replaced by the row range.' % hi)
    L.append('inline constexpr std::array<WeaponRecord, 4> kWeapons = {{')
    L += wrap_items(['{%d, %d, %d, 0x%02X, 0x%02X, 0x%02X}' % w for w in weapons], 1)
    L.append('}};')
    g.emit('player', '\n'.join(L))
    g.cover(['WeaponOverlayRows'], 'kWeaponOverlayRows, kProjectileScripts, kProjectileLaunches')
    g.cover(['WeaponOverlayTable', 'WeaponRecoveryTime', 'WeaponPower', 'WeaponFlags'], 'kWeapons')
    rd = g.readers(spec, lo, hi + 20)
    g.row(['WeaponOverlayRows'], 'ds:%04X..%04X' % (lo, hi - 1), hi - lo,
          'kWeaponOverlayRows, kProjectileScripts, kProjectileLaunches', 'WeaponOverlayRow / u16 / ProjectileLaunch arrays', rd,
          'pointer-linked: WeaponOverlayTable pointers -> row ranges; projectile scripts extracted (ProjectileScriptRef)')
    g.row(['WeaponOverlayTable', 'WeaponRecoveryTime', 'WeaponPower', 'WeaponFlags'], 'ds:%04X' % hi, 20, 'kWeapons',
          'std::array<WeaponRecord, 4>', rd, 'overlay pointer 79F0h/7A32h/7A74h/7ABCh -> (first_row, row_count)')


def b_vscroll_window(g, spec):
    rc = g.rc
    lo = rc.sym['DS']['VScrollStepTable']
    hi = rc.sym['DS']['PlayerWeaponType']      # first mutable byte after the step tables
    vals = list(rc.dbytes(lo, hi - lo))
    lines = comment_block(
        '(ds:%04X..%04X, %d x u8): what UpdateVerticalCamera reads for a step-table index past 131. quirk: the index '
        'is the pixel distance with no bound (camera.md 3.5, unresolved R7): the fine table reads window[i], the coarse '
        'table reads window[132 + i]. The window is the constant bytes from VScrollStepTable up to PlayerWeaponType: '
        'the two step tables, JumpArcVelTable (with the idle windows), the two ProjectileKindHandlers code-offset '
        'words, WeaponOverlayRows and the weapon records. Indices beyond it (fine >= %d, coarse >= %d) read game '
        'state and are not modelled by a table.' % (lo, hi - 1, len(vals), len(vals), len(vals) - 132))
    lines.append('inline constexpr std::array<u8, %d> kVScrollStepReadWindow = {' % len(vals))
    lines += wrap_items(['0x%02X' % v for v in vals], 16)
    lines.append('};')
    g.emit('camera', '\n'.join(lines))
    g.row([], 'ds:%04X..%04X' % (lo, hi - 1), len(vals), 'kVScrollStepReadWindow', 'std::array<u8, %d>' % len(vals),
          g.readers(spec), 'quirk read window (R7)')
    g.quirks.append(('kVScrollStepReadWindow', 'UpdateVerticalCamera indexes the step table by the unbounded distance: index >= 132 reads the next table, then JumpArcVelTable, ProjectileKindHandlers and WeaponOverlayRows. Emitted as one explicit window of the %d constant bytes up to PlayerWeaponType.' % len(vals), 'camera.md 3.5; unresolved.md R7'))


def b_frame_metrics(g, spec):
    rc = g.rc
    g.struct('FrameMetrics')
    w0, h0 = rc.sym['DS']['FrameWidths'], rc.sym['DS']['FrameHotX']
    need(rc.sym['DS']['FrameHeights'] == w0 + 1 and rc.sym['DS']['FrameHotY'] == h0 + 1, 'frame table layout')
    n = 0
    while rc.db(w0 + 2 * n) != 0:
        n += 1
    need(rc.dw(w0 + 2 * n) == 0 and rc.dw(h0 + 2 * n) == 0 and h0 == w0 + 2 * n + 2, 'frame table terminators')
    mm = rc.sym['DS']['MapMarkerFrameSize']
    need((mm - w0) % 2 == 0, 'MapMarkerFrameSize alignment')
    marker = (mm - w0) // 2
    recs = []
    for i in range(n):
        wd, ht, hx, hy = rc.db(w0 + 2 * i), rc.db(w0 + 2 * i + 1), rc.db(h0 + 2 * i), rc.db(h0 + 2 * i + 1)
        need(ht != 0, 'frame %d height 0 would stop LoadSpriteSheet early' % i)
        recs.append('{%d, %d, %d, %d}' % (wd, ht, hx, (ht - hy) & 0xFF))
    L = comment_block(
        'FrameWidths, FrameHeights, FrameHotX, FrameHotY (ds:%04X and ds:%04X, %d x FrameMetrics): frame index '
        '(frame word & 1FFFh) -> metrics. Each table ends with a zero word (frame %d), where LoadSpriteSheet and '
        'BuildFrameOffsets stop. hot_y is the value after LoadSpriteSheet\'s one-time transform '
        '(stored value -> height - stored, 8-bit), which runs once at start-up before any reader.' % (w0, h0, n, n))
    L.append('inline constexpr std::array<FrameMetrics, %d> kFrameMetrics = {{' % n)
    L += wrap_items(recs, 6)
    L.append('}};')
    L.append('inline constexpr u16 kFrameCount = %d;  // the zero terminator entry' % n)
    L.append('inline constexpr u16 kMapMarkerFrame = %d;  // MapMarkerFrameSize (ds:%04X) is this frame\'s width/height word' % (marker, mm))
    qa = w0 + 2 * 0x1FFF
    qw, qh = rc.db(qa), rc.db(qa + 1)
    hx_at = h0 + 2 * 0x1FFF
    L += comment_block(
        'quirk: frame word FFFFh masks to index 1FFFh (TestHitboxOverlap on a freed level-5 leaf mirror slot, '
        'bosses.md 3.3). Width and height then read ds:%04X/%04X, the text " EXPERT " of the mode screen. Its hot_x '
        'reads ds:%04X, past the DATA image: the start-up heap begins at ds:B1C0 (NextFreeSegment = DATA + B1Ch), '
        'where ALLFONTS.SQZ is decoded, so it is byte %04Xh of the decoded ALLFONTS.SQZ (asset data, not a table).'
        % (qa, qa + 1, hx_at, hx_at - 0xB1C0))
    L.append('inline constexpr u8 kFrameWidthAtIndex1FFF = 0x%02X;' % qw)
    L.append('inline constexpr u8 kFrameHeightAtIndex1FFF = 0x%02X;' % qh)
    L.append('inline constexpr u16 kFrameHotXAtIndex1FFFFontSheetOffset = 0x%04X;  // byte offset in decoded ALLFONTS.SQZ' % (hx_at - 0xB1C0))
    L.append('inline constexpr u16 kFrameHotYAtIndex1FFFFontSheetOffset = 0x%04X;  // FrameHotY, the next byte (untransformed)' % (hx_at + 1 - 0xB1C0))
    # Frame 1938h: the frame word 3938h of Level5PartAPoses row FEh with the drawn bit cleared.
    f2 = 0x1938
    jt, jt_end = rc.sym['DS']['BossJointTable'], rc.sym['DS']['BossJointTable'] + 46 * 6
    hx2 = h0 + 2 * f2
    need(jt <= hx2 < jt_end and (hx2 - jt) % 6 == 5, 'frame 1938h hot_x is not a BossJointTable dy byte')
    L += comment_block(
        'quirk: frame 1938h (Level5PartAPoses row FEh, slot 107, frame word 3938h with the drawn bit cleared; '
        'bosses.md 3.3). The sprite pass reads its hot_x at ds:%04X = the dy byte of BossJointTable record %d. '
        'The slot stands at X 3534h, right of every view, so its width, height and hot_y are never read.'
        % (hx2, (hx2 - jt) // 6))
    L.append('inline constexpr u16 kFramePoseRowFESlot107 = 0x%04X;' % f2)
    L.append('inline constexpr u8 kFrameHotXAtIndex1938 = 0x%02X;' % rc.db(hx2))
    g.emit('sprites', '\n'.join(L))
    labels = ['FrameWidths', 'FrameHeights', 'FrameHotX', 'FrameHotY', 'MapMarkerFrameSize']
    g.cover(labels, 'kFrameMetrics')
    g.row(labels, 'ds:%04X, ds:%04X' % (w0, h0), 4 * (n + 1), 'kFrameMetrics', 'std::array<FrameMetrics, %d>' % n,
          g.readers(spec), 'two interleaved byte-pair tables merged; FrameHotY emitted as transformed by LoadSpriteSheet; MapMarkerFrameSize = kFrameMetrics[%d]' % marker)
    g.quirks.append(('kFrameWidthAtIndex1FFF, kFrameHeightAtIndex1FFF', 'frame index 1FFFh (frame word FFFFh) reads the frame tables 3FFEh bytes on: width/height from the " EXPERT " text, hot_x from the decoded ALLFONTS.SQZ past the DATA image.', 'bosses.md 3.3 (leaf mirror quirk)'))


def b_boss_ops(g, spec):
    rc = g.rc
    g.struct('BossOp')
    base = rc.sym['DS']['BossOpTable']
    end = rc.sym['DS']['BossJointTable']
    need((end - base) % 20 == 0, 'BossOpTable size')
    n = (end - base) // 20
    p0 = rc.sym['DS']['BossPart0X']
    stride = rc.sym['DS']['BossPart1X'] - p0
    recs = []
    for i in range(n):
        o = base + 20 * i
        fr = [rc.dw(o + 2 * k) for k in range(5)]
        parts = []
        for k in range(5):
            p = rc.dw(o + 10 + 2 * k)
            need((p - p0) % stride == 0 and 0 <= (p - p0) // stride < 5, 'BossOpTable[%d] part pointer %04X' % (i, p))
            parts.append((p - p0) // stride)
        recs.append('{{%s}, {%s}}' % (', '.join('0x%04X' % f for f in fr), ', '.join(str(p) for p in parts)))
    L = comment_block('BossOpTable (ds:%04X, %d x BossOp): boss animation op (script byte & BFh) -> five frame words and the '
                      'part placed in each of render slots 103..107. The image holds pointers to the pose triples '
                      'BossPart0X..BossPart4X (A403h + 6 * part); they are converted to part numbers 0..4. PlaceBossParts '
                      'records the slots of parts 4, 3, 2 (A41Bh, A415h, A40Fh) in BossStrikePartSlot, '
                      'BossGuardPartSlot, BossWeakPartSlot.' % (base, n))
    L.append('inline constexpr std::array<BossOp, %d> kBossOpTable = {{' % n)
    L += wrap_items(recs, 1)
    L.append('}};')
    g.emit('boss', '\n'.join(L))
    g.cover(['BossOpTable'], 'kBossOpTable')
    g.row(['BossOpTable'], 'ds:%04X' % base, 20 * n, 'kBossOpTable', 'std::array<BossOp, %d>' % n,
          g.readers(spec, base, end), 'part pointers (A403h + 6k, state records) -> part index k')


def b_l5_row_ff(g, spec):
    rc = g.rc
    g.struct('TreePose')
    base = rc.sym['DS']['Level5PartAPoses']
    cst = rc.sym['DS']['CodeScanCharTable']
    what = {0xFF: 'After a phase-2 hit at pose 0 Level5PartAPose becomes FFh and UpdateLevel5Sequence reads row FFh '
                  '(8-bit mul: FFh * 0Ch = 0BF4h) from the CodeScanCharTable text: slots 107/106 move off the map '
                  'until the next step wraps the pose (bosses.md 3.3).',
            0xFE: 'A second phase-2 hit on the frame the pose becomes FFh (the parts are still placed from row 0 on '
                  'that frame) takes it to FEh six frames later (FEh * 0Ch = 0BE8h), again in the CodeScanCharTable '
                  'text. Both rows stand off the map, where no weapon reaches the target, so FEh is the lowest pose.'}
    for pose in (0xFF, 0xFE):
        off = (base + ((pose * 0x0C) & 0xFFFF)) & 0xFFFF
        need(cst <= off and off + 12 <= rc.sym['DS']['WorldMapPalette'], 'row %02Xh is not inside CodeScanCharTable' % pose)
        recs = []
        o = off
        for _ in range(2):
            r, o = fmt_record(rc, 'TreePose', o)
            recs.append(r)
        for k in range(2):
            need(rc.dw(off + 6 * k) >= 0x2000, 'row %02Xh slot X is inside a map' % pose)
        name = 'kTreeBranchAPoseRow%02X' % pose
        L = comment_block('(ds:%04X, 2 x TreePose): quirk: Level5PartAPoses row %02Xh. %s' % (off, pose, what[pose]))
        L.append('inline constexpr std::array<TreePose, 2> %s = {{%s}};' % (name, ', '.join(recs)))
        g.emit('boss', '\n'.join(L))
        g.row([], 'ds:%04X' % off, 12, name, 'std::array<TreePose, 2>', g.readers(spec),
              'quirk read of row %02Xh (inside CodeScanCharTable)' % pose)
        g.unlabeled.append(('ds:%04X' % off, 12, name, 'Level5PartAPoses row %02Xh (read past)' % pose))
        g.quirks.append((name, 'Level5PartAPose = %02Xh reads 12 bytes at ds:%04X (CodeScanCharTable).' % (pose, off), 'bosses.md 3.3'))


def b_l9_schedule(g, spec):
    rc = g.rc
    g.struct('Level9ScheduleEntry')
    base = rc.sym['DS']['Level9Schedule']
    need(rc.dw(rc.sym['DS']['Level9ScheduleCursor']) == base, 'Level9ScheduleCursor image value')
    ents, o = [], base
    while rc.dw(o) != 0xFFFF:
        ents.append('{Level9ScriptRef{0x%04X}, %d}' % (g.heap_ref('kLevel9Scripts', rc.dw(o), 'Level9Schedule'), rc.dw(o + 2)))
        o += 4
    wrap = rc.dw(o + 2) - 0x10000
    need(wrap % 4 == 0 and o + wrap == base, 'Level9Schedule wrap does not return to the first entry')
    went = wrap // 4
    ents.append('{kLevel9ScheduleWrap, 0x%04X}' % (went & 0xFFFF))
    L = comment_block('Level9Schedule (ds:%04X, %d x Level9ScheduleEntry): {script, repeat count} entries; the last '
                      'entry is the wrap marker (image: FFFFh, relative byte move %d = %d entries back to entry 0). '
                      'Level9ScheduleCursor (state) is an entry index; its image value is entry 0.'
                      % (base, len(ents), wrap, -went))
    L.append('inline constexpr Level9ScriptRef kLevel9ScheduleWrap{0xFFFF};')
    L.append('inline constexpr std::array<Level9ScheduleEntry, %d> kLevel9Schedule = {{' % len(ents))
    L += wrap_items(ents, 2)
    L.append('}};')
    g.emit('boss', '\n'.join(L))
    g.cover(['Level9Schedule'], 'kLevel9Schedule')
    g.row(['Level9Schedule'], 'ds:%04X' % base, 4 * len(ents), 'kLevel9Schedule',
          'std::array<Level9ScheduleEntry, %d>' % len(ents), g.readers(spec, base, base + 4 * len(ents)),
          'script pointers -> Level9ScriptRef; wrap word FFE8h -> -6 entries')


def b_bonus_item_class(g, spec):
    rc = g.rc
    base = rc.sym['DS']['BonusItemClass']
    nxt = rc.sym['DS']['StompPopupFrames']
    n = nxt - base
    vals = list(rc.dbytes(base, n + 1))
    L = comment_block('BonusItemClass (ds:%04X, %d + 1 x u8): tally item type - 39h -> score class (kBonusPointTable). '
                      'Entries 6Eh/6Fh (9Ah) belong to hazard types never counted. quirk: entry 70h is read past the '
                      'table from StompPopupFrames (its low byte 9Bh), by the tally only with a zero count.' % (base, n))
    L.append('inline constexpr std::array<u8, %d> kBonusItemClass = {' % (n + 1))
    L += wrap_items(['0x%02X' % v for v in vals], 16)
    L.append('};')
    g.emit('items', '\n'.join(L))
    g.cover(['BonusItemClass'], 'kBonusItemClass')
    g.row(['BonusItemClass'], 'ds:%04X' % base, n, 'kBonusItemClass', 'std::array<u8, %d>' % (n + 1),
          g.readers(spec, base, nxt), 'index 70h = first byte of StompPopupFrames (quirk)')
    g.quirks.append(('kBonusItemClass[0x70]', 'the tally reads class index 70h, one past the table: the low byte of StompPopupFrames[0].', 'items-and-scoring.md; MODULE1 comment at StompPopupFrames'))


def b_warp_reverse(g, spec):
    rc = g.rc
    base = rc.sym['DS']['WarpLevelTable']
    cur = rc.sym['DS']['CurrentLevel']
    res = []
    for lvl in range(0x0A, 0x10):
        o = base
        while o < cur and rc.db(o) != lvl:
            o += 1
        res.append(o - base)          # at CurrentLevel the byte is lvl itself: always a match
    L = comment_block(
        '(ds:%04X.., 6 x u8): quirk: UpdateLevelState maps a warp from level 0Ah..0Fh back with an unbounded '
        'equality scan of WarpLevelTable from its first byte; the result is the scan distance. Levels 0Dh and 0Fh '
        'are not in the table: 0Dh matches inside LevelMusicSlot, and 0Fh reaches CurrentLevel (ds:%04X), which '
        'holds the level itself, so the scan always stops there at the latest (unresolved R11: no warp exists on '
        'those levels). Index = level - 0Ah.' % (base, cur))
    L.append('inline constexpr std::array<u8, 6> kWarpReverseScan = {')
    L += wrap_items(['0x%02X' % v for v in res], 6)
    L.append('};')
    g.emit('level', '\n'.join(L))
    g.row([], 'ds:%04X..%04X' % (base, cur), cur - base + 1, 'kWarpReverseScan', 'std::array<u8, 6>', g.readers(spec),
          'quirk: effective result of the unbounded reverse scan (R11)')
    g.quirks.append(('kWarpReverseScan', 'reverse warp lookup scans WarpLevelTable without a bound; emitted as the resulting index per level 0Ah..0Fh (0Dh found in LevelMusicSlot, 0Fh at CurrentLevel itself).', 'level-progression.md; unresolved.md R11'))


def b_level_files(g, spec):
    rc = g.rc
    lt = 0x2D8B
    need(rc.dbytes(lt, 5) == b'LEVEL' and rc.dbytes(lt + 6, 5) == b'.SQZ\x00', 'level name template')
    need(rc.sym['DS']['LevelFileChar'] == lt + 5, 'LevelFileChar')
    bt = 0x2DA6
    need(rc.dbytes(bt, 4) == b'BACK' and rc.dbytes(bt + 5, 5) == b'.SQZ\x00', 'back name template')
    need(rc.sym['DS']['BackFileChar'] == bt + 4, 'BackFileChar')
    lv, bk = [], []
    bft = rc.sym['DS']['BackFileCharTable']
    for level in range(16):
        c = level + 0x31
        if c > 0x39:
            c += 7
        lv.append('LEVEL%s.SQZ' % chr(c))
        bk.append('BACK%s.SQZ' % chr(rc.db(bft + level)))
    L = comment_block('(templates ds:%04X "LEVEL?.SQZ" and ds:%04X "BACK?.SQZ"): level 0..0Fh -> level file. LoadLevel '
                      'writes LevelFileChar = level + \'1\', skipping from \'9\' to \'A\'.' % (lt, bt))
    L.append('inline constexpr std::array<std::string_view, 16> kLevelFileNames = {')
    L += wrap_items(['"%s"' % s for s in lv], 4)
    L.append('};')
    L += comment_block('level 0..0Fh -> backdrop file: LoadLevel writes BackFileChar = BackFileCharTable[level].')
    L.append('inline constexpr std::array<std::string_view, 16> kBackFileNames = {')
    L += wrap_items(['"%s"' % s for s in bk], 4)
    L.append('};')
    g.needs_sv.add('level')
    g.emit('level', '\n'.join(L))
    g.row([], 'ds:%04X, ds:%04X' % (lt, bt), 22, 'kLevelFileNames, kBackFileNames', 'std::array<std::string_view, 16> x2',
          g.readers(spec, lt, lt + 11) + ['LoadLevel'], 'derived from the name templates and LoadLevel\'s character rule')
    g.unlabeled.append(('ds:%04X, ds:%04X' % (lt, bt), 22, 'kLevelFileNames, kBackFileNames', 'file name templates LEVEL?.SQZ / BACK?.SQZ'))


def parse_trap_tables(rc):
    """proximity-trap-residue.md 7.3: the fill tables, as bytes."""
    txt = rc.text(os.path.join('docs', 'specification', 'proximity-trap-residue.md'))
    sec = txt.split('### 7.3', 1)[1].split('### 7.4', 1)[0]
    l8, l13 = sec.split('**Level 0Dh**', 1)
    rows8 = re.findall(r'^\| (1|2 and later) \| ([0-9A-F ]+) \| ([0-9A-F ]+) \|$', l8, re.M)
    rows13 = re.findall(r'^\| ([1-6]) \| ([0-9A-F ]+) \|$', l13, re.M)
    need(len(rows8) == 2 and len(rows13) == 6, 'proximity-trap-residue.md 7.3 tables not found')
    hexs = lambda s: [int(x, 16) for x in s.split()]
    w2 = [hexs(r[1]) for r in rows8]
    w4 = [hexs(r[2]) for r in rows8]
    t13 = [hexs(r[1]) for r in rows13]
    return w2, w4, t13


def b_trap_fill(g, spec):
    rc = g.rc
    w2, w4, t13 = parse_trap_tables(rc)
    # level 0Dh: bytes outside the bank header come from UNION.SQZ (kind B); check when the file is present
    union = None
    for d in (os.environ.get('PRE2_GAME_DATA'), os.path.join(rc.path, 'assets')):
        if d and os.path.exists(os.path.join(d, 'UNION.SQZ')):
            union = open(os.path.join(d, 'UNION.SQZ'), 'rb').read()
            break
    hdr13 = {0: 0x3A, 1: 0x0F, 2: 0x0A}
    for k, row in enumerate(t13, 1):
        for j, b in enumerate(row):
            o = (0xFFFF - (k - 1) * 4 + j) & 0xFFFF
            if o in hdr13:
                need(b == hdr13[o], 'level 0Dh fill header byte')
            elif union is not None:
                need(union[o - 0x6CEF] == b, 'level 0Dh fill byte step %d j %d != UNION.SQZ[%04X]' % (k, j, o - 0x6CEF))
    g.trap_union_checked = union is not None
    fmt2 = lambda rows: ', '.join('{%s}' % ', '.join('0x%02X' % b for b in r) for r in rows)
    L = comment_block('Proximity-trap fill bytes, transcribed from proximity-trap-residue.md 7.3 (the normative rule '
                      'of 7.2): step k writes row[k] into the row the block vacated, j = 0..w-1. Level 8 (LEVEL9): '
                      'row 0 = step 1, row 1 = every later step. Level 0Dh (LEVELE): rows 0..5 = steps 1..6. 5Bh 07h 12h and '
                      '3Ah 0Fh 0Ah are the bank header (kind A); the other level-0Dh bytes are UNION.SQZ file bytes '
                      '92FCh..9310h (kind B); level 8\'s zeros are the reference value of kind-C bytes. Not read from '
                      'the image.')
    L.append('inline constexpr std::array<std::array<u8, 2>, 2> kTrapFillLevel8Width2 = {{%s}};' % fmt2(w2))
    L.append('inline constexpr std::array<std::array<u8, 4>, 2> kTrapFillLevel8Width4 = {{%s}};' % fmt2(w4))
    L.append('inline constexpr std::array<std::array<u8, 4>, 6> kTrapFillLevel13Width4 = {{')
    L += wrap_items(['{%s}' % ', '.join('0x%02X' % b for b in r) for r in t13], 3)
    L.append('}};')
    g.emit('level', '\n'.join(L))
    g.row([], 'spec', 0, 'kTrapFillLevel8Width2, kTrapFillLevel8Width4, kTrapFillLevel13Width4',
          'std::array<std::array<u8, w>, n>', ['UpdateProximityTriggers'],
          'proximity-trap-residue.md 7.3 (transcribed; level 0Dh bytes checked against UNION.SQZ when present)')


def b_stray_tile(g, spec):
    rc = g.rc
    w0 = rc.sym['DS']['FrameWidths']
    off = 0
    target = 0x27E20
    frame = None
    i = 0
    while rc.db(w0 + 2 * i) != 0:
        wd, ht = rc.db(w0 + 2 * i), rc.db(w0 + 2 * i + 1)
        wb = (wd + 7) // 8
        size = wb * ht * 5
        if off <= target < off + size:
            blk, within = divmod(target - off, wb * ht)
            frame = (i, blk, within)
            break
        off += size
        i += 1
    need(frame == (0x19F, 2, 43), 'stray tile graphic: expected frame 19Fh block 2 byte 43, got %r' % (frame,))
    need(frame[2] + 128 <= wb * ht, 'stray tile graphic crosses a block boundary')
    L = comment_block(
        'The stray tile graphic (proximity-trap-residue.md 7.4): every tile id whose TileIndexTable word is FFFFh '
        '(level 8: 12h; level 0Dh: 64h, 66h, 6Fh, 70h, 74h, D3h) gets the 128 bytes at this byte offset of the '
        'expanded sprite sheet (frames in kFrameMetrics order, each a mask block then four plane blocks of '
        'ceil(width / 8) * height bytes). The offset falls at byte 43 of frame 19Fh\'s block 2, the plane-1 '
        'block (block 0 is the mask, blocks 1..4 planes 0..3); the 128 bytes lie inside that block. Bytes 32p..32p+31 are plane p, two bytes per row '
        'over 16 rows, bit 7 leftmost. Derived from SPRITES.SQZ, not embedded.')
    L.append('inline constexpr u32 kStrayTileGraphicSheetOffset = 0x%05X;' % target)
    L.append('inline constexpr u16 kStrayTileGraphicSize = 128;')
    L.append('inline constexpr u16 kStrayTileGraphicFrame = 0x%03X;   // checked against kFrameMetrics' % frame[0])
    L.append('inline constexpr u8 kStrayTileGraphicBlock = %d;         // 0 = mask, 1..4 = planes' % frame[1])
    L.append('inline constexpr u16 kStrayTileGraphicBlockByte = %d;' % frame[2])
    g.emit('level', '\n'.join(L))
    g.row([], 'spec', 128, 'kStrayTileGraphicSheetOffset (+ frame/block/byte)', 'u32 / u16 / u8 constants',
          ['UploadSpriteTiles'], 'proximity-trap-residue.md 7.4; location derived from kFrameMetrics, pixels come from SPRITES.SQZ')


def b_sfx_length(g, spec):
    rc = g.rc
    st = rc.sym['DS']['SfxStart']
    need(rc.sym['DS']['SfxLength'] == st + 2, 'SfxTable layout')
    starts = [rc.dw(st + 4 * k) for k in range(11)]
    lens = [rc.dw(st + 2 + 4 * k) for k in range(11)]
    need(all(s == 0 for s in starts), 'SfxStart image values are not zero')
    acc, run = 0, []
    for l in lens:
        run.append(acc)
        acc = (acc + l) & 0xFFFF
    L = comment_block('SfxLength (ds:%04X, 11 x u16, stride 4): sound effect id -> sample length in bytes (id 6 is empty '
                      'and never triggered).' % (st + 2))
    L.append('inline constexpr std::array<u16, 11> kSfxLength = {')
    L += wrap_items(['0x%04X' % v for v in lens], 6)
    L.append('};')
    L += comment_block('SfxStart (ds:%04X, 11 x u16, stride 4): offset of each sample in SAMPLE.SQZ. The image words are 0; '
                       'InitSoundDevices writes the running sum of kSfxLength (only when sound is enabled), emitted here '
                       'as that sum.' % st)
    L.append('inline constexpr std::array<u16, 11> kSfxStart = {')
    L += wrap_items(['0x%04X' % v for v in run], 6)
    L.append('};')
    g.emit('audio', '\n'.join(L))
    g.cover(['SfxLength', 'SfxStart'], 'kSfxLength, kSfxStart')
    g.row(['SfxStart', 'SfxLength'], 'ds:%04X' % st, 44, 'kSfxStart, kSfxLength', 'std::array<u16, 11> x2',
          g.readers(spec, st, st + 44), 'SfxStart derived (running sum written by InitSoundDevices)')


BUILDERS = {
    'idle_windows': b_idle_windows, 'weapons': b_weapons, 'vscroll_window': b_vscroll_window,
    'frame_metrics': b_frame_metrics, 'boss_ops': b_boss_ops, 'l5_row_ff': b_l5_row_ff,
    'l9_schedule': b_l9_schedule, 'bonus_item_class': b_bonus_item_class, 'warp_reverse': b_warp_reverse,
    'level_files': b_level_files, 'trap_fill': b_trap_fill, 'stray_tile': b_stray_tile, 'sfx_length': b_sfx_length,
}

KINDS = {'array': k_array, 'rgb': k_rgb, 'handlers': k_handlers, 'heap': k_heap, 'refarray': k_refarray,
         'string': k_string, 'strings': k_strings, 'records': k_records}


# ---- refs.hpp ----------------------------------------------------------------------------------

def refs_header(g):
    L = []
    L += comment_block(S.STRUCTS['Rgb6'][1])
    L.append('struct Rgb6 {\n    u8 r;\n    u8 g;\n    u8 b;\n};')
    L.append('')
    L += comment_block(
        'A position in a script heap: an index counted from the heap\'s first element, in the heap\'s unit (words '
        'for u16 heaps, bytes for u8 heaps). Scripts jump with relative byte offsets: in a word heap a jump word w '
        'moves the index by s16(w) / 2 (every jump word is even; checked by the generator), in a byte heap by '
        's8(b). An original pointer p into a heap based at ds:B becomes index (p - B) / unit. Each heap has its own '
        'reference type, so references cannot be mixed up.')
    L.append('template <class Heap>\nstruct HeapRef {\n    u16 index;\n    constexpr bool operator==(const HeapRef&) const = default;\n};')
    L.append('')
    order = ['kPlayerAnimScripts', 'kProjectileScripts', 'kCreatureScripts', 'kGameOverOrbitPaths', 'kWindScripts',
             'kBossAnimScripts', 'kLevel9Scripts']
    for h in order:
        lo, hi, unit, elem, ref, doc = S.HEAPS[h]
        tag = ref.replace('Ref', 'Heap')
        where = 'extracted from ds:79F0..7B03' if lo is None else 'ds:%04X..%04X' % (lo, hi - 1)
        L += comment_block('%s: into %s (%s, %s index).' % (ref, h, where, unit))
        L.append('struct %s;\nusing %s = HeapRef<%s>;' % (tag, ref, tag))
    return '\n'.join(L)


# ---- inventory and coverage --------------------------------------------------------------------

def parse_inventory(rc):
    txt = rc.text(os.path.join('docs', 'specification', 'game-state.md'))
    sec = txt.split('## 8. Inventory of all DATA labels', 1)[1]
    exact, ranges = {}, []
    for line in sec.splitlines():
        m = re.match(r'^\| ([0-9A-F]{4})(?:\.\.([0-9A-F]{4}))? \| (.*?) \| (.*?) \|', line)
        if not m:
            continue
        lo = int(m.group(1), 16)
        cls = m.group(4).strip()
        if m.group(2):
            ranges.append((lo, int(m.group(2), 16), cls))
        else:
            exact[lo] = cls
    return exact, ranges


def classify(rc, inv):
    exact, ranges = inv
    out = {}
    for label, off in rc.sym['DS'].items():
        cls = exact.get(off)
        if cls is None:
            for lo, hi, c in ranges:
                if lo <= off <= hi:
                    cls = c
        out[label] = cls
    return out


def label_sizes(rc):
    offs = sorted(set(rc.sym['DS'].values())) + [DATA_END]
    nxt = {o: offs[i + 1] for i, o in enumerate(offs[:-1])}
    return {l: nxt[o] - o for l, o in rc.sym['DS'].items()}


def disposition(g, label, cls):
    if label in g.covered:
        return 'emitted: ' + g.covered[label]
    if label in S.DISPOSITION:
        return S.DISPOSITION[label]
    if cls is None:
        raise GenError('label %s has no inventory class and no disposition' % label)
    c = cls.replace(' ', '')
    if c.startswith('P'):
        return 'platform: not needed'
    if c == 'C':
        raise GenError('class-C label %s is neither emitted nor given a disposition' % label)
    return 'state: see STATE_MAP'


# ---- output ----------------------------------------------------------------------------------

def render_headers(g, commit):
    files = {}
    banner = '// Generated by tools/gen_tables.py from pre2_recon %s (tools/tables_spec.py): do not edit.' % commit[:12]
    enum_text = {h: [] for h in S.HEADERS}
    for enum, (header, doc) in S.ENUMS.items():
        L = comment_block(doc)
        L.append('enum class %s : u8 {' % enum)
        for name, why in g.enum_members[enum]:
            need(ident_ok(name), 'enumerator ' + name)
            if why and why.startswith('Original: '):
                L.append('    %s,  // %s' % (name, why))
                continue
            if why:
                L += ['    ' + c for c in comment_block(why, 96)]
            L.append('    %s,' % name)
        L.append('};')
        enum_text[header].append('\n'.join(L))
    tables_by_header = {h: [] for h in S.HEADERS}
    for header, text in g.enum_tables:
        tables_by_header[header].append(text)
    for h, (fname, desc) in S.HEADERS.items():
        body = []
        if h == 'refs':
            body.append(refs_header(g))
        body += enum_text[h] + g.out[h] + tables_by_header[h]
        inc = ['#include <array>']
        if h in g.needs_sv:
            inc.append('#include <string_view>')
        inc2 = ['#include "core/int.hpp"']
        if h != 'refs':
            inc2.append('#include "game/tables/refs.hpp"')
        if h == 'refs':
            inc = []
        text = '\n'.join([banner] + comment_block(desc) + ['#pragma once', ''] +
                         (inc + [''] if inc else []) + inc2 +
                         ['', 'namespace pre2::tables {', '', '\n\n'.join(body), '', '}  // namespace pre2::tables', ''])
        files[os.path.join(OUT_DIR, fname)] = text
    return files


def md_cell(s):
    return str(s).replace('|', '\\|')


def render_map(g, commit, classes, sizes):
    rc = g.rc
    L = ['# Table map', '',
         'Generated by `tools/gen_tables.py` from pre2_recon `%s` (spec: `tools/tables_spec.py`); do not edit.' % commit,
         'Every DATA label of `c/pre2_sym.h`, every unlabeled region the game reads by literal address, and every',
         'code-segment table is listed with its C++ constant (namespace `pre2::tables`, headers in',
         '`src/game/tables/`) or its disposition. Readers are the routines whose code names the label or an',
         'immediate inside the table (automatic scan of `src/*.ASM`) plus readers listed in the spec.',
         '`python tools/gen_tables.py --check` re-derives all of this from the image and fails on any difference.',
         '', '## Reference types (script heaps)', '',
         '| Ref type | Heap constant | Original range | Base | Index unit | Pointers converted |',
         '|---|---|---|---|---|---|']
    conv = {
        'PlayerAnimRef': 'AnimSeqPtrTable entries, PlayerAnimPtr (state), literal 7BA7h/7C6Bh/7CAFh',
        'ProjectileScriptRef': 'projectile slot +0Ch (state), the script word after VelX/VelY',
        'CreatureScriptRef': 'child slot +0Ch, RenderSlot2Script (state); UpdateObjects search base A86Fh+2; literal AB4Bh',
        'GameOverPathRef': 'game-over slot +0Ch (state); literal B020h/B032h/B054h',
        'WindScriptRef': 'LevelScriptTable entries, ScriptPointer (state)',
        'BossAnimRef': 'BossAnimCursor/BossAnimPtr/BossAnimLatch (state; image A427h); literal A427h..A480h',
        'Level9ScriptRef': 'Level9Schedule scripts, Level9ScriptPtr (state; image A51Bh); literal A534h/A540h',
    }
    for h in ['kPlayerAnimScripts', 'kProjectileScripts', 'kCreatureScripts', 'kGameOverOrbitPaths', 'kWindScripts',
              'kBossAnimScripts', 'kLevel9Scripts']:
        lo, hi, unit, elem, ref, _ = S.HEAPS[h]
        rng = 'ds:79F0..7B03 (extracted scripts)' if lo is None else 'ds:%04X..%04X' % (lo, hi - 1)
        base = 'script start' if lo is None else '%04Xh' % lo
        L.append('| `%s` | `%s` | %s | %s | %s (%s) | %s |' % (ref, h, rng, base, unit, elem, conv[ref]))
    L += ['', 'Other pointer conversions:', '',
          '- `LevelPaletteTable` (2D00h, 16 words) -> `kLevelPaletteIndex`: block = (p - 2AACh) / 48 into `kLevelPaletteBank` (12 blocks).',
          '- `WeaponOverlayTable` pointers (79F0h, 7A32h, 7A74h, 7ABCh) -> `WeaponRecord::first_row`/`row_count` into `kWeaponOverlayRows`; the throwing weapons\' launch words -> `kProjectileLaunches`.',
          '- `BossOpTable` part pointers (A403h + 6k, the BossPart0X..BossPart4X state triples) -> part number k in `BossOp::slot_part`.',
          '- `Level9Schedule` script words -> `Level9ScriptRef`; the wrap entry (FFFFh, FFE8h) -> `kLevel9ScheduleWrap`, -6 entries; `Level9ScheduleCursor` (state, image A4F9h) -> entry index 0.',
          '- `VScrollDirtyStepPtr` (state, image 794Ah = `kVScrollCoarseStepTable`, set to 78C6h = `kVScrollStepTable` by RunFrontEnd): a choice between the two step tables.',
          '- `AnimRemapPtr` (state, image 6688h) points into the run-time AnimPhase tables (state), not into a constant table.',
          '', '## Emitted tables', '',
          '| Label | Segment:offset | Size | C++ constant | Element type | Readers | Notes |', '|---|---|---|---|---|---|---|']
    for labels, where, size, const, etype, readers, notes in g.rows:
        L.append('| %s | %s | %s | `%s` | `%s` | %s | %s |' % (
            ', '.join(labels) if labels else '(no label)', where, size, md_cell(const), md_cell(etype),
            md_cell(', '.join(readers)), md_cell(notes)))
    L += ['', '## Unlabeled regions read by literal address', '',
          '| Region | Size | C++ constant | What |', '|---|---|---|---|']
    for where, size, const, what in g.unlabeled:
        L.append('| %s | %s | `%s` | %s |' % (where, size, md_cell(const), md_cell(what)))
    for where, size, what in [
        ('ds:0B49', 8, 'platform: EMS device name EMMXXXX0 (InitResourceMemory)'),
        ('ds:1037..10B8', 130, 'platform: speaker-sequence records (StartSoundEffect without SB/AdLib; not the reference configuration)'),
        ('ds:2301..2380', 128, 'unreferenced copy of CodeScanCharTable (padding after VolumeTable)'),
        ('ds:2A3A', 41, "platform: '$' text printed when the VGA probe fails"),
        ('ds:2DF8..2F17', 0x120, 'state: tile mask table built at run time (TILE_MASK_TABLE, zero in the image)'),
        ('ds:5570, 55EE, 56A2', 0, 'state: render-slot ranges (gauge sprites, level-5 mirrors)'),
        ('ds:6EA9..6F48', 160, 'state: fly records'),
        ('ds:8367, 8489', 0, 'state: cave-trigger records and entity list inside the level block (level data)'),
        ('ds:9203', 0, 'state: LevelTemplate'),
        ('ds:A314..A323', 16, 'unreferenced bytes after FollowerOverlapMode (image 17h 10h 10h 07h 14h 04h 04h 04h, never read)'),
        ('ds:B170', 5, "state: the four ENTER CODE characters + NUL (image '[[[['), written by UpdateCodeEntryFrame"),
        ('ds:0841..09DF, 0973..', 0, 'platform: DOS fatal/sound messages, the "100% MACHINE LANGUAGE" banner'),
    ]:
        L.append('| %s | %s | - | %s |' % (where, size, what))
    L += ['', '## Code-segment tables', '',
          '| Label | Segment:offset | Size | C++ constant | Notes |', '|---|---|---|---|---|']
    for labels, where, size, const, etype, readers, notes in g.rows:
        if where.startswith('cs:'):
            L.append('| %s | %s | %s | `%s` | %s |' % (', '.join(labels), where, size, const, md_cell(notes)))
    L.append('| (all other CS labels) | | | - | code-segment variables (sprite blitter scratch, sound/driver state, options): state or platform, not tables |')
    L += ['', '## Quirk reads', '', 'Reads past a table or into a neighbouring one, emitted as what the reader effectively sees.', '',
          '| Constant | What the reader sees | Spec |', '|---|---|---|']
    extra_quirks = [
        ('kGliderStateHandlers[8]', "glider state 8 reads the text 'LE' (454Ch) after the table: executed as a bare ret (`PlayerStateHandler::BareReturn`).", 'player.md 2'),
        ('kProjectileKindHandlers[2..3]', 'kinds 2 and 3 read WeaponOverlayRows words 0022h and 003Ah (`Invalid_0022`, `Invalid_003A`); no shipped weapon has them.', 'player.c header'),
        ('kSideTileHandlers[3..12], kGroundTileHandlers[7..9]', 'side classes 3..12 and ground types 7..9 read the following handler tables; emitted as longer effective tables.', 'physics-and-collision.md 7, 8'),
        ('kCreatureScripts', 'the section/key search has no bound; ScriptStepBack from the first entry can reach the loop script at A863h, so the heap starts there.', 'entities.md 5'),
        ('kBossJointTable', 'FindBossJointOffset has no bound; every pair used is present.', 'bosses.md 2.6'),
        ('kKillPopupCounts', 'indices 6..7 would read BossStateTimer (state); unreachable.', 'MODULE1 comment'),
        ('kStompPopupFrames[0]', 'never read as a pop-up frame; its low byte is kBonusItemClass[70h].', 'MODULE1 comment'),
    ]
    for c, w, s in g.quirks + extra_quirks:
        L.append('| `%s` | %s | %s |' % (c, md_cell(w), s))
    L += ['', '## All DATA labels', '',
          'Disposition of every `DS_` label of `c/pre2_sym.h` (class from game-state.md section 8 where listed).', '',
          '| Label | ds | Size | Class | Disposition |', '|---|---|---|---|---|']
    for label, off in sorted(rc.sym['DS'].items(), key=lambda kv: (kv[1], kv[0])):
        cls = classes.get(label)
        L.append('| %s | %04X | %d | %s | %s |' % (label, off, sizes[label], md_cell(cls or '-'), md_cell(disposition(g, label, cls))))
    L.append('')
    return '\n'.join(L)


def generate(rc):
    g = Gen(rc)
    for name, (lo, hi, unit, elem, ref, doc) in S.HEAPS.items():
        if lo is not None:                               # references may be built before the heap is emitted
            register_heap(g, name, lo, hi, unit, elem, ref, doc)
    for spec in S.T:
        need(spec['header'] in S.HEADERS, spec['name'])
        if spec['kind'] == 'custom':
            BUILDERS[spec['builder']](g, spec)
        else:
            if spec['kind'] == 'refarray' and 'heap' in spec:
                need(spec['heap'] in g.heap_info, '%s before its heap' % spec['name'])
            KINDS[spec['kind']](g, spec)
    # dispatch-table offsets the spec states must match the labels
    inv = parse_inventory(rc)
    classes = classify(rc, inv)
    sizes = label_sizes(rc)
    for label in rc.sym['DS']:
        disposition(g, label, classes.get(label))        # raises on an uncovered class-C label
    commit = S.RECON_COMMIT
    files = render_headers(g, commit)
    files[MAP_PATH] = render_map(g, commit, classes, sizes)
    return g, files


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--recon', default=os.environ.get('PRE2_RECON_DIR', os.path.join(ROOT, '..', 'pre2_recon')))
    ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    try:
        rc = Recon(a.recon)
        head = rc.commit()
        if head and head != S.RECON_COMMIT:
            print('warning: pre2_recon HEAD is %s, the tables are pinned to %s' % (head, S.RECON_COMMIT))
        g, files = generate(rc)
    except GenError as e:
        print('gen_tables: ' + str(e))
        return 1
    bad = 0
    for path, text in sorted(files.items()):
        data = text.encode('utf-8')
        if a.check:
            old = open(path, 'rb').read() if os.path.exists(path) else None
            if old != data:
                print('stale: ' + os.path.relpath(path, ROOT))
                bad += 1
        else:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            old = open(path, 'rb').read() if os.path.exists(path) else None
            if old != data:
                with open(path, 'wb') as f:
                    f.write(data)
                print('wrote ' + os.path.relpath(path, ROOT))
    stale = set(os.listdir(OUT_DIR)) - {os.path.basename(p) for p in files} if os.path.isdir(OUT_DIR) else set()
    for s in sorted(stale):
        print('unexpected file in src/game/tables: ' + s)
        bad += 1
    if a.check:
        print('%d tables, %d constants rows, %d DATA labels classified; UNION.SQZ check %s; %s'
              % (len(S.T), len(g.rows), len(rc.sym['DS']), 'done' if getattr(g, 'trap_union_checked', False) else 'skipped (file not found)',
                 'OK' if not bad else '%d file(s) differ' % bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
