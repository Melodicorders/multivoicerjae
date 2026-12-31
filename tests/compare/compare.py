#!/usr/bin/env python3
# Copyright 2026 Jae
# SPDX-License-Identifier: GPL-3.0-or-later

"""Proves that the current code behaves exactly like the reference version.

Bugs fixed since are fixed in the reference too, by the patches in fixes/, so
that nothing else can change along with them. Both are built with strict
floating point and given the same scenes; every sample, saved byte, parameter
and window value must match.

    python3 tests/compare/compare.py [--scene NAME] [--current-flags "..."]
    python3 tests/compare/compare.py --sanitize | --speed | --coverage

Needs the patched DPF sources: run "cmake -B build" once.
"""

import argparse
import array
import concurrent.futures as futures
import math
import os
import pathlib
import resource
import shlex
import shutil
import subprocess
import sys
import time

REFERENCE = "ed37903"
ROOT = pathlib.Path(__file__).resolve().parents[2]
TESTS = ROOT / "tests" / "compare"
WORK = ROOT / "build" / "compare"
DPF = ROOT / "build" / "_deps" / "dpf-src"
OUTPUTS = ["audio.f32", "states.txt", "parameters.txt", "tail.txt", "window.txt"]
STRICT = ["-O2", "-ffp-model=strict"]
RELEASE = ["-O3", "-DNDEBUG", "-ffast-math"]
REFERENCE_FLAG = "-DMULTIVOICER_REFERENCE"  # the window is linked by the old names
CXX = os.environ.get("CXX", "clang++")
JOBS = os.cpu_count() or 4


def run(command, **kwargs):
    done = subprocess.run(command, capture_output=True, text=True, **kwargs)
    if done.returncode:
        sys.exit(f"failed: {shlex.join(map(str, command))}\n{done.stderr[-4000:]}")
    return done


def reference_source():
    target = WORK / "reference"
    shutil.rmtree(target, ignore_errors=True)
    target.mkdir(parents=True)
    archive = subprocess.run(["git", "-C", ROOT, "archive", REFERENCE, "source"],
                             capture_output=True, check=True).stdout
    subprocess.run(["tar", "-x", "-C", target], input=archive, check=True)
    for patch in sorted((TESTS / "fixes").glob("*.patch")):
        run(["patch", "-p1", "-d", target, "-i", patch])
    return target / "source"


def build(source, name, flags, link_flags=()):
    """Builds scene_player against the plugin code in `source`."""
    out = WORK / name
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    units = sorted(p for p in source.rglob("*.cc") if not p.name.endswith("_test.cc"))
    units += [p for p in [source / "Multivoicer.cpp"] if p.exists()]
    units += [TESTS / n for n in ("player.cc", "scenes.cc", "scene_player.cc")]
    units.append(DPF / "distrho" / "src" / "DistrhoPlugin.cpp")
    includes = [source, source / "plugin", ROOT, DPF / "distrho",
                DPF / "distrho" / "src", DPF / "dgl"]
    base = [CXX, "-std=c++17", "-D_USE_MATH_DEFINES", "-DDISTRHO_PLUGIN_TARGET_STATIC",
            *flags, *(f"-I{p}" for p in includes)]
    objects = [out / f"{i}_{u.stem}.o" for i, u in enumerate(units)]
    with futures.ThreadPoolExecutor(JOBS) as pool:
        list(pool.map(lambda pair: run(base + ["-c", pair[0], "-o", pair[1]]),
                      zip(units, objects)))
    player = out / "scene_player"
    run([CXX, *flags, *link_flags, *objects, "-o", player])
    return player


def play(player, scene, env=None):
    out = player.parent / "out" / scene
    out.mkdir(parents=True, exist_ok=True)
    done = subprocess.run([player, scene, out], capture_output=True, text=True, env=env)
    if done.returncode or "runtime error" in done.stderr:
        return out, f"{scene}: exit {done.returncode}\n{done.stderr[-3000:]}"
    return out, None


def non_finite(scene, audio):
    """A NaN equals a NaN, so output holding one proves nothing."""
    samples = array.array("f", audio.read_bytes())
    bad = [i for i, x in enumerate(samples) if not math.isfinite(x)]
    if bad:
        return f"{scene}: {len(bad)} samples are not finite, the first is {bad[0] // 2}"
    return None


def first_difference(scene, name, old, new):
    a, b = old.read_bytes(), new.read_bytes()
    if a == b:
        return None
    if name.endswith(".f32"):
        x, y = array.array("f", a), array.array("f", b)
        for i, (p, q) in enumerate(zip(x, y)):
            if p.hex() != q.hex():
                side = "left" if i % 2 == 0 else "right"
                return f"{scene} {name}: sample {i // 2} {side}: {p!r} became {q!r}"
        return f"{scene} {name}: length {len(x) // 2} became {len(y) // 2}"
    for n, (p, q) in enumerate(zip(a.splitlines(), b.splitlines()), 1):
        if p != q:
            at = next((i for i, (c, d) in enumerate(zip(p, q)) if c != d), min(len(p), len(q)))
            return (f"{scene} {name}: line {n}, column {at}: "
                    f"{p[at:at + 40]!r} became {q[at:at + 40]!r}")
    return f"{scene} {name}: number of lines differs"


def scene_names(player, wanted):
    # a coverage build would otherwise leave default.profraw in the working folder
    env = dict(os.environ, LLVM_PROFILE_FILE=str(player.parent / "list.profraw"))
    names = run([player, "--list"], env=env).stdout.split()
    if wanted:
        if wanted not in names:
            sys.exit(f"no scene {wanted}; scenes: {' '.join(names)}")
        return [wanted]
    return names


def compare(args):
    with futures.ThreadPoolExecutor(2) as pool:
        old = pool.submit(build, reference_source(), "old", [*STRICT, REFERENCE_FLAG])
        new = pool.submit(build, ROOT / "source", "new",
                          shlex.split(args.current_flags) if args.current_flags else STRICT)
        old, new = old.result(), new.result()
    names = scene_names(new, args.scene)
    problems = []
    with futures.ThreadPoolExecutor(JOBS) as pool:
        results = list(pool.map(lambda s: (s, play(old, s), play(new, s)), names))
    for scene, (old_out, old_error), (new_out, new_error) in results:
        if old_error or new_error:
            problems.append(old_error or new_error)
            continue
        broken = non_finite(scene, new_out / "audio.f32")
        if broken:
            problems.append(broken)
        for name in OUTPUTS:
            difference = first_difference(scene, name, old_out / name, new_out / name)
            if difference:
                problems.append(difference)
    if problems:
        print("\n".join(problems))
        sys.exit(1)
    print(f"{len(names)} scenes identical")


def sanitize(args):
    flags = ["-O1", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined"]
    player = build(ROOT / "source", "sanitize", flags)
    names = scene_names(player, args.scene)
    with futures.ThreadPoolExecutor(JOBS) as pool:
        errors = [e for _, e in pool.map(lambda s: play(player, s), names) if e]
    if errors:
        print("\n".join(errors))
        sys.exit(1)
    print(f"{len(names)} scenes clean")


def speed(args):
    with futures.ThreadPoolExecutor(2) as pool:
        old = pool.submit(build, reference_source(), "old-release", [*RELEASE, REFERENCE_FLAG])
        new = pool.submit(build, ROOT / "source", "new-release", RELEASE)
        old, new = old.result(), new.result()
    scene = args.scene or "full"
    best = {old: float("inf"), new: float("inf")}
    for _ in range(args.runs):
        for player in (old, new):
            before = resource.getrusage(resource.RUSAGE_CHILDREN)
            _, error = play(player, scene)
            after = resource.getrusage(resource.RUSAGE_CHILDREN)
            if error:
                sys.exit(error)
            used = (after.ru_utime - before.ru_utime
                    + after.ru_stime - before.ru_stime)
            best[player] = min(best[player], used)
    ratio = best[new] / best[old]
    print(f"{scene}: reference {best[old]:.3f} s, current {best[new]:.3f} s, ratio {ratio:.3f}")
    sys.exit(1 if ratio > 1.05 else 0)


def coverage(args):
    flags = ["-O0", "-fprofile-instr-generate", "-fcoverage-mapping"]
    player = build(ROOT / "source", "coverage", flags)
    names = scene_names(player, args.scene)

    def one(scene):
        env = dict(os.environ, LLVM_PROFILE_FILE=str(player.parent / f"{scene}.profraw"))
        return play(player, scene, env)[1]

    with futures.ThreadPoolExecutor(JOBS) as pool:
        errors = [e for e in pool.map(one, names) if e]
    if errors:
        sys.exit("\n".join(errors))
    merged = player.parent / "all.profdata"
    run(["xcrun", "llvm-profdata", "merge", "-o", merged,
         *player.parent.glob("*.profraw")])
    sources = [p for p in (ROOT / "source").rglob("*")
               if p.suffix in (".h", ".hpp", ".cc", ".cpp") and p.name != "Font.hpp"]
    common = [str(player), f"-instr-profile={merged}", *map(str, sources)]
    print(run(["xcrun", "llvm-cov", "report", *common]).stdout)
    (player.parent / "uncovered.txt").write_text(
        run(["xcrun", "llvm-cov", "show", "-show-line-counts-or-regions", *common]).stdout)
    print(f"annotated source: {player.parent / 'uncovered.txt'}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--scene")
    parser.add_argument("--current-flags")
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--speed", action="store_true")
    parser.add_argument("--coverage", action="store_true")
    parser.add_argument("--runs", type=int, default=15)
    args = parser.parse_args()
    if not DPF.exists():
        sys.exit('DPF sources are missing: run "cmake -B build" first')
    started = time.time()
    try:
        if args.sanitize:
            sanitize(args)
        elif args.speed:
            speed(args)
        elif args.coverage:
            coverage(args)
        else:
            compare(args)
    finally:
        print(f"({time.time() - started:.0f} s)", file=sys.stderr)


if __name__ == "__main__":
    main()
