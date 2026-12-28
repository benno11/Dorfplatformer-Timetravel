# Level editor: object tools

- Tiles: 48 is the cycling block; 68 starts the existing boss encounter.
- Select (F4): tap individual objects to toggle selection, or drag a rectangle
  to select all objects on the active layer. Shift-drag adds to the selection. Ctrl+A selects the active layer;
  Ctrl+D or tapping an empty cell clears selection.
- Move (F5): drag a selected object to move the group by whole tile cells.
  Arrow keys or the controller D-pad move the selected group one tile.
  Positions, IDs, layers and parameters are preserved. An occupied destination
  on the same layer or an out-of-level destination rejects the entire move.
- Configure Object (F3): change the selected group's layer. If every selected
  object has the same configurable type, configure its parameter together.
- Delete: removes only the selected objects; otherwise toggles normal erase mode.
- Boss Camera Override (object 1003): enable Use In-Development Features in Level
  Config (requires game 3.1.0), then place at the desired center of the boss arena.
  It is invisible during play and only locks the camera during the boss encounter.
  With multiple markers, the one nearest the original boss camera center is used.
  Existing map bounds, camera exclusions and boss phase transitions still apply.
  Without the experimental opt-in or without markers, existing camera behavior is retained.
