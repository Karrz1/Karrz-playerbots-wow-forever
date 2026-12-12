ForeverBots Panel — 自述
========================
版本 2.11.0 · WoW Forever / PlayerbotV2
作者：Tempritscher · Discord：https://discord.gg/QJBM6tR3E4

功能简介
--------
ForeverBots Panel 为 PlayerbotV2 队伍提供完整控制面板和迷你栏，包括队伍指令、单个机器人控制、团队战术与标记、
任务进度、机器人装备与背包、已保存的机器人及小号。它使用服务器原有的 ForeverBots 指令，不会替代服务器模块。

FOREVERBOTS REMOTE（2.11.0 新增）
---------------------------------
服务器运行 ForeverBots Remote 时，机器人窗口新增“物品栏”标签页，侧栏新增三个区域：装备（你的所有机器人，包括小号，显示
装等、耐久度和背包）、专业（配方、机器人现在能制作什么、谁有材料、制作订单）和营地（营地设施、补给和冒险准备）。每个操
作都由服务器检查；没有 Remote 时，面板会提示该功能已关闭。

安装
----
1. 将整个 ForeverBotsPanel 文件夹复制到：
   <WoW目录>\_forever_\Interface\AddOns\ForeverBotsPanel
2. 删除旧的 FBPanelEN / FBPanel 文件夹，避免斜杠命令冲突。
3. 重启游戏或输入 /reload。如果提示插件版本过旧，请勾选“加载过期插件”。
4. 输入 /fbp 打开面板。服务器必须运行 PlayerbotV2；建议同时安装 ForeverBots。

语言
----
支持英语（美式/英式）、德语、西班牙语（西班牙/墨西哥）、法语、意大利语、韩语、巴西葡萄牙语、俄语、简体中文和繁体中文。
在选项 → AddOns → ForeverBots Panel 中选择语言，或输入 /fbp lang <代码>（en、gb、de、es、mx、fr、it、br、ru、ko、cn、tw）。
界面文字和说明会翻译；follow、pull、sell junk 等服务器指令保持 PlayerbotV2 要求的原始命令词。

快速开始
--------
Orders 控制整个队伍。Bot 会向当前选中的机器人发送密语指令。Team 提供队伍工具并打开详细机器人窗口。迷你栏有五个分类和最多
十二个收藏指令；右键点击指令即可固定。机器人窗口可查看装备、任务、队伍任务进度和账号小号。

各标签页、按钮、设置和聊天命令的详细说明见 GUIDE-ZH-CN.txt。设置可从选项 → AddOns → ForeverBots Panel 或小地图按钮打开。

版权与许可：源自 ForeverBots 的组件继续遵循 GPL-2.0。组件作者信息见指南和源文件头部注释。
