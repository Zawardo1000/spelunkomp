#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp; from cps2recomp: https://github.com/tmcleroy/cps2recomp
#
# Writes dat/spelunkomp.dat: a ROM manager's list (Logiqx XML, as clrmamepro and ROMVault read it) of every ROM set the
# games play and of each file in it the port reads, with its size, CRC32 and SHA-1. games/<id>/game.cfg gives the sets
# (rom_set, rom_parent) and their files' names and CRCs (the "file:crc" words of program, nand, sound, sprites, tiles
# and the other keys the loaders read); the sizes and SHA-1s come from the list as it is (a file it has already), else
# from MAME's own list (`mame -listxml`), else from the files themselves in a folder of ROM sets. A clone names its
# parent (cloneof, romof), and a file it shares with the parent names the parent's file (merge), as MAME's list does,
# so split, merged and non-merged sets all check. The PGM BIOS (pgm), which DoDonPachi II reads, is listed as a BIOS
# set (isbios), as MAME lists it.
#   tools/romdat.py [--roms FOLDER]             write dat/spelunkomp.dat (FOLDER: where the sets are, ../cv1k-roms)
#   tools/romdat.py --out PATH [--version VER]  write the dat for VER (default: VERSION) to PATH, needing no MAME or ROMs
#   tools/romdat.py --check                     only say whether it is as the games list their sets, needing no MAME and no set (CI)
import glob
import hashlib
import os
import re
import subprocess
import sys
import xml.etree.ElementTree as ET
import zipfile
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.chdir(ROOT)

OUT = os.path.join(ROOT, "dat", "spelunkomp.dat")
HOME = "https://github.com/tmcleroy/spelunkomp"
# The game.cfg keys that name files (the ones runtime/romset*.cpp reads)
FILE_KEYS = ("bios", "program", "program2", "nand", "sound", "sound2", "sprites", "tiles", "chars_region", "tiles_low", "tiles0", "tiles1", "tiles2", "sprite_pixels", "sprite_masks",
             "samples", "nvram", "eeprom", "layer0", "layer1", "layer2", "layer2_high", "z80", "arm_internal",
             "arm_external", "text", "data",
             "sprite_table", "sound_b", "chars", "flash")
WORD = re.compile(r"^[^\s:]+:[0-9a-fA-F]{8}(@[0-9a-fA-F]+)?$")


def config(path):
    out = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line and not line.startswith("#") and "=" in line:
                key, _, value = line.partition("=")
                out.setdefault(key.strip(), value.strip())
    return out


def files(text):
    """game.cfg's "name:crc[@offset] name:crc ..." as (name, crc) pairs"""
    out = []
    for word in text.split():
        name, _, crc = word.partition(":")
        out.append((name, crc.split("@")[0].lower()))
    return out


def sets():
    """Every set the games play: name -> {description, parent, author, files: [(name, crc)]}"""
    found = {}
    for path in sorted(glob.glob(os.path.join(ROOT, "games", "*", "game.cfg"))):
        cfg = config(path)
        for key, value in cfg.items():
            # (a new key that names files must be added to FILE_KEYS, or its files would be left out; program_regions names other
            # sets' files that do in place of this one's)
            if key not in FILE_KEYS and any(WORD.match(word) for word in value.split()) and not key.startswith(("side_art", "board_option")) and key != "program_regions":
                sys.exit("romdat.py: %s: %s names files but is not in FILE_KEYS" % (path, key))
        one = found.setdefault(cfg["rom_set"], {"description": cfg.get("rom_name", cfg.get("name", "")),
                                                "parent": cfg.get("rom_parent", ""), "author": cfg.get("mod_author", ""),
                                                "released": cfg.get("released", ""), "files": []})
        for key in FILE_KEYS:
            for name, crc in files(cfg.get(key, "")):
                same = [f for f in one["files"] if f[0] == name]
                if same and same[0][1] != crc:
                    sys.exit("romdat.py: set %s has two files %s, CRCs %s and %s" % (cfg["rom_set"], name, same[0][1], crc))
                if not same:
                    one["files"].append((name, crc))
    return found


def mame(names):
    """MAME's list of these sets: name -> {cloneof, romof, isbios, description, year, manufacturer, roms: [attrs]}"""
    out = {}
    try:
        # (only the names MAME has: it stops at one it does not)
        have = {line.split()[0] for line in subprocess.run(["mame", "-listfull"], capture_output=True, text=True).stdout.splitlines()[1:]
                if line.strip()}
        names = sorted(name for name in names if name in have)
        text = subprocess.run(["mame", "-listxml"] + names, capture_output=True, text=True).stdout if names else ""
    except OSError:
        return out
    if "<machine" not in text:
        return out
    for machine in ET.fromstring(text).iter("machine"):
        if machine.get("isdevice") == "yes":
            continue
        out[machine.get("name")] = {
            "cloneof": machine.get("cloneof", ""),
            "romof": machine.get("romof", ""),
            "isbios": machine.get("isbios", ""),
            "description": machine.findtext("description", ""),
            "year": machine.findtext("year", ""),
            "manufacturer": machine.findtext("manufacturer", ""),
            "roms": [dict(rom.attrib) for rom in machine.iter("rom") if rom.get("crc")],
        }
    return out


def scan(folder, wanted):
    """The size and SHA-1 of each file with a CRC wanted, from the zips and folders of ROM sets under the folder"""
    out = {}

    def take(data):
        crc = "%08x" % zlib.crc32(data)
        if crc in wanted and crc not in out:
            out[crc] = (str(len(data)), hashlib.sha1(data).hexdigest())

    for top, dirs, names in os.walk(folder):
        dirs[:] = [d for d in dirs if not d.startswith(".")]
        for name in names:
            path = os.path.join(top, name)
            if name.endswith(".zip"):
                try:
                    with zipfile.ZipFile(path) as z:
                        for info in z.infolist():
                            if "%08x" % info.CRC in wanted and "%08x" % info.CRC not in out:
                                take(z.read(info))
                except (zipfile.BadZipFile, OSError):
                    pass
    return out


def known():
    """The list as it is, as mame() gives MAME's: what a set has already (its parents, description, year and maker, and
    its files' sizes and SHA-1s), for the sets MAME is not asked of"""
    out = {}
    if os.path.exists(OUT):
        for game in ET.parse(OUT).getroot().iter("game"):
            out[game.get("name")] = {
                "cloneof": game.get("cloneof", ""),
                "romof": game.get("romof", ""),
                "isbios": game.get("isbios", ""),
                "description": game.findtext("description", ""),
                "year": game.findtext("year", ""),
                "manufacturer": game.findtext("manufacturer", ""),
                "roms": [dict(rom.attrib) for rom in game.iter("rom")],
            }
    return out


def esc(text):
    return text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace('"', "&quot;")


def default_version():
    with open(os.path.join(ROOT, "VERSION"), encoding="utf-8") as f:
        return f.read().strip()


def build(check, roms, version):
    found = sets()
    listed = {} if check else mame(set(found) | {s["parent"] for s in found.values() if s["parent"]})
    # (and the parents MAME names that game.cfg does not)
    more = {m[key] for m in listed.values() for key in ("cloneof", "romof") if m[key] and m[key] not in listed}
    if more:
        listed.update(mame(more))
    # (the sets MAME did not give, as the list has them from before)
    for name, machine in known().items():
        listed.setdefault(name, machine)
    # (the parents: MAME's, else game.cfg's rom_parent for a set MAME does not have)
    parents = {}
    for name, one in found.items():
        machine = listed.get(name)
        if machine is not None:
            one["cloneof"], one["romof"] = machine["cloneof"], machine["romof"]
        else:
            one["cloneof"] = one["romof"] = one["parent"]
        for parent in {one["cloneof"], one["romof"]} - {""}:
            if parent not in found:
                parents.setdefault(parent, [])
    # (a file is named as MAME names it in that set, where game.cfg's name is another: the port finds a file by its CRC,
    # and a ROM manager should not rename a set's files that MAME reads)
    for name, one in found.items():
        named = {}
        for attrs in listed.get(name, {}).get("roms", []):
            named.setdefault(attrs["crc"], []).append(attrs["name"])
        cfg_names = {file for file, _ in one["files"]}
        taken, files_ = set(), []
        for file, crc in one["files"]:
            if file not in named.get(crc, [file]):
                file = next((other for other in named[crc] if other not in taken and other not in cfg_names), file)
            taken.add(file)
            files_.append((file, crc))
        one["files"] = files_
    # (each file of a set with a parent: the name of the parent's file it merges, as MAME's list has it, else by CRC)
    merges = {}
    for name, one in found.items():
        parent = one["romof"]
        if not parent:
            continue
        theirs = listed.get(parent, {}).get("roms", [])
        mine = listed.get(name, {}).get("roms", [])
        for file, crc in one["files"]:
            own = [a for a in mine if a["crc"] == crc and a["name"] == file] or [a for a in mine if a["crc"] == crc]
            if own:
                merge = own[0].get("merge")
            else:
                merge = next((a["name"] for a in theirs if a["crc"] == crc), None)
            if merge:
                merges[(name, file)] = merge
    # (the parents the games do not play: their files that the clones share; and the shared files a played parent lacks)
    for parent in parents:
        machine = listed.get(parent)
        if not machine:
            sys.exit("romdat.py: %s, a parent set, is not in MAME's list or the list as it is: run with MAME" % parent)
        found[parent] = {"description": machine["description"], "parent": "", "author": "", "released": "", "cloneof": "",
                         "romof": machine["romof"], "files": []}
    for (name, file), merge in sorted(merges.items()):
        parent = found[name]["romof"]
        crc = next(c for f, c in found[name]["files"] if f == file)
        if not any(f == merge for f, _ in found[parent]["files"]):
            found[parent]["files"].append((merge, crc))
    hashes = {}
    for name in found:
        for attrs in listed.get(name, {}).get("roms", []):
            hashes.setdefault(attrs["crc"], (attrs.get("size"), attrs.get("sha1")))
    missing = {crc for one in found.values() for _, crc in one["files"] if crc not in hashes}
    if missing and not check:
        for crc, value in scan(roms, missing).items():
            hashes[crc] = value
        missing -= set(hashes)
    if missing:
        sets_ = sorted({name for name, one in found.items() for _, crc in one["files"] if crc in missing})
        sys.exit("romdat.py: no size or SHA-1 for %d files (sets %s): run tools/romdat.py with MAME, and the sets in "
                 "--roms FOLDER" % (len(missing), ", ".join(sets_)))

    lines = ['<?xml version="1.0" encoding="UTF-8"?>',
             '<!DOCTYPE datafile PUBLIC "-//Logiqx//DTD ROM Management Datafile//EN" "http://www.logiqx.com/Dats/datafile.dtd">',
             "<!-- Made by tools/romdat.py from games/*/game.cfg: change those, not this. -->",
             "<datafile>", "\t<header>", "\t\t<name>Spelunkomp</name>",
             "\t\t<description>Spelunkomp: the ROM sets its games play, and the files it reads of each</description>",
             "\t\t<version>%s</version>" % esc(version),
             "\t\t<author>tmcleroy</author>",
             "\t\t<homepage>%s</homepage>" % HOME, "\t\t<url>%s</url>" % HOME, "\t</header>"]
    for name in sorted(found):
        one = found[name]
        machine = listed.get(name, {})
        head = '\t<game name="%s"' % esc(name)
        if machine.get("isbios") == "yes":
            head += ' isbios="yes"'
        if one["cloneof"]:
            head += ' cloneof="%s"' % esc(one["cloneof"])
        if one["romof"]:
            head += ' romof="%s"' % esc(one["romof"])
        lines.append(head + ">")
        lines.append("\t\t<description>%s</description>" % esc(machine.get("description") or one["description"]))
        year = machine.get("year", "") or one["released"][:4]
        maker = machine.get("manufacturer") or one["author"]
        if year:
            lines.append("\t\t<year>%s</year>" % esc(year))
        if maker:
            lines.append("\t\t<manufacturer>%s</manufacturer>" % esc(maker))
        for file, crc in one["files"]:
            size, sha1 = hashes[crc]
            rom = '\t\t<rom name="%s"' % esc(file)
            if (name, file) in merges:
                rom += ' merge="%s"' % esc(merges[(name, file)])
            lines.append(rom + ' size="%s" crc="%s" sha1="%s"/>' % (size, crc, sha1))
        lines.append("\t</game>")
    lines.append("</datafile>")
    return "\n".join(lines) + "\n", len(found), sum(len(one["files"]) for one in found.values())


def check_parents(dat):
    """Each game.cfg whose set is a clone names its parent (rom_parent): the port looks in that zip for the files a split
    set leaves out, and for the whole game in a merged collection"""
    parents = {game.get("name"): game.get("cloneof", "") for game in ET.fromstring(dat.encode("utf-8")).iter("game")}
    wrong = []
    for path in sorted(glob.glob(os.path.join(ROOT, "games", "*", "game.cfg"))):
        cfg = config(path)
        parent = parents.get(cfg["rom_set"], "")
        if parent and parent not in cfg.get("rom_parent", "").split():
            wrong.append("%s: rom_parent is \"%s\", and %s's parent is %s" %
                         (os.path.relpath(path, ROOT), cfg.get("rom_parent", ""), cfg["rom_set"], parent))
    if wrong:
        sys.exit("romdat.py: " + "\n".join(wrong))


def main():
    args = sys.argv[1:]
    check = "--check" in args
    roms = os.path.join(ROOT, "..", "cv1k-roms")
    if "--roms" in args:
        roms = args[args.index("--roms") + 1]
    out = args[args.index("--out") + 1] if "--out" in args else None
    version = args[args.index("--version") + 1] if "--version" in args else default_version()
    text, count, total = build(check or bool(out), roms, version)
    check_parents(text)
    if out:
        parent = os.path.dirname(os.path.abspath(out))
        if parent:
            os.makedirs(parent, exist_ok=True)
        with open(out, "w", encoding="utf-8") as f:
            f.write(text)
        return
    if check:
        try:
            with open(OUT, encoding="utf-8") as f:
                same = f.read() == text
        except OSError:
            same = False
        if not same:
            sys.exit("romdat.py: dat/spelunkomp.dat is not as the games list their sets: run tools/romdat.py")
        print("romdat.py: dat/spelunkomp.dat is as the games list their sets")
        return
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8") as f:
        f.write(text)
    print("romdat.py: wrote dat/spelunkomp.dat, %d sets, %d files" % (count, total))


main()
