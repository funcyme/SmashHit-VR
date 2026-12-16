#!/usr/bin/env python3

import argparse
import re
import sys
import zipfile

ROOM_RE = re.compile(r"<room\b[^>]*?/>")
TYPE_RE = re.compile(r'\btype="([^"]*)"')


def copy_info(src: zipfile.ZipInfo, name: str) -> zipfile.ZipInfo:
    """New ZipInfo preserving metadata needed for reads (compression, time, attrs)."""
    info = zipfile.ZipInfo(name, date_time=src.date_time)
    info.compress_type = src.compress_type
    info.create_system = src.create_system
    info.external_attr = src.external_attr
    return info


def room_type(element: str) -> str:
    m = TYPE_RE.search(element)
    return m.group(1) if m else ""


def detect_line_style(room_lines):
    """Indent and line ending from the first room line in the VR file."""
    first = room_lines[0]
    stripped = first.lstrip(" \t")
    indent = first[: len(first) - len(stripped)]
    eol = "\n"
    if stripped.endswith("\r\n"):
        eol = "\r\n"
    elif stripped.endswith("\r"):
        eol = "\r"
    return indent, eol


def merge_level_xml(vr_text: str, android_text: str):
    """Insert into VR text any <room> entries present only in the Android version.

    Returns (new_text, [added types]) or (None, []) when the merge is not safe
    (e.g. VR rooms differ from Android by more than missing entries) — then the
    caller keeps the original VR.
    """
    vr_lines = vr_text.splitlines(keepends=True)
    vr_room_idx = [i for i, ln in enumerate(vr_lines) if ROOM_RE.search(ln)]
    if not vr_room_idx:
        return None, []
    android_rooms = ROOM_RE.findall(android_text)
    if not android_rooms:
        return None, []

    vr_types = [room_type(vr_lines[i]) for i in vr_room_idx]
    vr_set = set(vr_types)
    android_types = [room_type(el) for el in android_rooms]

    # Safe merge only when VR rooms are a subsequence of Android rooms
    # (same order, no changes to existing rooms).
    if [t for t in android_types if t in vr_set] != vr_types:
        return None, []
    missing = [(t, el) for t, el in zip(android_types, android_rooms) if t not in vr_set]
    if not missing:
        return vr_text, []

    indent, eol = detect_line_style([vr_lines[i] for i in vr_room_idx])
    vr_iter = iter(vr_room_idx)
    merged_rooms = []
    added = []
    for typ, element in zip(android_types, android_rooms):
        if typ in vr_set:
            merged_rooms.append(vr_lines[next(vr_iter)])
        else:
            merged_rooms.append(f"{indent}{element.strip()}{eol}")
            added.append(typ)

    merged = (
        vr_lines[: vr_room_idx[0]] + merged_rooms + vr_lines[vr_room_idx[-1] + 1 :]
    )
    # Final check: room order must match Android exactly.
    if [room_type(ln) for ln in merged_rooms] != android_types:
        return None, []
    return "".join(merged), added


def parse_args(argv=None):
    p = argparse.ArgumentParser(
        description="Patch the VR APK with missing assets from the Android build."
    )
    p.add_argument("apk_vr", help="input VR APK")
    p.add_argument("apk_android", help="input Android APK")
    p.add_argument("apk_output", help="output patched VR APK")
    return p.parse_args(argv)


def main(argv=None) -> int:
    args = parse_args(argv)
    try:
        vr = zipfile.ZipFile(args.apk_vr, "r")
        android = zipfile.ZipFile(args.apk_android, "r")
    except FileNotFoundError as e:
        print(f"error: file not found: {e.filename}", file=sys.stderr)
        return 2
    except zipfile.BadZipFile as e:
        print(f"error: corrupt APK: {e}", file=sys.stderr)
        return 2

    with vr, android:
        vr_names = set(vr.namelist())
        android_names = set(android.namelist())

        added, added_bytes = 0, 0
        merged_levels = {}
        skipped_levels = []
        out = zipfile.ZipFile(args.apk_output, "w", allowZip64=True)
        with out:
            for name in vr.namelist():
                data = vr.read(name)
                info = copy_info(vr.getinfo(name), name)
                # Surgical level merge: only append missing rooms.
                if (name.startswith("assets/levels/") and name.endswith(".xml.mp3")
                        and name in android_names):
                    android_data = android.read(name)
                    if data != android_data:
                        vr_text = data.decode("utf-8")
                        android_text = android_data.decode("utf-8")
                        merged_text, rooms = merge_level_xml(vr_text, android_text)
                        if merged_text is None:
                            skipped_levels.append(name)
                        else:
                            data = merged_text.encode("utf-8")
                            if rooms:
                                merged_levels[name] = rooms
                out.writestr(info, data)

            # Missing entries: only under assets/ (lib/ code, res/ resources, and
            # signatures are platform-specific and intentionally stay VR).
            for name in sorted(android_names - vr_names):
                if not name.startswith("assets/"):
                    continue
                data = android.read(name)
                out.writestr(copy_info(android.getinfo(name), name), data)
                added += 1
                added_bytes += len(data)

    print(f"VR:      {args.apk_vr} ({len(vr_names)} entries)")
    print(f"Android: {args.apk_android} ({len(android_names)} entries)")
    print(f"Wrote:   {args.apk_output}")
    print(f"Added missing assets: {added} ({added_bytes / 1048576:.1f} MB)")
    for name in sorted(merged_levels):
        print(f"  merge {name}: +{', '.join(merged_levels[name])}")
    for name in sorted(skipped_levels):
        print(f"  WARNING: {name} differs by more than missing rooms - kept VR version")
    print("WARNING: APK signature is invalidated - use only as game.apk in SmashHit-VR, do not install.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
