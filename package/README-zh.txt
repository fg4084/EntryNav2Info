EntryNav2Info 车机安装包（默认中文界面）
========================================
适用：BMW EntryNav2 / EntryEvo（iDrive ID5，1280×480）
内容：EntryNav2Info HMI 插件 + 全屏 HUD + EVA 橙红 / 战机荧光绿两套主题 +
中英文字体/背景 + 许可证

安装（需要车机 root SSH）：
1. 把整个目录传到车机，例如 /tmp/EntryNav2Info-car-zh。
2. 以 root 登录车机，进入目录：
     cd /tmp/EntryNav2Info-car-zh
     sh install.sh
3. 重启车机（HMI）。
4. 在 iDrive 的媒体菜单中找到 EN2 INFO，进入后选择 Start Info HUD。

说明：
- HMI 菜单文字保持英文（HMI 文本库只支持 ASCII）；HUD 页面默认中文。
- 安装脚本会临时把根分区挂为读写，复制完再恢复只读。
- 没有修改原厂 HMI 二进制、车辆设码或 CarPlay 文件。
- HMI 插件会在整个点火周期持续保存峰值记录，HUD 关闭期间也继续记录；
  下一个点火周期开始时重置。
- HUD 打开时，按音量键或音频旋钮会让 HUD 临时变暗约 2.5 秒（透明度设置不可用
  时会临时隐藏 HUD），露出下方的原厂 iDrive 音量条；不绘制自定义音量条。
- 中英文界面都已包含。/opt/en2info/lang（zh 或 en）是初始默认值，运行时选择
  保存在 settings.txt。也可手动启动测试：/opt/en2info/en2-hud --lang en
- 为了简写，车机内菜单入口和内部路径使用 EN2 INFO / /opt/en2info。

主题和语言（OPTION）：
HUD 运行时按 iDrive 控制器的 OPTION 键。HUD 会退出，以便使用原生的 OPTION
菜单。进入 "HUD settings"：
  - Theme：在 EVA 橙红 / 战机荧光绿之间切换
  - Language：在中文 / 英文之间切换
按 BACK 回到 EN2 INFO，再按 Start Info HUD。设置保存在
/var/local/data/EntryNav2Info/settings.txt。HMI 设置页文字是英文（文本库只支持
ASCII）；HUD 页面会切换语言。
如果按 OPTION 后没有出现菜单，可先用 BACK 退出 HUD，重新打开 EN2 INFO，
在按 Start Info HUD 之前按 OPTION 进入 HUD settings。

卸载：
  cd /tmp/EntryNav2Info-car-zh
  sh uninstall.sh
然后重启车机。

更完整的说明、原理和已知限制见 GitHub 仓库 README。

许可证：原 EntryNav2Info 代码采用 MIT 许可证（见 LICENSE）；字体保留各自许可证（见 licenses/）。
