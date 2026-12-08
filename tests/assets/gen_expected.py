#!/usr/bin/env python3
"""Generates tests/assets/expected_hashes.inc and expected_levels.inc: lengths and FNV-1a 64 hashes of the ground truth.

    python -B gen_expected.py <pre2_recon checkout> <output folder>

Ground truth comes from the reconstruction's deterministic extractor (tools/content.py: independent
LZSS and LZW decoders, the EXE table reader) and, for the two Huffman files, from a decoder written
here from assets.md section 2.3. Pictures, sprites, tiles, fonts and level-derived tables are
re-derived here from the specification with plain Python (planar -> chunky, tile classes, animated
triples). Only lengths and hashes are written: no asset bytes are committed.
"""
import json
import struct
import sys
from pathlib import Path

recon = Path(sys.argv[1]).resolve()
sys.dont_write_bytecode = True
sys.path.insert(0, str(recon / 'tools'))
import content   # noqa: E402
import image     # noqa: E402

ASSETS = recon / 'assets'


def fnv(data):
    h = 0xCBF29CE484222325
    for b in data:
        h = ((h ^ b) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


out = []


def emit(key, data):
    data = bytes(data)
    out.append((key, len(data), fnv(data)))


def huffman(data):
    size = (data[0] | data[1] << 8) << 16 | (data[2] | data[3] << 8)
    tree_len = data[4] | data[5] << 8
    tree = data[6:6 + tree_len]
    stream = data[6 + tree_len:]
    res = bytearray()
    bitpos = 0
    total_bits = len(stream) * 8

    def sym():
        nonlocal bitpos
        node = 0
        while True:
            if bitpos >= total_bits:
                return None
            bit = (stream[bitpos >> 3] >> (7 - (bitpos & 7))) & 1
            bitpos += 1
            child = tree[node + 2 * bit] | tree[node + 2 * bit + 1] << 8
            if child & 0x8000:
                return child & 0x7FFF
            node = child

    while len(res) < size:
        s = sym()
        if s is None:
            break
        if s < 256:
            res.append(s)
        else:
            count = s & 255
            if count == 0:
                count = sym()
            elif count == 1:
                a = sym(); b = sym()
                count = (a & 255) << 8 | (b & 255)
            res.extend([res[-1]] * count)
    return bytes(res[:size])


def decode_file(name):
    raw = (ASSETS / name).read_bytes()
    if raw[0] == 0xB4 and raw[1] == 0x4C or raw[1] == 0x10:
        return content.sqz_decode(raw)
    return huffman(raw)


def planar(d, plane_bytes, w, h, row_bytes, base=0):
    px = bytearray(w * h)
    for y in range(h):
        for x in range(w):
            c = 0
            for p in range(4):
                c |= ((d[base + p * plane_bytes + y * row_bytes + (x >> 3)] >> (7 - (x & 7))) & 1) << p
            px[y * w + x] = c
    return bytes(px)


# ---- files ---------------------------------------------------------------------------------------
files = {}
for p in sorted(ASSETS.iterdir()):
    n = p.name.upper()
    if n.endswith('.SQZ') and n != 'PRE2.SQZ' or n.endswith('.TRK'):
        files[n] = decode_file(n)
        emit('file:' + n, files[n])

# ---- program tables ------------------------------------------------------------------------------
tables = content.exe_tables()
_, img, _ = image.original()
B = 0x9FF0

# ---- pictures ------------------------------------------------------------------------------------
for n in ('BACK0', 'BACK1', 'BACK2', 'BACK3', 'BACK4', 'BACK5', 'MOTIF', 'GAMEOVER'):
    emit('pic:' + n, planar(files[n + '.SQZ'], 8000, 320, 200, 40))
d = files['MENU2.SQZ']
emit('pic:MENU2', d[32000:32048] + planar(d, 8000, 320, 200, 40))
for n in ('TITUS', 'MENU', 'CASTLE', 'THEEND'):
    d = files[n + '.SQZ']
    emit('pic:' + n, d[:768] + d[768:768 + 64000])
d = files['PRESENT.SQZ']
emit('pic:PRESENT', d[:768] + d[768:768 + 64000])
emit('pic:PRESENT.logo', d[66304:66304 + 29760])
emit('pic:MAP', planar(files['MAP.SQZ'], 16000, 640, 200, 80))
h, i = files['LEVELH.SQZ'], files['LEVELI.SQZ']
px = bytearray(640 * 415)
for y in range(415):
    for x in range(640):
        c = 0
        for p, (src, base) in enumerate(((h, 0), (h, 33200), (i, 0), (i, 33200))):
            c |= ((src[base + y * 80 + (x >> 3)] >> (7 - (x & 7))) & 1) << p
        px[y * 640 + x] = c
emit('pic:INTRO', px)

# program palettes
emit('pal:levels', b''.join(bytes(img[B + a + k] for k in range(48)) for a in tables['LevelPaletteTable']))
for key, ds, n in (('startup', 0x287E, 48), ('gameover', 0xAFE8, 48), ('map', 0xB0E8, 48), ('mapscreen', 0xB118, 48),
                   ('fade', 0xACB7, 48), ('morph', 0xACE7, 768)):
    emit('pal:' + key, img[B + ds:B + ds + n])

# ---- font ----------------------------------------------------------------------------------------
f = files['ALLFONTS.SQZ']


def block(at, w, rows):
    rb = w // 8
    return planar(f, rb * rows, w, rows, rb, at)


emit('font:glyphs', b''.join(block(g * 48, 8, 12) for g in range(41)))
emit('font:hud_strip', block(0x7B0, 320, 23))
emit('font:hud_glyphs', b''.join(block(0x1610 + 96 * g, 16, 12) for g in range(17)))
emit('font:hud_digits', b''.join(block(0x1C70 + 88 * g, 16, 11) for g in range(10)))

# ---- sprites -------------------------------------------------------------------------------------
wh = img[B + 0x7190:B + 0x7190 + 920]
hot = img[B + 0x752A:B + 0x752A + 920]
d = files['SPRITES.SQZ']
pos = 0
allpx, allhot = bytearray(), bytearray()
expanded = bytearray()   # the sheet as LoadSpriteSheet lays it out: per frame a mask block (OR of the planes), then planes 0..3
for fr in range(460):
    w, hh = wh[2 * fr], wh[2 * fr + 1]
    rb = (w + 7) // 8
    sz = rb * hh
    px = bytearray()
    for y in range(hh):
        for x in range(w):
            c = 0
            for p in range(4):
                c |= ((d[pos + p * sz + y * rb + (x >> 3)] >> (7 - (x & 7))) & 1) << p
            px.append(c)
    blocks = [d[pos + p * sz:pos + (p + 1) * sz] for p in range(4)]
    expanded += bytes(blocks[0][k] | blocks[1][k] | blocks[2][k] | blocks[3][k] for k in range(sz))
    for b in blocks:
        expanded += b
    pos += 4 * sz
    allpx += px
    allhot += bytes([w, hh, hot[2 * fr], (hh - hot[2 * fr + 1]) & 255])
assert pos == len(d)
emit('sprites:pixels', allpx)
emit('sprites:meta', allhot)


# ---- tiles ---------------------------------------------------------------------------------------
def tile(d, o):
    px = bytearray(256)
    for y in range(16):
        for x in range(16):
            c = 0
            for p in range(4):
                c |= ((d[o + 32 * p + y * 2 + (x >> 3)] >> (7 - (x & 7))) & 1) << p
            px[y * 16 + x] = c
    return bytes(px)


union = files['UNION.SQZ']
emit('tiles:UNION', b''.join(tile(union, o) for o in range(0, len(union), 128)))
front = files['FRONT.SQZ']
emit('tiles:FRONT', b''.join(tile(front, o) for o in range(0, len(front), 128)))
# proximity-trap-residue.md 7.4: a TileIndexTable word FFFFh draws the 128 bytes at expanded-sheet offset 27E20h
stray = tile(expanded, 0x27E20)

# ---- levels --------------------------------------------------------------------------------------
manifest = json.load(open(recon / 'docs/specification/content-manifest.json'))
meta = []
for lv in range(16):
    name = 'LEVEL%s.SQZ' % content.level_char(lv)
    rows = tables['LevelMapRowsTable'][lv]
    sp = content.split_level(files[name], rows)
    blk = content.parse_block(sp['block'])
    tiles = []
    for t in range(256):
        i = sp['index'][t]
        if i < 0x100:
            tiles.append(tile(sp['gfx'], 128 * i))
        elif i == 0xFFFF:
            tiles.append(stray)
        elif 128 * (i - 0x100) + 128 <= len(union):
            tiles.append(tile(union, 128 * (i - 0x100)))
        else:
            tiles.append(None)
    emit('level:%d:tiles' % lv, b''.join(t if t else bytes(256) for t in tiles))
    cls, masks, mixed = [], bytearray(), 1
    for t in range(256):
        if tiles[t] is None:
            cls.append(1)
            continue
        m = bytearray(32)
        for k, v in enumerate(tiles[t]):
            if v == 0:
                m[(k >> 4) * 2 + ((k & 15) >> 3)] |= 0x80 >> (k & 7)
        if not any(m):
            cls.append(0)
        elif all(b == 0xFF for b in m):
            cls.append(1)
        else:
            mixed += 1
            cls.append(mixed)
            masks += m
    emit('level:%d:class' % lv, bytes(cls))
    emit('level:%d:masks' % lv, masks)
    # animated triples (the two shipped-never cases at tile ids FEh/FFh overlap the next table: not modelled)
    ph = [list(range(256)) for _ in range(3)]
    fl = [0] * 256
    flags = blk['tile_flags']
    bx = 0
    vis = 0
    while bx < 256:
        if flags[bx] & 0x80:
            assert bx < 0xFE
            vis = 1
            t = bx
            ph[0][t], ph[0][t + 1], ph[0][t + 2] = t, t + 1, t + 2
            ph[1][t], ph[1][t + 1], ph[1][t + 2] = t + 1, t + 2, t
            ph[2][t], ph[2][t + 1], ph[2][t + 2] = t + 2, t, t + 1
            fl[t] = fl[t + 1] = fl[t + 2] = 1
            bx += 3
        else:
            bx += 1
    emit('level:%d:anim' % lv, bytes(ph[0] + ph[1] + ph[2] + fl + [vis]))
    m = manifest['levels'][lv]
    meta.append((lv, rows, sp['n_gfx'], sum(1 for v in sp['index'] if 0x100 <= v != 0xFFFF),
                 blk['start_x'], blk['start_y'], blk['camera_left'], blk['camera_row_ref'], blk['level_flags'],
                 blk['sprite_banks'][0], blk['sprite_banks'][1],
                 tables['ResourceSlotPerLevel'][lv], tables['BackFileChar'][lv] - 48,
                 m['map']['rows'], m['tiles']['file_graphics'], m['tiles']['shared_graphics'],
                 m['start'][0], m['start'][1], m['camera_right_limit_col']))
    # per-level raw tile tables of the state block, as the typed header/tile properties expose them
    emit('level:%d:props' % lv, bytes(blk['side_class']) + bytes(blk['ground_type']) + bytes(blk['tile_flags']) +
         bytes(blk['solid_props']) + b''.join(struct.pack('<H', v) for v in blk['fg_graphic']))

outdir = Path(sys.argv[2]).resolve()
with open(outdir / 'expected_hashes.inc', 'w', newline='\n') as f:
    f.write('// GENERATED by tests/assets/gen_expected.py (recon commit 314aa21). Lengths and FNV-1a 64 hashes only.\n')
    f.write('// {key, length, hash}\n')
    for k, n, h in out:
        f.write('{"%s", %d, 0x%016XULL},\n' % (k, n, h))
with open(outdir / 'expected_levels.inc', 'w', newline='\n') as f:
    f.write('// GENERATED by tests/assets/gen_expected.py. Per level, from content.py and content-manifest.json:\n')
    f.write('// {id, rows, file_gfx, union_refs, start_x, start_y, cam_right_limit, cam_band_row, flags, bank_a, bank_b,\n')
    f.write('//  music_slot, backdrop_id, manifest_rows, manifest_file_gfx, manifest_shared, manifest_start_x, manifest_start_y,\n')
    f.write('//  manifest_cam_right}\n')
    for m in meta:
        f.write('{%s},\n' % ', '.join(str(v) for v in m))
