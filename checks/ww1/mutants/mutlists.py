import importlib.util, shutil, sys
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
W = Path(__file__).resolve().parents[3]
S = W / 'build' / 'ww1-mutants'
S.mkdir(parents=True, exist_ok=True)
spec = importlib.util.spec_from_file_location('c', W / 'checks/ww1/check-lists.py')
c = importlib.util.module_from_spec(spec); spec.loader.exec_module(c)
progs = [c.program(seed) for seed in range(8)]
wants = [c.describe(c.original(ops), kinds, ops) for ops, kinds in progs]
muts = [l.split(' ||| ') for l in open(Path(__file__).parent / sys.argv[1]).read().split('\n') if l.strip()]
src0 = (W / 'source/ww1/core/lists.cpp').read_text()
def go(m):
    name, x, y = m
    x = x.replace('\\n', '\n'); y = y.replace('\\n', '\n')
    if src0.count(x) != 1: return name, f'PATTERN x{src0.count(x)}'
    mutated = src0.replace(x, y)
    bad = 0
    for (ops, kinds), want in zip(progs, wants):
        orig = c.MUTANT
        try:
            c_src = mutated
            # port() reads lists.cpp; give it the mutant through MUTANT
            dump, err = port_with(ops, c_src)
        except Exception as e: return name, 'COMPILE ERROR'
        bad += dump is None or c.describe(dump, kinds, ops) != want
    return name, 'SURVIVES' if bad == 0 else f'killed ({bad})'
def port_with(ops, source):
    saved = c.MUTANT
    c.MUTANT = (src0, source)
    try: return c.port(ops, True)
    finally: c.MUTANT = saved
with ThreadPoolExecutor(1) as ex:
    for n, res in ex.map(go, muts): print(n, res, flush=True)
