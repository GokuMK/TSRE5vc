# RmlUi

HTML/CSS-like user interface library with a Lua plugin, used by TSRE's
game UI (`src/tsre/ui`, task scripting 01).

- Version: 6.3 (released 2026-08-22)
- Source: https://github.com/mikke89/RmlUi, tag `6.3`
  (`https://github.com/mikke89/RmlUi/archive/refs/tags/6.3.tar.gz`, SHA-256
  `d977298bb6147610e5984d5db85ddf284020d655a8713913f6982074f1dbdede`)
- Licence: MIT, see `LICENSE.txt`; the bundled containers (robin_hood,
  itlib) are MIT too (`Include/RmlUi/Core/Containers/LICENSE.txt`); the
  debugger embeds the font Courier Prime Code, SIL OFL 1.1
  (`Source/Debugger/LICENSE.txt`). The About window shows all three.

Files: the release's `Include/`, `Source/Core`, `Source/Lua` and
`Source/Debugger`, without RmlUi's CMake and clang-format files; unchanged
but for two changes, marked `TSRE:` in the code:

- The Lua plugin's `LuaType` (`Include/RmlUi/Lua/LuaType.h`, `.inl`)
  keeps whether `__gc` deletes a pushed object in the object's userdata
  (`Holder`: the object first, as `check` reads it, then the flag). RmlUi
  keeps it in a registry table, "DO NOT TRASH", keyed by each userdata's
  address and never emptied (its `__gc` writes the entry back), so every
  element, event or document handed to Lua left an entry: the loco
  controls filled the UI state's 64 MB in a few minutes of driving
  (2026-10-31). RmlUi's master after 6.3 still has the table (keys as
  light userdata since #1013).
- A Lua environment per document (task scripting 13, 2026-12-02): a
  document's scripts (`LuaDocument`'s inline and external ones) and the
  handlers its elements' attributes compile (`LuaEventListener`, set as
  its first event finds the element's document) run with `_ENV` a table
  of the document's own whose missing names are read from the globals
  (`Interpreter::SetDocumentEnvironment`, the tables in the registry,
  released with the document; `LoadFile` and `DoString` take the
  document). RmlUi runs them all in the global table, so documents'
  globals clashed and two copies of a document shared their state.
Left out: the samples, tests and backends (TSRE has its own), the SVG and
Lottie plugins (they need lunasvg and rlottie), RmlUi's CMake build.

TSRE builds it as the static library `tsre_rmlui` (`CMakeLists.txt`) with
Lua compiled as C++ (`RMLUI_LUA_AS_CXX`) and RmlUi's own font engine, whose
one FreeType file (`Source/Core/FontEngineDefault/FreeTypeInterface.cpp`)
is left out of the build and replaced by TSRE's on Qt's `QRawFont`
(`src/tsre/ui/RmlQtFontInterface.cpp`): no FreeType library. To update,
replace these folders with a new release's (the same files left out),
check that `FreeTypeInterface.h` still declares the same functions, redo
the changes above (the first while RmlUi keeps its table), and update this
file.
