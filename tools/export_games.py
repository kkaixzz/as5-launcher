#!/usr/bin/env python3
"""Convert a read-only PS4 app.db copy into AS5 games.json.

Usage:
  python3 tools/export_games.py /path/to/app.db -o games.json

The script only reads the supplied database. It does not connect to a console.
"""
import argparse, json, re, sqlite3, sys
from pathlib import Path

TITLE_ID = re.compile(r"^[A-Z]{4}[0-9]{5}$")
HIDDEN = {"ac", "sd", "gda"}

def main():
    ap = argparse.ArgumentParser(description="Export installed PS4 title records for AS5")
    ap.add_argument("database", help="a local copy of app.db obtained by the console owner")
    ap.add_argument("-o", "--output", default="games.json")
    args = ap.parse_args()
    db_path = Path(args.database)
    if not db_path.is_file():
        ap.error(f"database not found: {db_path}")
    uri = "file:" + db_path.resolve().as_posix() + "?mode=ro"
    try:
        db = sqlite3.connect(uri, uri=True)
        tables = [r[0] for r in db.execute(
            "SELECT name FROM sqlite_master WHERE type='table' "
            "AND (name='tbl_appbrowse' OR name LIKE 'tbl_appbrowse_%')"
        )]
        merged = {}
        for table in tables:
            if not re.fullmatch(r"[A-Za-z0-9_]{1,64}", table):
                continue
            cols = {r[1].lower(): r[1] for r in db.execute(f'PRAGMA table_info("{table}")')}
            if "titleid" not in cols:
                continue
            wanted = ["titleid", "titlename", "category", "contentSize".lower()]
            selected = [cols.get(k) for k in wanted]
            sql_cols = [f'"{c}"' if c else "NULL" for c in selected]
            query = f'SELECT {", ".join(sql_cols)} FROM "{table}"'
            for title_id, title, category, size in db.execute(query):
                tid = str(title_id or "").upper()
                if not TITLE_ID.fullmatch(tid):
                    continue
                cat = str(category or "").lower()
                if cat.startswith("gp") or cat in HIDDEN:
                    continue
                row = merged.setdefault(tid, {
                    "title_id": tid, "title": str(title or tid),
                    "category": cat, "installed": True
                })
                if not row["title"] and title:
                    row["title"] = str(title)
                if not row["category"] and cat:
                    row["category"] = cat
                try:
                    if size is not None and int(size) > 0:
                        row["size_bytes"] = int(size)
                except (TypeError, ValueError):
                    pass
        db.close()
    except sqlite3.Error as exc:
        print(f"Could not read app.db: {exc}", file=sys.stderr)
        return 1
    games = sorted(merged.values(), key=lambda x: x["title"].casefold())
    payload = {"format": "as5-games-v1", "games": games}
    Path(args.output).write_text(json.dumps(payload, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"Exported {len(games)} title records to {args.output}")
    print("Review the list before importing. The database may include non-game apps as well.")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
