# EntryNav2Info

[English](README.md) | **中文**

![EntryNav2Info 中文界面](docs/screenshots/entrynav2info-zh.png)

EntryNav2Info 给 BMW EntryNav2 / EntryEvo（iDrive ID5）车机增加一个全屏车辆信息中心。它由两部分组成：一个订阅车机 CDS 信号的小型 HMI 插件，以及一个独立的 Wayland HUD，按 EVA 橙红风格渲染单页 1280×480 界面。

上图使用演示数据，不是实车实时数据。

> **命名说明：** 对外项目名为 EntryNav2Info。为了兼容已安装版本，车机内部插件标识、安装路径和 HMI 菜单名仍保留 `En2Info`、`/opt/en2info` 和 `EN2 INFO`。

## 功能

- 1280×480 单页全屏布局，不分页、不切换。
- 水温 / 机油温度、G 值雷达、车速和挡位、油门 / 刹车 / 方向盘、功率和扭矩、带换挡区和红线区的转速条。
- 多项数值的“启动以来最高值”记录。
- 中文 / 英文两套 HUD 界面；每个安装包都同时包含两种语言，默认语言由 `/opt/en2info/lang` 选择。
- 数据直接来自车机原生 CDS 信号，不需要 OBD 适配器。
- 不修改原厂 HMI 二进制、车辆设码或 CarPlay 文件。
- HUD 使用独立的 Wayland 全屏 surface，退出时会干净地摘除，恢复原来的 iDrive / CarPlay 画面。

## 环境要求

- BMW EntryNav2 / EntryEvo 车机，且具有 iDrive ID5 使用的 Wayland + IVI LayerManager 栈。
- 车机 root SSH 权限。**本项目不提供任何提权或开启 SSH 的方法。**
- 1280×480 屏幕（测试车配置）。
- 安装脚本需要临时将 `/` 重新挂载为读写，复制完成后会恢复只读。

测试环境：2017 F33 425i，EntryNav2，iDrive `EntryEvo_ID5_2211_Release`，1280×480。

## 安装包

| 安装包 | HUD 默认语言 |
|---|---|
| [EntryNav2Info-car-zh.tar.gz](release/EntryNav2Info-car-zh.tar.gz) | 中文 |
| [EntryNav2Info-car-en.tar.gz](release/EntryNav2Info-car-en.tar.gz) | 英文 |

两个包都包含中英文背景和字体。唯一的界面区别是 `/opt/en2info/lang` 中的默认语言。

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

### 退出 HUD

按 iDrive 的 BACK 键。离开 `EN2 INFO` 状态后，HUD 会自动停止，正常使用不需要再单独按 Stop。
菜单里的 `Stop Info HUD` 只是备用入口；HUD 全屏覆盖菜单时，这个按钮通常无法点到。

### 切换语言

修改 `/opt/en2info/lang`（`zh` 或 `en`），然后重启 HUD（或重启车机）即可。两份背景都已经包含，不需要再复制文件。也可以手动指定：

```sh
/opt/en2info/en2-hud --lang en
```

### 卸载

```sh
cd /tmp/EntryNav2Info-car-zh
sh uninstall.sh
```

然后重启车机。卸载脚本会删除 `/opt/hmi/data/ro/Plugins/En2Info` 和 `/opt/en2info`。

## 测试状态

![测试车实拍（中文界面、CarPlay 连接中）](docs/screenshots/entrynav2info-real-car.jpg)

实车测试：连接 CarPlay 的情况下，HUD 用实时 CDS 数据显示。

已在测试车上验证：

- iDrive 媒体菜单中出现 `EN2 INFO` 菜单行及 `Start Info HUD` / `Stop Info HUD` 按钮；Start 可以打开 HUD。
- 按 iDrive BACK 返回桌面后，HUD 消失。
- CarPlay 连接状态下，HUD 显示正常；CarPlay 导航和音乐声音继续正常工作，未改动 CarPlay 文件或设置。
- 重启 HMI 后 EntryNav2Info 插件自动加载，订阅 CDS 属性，并写入 `/tmp/en2info.state`。
- 通过 SSH 手动启动 HUD 时，全屏层显示实时数据；退出后该层的 render order 恢复原状。

仍需确认：

- 英文界面在主机（PC）上完成渲染检查；车上目前只显示过中文界面。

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

- **插件**：C++98，链接车机已有的 BMW framework 库。订阅 17 个 CDS 属性，把带版本号的 `En2State` 结构写入 `/tmp/en2info.state`，并用奇偶序号发布，读取端可据此获得一致快照。
- **HUD**：一个小型 C 程序，读取状态文件、绘制 1280×480 ARGB8888 帧，并直接实现 Wayland 线协议（不依赖 `libwayland`）。它创建 IVI surface，再通过 `LayerManagerControl` 放到 layer `0x80000000`，退出时将自己从 render order 移除并隐藏 surface。
- **渲染**：FreeType 文字、Python/Pillow 生成的静态背景，以及 HUD 实际用到的中文字符子集字体。
- **界面**：单页，HUD 运行时约 5 帧/秒刷新。

### CDS 属性

`engine.RPMSpeed`、`engine.torque`、`engine.temperature`、`driving.acceleratorPedal`、`driving.gear`、`driving.speedActual`、`driving.speedDisplayed`、`driving.acceleration`、`driving.brakeContact`、`driving.steeringWheel`、`driving.DSCActive`、`controls.startStopStatus`、`driving.keyPosition`、`vehicle.time`、`engine.status`、`driving.shiftIndicator`、`hmi.graphicalContext`。

插件同时读取 `hmi.graphicalContext`，当 HMI 离开 `EN2 INFO` 状态时可以自动停止 HUD。

## 仓库结构

```text
plugin/              HMI 插件源码、描述文件、manifest、文本/图片库和预编译 libEn2Info.so
hud/                 HUD 源码和 ARMv7 预编译 en2-hud
assets/hud/          中英文背景与字体
docs/screenshots/    用演示数据生成的界面预览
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
./en2-hud-host --demo --lang zh --assets ../assets/hud --dump /tmp/zh.bgra
```

HUD 默认读取 `/tmp/en2info.state`；`--lang zh|en` 或 `/opt/en2info/lang` 选择语言。插件构建会调用 Python/Pillow 重新生成文本库和图片库；生成图标时需要构建机器上有 DejaVu Sans Condensed Bold。

## 声明

- 这是一个非官方社区项目，与 BMW AG 无关联，也未获其认可或支持。
- 修改车机可能影响保修，使用风险自负；安装前请确保有可用的 SSH 恢复手段。
- 仓库不包含 BMW 库、车辆固件或任何登录凭据。
- 字体保留各自许可证：见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) 和 `assets/licenses/`。

## 许可证

原 EntryNav2Info 代码采用 MIT 许可证，见 [LICENSE](LICENSE)。
字体保留各自的许可证（见上）。
