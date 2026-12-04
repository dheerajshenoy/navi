# Changelog

## 0.1.1

### Lua

### UI

### Core


## 0.1.0

### Lua

- Lua configuration (`~/.config/navi/init.lua`)
- Lua event bus, key bindings, timers and logging API.
- Lua stubs (type definitions for editor completion), installed with the app.

### UI

- Errors in lua config are logged and shown in the status bar.
- Device icons in the devices list, chosen from the drive type.
- Syntax highlighting in text previews via KSyntaxHighlighting (optional, `-DNAVI_ENABLE_SYNTAX_HIGHLIGHTING=OFF` to disable).
- GIF preview support.
- Pathbar config options and a refresh button.
- Config options for the preview panel text font.
- Mark, move and copy colors taken from config, with a tinted header.
- Config is loaded before the UI is built, so options apply to the first tab.
- `opts.show_hidden` is applied to new tabs.
- Cursor moves to a surviving neighbor after trash or delete.
- Text preview shows a dimmed notice when the file exceeds `preview.file_read_max_bytes`.
- Stale highlight state when switching the syntax definition in text preview.

### Core
- Default key binding for rename.
- Release is now the default build type.
- Debug and Release build types (`-DCMAKE_BUILD_TYPE`), with optional ASan/UBSan (`-DNAVI_SANITIZE=ON`).
- Handle Empty path in the pathbar.
- Handling of the `.` (dot) directory.
