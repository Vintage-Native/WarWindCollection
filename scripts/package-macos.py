#!/usr/bin/env python3
"""Stage a local, ad-hoc signed macOS app without relying on the build prefix."""
import argparse
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
TITLES = {
    "WarWind": ("War Wind", "com.warwind.collection"),
    "WarWind-SDL3": ("War Wind", "com.warwind.sdl3"),
    "WarWindII-SDL3": ("War Wind II", "com.warwind2.sdl3"),
    "WarWindII-Enhanced": ("War Wind II Enhanced", "com.warwind2.enhanced"),
}


def output(*command):
    return subprocess.check_output(command, text=True)


def copy(src, dst):
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(src, dst)
    dst.chmod(0o755)


def resigning_step(*args):
    # Relinking the staged copies necessarily changes their signatures. The
    # bundle is published only after signing and strict recursive verification.
    proc = subprocess.run(args, text=True, stderr=subprocess.PIPE)
    for line in proc.stderr.splitlines():
        expected = ("changes being made to the file will invalidate the code signature in:" in line
                    or line.endswith(": replacing existing signature"))
        if proc.returncode or not expected:
            print(line, file=sys.stderr)
    proc.check_returncode()


def bundle_dependencies(binary, staged, contents):
    """Copy non-system dylibs once and resolve their links within Contents."""
    frameworks = contents / "Frameworks"
    notices = contents / "Resources/Licenses"
    notices.mkdir(parents=True)
    copied = {}

    def visit(src, dst, main=False):
        name_options = [] if main else ["-id", "@rpath/" + dst.name]
        paths = re.findall(r"cmd LC_RPATH\s+cmdsize \d+\s+path (.+?) \(offset", output("otool", "-l", src))
        for path in dict.fromkeys(paths):
            if path.startswith("/"):
                name_options.extend(["-delete_rpath", path])
        # The first dylib entry is its install name. Executables have no such entry.
        links = output("otool", "-L", src).splitlines()[1 if main else 2:]
        for line in links:
            dep = line.strip().split(" (compatibility version")[0]
            if not dep or dep.startswith(("/System/", "/usr/lib/")):
                continue
            if dep.startswith("@rpath/"):
                candidates = [src.parent, binary.parent] + [Path(p) for p in paths if p.startswith("/")]
                lib = next((folder / dep[7:] for folder in candidates if (folder / dep[7:]).is_file()), None)
                if lib is None:
                    raise FileNotFoundError(f"{dep} required by {src}")
            else:
                lib = Path(dep.replace("@loader_path", str(src.parent)).replace("@executable_path", str(binary.parent)))
            resolved = lib.resolve(strict=True)
            if resolved not in copied:
                target = frameworks / lib.name
                if target.exists():
                    raise RuntimeError(f"Two libraries share the name {target.name}")
                copied[resolved] = target
                copy(resolved, target)
                for notice in resolved.parent.parent.glob("*"):
                    if notice.is_file() and notice.name.upper().startswith(("LICENSE", "LICENCE", "COPYING")):
                        shutil.copyfile(notice, notices / (target.name + "-" + notice.name))
                visit(resolved, target)
            relative = "@executable_path/../Frameworks/" if main else "@loader_path/"
            name_options.extend(["-change", dep, relative + copied[resolved].name])
        if name_options:
            resigning_step("install_name_tool", *name_options, dst)
        if not main:
            resigning_step("codesign", "--force", "--sign", "-", "--timestamp=none", dst)

    visit(binary, staged, True)
    if any(t.name.startswith("libsmacker") for t in copied.values()):
        license_file = ROOT / "build/libsmacker/COPYING"
        if license_file.is_file():
            shutil.copyfile(license_file, notices / "libsmacker-COPYING")
    return len(copied)


def package(binary, edition):
    title, identifier = TITLES[edition]
    bundle = binary.with_name(edition + ".app")
    # Stage separately, so a failed dependency copy or signature leaves the last
    # working application untouched.
    with tempfile.TemporaryDirectory(dir=binary.parent, prefix=".ww-package-") as temp:
        new = Path(temp) / bundle.name
        contents = new / "Contents"
        app = contents / "MacOS" / edition
        resources = contents / "Resources"
        resources.mkdir(parents=True)
        copy(binary, app)
        shutil.copyfile(ROOT / "assets/launcher/WarWind.icns", resources / "WarWind.icns")
        if edition in ("WarWind", "WarWind-SDL3"):
            shutil.copyfile(binary.parent / "MidiRender.java", resources / "MidiRender.java")
        if edition != "WarWind-SDL3":
            # Use current project resources. An older build may still contain
            # catalogs that the player has since removed.
            shutil.copytree(ROOT / "assets/fonts", resources / "fonts")
            (resources / "lang").mkdir()
            for catalog in (ROOT / "assets/ww2/lang").glob("*.po"):
                shutil.copyfile(catalog, resources / "lang" / catalog.name)
        info = dict(CFBundleExecutable=edition, CFBundleName=title, CFBundleDisplayName=title,
                    CFBundleIdentifier=identifier, CFBundlePackageType="APPL", CFBundleVersion="1",
                    CFBundleShortVersionString="1.0", NSHighResolutionCapable=True,
                    CFBundleIconFile="WarWind.icns", CFBundleDevelopmentRegion="en",
                    CFBundleInfoDictionaryVersion="6.0")
        (contents / "Info.plist").write_bytes(plistlib.dumps(info))
        count = bundle_dependencies(binary, app, contents)
        resigning_step("codesign", "--force", "--sign", "-", "--timestamp=none", new)
        subprocess.run(["codesign", "--verify", "--deep", "--strict", new], check=True)
        previous = Path(temp) / "previous.app"
        if bundle.exists():
            original = plistlib.loads((bundle / "Contents/Info.plist").read_bytes())
            if bundle.is_symlink() or original.get("CFBundleIdentifier") != identifier:
                raise RuntimeError(f"Unexpected existing application at {bundle}")
            bundle.rename(previous)
        try:
            new.rename(bundle)
        except OSError:
            if previous.exists():
                previous.rename(bundle)
            raise
        print(f"Packaged {bundle} with {count} local libraries, re-signed and verified")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("edition", choices=TITLES)
    args = parser.parse_args()
    package(args.binary.resolve(strict=True), args.edition)
