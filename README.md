# 《星球大战：原力释放 终极西斯版》简体中文汉化

《星球大战：原力释放 终极西斯版》（STAR WARS: The Force Unleashed – Ultimate Sith Edition）Steam 版的简体中文汉化。

> [!NOTE]
> 还在制作中，没有可以下载的汉化包。全部文本已经译完并校对过一遍，在游戏里可以使用。开场动画的中文滚动字幕和暂停标题的修正只通过了离线检查，还没有在游戏里验证。

## 汉化范围

- 菜单、提示、教程、数据库、任务目标
- 对话和过场影片字幕，包括开场的滚动字幕
- 塔图因、霍斯、绝地圣殿三个追加关卡和服装包的文字

语音、制作人员名单和法律声明保持英文。

与 Switch 版英文一致的文本采用官方中文，其余按[名词表](locales/zh-CN/glossary.tsv)翻译。官方中文的权利属于原权利人，仓库里只有自己翻译的部分；含有官方文字的 554 条要在本机从自己的 Switch 版提取，缺少时这些条目显示英文。

## 与修复项目的兼容

汉化不修改游戏文件，也不占用 `dinput8.dll`，设计上可以和下面任意一个项目一起使用：

- Mod Options Menu、Body Persistence、High FPS Physics Fix、Missing Sounds Fix 这一组
- SWTFU – Advanced Configurator

这两个项目互相不兼容，只能选装一个。汉化与它们同时运行的情况还没有实测，步骤见[测试步骤](docs/TESTING.md)。

游戏语言要保持英文。汉化借用了俄语和波兰语的字体空间，切换到这两种语言时文字会显示不出来。

## 做法

- 游戏启动时会加载 `X3DAudio1_6.dll`。汉化用同名文件放在游戏目录，把音频调用转给系统里的原版文件，同时接管资源包的读取。
- 读取 `LevelPacks` 里的资源包时，在内存里换上中文文本和补了汉字的字体，磁盘上的资源包保持原样。
- 中文字形用思源黑体生成，按原版 19 套界面字体各自的字号、粗细、描边和渐变来画。
- 任何一步出错都会退回原版数据，原因写在 `SWTFU_CN\SWTFU_CN.log`。

文件格式和细节见[技术说明](docs/TECHNICAL.md)。

## 从源码构建

需要 Windows、Python 3.12 以上、Visual Studio 2022 生成工具（x86 C++）和已安装的 Steam 版游戏。步骤见[技术说明](docs/TECHNICAL.md#构建)。

## 许可

代码使用 [MIT](LICENSE)，原创译文使用 [CC BY-SA 4.0](LICENSE-translations.md)，字体使用 [OFL](licenses/NotoSansSC-OFL.txt)。游戏本身及其文字、图片、语音的权利属于各自的权利人，仓库里没有游戏文件。
