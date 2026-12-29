# Achievement files

Each file holds the achievements of one game and is named after its title ID, such as
`0004000000055E00.json`. Files in this directory are built into the emulator if they are listed in
`achievements.qrc`. A file with the same name in the `achievements` folder of the user directory is
used instead of the built-in one, so a set can be changed without building the emulator.

Icons are in `icons/<title ID>/<id>.png` (128x128) and have to be listed in `achievements.qrc` too.
`_hidden.png` is shown for hidden achievements that are locked. Icons in the same place in the user
directory are used first. Without an icon, the icon of the game is shown. Locked achievements are
shown in gray, so only the colored version is needed.

Sounds for the popups can be put in `sounds`, which are then offered in the settings of the list in
the game.

Unlocked achievements are saved in `achievements/progress/<title ID>.json` in the user directory.

## Format

```json
{
    "format_version": 1,
    "game": "Example Game",
    "title_ids": ["0004000000000000"],
    "guard": {"left": {"read": "u32", "addr": "0x08001000"}, "op": "==", "right": "0x45564153"},
    "variants": [{"name": "1.1", "addr_shift": "0x10"}],
    "achievements": [
        {
            "id": "coins-100",
            "title": "Pocket Money",
            "description": "Hold 100 coins.",
            "points": 5,
            "condition": {"left": {"read": "u16", "addr": "0x08001004"}, "op": ">=", "right": 100},
            "progress": {"value": {"read": "u16", "addr": "0x08001004"}, "target": 100}
        }
    ]
}
```

| Entry | Meaning |
| --- | --- |
| `guard` | Optional condition that has to be true before anything is checked, such as "a save is loaded". |
| `save_loaded` | Optional condition that tells a loaded save from empty data that already passes the guard, such as on the title screen. After a reset, an achievement can only unlock again once its condition was false in a loaded save. |
| `variants` | Optional. Other game versions that have the same data at different addresses. The guard is tried without a shift first, then with the `addr_shift` of each variant. The shift is added to every address. |
| `patches` | Optional, see below. Needs a `guard`. |
| `subsets` | Optional. Extra sets that are counted and completed on their own, such as `[{"id": "bonus", "title": "Bonus"}]`. Each one has its own tab in the list. |
| `subset` | Optional. The `id` of the subset that the achievement belongs to. Without it, it is part of the main set. |
| `id` | Unique, and must never change, as saved progress refers to it. |
| `hidden` | Optional. If `true`, the title and description are secret until the achievement is unlocked. |
| `hold` | Optional, 3 by default. Number of consecutive checks the condition has to be true for. There are 10 checks per second. |
| `progress` | Optional. Shown as `value / target` in the achievement list, and for a moment in the game when it goes up. Targets above 20 are only shown in the game for every 5%. |
| `challenge` | Optional condition that is true while an attempt is going on, such as a battle without items. The icon of the achievement is shown in the game in the meantime. It has no effect on unlocking. |

A condition that is already true when a save is loaded unlocks the achievement.

### Patches

A patch changes one instruction of the game, for achievements that need too much luck otherwise. It
is on by default, and can be turned off in the achievement list.

```json
{"id": "luck", "name": "More luck", "addr": "0x00100000", "original": "0xE1500005", "value": "0xE15001A5"}
```

It is only applied if the guard is true without a shift, and `original` is what is in memory.

### Conditions

- `{"all": [...]}` and `{"any": [...]}`, tested in order until the result is known
- `{"not": condition}`
- `{"left": value, "op": "==", "right": value}`, where `op` is `==`, `!=`, `<`, `<=`, `>` or `>=`

A comparison that reads memory that is not mapped never counts as true, not even inside `not`.

### Values

- A whole number, or a hexadecimal string such as `"0x1F"`
- `{"read": "u16", "addr": "0x..."}` reads a little-endian `u8`, `u16` or `u32`. The optional
  `mask` is applied with AND.
- `{"count_bits": {"addr": "0x...", "length": 8}}` counts the bits set in `length` bytes. `addrs`
  can be used instead of `addr` to combine several ranges with OR first. The optional `mask` has two
  hexadecimal digits for each byte, in address order.
- `{"count_slots": {"addr": "0x...", "slots": 10}}` counts the entries that are in use in a list of
  `u16` item and `u16` quantity pairs.
- `{"sum": [value, ...]}`
- `{"prev": value}` is what the value was at the previous check. Use it with a `hold` of 1.

`read`, `count_bits` and `count_slots` accept a `pointer`, a list of offsets. For each offset, a
`u32` pointer is read from the current address and the offset is added to it. The result is the
address that is used.
