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
- Copy (`y`), move (`:move`, no key binding yet) and paste (`p`) of marked files: copy / move arm the operation, `p` applies it to the current folder and clears the marks. Copies use a reflink when possible, else `copy_file_range`; moves use an atomic rename, falling back to copy + remove across filesystems. Existing files are never overwritten; failures are logged. Folders are not supported yet.
- Trash (`d`) per the XDG trash spec (`files/` + `info/*.trashinfo`, unique names on collision), after a confirmation. Acts on the marks, or on the current entry if nothing is marked. (`D` delete is not implemented yet.)
- Status bar shows the mark count and the current search match (`[3/12]`).
- Video thumbnail previews via FFmpeg (optional, `NAVI_ENABLE_FFMPEG`).
- Document previews via MuPDF (optional, `NAVI_ENABLE_MUPDF`): PDF, EPUB, CBZ, XPS/OpenXPS, FB2, MOBI and DOCX/XLSX/PPTX.
- Mark style (`Config::MarkStyle`): marked entries are shown either as a row background or as a tinted vertical header cell.
- `Model::NameRole`: the plain file name, without the display-only trailing `/`.

### Changed
- Key bindings are now case-sensitive (`g`/`G`, `n`/`N`) and lowercase by default (`h j k l`).
- Image previews are decoded off the GUI thread (EXIF rotation applied, large images decoded at reduced size) and drawn aspect-fit from a cached scaled pixmap.
- Directory names are stored plain; the trailing `/` is added only for display. Search and preview now use the plain name.
- Search matches with a regular expression instead of a plain substring.
- Marking an entry moves the cursor to the next one.
- The vertical header has a wider minimum width.
- When a file cannot be previewed or rendered, the preview shows the empty widget with the file's type instead of keeping the previous content.
- `TableView` no longer does built-in type-to-select, and has no frame.

### Fixed
- Search: the term is remembered when committed with Enter (not changed by Esc or live typing), so `n` / `N` keep working after changing directory. They now move from the cursor and honour counts (`3n`).
- `refresh` keeps the cursor on the same entry.
- The first entry lost its highlight once metadata finished loading (the model was reset).
- The status bar showed `-1` size/time until the selection changed.
- `toggle_hidden` now keeps the cursor on the same entry (first row if it became hidden) and clears stale search matches.
- Metadata worker no longer reads the model's entry list from another thread.
