import importlib.util, pickle, sys
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
W = Path(__file__).resolve().parents[3]
S = W / 'build' / 'ww1-mutants'
S.mkdir(parents=True, exist_ok=True)
spec = importlib.util.spec_from_file_location('c', W / 'checks/ww1/check-scan.py')
c = importlib.util.module_from_spec(spec); spec.loader.exec_module(c)
pk = S / 'scan.pkl'
if pk.exists(): runs = pickle.loads(pk.read_bytes())
else:
    runs = [c.original(p, l, n, s) for _, p, l, n, s in c.ev.runs()]; pk.write_bytes(pickle.dumps(runs))
src0 = (W / 'source/ww1/core/lists.cpp').read_text()
muts = [l.split(' ||| ') for l in open(Path(__file__).parent / sys.argv[1]).read().split('\n') if l.strip()]
def go(m):
    name, x, y = m
    x = x.replace('\\n', '\n'); y = y.replace('\\n', '\n')
    if src0.count(x) != 1: return name, f'PATTERN x{src0.count(x)}'
    bad = 0
    saved = c.MUTANT
    for st, calls, want in runs:
        c.MUTANT = (x, y)
        try: got, code = c.port(st, calls, True)
        except Exception: return name, 'COMPILE ERROR'
        finally: c.MUTANT = saved
        bad += sum(1 for n in range(len(calls)) if n >= len(got) or got[n] != want[n])
    return name, 'SURVIVES' if bad == 0 else f'killed ({bad})'
with ThreadPoolExecutor(1) as ex:
    for n, res in ex.map(go, muts): print(n, res, flush=True)
