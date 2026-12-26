"""Run trigger mutation checks against fresh QEMU captures."""

import argparse
import importlib.util
import subprocess
from pathlib import Path


def main():
    here = Path(__file__).resolve().parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mutants", nargs="?", type=Path, default=Path("trigmuts.txt"))
    args = parser.parse_args()
    mutants = args.mutants
    if mutants.parent == Path(".") and not mutants.is_file():
        mutants = here / mutants
    mutations = [line.split(" ||| ") for line in mutants.read_text().splitlines() if line.strip()]

    spec = importlib.util.spec_from_file_location("check_triggers", here.parent / "check-triggers.py")
    check = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(check)

    runs = []
    for label, path, level, network, seed in check.ev.runs():
        state, ops, dump = check.original(path, level, network, seed)
        want = check.compare_fields(dump)
        got, error = check.port(state, ops)
        if got is None or check.compare_fields(got) != want:
            print(f"Baseline failed on {label}: {error or 'comparison differs'}", flush=True)
            return 1
        runs.append((label, state, ops, want))
        print(f"Baseline matched {label}", flush=True)

    source = (check.root / "source/ww1/core/script.cpp").read_text()
    failures = 0
    for name, old, new in mutations:
        old = old.replace(r"\n", "\n")
        new = new.replace(r"\n", "\n")
        count = source.count(old)
        if count != 1:
            print(f"{name}: expected one source match, found {count}", flush=True)
            failures += 1
            continue
        check.MUTANT = (old, new)
        try:
            for label, state, ops, want in runs:
                got, error = check.port(state, ops, mutate=True)
                if got is None or check.compare_fields(got) != want:
                    print(f"{name}: killed on {label} ({error or 'comparison differs'})", flush=True)
                    break
            else:
                print(f"{name}: survived all {len(runs)} runs", flush=True)
                failures += 1
        except (subprocess.CalledProcessError, subprocess.TimeoutExpired) as error:
            print(f"{name}: could not finish the check ({error})", flush=True)
            failures += 1
    return int(failures != 0)


if __name__ == "__main__":
    raise SystemExit(main())
