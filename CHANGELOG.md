# Changelog

## 0.1.1

### Added
- Lua event bus, key bindings, timers and logging API.
- Lua stubs (type definitions for editor completion), installed with the app.
- GIF preview support.
- Pathbar config options and a refresh button.
- Default key binding for rename.
- Config options for the preview panel text font.
- Mark, move and copy colors taken from config, with a tinted header.

### Changed
- Cursor moves to a surviving neighbor after trash or delete.
- Text preview shows a dimmed notice when the file exceeds `preview.file_read_max_bytes`.

### Fixed
- Stale highlight state when switching the syntax definition in text preview.
- Handling of the `.` (dot) directory.
- Empty path in the pathbar.

## 0.1.0

### Added
- Lua configuration (`~/.config/navi/init.lua`) via the `navi.opts` table.
- Device icons in the devices list, chosen from the drive type.
- Syntax highlighting in text previews via KSyntaxHighlighting (optional, `-DNAVI_ENABLE_SYNTAX_HIGHLIGHTING=OFF` to disable).
- Debug and Release build types (`-DCMAKE_BUILD_TYPE`), with optional ASan/UBSan (`-DNAVI_SANITIZE=ON`).

### Changed
- Config is loaded before the UI is built, so options apply to the first tab.
- Errors in `init.lua` are logged and shown in the status bar.
- `opts.show_hidden` is applied to new tabs.
- Release is now the default build type.

### Fixed
- Build errors in `Lua.cpp` (missing `Field::changes` member, Lua not linked).
