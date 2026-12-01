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
- Mark list tab (`:marks`): shows all marked paths across folders; Enter/double-click jumps to a file, Delete unmarks it.
- Shell command (`!`): runs the typed command with `sh -c` in the current folder, with `NAVI_FILE`, `NAVI_DIR` and `NAVI_MARKS` set. The result shows in the status bar and the listing reloads with the cursor kept; a trailing `&` starts it detached.
- Copy (`y`), move (`x`) and paste (`p`) of marked files: copy / move arm the operation, `p` applies it to the current folder and clears the marks. Copies use a reflink when possible, else `copy_file_range`; moves use an atomic rename, falling back to copy + remove across filesystems. Existing files are never overwritten without asking (see conflict handling below). Folders are not supported yet.
- Trash (`d`) per the XDG trash spec (`files/` + `info/*.trashinfo`, unique names on collision), after a confirmation. Acts on the marks, or on the current entry if nothing is marked. (`D` delete is not implemented yet.)
- Status bar shows the mark count and the current search match (`[3/12]`).
- Video thumbnail previews via FFmpeg (optional, `NAVI_ENABLE_FFMPEG`).
- Document previews via MuPDF (optional, `NAVI_ENABLE_MUPDF`): PDF, EPUB, CBZ, XPS/OpenXPS, FB2, MOBI and DOCX/XLSX/PPTX.
- Mark style (`Config::MarkStyle`): marked entries are shown either as a row background or as a tinted vertical header cell.
- Backward search on `?`; `n` repeats in the direction of the last search and `N` reverses it, like vim.
- Mark all (`<C-a>`), clear marks (`<Esc>`) and a visual selection mode (`v`) that marks every entry the cursor moves onto.
- Marks are tinted by the pending operation: green for copy, red for move.
- Tab switching with `<A-1>` to `<A-9>`. Key bindings can now carry an argument (`KeyHandler::bind(keys, command, args)`), and Alt bindings work from any tab.
- Encrypted documents show "Encrypted document (password required)" in the preview panel.
- `Model::NameRole`: the plain file name, without the display-only trailing `/`.
- Conflict handling for copy and move: a name clash asks Overwrite / Skip / Rename / Cancel, any other error asks Retry / Skip / Cancel, both with "Apply to all remaining files". Overwrite never deletes a file by overwriting it with itself.
- Job queue (`Job`, `JobModel`, `JobList`): copy and move run on a worker thread, one job at a time. A panel under the file list shows each job with a progress bar and a Cancel button, and hides itself when empty; the status bar shows the running job's progress. `:cancel_job` cancels the running job, and a cancelled copy removes its partial file.
- Path bar back / forward / up buttons, enabled according to the current tab's folder history (`Model::canGoBack`, `canGoForward`, `canGoUp`).

### Changed
- A symlink to a folder is listed and opened as a folder (entries whose type is unknown or a link are resolved with `fstatat`).
- The size/mtime pass stats entries relative to one open directory descriptor and returns only the numbers, instead of copying every entry.
- Key bindings are now case-sensitive (`g`/`G`, `n`/`N`) and lowercase by default (`h j k l`).
- Image previews are decoded off the GUI thread (EXIF rotation applied, large images decoded at reduced size) and drawn aspect-fit from a cached scaled pixmap.
- Directory names are stored plain; the trailing `/` is added only for display. Search and preview now use the plain name.
- Search matches with a regular expression instead of a plain substring.
- Marking an entry moves the cursor to the next one.
- `:mark_list` is now `:marks`.
- The vertical header has a wider minimum width.
- When a file cannot be previewed or rendered, the preview shows the empty widget with the file's type instead of keeping the previous content.
- `TableView` no longer does built-in type-to-select, and has no frame.
- Copy and move no longer block the window; the single-file copy / move code moved out of `Navi.cpp` into `FileOps` (no UI), and errors carry their `errno` (`OpError`).

### Fixed
- Copy no longer fails when `copy_file_range` is unsupported (older kernels, other filesystems, `/proc`): it falls back to a read/write loop. `errno` is also read right after the call that failed.
- The metadata worker no longer reads the model after it is destroyed; it holds a shared generation counter, and the model waits for it on exit.
- `<C-d>` / `<C-u>` scroll by half a page, moving the cursor and the view together, instead of misjudging the visible rows.
- A second row stayed highlighted after `<C-d>` / `<C-u>`: the table now uses single selection.
- MuPDF printed "UNHANDLED EXCEPTION" for every document it failed to open (errors were not cleared on 1.26+).
- `focus_pathbar` (`<C-l>`) focused the container instead of the text field. `<Esc>` now cancels path editing and `<Enter>` returns focus to the list.
- Paths with `//` or a trailing slash no longer show up doubled; the model cleans every path it is given, and the preview/open paths are joined with `QDir::filePath`.
- Search: the term is remembered when committed with Enter (not changed by Esc or live typing), so `n` / `N` keep working after changing directory. They now move from the cursor and honour counts (`3n`).
- `refresh` keeps the cursor on the same entry.
- The first entry lost its highlight once metadata finished loading (the model was reset).
- The status bar showed `-1` size/time until the selection changed.
- `toggle_hidden` now keeps the cursor on the same entry (first row if it became hidden) and clears stale search matches.
- Metadata worker no longer reads the model's entry list from another thread.
- Folder history was never recorded, so back / forward threw `std::out_of_range`; `Model::setPath` now records it and `goBack` / `goForward` do nothing when there is nowhere to go.
- Markdown files failed to preview with "cmark autoheaderid extension not found" when MuPDF's cmark lacked that extension; they now preview as plain text.
