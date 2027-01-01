// Copyright (c) 2026 GYXS (孤影). All rights reserved.
// Plugin: dk2_i18n (Door Kickers 2 DLL Plugin)
// License: Non-Commercial Open-Source Attribution (based on CC BY-NC-SA 4.0)
//   - Source code must remain open under the same license (no closed-source forks).
//   - Commercial use, paid bundles, and ad-monetized re-uploads are prohibited.
//   - Redistributions must retain this notice, author credit, and original URL.
// Repo: https://github.com/fastwalkergy/doorkickers-translation
// See LICENSE file for full terms and disclaimer.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include <chrono>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <exception>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <new>
#include <sstream>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "dk2ml.hpp"
#include "translator/TranslationCatalog.h"
#include "translator/TranslationTable.h"
#include "translator/XmlRewriter.h"

DK2ML_PLUGIN_MANIFEST(3, "DK2 Translation Framework", "1.1.0", "gyxs",
                      "https://github.com/fastwalkergy/doorkickers-translation", 116);

namespace {

namespace fs = std::filesystem;

const DK2ML_API* g_api = nullptr;
i18n::TranslationTable g_table;
i18n::TranslationCatalog g_catalog;

fs::path g_configTranslations;
fs::path g_modTranslations;
fs::path g_saveDir;
std::vector<fs::path> g_roots;
std::vector<fs::path> g_activeModPaths;
std::string g_activeLanguage;
size_t g_lastFiles = 0;
size_t g_lastEntries = 0;
size_t g_lastIssues = 0;
int g_languageChoice = 0;
std::string g_languageChoiceStrings[64];
const char* g_languageChoicePtrs[64];
int g_languageChoiceCount = 0;
std::string g_lastInfoText;
void* g_infoItem = nullptr;

std::mutex g_resolvedMutex;
std::unordered_map<std::string, std::string> g_resolvedCache;

void LogF(const char* fmt, ...)
{
    if (!g_api || !g_api->Log) {
        return;
    }
    char buffer[1024];
    va_list args;
    va_start(args, fmt);
    _vsnprintf_s(buffer, sizeof(buffer), _TRUNCATE, fmt, args);
    va_end(args);
    g_api->Log("%s", buffer);
}

// Hook callbacks must never let a C++ exception cross into the game, but swallowing it silently would make a
// broken translation setup look healthy. Report the failure site and exception type/message instead.
// Event-driven, no timer throttling: the first failure per site is logged immediately, repeated ones are counted
// and flushed on the next manual reload/export event. Fixed storage only: safe during an out-of-memory fault.
struct ExceptionSite {
    const char* site;
    unsigned count;
};
constexpr size_t kMaxExceptionSites = 16;
std::mutex g_exceptionMutex;
ExceptionSite g_exceptionSites[kMaxExceptionSites];
size_t g_exceptionSiteCount = 0;

void ReportException(const char* site, const char* kind, const char* detail)
{
    bool first = true;
    {
        std::lock_guard<std::mutex> lock(g_exceptionMutex);
        ExceptionSite* slot = nullptr;
        for (size_t i = 0; i < g_exceptionSiteCount; ++i) {
            if (std::strcmp(g_exceptionSites[i].site, site) == 0) {
                slot = &g_exceptionSites[i];
                break;
            }
        }
        if (!slot && g_exceptionSiteCount < kMaxExceptionSites) {
            slot = &g_exceptionSites[g_exceptionSiteCount++];
            slot->site = site;
            slot->count = 0;
        }
        if (slot) {
            first = slot->count == 0;
            ++slot->count;
        }
        // All slots full: log this occurrence rather than allocating.
    }
    if (!first) {
        return;
    }
    if (detail && detail[0]) {
        LogF("i18n: %s: %s: %s", site, kind, detail);
    } else {
        LogF("i18n: %s: %s", site, kind);
    }
}

void LogExceptionSummary()
{
    const char* sites[kMaxExceptionSites] = {};
    unsigned counts[kMaxExceptionSites] = {};
    size_t n = 0;
    {
        std::lock_guard<std::mutex> lock(g_exceptionMutex);
        for (size_t i = 0; i < g_exceptionSiteCount; ++i) {
            if (g_exceptionSites[i].count > 1) {
                sites[n] = g_exceptionSites[i].site;
                counts[n] = g_exceptionSites[i].count - 1;
                g_exceptionSites[i].count = 1;
                ++n;
            }
        }
    }
    for (size_t i = 0; i < n; ++i) {
        LogF("i18n: %s: %u additional failure(s) since last report", sites[i], counts[i]);
    }
}

#define CATCH_AND_LOG_HOOK(site)                                                                                       \
    catch (const std::bad_alloc&) {                                                                                    \
        ReportException(site, "std::bad_alloc", "out of memory");                                                      \
    } catch (const std::exception& e) {                                                                                \
        ReportException(site, "std::exception", e.what());                                                             \
    } catch (...) {                                                                                                    \
        ReportException(site, "unknown C++ exception", nullptr);                                                       \
    }

// Identifies the caller of a hooked function from its return address, so a missing string can be attributed
// to the exact DLL / mod that produced it.
bool CallerModule(const DK2ML_Regs* regs, std::wstring& pathOut, std::string& nameOut)
{
    uintptr_t ret = static_cast<uintptr_t>(regs->stack[0]);
    if (!ret) {
        return false;
    }
    HMODULE mod = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(ret), &mod)) {
        return false;
    }
    wchar_t path[MAX_PATH];
    if (!GetModuleFileNameW(mod, path, MAX_PATH)) {
        return false;
    }
    pathOut = path;
    const wchar_t* name = wcsrchr(path, L'\\');
    name = name ? name + 1 : path;
    char narrow[MAX_PATH];
    int converted = WideCharToMultiByte(CP_UTF8, 0, name, -1, narrow, sizeof(narrow), nullptr, nullptr);
    if (converted <= 0) {
        return false;
    }
    nameOut = narrow;
    return true;
}

std::string OwningMod(const std::wstring& modulePath, const std::string& moduleName)
{
    std::wstring lower = modulePath;
    for (wchar_t& c : lower) {
        c = static_cast<wchar_t>(std::towlower(c));
    }
    for (const auto& modDir : g_activeModPaths) {
        std::wstring prefix = modDir.wstring();
        for (wchar_t& c : prefix) {
            c = static_cast<wchar_t>(std::towlower(c));
        }
        if (!prefix.empty() && prefix.back() != L'\\') {
            prefix.push_back(L'\\');
        }
        if (lower.rfind(prefix, 0) == 0) {
            return modDir.filename().string();
        }
    }
    if (moduleName == "dk2ml.dll") {
        return "dk2ml";
    }
    if (moduleName == "DoorKickers2.exe" || moduleName == "DoorKickers2_sandbox.exe") {
        return "game";
    }
    return {};
}

// Only strings coming from an enabled mod's own DLL/XML are translatable source strings for our table.
// DoorKickers2.exe:ChangeText carries dynamic game data (save timestamps, mod/campaign titles); dk2ml.dll:ChangeText
// carries dynamic option values and key names. Observing those would drown missing_keys in non-translatable noise.
bool IsObservableSource(const std::string& mod)
{
    return !mod.empty() && mod != "game" && mod != "dk2ml";
}

void ObserveHook(const DK2ML_Regs* regs, const char* text, const char* context = nullptr)
{
    if (!text) {
        return;
    }
    std::wstring modulePath;
    std::string moduleName;
    std::string origin = "unknown";
    std::string mod;
    if (CallerModule(regs, modulePath, moduleName)) {
        mod = OwningMod(modulePath, moduleName);
        origin = context ? (moduleName + ":" + context) : moduleName;
    } else if (context) {
        origin = context;
    }
    if (!IsObservableSource(mod)) {
        return;
    }
    g_catalog.Observe(std::string(text), origin, mod);
}

bool IsOurInfoText(const char* text)
{
    if (!text) {
        return false;
    }
    std::string s(text);
    return s.rfind("i18n: ", 0) == 0 || s.rfind("翻译框架：", 0) == 0;
}

// --- game bindings (all optional; a missing name is logged and that hook is skipped) ---

dk2ml::Fn<int(void*, char*, int)> XmlSetContentsLoad{
    "?SetContentsAndLoadFromMem@XMLDocument@tinyxml2@@QEAA?AW4XMLError@2@PEADH@Z", dk2ml::Optional};
dk2ml::Fn<bool(void*, const char*)> StaticTextChangeText{"?ChangeText@StaticText@GUI@@QEAA_NPEBD@Z",
                                                         dk2ml::Optional};

struct ImGuiHookSpec {
    const char* name;
    int argIndex;
    bool varargs;
    dk2ml::Fn<void()> fn;
};

#define IMGUI_HOOK(name, argIndex)                                                                                    \
    {                                                                                                                 \
        "ImGui::" name, argIndex, false, dk2ml::Fn<void()>{"ImGui::" name, dk2ml::Optional}                           \
    }
#define IMGUI_HOOK_V(name, argIndex)                                                                                  \
    {                                                                                                                 \
        "ImGui::" name, argIndex, true, dk2ml::Fn<void()>{"ImGui::" name, dk2ml::Optional}                            \
    }
#define IMGUI_HOOK_SYM(displayName, symbol, argIndex)                                                                 \
    {                                                                                                                 \
        "ImGui::" displayName, argIndex, false, dk2ml::Fn<void()>{symbol, dk2ml::Optional}                            \
    }

const ImGuiHookSpec kImGuiHooks[] = {
    IMGUI_HOOK("Begin", 0),
    IMGUI_HOOK("BeginTabItem", 0),
    IMGUI_HOOK_V("Text", 0),
    IMGUI_HOOK_V("TextDisabled", 0),
    IMGUI_HOOK_V("TextWrapped", 0),
    IMGUI_HOOK_V("TextColored", 1),
    IMGUI_HOOK_V("SetTooltip", 0),
    IMGUI_HOOK("Button", 0),
    IMGUI_HOOK("Checkbox", 0),
    IMGUI_HOOK("SliderScalar", 0),
    IMGUI_HOOK_SYM("Combo", "?Combo@ImGui@@YA_NPEBDPEAHQEBQEBDHH@Z", 0),
    IMGUI_HOOK_SYM("ComboCallback", "?Combo@ImGui@@YA_NPEBDPEAHP6A_NPEAXHPEAPEBD@Z2HH@Z", 0),
    IMGUI_HOOK("ColorEdit4", 0),
    IMGUI_HOOK("RadioButton", 0),
    IMGUI_HOOK("Selectable", 0),
    IMGUI_HOOK("TreeNode", 0),
    IMGUI_HOOK_SYM("TreeNodeEx", "?TreeNodeEx@ImGui@@YA_NPEBDH@Z", 0),
    IMGUI_HOOK("MenuItem", 0),
};

#undef IMGUI_HOOK
#undef IMGUI_HOOK_V
#undef IMGUI_HOOK_SYM

// Fallback render-stage hooks: some game builds inline ImGui::ButtonEx / TextUnformatted, so their labels never
// reach ImGui::Button or ImGui::Text. These decorated symbols exist in the PDB and receive the final label text.
// argIndex is `const char* text`; argIndex+1 is `const char* text_end` (or NULL).
struct ImGuiRenderHookSpec {
    const char* name;
    int argIndex;
    dk2ml::Fn<void()> fn;
};
const ImGuiRenderHookSpec kImGuiRenderHooks[] = {
    {"RenderTextClipped", 2, dk2ml::Fn<void()>{"?RenderTextClipped@ImGui@@YAXAEBUImVec2@@0PEBD1PEBU2@0PEBUImRect@@@Z", dk2ml::Optional}},
    {"RenderText", 1, dk2ml::Fn<void()>{"?RenderText@ImGui@@YAXUImVec2@@PEBD1_N@Z", dk2ml::Optional}},
    {"TextEx", 0, dk2ml::Fn<void()>{"?TextEx@ImGui@@YAXPEBD0H@Z", dk2ml::Optional}},
};

// Resolved strings live in a stable map so their c_str() stays valid after the hook returns. The map is never
// cleared: those pointers were handed to the game, and hot reload only rebuilds the lookup table.
bool CacheResolved(const std::string& resolved, const char*& out)
{
    std::lock_guard<std::mutex> lock(g_resolvedMutex);
    if (g_resolvedCache.size() >= 4096) {
        static bool logged = false;
        if (!logged) {
            logged = true;
            LogF("resolved string cache is full (%zu entries); ##id fallback translations stop resolving until restart",
                 g_resolvedCache.size());
        }
        return false;
    }
    auto inserted = g_resolvedCache.emplace(resolved, resolved);
    out = inserted.first->second.c_str();
    return true;
}

// ImGui widgets often append a runtime "##id" to their labels. Match, in order:
//   exact key; "prefix##%s" wildcard; plain "prefix" with the original "##id" re-appended.
bool LookupCString(const char* key, const char*& out)
{
    if (!key) {
        return false;
    }
    if (g_table.Lookup(key, out)) {
        return true;
    }
    const char* id = std::strstr(key, "##");
    if (!id) {
        return false;
    }
    std::string prefix(key, static_cast<size_t>(id - key));
    const char* templ = g_table.Lookup(prefix + "##%s");
    if (templ) {
        std::string resolved(templ);
        size_t pos = resolved.rfind("##%s");
        if (pos != std::string::npos) {
            resolved.replace(pos, 4, id);
            return CacheResolved(resolved, out);
        }
    }
    const char* direct = g_table.Lookup(prefix.c_str());
    if (direct) {
        return CacheResolved(std::string(direct) + id, out);
    }
    return false;
}

bool IsReadableCString(const char* p)
{
    if (!p) {
        return false;
    }
    MEMORY_BASIC_INFORMATION mbi = {};
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT || (mbi.Protect & PAGE_GUARD) != 0) {
        return false;
    }
    const DWORD baseProtect = mbi.Protect & 0xFF;
    if (baseProtect != PAGE_READONLY && baseProtect != PAGE_READWRITE && baseProtect != PAGE_WRITECOPY &&
        baseProtect != PAGE_EXECUTE_READ && baseProtect != PAGE_EXECUTE_READWRITE &&
        baseProtect != PAGE_EXECUTE_WRITECOPY) {
        return false;
    }
    // Scan only the first committed region (up to 4096 bytes). A string crossing into another region is treated as
    // unreadable, which can only miss a translation and never over-read.
    const char* end = static_cast<const char*>(mbi.BaseAddress) + mbi.RegionSize;
    size_t limit = static_cast<size_t>(end - p);
    if (limit > 4096) {
        limit = 4096;
    }
    return memchr(p, '\0', limit) != nullptr;
}

// --- hook callbacks ---

// dk2ml.dll's MakeDocument allocates its XML buffer with VirtualAlloc and never frees it; game XML buffers are
// allocated and freed with the game's own CRT heap (R8), so only dk2ml's buffer may be replaced with a larger one.
bool CallerIsDk2ml(const DK2ML_Regs* regs)
{
    std::wstring path;
    std::string name;
    return CallerModule(regs, path, name) && name == "dk2ml.dll";
}

// dk2ml generates the Modloader screen XML from memory (VirtualAlloc, never freed). Insert a named StaticText
// below the loader's info lines so the plugin can refresh live i18n status with GuiSetText.
bool InjectLoaderInfo(std::string& xml)
{
    const char* buttonStart = "<Button name=\"#dk2ml_w0\"";
    size_t at = xml.find(buttonStart);
    if (at == std::string::npos) {
        return false;
    }
    size_t page0 = xml.find("name=\"#dk2ml_page0\"");
    if (page0 == std::string::npos || at < page0 || at - page0 > 8000) {
        return false;
    }
    size_t origin = xml.find("origin=\"24 -198\"", at);
    if (origin == std::string::npos || origin - at > 160) {
        return false;
    }

    // Reserve enough characters for GuiSetText (the game keeps at most the XML text's character count).
    // Non-whitespace filler prevents the GUI parser from trimming the initial capacity to zero.
    std::string line = "<StaticText name=\"#dk2_i18n_info\" align=\"tl\" origin=\"24 -190\" text=\"i18n: loading" +
                       std::string(225, '.') +
                       "\" font=\"paragraph_2\" textColor=\"f97b03\" sizeX=\"1320\" fontAutoDownsize=\"true\"/>";
    xml.insert(at, line);
    xml.replace(at + line.size() + (origin - at), 16, "origin=\"24 -244\"");
    return true;
}

int XmlSetContentsPre(DK2ML_Regs* regs, void*)
{
    try {
        const char* buffer = dk2ml::Arg<const char*>(regs, 1);
        int length = dk2ml::Arg<int>(regs, 2);
        if (!buffer || length <= 0 || length > 32 * 1024 * 1024) {
            return DK2ML_CALL_ORIGINAL;
        }
        bool fromDk2ml = CallerIsDk2ml(regs);
        std::string source(buffer, static_cast<size_t>(length));
        bool injected = fromDk2ml && InjectLoaderInfo(source);
        std::vector<std::string> xmlMissing;
        i18n::XmlRewriteResult result = i18n::RewriteXmlText(source.data(), source.size(), g_table, &xmlMissing);
        if (!xmlMissing.empty()) {
            std::wstring modulePath;
            std::string moduleName;
            if (CallerModule(regs, modulePath, moduleName)) {
                std::string origin = moduleName + ":xml";
                std::string mod = OwningMod(modulePath, moduleName);
                if (IsObservableSource(mod)) {
                    for (const auto& missed : xmlMissing) {
                        if (IsOurInfoText(missed.c_str())) {
                            continue; // our own injected status placeholder
                        }
                        g_catalog.Observe(missed, origin, mod);
                    }
                }
            }
        }
        if (result.changed && !fromDk2ml && result.output.size() > static_cast<size_t>(length)) {
            // The game's XML buffer is freed by the game's own heap, so it cannot be swapped for a larger one.
            // Redo the rewrite keeping only translations that fit in place, and log what was skipped.
            i18n::XmlRewriteResult inPlace = i18n::RewriteXmlText(source.data(), source.size(), g_table, nullptr, false);
            std::wstring modulePath;
            std::string moduleName;
            if (CallerModule(regs, modulePath, moduleName)) {
                LogF("xml: %s: %zu translation(s) longer than the source skipped; first: %s", moduleName.c_str(),
                     inPlace.skippedGrowth, inPlace.firstSkipped.c_str());
            } else {
                LogF("xml: %zu translation(s) longer than the source skipped; first: %s", inPlace.skippedGrowth,
                     inPlace.firstSkipped.c_str());
            }
            result = std::move(inPlace);
        }
        if (!result.changed && !injected) {
            return DK2ML_CALL_ORIGINAL;
        }
        const char* outData = result.changed ? result.output.data() : source.data();
        size_t newLen = result.changed ? result.output.size() : source.size();
        if (newLen > static_cast<size_t>(length)) {
            // Growing requires a new buffer; only dk2ml's own VirtualAlloc buffer can safely be swapped.
            if (!fromDk2ml) {
                return DK2ML_CALL_ORIGINAL;
            }
            void* memory = VirtualAlloc(nullptr, newLen + 1, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            if (!memory) {
                return DK2ML_CALL_ORIGINAL;
            }
            std::memcpy(memory, outData, newLen);
            static_cast<char*>(memory)[newLen] = '\0';
            DK2ML_SetArg(regs, 1, reinterpret_cast<uint64_t>(memory));
            DK2ML_SetArg(regs, 2, static_cast<uint64_t>(newLen));
        } else {
            // Shrink/equal: rewrite in place, keeping the game's original pointer and allocator.
            // The Hook contract only guarantees `length` writable bytes, so do not write buffer[length] when equal;
            // the original buffer's existing terminator remains in place.
            char* mutableBuffer = const_cast<char*>(buffer);
            std::memcpy(mutableBuffer, outData, newLen);
            if (newLen < static_cast<size_t>(length)) {
                mutableBuffer[newLen] = '\0';
            }
            DK2ML_SetArg(regs, 2, static_cast<uint64_t>(newLen));
        }
    }
    // On failure the catch below logs the fault and DK2ML_CALL_ORIGINAL keeps the original buffer.
    CATCH_AND_LOG_HOOK("XmlSetContentsPre")
    return DK2ML_CALL_ORIGINAL;
}

// GUI::Item hidden flag at +0x80 (verified in DoorKickers2.exe v1.16: GUI::Item::Hide sets it to 1, Show clears it).
// Game and UI mods (Gear Management Overhaul, era's UI Enhancements) store equipment IDs in hidden StaticText
// labels (#id) through ChangeText; translating those strings corrupts item lookups.
bool IsHiddenGuiItem(const void* item)
{
    return item && *(reinterpret_cast<const unsigned char*>(item) + 0x80) != 0;
}

int StaticTextChangeTextPre(DK2ML_Regs* regs, void*)
{
    try {
        void* item = dk2ml::Arg<void*>(regs, 0);
        if (IsHiddenGuiItem(item)) {
            return DK2ML_CALL_ORIGINAL;
        }
        const char* text = dk2ml::Arg<const char*>(regs, 1);
        if (!IsReadableCString(text)) {
            return DK2ML_CALL_ORIGINAL;
        }
        const char* translated = nullptr;
        if (LookupCString(text, translated)) {
            DK2ML_SetArg(regs, 1, reinterpret_cast<uint64_t>(translated));
        } else if (!IsOurInfoText(text)) {
            ObserveHook(regs, text, "ChangeText");
        }
    }
    CATCH_AND_LOG_HOOK("StaticTextChangeTextPre")
    return DK2ML_CALL_ORIGINAL;
}

int ImGuiTextPre(DK2ML_Regs* regs, void* user)
{
    try {
        int argIndex = static_cast<int>(reinterpret_cast<intptr_t>(user));
        const char* text = dk2ml::Arg<const char*>(regs, argIndex);
        if (!IsReadableCString(text)) {
            return DK2ML_CALL_ORIGINAL;
        }
        const char* translated = nullptr;
        if (LookupCString(text, translated)) {
            DK2ML_SetArg(regs, argIndex, reinterpret_cast<uint64_t>(translated));
        } else {
            ObserveHook(regs, text, "ImGui");
        }
    }
    CATCH_AND_LOG_HOOK("ImGuiTextPre")
    return DK2ML_CALL_ORIGINAL;
}

// printf-style ImGui text functions often pass UI strings as varargs, e.g. TextColored(color, "%s", title)
// or Text("%s: %s", label, keyName). Translate both the format string and every "%s" argument.
int ImGuiVarargTextPre(DK2ML_Regs* regs, void* user)
{
    try {
        int argIndex = static_cast<int>(reinterpret_cast<intptr_t>(user));
        const char* fmt = dk2ml::Arg<const char*>(regs, argIndex);
        if (!IsReadableCString(fmt)) {
            return DK2ML_CALL_ORIGINAL;
        }
        const char* translatedFmt = nullptr;
        if (LookupCString(fmt, translatedFmt)) {
            DK2ML_SetArg(regs, argIndex, reinterpret_cast<uint64_t>(translatedFmt));
            fmt = translatedFmt;
        }

        int argPos = argIndex + 1;
        for (size_t i = 0; fmt[i] && argPos <= argIndex + 8; ++i) {
            if (fmt[i] != '%') {
                continue;
            }
            if (fmt[i + 1] == '%') {
                ++i;
                continue;
            }
            if (fmt[i + 1] == ' ' || fmt[i + 1] == '\t' || fmt[i + 1] == '\r' || fmt[i + 1] == '\n') {
                continue; // "50% off": literal percent, same rule as the placeholder validator
            }
            ++i;
            while (fmt[i] && std::strchr("-+ #0'", fmt[i])) {
                ++i;
            }
            while (fmt[i] == '*' && argPos <= argIndex + 8) {
                ++argPos;
                ++i;
            }
            while (fmt[i] && std::isdigit(static_cast<unsigned char>(fmt[i]))) {
                ++i;
            }
            if (fmt[i] == '.') {
                ++i;
                while (fmt[i] == '*' && argPos <= argIndex + 8) {
                    ++argPos;
                    ++i;
                }
                while (fmt[i] && std::isdigit(static_cast<unsigned char>(fmt[i]))) {
                    ++i;
                }
            }
            while (fmt[i] && std::strchr("hlLjzt", fmt[i])) {
                ++i;
            }
            char conv = fmt[i];
            if (!conv || argPos > argIndex + 8) {
                break;
            }
            if (conv == 's') {
                const char* arg = dk2ml::Arg<const char*>(regs, argPos);
                if (IsReadableCString(arg)) {
                    const char* translatedArg = nullptr;
                    if (LookupCString(arg, translatedArg)) {
                        DK2ML_SetArg(regs, argPos, reinterpret_cast<uint64_t>(translatedArg));
                    } else {
                        ObserveHook(regs, arg, "ImGui:%s");
                    }
                }
            }
            ++argPos;
        }
    }
    CATCH_AND_LOG_HOOK("ImGuiVarargTextPre")
    return DK2ML_CALL_ORIGINAL;
}

// Render-stage fallback: replace only when the lookup hits. Never record misses here, because the same text has
// already passed through the primary hooks (and already-translated strings would otherwise pollute missing_keys).
int ImGuiRenderTextPre(DK2ML_Regs* regs, void* user)
{
    try {
        int argIndex = static_cast<int>(reinterpret_cast<intptr_t>(user));
        const char* text = dk2ml::Arg<const char*>(regs, argIndex);
        if (!IsReadableCString(text)) {
            return DK2ML_CALL_ORIGINAL;
        }
        const char* translated = nullptr;
        if (LookupCString(text, translated)) {
            DK2ML_SetArg(regs, argIndex, reinterpret_cast<uint64_t>(translated));
            const char* oldEnd = dk2ml::Arg<const char*>(regs, argIndex + 1);
            if (oldEnd) {
                // Keep the "##id" suffix hidden: text_end stops before it, matching ImGui's FindLabelEnd.
                const char* tag = std::strstr(translated, "##");
                DK2ML_SetArg(regs, argIndex + 1, reinterpret_cast<uint64_t>(tag ? tag : translated + std::strlen(translated)));
            } else {
                DK2ML_SetArg(regs, argIndex + 1, 0);
            }
        }
    }
    CATCH_AND_LOG_HOOK("ImGuiRenderTextPre")
    return DK2ML_CALL_ORIGINAL;
}

// --- loading and manual reload ---

std::string BuildInfoText()
{
    bool zh = g_activeLanguage.rfind("zh", 0) == 0;
    size_t missing = g_catalog.MissingCount();
    std::string missingText = missing ? (" \xc2\xb7 " + std::to_string(missing) + " 条未译") : "";
    std::string missingEn = missing ? (" | " + std::to_string(missing) + " untranslated") : "";
    std::ostringstream ss;
    if (zh) {
        ss << "翻译框架：" << g_activeLanguage << "\xc2\xb7 " << g_lastFiles << " 个文件 / " << g_lastEntries
           << " 条词条" << (g_languageChoice == 0 ? " \xc2\xb7 跟随游戏语言" : " \xc2\xb7 手动指定") << missingText
           << (g_lastIssues ? " \xc2\xb7 " + std::to_string(g_lastIssues) + " 处格式问题" : " \xc2\xb7 手动重载");
    } else {
        ss << "i18n: " << g_activeLanguage << " | " << g_lastFiles << " file(s) / " << g_lastEntries
           << " entries" << (g_languageChoice == 0 ? " | auto (game language)" : " | manual") << missingEn
           << (g_lastIssues ? " | " + std::to_string(g_lastIssues) + " issue(s)" : " | manual reload");
    }
    return ss.str();
}

void UpdateLoaderInfo()
{
    if (!g_api || !g_api->GuiFind || !g_api->GuiSetText) {
        return;
    }
    void* item = g_api->GuiFind(nullptr, "#dk2_i18n_info");
    if (!item) {
        g_infoItem = nullptr;
        return;
    }
    std::string text = BuildInfoText();
    if (item == g_infoItem && text == g_lastInfoText) {
        return;
    }
    g_api->GuiSetText(item, text.c_str());
    g_infoItem = item;
    g_lastInfoText = text;
}

void DiscoverLanguageChoices()
{
    g_languageChoiceCount = 0;
    g_languageChoiceStrings[g_languageChoiceCount] = "Auto (game language)";
    g_languageChoicePtrs[g_languageChoiceCount] = g_languageChoiceStrings[g_languageChoiceCount].c_str();
    ++g_languageChoiceCount;

    std::set<std::string> langs;
    for (const auto& root : g_roots) {
        std::error_code ec;
        for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_directory(ec) || i18n::IsGeneratedOutput(it->path())) {
                continue;
            }
            bool hasTxt = false;
            for (std::filesystem::directory_iterator fit(it->path(), ec), fend; !ec && fit != fend; fit.increment(ec)) {
                if (fit->path().extension() == ".txt") {
                    hasTxt = true;
                    break;
                }
            }
            if (hasTxt) {
                std::string name = it->path().filename().string();
                if (!name.empty() && name[0] != '.') {
                    langs.insert(name);
                }
            }
        }
    }
    for (const auto& lang : langs) {
        if (g_languageChoiceCount >= 63) {
            break;
        }
        g_languageChoiceStrings[g_languageChoiceCount] = lang;
        g_languageChoicePtrs[g_languageChoiceCount] = g_languageChoiceStrings[g_languageChoiceCount].c_str();
        ++g_languageChoiceCount;
    }

    g_languageChoice = 0;
    for (int i = 1; i < g_languageChoiceCount; ++i) {
        if (g_languageChoiceStrings[i] == g_activeLanguage) {
            g_languageChoice = i;
            break;
        }
    }
}

std::vector<std::string> LoadIgnorePatterns()
{
    std::vector<std::string> patterns;
    if (g_configTranslations.empty()) {
        return patterns;
    }
    std::ifstream in(g_configTranslations / L"ignore.txt", std::ios::binary);
    if (!in) {
        return patterns;
    }
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF) {
            line.erase(0, 3);
        }
        size_t begin = line.find_first_not_of(" \t");
        if (begin == std::string::npos) {
            continue;
        }
        size_t end = line.find_last_not_of(" \t");
        line = line.substr(begin, end - begin + 1);
        if (line.empty() || line[0] == '#') {
            continue;
        }
        patterns.push_back(line);
    }
    return patterns;
}

void ReloadTranslations(bool announce)
{
    try {
        std::string lang = i18n::DetectLanguage(g_configTranslations, g_modTranslations, g_saveDir);
        i18n::LoadStats stats = i18n::LoadLanguageIntoTable(g_roots, lang, g_table);
        g_activeLanguage = lang;
        g_catalog.SetIgnorePatterns(LoadIgnorePatterns());
        // The active table just changed: drop earlier observations so the untranslated count and missing_keys
        // reflect the new table instead of the previous misses.
        g_catalog.ClearRuntime();
        g_lastFiles = stats.files;
        g_lastEntries = stats.entries;
        g_lastIssues = stats.issues.size();
        if (announce || stats.files > 0) {
            LogF("translations: lang=%s files=%zu entries=%zu issues=%zu (mod: %ls, user: %ls)", lang.c_str(),
                 stats.files, stats.entries, stats.issues.size(),
                 g_modTranslations.empty() ? L"none" : g_modTranslations.c_str(),
                 g_configTranslations.empty() ? L"none" : g_configTranslations.c_str());
        }
        size_t logged = 0;
        for (const auto& issue : stats.issues) {
            if (logged >= 10) {
                LogF("translations: %zu more issue(s) not shown", stats.issues.size() - logged);
                break;
            }
            LogF("translations: %s", issue.c_str());
            ++logged;
        }
        UpdateLoaderInfo();
        LogExceptionSummary();
    }
    // A failed reload may leave the lookup table partially updated; never clear the translation pool here,
    // because pointers already handed to the game must remain valid.
    CATCH_AND_LOG_HOOK("ReloadTranslations")
}

void SetLanguageChoice(int index)
{
    if (g_configTranslations.empty()) {
        return;
    }
    std::error_code ec;
    fs::create_directories(g_configTranslations, ec);
    std::string lang = (index <= 0 || index >= g_languageChoiceCount) ? "auto" : g_languageChoiceStrings[index];
    FILE* fp = nullptr;
    if (_wfopen_s(&fp, (g_configTranslations / L"language.ini").c_str(), L"wb") == 0 && fp) {
        std::string content = "lang=" + lang + "\n";
        std::fwrite(content.data(), 1, content.size(), fp);
        std::fclose(fp);
    }
    g_languageChoice = index;
    ReloadTranslations(true);
}

void OnFrame(const DK2ML_Event*, void*)
{
    // Event-driven only: refresh the status line when a new untranslated string was observed.
    // No periodic timers; translation reload and missing-key export run on user button events.
    if (!g_catalog.MissingDirty()) {
        return;
    }
    try {
        UpdateLoaderInfo();
    }
    CATCH_AND_LOG_HOOK("OnFrame:status")
}

void OnReloadClicked(const DK2ML_Option*, void*)
{
    ReloadTranslations(true);
    UpdateLoaderInfo();
}

void OnLanguageChoiceChanged(const DK2ML_Option*, void*)
{
    SetLanguageChoice(g_languageChoice);
    UpdateLoaderInfo();
}

void OnOpenTranslationsFolderClicked(const DK2ML_Option*, void*)
{
    if (g_configTranslations.empty()) {
        return;
    }
    std::wstring path = g_configTranslations.wstring();
    ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void OnExportAllClicked(const DK2ML_Option*, void*)
{
    if (g_configTranslations.empty()) {
        return;
    }
    try {
        fs::path outDir = g_configTranslations / "_export";
        i18n::CatalogReport report = g_catalog.ExportAll(g_saveDir / "options.xml", g_api->GetGameDir(), outDir, g_table);
        LogF("export: %zu mod(s), %zu file(s), %zu string(s), %zu untranslated, %zu missing -> %s", report.mods,
             report.files, report.entries, report.untranslated, report.missing, report.outDir.c_str());
        ShellExecuteW(nullptr, L"open", outDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    CATCH_AND_LOG_HOOK("OnExportAllClicked")
}

void OnExportMissingClicked(const DK2ML_Option*, void*)
{
    if (g_configTranslations.empty()) {
        return;
    }
    try {
        i18n::CatalogReport report = g_catalog.ExportMissing(g_configTranslations, g_table,
                                                             g_saveDir / "options.xml", g_api->GetGameDir());
        LogF("missing keys: %zu untranslated string(s) -> %s", report.missing, report.outDir.c_str());
        LogExceptionSummary();
        ShellExecuteW(nullptr, L"open", g_configTranslations.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    CATCH_AND_LOG_HOOK("OnExportMissingClicked")
}

void AddOptions()
{
    DK2ML_Option header = {};
    header.structSize = sizeof(DK2ML_Option);
    header.type = DK2ML_OPTION_HEADER;
    header.label = "Translation Framework";
    g_api->AddOption(&header);

    DK2ML_Option choice = {};
    choice.structSize = sizeof(DK2ML_Option);
    choice.type = DK2ML_OPTION_CHOICE;
    choice.label = "Translation";
    choice.tooltip = "Switch translation pack and reload it immediately without restarting";
    choice.value = &g_languageChoice;
    choice.choices = g_languageChoicePtrs;
    choice.choiceCount = g_languageChoiceCount;
    choice.onChange = OnLanguageChoiceChanged;
    g_api->AddOption(&choice);

    DK2ML_Option reload = {};
    reload.structSize = sizeof(DK2ML_Option);
    reload.type = DK2ML_OPTION_BUTTON;
    reload.label = "Reload translations";
    reload.tooltip = "Click after editing .txt files to reload translations from disk without restarting";
    reload.onChange = OnReloadClicked;
    g_api->AddOption(&reload);

    DK2ML_Option folder = {};
    folder.structSize = sizeof(DK2ML_Option);
    folder.type = DK2ML_OPTION_BUTTON;
    folder.label = "Open translations folder";
    folder.tooltip = "Open the user translations folder, where you can add or edit <lang>/*.txt files";
    folder.onChange = OnOpenTranslationsFolderClicked;
    g_api->AddOption(&folder);

    DK2ML_Option exportAll = {};
    exportAll.structSize = sizeof(DK2ML_Option);
    exportAll.type = DK2ML_OPTION_BUTTON;
    exportAll.label = "Export all mod texts";
    exportAll.tooltip = "Export every enabled mod's strings to _export\\ (catalog.tsv, template.txt, by_mod\\*.txt) for translators";
    exportAll.onChange = OnExportAllClicked;
    g_api->AddOption(&exportAll);

    DK2ML_Option exportMissing = {};
    exportMissing.structSize = sizeof(DK2ML_Option);
    exportMissing.type = DK2ML_OPTION_BUTTON;
    exportMissing.label = "Export missing keys";
    exportMissing.tooltip = "Scan enabled mods + runtime UI hits; write untranslated strings by mod to missing_keys.txt / .tsv and missing_by_mod\\";
    exportMissing.onChange = OnExportMissingClicked;
    g_api->AddOption(&exportMissing);
}

int InstallHooks()
{
    int installed = 0;
    if (XmlSetContentsLoad.Address() && dk2ml::Hook(g_api, XmlSetContentsLoad, XmlSetContentsPre)) {
        ++installed;
    }
    if (StaticTextChangeText.Address() && dk2ml::Hook(g_api, StaticTextChangeText, StaticTextChangeTextPre)) {
        ++installed;
    }
    for (const auto& spec : kImGuiHooks) {
        if (!spec.fn.Address()) {
            continue;
        }
        void* user = reinterpret_cast<void*>(static_cast<intptr_t>(spec.argIndex));
        DK2ML_PreFn callback = spec.varargs ? ImGuiVarargTextPre : ImGuiTextPre;
        if (dk2ml::Hook(g_api, spec.fn, callback, nullptr, user)) {
            ++installed;
        }
    }
    for (const auto& spec : kImGuiRenderHooks) {
        if (!spec.fn.Address()) {
            continue;
        }
        void* user = reinterpret_cast<void*>(static_cast<intptr_t>(spec.argIndex));
        if (dk2ml::Hook(g_api, spec.fn, ImGuiRenderTextPre, nullptr, user)) {
            ++installed;
        }
    }
    return installed;
}

void SetupPaths(const DK2ML_PluginInfo* info)
{
    if (!g_api) {
        return;
    }
    const wchar_t* configDir = g_api->GetConfigDir();
    if (configDir && configDir[0]) {
        fs::path base(configDir);
        g_configTranslations = base / L"translations";
        // GetConfigDir() ends with <save>\dk2ml\dk2_i18n\ (trailing separator = empty last element).
        // Three parent_path() calls reach <save>, where options.xml lives.
        g_saveDir = base.parent_path().parent_path().parent_path();
        std::error_code ec;
        fs::create_directories(g_configTranslations, ec);
    }
    if (info && info->modDir && info->modDir[0]) {
        g_modTranslations = fs::path(info->modDir) / L"translations";
    }

    if (!g_modTranslations.empty()) {
        g_roots.push_back(g_modTranslations);
    }
    if (!g_configTranslations.empty()) {
        g_roots.push_back(g_configTranslations);
    }
    if (!g_saveDir.empty()) {
        const wchar_t* gameDir = g_api->GetGameDir();
        g_activeModPaths =
            i18n::ParseActiveModPaths(g_saveDir / "options.xml", gameDir ? fs::path(gameDir) : fs::path());
    }
}

#undef CATCH_AND_LOG_HOOK

} // namespace

DK2ML_EXPORT int DK2ML_PluginInit(const DK2ML_API* api, const DK2ML_PluginInfo* info)
{
    g_api = api;
    try {
        SetupPaths(info);

        dk2ml::ResolveAll(api);
        ReloadTranslations(false);
        DiscoverLanguageChoices();

        int installed = InstallHooks();
        if (installed == 0) {
            LogF("no translation hook could be installed; disabling plugin");
            return 3;
        }
        if (!dk2ml::On(api, DK2ML_EVENT_FRAME, OnFrame)) {
            return 2;
        }

        AddOptions();
        LogF("ready: %d hook(s), language=%s, %zu entries", installed, g_activeLanguage.c_str(), g_table.Size());
        return 0;
    } catch (const std::bad_alloc&) {
        ReportException("DK2ML_PluginInit", "std::bad_alloc", "out of memory");
    } catch (const std::exception& e) {
        ReportException("DK2ML_PluginInit", "std::exception", e.what());
    } catch (...) {
        ReportException("DK2ML_PluginInit", "unknown C++ exception", nullptr);
    }
    return 1;
}
