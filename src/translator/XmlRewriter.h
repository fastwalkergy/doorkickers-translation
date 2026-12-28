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
#include <string>
#include <vector>

#include "TranslationTable.h"

namespace i18n {

struct XmlRewriteResult {
    bool changed = false;
    std::string output;
    // Only set when allowGrowth is false: translations left as-is because their escaped text is longer than the
    // original attribute (the buffer cannot grow).
    size_t skippedGrowth = 0;
    std::string firstSkipped;
};

// Rewrites text="..." and tooltip="..." attribute values in a GUI XML buffer, looking up the decoded source text in
// table. '@key' values are only replaced when the table has an explicit entry for them; everything else is copied
// byte-for-byte. When missing is non-null, every untranslated display string is appended to it. When allowGrowth is
// false, a translation that would make the document longer is skipped and counted in skippedGrowth.
XmlRewriteResult RewriteXmlText(const char* data, size_t length, const TranslationTable& table,
                                std::vector<std::string>* missing = nullptr, bool allowGrowth = true);

std::string DecodeXmlEntities(const std::string& text);
std::string EscapeXmlText(const std::string& text);

} // namespace i18n
