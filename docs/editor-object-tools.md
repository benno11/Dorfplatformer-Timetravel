# Level editor: object tools

- Tiles: 48 is the cycling block; 68 starts the existing boss encounter.
- Tabs: Tiles for tile placement, Objects for the object palette and editing,
  and View for drag-to-pan, zoom, brush size and Level Config. Use T, O or V
  to open a tab, or the controller north button to cycle tabs.
- The palette scrolls independently for Tiles and Objects. Click or drag its
  scrollbar on desktop, scroll the mouse wheel, or swipe the list on touch.
- Select (F4, Objects only): tap individual objects to toggle selection, or drag a rectangle
  to select all objects on the active layer. Shift-drag adds to the selection. Ctrl+A selects the active layer;
  Ctrl+D or tapping an empty cell clears selection.
- Move (F5, Objects only): drag a selected object to move the group by whole tile cells.
  Arrow keys or the controller D-pad move the selected group one tile.
  Positions, IDs, layers and parameters are preserved. An occupied destination
  on the same layer or an out-of-level destination rejects the entire move.
- Configure Object (F3): appears only with a selection. Change the selected group's layer, or use the contextual layer -/+ buttons ([ and ]). If every selected
  object has the same configurable type, configure its parameter together.
  If no object is selected, tapping a visible object on another layer makes
  that layer active; repeatedly tapping a sole selected, stacked object
  cycles through objects on its other layers. The selected group can then
  be moved between layers.
  Selecting an entry in the palette returns to placement.
- Delete: removes only the selected objects; otherwise toggles normal erase mode.
- Boss Camera Override (object 1003): enable Use In-Development Features in Level
  Config (requires game 3.1.0), then place at the desired center of the boss arena.
  It is invisible during play and only locks the camera during the boss encounter.
  With multiple markers, the one nearest the original boss camera center is used.
  Existing map bounds, camera exclusions and boss phase transitions still apply.
  Without the experimental opt-in or without markers, existing camera behavior is retained.
