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
#include <deque>
#include <filesystem>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace i18n {

struct ParseIssue {
    int line = 0;
    std::string message;
};

// Parses UTF-8 translation text (optional BOM, '#' comments, blank lines).
// Supported lines: `@key=value` and `"source text"=value` (quoted keys support \" \\ \n \t).
void ParseTranslationText(const std::string& content, std::vector<std::pair<std::string, std::string>>& entries,
                          std::vector<ParseIssue>& issues);

// Validates one key/value pair and produces the text actually shown:
// - strips leading '@' from the value;
// - keeps/auto-appends the ImGui "##..." suffix from the key;
// - rejects values whose printf conversion sequence differs from the key's.
bool NormalizeTranslation(const std::string& key, const std::string& value, std::string& out, std::string& reason);

// Holds the active dictionary. Values point into a deque that is never cleared, so pointers handed to the game stay
// valid across reloads.
class TranslationTable {
  public:
    void LoadFromEntries(const std::vector<std::pair<std::string, std::string>>& orderedEntries,
                         std::vector<std::string>* issues = nullptr);

    // Returns a stable pointer to the translation, or nullptr if the key is unknown.
    const char* Lookup(const std::string& key) const;
    bool Lookup(const char* key, const char*& out) const;

    size_t Size() const;
    void Clear();

  private:
    const char* InternLocked(const std::string& text);

    mutable std::shared_mutex mutex_;
    std::unordered_map<std::string, const char*> map_;
    std::deque<std::string> pool_;
};

struct LoadStats {
    size_t files = 0;
    size_t entries = 0;
    std::vector<std::string> issues;
};

// Loads <root>/<lang>/*.txt from each root in order (later roots override earlier ones), with file order inside a
// root: 00_core.txt, global.txt, *.txt (sorted), 99_custom.txt. language.ini and missing_keys.txt are ignored.
LoadStats LoadLanguageIntoTable(const std::vector<std::filesystem::path>& translationRoots, const std::string& lang,
                                TranslationTable& table);

// Explicit language.ini "lang=" wins, then the first localization_* mod path in options.xml, then "en".
std::string DetectLanguage(const std::filesystem::path& configTranslations, const std::filesystem::path& modTranslations,
                           const std::filesystem::path& saveDir);

// Maps a localization mod folder/name (e.g. "localization_chinese_simplified") to a short language code.
std::string LanguageCodeFromLocalizationFolder(const std::string& folderName);

// Changes when any translation file, language.ini or options.xml changes (path, size, mtime).
std::string ComputeTranslationsSignature(const std::vector<std::filesystem::path>& translationRoots,
                                         const std::vector<std::filesystem::path>& extraFiles);

} // namespace i18n
