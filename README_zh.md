# DK2 Translation Framework（dk2_i18n）

面向《破门而入 2》（Door Kickers 2）的通用实时翻译插件，基于 **dk2ml API v3**（需 dk2ml 2.1.0，64 位）。

它读取外部 UTF-8 文本文件，在运行时替换 dk2ml Modloader 设置页、游戏 GUI XML 以及各插件 ImGui 窗口中硬编码的英文。**译者与玩家无需重新编译任何 DLL**，只需编辑 `.txt` 即可即时生效；同时提供一键导出当前全部已启用模组文本的功能，供不同语言译者协作。

[English README](README.md)
[已翻译模组列表](translationList.md)

---

## 目录结构

```
dk2ml/            dk2ml API v3 头文件（dk2ml.h、dk2ml.hpp），编译插件必需
LICENSE        非商业性开源署名协议（中英双语对照）
src/
  Plugin.cpp      dk2ml 插件入口、Hook 注册、设置项、语言检测与手动重载
  translator/
    TranslationTable.h/.cpp    翻译文件解析、校验、查找与内存池
    XmlRewriter.h/.cpp         GUI XML 文本属性替换 + 未命中回调
    TranslationCatalog.h/.cpp  全模组文本扫描、导出与运行时漏词归因
mod/
  mod.xml         模组元数据
  translations/zh/  内置简体中文译文（00_core.txt 等）
```

---

## 一、如何使用（最重要）

### 1.1 玩家安装

前提：游戏根目录已安装 `dk2ml.dll` 与 `dbghelp.dll`（dk2ml 2.1.0）。

1. 把本模组整个目录放到以下任一位置：
   - `%LOCALAPPDATA%\KillHouseGames\DoorKickers2\mods_upload\dk2_i18n\`（推荐，可写、不被工坊更新覆盖）
   - 游戏目录 `mods\dk2_i18n\`
   - 或作为创意工坊模组订阅
2. 目录布局应为：
   ```
   dk2_i18n/
     mod.xml
     translations/zh/*.txt      # 随模组分发的译文
     native/dk2_i18n.dll        # 编译产物（本仓库不包含）
   ```
   仓库不含预编译 DLL：请从创意工坊订阅本模组获取 `native\dk2_i18n.dll`，或自行构建（见第二节）。
3. 在游戏中打开 **Mods** 菜单启用本模组；**完全退出游戏后从 Steam 重启**（原生 DLL 插件只在启动时加载）。首次以原生 DLL 模式启动会提示代码授权，选择继续。
4. Modloader 设置页出现 **Translation Framework** 区域，首页状态行显示当前语言、词条数与未译条数，即表示加载成功。

### 1.2 选择语言

优先级从高到低：

1. `translations\language.ini` 中的 `lang=zh`（先查玩家覆盖目录，再查模组目录；`lang=auto` 等同未设置）
2. 游戏当前语言：读取 `%LOCALAPPDATA%\KillHouseGames\DoorKickers2\options.xml` 中启用的 `mods/localization_*` 语言包（如 `localization_chinese_simplified` → `zh`）
3. 回退 `en`（不翻译，保留原文）

也可在 Modloader 设置页的 **Translation** 下拉框直接切换（写入 `language.ini` 并立即重新加载）。

### 1.3 翻译文件放哪里

插件读取两处目录，格式完全一致，**用户目录后加载并覆盖模组自带文件**：

- 模组自带：`<本模组目录>\translations\<语言>\`
- 玩家覆盖：`<配置目录>\translations\<语言>\`，配置目录即 dk2ml 提供给插件的 `GetConfigDir()`。

普通 Steam 版中玩家覆盖目录为 `%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml\dk2_i18n\translations\<语言>\`。沙盒版（`DoorKickers2_sandbox.exe`）会把 `%LOCALAPPDATA%` 重定向到包目录，因此实际路径是 `%LOCALAPPDATA%\Packages\killhousegames.doorkickers2.sandbox\AC\KillHouseGames\DoorKickers2\dk2ml\dk2_i18n\translations\<语言>\`。以设置页的 **Open translations folder** 按钮打开的路径为准。

修改 `.txt` 后**不会自动重载**：请在 Modloader 设置页点击 **Reload translations** 手动重载，无需重启游戏。重载会清空已收集的未译列表，首页状态行的未译条数随即按新译文重新统计。

### 1.4 翻译文件格式

UTF-8（可带或不带 BOM）；`#` 开头为注释，空行忽略。支持两种写法：

```ini
# 1) 游戏/加载器的 @key 写法
@menu_generic_back=返回

# 2) 源英文直译（key 即原文，可含空格与标点）
"MODLOADER"=模组加载器
"MOD SETTINGS"=模组设置
"Toggle lasers"=切换激光
```

关键规则：

- **加载顺序**（后者覆盖前者）：`00_core.txt` → `global.txt` → 其余 `*.txt`（按文件名排序，推荐 `<dll名>.dll.txt`）→ `99_custom.txt`。`missing_keys.txt`、`template.txt`、`_export\` 等生成文件不会参与加载。
- **值为空**（如 `"Beam"=`）表示删除该词条并回退原文。
- **ImGui `##ID` 后缀**：原文含 `##...` 时译文必须保留相同后缀；若后缀不含格式符且译文未写，框架会自动补上；后缀不一致的词条会被丢弃。
- **printf 占位符**：原文含 `%s`、`%d`、`%.1f`、`%%` 等时，译文必须保留相同类型与顺序的占位符，否则词条被丢弃并在 `dk2ml.log` 记录原因。`%` 后紧跟空白（如 `50% off`）视为普通百分号，不算占位符。
- 译文不要以 `@` 开头（会被剥离）。XML 特殊字符 `< > & " '` 由框架自动转义，直接写原文即可。

### 1.5 译者工作流（一键导出）

在 Modloader 的 **Translation Framework** 区点击 **Export all mod texts**：插件扫描 `options.xml` 中所有已启用模组的 `localization/*.txt`、GUI XML 文本属性、`native/*.dll` 字符串，并合并运行时捕获，输出到 `%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml\dk2_i18n\translations\_export\`：

| 文件 | 用途 |
| --- | --- |
| `catalog.tsv` | UTF-8 BOM，Excel 可直接打开；列：`source_text / translation / mod / mod_name / origin / context / hits` |
| `template.txt` | 所有未译 `"source"=` 行；复制到 `translations\<你的语言>\` 即可直接翻译 |
| `by_mod\<模组ID>.txt` | 按模组拆分的同一模板，方便多人分工 |
| `README.txt` | 导出说明 |

点击 **Export missing keys** 会扫描全部已启用模组（无需在游戏里逐个打开界面）并合并运行时命中，输出：

| 文件 | 用途 |
| --- | --- |
| `missing_keys.txt` | 所有未译 UI 原文，按模组分组，`"source"=` 格式可直接作为译文模板 |
| `missing_keys.tsv` | UTF-8 BOM，含模组、来源文件、上下文与命中次数 |
| `missing_by_mod\<模组ID>.txt` | 按模组拆分的 `"source"=` 模板，方便单独汉化某个模组 |
| `missing_localization.txt` | 已启用模组中只有英文 `@key`、尚无中文值的本地化词条（供 `_CN` 类本地化模组使用） |

运行时只采集来自已启用模组自身 DLL/XML 的未命中文本；游戏主程序动态文本（存档时间戳、模组/战役名称）、dk2ml 的按键名与动态选项值、已本地化的中文文本、数字读数与 CRT/API 符号均被过滤。运行时出现新未译文本时仅刷新状态行，漏词导出由 **Export missing keys** 按钮按需触发；设计上减少此类定时器或轮询操作，多采用事件方式（按钮点击、观测事件、状态变更）；生成的导出文件不会被当作译文文件加载。如需屏蔽更多，在玩家覆盖目录下创建 `translations\ignore.txt`：每行一个子串，`#` 开头为注释，凡包含任一子串的观测字符串都会被跳过；`ignore.txt` 本身不会当作翻译包加载。

### 1.6 模组作者如何配合

- **零改动**：只要 ImGui / `AddOption` 使用普通 UTF-8 字符串，本插件即可按原文匹配。建议给 ImGui 标签加稳定的 `##唯一ID`。
- 运行时拼接的字符串（如 `"Gun: " + name`）无法按原文匹配，建议改用完整格式串（`"Gun: %s"`）或提供 `@key` 翻译。
- 可在自己的模组内附带 `<mod>\translations\<lang>\<dll名>.dll.txt` 随模组分发翻译。

---

## 二、如何构建

### 2.1 环境要求

- Windows x64 + Visual Studio 2022 或更新版本（MSVC x64 工具链）
- C++17；静态 CRT（`/MT`）；源文件 UTF-8（`/utf-8`）
- 仅需本仓库文件即可编译，无第三方依赖

### 2.2 单命令构建（推荐，直接用本仓库源码）

打开 **x64 Native Tools Command Prompt for VS**，在仓库根目录执行：

```bat
cl /nologo /EHsc /O2 /std:c++17 /MT /utf-8 /DUNICODE /D_UNICODE ^
   /I dk2ml /I src ^
   src\Plugin.cpp ^
   src\translator\TranslationTable.cpp ^
   src\translator\XmlRewriter.cpp ^
   src\translator\TranslationCatalog.cpp ^
   /link /DLL /OUT:dk2_i18n.dll user32.lib shell32.lib
```

生成 `dk2_i18n.dll`。可选的 `CMakeLists.txt`（本仓库不包含）可用 CMake + Ninja 同时构建 DLL 与 `TranslatorTests.exe` 单测程序：

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
.\build\TranslatorTests.exe
```

### 2.3 部署

1. 创建 `%LOCALAPPDATA%\KillHouseGames\DoorKickers2\mods_upload\dk2_i18n\native\`，放入 `dk2_i18n.dll`。
2. 把仓库 `mod\mod.xml` 与 `mod\translations\` 复制到 `dk2_i18n\` 根目录（保持 1.1 中的目录布局）。
3. 先关闭游戏（游戏运行时会锁定 DLL），再重启并从 Mods 菜单启用。

---

## 三、如何写代码（二次开发）

### 3.1 dk2ml 插件入口

一个原生 DLL 插件由 `dk2ml/dk2ml.h` 与 `dk2ml/dk2ml.hpp` 提供符号解析与 Hook 能力：

```cpp
#include "dk2ml.hpp"

// 参数：最低 API 版本、名称、版本、作者、URL、游戏版本
DK2ML_PLUGIN_MANIFEST(3, "My Plugin", "1.0.0", "gyxs", "https://github.com/fastwalkergy/doorkickers-translation", 116);

// 在命名空间作用域声明游戏符号绑定（构造函数自动注册，勿写成局部变量）
dk2ml::Fn<void(void* self)> SomeGameFunc{"Class::Method", dk2ml::Optional};

int SomeGameFuncPre(DK2ML_Regs* regs, void*)
{
    void* self = dk2ml::Arg<void*>(regs, 0); // this
    return DK2ML_CALL_ORIGINAL;              // 或 DK2ML_SKIP_ORIGINAL
}

DK2ML_EXPORT int DK2ML_PluginInit(const DK2ML_API* api, const DK2ML_PluginInfo* info)
{
    dk2ml::ResolveAll(api);                            // 解析所有绑定，缺失的 Optional 只记日志
    if (!dk2ml::Hook(api, SomeGameFunc, SomeGameFuncPre)) {
        return 3;
    }
    dk2ml::On(api, DK2ML_EVENT_FRAME, OnFrame);        // 每帧回调
    return 0;                                          // 0 = 成功
}
```

`DK2ML_API` 还提供 `AddOption`（设置页控件）、`GetConfigDir`（插件可写目录）、`GetGameDir`、`Log` 等。详见 `dk2ml/dk2ml.h`、`dk2ml/dk2ml.hpp` 中的注释。

### 3.2 本项目核心代码结构

| 模块 | 职责 |
| --- | --- |
| `src/Plugin.cpp` | `DK2ML_PluginInit` 入口；`SetupPaths` 计算模组/玩家目录；`InstallHooks` 注册 XML、ImGui、`StaticText::ChangeText` 等 Hook；`ObserveHook` 从返回地址归因调用 DLL 与所属模组；`AddOptions` 注册语言选择、重载、导出按钮；`OnFrame` 仅在观测到新未译文本时刷新状态行（事件驱动、无定时轮询）；重载与导出由按钮事件触发 |
| `TranslationTable` | 解析 `"源"=译` 与 `@key=英` 文件，校验占位符/`##` 后缀，按加载顺序覆盖，译文保存在进程级内存池以保证指针稳定 |
| `XmlRewriter` | 只扫描 UTF-8 XML 的 `text`/`tooltip` 属性，替换命中文本，并通过未命中回调把原文交给 `TranslationCatalog`；仅原地模式（游戏自有缓冲区）下跳过比原文长的译文并计数上报 |
| `TranslationCatalog` | 解析 `options.xml` 的 `pathN` 得到全部启用模组，扫描 `localization/*.txt`、GUI XML（与替换逻辑一致，只收 `text`/`tooltip`）与 `native/*.dll` `.rdata` 字符串，合并运行时观测，过滤符号/路径/CRT/字体测试样本及运行时读数噪音，导出 `catalog.tsv`、`template.txt`、`by_mod/*.txt` 与 `missing_keys.*` |

### 3.3 常见改动

- **新增一个可翻译的 ImGui 入口**：在 `Plugin.cpp` 的 `IMGUI_HOOK*` 表中加入函数符号，并在 `ImGuiTextPre`（或 `ImGuiVarargTextPre`）中处理；用 `LookupCString` 查表，未命中交给 `ObserveHook`。
- **新增翻译文件来源**：在 `TranslationTable` 的加载目录列表或 `TranslationCatalog::BuildCatalog` 中扩展；同时更新 `IsGeneratedOutput`，避免自身输出触发重载。
- **新增设置项**：在 `AddOptions` 中构造 `DK2ML_Option`（UTF-8，label/tooltip 上限 512 字节），并补上 `mod/translations/zh/00_core.txt` 的中文。

### 3.4 必须注意的坑

- **堆所有权**：游戏自身 XML 缓冲区由游戏的 CRT 堆释放；只有 `dk2ml.dll` 分配的缓冲区（VirtualAlloc、永不释放）才能替换为更大的新指针。其余情况只能原地覆写且长度不能超过原缓冲区，否则会崩溃。
- **译文指针生命周期**：游戏可能长期持有字符串指针，因此译文必须存放在不会被释放的内存池中；手动重载只重建查找表，不释放旧译文。
- **不要假设存在游戏对象**：`DK2ML_PluginInit` 阶段游戏对象尚未创建，绑定与 Hook 要在回调触发后才使用。
- **日志排查**：插件运行信息、缺失符号、非法词条均写入 `%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml\dk2ml.log`。

---

## 已知限制

- 仅替换传给 Hook 的字符串指针，不修改游戏内建的 `@key` 本地化表。
- XML 只重写 `text` 与 `tooltip` 属性（`nameUI`、`description`、`ttip*`、`<Id name>` 以及装备数据 XML 不改，导出也不再列出）；XML 按 UTF-8 处理。
- 游戏自有的 XML 缓冲区不能扩容：译文转义后比原属性更长时该条保持原文，并在 `dk2ml.log` 记录跳过原因；只有 dk2ml 分配的缓冲区（Modloader 设置页）允许超过原长度。
- 运行时拼接或动态生成的字符串无法按原文匹配，需要模组作者提供完整格式串或 `@key`。
- 部分游戏版本的 ImGui 符号被内联而缺失；缺失项会记入 `dk2ml.log` 并跳过，不影响其余 Hook。Hook 表已按游戏 116 版裁剪为实际存在的符号，游戏更新后需重新核对符号名。

## 致谢

- `dk2ml/dk2ml.h` 与 `dk2ml/dk2ml.hpp` 来自 [gabrweu/doorkickers-modloader](https://github.com/gabrweu/doorkickers-modloader)，为原样引入的插件 API 头文件，遵循上游项目的许可。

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
