#!/usr/bin/env python3
"""Print and check the metadata that really went into the AS5 PKG.

Reads sce_sys/param.sfo and the param.sfo stored inside the built PKG, prints
every entry, and compares APP_VER / VERSION / TITLE_ID / CONTENT_ID with the
values the Makefile derived from AS5_VERSION. Exits non-zero on a mismatch so
a PKG carrying the wrong version is never uploaded.
"""
import argparse
import struct
import sys

SFO_MAGIC = b"\x00PSF"
PKG_MAGIC = b"\x7fCNT"
PARAM_SFO_ID = 0x1000


def parse_sfo(data):
    if len(data) < 20 or data[:4] != SFO_MAGIC:
        raise ValueError("not a param.sfo (bad magic)")
    _version, key_tab, data_tab, count = struct.unpack_from("<IIII", data, 4)
    if 20 + count * 16 > len(data) or key_tab > len(data) or data_tab > len(data):
        raise ValueError("param.sfo index is truncated")
    entries = {}
    for i in range(count):
        key_off, fmt, length, _max_len, data_off = struct.unpack_from("<HHIII", data, 20 + i * 16)
        ks = key_tab + key_off
        ke = data.find(b"\x00", ks)
        if ke < 0:
            raise ValueError("param.sfo key table is truncated")
        key = data[ks:ke].decode("utf-8", "replace")
        ds = data_tab + data_off
        raw = data[ds:ds + length]
        if len(raw) != length:
            raise ValueError("param.sfo value for %s is truncated" % key)
        if fmt == 0x0404:
            entries[key] = struct.unpack("<I", raw[:4])[0] if length >= 4 else None
        else:
            entries[key] = raw.split(b"\x00", 1)[0].decode("utf-8", "replace")
    return entries


def sfo_from_pkg(path):
    """Returns (header content id, param.sfo bytes or None, reason when None)."""
    with open(path, "rb") as f:
        pkg = f.read()
    if pkg[:4] != PKG_MAGIC:
        raise ValueError("%s is not a PS4 PKG (bad magic)" % path)
    entry_count, = struct.unpack_from(">I", pkg, 0x10)
    table_off, = struct.unpack_from(">I", pkg, 0x18)
    content_id = pkg[0x40:0x40 + 36].split(b"\x00", 1)[0].decode("ascii", "replace")
    if entry_count > 100000 or table_off + entry_count * 32 > len(pkg):
        return content_id, None, "PKG entry table is out of range"
    for i in range(entry_count):
        eid, _name_off, flags1, _flags2, off, size = struct.unpack_from(">IIIIII", pkg, table_off + i * 32)
        if eid != PARAM_SFO_ID:
            continue
        if flags1 & 0x80000000:
            return content_id, None, "the param.sfo entry in the PKG is encrypted"
        if off + size > len(pkg):
            return content_id, None, "the param.sfo entry points outside the PKG"
        return content_id, pkg[off:off + size], None
    return content_id, None, "no param.sfo entry in the PKG"


def show(label, entries):
    print("%s:" % label)
    for k in sorted(entries):
        print("  %-20s %s" % (k, entries[k]))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--sfo", required=True)
    ap.add_argument("--pkg", required=True)
    ap.add_argument("--version", required=True, help="AS5_VERSION from the Makefile")
    ap.add_argument("--app-ver", required=True)
    ap.add_argument("--title-id", required=True)
    ap.add_argument("--content-id", required=True)
    a = ap.parse_args()
    expected = {"APP_VER": a.app_ver, "VERSION": a.app_ver, "TITLE_ID": a.title_id, "CONTENT_ID": a.content_id}
    errors = []

    with open(a.sfo, "rb") as f:
        src = parse_sfo(f.read())
    show("sce_sys/param.sfo (packaged input)", src)
    for k, v in expected.items():
        if src.get(k) != v:
            errors.append("sce_sys/param.sfo %s is %r, expected %r" % (k, src.get(k), v))

    content_id, blob, why = sfo_from_pkg(a.pkg)
    print("PKG header CONTENT_ID: %s" % content_id)
    if content_id != a.content_id:
        errors.append("PKG header CONTENT_ID is %r, expected %r" % (content_id, a.content_id))
    in_pkg = None
    if blob is None:
        print("::warning::Could not read param.sfo back out of the PKG (%s); verified the packaged input only" % why)
    else:
        in_pkg = parse_sfo(blob)
        show("param.sfo inside %s" % a.pkg, in_pkg)
        for k, v in expected.items():
            if in_pkg.get(k) != v:
                errors.append("PKG param.sfo %s is %r, expected %r" % (k, in_pkg.get(k), v))

    if errors:
        for e in errors:
            print("::error::" + e)
        return 1
    where = "inside the PKG" if in_pkg is not None else "in sce_sys/param.sfo"
    print("::notice title=AS5 version verified::AS5 %s - APP_VER %s, VERSION %s %s (TITLE_ID %s, CONTENT_ID %s)"
          % (a.version, a.app_ver, a.app_ver, where, a.title_id, a.content_id))
    return 0


if __name__ == "__main__":
    sys.exit(main())
