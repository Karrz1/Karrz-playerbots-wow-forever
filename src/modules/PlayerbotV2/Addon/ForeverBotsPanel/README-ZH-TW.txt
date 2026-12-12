ForeverBots Panel — 說明
========================
版本 2.11.0 · WoW Forever / PlayerbotV2
作者：Tempritscher · Discord：https://discord.gg/QJBM6tR3E4

功能簡介
--------
ForeverBots Panel 為 PlayerbotV2 隊伍提供完整控制面板與迷你列，包含隊伍指令、個別機器人控制、團隊戰術與標記、
任務進度、機器人裝備與背包、已儲存的機器人及分身。它使用伺服器原有的 ForeverBots 指令，不會取代伺服器模組。

FOREVERBOTS REMOTE（2.11.0 新增）
---------------------------------
伺服器執行 ForeverBots Remote 時，機器人視窗新增「物品欄」分頁，側欄新增三個區域：裝備（你的所有機器人，包括分身，顯示
裝等、耐久度和背包）、專業（配方、機器人現在能製作什麼、誰有材料、製作訂單）和營地（營地設施、補給和冒險準備）。每個操
作都由伺服器檢查；沒有 Remote 時，面板會提示該功能已關閉。

安裝
----
1. 將整個 ForeverBotsPanel 資料夾複製到：
   <WoW資料夾>\_forever_\Interface\AddOns\ForeverBotsPanel
2. 刪除舊的 FBPanelEN / FBPanel 資料夾，避免斜線指令衝突。
3. 重新啟動遊戲或輸入 /reload。若提示插件版本過舊，請勾選「載入過期插件」。
4. 輸入 /fbp 開啟面板。伺服器必須執行 PlayerbotV2；建議同時安裝 ForeverBots。

語言
----
支援英文（美式/英式）、德文、西班牙文（西班牙/墨西哥）、法文、義大利文、韓文、巴西葡萄牙文、俄文、簡體中文與繁體中文。
在選項 → AddOns → ForeverBots Panel 選擇語言，或輸入 /fbp lang <代碼>（en、gb、de、es、mx、fr、it、br、ru、ko、cn、tw）。
介面文字與說明會翻譯；follow、pull、sell junk 等伺服器指令維持 PlayerbotV2 要求的原始命令詞。

快速開始
--------
Orders 控制整個隊伍。Bot 會向目前選取的機器人傳送密語指令。Team 提供隊伍工具並開啟詳細機器人視窗。迷你列有五個分類和最多
十二個收藏指令；按右鍵即可固定。機器人視窗可查看裝備、任務、隊伍任務進度與帳號分身。

各分頁、按鈕、設定與聊天指令的詳細說明請參閱 GUIDE-ZH-TW.txt。設定可從選項 → AddOns → ForeverBots Panel 或小地圖按鈕開啟。

版權與授權：源自 ForeverBots 的元件仍遵循 GPL-2.0。元件作者資訊請見指南與原始碼檔頭註解。
