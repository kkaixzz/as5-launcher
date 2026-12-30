# AS5 library database

AS5 keeps its own SQLite database at `/data/AS5/library/as5-library.db`. It never
opens the console's `app.db`.

1. The scan reads the installed-title folders (see `INSTALLED_GAMES.md`).
2. A finished scan is written to the database in one transaction. A scan that
   could not read `/user/app` and found nothing is not written.
3. The screens use the scan result in memory, not the database.

## Tables

- `schema_info`: schema version.
- `scan_runs`: time, source summary, counts and total size of each scan.
- `installed_titles`: title ID, details, source paths, size and default type.
- `artwork_cache`, `imported_titles`: reserved, not used.

Old entries are deleted only after all writes succeed. The per-account `.lib`
files of My games and the tab choices in `/data/AS5/tabs.cfg` are separate.
