# AS5 library architecture — foundation v1

AS5 owns a normalized SQLite database at `/data/AS5/library/as5-library.db`. The PS4 `app.db` remains a read-only discovery source; it is never AS5's writable application database.

## Data flow
1. Discovery reads available title metadata from supported read-only sources.
2. The scanner merges sightings by title ID and classifies games and applications.
3. An authoritative scan is written to AS5's database in one transaction.
4. The UI continues using the in-memory scan result in this first step. Database-backed UI reads can follow after parity tests.
5. Console artwork paths and AS5-owned cached artwork paths are stored separately.

## Tables
- `schema_info`: schema version.
- `scan_runs`: time, source summary, counts and total size for each scan.
- `installed_titles`: normalized identity, title metadata, source paths, size, classification and verification state.
- `artwork_cache`: reserved AS5-owned icon/background cache paths, separate from console paths.

The snapshot upserts all current entries and deletes stale entries only after all writes succeed. A failed write rolls back, preserving the previous snapshot. Scans with no usable installation source are rejected before persistence. Account-specific `.lib` files remain separate for user-curated collections.

A valid `games.json` is the only authority on what is installed. See `GAME_LIBRARY_IMPORT.md`.
