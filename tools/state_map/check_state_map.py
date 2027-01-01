"""Check label coverage, field paths and direct trace mappings in STATE_MAP.md.
Usage: PRE2_RECON_DIR=<recon> python tools/state_map/check_state_map.py <engine-source>
CXX selects a GCC or Clang compiler (default: c++)."""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
RECON = os.environ.get('PRE2_RECON_DIR')
if not RECON:
    raise SystemExit('set PRE2_RECON_DIR to the pre2_recon checkout')
if len(sys.argv) != 2:
    raise SystemExit('pass the Definitive Engine source directory')

syms = [m.group(1) for l in open(os.path.join(RECON, 'c', 'pre2_sym.h'))
        for m in [re.match(r'#define DS_(\w+) 0x[0-9A-F]+u', l)] if m]
doc = open(os.path.join(ROOT, 'docs', 'STATE_MAP.md'), encoding='utf-8').read()
sec = doc.split('## DATA labels', 1)[1].split('\n## ', 1)[0]
rows = [[cell.strip() for cell in l.split('|')] for l in sec.splitlines()
        if l.startswith('| ') and not l.startswith('| Label')]
first = [row[1] for row in rows]
bad = 0
for n in syms:
    c = first.count(n)
    if c != 1:
        print('label %s: %d rows' % (n, c))
        bad += 1
extra = set(first) - set(syms)
if extra:
    print('rows without a DS_ label:', sorted(extra))
    bad += 1
trace = open(os.path.join(ROOT, 'tools', 'headless', 'ds_image.cpp'), encoding='utf-8').read()
fields = dict((row[1], row[3]) for row in rows)
for label, path in re.findall(r'RW(?:8|16|32)\("(\w+)", (s\.[\w.\[\]]+)\)', trace):
    documented = fields.get(label, '').strip('`')
    if documented == 'owned by PresentState' and path.startswith('s.present.'):
        continue
    if documented not in (path, path.removesuffix('.value')):
        print(f'{label}: trace maps {path}, document says {documented}')
        bad += 1

source = ['#include "game/state.hpp"', '#include "game/config.hpp"',
          'void check(pre2::GameState& s, pre2::GameConfig& cfg, int i) {']
for expr in dict.fromkeys(re.findall(r'`((?:s|cfg)\.[^`]+)`', sec)):
    expr = re.sub(r'\[(\d+)\.\.\d+\]', r'[\1]', expr)
    source.append(f'    (void)({expr});')
source.append('}')
result = subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++20', '-fsyntax-only',
                         '-I', os.path.join(ROOT, 'src'), '-I', os.path.join(sys.argv[1], 'include'),
                         '-x', 'c++', '-'], input='\n'.join(source), text=True)
bad += result.returncode != 0
print('labels', len(syms), 'problems', bad)
sys.exit(1 if bad else 0)
