# Changelog

## Unreleased

### Added
- Lua configuration (`~/.config/navi/init.lua`) via the `navi.opts` table.
- Device icons in the devices list, chosen from the drive type.
- Debug and Release build types (`-DCMAKE_BUILD_TYPE`), with optional ASan/UBSan (`-DNAVI_SANITIZE=ON`).

### Changed
- Config is loaded before the UI is built, so options apply to the first tab.
- Errors in `init.lua` are logged and shown in the status bar.
- `opts.show_hidden` is applied to new tabs.
- Release is now the default build type.

### Fixed
- Build errors in `Lua.cpp` (missing `Field::changes` member, Lua not linked).
