#!/usr/bin/env python3
"""Check each title's portable core, Enhanced isolation and CMake source lists."""
from pathlib import Path
import re
import sys

SOURCE = Path(__file__).resolve().parents[1] / 'source'
INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^">]+)[">]')
PLATFORM = re.compile(r'(?:^|/)(?:SDL|sdl3/|(?:windows|winuser|ddraw|dsound|mmsystem|unistd|pthread|dlfcn|winsock2)\.h$|(?:sys|Cocoa|AppKit|X11)/)', re.I)
HOOKS = {'g_canvas_observer': 'CanvasObserver', 'g_game_text': 'GameTextSource'}


def verify(title, source=SOURCE):
    root = source / title
    other = 'ww2' if title == 'ww1' else 'ww1'
    exe = {'ww1': 'WarWind-SDL3', 'ww2': 'WarWindII-SDL3'}[title]
    for name in ('core/level.cpp', 'sdl3/main.cpp', 'sdl3/run.cpp', 'CMakeLists.txt'):
        if not (root / name).is_file():
            raise SystemExit(f'Missing boundary check input: {root / name}')
    shared = source / 'shared'
    if not (shared / 'installations.hpp').is_file():
        raise SystemExit(f'Missing boundary check input: {shared / "installations.hpp"}')
    for f in sorted([*root.rglob('*'), *shared.rglob('*')]):
        if f.suffix not in ('.h', '.hpp', '.cpp', '.inc'):
            continue
        parts = f.relative_to(source).parts
        portable = parts[0] == 'shared' or parts[1] == 'core'
        path = f.relative_to(source)
        for number, line in enumerate(f.read_text().splitlines(), 1):
            if '#' not in line and 'g_canvas_observer' not in line and 'g_game_text' not in line:
                continue
            origin = f'{path}:{number}'
            include = INCLUDE.match(line)
            if include:
                name = include.group(1).replace('\\', '/')
                components = name.split('/')
                if portable and PLATFORM.search(name):
                    yield f'{origin}: platform header in core: {name}'
                if other in components or (parts[0] == 'shared' and title in components):
                    yield f'{origin}: cross-title dependency: {name}'
                if 'enhanced' not in parts and 'enhanced/' in name:
                    yield f'{origin}: Enhanced header outside Enhanced: {name}'
            if 'enhanced' in parts or title != 'ww2':
                continue
            for var, kind in HOOKS.items():
                if var in line and not re.match(
                    rf'^\s*(?:inline {kind}\* {var} = nullptr;$|if \({var}\)(?:\s|$)|{var}->[a-z_]+\()', line):
                    yield f'{origin}: unexpected use of {var}'

    cmake = (root / 'CMakeLists.txt').read_text()
    for target in (f'{title}_core', f'{title}_frontend', exe):
        definition = re.search(r'add_(?:library|executable)\(' + re.escape(target) + r'\s+([^)]*)\)', cmake)
        if not definition:
            yield f'{title}: missing CMake target {target}'
        elif 'enhanced/' in definition[1]:
            yield f'{target}: Enhanced sources must live on dedicated targets'
        for link in re.findall(r'target_link_libraries\(' + re.escape(target) + r'\s+([^)]*)\)', cmake):
            if other + '_' in link:
                yield f'{target}: cross-title link'
            if target == title + '_core' and 'SDL' in link:
                yield f'{target}: portable core links SDL'


if __name__ == '__main__':
    titles = sys.argv[1:] or ['ww1', 'ww2']
    if any(t not in ('ww1', 'ww2') for t in titles):
        raise SystemExit('usage: check-boundaries.py [ww1] [ww2]')
    errors = [message for title in titles for message in verify(title)]
    if errors:
        raise SystemExit('\n'.join(errors))
    print('Portable core and Enhanced boundaries passed for ' + ', '.join(titles))
