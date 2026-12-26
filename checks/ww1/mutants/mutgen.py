"""Run source mutations against differential checks of return values and final memory."""

import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import nullcontext
from functools import partial
import importlib.util
from pathlib import Path
import subprocess


def compare(run_port, fixture):
    state, calls, want, after = fixture
    got, status, memory = run_port(state, calls)
    fields = []
    if status:
        fields.append(f"port exit {status}")
    if got != [f"{value:x}" for value in want]:
        fields.append("return values")
    if memory != after:
        fields.append("final memory")
    return ", ".join(fields)


def main():
    here = Path(__file__).resolve().parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("check", help="Python filename in checks/ww1/")
    parser.add_argument("source", help="C++ filename in source/ww1/core/")
    parser.add_argument("list", type=Path, help="mutation list file")
    parser.add_argument("--only", action="append", default=[], metavar="NAME")
    args = parser.parse_args()
    mutations_file = args.list
    if mutations_file.parent == Path(".") and not mutations_file.is_file():
        mutations_file = here / mutations_file
    mutations = [line.split(" ||| ") for line in mutations_file.read_text().splitlines() if line.strip()]
    if args.only:
        available = {name for name, _, _ in mutations}
        unknown = set(args.only) - available
        if unknown:
            parser.error(f"unknown mutations: {', '.join(sorted(unknown))}")
        mutations = [entry for entry in mutations if entry[0] in args.only]
    if not mutations:
        parser.error("no mutations selected")

    check_file = here.parent / args.check
    spec = importlib.util.spec_from_file_location("mutation_check", check_file)
    check = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(check)
    source = (here.parents[2] / "source/ww1/core" / args.source).read_text()

    def port_for(source=None):
        if hasattr(check, "build_port"):
            return check.build_port(source=source)
        return nullcontext(partial(check.port, source=source))

    fixtures = []
    fixtures_from_check = getattr(check, "fixtures", None)
    if fixtures_from_check is None:
        captures = ((label, check.original(path, level, network, seed))
                    for label, path, level, network, seed in check.runs())
    else:
        captures = fixtures_from_check()
    with port_for() as run_port:
        for label, fixture in captures:
            difference = compare(run_port, fixture)
            if difference:
                print(f"Baseline failed on {label}: {difference}", flush=True)
                return 1
            fixtures.append((label, fixture))
            print(f"Baseline matched {label}", flush=True)

    def run_mutation(mutation):
        name, old, new = mutation
        old = old.replace(r"\n", "\n")
        new = new.replace(r"\n", "\n")
        count = source.count(old)
        if count != 1:
            return f"{name}: expected one source match, found {count}", False
        changed = source.replace(old, new)
        try:
            with port_for(changed) as run_port:
                for label, fixture in fixtures:
                    difference = compare(run_port, fixture)
                    if difference:
                        return f"{name}: killed on {label} ({difference})", True
        except (subprocess.CalledProcessError, subprocess.TimeoutExpired) as error:
            return f"{name}: could not finish the check ({error})", False
        return f"{name}: survived all {len(fixtures)} runs", False

    failures = 0
    with ThreadPoolExecutor(max_workers=4) as pool:
        for result, killed in pool.map(run_mutation, mutations):
            print(result, flush=True)
            failures += not killed
    return int(failures != 0)


if __name__ == "__main__":
    raise SystemExit(main())
