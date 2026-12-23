# EntryNav2Info

[English](README.md) | **中文**

| EVA 橙红 | 战机荧光绿 |
|---|---|
| ![EntryNav2Info 橙红界面](docs/screenshots/entrynav2info-zh.png) | ![EntryNav2Info 战机荧光绿界面](docs/screenshots/entrynav2info-zh-green.png) |

EntryNav2Info 给 BMW EntryNav2 / EntryEvo（iDrive ID5）车机增加一个全屏车辆信息中心。它由两部分组成：一个订阅车机 CDS 信号的小型 HMI 插件，以及一个独立的 Wayland HUD，渲染单页 1280×480 界面。界面包含 EVA 橙红和战机荧光绿两套配色。

本文中的界面预览使用演示数据，不是实车实时数据。

> **命名说明：** 对外项目名为 EntryNav2Info。为了简写，车机内部使用 `En2Info`、`/opt/en2info` 和 `EN2 INFO` 等内部标识。

HUD 打开时调节音量，会在 HUD 内绘制当前主题颜色的音量条，HUD 保持不透明：

![HUD 橙红与荧光绿主题的音量条](docs/screenshots/entrynav2info-volume-bar.png)

## 功能

- 1280×480 单页全屏布局，不分页、不切换。
- 水温 / 机油温度、G 值雷达、车速和挡位、油门 / 刹车 / 方向盘、功率和扭矩、带换挡区和红线区的转速条。
- 多项数值的峰值记录，由 HMI 插件在整个点火周期持续累计；HUD 关闭期间也继续记录。
- HUD 打开时，根据车机 AudioMaster 的音量数据绘制当前主题颜色的音量条；HUD 保持不透明，不露出任何 iDrive 界面。
- 两套 HUD 主题：EVA 橙红、战机荧光绿。
- 中文 / 英文两套 HUD 界面；每个安装包都同时包含两种语言和两套主题。
- 主题和语言通过 iDrive 的 OPTION 菜单中的 `HUD settings` 切换；选择会保存在 `/var/local/data/EntryNav2Info/settings.txt`。
- 数据直接来自车机原生 CDS 信号，不需要 OBD 适配器。
- 不修改原厂 HMI 二进制、车辆设码或 CarPlay 文件。
- HUD 使用独立的 Wayland 全屏 surface，退出时会干净地摘除，恢复原来的 iDrive / CarPlay 画面。

## 环境要求

- BMW EntryNav2 / EntryEvo 车机，且具有 iDrive ID5 使用的 Wayland + IVI LayerManager 栈。
- 车机 root SSH 权限。**本项目不提供任何提权或开启 SSH 的方法。**
- 1280×480 屏幕（测试车配置）。
- 安装脚本需要临时将 `/` 重新挂载为读写，复制完成后会恢复只读。
- OPTION 按键读取和 AudioMaster 音量状态监听从车机已有的 `libvmostclient.so.1` / `vmostd`（运行时加载，项目不包含这些库）。

测试环境：2017 F33 425i，EntryNav2，iDrive `EntryEvo_ID5_2211_Release`，1280×480。

## 安装包

| 安装包 | HUD 默认语言 |
|---|---|
| [EntryNav2Info-car-zh.tar.gz](release/EntryNav2Info-car-zh.tar.gz) | 中文 |
| [EntryNav2Info-car-en.tar.gz](release/EntryNav2Info-car-en.tar.gz) | 英文 |

两个包都包含中英文、两套主题、背景和字体。唯一区别是 `/opt/en2info/lang` 中的初始默认语言；初始主题为 EVA 橙红。

## 安装

1. 把安装包复制到车机（例如 `/tmp`）：

   ```sh
   scp EntryNav2Info-car-zh.tar.gz root@<车机地址>:/tmp/
   ```

2. 以 root 登录车机并执行安装脚本：

   ```sh
   cd /tmp
   tar -xzf EntryNav2Info-car-zh.tar.gz
   cd EntryNav2Info-car-zh
   sh install.sh
   ```

3. 重启车机。

4. 在 iDrive 的媒体菜单里打开 `EN2 INFO`，选择 `Start Info HUD`。

HMI 菜单文字保持英文，因为 HMI 文本库只支持 ASCII；信息页面本身支持中英文。

### 主题和语言（OPTION）

HUD 运行中按 iDrive 控制器的 OPTION 键。HUD 会自动退出，让原生的 iDrive OPTION 菜单显示出来。
进入 `HUD settings`：

- `Theme: ...` 在 EVA 橙红和战机荧光绿之间切换。
- `Language: ...` 在中文和英文之间切换。

按 BACK 回到 `EN2 INFO`，再按一次 `Start Info HUD` 就会使用新设置。HMI 的设置页和菜单文字是英文
（文本库只支持 ASCII），HUD 页面本身会切换语言。

如果按 OPTION 后没有出现菜单，可以先用 BACK 退出 HUD，重新打开 `EN2 INFO`，在按 Start 之前按
OPTION 进入 `HUD settings`。

### 退出 HUD

按 iDrive 的 BACK 键。离开 `EN2 INFO` 状态后，HUD 会自动停止，正常使用不需要再单独按 Stop。
菜单里的 `Stop Info HUD` 只是备用入口；HUD 全屏覆盖菜单时，这个按钮通常无法点到。

### 设置文件和手动覆盖

`/opt/en2info/lang` 只作为初始语言。运行时的主题和语言保存在可写文件
`/var/local/data/EntryNav2Info/settings.txt`：

```text
theme=orange
lang=zh
```

HUD 启动时读取这个文件。手动测试时也可以用命令行覆盖：

```sh
/opt/en2info/en2-hud --theme green --lang en
```

`--no-vmost` 可以禁用 OPTION 按键和音量状态监听，便于离线测试。

### 卸载

```sh
cd /tmp/EntryNav2Info-car-zh
sh uninstall.sh
```

然后重启车机。卸载脚本会删除 `/opt/hmi/data/ro/Plugins/En2Info` 和 `/opt/en2info`。

## 测试状态

![测试车实拍（中文界面、CarPlay 连接中）](docs/screenshots/entrynav2info-real-car.jpg)

实车测试：连接 CarPlay 的情况下，HUD 用实时 CDS 数据显示。

已在测试车上验证（含 2026-12-18、2026-12-23 测试）：

- iDrive 媒体菜单中出现 `EN2 INFO` 菜单行及 `Start Info HUD` / `Stop Info HUD` 按钮；Start 可以打开 HUD。
- 按 iDrive BACK 返回桌面后，HUD 消失。
- CarPlay 连接状态下，HUD 显示正常；CarPlay 导航和音乐声音继续正常工作，未改动 CarPlay 文件或设置。
- 重启 HMI 后 EntryNav2Info 插件自动加载，订阅 CDS 属性，写入 `/tmp/en2info.state`，并在 HUD 未运行时继续填充 v3 点火周期峰值字段。
- 通过 SSH 手动启动 HUD 时，全屏层显示实时数据；退出后该层的 render order 恢复原状。
- OPTION → `HUD settings` 流程正常：主题按 橙红 → 荧光绿 → 橙红 切换，语言按 中文 → 英文 → 中文 切换；每次选择都写入 `/var/local/data/EntryNav2Info/settings.txt`，重新启动 HUD 后使用新设置。
- 发动车辆后，HUD 继续显示实时 CDS 数据（发动机运行、转速、扭矩、温度）。
- 自绘音量条能读取 AudioMaster 音量状态并在车上确认可用；HUD 保持不透明，不露出 iDrive 界面。

仍需复核：

- 安装 v3 后还没有重新完整验证 HUD 关闭/重开及下一次点火的重置。

## 架构

```text
CDS 信号
    │
    ▼
EntryNav2Info HMI 插件（libEn2Info.so）
    │  mmap 友好的二进制状态
    ▼
/tmp/en2info.state
    │
    ▼
en2-hud  ──  wl_compositor + wl_shm + ivi_application
              └─ LayerManager 全屏层 0x80000000
```

- **插件**：C++98，链接车机已有的 BMW framework 库。订阅 17 个 CDS 属性，把带版本号的 `En2State` 结构写入 `/tmp/en2info.state`，并用奇偶序号发布，读取端可据此获得一致快照。插件同时保存当前点火周期的峰值（点火关闭→开启时重置），因此 HUD 关闭再打开也不会丢失记录。
- **HUD**：一个小型 C 程序，读取状态文件、绘制 1280×480 ARGB8888 帧，并直接实现 Wayland 线协议（不依赖 `libwayland`）。它创建 IVI surface，再通过 `LayerManagerControl` 放到 layer `0x80000000`，退出时将自己从 render order 移除并隐藏 surface。本版 HUD 与插件使用状态格式版本 3。
- **OPTION 和音量输入**：HUD 只读加载车机的 `libvmostclient.so.1`，监听 OPTION 按键副本（按下后 HUD 退出，以便显示原生 iDrive 菜单），并通过只读 Get 监听 AudioMaster 的 `VisibleVolumeIndicator`（FBlock `0x20`、实例 `0`、功能 `0xC08`）。音量变化时，在不透明的 HUD 上叠加绘制当前主题颜色的临时音量条，不露出 HMI 界面。
- **设置**：插件的 OPTION 设置页把 `theme=` 和 `lang=` 写入 `/var/local/data/EntryNav2Info/settings.txt`；HUD 启动时读取它们，选择对应的背景和调色板。
- **渲染**：FreeType 文字、Python/Pillow 生成的两套主题 × 两种语言静态背景，以及 HUD 实际用到的中文字符子集字体。
- **界面**：单页，HUD 运行时约 5 帧/秒刷新。

### CDS 属性

`engine.RPMSpeed`、`engine.torque`、`engine.temperature`、`driving.acceleratorPedal`、`driving.gear`、`driving.speedActual`、`driving.speedDisplayed`、`driving.acceleration`、`driving.brakeContact`、`driving.steeringWheel`、`driving.DSCActive`、`controls.startStopStatus`、`driving.keyPosition`、`vehicle.time`、`engine.status`、`driving.shiftIndicator`、`hmi.graphicalContext`。

插件同时读取 `hmi.graphicalContext`，当 HMI 离开 `EN2 INFO` 状态时可以自动停止 HUD。

## 仓库结构

```text
plugin/              HMI 插件源码、描述文件、manifest、文本/图片库和预编译 libEn2Info.so
hud/                 HUD 源码（含只读 vMOST OPTION 监听）和 ARMv7 预编译 en2-hud
assets/hud/          橙红/荧光绿 × 中/英文背景与字体
docs/screenshots/    两套主题的演示预览图
package/             安装/卸载脚本和各安装包说明
release/             可直接安装的 tar.gz 包
```

安装包是自包含的。源码目录中也保留了预编译的 ARM 二进制，便于检查或直接使用。

## 从源码构建

推荐直接使用 release 里的安装包。交叉编译需要以下**不在仓库中**的文件：

- 旧的 ARMhf sysroot（Ubuntu 12.04 / eglibc 2.15，带 libstdc++ 4.6 头文件和库）；
- 从自己的车机拷贝的 `libAppFramework.A.so`、`libCoreFramework.A.so`；
- 旧版 FreeType 2.4 头文件，以及链接用的车机 `libfreetype.so.6`、`libz.so.1`；
- BMW 插件 ABI 声明已包含在 `plugin/bmw_framework.hpp`。

脚本使用的环境变量：`SYS`、`CAR`，以及 HUD 的 `FTINC`。只在本机离线渲染 HUD 时：

```sh
cd hud
HOST=1 ./build.sh
./en2-hud-host --demo --theme green --lang zh --assets ../assets/hud --dump /tmp/zh.bgra
```

HUD 默认读取 `/tmp/en2info.state`；外观由 `/var/local/data/EntryNav2Info/settings.txt` 决定，`--theme orange|green` 和 `--lang zh|en` 可以覆盖。插件构建会调用 Python/Pillow 重新生成文本库和图片库；生成图标时需要构建机器上有 DejaVu Sans Condensed Bold。

## 声明

- 这是一个非官方社区项目，与 BMW AG 无关联，也未获其认可或支持。
- 修改车机可能影响保修，使用风险自负；安装前请确保有可用的 SSH 恢复手段。
- 仓库不包含 BMW 库、车辆固件或任何登录凭据。
- 字体保留各自许可证：见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) 和 `assets/licenses/`。

## 许可证

原 EntryNav2Info 代码采用 MIT 许可证，见 [LICENSE](LICENSE)。
字体保留各自的许可证（见上）。
