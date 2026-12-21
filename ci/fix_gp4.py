#!/usr/bin/env python3
"""Rebuild the <rootdir> folder tree of a .gp4 project from its <file> entries.

create-gp4 builds the folder tree with substring matching, so nested folders
(for example assets/audio/boot next to assets/fonts) can go missing. PkgTool.Core
then cannot find the parent folder of a file and aborts with
"Sequence contains no elements". This script derives every folder from the
targ_path of each file and writes a complete, correctly nested <rootdir>.
"""
import re
import sys
from xml.sax.saxutils import quoteattr


def build_tree(paths):
    tree = {}
    for path in paths:
        node = tree
        for part in path.split("/")[:-1]:
            if part:
                node = node.setdefault(part, {})
    return tree


def emit(node, indent):
    lines = []
    for name in sorted(node):
        child = node[name]
        if child:
            lines.append("%s<dir targ_name=%s>" % (indent, quoteattr(name)))
            lines.extend(emit(child, indent + "\t"))
            lines.append("%s</dir>" % indent)
        else:
            lines.append("%s<dir targ_name=%s/>" % (indent, quoteattr(name)))
    return lines


def main():
    if len(sys.argv) != 2:
        print("usage: fix_gp4.py <project.gp4>")
        return 2
    path = sys.argv[1]
    with open(path, encoding="utf-8") as f:
        text = f.read()
    files = re.findall(r'<file\b[^>]*\btarg_path\s*=\s*"([^"]+)"', text)
    if not files:
        print("fix_gp4: no <file> entries found in %s" % path)
        return 1
    body = emit(build_tree(files), "\t\t")
    rootdir = "<rootdir>\n" + "\n".join(body) + ("\n" if body else "") + "\t</rootdir>"
    pattern = re.compile(r"<rootdir\b[^>]*/>|<rootdir\b[^>]*>.*?</rootdir>", re.S)
    if pattern.search(text):
        text = pattern.sub(lambda m: rootdir, text, count=1)
    else:
        text = text.replace("</psproject>", "\t" + rootdir + "\n</psproject>", 1)
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)
    print("fix_gp4: %d files, rootdir rebuilt" % len(files))
    return 0


if __name__ == "__main__":
    sys.exit(main())
