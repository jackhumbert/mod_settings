# History

Decisions and findings, newest first. One entry per finding: what was decided, why, the numbers
that showed it, what was tried and dropped, and the commits. Code comments point here instead of
carrying dates and measurements.

## 2026-12-14 Game 2.51 on every dependency's final release

The in-game smoke test passed 20/20 on game 2.51 with RED4ext v1.32.0, ArchiveXL v1.29.0, TweakXL v1.13.0 and
Codeware v1.22.0: hooks and settings loading, the API, listeners, dependencies, Defaults and Reset, saving, text and
Uint32 settings, and the pause and main menu pages (search, dependent rows, text rows, Back saving once). The 2.51
fixes it covers are the key binding ones (154606a, 338315a).

## 2026-11-30 A text setting at its default is not saved

0.2.38 made annotated `String` fields settings; before it they were logged as unsupported and left alone. Saving
writes every registered setting, so the first save of any mod's setting put an untouched text into user.ini, and
from the next launch it overrode a default edited in the mod's script.

- Checked: the scripts in the current Nexus files of 570 of the 715 mods that list Mod Settings as a requirement
  (files over 20 MB mostly left out), 15,018 annotated fields. 40 are `String`, none `Uint32` or `CName`. One is
  AI Texting's (28275) `openRouterModel`, a placeholder marked to be edited in the script. The other 39 are the
  bindings of Logitech G-series Wheel Support (29172), which ships its own patched Mod Settings (dll, scripts and
  archive) and uses classes ours does not have.
- Decision: `ModVariable::Write` leaves out a `String` whose accepted value is its default. `WriteToFile` still
  counts its key as written, so a line saved earlier goes instead of being carried over as an unregistered key.
  Other types are saved as before.
- Not covered: a default 0.2.38 already saved, if the script's default is edited before the next save. It then
  differs from the new default, which looks the same as a text the player typed. Restore Defaults clears it.
- Dropped: a longer limit for a long default with no `ModSettings.maxLength`. No field found needs it, and a text
  over 1000 characters may not fit the INI reader's line.

## 2026-11-29 The "changes pending" flag follows the values both ways

`changesRequested` (which turns the page's Apply and Reset on) only ever turned on: `SetRequestedValue` did
`changesRequested |= requested != accepted`. A slider moved away and back, or Back while typing in a text row, left
Apply and Reset on with nothing to apply.

- Decision: Mod Settings counts the variables whose requested value differs from their accepted one
  (`ModSettings::CountChange`), and `changesRequested` is that count above zero. Each variable remembers whether it
  is counted; `RuntimeVariable::CountChange` runs at the end of `SetRequestedValue`, `AcceptChange`, `RejectChange`
  and `LoadValue`, the only places either value changes (the game's own calls into the variables go through them
  too). `AcceptChanges`, `RejectChanges` and `RestoreDefaults` no longer set the flag themselves.
- Dropped: recomputing with `HasChanges()` when a value goes back. It takes every mod's `classes_lock` shared, and
  `SetRequestedValue` can run while that lock is held exclusively on the same thread: saving (`writeClass`) holds it
  while it calls the class's listeners, and a listener that sets a value would wait on its own thread's lock for
  good (SRW locks are not recursive). The count takes no lock.
- The registry is cleared and rebuilt when scripts reload, and its old variables are left, not deleted:
  `ClearVariables` starts a new count generation, so one left with a change cannot keep the flag on.
- When user.ini cannot be opened for writing, nothing is accepted, so the flag now stays on (before, it was cleared
  with the changes still unaccepted).
- Checked in game (`smoke.py`): testNumber requested away and back reads "none"; a text requested away and back
  (what Back while typing does) reads "none"; Defaults on another mod still keeps this mod's change pending, and
  Reset clears it.

## 2026-11-29 Uint32 settings get the Int32 slider's class

Found while adding String settings: `ToConfigVar` (`Variable.cpp`) gave every type it did not list
`ModConfigVarEnum`, and it did not list `Uint32` or `CName`. A `Uint32` setting, from script or C++, has a
`RuntimeVariableRange<uint32_t>` of type `Int`, so the page spawned a slider row whose controller cast its entry to
`ModConfigVarInt32`, got null, and stayed empty.

- Decision: `Uint32` maps to `ModConfigVarInt32`. `RuntimeVariableRange<uint32_t>` has `<int32_t>`'s layout, so the
  slider row and class work unchanged; its default, values, min, max and step are kept at or under INT32_MAX
  (`RuntimeVariableRange::KeepInInt32`), so none reads back negative. A separate `ModConfigVarUint32` with its own
  row was dropped: three times the code for values over 2 billion, which nobody puts on a slider.
- `CName` maps to `ModConfigVarName`, which matches its `RuntimeVariableName`. No row shows a `CName` yet.
- Only enums reach the fallback now: a type with no runtime variable is dropped before it gets a config var.
- Checked in game (`smoke.py`, 19 steps): `testCount: Uint32` (max "4000000000") is a `ModConfigVarInt32` with max
  2147483647, a set value reaches a listener and user.ini, and its row is the slider row showing it.

## 2026-11-29 Text settings (String), issue #28

Decision: a `String` property is a setting the player types into, from script and from C++ (`AddVariable` type
`"String"`, `ApiVersion()` 2). `ModSettings.maxLength` (C++: `maxValue.u32`) caps it in characters, 256 when unset,
at most 1000. Scripts get `ModConfigVarString` (`GetValue`, `SetValue`, which cuts to the cap, `GetDefaultValue`,
`GetMaxLength`); a C++ callback gets `value.str`, a pointer into Mod Settings' copy for the call's length (the union's
new member is 8 bytes, as its `CName` was, so its size and the struct's layout did not change).

- The row: `settingsSelectorString` in `mod_settings_main.inkwidget`, a copy of the key binding row with the search
  bar's `search_input` in its value box as `text_input` (and `search_placeholder` as `placeholder`, hidden by script).
  Its controller is the game's base `inkSettingsSelectorController` (label, hover, modified flag, description). The
  typing is `ModStngsTextRowController`, attached at spawn with `AttachController(.., true)`: WolvenKit cannot write
  a script class into the widget. Made on WolvenKit 10 JSON as the search bar was (2026-11-25): both trees, the file
  renumbered (3372 handles to 3444; the new item is last, so the other 18 kept theirs and are byte-identical), and the
  untouched file round-trips byte-identical.
- A String shares the game's `ConfigVarType.Name` with key bindings (the game has no string type), so the page tells
  them apart by class before its switch on the type.
- Typing follows CDPR's mod.io search and report form: each change is the requested value (the row shows `*` and is
  applied and saved with the page), a click elsewhere keeps it, Back while typing puts back the text from before
  (and does not close the page), and on Windows in Japanese, Korean or Chinese `Modio.OpenIMEDialog` takes the text,
  as the report form opens it. While typing, the page's shortcuts are off and its hints are Close and Select only.
- user.ini: the reader trims a value's edge spaces, starts a comment at a ` ;` even inside quotes, and reads an
  indented next line as a continuation. A text is written quoted with `\\ \" \n \r \t \;` escaped (`StringText.hpp`,
  unit tests in `tests/string_text_tests.cpp`); an unquoted value written by hand reads as it is. 1000 characters
  escaped stay under the reader's 4096-byte line.
- Back while typing put the text back but left the page's "changes pending" flag on, which only ever turned on;
  fixed in its own entry.
- Checked in game (`cp2077_tools/mods/mod_settings/smoke.py`, 18 steps): default and cap, a text with ` ;`, quotes,
  a backslash and edge spaces reaching a `RegisterListenerToClass` listener and user.ini escaped, a 50-character
  text cut to 40; in the pause menu the row shows the text, typing marks it modified, Back while typing puts it back
  and leaves the page open, a click away keeps it, and the page's Back saves it escaped. Not covered: a real mouse
  click and real typing (the bridge's keys are game input, not characters, and `sendkey.ps1`'s cursor moves do not
  reach the menu's cursor), the IME dialog, and a controller.
- Found on the way: `ToConfigVar` (`Variable.cpp`) mapped `Uint32` to `ModConfigVarEnum` (fixed in its own entry).

## 2026-11-27 Menu and listener costs with many settings

- Profiled with 2,400 settings over 30 classes (`../cp2077_tools/mods/mod_settings/stress_gen.py`, `perf.py`; the
  longest frame from the bridge's `longest_frame_ms`). Mod Settings' C++ was 0.02% of the menu's time: the cost is
  the page's redscript and creating and destroying row widgets, about 0.3 ms a row. Old menu code against new, the
  plugin the same:

  | | before | after |
  |---|---|---|
  | open a 240-setting page | 104 to 122 ms | 35 ms |
  | search matching all 2,400 | 1,520 ms | 46 ms |
  | narrow it to 11 results | 1,470 ms | 35 ms |
  | clear the search | 1,260 ms | 17 ms |
  | a value change while results show | 28 ms | 8.5 ms |
  | a value change on a page | 1.6 ms | 1.4 ms |

- Rows spawn 30 a frame (`ModStngsSpawnRowsEvent`, a generation number so a newer page cancels the rest); the
  previous page's rows are hidden at once and removed 60 a frame, as removing 240 at once took about 40 ms.
- The search shows the first 100 results, under a `UI-ModSettings-MoreResults` line ("Showing 100 of N matching
  settings") when more match. Spawning and then clearing a row for every match was most of the 1.5 s.
- A value change rebuilt nothing unless rows showed or hid, but finding out built a string of every listed row's
  path twice and, while searching, read every setting's localized text twice. Now it compares group and name
  CNames, and keeps each setting's earlier search match (`ComputeSearchMatches`: `GetVars` leaves out hidden
  dependents, so the previous results are walked alongside, up to 64 ahead).
- `ModClass::listeners` (the weak handles `RegisterListenerToClass` gives each settings class) was never pruned: a mod
  that drops its objects without unregistering left them for good, and every accepted change still went through
  them. Registering now drops expired entries and an earlier copy of the same instance. Accepting with 20,000 live
  listeners takes 16 ms against 10 ms with none; after dropping them, 9 ms.
- The smoke test passed 16 of 16 (dependent rows still show and hide); screenshots showed the capped search with its
  line on top and a 240-setting page filling in.

## 2026-11-25 Dependencies on a class declared in a module

- `ModSettings.dependency "Module.Class.prop"` never resolved (#37): the parser split class from property at the first
  period, giving class `Module`, and the row always showed. A class in a module is registered under its full name
  (the game's log has `Loaded ClaudeModSettingsModule.ClaudeModuleSettings.moduleSwitch`), and property names hold no
  period, so the split is at the last one. The value is cut off at `=` before this, so `scale=1.5` is unaffected.
- Offline test `module_qualified_class`. The smoke test got a test mod with a class in a module and a row depending on
  it from outside (`../cp2077_tools/mods/mod_settings/mod_settings_module.reds`). In the game (2026-11-26, after two
  launches had failed while another job held the GPU) the smoke test passed 16 of 16: the row hidden with the switch
  off, listed with it on, hidden again. A launch with the v0.2.35 release's own files loaded normally too, checked
  after a report that it closed the game at the loading screen.

## 2026-11-25 Search across every mod's settings

- A search bar above the mod list filters the page to the settings, from every mod, whose name, description, mod or
  category hold all the words typed (case ignored, two characters minimum: one letter matches nearly every setting and
  spawns a row for each). Results are the live rows under a `Mod · Category` header each (the mod alone for its
  uncategorised settings), so Apply, Reset, Back and dependent rows work as on a mod's page. The `·` renders in the
  page's font (raj). Picking a mod clears the search; Defaults and its hint are hidden while searching.
- The bar is the 2.5 mod.io browser's (`base\gameplay\gui\fullscreen\main_menu\modio_browser_menu.inkwidget`,
  `searchBarCanvas`), copied into `mod_settings_main.inkwidget` as the first child of `mod_settings` (renamed
  `search_bar`, `search_input`, `search_placeholder`; its `ModMenuSearchBarController` and list-item controller
  dropped, as they need the browser's game controller). The copy was made on WolvenKit 10 JSON: the file's handles
  are numbered across both copies of the tree (`package` and the cooked `packageData`), so the subtree went into both
  and the whole file was renumbered.
- The controller finds the bar's widgets by path. Script fields added to the widget's `gameController` did not bind
  (the cooked copy held the names once, not in both trees), so the page's own fields stay those of the game's
  settings controller. The placeholder is the game's `UI-Modio-FiltersSorting-Search`; the no-results line is our
  `UI-ModSettings-NoResults`.
- Input: X on a pad (and on the keyboard) focuses the bar through `controller_settings`, the settings menu's spare
  button, which this page hides (`focus_search_bar` exists only in the mod browser's input context). While the bar
  has focus the page's shortcuts are ignored, the rows are not interactive (a hovered row takes A/D as its own), a
  click elsewhere leaves the bar, and Back leaves the bar before it closes the page.
- While results show, the mod list greys out: each entry goes to its `Default` state (no `Selected` highlight on the
  open mod) and its label's `tintColor` and `opacity` bindings are swapped for `MainColors.Grey` at 0.4, then put back
  (`MenuLabel.MainColor`, `MenuLabel.MainOpacity`). The label's style-bound opacity wins over opacity set on the entry,
  `mods` or `mod_flex` (none showed), and the HDR red faded alone only from 255 to 177 in a screenshot.
- The smoke test puts text in through a helper calling `OnSearchTextChanged`: the bridge's keys are game input, which
  a text field does not take as typing. Typing on a real keyboard was checked by hand.

## 2026-11-25 The menu entries are added at load, not shipped as copies of the game's menu files

- `ModSettings.archive` carried full copies of `menu.inkmenu` and `pregame_menu.inkmenu` with the page's entry (and
  the pregame `MenuScenario_ModSettings`) added. Copies go stale with every patch that adds a menu: the 2.3 copies on
  2.5 lacked `glamdoc` and five others, and the Glamdoc screen came up empty (fixed by rebuilding them in 0.2.27, and
  again offered by a third-party archive and #34). Two mods shipping copies of one file also leave only one working.
- Now `Hooks/ResourceSerializer_OnDependenciesReady.cpp` adds them when the game loads either file: a copy of the
  game's `settings_main` entry with our name and widget, and the scenario name. It skips a file that already has the
  entry (an old archive). The hook is the one ArchiveXL's resource patching uses (hash 3892979844, finished objects
  at 0x230); ArchiveXL's own patching does not cover `inkMenuResource`, and Codeware's `Resource/PostLoad` would have
  added a requirement. The loader has already fetched the entries' widgets at this point, so ours is loaded here.
- Checked in game with an archive holding only the widget and localization: both files came through the hook at
  startup with vanilla's 35 and 60 entries and got ours; the smoke test passed, the page opening from the pause menu
  and, in a new step, from the main menu (the added scenario).

## 2026-11-20 Lists from C++ (enum variables), ApiVersion

- Let There Be Flight's Land at Destination became a three-way list registered from C++, and `AddVariable` had no
  enum path (the case was commented out). `AddVariable` now takes an enum type's name as `type`: a list of its values
  in order, each shown as the localization key `<displayName>-<value name>`, the value and default an index. No change
  to the `Variable` struct, so plugins built against the old header still work.
- Saved text is a value's name (as `Write` writes it, through the enum type) or an index. A Bool saved under the same
  name carries over as the list's first or second value: `Write` saves Bools as `false` / `true` (Jack's file has
  `landAtDestination = true`), so those are read as 0 and 1. LTBF relies on this.
- `ApiVersion()` (exported, 1) tells a plugin lists are there; older releases lack the export. A type it does not know
  is logged with the variable's name (the format string was `{}` in a printf-style call).
- Checked in game through LTBF (its `wheel_landing.py`, this build's dll put in for the run): the list registered,
  showed and set by index through `ModConfigVarEnum`, and saved as the value's name.

## 2026-11-09 Dependencies with a value, saving, Defaults, Back in the pause menu

- `ModSettings.dependency "[Class.]prop=value"` never matched (#21): the value kept its `=` and the property name kept
  `=value`. `ReadDependency` returns the dependency by value now, so it no longer leaks a `calloc` per field.
- Back saved twice (`OnBack` called `AcceptChanges` after `CheckSettings` had), and every save backs up `user.ini`
  first, so `user.ini.bak` always held the file just written. `AcceptChanges` now writes only when a variable has an
  unaccepted change, and a save accepts (and so notifies listeners about) only the variables that changed.
- Defaults on one mod reset the global `changesRequested`, hiding Apply and Reset for other mods' pending changes;
  it is recomputed from every variable (`ModSettings::HasChanges`).
- Rows that depend on a setting show or hide when it changes, not only after Apply: a change queues
  `ModStngsRowsChangedEvent` and the page is rebuilt a frame later if its rows differ. The page returns early when no
  mod has settings, instead of reading `m_data[0]` of an empty array.
- Back in Mod Settings opened from the pause menu never saved: the game's `MenuScenario_PauseMenu.GoBack` hands
  `OnBack` to `settings_main` only and switches straight to `pause_menu` for any other page, so unapplied changes
  stayed pending and were lost at exit. `MenuScenario_PauseMenu.OnBack` is wrapped to hand it to
  `mod_settings_main`, which saves and asks to close (`OnCloseModSettingsScreen`, now handled there too). The main
  menu's `MenuScenario_ModSettings` already did this. Older than these changes: the smoke test's new Back step
  found it.
- The dependency parsing is in `DependencyString.hpp`, plain `std::string`, with the repo's first offline tests
  (`tests/`, `ctest --test-dir build`, run by `build.yaml`).
- In game, the smoke test passed 11 of 11, twice: both dependency forms, Defaults on a second mod, a save with nothing
  changed leaving `user.ini` and `user.ini.bak` byte for byte, one accepted notification for one changed variable,
  and on the open page "Shown at 7" listed after requesting `testNumber=7` without Apply, then Esc saving once
  (`user.ini.bak` the file from before) and returning to the pause menu. The menu step's earlier misses were the
  pause menu not opening right after the load (`../cp2077_tools/docs/mod_tests_plan.md`). Not seen in the game: the
  empty-page guard (it needs a run with no mod registering settings) and Back from the main menu's page.

## 2026-11-08 Categories and rows in the order a mod gives

- Rows ignored `ModSettings.order`: the three-argument `ReadProperty` parsed the attribute with the field's own type
  (a Bool or a Float field), so a row's order came out wrong. It is read as a `Uint32` now
  (`ScriptDefinitions/ScriptProperty.hpp`).
- A category made by `AddVariable` (C++) had order 0 and listed before every script category, even one a script
  class gave `ModSettings.category.order`. A category's order is now the lowest any class gives it, from the first
  field in each class that gives one; a category no class orders lists after the ordered ones, in the order found
  (`GetCategories`, `ModCategory::kUnordered`). No change to the `Variable` ABI.
- In game with Let There Be Flight's re-organised settings (`../cp2077_tools/mods/let_there_be_flight/
  settings_menu_check.py`, ManualSave-191): its eight categories and every row in the order its fields give, which
  0.2.28 did not. The smoke test passed 5 of 6 twice; the pause menu step did not find the menu list, the timing
  failure `../cp2077_tools/docs/mod_tests_plan.md` notes, before any Mod Settings page opens.

## 2026-10-31 Hooks renamed to the game's own names

Decision: every hook and direct call whose address hash has a SHA-confirmed name in
`IDA_Cyberpunk_2077` is named `<Class>_<Method>` after it, with the demangled signature above it,
as LTBF did the same day. Why: `ReleaseScriptData` (3993832650) is really
`CScriptedDataEnvironment::~CScriptedDataEnvironment`, so it is now `CScriptedDataEnvironment_dtor`
and its file follows. `ApplyOverrides` is `Manager_ApplyOverrides` (`game::input::Manager`), and the
direct call `ClearRuntimeDataOnRawMappings` is `ClearRuntimeDataOnRawMappings_Expensive`. `SkipKey`
(`ink::SkipKey`) and `CalcHash` (`red::String::CalcHash`) were already right. The commented-out hooks
got their names too; `ListenForInputCallback` (3729004759) is the one hash not named yet.
`Hooks/ApplyOverrides.*` keep their names: they hold the input-override code, not one hook.

## 2026-09-13 Game 2.31

v0.2.21 (built for 2.30) loads and works on game 2.31 unchanged; pins bumped to the 2.31 SDK so the
next tag reads "for 2.31".
