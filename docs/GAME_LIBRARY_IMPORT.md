# AS5 game-library JSON import

AS5 can merge a user-provided, read-only title list from:

`/data/AS5/library/games.json`

The file format is:
```json
{
  "format": "as5-games-v1",
  "games": [
    {
      "title": "Grand Theft Auto V",
      "title_id": "CUSA00419",
      "category": "gd",
      "installed": true,
      "size_bytes": 123456789
    }
  ]
}
```

## Create the file

1. Use the console owner's normal local GoldHEN FTP connection to download a **copy** of `/system_data/priv/mms/app.db`. Do not upload, replace, or edit the original database.
2. On a computer with Python 3, run:
   `python3 tools/export_games.py app.db -o games.json`
3. Review `games.json`. It is a title database export and may include non-game apps; AS5 sorts titles into its Games and Apps lists.
4. Create `/data/AS5/library/` on the console if it does not exist.
5. Upload only `games.json` to `/data/AS5/library/games.json` using the owner's private LAN FTP connection.
6. In AS5, open Settings > Storage > Rebuild game list.

The exporter opens the copied database in SQLite read-only mode. AS5 reads the JSON with a 4 MB limit, validates title IDs, ignores malformed rows, and never executes paths or commands from the file.

This import is a fallback data source. It does not grant AS5 access to protected folders, and imported title records do not guarantee the corresponding game files are still installed. Remove or replace the JSON and rebuild the list to refresh the imported records.
