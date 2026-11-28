# CHANGELOG

## 0.1.0

### Added
- `KeyHandler`: vim-style key sequence handling with a binding trie.
  - Multi-key bindings such as `gg`, plus `<C-l>`, `<A-Left>`, `<Esc>` notation.
  - Numeric prefixes (`12j`, `3G`, `5gg`); `[count]G` / `[count]gg` jump to that row.
  - Ambiguous prefixes (`g` vs `gg`) resolve after a 1s timeout; `<Esc>` or focus loss cancels a pending sequence.

### Changed
- Key bindings are now case-sensitive (`g`/`G`, `n`/`N`) and lowercase by default (`h j k l`).
