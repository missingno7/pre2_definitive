"""Every DS_ label of c/pre2_sym.h has exactly one row in STATE_MAP.md's DATA label table, and
every field named in an expression exists in the state headers."""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
RECON = os.environ.get('PRE2_RECON_DIR')
if not RECON:
    raise SystemExit('set PRE2_RECON_DIR to the pre2_recon checkout')

syms = [m.group(1) for l in open(os.path.join(RECON, 'c', 'pre2_sym.h'))
        for m in [re.match(r'#define DS_(\w+) 0x[0-9A-F]+u', l)] if m]
doc = open(os.path.join(ROOT, 'docs', 'STATE_MAP.md'), encoding='utf-8').read()
sec = doc.split('## DATA labels', 1)[1].split('\n## ', 1)[0]
first = [l.split('|')[1].strip() for l in sec.splitlines() if l.startswith('| ') and not l.startswith('| Label')]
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
hdr = ''.join(open(os.path.join(ROOT, 'src', f), encoding='utf-8').read() for f in
              ['game/state.hpp', 'game/present_state.hpp', 'game/records.hpp', 'assets/level_records.hpp', 'game/config.hpp',
               'game/output.hpp'])
idents = set(re.findall(r'\b[a-z_][a-z0-9_]*\b', hdr))
for expr in re.findall(r'`((?:s|cfg)\.[^`]+)`', doc):
    for part in re.findall(r'\.([a-z_][a-z0-9_]*)', expr):
        if part not in idents:
            print('unknown field', part, 'in', expr)
            bad += 1
print('labels', len(syms), 'problems', bad)
sys.exit(1 if bad else 0)
