// Copyright (c) 2026 GYXS (孤影). All rights reserved.
// Plugin: dk2_i18n (Door Kickers 2 DLL Plugin)
// License: Non-Commercial Open-Source Attribution (based on CC BY-NC-SA 4.0)
//   - Source code must remain open under the same license (no closed-source forks).
//   - Commercial use, paid bundles, and ad-monetized re-uploads are prohibited.
//   - Redistributions must retain this notice, author credit, and original URL.
// Repo: https://github.com/fastwalkergy/doorkickers-translation
// See LICENSE file for full terms and disclaimer.

#include "TranslationCatalog.h"
#include "XmlRewriter.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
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

bool WriteFileBytes(const std::filesystem::path& path, const std::string& content, bool bom = false)
{
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    FILE* fp = nullptr;
    if (_wfopen_s(&fp, path.c_str(), L"wb") != 0 || !fp) {
        return false;
    }
    if (bom) {
        const unsigned char kBom[3] = {0xEF, 0xBB, 0xBF};
        std::fwrite(kBom, 1, sizeof(kBom), fp);
    }
    if (!content.empty()) {
        std::fwrite(content.data(), 1, content.size(), fp);
    }
    std::fclose(fp);
    return true;
}

bool IsHexDigit(char c)
{
    return std::isxdigit(static_cast<unsigned char>(c)) != 0;
}

bool IsValidUtf8(const std::string& s)
{
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            ++i;
            continue;
        }
        size_t len = 0;
        uint32_t cp = 0;
        if (c >= 0xC2 && c <= 0xDF) {
            len = 2;
            cp = c & 0x1F;
        } else if (c >= 0xE0 && c <= 0xEF) {
            len = 3;
            cp = c & 0x0F;
        } else if (c >= 0xF0 && c <= 0xF4) {
            len = 4;
            cp = c & 0x07;
        } else {
            return false;
        }
        if (i + len > s.size()) {
            return false;
        }
        for (size_t k = 1; k < len; ++k) {
            unsigned char next = static_cast<unsigned char>(s[i + k]);
            if ((next & 0xC0) != 0x80) {
                return false;
            }
            cp = (cp << 6) | (next & 0x3F);
        }
        if ((len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000) || cp > 0x10FFFF ||
            (cp >= 0xD800 && cp <= 0xDFFF)) {
            return false;
        }
        i += len;
    }
    return true;
}

bool ContainsIgnoreCase(const std::string& haystack, const std::string& needle)
{
    return ToLower(haystack).find(ToLower(needle)) != std::string::npos;
}

// Font coverage sample lines in data/gui/font_test.xml (language name + rare glyph soup).
// They are developer diagnostics, never UI text to translate.
bool IsFontCoverageSample(const std::string& s)
{
    static const char* kSamplePrefixes[] = {
        "Chinese: ", "Japanese: ", "Korean: ", "French: ", "German: ",
        "Spanish: ", "Polish: ", "Russian: ", "English: 1234567890"
    };
    for (const char* prefix : kSamplePrefixes) {
        if (s.rfind(prefix, 0) == 0) {
            return true;
        }
    }
    int extB = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c >= 0xF0 && c <= 0xF4 && i + 3 < s.size()) {
            uint32_t cp = ((static_cast<uint32_t>(c & 0x07) << 18) |
                           (static_cast<uint32_t>(static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12) |
                           (static_cast<uint32_t>(static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6) |
                           (static_cast<uint32_t>(static_cast<unsigned char>(s[i + 3]) & 0x3F)));
            if (cp >= 0x20000) {
                ++extB;
            }
            i += 3;
        }
    }
    return extB >= 3;
}

bool LooksLikeSymbolOrPath(const std::string& s)
{
    if (s.find("@@") != std::string::npos || s.find("::") != std::string::npos ||
        s.find('\\') != std::string::npos || s.find('/') != std::string::npos || s.rfind('?', 0) == 0) {
        return true;
    }
    static const char* kExtensions[] = {".dll", ".exe", ".xml", ".txt", ".dds", ".khm", ".wav", ".ogg",
                                        ".png", ".jpg", ".frag", ".vert", ".cpp", ".hpp", ".obj", ".ini"};
    for (const char* ext : kExtensions) {
        if (ContainsIgnoreCase(s, ext)) {
            return true;
        }
    }
    static const char* kPrefixes[] = {"m_", "g_", "s_", "std::", "http", "data/", "mods/", "?", "@", ".", "_"};
    for (const char* prefix : kPrefixes) {
        if (s.rfind(prefix, 0) == 0) {
            return true;
        }
    }
    static const char* kCrtStrings[] = {"Unknown exception", "bad array new length", "string too long",
                                        "pure virtual method called", "terminate called", "std::",
                                        "Base Class Array", "Base Class Descriptor", "Class Hierarchy Descriptor",
                                        "Complete Object Locator", "Type Descriptor", "delete[]", "operator new",
                                        "operator delete", "vftable", "_RTTI"};
    for (const char* text : kCrtStrings) {
        if (ContainsIgnoreCase(s, text)) {
            return true;
        }
    }
    return false;
}

bool IsNameChar(char c)
{
    unsigned char u = static_cast<unsigned char>(c);
    return std::isalnum(u) || c == '_' || c == ':' || c == '-' || c == '.';
}

bool IsXmlSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool IsTextBearingAttribute(const std::string& name)
{
    // Must match what XmlRewriter replaces at runtime (text and tooltip); anything else would be exported
    // to translators but never applied.
    std::string lower = ToLower(name);
    return lower == "text" || lower == "tooltip";
}

// Extracts translatable attribute values from GUI XML. Internal identifiers (name, eqp, target, font, ...)
// and data attributes that are not rewritten at runtime (nameUI, description, ttip*, <Id name>) are skipped.
void CollectXmlStrings(const std::string& content, const std::string& origin, const std::string& mod,
                       std::vector<CatalogEntry>& out)
{
    size_t i = 0;
    while (i < content.size()) {
        if (content[i] != '<') {
            ++i;
            continue;
        }
        if (content.compare(i, 4, "<!--") == 0) {
            size_t end = content.find("-->", i + 4);
            i = end == std::string::npos ? content.size() : end + 3;
            continue;
        }
        if (content.compare(i, 9, "<![CDATA[") == 0) {
            size_t end = content.find("]]>", i + 9);
            i = end == std::string::npos ? content.size() : end + 3;
            continue;
        }

        size_t tagStart = i;
        ++i;
        while (i < content.size() && IsNameChar(content[i])) {
            ++i;
        }
        while (i < content.size()) {
            char c = content[i];
            if (c == '>') {
                ++i;
                break;
            }
            if (!IsNameChar(c) || std::isdigit(static_cast<unsigned char>(c))) {
                ++i;
                continue;
            }
            size_t attrStart = i;
            while (i < content.size() && IsNameChar(content[i])) {
                ++i;
            }
            std::string attr(content.data() + attrStart, i - attrStart);
            size_t p = i;
            while (p < content.size() && IsXmlSpace(content[p])) {
                ++p;
            }
            if (p >= content.size() || content[p] != '=') {
                continue;
            }
            ++p;
            while (p < content.size() && IsXmlSpace(content[p])) {
                ++p;
            }
            if (p >= content.size() || (content[p] != '"' && content[p] != '\'')) {
                continue;
            }
            char quote = content[p++];
            size_t valStart = p;
            size_t valEnd = valStart;
            while (valEnd < content.size() && content[valEnd] != quote) {
                ++valEnd;
            }
            if (valEnd >= content.size()) {
                i = valEnd;
                break;
            }
            if (IsTextBearingAttribute(attr)) {
                std::string decoded = DecodeXmlEntities(content.substr(valStart, valEnd - valStart));
                if (IsTranslatableText(decoded)) {
                    CatalogEntry entry;
                    entry.text = std::move(decoded);
                    entry.mod = mod;
                    entry.origin = origin;
                    entry.context = "xml:" + ToLower(attr);
                    out.push_back(std::move(entry));
                }
            }
            i = valEnd + 1;
        }
        if (i <= tagStart) {
            ++i;
        }
    }
}

// Scans the .rdata section of a PE DLL for NUL-terminated UI string literals.
void CollectDllStrings(const std::string& data, const std::string& origin, const std::string& mod,
                       std::vector<CatalogEntry>& out)
{
    const unsigned char* bytes = reinterpret_cast<const unsigned char*>(data.data());
    size_t begin = 0;
    size_t end = data.size();

    if (data.size() >= 0x40 && bytes[0] == 'M' && bytes[1] == 'Z') {
        uint32_t peOff = 0;
        std::memcpy(&peOff, bytes + 0x3C, 4);
        if (peOff + 24 <= data.size() && std::memcmp(bytes + peOff, "PE\0\0", 4) == 0) {
            const unsigned char* coff = bytes + peOff + 4;
            uint16_t sectionCount = 0;
            uint16_t optionalSize = 0;
            std::memcpy(&sectionCount, coff + 2, 2);
            std::memcpy(&optionalSize, coff + 16, 2);
            size_t sectionTable = peOff + 24 + optionalSize;
            for (uint16_t s = 0; s < sectionCount && sectionTable + 40 * (s + 1) <= data.size(); ++s) {
                const unsigned char* section = bytes + sectionTable + 40 * s;
                char name[9] = {};
                std::memcpy(name, section, 8);
                uint32_t rawSize = 0;
                uint32_t rawPtr = 0;
                std::memcpy(&rawSize, section + 16, 4);
                std::memcpy(&rawPtr, section + 20, 4);
                if (std::strncmp(name, ".rdata", 6) == 0 && rawPtr < data.size()) {
                    begin = rawPtr;
                    end = std::min(data.size(), static_cast<size_t>(rawPtr) + rawSize);
                    break;
                }
            }
        }
    }

    std::set<std::string> seen;
    size_t start = begin;
    for (size_t i = begin; i <= end; ++i) {
        if (i != end && bytes[i] != 0) {
            continue;
        }
        if (i > start) {
            std::string candidate(reinterpret_cast<const char*>(bytes + start), i - start);
            if (candidate.size() >= 4 && candidate.size() <= 512 && seen.insert(candidate).second &&
                IsTranslatableText(candidate)) {
                CatalogEntry entry;
                entry.text = std::move(candidate);
                entry.mod = mod;
                entry.origin = origin;
                entry.context = "dll:string";
                out.push_back(std::move(entry));
            }
        }
        start = i + 1;
    }
}

std::string CsvCell(const std::string& s)
{
    std::string out;
    for (char c : s) {
        if (c == '\t' || c == '\n' || c == '\r') {
            out += c == '\t' ? ' ' : ' ';
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::string TsvLine(const std::vector<std::string>& cells)
{
    std::string line;
    for (size_t i = 0; i < cells.size(); ++i) {
        if (i) {
            line.push_back('\t');
        }
        line += CsvCell(cells[i]);
    }
    line.push_back('\n');
    return line;
}

bool WriteTemplateFile(const std::filesystem::path& path, const std::vector<const CatalogEntry*>& entries)
{
    std::string content = "# Exported by DK2 Translation Framework.\n"
                          "# Copy this file into translations/<your language>/ and fill in the values.\n"
                          "# Keep %s/%d placeholders and any ##id suffix; delete lines you don't need.\n";
    for (const CatalogEntry* entry : entries) {
        content += QuoteCatalogKey(entry->text);
        content += "=\n";
    }
    return WriteFileBytes(path, content, false);
}

// Runtime UI strings that are never worth translating, kept out of missing_keys to cut noise:
// number+unit readouts, key-binding key names, hex tokens, <placeholder> text, mod-manifest info lines and a few
// game debug labels.
bool IsObservationNoise(const std::string& text)
{
    std::string trimmed = Trim(text);
    if (trimmed.empty()) {
        return true;
    }
    if (trimmed.size() >= 2 && trimmed.front() == '<' && trimmed.back() == '>') {
        return true; // "<Tips Go Here>", "< No tips loaded >"
    }
    if (trimmed.rfind("0x", 0) == 0 || trimmed.rfind("0X", 0) == 0) {
        bool hex = trimmed.size() > 2;
        for (size_t i = 2; i < trimmed.size(); ++i) {
            if (!IsHexDigit(trimmed[i])) {
                hex = false;
                break;
            }
        }
        if (hex) {
            return true; // 0xBAADF00D
        }
    }
    if (trimmed.find("made for game version") != std::string::npos) {
        return true; // dk2ml manifest line: "<name>" 1.2.3 by <author> · made for game version 116
    }
    // Number followed by a known unit: "1.0 cm", "80 kg", "16 shells", "5.0 Hz". The unit must be a known
    // token so names like "1911 Pistol" stay.
    {
        size_t i = 0;
        if (i < trimmed.size() && (trimmed[i] == '+' || trimmed[i] == '-')) {
            ++i;
        }
        size_t digits = 0;
        while (i < trimmed.size() && std::isdigit(static_cast<unsigned char>(trimmed[i]))) {
            ++i;
            ++digits;
        }
        if (i < trimmed.size() && trimmed[i] == '.') {
            ++i;
            while (i < trimmed.size() && std::isdigit(static_cast<unsigned char>(trimmed[i]))) {
                ++i;
                ++digits;
            }
        }
        if (digits > 0) {
            while (i < trimmed.size() && IsSpace(trimmed[i])) {
                ++i;
            }
            if (i < trimmed.size()) {
                static const char* kUnits[] = {"cm", "mm", "km",  "m",   "kg", "mg",     "g",  "ms", "s",
                                               "hz", "deg", "rad", "mb", "gb", "kb", "shells", "mags"};
                std::string unit = ToLower(trimmed.substr(i));
                for (const char* known : kUnits) {
                    if (unit == known) {
                        return true;
                    }
                }
            }
        }
    }
    // Key names dk2ml shows in key-binding widgets.
    if (trimmed == "Page Up" || trimmed == "Page Down") {
        return true;
    }
    if (trimmed.rfind("Num ", 0) == 0 && trimmed.size() > 4 &&
        std::all_of(trimmed.begin() + 4, trimmed.end(),
                    [](unsigned char c) { return std::isdigit(c) != 0; })) {
        return true;
    }
    if (trimmed.rfind("Key 0x", 0) == 0 && trimmed.size() > 6 &&
        std::all_of(trimmed.begin() + 6, trimmed.end(),
                    [](unsigned char c) { return IsHexDigit(static_cast<char>(c)); })) {
        return true;
    }
    static const char* kPlaceholders[] = {"Debug##Default", "Description goes here", "Author Name Very Long",
                                          "DEBUG BUTTONS", "DEV"};
    for (const char* placeholder : kPlaceholders) {
        if (trimmed == placeholder) {
            return true;
        }
    }
    return false;
}

} // namespace

bool IsTranslatableText(const std::string& text)
{
    if (text.empty() || text.size() > 1024 || !IsValidUtf8(text) || IsFontCoverageSample(text)) {
        return false;
    }
    if (text[0] == '@' || text[0] == '#' || LooksLikeSymbolOrPath(text)) {
        return false;
    }
    int letters = 0;
    int nonAscii = 0;
    bool allHex = true;
    for (unsigned char c : text) {
        if (c < 32 && c != '\n' && c != '\t') {
            return false;
        }
        if (c == 127) {
            return false;
        }
        if (c < 128) {
            if (std::isalpha(c)) {
                ++letters;
            }
            if (!IsHexDigit(static_cast<char>(c))) {
                allHex = false;
            }
        } else {
            ++nonAscii;
            allHex = false;
        }
    }
    if (letters < 2 && nonAscii < 2) {
        return false;
    }
    if (text.size() <= 8 && allHex) {
        return false;
    }
    std::string trimmed = Trim(text);
    if (trimmed.size() < 2) {
        return false;
    }
    // Pure uppercase identifiers with underscores are internal constants, not UI text.
    if (trimmed.find('_') != std::string::npos &&
        std::all_of(trimmed.begin(), trimmed.end(),
                    [](unsigned char c) { return std::isupper(c) || std::isdigit(c) || c == '_'; })) {
        return false;
    }
    return true;
}

std::string QuoteCatalogKey(const std::string& key)
{
    std::string out = "\"";
    for (char c : key) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default: out.push_back(c); break;
        }
    }
    out.push_back('"');
    return out;
}

std::string ReadModName(const std::filesystem::path& modDir)
{
    std::string content;
    if (!ReadFileBytes(modDir / "mod.xml", content)) {
        return {};
    }
    size_t tag = content.find("<Mod");
    if (tag == std::string::npos) {
        return {};
    }
    size_t end = content.find('>', tag);
    if (end == std::string::npos) {
        return {};
    }
    std::string header = content.substr(tag, end - tag);
    size_t key = header.find("title=");
    if (key == std::string::npos) {
        return {};
    }
    size_t p = key + 6;
    while (p < header.size() && IsSpace(header[p])) {
        ++p;
    }
    if (p >= header.size() || (header[p] != '"' && header[p] != '\'')) {
        return {};
    }
    char quote = header[p++];
    size_t close = header.find(quote, p);
    if (close == std::string::npos) {
        return {};
    }
    return DecodeXmlEntities(header.substr(p, close - p));
}

std::vector<std::filesystem::path> ParseActiveModPaths(const std::filesystem::path& optionsXml,
                                                       const std::filesystem::path& gameDir)
{
    std::string content;
    if (!ReadFileBytes(optionsXml, content)) {
        return {};
    }
    size_t tag = content.find("<Mods");
    if (tag == std::string::npos) {
        return {};
    }
    size_t end = content.find('>', tag);
    if (end == std::string::npos) {
        end = content.size();
    }
    std::string header = content.substr(tag, end - tag);
    std::vector<std::filesystem::path> paths;
    size_t pos = 0;
    while ((pos = header.find("path", pos)) != std::string::npos) {
        size_t digits = pos + 4;
        while (digits < header.size() && std::isdigit(static_cast<unsigned char>(header[digits]))) {
            ++digits;
        }
        if (digits == pos + 4) {
            pos = digits;
            continue;
        }
        size_t p = digits;
        while (p < header.size() && IsSpace(header[p])) {
            ++p;
        }
        if (p >= header.size() || header[p] != '=') {
            pos = p;
            continue;
        }
        ++p;
        while (p < header.size() && IsSpace(header[p])) {
            ++p;
        }
        if (p >= header.size() || (header[p] != '"' && header[p] != '\'')) {
            pos = p;
            continue;
        }
        char quote = header[p++];
        size_t close = header.find(quote, p);
        if (close == std::string::npos) {
            break;
        }
        std::string value = header.substr(p, close - p);
        std::filesystem::path path(value);
        if (!path.is_absolute() && !gameDir.empty()) {
            path = gameDir / path;
        }
        paths.push_back(std::move(path));
        pos = close + 1;
    }
    return paths;
}

bool IsGeneratedOutput(const std::filesystem::path& path)
{
    std::string name = path.filename().string();
    if (name == "missing_keys.txt" || name == "missing_keys.tsv" || name == "template.txt" ||
        name == "catalog.tsv" || name == "README.txt") {
        return true;
    }
    for (const auto& part : path) {
        if (part == L"_export" || part == L"by_mod") {
            return true;
        }
    }
    return false;
}

void TranslationCatalog::Observe(const std::string& text, const std::string& origin, const std::string& mod, int hits)
{
    if (!IsTranslatableText(text) || IsObservationNoise(text)) {
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& pattern : ignorePatterns_) {
        if (!pattern.empty() && text.find(pattern) != std::string::npos) {
            return;
        }
    }
    auto it = observations_.find(text);
    if (it != observations_.end()) {
        it->second.hits += hits; // repeated hits must not rewrite missing_keys every frame
        return;
    }
    if (observations_.size() >= 8192) {
        return;
    }
    Observation& obs = observations_[text];
    obs.origin = origin;
    obs.mod = mod;
    obs.hits = hits;
    dirty_ = true;
}

void TranslationCatalog::SetIgnorePatterns(std::vector<std::string> patterns)
{
    std::lock_guard<std::mutex> lock(mutex_);
    ignorePatterns_ = std::move(patterns);
}

void TranslationCatalog::ClearRuntime()
{
    std::lock_guard<std::mutex> lock(mutex_);
    observations_.clear();
    dirty_ = false;
}

size_t TranslationCatalog::MissingCount() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return observations_.size();
}

bool TranslationCatalog::MissingDirty() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return dirty_;
}

void TranslationCatalog::AcknowledgeMissing()
{
    std::lock_guard<std::mutex> lock(mutex_);
    dirty_ = false;
}

std::vector<CatalogEntry> TranslationCatalog::BuildCatalog(const std::filesystem::path& optionsXml,
                                                            const std::filesystem::path& gameDir,
                                                            const TranslationTable& table, size_t* fileCount) const
{
    std::vector<CatalogEntry> entries;
    size_t files = 0;
    std::vector<std::filesystem::path> modPaths = ParseActiveModPaths(optionsXml, gameDir);

    for (const auto& modDir : modPaths) {
        std::error_code ec;
        if (!std::filesystem::is_directory(modDir, ec)) {
            continue;
        }
        std::string mod = modDir.filename().string();
        std::string modName = ReadModName(modDir);

        auto add = [&](CatalogEntry entry) {
            entry.mod = mod;
            entry.modName = modName;
            if (const char* translated = table.Lookup(entry.text)) {
                entry.translated = true;
                entry.translation = translated;
            }
            entries.push_back(std::move(entry));
        };

        std::filesystem::path locDir = modDir / "localization";
        for (std::filesystem::recursive_directory_iterator it(locDir, std::filesystem::directory_options::skip_permission_denied, ec),
             end; !ec && it != end; it.increment(ec)) {
            std::error_code fileEc;
            if (!it->is_regular_file(fileEc) || it->path().extension() != ".txt") {
                continue;
            }
            std::string content;
            if (!ReadFileBytes(it->path(), content)) {
                continue;
            }
            ++files;
            std::vector<std::pair<std::string, std::string>> parsed;
            std::vector<ParseIssue> issues;
            ParseTranslationText(content, parsed, issues);
            std::string origin = mod + "/" + std::filesystem::relative(it->path(), modDir, fileEc).generic_string();
            for (const auto& kv : parsed) {
                if (kv.first.rfind("@", 0) == 0) {
                    // @key=English source text; the key itself is not a UI string.
                    if (IsTranslatableText(kv.second)) {
                        CatalogEntry entry;
                        entry.text = kv.second;
                        entry.origin = origin;
                        entry.context = kv.first;
                        add(std::move(entry));
                    }
                } else if (IsTranslatableText(kv.first)) {
                    CatalogEntry entry;
                    entry.text = kv.first;
                    entry.mod = mod;
                    entry.modName = modName;
                    if (IsTranslatableText(kv.second)) {
                        entry.translation = kv.second;
                        entry.translated = table.Lookup(kv.first) != nullptr;
                    }
                    entry.origin = origin;
                    entry.context = "quoted";
                    entries.push_back(std::move(entry));
                }
            }
        }

        for (std::filesystem::recursive_directory_iterator it(modDir, std::filesystem::directory_options::skip_permission_denied, ec),
             end; !ec && it != end; it.increment(ec)) {
            std::error_code fileEc;
            if (!it->is_regular_file(fileEc)) {
                continue;
            }
            std::string ext = it->path().extension().string();
            std::string lowerExt = ToLower(ext);
            if (lowerExt != ".xml" && lowerExt != ".dll") {
                continue;
            }
            if (lowerExt == ".xml" && ToLower(it->path().filename().string()) == "font_test.xml") {
                continue;
            }
            std::string rel = std::filesystem::relative(it->path(), modDir, fileEc).generic_string();
            if (rel.find("localization/") == 0) {
                continue;
            }
            std::string content;
            if (!ReadFileBytes(it->path(), content)) {
                continue;
            }
            ++files;
            if (lowerExt == ".xml") {
                std::vector<CatalogEntry> found;
                CollectXmlStrings(content, mod + "/" + rel, mod, found);
                for (auto& entry : found) {
                    entry.modName = modName;
                    if (const char* translated = table.Lookup(entry.text)) {
                        entry.translated = true;
                        entry.translation = translated;
                    }
                    entries.push_back(std::move(entry));
                }
            } else {
                std::vector<CatalogEntry> found;
                CollectDllStrings(content, mod + "/" + rel, mod, found);
                for (auto& entry : found) {
                    entry.modName = modName;
                    if (const char* translated = table.Lookup(entry.text)) {
                        entry.translated = true;
                        entry.translation = translated;
                    }
                    entries.push_back(std::move(entry));
                }
            }
        }
    }

    // Merge runtime observations: fill hit counts on existing entries and add strings only seen at runtime.
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::set<std::string> known;
        for (auto& entry : entries) {
            known.insert(entry.text);
            auto it = observations_.find(entry.text);
            if (it != observations_.end()) {
                entry.hits += it->second.hits;
            }
        }
        for (const auto& kv : observations_) {
            if (known.count(kv.first)) {
                continue;
            }
            CatalogEntry entry;
            entry.text = kv.first;
            entry.origin = kv.second.origin;
            entry.mod = kv.second.mod;
            entry.hits = kv.second.hits;
            if (const char* translated = table.Lookup(entry.text)) {
                entry.translated = true;
                entry.translation = translated;
            }
            entries.push_back(std::move(entry));
        }
    }

    std::sort(entries.begin(), entries.end(), [](const CatalogEntry& a, const CatalogEntry& b) {
        return std::tie(a.mod, a.origin, a.text, a.context) < std::tie(b.mod, b.origin, b.text, b.context);
    });
    if (fileCount) {
        *fileCount = files;
    }
    return entries;
}

CatalogReport TranslationCatalog::ExportAll(const std::filesystem::path& optionsXml,
                                            const std::filesystem::path& gameDir,
                                            const std::filesystem::path& outDir, const TranslationTable& table)
{
    CatalogReport report;
    report.outDir = outDir.string();
    size_t files = 0;
    std::vector<CatalogEntry> entries = BuildCatalog(optionsXml, gameDir, table, &files);
    report.mods = ParseActiveModPaths(optionsXml, gameDir).size();
    report.files = files;
    report.entries = entries.size();

    std::map<std::string, std::vector<const CatalogEntry*>> byMod;
    std::vector<const CatalogEntry*> untranslated;
    std::string catalogTsv = TsvLine({"source_text", "translation", "mod", "mod_name", "origin", "context", "hits"});
    for (const auto& entry : entries) {
        catalogTsv += TsvLine({entry.text, entry.translation, entry.mod, entry.modName, entry.origin, entry.context,
                               std::to_string(entry.hits)});
        if (!entry.translated) {
            ++report.untranslated;
            untranslated.push_back(&entry);
            byMod[entry.mod].push_back(&entry);
        }
    }

    std::error_code ec;
    std::filesystem::create_directories(outDir, ec);
    WriteFileBytes(outDir / "catalog.tsv", catalogTsv, true);
    WriteTemplateFile(outDir / "template.txt", untranslated);
    for (const auto& kv : byMod) {
        WriteTemplateFile(outDir / "by_mod" / (kv.first + ".txt"), kv.second);
    }
    std::string readme =
        "# DK2 Translation Framework - exported mod texts\n"
        "# catalog.tsv: every source string with mod, origin, context, hit count and current translation (Excel-friendly UTF-8 BOM).\n"
        "# template.txt: all untranslated \"source\"= lines; copy into translations/<your language>/ and fill in the values.\n"
        "# by_mod/*.txt: same template split per enabled mod, for dividing work between translators.\n"
        "# Keep %s/%d placeholders and any ##id suffix; a blank value means no translation.\n";
    WriteFileBytes(outDir / "README.txt", readme, false);

    // Refresh missing_keys with runtime observations at the same time.
    CatalogReport missing = ExportMissing(outDir.parent_path(), table);
    report.missing = missing.missing;
    return report;
}

CatalogReport TranslationCatalog::ExportMissing(const std::filesystem::path& outDir, const TranslationTable& table)
{
    CatalogReport report;
    report.outDir = outDir.string();

    std::map<std::string, std::vector<const CatalogEntry*>> grouped;
    std::vector<CatalogEntry> missing;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& kv : observations_) {
            CatalogEntry entry;
            entry.text = kv.first;
            entry.origin = kv.second.origin;
            entry.mod = kv.second.mod;
            entry.hits = kv.second.hits;
            if (const char* translated = table.Lookup(entry.text)) {
                entry.translated = true;
                entry.translation = translated;
            } else {
                missing.push_back(std::move(entry));
            }
        }
        dirty_ = false;
    }
    report.missing = missing.size();
    std::sort(missing.begin(), missing.end(), [](const CatalogEntry& a, const CatalogEntry& b) {
        return std::tie(a.origin, a.text) < std::tie(b.origin, b.text);
    });
    for (const auto& entry : missing) {
        grouped[entry.origin].push_back(&entry);
    }

    std::string txt = "# Untranslated UI strings observed by DK2 Translation Framework.\n"
                      "# Rename/copy this file into translations/<lang>/ and fill in the values.\n"
                      "# Keep %s/%d placeholders and any ##id suffix.\n";
    std::string tsv = TsvLine({"source_text", "origin", "mod", "hits"});
    for (const auto& kv : grouped) {
        txt += "\n# === " + kv.first + " (" + std::to_string(kv.second.size()) + ") ===\n";
        for (const CatalogEntry* entry : kv.second) {
            txt += QuoteCatalogKey(entry->text) + "=\n";
            tsv += TsvLine({entry->text, entry->origin, entry->mod, std::to_string(entry->hits)});
        }
    }
    std::error_code ec;
    std::filesystem::create_directories(outDir, ec);
    WriteFileBytes(outDir / "missing_keys.txt", txt, false);
    WriteFileBytes(outDir / "missing_keys.tsv", tsv, true);
    return report;
}

} // namespace i18n
