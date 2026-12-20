#!/usr/bin/env python3
"""Post the important lines of a failed build log as GitHub annotations.

Usage: python3 ci/annotate_log.py <logfile> <label>
Picks compiler and linker errors (with a little context) and the last lines of
the log, and prints them as ::error commands, a few KB each, at most 7.
"""
import re
import sys

PAT = re.compile(r"(error|Error \d|undefined (symbol|reference)|No rule to make|"
                 r"not found|cannot find|fatal|\*\*\*)", re.I)


def esc(t):
    return t.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")


def main():
    path = sys.argv[1]
    label = sys.argv[2] if len(sys.argv) > 2 else "build"
    try:
        lines = open(path, errors="replace").read().splitlines()
    except OSError:
        return
    picked, seen = [], set()
    for i, ln in enumerate(lines):
        if PAT.search(ln):
            for j in range(max(0, i - 1), min(len(lines), i + 3)):
                if j not in seen:
                    seen.add(j)
                    picked.append(lines[j][:400])
    chunks, cur = [], ""
    for ln in picked:
        if len(cur) + len(ln) > 3500:
            chunks.append(cur)
            cur = ""
        cur += ln + "\n"
    if cur:
        chunks.append(cur)
    chunks = chunks[:6]
    tail = "\n".join(l[:300] for l in lines[-40:])
    for k, c in enumerate(chunks):
        print("::error title=%s errors %d/%d::%s" % (label, k + 1, len(chunks), esc(c)))
    print("::error title=%s log tail::%s" % (label, esc(tail)))


if __name__ == "__main__":
    main()
