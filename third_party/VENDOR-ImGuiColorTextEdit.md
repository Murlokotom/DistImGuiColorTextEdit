# ImGuiColorTextEdit (vendored, unmodified)

- Source: https://github.com/goossens/ImGuiColorTextEdit
- Commit: `22dd074d789c425fa9538b639a91e3577e1cdc01` ("Fixed out-of-bounds access error (#122)")
- License: MIT (see `LICENSE` in this directory)

The files in this directory are a byte-for-byte copy of the upstream checkout at that commit.
Nothing here is edited by this project: the plugin compiles `TextEditor.cpp` as is and keeps the
abstraction layer in `src/plugin.cpp`.

Excluded from the copy (not sources of the editor):

- `.git/`, `.github/` (repository metadata);
- `example/` (an interactive application with bundled fonts and screenshots, not built here).

`TextEditorLanguages.h` includes the language definitions from `languages/`; `extras/` and `docs/`
are kept for reference and are not compiled.
