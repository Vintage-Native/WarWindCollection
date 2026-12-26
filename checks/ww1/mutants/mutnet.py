import importlib.util, shutil, types, pickle, sys
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
W = Path(__file__).resolve().parents[3]
S = W / 'build' / 'ww1-mutants'
S.mkdir(parents=True, exist_ok=True)
spec = importlib.util.spec_from_file_location('c', W / 'checks/ww1/check-network-ai.py')
c = importlib.util.module_from_spec(spec); spec.loader.exec_module(c)
pk = S / 'netai.pkl'
if pk.exists(): runs = pickle.loads(pk.read_bytes())
else:
    runs = [c.original(p, l, n, s) for _, p, l, n, s in c.nw.runs()]; pk.write_bytes(pickle.dumps(runs))
muts = [l.split(' ||| ') for l in open(Path(__file__).parent / sys.argv[1]).read().split('\n') if l.strip()]
def go(m):
    name, x, y = m
    r = S / f'mn_{name}'; shutil.rmtree(r, ignore_errors=True)
    shutil.copytree(W / 'source/ww1/core', r / 'source/ww1/core')
    f = r / 'source/ww1/core/mission_start.cpp'; src = f.read_text()
    if src.count(x) != 1: return name, f'PATTERN x{src.count(x)}'
    f.write_text(src.replace(x, y))
    g = dict(c.port.__globals__); g['root'] = r
    port = types.FunctionType(c.port.__code__, g, None, c.port.__defaults__)
    bad = 0
    for st, pairs, after in runs:
        try: out, code, got = port(st)
        except Exception: return name, 'COMPILE ERROR'
        bad += (out != pairs) + (code != 0) + (got != after)
    shutil.rmtree(r, ignore_errors=True)
    return name, 'SURVIVES' if bad == 0 else f'killed ({bad})'
with ThreadPoolExecutor(6) as ex:
    for n, res in ex.map(go, muts): print(n, res, flush=True)
