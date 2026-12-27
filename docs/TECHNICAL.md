# 技术说明

针对 Steam 版，`SWTFU.exe` 的 SHA-256 为 `1c156705548fce9e33fa3423e75b5cbe36248319b96f4b4850bf2e8125692032`。

## 加载方式

`SWTFU.exe` 静态导入 `X3DAudio1_6.dll` 的两个函数。汉化的 `X3DAudio1_6.dll` 把它们转给系统目录里的原版，并接管 `CreateFileA`、`ReadFile`、`ReadFileEx`、`CloseHandle`。

`kernel32.dll` 里这四个函数都是 `jmp [地址]` 形式的转发，补丁替换的是这个地址，进程内所有经过 `kernel32.dll` 的调用都会经过补丁。最初只替换主程序和 `ScumLibLEC_Retail.dll` 的导入表，游戏实测时补丁已加载，却没有收到任何资源包的读取，画面仍是英文。离线把导入表改回原值可以得到同样的现象。如果系统的转发形式不同，补丁会退回替换导入表的方式。

游戏读一个资源包用两条途径：文件头和目录由 `LECInFile` 经 C 运行库的 `fopen`、`fseek`、`fread` 读取，资源内容由 `CreateFileA` 和 `ReadFileEx` 读取。`fseek` 会直接移动系统文件指针，所以不带 `OVERLAPPED` 的读取以原文件句柄的文件指针为准，补丁不另记位置。早先的版本自己记位置，跳转后读到错误的目录，游戏启动时崩溃。

`tests/host.cpp` 的 `game` 模式会加载游戏的 `ScumLibLEC_Retail.dll`，用 `LECInFile` 按游戏的顺序读目录，再与 `ReadFile` 的结果逐块比对，可以重现上述崩溃的原因：

```
host.exe game "<游戏目录>" "LevelPacks\gp_pc.lp"
```

没有使用 `dinput8.dll`，因为两个修复项目都带有自己的 `dinput8.dll`，而且加载规则不同：一个加载 `DK_*.dll`，另一个只加载 `SWTFUAdvancedConfigurator.asi`。

## 资源包

`LevelPacks\*_pc.lp` 共 159 个，小端序，资源不压缩，按 16 字节对齐连续存放。

| 偏移 | 内容 |
|---|---|
| 0x00 | `kaPA`，版本 5 |
| 0x08 | 资源数量 n |
| 0x18 | 名称表偏移，相对 0x50；第一个字符串是说明，之后是 n 个资源名 |
| 0x20 | 索引表偏移，每项 16 字节：序号、数据偏移 |
| 0x24 | 数据区起点 |

资源表紧挨在索引表之前，每项 64 字节，+40 和 +44 是资源大小。

文本表和字体在各个资源包里重复存放，内容完全相同。补丁为每个资源包建立一份虚拟内容，总大小与原文件一致：新增的字体数据占用俄语、波兰语字体和德法西意四种键鼠图标的空间，这些贴图换成 4×4 的占位图。合成结果缓存在 `SWTFU_CN\cache`，数据文件更新后自动重建。

## 文本表

UTF-16LE 带 BOM，制表符分隔，列为编号和 en、fr、de、it、es、ru、pl。译文替换英文列，俄语和波兰语列清空。

- `Scum/Assets/UI/GlobalText.utf16`：正文
- `GlobalTextWin.utf16`、`GlobalTextWin_KBAndMouse.utf16`：PC 版和键鼠操作的专用文本，编号可与正文重复
- `Scum/DLC/` 下五个表：霍斯、塔图因、绝地圣殿、两个服装包

`$(A)`、`$(L2)` 一类的记号显示为按键图标，`$1`、`%i`、`%s`、`%.1f` 由程序填入，翻译时要原样保留。过场影片字幕由 `*.subtitle.xml` 按编号引用文本表，游戏选项里要打开字幕，开场影片除外。

游戏只在半角空格处换行，没有空格的中文长句会超出文本框，两侧被裁掉。`build_dat.py` 在允许换行的位置插入半角空格，标点不会排在行首，前引号和前括号不会排在行尾。字体里半角空格改为一个像素宽，需要看得见的空格改用 U+2002。`locales` 里的译文不含这些空格。

`MENU_INGAME_PAUSED_TITLE` 的显示框会把文字横向拉宽约一倍。`build_dat.py` 把这一条的字符换成 U+E000 起的专用编码，对应的字形只有一半宽。

## 开场影片

“很久以前……”和滚动字幕是视频画面的一部分，改文本表没有作用。补丁在 `binkw32.dll` 的 `BinkDoFrame` 入口加跳转，每解码一帧就在画面上重画：

| 帧 | 处理 |
|---|---|
| 30–156 | 盖掉蓝色英文，按原来的淡入淡出画中文 |
| 441–2719 | 用第 440、540 帧取得的干净星空盖掉英文，按透视画中文滚动字幕 |
| 166.3–178.8 秒 | 在画面下方画两句对白字幕 |

下一帧解码前先还原画面，因为 Bink 以上一帧为参考。文字和时间写在 `locales/zh-CN/intro.json`，由 `build_dat.py` 预先画成遮罩存进数据文件。这部影片自带的字幕条目移到片尾之后，避免重复显示。影片不是 1280×720、5465 帧，或者 `BinkDoFrame` 开头的字节不符时，补丁不处理画面。

`tests/host.cpp` 的 `movie` 模式用游戏的 `binkw32.dll` 逐帧播放并导出指定的帧。`binkw32.dll` 要先从游戏目录复制到 `host.exe` 旁边：

```
host.exe movie "<游戏目录>" "FMV\FMV-CineBlock_01-WMV9_HD_STEREO.bik" out 2900 100 1000 2000
```

装与不装数据文件各导出一次，未重画的帧应逐字节一致。

## 字体

`.a2f` 记录字符映射和每个字形的四个贴图坐标，`.dds` 是对应的贴图。字形高度等于行高，宽度就是字距。文件头里的贴图宽高与坐标相乘得到显示尺寸，这一点是推断，待实机确认。`Korataki18`、`Korataki28` 据此使用两倍精度的贴图，文件头仍写一倍的尺寸。补丁把原贴图留在左上角，汉字排在周围。

`Korataki18`、`Korataki28`、`Eurostile_LT_Std_Ext_Two_Bold28` 只画标题，字符取自 24 字以内的译文，以节省空间。`Arial20` 只有按键图标，不处理。

用 2,568 个字符试算，159 个资源包都能放下。目前的译文用到 2,009 个。

## 译文

- `locales/zh-CN/strings`：自己翻译的 3,289 条，按文本表分文件，格式为 `{文本表: {编号: 译文}}`
- `official`：425 条直接采用官方中文，129 条由官方句子和自译句子拼成，只保存在本机，不提交
- `locales/zh-CN/glossary.tsv`：名词表，来源一栏分四类：
  - 官方：本作 Switch 版的官方中文，优先采用
  - 乐高中国：Switch 版没有的名称，取自[乐高中国官网](https://kids.lego.com/zh-cn/star-wars)的产品介绍
  - 译名表：前两处都没有的名称，参考爱好者维护的[星球大战译名管理系统](https://www.starwarsfans.cn/glossary)，不是官方译名
  - 本项目：以上都没有的，自行翻译

影片名采用 [Disney+ 简体中文页面](https://www.disneyplus.com/zh-hans/brand/star-wars)的写法。

少数编号在同一张表里出现两次且英文不同，例如 `MENU_INGAME_COMBOS_BLAST_INST`。补丁按编号替换，两行会得到同一条译文，以后一行的英文为准。

## 构建

在仓库根目录用 PowerShell 执行。`NotoSansSC-VF.ttf` 要先放到 `build\fonts`，来源是 [Google Fonts](https://fonts.google.com/noto/specimen/Noto+Sans+SC)。

```powershell
python -m pip install -r requirements.txt
.\build.ps1
python -X utf8 tools\extract.py
python -X utf8 tools\build_dat.py
.\package.ps1
```

`extract.py` 默认读取 Steam 的默认安装目录，其他位置用 `--game` 指定。导出的游戏数据放在 `work`，不提交到仓库。

`build_dat.py` 默认合并 `locales\zh-CN\strings` 和 `official`，后者不存在时跳过。从自己的 Switch 版导出 `Translations.csv`，放到 `work\switch`，`compare_switch.py` 会将它与 PC 版逐条比较，结果写入 `work`。

## 离线检查

`build\bin\host.exe` 用和游戏相同的三种读取方式经补丁打开资源包，把虚拟内容写成文件。`tests\verify_pack.py` 将它与原包比较：总大小、名称和布局，未替换的资源逐字节一致，文本表各行各列，字形坐标范围。

离线检查不能证明游戏内的效果。自动换行、与两个修复项目同时运行、内存占用都要在游戏里确认，步骤见[测试步骤](TESTING.md)。
