// Copyright (c) 2026 GYXS (孤影). All rights reserved.
// Plugin: dk2_i18n (Door Kickers 2 DLL Plugin)
// License: Non-Commercial Open-Source Attribution (based on CC BY-NC-SA 4.0)
//   - Source code must remain open under the same license (no closed-source forks).
//   - Commercial use, paid bundles, and ad-monetized re-uploads are prohibited.
//   - Redistributions must retain this notice, author credit, and original URL.
// Repo: https://github.com/fastwalkergy/doorkickers-translation
// See LICENSE file for full terms and disclaimer.

#include "TranslationTable.h"
#include "TranslationCatalog.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <sstream>
#include <tuple>

namespace i18n {
namespace {

bool IsSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::string Trim(std::string s)
{
    size_t begin = 0;
    while (begin < s.size() && IsSpace(s[begin])) {
        ++begin;
    }
    size_t end = s.size();
    while (end > begin && IsSpace(s[end - 1])) {
        --end;
    }
    return s.substr(begin, end - begin);
}

std::string ToLower(std::string s)
{
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool ReadFileBytes(const std::filesystem::path& path, std::string& out)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

std::string StripLeadingAt(std::string s)
{
    size_t i = 0;
    while (i < s.size() && s[i] == '@') {
        ++i;
    }
    return s.substr(i);
}

struct Conversion {
    int stars = 0;
    std::string length;
    char conversion = 0;

    bool operator==(const Conversion& other) const
    {
        return stars == other.stars && length == other.length && conversion == other.conversion;
    }
};

std::vector<Conversion> ExtractConversions(const std::string& s)
{
    static const char* kSpecifiers = "diouxXeEfFgGaAcspn%";
    std::vector<Conversion> out;

    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') {
            continue;
        }
        size_t j = i + 1;
        if (j >= s.size()) {
            break;
        }
        if (s[j] == '%') {
            ++i;
            continue;
        }
        if (IsSpace(s[j])) {
            // "50% off": a percent sign followed by whitespace is literal UI text, not a conversion.
            continue;
        }

        Conversion conv;
        bool ok = true;

        while (j < s.size() && (s[j] == '-' || s[j] == '+' || s[j] == ' ' || s[j] == '#' || s[j] == '0' ||
                                s[j] == '\'')) {
            ++j;
        }
        if (j < s.size() && s[j] == '*') {
            ++conv.stars;
            ++j;
        } else {
            while (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) {
                ++j;
            }
        }
        if (j < s.size() && s[j] == '.') {
            ++j;
            if (j < s.size() && s[j] == '*') {
                ++conv.stars;
                ++j;
            } else {
                while (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) {
                    ++j;
                }
            }
        }
        if (j < s.size() && (s[j] == 'h' || s[j] == 'l' || s[j] == 'L' || s[j] == 'j' || s[j] == 'z' ||
                             s[j] == 't')) {
            char c = s[j++];
            conv.length.push_back(c);
            if ((c == 'h' || c == 'l') && j < s.size() && s[j] == c) {
                conv.length.push_back(s[j++]);
            }
        }
        if (j >= s.size()) {
            break;
        }
        conv.conversion = s[j];
        if (!std::strchr(kSpecifiers, conv.conversion)) {
            ok = false;
        }
        if (ok) {
            out.push_back(conv);
            i = j;
        }
    }
    return out;
}

bool EndsWith(const std::string& value, const std::string& suffix)
{
    return value.size() >= suffix.size() &&
           value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string FormatIssue(const std::string& file, int line, const std::string& message)
{
    std::ostringstream ss;
    if (!file.empty()) {
        ss << file << ':';
    }
    if (line > 0) {
        ss << line << ':';
    }
    ss << ' ' << message;
    return ss.str();
}

std::filesystem::path LastPathSegment(const std::string& value)
{
    size_t pos = value.find_last_of("/\\");
    return std::filesystem::path(pos == std::string::npos ? value : value.substr(pos + 1));
}

std::string ReadLanguageIni(const std::string& content)
{
    std::istringstream in(content);
    std::string line;
    while (std::getline(in, line)) {
        std::string trimmed = Trim(line);
        if (trimmed.empty() || trimmed[0] == '#') {
            continue;
        }
        size_t eq = trimmed.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string key = ToLower(Trim(trimmed.substr(0, eq)));
        std::string value = ToLower(Trim(trimmed.substr(eq + 1)));
        if (key == "lang" && !value.empty() && value != "auto") {
            return value;
        }
    }
    return {};
}

std::string DetectLanguageFromOptions(const std::filesystem::path& optionsXml)
{
    std::string content;
    if (!ReadFileBytes(optionsXml, content)) {
        return {};
    }

    size_t pos = 0;
    while ((pos = content.find("path", pos)) != std::string::npos) {
        size_t j = pos + 4;
        while (j < content.size() && std::isdigit(static_cast<unsigned char>(content[j]))) {
            ++j;
        }
        if (j == pos + 4) {
            pos = j;
            continue;
        }
        while (j < content.size() && (content[j] == ' ' || content[j] == '\t')) {
            ++j;
        }
        if (j >= content.size() || content[j] != '=') {
            pos = j;
            continue;
        }
        ++j;
        while (j < content.size() && (content[j] == ' ' || content[j] == '\t')) {
            ++j;
        }
        if (j >= content.size() || (content[j] != '"' && content[j] != '\'')) {
            pos = j;
            continue;
        }
        char quote = content[j++];
        size_t end = content.find(quote, j);
        if (end == std::string::npos) {
            break;
        }
        std::string path = content.substr(j, end - j);
        std::filesystem::path segment = LastPathSegment(path);
        std::string name = segment.string();
        if (name.rfind("localization_", 0) == 0) {
            std::string code = LanguageCodeFromLocalizationFolder(name);
            if (!code.empty() && code != "en") {
                return code;
            }
        }
        pos = end + 1;
    }
    return {};
}

} // namespace

void ParseTranslationText(const std::string& content, std::vector<std::pair<std::string, std::string>>& entries,
                          std::vector<ParseIssue>& issues)
{
    size_t start = 0;
    if (content.size() >= 3 && static_cast<unsigned char>(content[0]) == 0xEF &&
        static_cast<unsigned char>(content[1]) == 0xBB && static_cast<unsigned char>(content[2]) == 0xBF) {
        start = 3;
    }

    int lineNumber = 0;
    size_t i = start;
    while (i <= content.size()) {
        size_t end = content.find('\n', i);
        bool last = end == std::string::npos;
        if (last) {
            end = content.size();
        }
        std::string line = content.substr(i, end - i);
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }

        std::string trimmed = Trim(line);
        if (!trimmed.empty() && trimmed[0] != '#') {
            if (trimmed[0] == '@') {
                size_t eq = trimmed.find('=');
                if (eq == std::string::npos) {
                    issues.push_back({lineNumber, "expected '=' after @key"});
                } else {
                    std::string key = Trim(trimmed.substr(0, eq));
                    std::string value = Trim(trimmed.substr(eq + 1));
                    if (key.size() <= 1) {
                        issues.push_back({lineNumber, "empty @key"});
                    } else {
                        entries.emplace_back(std::move(key), std::move(value));
                    }
                }
            } else if (trimmed[0] == '"') {
                size_t p = 1;
                std::string key;
                bool closed = false;
                bool badEscape = false;
                while (p < trimmed.size()) {
                    char c = trimmed[p++];
                    if (c == '"') {
                        closed = true;
                        break;
                    }
                    if (c == '\\') {
                        if (p >= trimmed.size()) {
                            badEscape = true;
                            break;
                        }
                        char e = trimmed[p++];
                        switch (e) {
                        case '"': key.push_back('"'); break;
                        case '\\': key.push_back('\\'); break;
                        case 'n': key.push_back('\n'); break;
                        case 't': key.push_back('\t'); break;
                        default:
                            key.push_back('\\');
                            key.push_back(e);
                            break;
                        }
                    } else {
                        key.push_back(c);
                    }
                }
                if (!closed || badEscape) {
                    issues.push_back({lineNumber, "unterminated quoted key"});
                } else {
                    while (p < trimmed.size() && (trimmed[p] == ' ' || trimmed[p] == '\t')) {
                        ++p;
                    }
                    if (p >= trimmed.size() || trimmed[p] != '=') {
                        issues.push_back({lineNumber, "expected '=' after quoted key"});
                    } else if (key.empty()) {
                        issues.push_back({lineNumber, "empty quoted key"});
                    } else {
                        std::string value = Trim(trimmed.substr(p + 1));
                        entries.emplace_back(std::move(key), std::move(value));
                    }
                }
            } else {
                issues.push_back({lineNumber, "line must start with '@key=' or '\"source\"='"});
            }
        }

        if (last) {
            break;
        }
        i = end + 1;
    }
}

bool NormalizeTranslation(const std::string& key, const std::string& value, std::string& out, std::string& reason)
{
    if (key.empty()) {
        reason = "empty key";
        return false;
    }

    std::string text = StripLeadingAt(value);
    if (Trim(text).empty()) {
        reason = "empty translation";
        return false;
    }

    size_t hash = key.find("##");
    if (hash != std::string::npos) {
        std::string suffix = key.substr(hash);
        if (EndsWith(text, suffix)) {
            // Already carries the exact ImGui ID suffix.
        } else if (text.find("##") != std::string::npos) {
            reason = "translation has a different ## suffix than the source";
            return false;
        } else if (suffix.find('%') == std::string::npos) {
            text += suffix;
        } else {
            reason = "translation must keep the source ## suffix including its format specifiers";
            return false;
        }
    }

    std::vector<Conversion> keyConversions = ExtractConversions(key);
    std::vector<Conversion> valueConversions = ExtractConversions(text);
    if (!(keyConversions == valueConversions)) {
        reason = "printf placeholders differ from the source";
        return false;
    }

    out = std::move(text);
    return true;
}

const char* TranslationTable::InternLocked(const std::string& text)
{
    pool_.push_back(text);
    return pool_.back().c_str();
}

void TranslationTable::LoadFromEntries(const std::vector<std::pair<std::string, std::string>>& orderedEntries,
                                       std::vector<std::string>* issues)
{
    std::unique_lock<std::shared_mutex> lock(mutex_);
    std::unordered_map<std::string, const char*> next;

    for (const auto& entry : orderedEntries) {
        if (Trim(entry.second).empty()) {
            next.erase(entry.first);
            continue;
        }
        std::string normalized;
        std::string reason;
        if (!NormalizeTranslation(entry.first, entry.second, normalized, reason)) {
            if (issues) {
                issues->push_back("key \"" + entry.first + "\": " + reason);
            }
            continue;
        }
        next[entry.first] = InternLocked(normalized);
    }

    map_.swap(next);
}

const char* TranslationTable::Lookup(const std::string& key) const
{
    std::shared_lock<std::shared_mutex> lock(mutex_);
    auto it = map_.find(key);
    return it == map_.end() ? nullptr : it->second;
}

bool TranslationTable::Lookup(const char* key, const char*& out) const
{
    if (!key) {
        return false;
    }
    const char* found = Lookup(std::string(key));
    if (!found) {
        return false;
    }
    out = found;
    return true;
}

size_t TranslationTable::Size() const
{
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return map_.size();
}

void TranslationTable::Clear()
{
    std::unique_lock<std::shared_mutex> lock(mutex_);
    map_.clear();
    pool_.clear();
}

LoadStats LoadLanguageIntoTable(const std::vector<std::filesystem::path>& translationRoots, const std::string& lang,
                                TranslationTable& table)
{
    LoadStats stats;
    std::vector<std::pair<std::string, std::string>> allEntries;

    for (const auto& root : translationRoots) {
        std::filesystem::path dir = root / lang;
        std::error_code ec;
        if (!std::filesystem::is_directory(dir, ec)) {
            continue;
        }

        struct FileEntry {
            int group = 2;
            std::string name;
            std::filesystem::path path;
        };
        std::vector<FileEntry> files;
        for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code fileEc;
            if (!it->is_regular_file(fileEc)) {
                continue;
            }
            std::string name = it->path().filename().string();
            if (it->path().extension() != ".txt" || IsGeneratedOutput(it->path())) {
                continue;
            }
            int group = 2;
            if (name == "00_core.txt") {
                group = 0;
            } else if (name == "global.txt") {
                group = 1;
            } else if (name == "99_custom.txt") {
                group = 3;
            }
            files.push_back({group, name, it->path()});
        }
        std::sort(files.begin(), files.end(), [](const FileEntry& a, const FileEntry& b) {
            return std::tie(a.group, a.name) < std::tie(b.group, b.name);
        });

        for (const auto& file : files) {
            std::string content;
            if (!ReadFileBytes(file.path, content)) {
                stats.issues.push_back(file.path.string() + ": cannot read file");
                continue;
            }
            ++stats.files;
            std::vector<ParseIssue> parseIssues;
            size_t before = allEntries.size();
            ParseTranslationText(content, allEntries, parseIssues);
            for (const auto& issue : parseIssues) {
                stats.issues.push_back(FormatIssue(file.path.string(), issue.line, issue.message));
            }
            (void)before;
        }
    }

    table.LoadFromEntries(allEntries, &stats.issues);
    stats.entries = allEntries.size();
    return stats;
}

std::string LanguageCodeFromLocalizationFolder(const std::string& folderName)
{
    std::string name = ToLower(folderName);
    std::filesystem::path segment = LastPathSegment(name);
    name = segment.string();
    if (name.rfind("localization_", 0) == 0) {
        name = name.substr(13);
    }
    static const std::pair<const char*, const char*> kMap[] = {
        {"chinese_simplified", "zh"}, {"french", "fr"},       {"german", "de"},   {"japanese", "ja"},
        {"korean", "ko"},             {"polish", "pl"},       {"portuguese", "pt"}, {"romanian", "ro"},
        {"russian", "ru"},            {"spanish", "es"},      {"ukrainian", "uk"}, {"english", "en"},
    };
    for (const auto& entry : kMap) {
        if (name == entry.first) {
            return entry.second;
        }
    }
    return {};
}

std::string DetectLanguage(const std::filesystem::path& configTranslations, const std::filesystem::path& modTranslations,
                           const std::filesystem::path& saveDir)
{
    for (const auto& dir : {configTranslations, modTranslations}) {
        if (dir.empty()) {
            continue;
        }
        std::string content;
        if (ReadFileBytes(dir / "language.ini", content)) {
            std::string explicitLang = ReadLanguageIni(content);
            if (!explicitLang.empty()) {
                return explicitLang;
            }
        }
    }

    if (!saveDir.empty()) {
        std::string fromOptions = DetectLanguageFromOptions(saveDir / "options.xml");
        if (!fromOptions.empty()) {
            return fromOptions;
        }
    }
    return "en";
}

std::string ComputeTranslationsSignature(const std::vector<std::filesystem::path>& translationRoots,
                                         const std::vector<std::filesystem::path>& extraFiles)
{
    std::vector<std::string> lines;
    for (const auto& root : translationRoots) {
        std::error_code ec;
        if (root.empty() || !std::filesystem::exists(root, ec)) {
            lines.push_back("missing|" + root.generic_string());
            continue;
        }
        std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied,
                                                         ec);
        std::filesystem::recursive_directory_iterator end;
        for (; !ec && it != end; it.increment(ec)) {
            std::error_code fileEc;
            if (!it->is_regular_file(fileEc)) {
                continue;
            }
            if (IsGeneratedOutput(it->path())) {
                continue; // our own output, not a translation input
            }
            auto size = std::filesystem::file_size(it->path(), fileEc);
            auto time = std::filesystem::last_write_time(it->path(), fileEc);
            std::ostringstream line;
            line << "F|" << it->path().generic_string() << '|' << size << '|' << time.time_since_epoch().count();
            lines.push_back(line.str());
        }
    }
    for (const auto& file : extraFiles) {
        std::error_code ec;
        bool exists = !file.empty() && std::filesystem::exists(file, ec);
        auto size = exists ? std::filesystem::file_size(file, ec) : 0;
        auto time = exists ? std::filesystem::last_write_time(file, ec) : std::filesystem::file_time_type{};
        std::ostringstream line;
        line << "E|" << file.generic_string() << '|' << (exists ? 1 : 0) << '|' << size << '|'
             << time.time_since_epoch().count();
        lines.push_back(line.str());
    }
    std::sort(lines.begin(), lines.end());
    std::string out;
    for (const auto& line : lines) {
        out += line;
        out.push_back('\n');
    }
    return out;
}

} // namespace i18n
