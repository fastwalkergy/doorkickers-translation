# DK2 Translation Framework (dk2_i18n)

A universal runtime translation plugin for **Door Kickers 2**, built on **dk2ml API v3** (requires dk2ml 2.1.0, 64-bit).

It reads external UTF-8 text files and replaces hard-coded English in the dk2ml Modloader screen, game GUI XML and plugin ImGui windows at runtime. **Players and translators never recompile any DLL** — editing `.txt` takes effect immediately. It also exports every string from all enabled mods in one click so translators in different languages can collaborate.

[中文说明](README_zh.md)

---

## Repository layout

```
dk2ml/            dk2ml API v3 headers (dk2ml.h, dk2ml.hpp), required to build
LICENSE        non-commercial open-source attribution license (bilingual)
src/
  Plugin.cpp      dk2ml plugin entry, hook registration, options, language detection, manual reload
  translator/
    TranslationTable.h/.cpp    translation file parsing, validation, lookup, string pool
    XmlRewriter.h/.cpp         GUI XML text attribute rewriting + unmatched-string callback
    TranslationCatalog.h/.cpp  full-mod scanning, export and runtime miss attribution
mod/
  mod.xml          mod metadata
  translations/zh/   bundled Simplified Chinese translations (00_core.txt, etc.)
```

---

## 1. How to use (start here)

### 1.1 Player installation

Prerequisite: `dk2ml.dll` and `dbghelp.dll` (dk2ml 2.1.0) are present in the game folder.

1. Place this entire mod folder in one of:
   - `%LOCALAPPDATA%\KillHouseGames\DoorKickers2\mods_upload\dk2_i18n\` (recommended: writable, never overwritten by Workshop updates)
   - `<game folder>\mods\dk2_i18n\`
   - or subscribe to it on the Steam Workshop
2. Expected layout:
   ```
   dk2_i18n/
     mod.xml
     translations/zh/*.txt      # bundled translations
     native/dk2_i18n.dll        # compiled plugin (not stored in this repository)
   ```
   The repository does not contain a prebuilt DLL: get `native\dk2_i18n.dll` from the Steam Workshop page of this mod, or build it yourself (§2).
3. Enable the mod in the in-game **Mods** menu, then **quit the game completely and relaunch from Steam** (native DLL plugins load only at startup). On first native-DLL launch, accept the code authorization prompt.
4. The Modloader settings page shows a **Translation Framework** section, and the home page status line displays the active language, entry count and untranslated count.

### 1.2 Language selection

Priority, highest first:

1. `lang=zh` in `translations\language.ini` (player override directory first, then mod directory; `lang=auto` is equivalent to unset)
2. Current game language: first enabled `mods/localization_*` package in `%LOCALAPPDATA%\KillHouseGames\DoorKickers2\options.xml` (e.g. `localization_chinese_simplified` → `zh`)
3. Fallback `en` (no translation, original text preserved)

You can also pick a language from the **Translation** dropdown in the Modloader settings page (writes `language.ini` and reloads immediately).

### 1.3 Where translation files go

Two directories are read with identical syntax; **the user directory loads last and overrides bundled files**:

- Bundled: `<this mod>\translations\<language>\`
- Player override: `<config dir>\translations\<language>\`, where the config dir is the one dk2ml gives the plugin (`GetConfigDir()`).

On the normal Steam build the player override directory is `%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml\dk2_i18n\translations\<language>\`. The sandboxed build (`DoorKickers2_sandbox.exe`) redirects `%LOCALAPPDATA%` into its package folder, so the directory becomes `%LOCALAPPDATA%\Packages\killhousegames.doorkickers2.sandbox\AC\KillHouseGames\DoorKickers2\dk2ml\dk2_i18n\translations\<language>\`. Click **Open translations folder** in the settings page to open the exact path.

Edits are **not** auto-reloaded: click **Reload translations** in the settings page after editing `.txt` files. No game restart needed. A reload also clears the collected untranslated-string list, so the untranslated count in the status line reflects the new translation files.

### 1.4 File format

UTF-8 (with or without BOM). Lines starting with `#` are comments; blank lines are ignored. Two forms:

```ini
# 1) Game / loader @key form
@menu_generic_back=Back

# 2) Literal source English (key is the original text, spaces and punctuation allowed)
"MODLOADER"=Mod Loader
"MOD SETTINGS"=Mod Settings
"Toggle lasers"=Toggle lasers
```

Rules:

- **Load order** (later overrides earlier): `00_core.txt` → `global.txt` → remaining `*.txt` (sorted by filename; `<dllname>.dll.txt` recommended) → `99_custom.txt`. Generated files (`missing_keys.txt`, `template.txt`, `_export\`) are never loaded.
- **Empty value** (e.g. `"Beam"=`) removes the entry and falls back to the original text.
- **ImGui `##ID` suffix**: if the source contains `##...`, the translation must keep the same suffix. If the suffix has no format specifiers and the translation omits it, the framework appends it automatically. Mismatched suffixes are rejected.
- **printf placeholders**: `%s`, `%d`, `%.1f`, `%%`, etc. must appear with the same types and order in the translation, otherwise the entry is discarded and the reason is logged to `dk2ml.log`. A `%` followed by whitespace (as in `50% off`) is treated as a literal percent sign, not a placeholder.
- Translations must not start with `@` (stripped). XML special characters `< > & " '` are escaped automatically — write plain text.

### 1.5 Translator workflow (one-click export)

Click **Export all mod texts** in the Modloader **Translation Framework** section. The plugin scans every enabled mod listed in `options.xml` — `localization/*.txt`, GUI XML text attributes and `native/*.dll` strings — merges runtime observations, and writes to `%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml\dk2_i18n\translations\_export\`:

| File | Purpose |
| --- | --- |
| `catalog.tsv` | UTF-8 BOM, Excel-ready; columns `source_text / translation / mod / mod_name / origin / context / hits` |
| `template.txt` | All untranslated `"source"=` lines; copy into `translations\<your language>\` and start translating |
| `by_mod\<modID>.txt` | Same template split per mod, for dividing work among translators |
| `README.txt` | Notes on the exported files |

Clicking **Export missing keys** scans every enabled mod statically (no need to visit every screen in-game) and merges runtime hits into:

| File | Purpose |
| --- | --- |
| `missing_keys.txt` | All untranslated UI source strings grouped by mod, `"source"=` lines ready to fill in |
| `missing_keys.tsv` | UTF-8 BOM with mod, origin, context and hit count |
| `missing_by_mod\<modID>.txt` | Per-mod `"source"=` templates |
| `missing_localization.txt` | Enabled-mod `@key` entries with an English source and no localized value |

Only strings from an enabled mod's own DLL/XML are observed at runtime. Game dynamic text (save timestamps, mod/campaign titles), dk2ml key names and option values, already-localized text, numeric readouts and CRT/API symbols are filtered out. New runtime misses refresh the status line only; missing-key export runs on demand via **Export missing keys**. Prefer event-driven updates (button clicks, observation events, state changes) over periodic timers or polling; generated outputs are never loaded as translation files. To hide more, create `translations\ignore.txt` in the player override directory: one substring per line, `#` starts a comment; any observed string containing a listed substring is skipped. `ignore.txt` itself is not loaded as a translation pack.

### 1.6 Notes for mod authors

- **Zero changes required**: plain UTF-8 strings passed to ImGui / `AddOption` are matched by source text. Add a stable `##unique_id` to ImGui labels where possible.
- Strings assembled at runtime (e.g. `"Gun: " + name`) cannot be matched by source text. Prefer a complete format string (`"Gun: %s"`) or provide `@key` translations.
- You may ship `<mod>\translations\<lang>\<dllname>.dll.txt` inside your own mod to distribute translations.

---

## 2. How to build

### 2.1 Requirements

- Windows x64 + Visual Studio 2022 or newer (MSVC x64 toolchain)
- C++17, static CRT (`/MT`), UTF-8 source (`/utf-8`)
- No third-party dependencies; this repository alone is sufficient

### 2.2 Single-command build (uses only files in this repo)

Open **x64 Native Tools Command Prompt for VS** and run from the repository root:

```bat
cl /nologo /EHsc /O2 /std:c++17 /MT /utf-8 /DUNICODE /D_UNICODE ^
   /I dk2ml /I src ^
   src\Plugin.cpp ^
   src\translator\TranslationTable.cpp ^
   src\translator\XmlRewriter.cpp ^
   src\translator\TranslationCatalog.cpp ^
   /link /DLL /OUT:dk2_i18n.dll user32.lib shell32.lib
```

This produces `dk2_i18n.dll`. Optionally, a `CMakeLists.txt` (not included in this repository) can build the DLL together with the `TranslatorTests.exe` unit test binary via CMake + Ninja:

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
.\build\TranslatorTests.exe
```

### 2.3 Deploy

1. Create `%LOCALAPPDATA%\KillHouseGames\DoorKickers2\mods_upload\dk2_i18n\native\` and copy `dk2_i18n.dll` there.
2. Copy `mod\mod.xml` and `mod\translations\` into `dk2_i18n\` (matching the layout in 1.1).
3. Close the game before copying (the running game locks the DLL), then relaunch and enable the mod.

---

## 3. How to write code (extending the plugin)

### 3.1 dk2ml plugin entry point

`dk2ml/dk2ml.h` and `dk2ml/dk2ml.hpp` provide symbol resolution and hooking:

```cpp
#include "dk2ml.hpp"

// min API version, name, version, author, URL, game version
DK2ML_PLUGIN_MANIFEST(3, "My Plugin", "1.0.0", "gyxs", "https://github.com/fastwalkergy/doorkickers-translation", 116);

// Declare game symbol bindings at namespace scope (they self-register in their constructors;
// never declare them as locals or temporaries).
dk2ml::Fn<void(void* self)> SomeGameFunc{"Class::Method", dk2ml::Optional};

int SomeGameFuncPre(DK2ML_Regs* regs, void*)
{
    void* self = dk2ml::Arg<void*>(regs, 0); // this
    return DK2ML_CALL_ORIGINAL;              // or DK2ML_SKIP_ORIGINAL
}

DK2ML_EXPORT int DK2ML_PluginInit(const DK2ML_API* api, const DK2ML_PluginInfo* info)
{
    dk2ml::ResolveAll(api);                            // resolves bindings; Optional misses only log
    if (!dk2ml::Hook(api, SomeGameFunc, SomeGameFuncPre)) {
        return 3;
    }
    dk2ml::On(api, DK2ML_EVENT_FRAME, OnFrame);        // per-frame callback
    return 0;                                          // 0 = success
}
```

`DK2ML_API` also exposes `AddOption` (settings controls), `GetConfigDir` (writable plugin directory), `GetGameDir`, `Log`, etc. See the comments in `dk2ml/dk2ml.h` and `dk2ml/dk2ml.hpp`.

### 3.2 Core modules of this project

| Module | Responsibility |
| --- | --- |
| `src/Plugin.cpp` | `DK2ML_PluginInit` entry; `SetupPaths` resolves mod/user directories; `InstallHooks` registers XML, ImGui, `StaticText::ChangeText` hooks; `ObserveHook` attributes a miss to the calling DLL/mod via the return address; `AddOptions` registers the language dropdown, reload and export buttons; `OnFrame` refreshes the status line only when new misses are observed (event-driven, no periodic timers); reload and export run on button events |
| `TranslationTable` | Parses `"source"=translation` and `@key=English` files, validates placeholders / `##` suffixes, applies load-order overrides, and stores translations in a process-lifetime pool for pointer stability |
| `XmlRewriter` | Scans UTF-8 XML for `text`/`tooltip` attributes only, rewrites hits, and forwards unmatched strings to `TranslationCatalog` via a callback. In place-only mode (game-owned buffers) translations longer than the source are skipped and reported |
| `TranslationCatalog` | Parses `pathN` entries in `options.xml` to find all enabled mods, scans `localization/*.txt`, GUI XML (`text`/`tooltip`, matching what the rewriter applies) and `.rdata` strings of `native/*.dll`, merges runtime observations, filters symbols/paths/CRT/font-test samples and runtime readout noise, and exports `catalog.tsv`, `template.txt`, `by_mod/*.txt` and `missing_keys.*` |

### 3.3 Common extensions

- **Add a translatable ImGui entry**: add the symbol to the `IMGUI_HOOK*` table in `Plugin.cpp` and handle it in `ImGuiTextPre` (or `ImGuiVarargTextPre`); look up with `LookupCString` and pass misses to `ObserveHook`.
- **Add a translation source**: extend the load directory list in `TranslationTable` or `TranslationCatalog::BuildCatalog`, and update `IsGeneratedOutput` so generated outputs are never loaded as translation files.
- **Add an option**: construct a `DK2ML_Option` in `AddOptions` (UTF-8, 512-byte limit on label/tooltip) and add its Chinese text to `mod/translations/zh/00_core.txt`.

### 3.4 Pitfalls to respect

- **Heap ownership**: game XML buffers are freed with the game's CRT heap. Only buffers allocated by `dk2ml.dll` (VirtualAlloc, never freed) may be swapped for a larger pointer. Otherwise rewrite in place and never exceed the original length, or the game will crash.
- **Translation pointer lifetime**: the game may hold string pointers indefinitely, so translations live in a pool that is never freed; a manual reload rebuilds the lookup table only.
- **No game objects during init**: `DK2ML_PluginInit` runs before game objects exist; use bindings and hooks only inside callbacks.
- **Diagnostics**: plugin status, missing symbols and rejected entries are logged to `%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml\dk2ml.log`.

---

## Known limitations

- Only string pointers passed to hooks are replaced; the game's built-in `@key` localization tables are untouched.
- Only XML `text` and `tooltip` attributes are rewritten (`nameUI`, `description`, `ttip*`, `<Id name>` and equipment data XML are not touched, and the exporter does not list them). XML is read as UTF-8.
- XML buffers owned by the game cannot grow: a translation whose escaped text is longer than the original attribute stays untranslated, and the skip is logged to `dk2ml.log`. Only XML buffers allocated by dk2ml (the Modloader screen) can exceed their original length.
- Dynamically assembled strings cannot be matched by source text; mod authors should provide complete format strings or `@key` entries.
- Some game builds inline ImGui symbols so they cannot be hooked; missing symbols are logged to `dk2ml.log` and skipped without affecting other hooks. The hook table is trimmed to symbols that exist in game version 116; re-check the symbol names after a game update.

## Credits

- `dk2ml/dk2ml.h` and `dk2ml/dk2ml.hpp` are the plugin API headers of [gabrweu/doorkickers-modloader](https://github.com/gabrweu/doorkickers-modloader); they are included unmodified and remain under the upstream project's license.

## License / 开源与授权协议

This plugin is released under a **Non-Commercial Open-Source Attribution License** (inspired by CC BY-NC-SA 4.0). See the [LICENSE](./LICENSE) file for the full text.

- **Allowed**: Viewing source code, learning, modifying, compiling, and free redistribution.
- **Prohibited**: Commercial use, paid mod packs, paid commissions, and ad-monetized re-uploads.
- **Required**:
  1. Derivative works **must remain open-source** under the same license (no closed-source or DLL-only forks).
  2. Any redistribution or derivative release must prominently credit **GYXS (孤影)**, link to the original repository, and state what changes were made.

> Disclaimer: Provided "AS IS" without warranty. The author is not responsible for game crashes, save corruption, or any other issues caused by using this plugin.

---

本插件采用**非商业性开源署名协议**（参考 CC BY-NC-SA 4.0 精神），完整条款请参阅 [LICENSE](./LICENSE)。

- **允许**：查看源码、学习研究、二次开发、编译及免费分发。
- **禁止**：任何商业用途、付费整合包、付费定制及带广告盈利的转载引流。
- **必须遵守**：
  1. 所有修改版与衍生插件**必须继续以相同协议开源**（严禁闭源或仅发布编译后的 DLL）。
  2. 在其他平台转载、搬运或发布衍生版本时，必须在显眼位置保留原作者 **GYXS（孤影）** 署名、原项目地址及修改说明。

> 免责声明：本插件按“原样”提供，不提供任何担保。作者不对因使用本插件导致的游戏崩溃、存档损坏或其他任何问题承担责任。
