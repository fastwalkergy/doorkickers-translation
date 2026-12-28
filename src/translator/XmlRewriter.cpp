// Copyright (c) 2026 GYXS (孤影). All rights reserved.
// Plugin: dk2_i18n (Door Kickers 2 DLL Plugin)
// License: Non-Commercial Open-Source Attribution (based on CC BY-NC-SA 4.0)
//   - Source code must remain open under the same license (no closed-source forks).
//   - Commercial use, paid bundles, and ad-monetized re-uploads are prohibited.
//   - Redistributions must retain this notice, author credit, and original URL.
// Repo: https://github.com/fastwalkergy/doorkickers-translation
// See LICENSE file for full terms and disclaimer.

#include "XmlRewriter.h"

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace i18n {
namespace {

bool IsNameChar(char c)
{
    unsigned char u = static_cast<unsigned char>(c);
    return std::isalnum(u) || c == '_' || c == ':' || c == '-' || c == '.';
}

bool IsXmlSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

void AppendUtf8(std::string& out, uint32_t cp)
{
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

} // namespace

std::string DecodeXmlEntities(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    size_t i = 0;
    while (i < text.size()) {
        if (text[i] != '&') {
            out.push_back(text[i++]);
            continue;
        }
        size_t semi = text.find(';', i + 1);
        if (semi == std::string::npos || semi - i > 12) {
            out.push_back(text[i++]);
            continue;
        }
        std::string entity = text.substr(i + 1, semi - i - 1);
        bool replaced = true;
        if (entity == "amp") {
            out.push_back('&');
        } else if (entity == "lt") {
            out.push_back('<');
        } else if (entity == "gt") {
            out.push_back('>');
        } else if (entity == "quot") {
            out.push_back('"');
        } else if (entity == "apos") {
            out.push_back('\'');
        } else if (!entity.empty() && entity[0] == '#') {
            char* endPtr = nullptr;
            unsigned long value = 0;
            bool hex = entity.size() > 2 && (entity[1] == 'x' || entity[1] == 'X');
            if (hex) {
                value = std::strtoul(entity.c_str() + 2, &endPtr, 16);
                replaced = endPtr && *endPtr == '\0' && entity.size() > 2;
            } else {
                value = std::strtoul(entity.c_str() + 1, &endPtr, 10);
                replaced = endPtr && *endPtr == '\0' && entity.size() > 1;
            }
            if (replaced && value > 0 && value <= 0x10FFFF) {
                AppendUtf8(out, static_cast<uint32_t>(value));
            } else {
                replaced = false;
            }
        } else {
            replaced = false;
        }

        if (replaced) {
            i = semi + 1;
        } else {
            out.push_back(text[i++]);
        }
    }
    return out;
}

std::string EscapeXmlText(const std::string& text)
{
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&apos;"; break;
        default:
            if (static_cast<unsigned char>(c) >= 32) {
                out.push_back(c);
            } else {
                out.push_back(' ');
            }
            break;
        }
    }
    return out;
}

XmlRewriteResult RewriteXmlText(const char* data, size_t length, const TranslationTable& table,
                                std::vector<std::string>* missing, bool allowGrowth)
{
    XmlRewriteResult result;
    if (!data || length == 0) {
        return result;
    }

    std::string out;
    out.reserve(length + 64);
    size_t i = 0;
    while (i < length) {
        if (data[i] != '<') {
            out.push_back(data[i++]);
            continue;
        }

        // Comments, CDATA, processing instructions and declarations: copy through their end untouched.
        auto copyUntil = [&](const char* terminator, size_t termLen, size_t from) -> bool {
            size_t end = std::string(data + from, length - from).find(terminator);
            if (end == std::string::npos) {
                // Unterminated construct: copy the remaining bytes verbatim instead of truncating the document.
                out.append(data + from, length - from);
                i = length;
                return false;
            }
            out.append(data + from, end + termLen);
            i = from + end + termLen;
            return true;
        };
        if (length - i >= 4 && data[i + 1] == '!' && data[i + 2] == '-' && data[i + 3] == '-') {
            out.append(data + i, 4);
            if (copyUntil("-->", 3, i + 4)) {
                continue;
            }
            break;
        }
        if (length - i >= 9 && std::string(data + i, 9) == "<![CDATA[") {
            out.append(data + i, 9);
            if (copyUntil("]]>", 3, i + 9)) {
                continue;
            }
            break;
        }
        if (length - i >= 2 && data[i + 1] == '?') {
            out.append(data + i, 2);
            if (copyUntil("?>", 2, i + 2)) {
                continue;
            }
            break;
        }

        // A tag: copy '<' and parse attributes up to '>'.
        out.push_back('<');
        ++i;
        while (i < length) {
            char c = data[i];
            if (c == '>') {
                out.push_back(c);
                ++i;
                break;
            }
            if (c == '"' || c == '\'') {
                // Quoted value of some other attribute: copy through it so its content is never parsed as a tag.
                char quote = c;
                out.push_back(c);
                ++i;
                while (i < length) {
                    out.push_back(data[i]);
                    if (data[i] == quote) {
                        ++i;
                        break;
                    }
                    ++i;
                }
                continue;
            }
            if (!IsNameChar(c) || std::isdigit(static_cast<unsigned char>(c))) {
                out.push_back(c);
                ++i;
                continue;
            }

            size_t tokenStart = i;
            while (i < length && IsNameChar(data[i])) {
                ++i;
            }
            size_t tokenLen = i - tokenStart;
            bool isTextAttr = tokenLen == 4 && std::string(data + tokenStart, 4) == "text";
            bool isTooltipAttr = tokenLen == 7 && std::string(data + tokenStart, 7) == "tooltip";
            if (isTextAttr || isTooltipAttr) {
                size_t p = i;
                while (p < length && IsXmlSpace(data[p])) {
                    ++p;
                }
                if (p < length && data[p] == '=') {
                    ++p;
                    while (p < length && IsXmlSpace(data[p])) {
                        ++p;
                    }
                    if (p < length && (data[p] == '"' || data[p] == '\'')) {
                        char quote = data[p];
                        size_t valStart = p + 1;
                        size_t valEnd = valStart;
                        while (valEnd < length && data[valEnd] != quote) {
                            ++valEnd;
                        }
                        if (valEnd < length) {
                            std::string raw(data + valStart, valEnd - valStart);
                            std::string decoded = DecodeXmlEntities(raw);
                            const char* translated = table.Lookup(decoded);
                            if (translated) {
                                std::string escaped = EscapeXmlText(translated);
                                if (!allowGrowth && escaped.size() > raw.size()) {
                                    ++result.skippedGrowth;
                                    if (result.firstSkipped.empty()) {
                                        result.firstSkipped = decoded.substr(0, 120);
                                    }
                                    out.append(data + tokenStart, valEnd + 1 - tokenStart);
                                    i = valEnd + 1;
                                    continue;
                                }
                                out.append(data + tokenStart, valStart - tokenStart);
                                out += escaped;
                                out.push_back(quote);
                                i = valEnd + 1;
                                continue;
                            }
                            if (missing) {
                                missing->push_back(decoded);
                            }
                            out.append(data + tokenStart, valEnd + 1 - tokenStart);
                            i = valEnd + 1;
                            continue;
                        }
                    }
                }
            }
            out.append(data + tokenStart, tokenLen);
        }
    }

    if (out.size() == length && std::memcmp(out.data(), data, length) == 0) {
        return result;
    }
    result.changed = true;
    result.output = std::move(out);
    return result;
}

} // namespace i18n
