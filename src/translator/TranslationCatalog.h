// Copyright (c) 2026 GYXS (孤影). All rights reserved.
// Plugin: dk2_i18n (Door Kickers 2 DLL Plugin)
// License: Non-Commercial Open-Source Attribution (based on CC BY-NC-SA 4.0)
//   - Source code must remain open under the same license (no closed-source forks).
//   - Commercial use, paid bundles, and ad-monetized re-uploads are prohibited.
//   - Redistributions must retain this notice, author credit, and original URL.
// Repo: https://github.com/fastwalkergy/doorkickers-translation
// See LICENSE file for full terms and disclaimer.

#pragma once

#include <cstddef>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "TranslationTable.h"

namespace i18n {

// One translatable source string, together with where it came from and its current translation (if any).
struct CatalogEntry {
    std::string text;        // source text / translation key
    std::string translation; // current translation of the active language, empty if untranslated
    std::string mod;         // active mod folder name (or "game")
    std::string modName;     // <name> from mod.xml, if available
    std::string origin;      // relative file path or module name
    std::string context;     // "@key", "xml:text", "xml:tooltip", "dll:string", "runtime", ...
    int hits = 0;            // runtime observations
    bool translated = false;
};

struct CatalogReport {
    size_t mods = 0;
    size_t files = 0;
    size_t entries = 0;
    size_t untranslated = 0;
    size_t missing = 0;
    std::string outDir;
};

// Conservative filter for candidate human-readable UI strings. Rejects localization keys, paths, symbols,
// PE section names, numeric/hex tokens and strings with control characters.
bool IsTranslatableText(const std::string& text);

// Stricter filter for source UI strings offered to translators (runtime misses and DLL .rdata literals).
// Requires capitalized human-readable text and rejects CJK/already-localized text, timestamps, key names,
// CRT/POSIX diagnostics, log format strings and CamelCase API identifiers.
bool IsLikelyUiText(const std::string& text);

// Quotes a source string for the framework's translation file format ("source"=value).
std::string QuoteCatalogKey(const std::string& key);

// Reads the human-readable <name> from a mod's mod.xml.
std::string ReadModName(const std::filesystem::path& modDir);

// Resolves path0..pathN attributes from <Mods> in options.xml; relative paths are against gameDir.
std::vector<std::filesystem::path> ParseActiveModPaths(const std::filesystem::path& optionsXml,
                                                       const std::filesystem::path& gameDir);

// True for files this framework generates (missing_keys.* and anything inside _export/).
bool IsGeneratedOutput(const std::filesystem::path& path);

// Unified store for untranslated strings observed at runtime and for static exports of all enabled mods.
// Runtime observations are thread-safe; exports run on the main thread (button callback).
class TranslationCatalog {
  public:
    // Records a string that the hook chain could not translate. origin is e.g. "dk2_visible_lasers.dll".
    // Repeated hits only bump the hit count; missing_keys is marked dirty only when a new string appears.
    void Observe(const std::string& text, const std::string& origin, const std::string& mod = {}, int hits = 1);

    // Substrings of observed strings to ignore when collecting misses (from the user's ignore.txt).
    void SetIgnorePatterns(std::vector<std::string> patterns);

    void ClearRuntime();
    size_t MissingCount() const;
    bool MissingDirty() const;
    void AcknowledgeMissing();

    // Scans every enabled mod in options.xml (localization/*.txt, XML text attributes, native/*.dll strings),
    // merges runtime observations, and writes _export/{catalog.tsv,template.txt,by_mod/*.txt,README.txt}.
    CatalogReport ExportAll(const std::filesystem::path& optionsXml, const std::filesystem::path& gameDir,
                            const std::filesystem::path& outDir, const TranslationTable& table);

    // Writes missing_keys.txt / .tsv plus missing_by_mod\*.txt. Pass optionsXml and gameDir to also scan all
    // enabled mods statically (so mods whose UI was never opened still show up); omit them for runtime-only output.
    // With a static scan, also writes missing_localization.txt for @key entries lacking a Chinese translation.
    CatalogReport ExportMissing(const std::filesystem::path& outDir, const TranslationTable& table,
                                const std::filesystem::path& optionsXml = {},
                                const std::filesystem::path& gameDir = {});

  private:
    struct Observation {
        int hits = 0;
        std::string origin;
        std::string mod;
    };

    std::vector<CatalogEntry> BuildCatalog(const std::filesystem::path& optionsXml,
                                           const std::filesystem::path& gameDir, const TranslationTable& table,
                                           size_t* fileCount) const;

    mutable std::mutex mutex_;
    std::map<std::string, Observation> observations_;
    std::vector<std::string> ignorePatterns_;
    bool dirty_ = false;
};

} // namespace i18n
