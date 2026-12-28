# P4U2 Frame Meter Standalone

> A standalone frame-meter overlay for the Steam version of Persona 4 Arena Ultimax, delivered as a single `d3d9.dll`. It is not part of P4U2 Improvement Mod and does not require it.

这是一个独立的 P4U2 帧数表组件。它只负责读取游戏内存并绘制帧表，不包含 Improvement Mod 的联网、改色、训练写入、暂停/逐帧、Dummy 控制等功能。帧表和 F2 菜单只在练习、回放模式中启用。

**当前版本：v1.19**

- [下载 v1.19 发布包](release/P4U2_FrameMeter_Standalone_v1.19.zip)
- [发布包校验和](release/SHA256SUMS.txt)
- [更新记录](CHANGELOG.md)
- [免责声明](DISCLAIMER_zh.txt)
- [第三方声明](THIRD_PARTY_NOTICES.md)

## 功能

- 两条时间轴，分别显示 1P 和 2P 的 Startup / Active / Recovery。
- Advantage 按双方首次可行动的帧差计算，界面按行显示各自视角的正负。
- 显示 Startup、Active、Recovery、Blockstun、Hitstun 和可选的移动动作色块。
- F2 菜单：首页有 `移动`、`显示`、`语言` 三个类别。
- 显示子页：`分格`、`渐变`、7 个可自定义色块。
- 语言子页：`简体中文` / `English`；切换后帧表标签和整个 F2 菜单同步切换。
- 设置自动保存到游戏目录的 `p4fm.ini`，下次启动恢复。
- 帧表只在练习 / 回放显示；F2 菜单也只在练习 / 回放打开，离开模式时自动关闭。
- 可选移动动作：冲刺、后撤步、跳跃、二段跳、空中冲刺、AC/前冲刺、前走、后退。
- 飞道 / 独立对象命中：当只有独立对象 hitbox 维持时，人物未可行动的持续帧计入 Recovery；人物的 Recovery 在可行动时结束，不跟随飞道的剩余存活时间。
- 启用某个移动动作显示后，该青色段会参与 Advantage 的首次可行动帧计算；关闭对应动作时不参与。

## 安装

1. 关闭游戏（`P4U2.exe`）。
2. 备份游戏目录中已有的 `d3d9.dll`（如果有）。
3. 将发布包里的 `d3d9.dll` 复制到 `P4U2.exe` 所在目录。
4. 启动游戏，进入练习或回放。帧表底框和四条基础标签会出现在画面左下方。

不要和 **P4U2 Improvement Mod**、旧的 `P4U2FrameMeter_v1.21.exe` 同时运行；它们会占用同一类显示层，容易出现两套重叠帧表。

## 操作

- `F2`：在练习 / 回放中打开或关闭菜单。
- `F3`：显示或隐藏帧表。F3 的隐藏状态不会保存。
- F2 首页三个类别：`移动`、`显示`、`语言`。
- 菜单支持鼠标点击、悬停、拖动；也支持方向键、Enter / 空格、Esc。
- 菜单位置会保存；F2 / Esc 关闭时的菜单页和光标位置不保存。

### 四类基础标签

| English | 简体中文 |
|---|---|
| Startup | 启动 |
| Active | 持续 |
| Recovery | 恢复 |
| Advantage | 帧差 |

默认语言为简体中文。语言切换立即生效，并写入 `p4fm.ini`。

## 设置文件

设置保存在 `P4U2.exe` 同目录的 `p4fm.ini`。首次修改设置或关闭 F2 菜单后生成。

保存内容：

- 显示语言
- 移动子页 8 个开关
- 分格、渐变
- 7 个颜色
- 菜单中心位置

设置修改会立即写入；F2 / Esc 关闭菜单时再保存一次。删除 `p4fm.ini` 可恢复全部默认设置。帧表显示状态（F3）不属于 F2 菜单设置，不会保存。

## 从源码构建

仓库只包含独立版所需的最小源码，不包含 Improvement Mod 本体。

环境要求：

- Windows 10/11 x64
- Visual Studio（带 Desktop development with C++ 工作负载）
- CMake 3.20 或更新

使用 Visual Studio 生成器：

```bat
cmake -S . -B build -A x64
cmake --build build --config Release --target p4fm_standalone
```

输出文件：

```text
build/standalone/Release/d3d9.dll
```

运行最小核心自检：

```bat
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

也可以直接运行 `build.bat` 只构建 DLL。GitHub Actions 工作流位于 `.github/workflows/build.yml`。

## 目录结构

```text
src/standalone/     Proxy、Host、F2 菜单和设置保存
src/core/           帧表、显示时间轴、内存布局、模式门控
src/win/            D3D9 Overlay、进程内存读取、日志
tests/              最小核心自检
release/            v1.19 发布包和 SHA256
```

## 兼容性

- 仅面向当前 Steam 版 P4U2（与 P4U2 Improvement Mod v26 使用的游戏版本数据一致）。
- 非该构建的版本会停止绘制，避免读错地址。
- 仅训练 / 回放模式显示帧表和 F2 菜单；在线和其他模式不显示。
- 对游戏内存只读，不写游戏内存。
- 支持窗口、无边框窗口、全屏；已在本机当前游戏版本的全屏和窗口模式下检查过显示。

## 已知限制

- 飞道 / Persona 的区分目前依据运行期的独立对象 hitbox，不是逐招式属性表的精确分类。招式属性数据仍有空白，后续需要继续补状态到属性的映射。
- 帧表中的 Advantage 是运行时首次可行动帧差，不是从招式表读取的固定数值。
- 独立版不包含 Improvement Mod 的联网、改色、训练写入、Dummy 控制、暂停/逐帧等功能。
- 只支持当前 Steam 构建；游戏更新后需要重新核对地址和布局。

## 许可与致谢

本仓库代码按 MIT License 发布；完整许可见 [LICENSE](LICENSE)。

部分核心逻辑、帧表算法、游戏内存偏移来自 [P4U2 Improvement Mod](https://github.com/agoeater/P4U2-Improvement-Mod) v26（MIT），详见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

显示层配色与格子规则沿用本项目的早期外部 v1.21 帧表版本。开发过程中使用了 AI 辅助编写、整理代码和文档；详见 [DISCLAIMER_zh.txt](DISCLAIMER_zh.txt)。
