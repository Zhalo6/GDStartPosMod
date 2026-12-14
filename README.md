# StartPos Segments (Geode mod)

Adds an **SP** button to the pause menu. It opens a scrollable list of every
segment between start positions:

```
Start -> SP 1:  0.00% - 12.34%  (12.34%)
SP 1  -> SP 2: 12.34% - 45.00%  (32.66%)
...
SP N  -> End:  78.90% - 100.00% (21.10%)
```

- Tap a row to copy that range (e.g. `12.34% - 45.00%`).
- **Copy All** copies the whole list.
- Settings: decimal places (0-4) and whether to hide zero-length segments
  (e.g. a start pos sitting at exactly 0%).

## Build

1. Install the Geode SDK + CLI: https://docs.geode-sdk.org/getting-started/
2. Make sure `GEODE_SDK` is set.
3. In this folder:

```
geode build
```

The `.geode` file ends up in `build/` (and is installed automatically if you
have a CLI profile set up).

## Targeting a different Geode / GD version

`mod.json` is set to **Geode 6.1.0** (GD 2.2091). Run `geode sdk version` and
make the `"geode"` field match the SDK you actually have installed.

If you are on **GD 2.2081 / Geode 5.x**, change `"geode"` to your 5.x version
(for example `"5.10.1"`). The source avoids the APIs that changed between
v5 and v6, so it should build on both without edits.

## How it works

- The percentage for a start pos is `x / levelLength * 100`, the same formula
  the game uses for its own progress percent.
- Start pos objects (object ID 31) are found by scanning the live object list.
  If that comes up empty it falls back to parsing the level string.
- If the level has no start pos, you get a message instead of a list.
