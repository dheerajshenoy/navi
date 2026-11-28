# CHANGELOG

## 0.1.0

### Added
- `KeyHandler`: vim-style key sequence handling with a binding trie.
  - Multi-key bindings such as `gg`, plus `<C-l>`, `<A-Left>`, `<Esc>` notation.
  - Numeric prefixes (`12j`, `3G`, `5gg`); `[count]G` / `[count]gg` jump to that row.
  - Ambiguous prefixes (`g` vs `gg`) resolve after a 1s timeout; `<Esc>` or focus loss cancels a pending sequence.
- File size and modification time, loaded in a second async pass after the directory listing so the list appears immediately.
- Status bar showing the current entry's name, size, modification time and type.
- `Util::formatSize` / `Util::formatTime` (libc only): `1.5 KiB`, and `14:05` / `Nov  3 09:07` / `Nov  3 2024`.
- `open` (`o`) and `refresh` commands; `toggle_hidden` bound to `.`.
- Marking entries (`<Space>` toggles): marks are kept by full path in the model, so they survive reloads and navigating to other folders.
- Tabs (`TabWidget`; the file list is the permanent first tab) and a `:` command bar that runs named commands.
- Mark list tab (`:mark_list`): shows all marked paths across folders; Enter/double-click jumps to a file, Delete unmarks it.
- Shell command (`!`): runs the typed command with `sh -c` in the current folder, with `NAVI_FILE`, `NAVI_DIR` and `NAVI_MARKS` set. The result shows in the status bar and the listing reloads with the cursor kept; a trailing `&` starts it detached.
- `Model::NameRole`: the plain file name, without the display-only trailing `/`.

### Changed
- Key bindings are now case-sensitive (`g`/`G`, `n`/`N`) and lowercase by default (`h j k l`).
- Image previews are decoded off the GUI thread (EXIF rotation applied, large images decoded at reduced size) and drawn aspect-fit from a cached scaled pixmap.
- Directory names are stored plain; the trailing `/` is added only for display. Search and preview now use the plain name.
- `TableView` no longer does built-in type-to-select, and has no frame.

### Fixed
- Search: the term is remembered when committed with Enter (not changed by Esc or live typing), so `n` / `N` keep working after changing directory. They now move from the cursor and honour counts (`3n`).
- `refresh` keeps the cursor on the same entry.
- The first entry lost its highlight once metadata finished loading (the model was reset).
- The status bar showed `-1` size/time until the selection changed.
- `toggle_hidden` now keeps the cursor on the same entry (first row if it became hidden) and clears stale search matches.
- Metadata worker no longer reads the model's entry list from another thread.
