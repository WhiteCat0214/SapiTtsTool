## SAPI 虛擬麥克風語音輸出工具

一個 Windows 小工具：把你輸入的文字用 **SAPI 語音**朗讀出來，並送到 **VB-CABLE 虛擬音效線**，讓 Discord、遊戲語音等程式把它當成「麥克風」聽到。需要時也能同時從自己的喇叭或耳機聽到（本地監聽）。

```
輸入文字 ──► SAPI 發音人 ──► CABLE Input ══(VB-CABLE)══► CABLE Output ──► Discord 等程式的「麥克風」
                   │
                   └──► （選用）本地喇叭／耳機監聽
```

## 程式截圖
<img width="610" height="806" alt="SAPI虛擬麥克風語音輸出工具" src="https://github.com/user-attachments/assets/4b31fae9-3da3-4ed4-98c6-ec3c4994426c" />

## 功能

- **目標輸出裝置選擇**：預設只列出虛擬麥克風（如 CABLE Input），取消勾選「僅顯示虛擬麥克風」可列出所有播放裝置。
- **同時本地監聽**：可同時把聲音送到指定的喇叭或耳機（只列實體喇叭／耳機）。
- **預覽聲音**：只播放到本地喇叭，不會送到虛擬麥克風；預覽時會反白目前正在朗讀的字詞。
- **正式發話**：朗讀時會反白目前讀到的字詞，可隨時停止。
- **SAPI 發音人**、**語速**（-10 ~ 10）、**音量**（0 ~ 200）調整；音量超過 100 時為軟體放大。
- **虛擬麥克風音量與靜音**：直接控制 CABLE Output 的音量與靜音，效果等同 Windows「錄製 → CABLE Output → 內容 → 等級」，並有**即時音量橫條**顯示該麥克風目前收到的訊號。
- **啟用裝置**：虛擬裝置被停用時，可直接在程式內啟用（只允許操作虛擬裝置，不會動到實體音效卡）。
- **裝置異動自動偵測**：裝置新增、移除、停用或預設裝置改變時，清單會自動重新整理。
- **快速語音**：預設 10 組文字（按鈕名稱可自訂），用快捷鍵（預設 `Ctrl`+`Alt`+`1` ~ `0`）或按鈕直接朗讀，不用動輸入框。
- 支援高 DPI 縮放。

### 快捷鍵

| 按鍵 | 功能 |
| --- | --- |
| `Enter` | 開始發話／停止 |
| `Shift` + `Enter` | 在輸入框換行 |
| `Ctrl` + `A` | 全選輸入框的文字 |
| `Ctrl` + `Q` | 清除文字（發話或預覽中會先停止） |

### 快速語音

主視窗下方的「快速語音」有 10 個按鈕，對應數字鍵 `1` ~ `9`、`0`（第 10 組）。按「**編輯…**」可以設定每一組的**按鈕名稱**（最多 8 字；按鈕上固定顯示「編號 名稱」，放不下時只顯示前面的文字，滑鼠停在按鈕上可看完整名稱；編號為 1 ~ 10，名稱空白時只顯示編號，或依「自動名稱」選項（預設勾選）顯示朗讀內容開頭）與**朗讀內容**，並在每一列右邊用「**預覽聲音**」先試聽（只播放到本地喇叭）。

- **快捷鍵**：預設 `Ctrl`+`Alt`+數字鍵，可改成 `Ctrl`+`Shift`、`Ctrl`、`Alt`、`Alt`+`Shift`。
- **快捷鍵偵測**：用系統的低階鍵盤掛鉤偵測，程式在背景或遊戲中也能觸發。編輯視窗的「**攔截快捷鍵**」（預設不勾選）未勾選時，按鍵仍會傳給遊戲或其他程式；勾選則由本程式吃掉這組按鍵。內容空白的組別不會觸發。
- **遊戲中沒反應？** 如果遊戲以系統管理員身分執行，本程式也要以系統管理員身分執行，否則收不到按鍵；少數遊戲的防作弊機制可能會封鎖鍵盤掛鉤，這時請改用按鈕。
- **按鈕狀態**：未設定內容的按鈕會反灰；正在朗讀的按鈕會顯示藍色邊框，朗讀完畢或停止後恢復。
- **朗讀方式**：使用目前選好的輸出裝置、本地監聽、發音人、語速與音量；不會動到輸入框的文字，也不會反白字詞。朗讀途中按**同一組**會停止，按**另一組**會中斷並改念新的。
- **設定檔**：儲存在 exe 旁邊的 `SapiTtsTool.ini`（UTF-8，可用記事本編輯）。如果 exe 放在需要系統管理員權限的資料夾，將無法儲存。

### 浮動面板

<img width="476" height="104" alt="SAPI虛擬麥克風語音輸出工具_ 浮動面板" src="https://github.com/user-attachments/assets/13313f8f-f920-4a7b-a1ed-28600ccb78a8" />

按「**浮動面板**」可開啟置頂的快速語音按鈕列，點按鈕朗讀、再點一次停止，且不會搶走遊戲或其他程式的焦點。

- 快捷鍵組合 + `` ` `` 開關浮動面板（例如 `Ctrl`+`Alt`+`` ` ``）。組合跟著快速語音的設定，按鍵可在編輯視窗改選（符號鍵、字母、F1～F12、Insert／Delete／Home／End／Page Up／Page Down、方向鍵、數字鍵台）。
- 拖曳面板外緣或角落可等比例縮放（50% ~ 200%），`Ctrl`+滾輪每格 1%。
- 拖曳標題列或按鈕周圍的邊框移動位置，按 ✕ 關閉（標題隱藏時從右鍵選單關閉）。
- 按右鍵可選配色（深色／淺色）、版面（5 欄／2 欄／1 欄）、大小（固定選項與目前比例）、不透明度，以及「隱藏標題」「隱藏未設定的按鈕」「快速語音編輯...」。
- 點面板時遊戲仍收到點擊的話（例如新瑪奇），在右鍵選單勾選「滑鼠移入時取得焦點」（預設不勾）：游標在面板上時遊戲會暫時失去焦點，移開後還原。
- 設定與開關狀態存在 ini，下次啟動自動還原。
- 遊戲使用「獨占全螢幕」時面板無法蓋在上面，請改用「無邊框視窗」。

## 系統需求

- Windows 10 1607（含）以上
- [VB-CABLE Driver](https://vb-audio.com/Cable/)（虛擬音效線）
- 要自行編譯時：Visual Studio 2022 以上（含「使用 C++ 的桌面開發」工作負載）

## 下載

到 [Releases](https://github.com/WhiteCat0214/SapiTtsTool/releases) 下載最新的 `SapiTtsTool-vX.Y.Z-win-x64.zip`，解壓縮後直接執行 `SapiTtsTool.exe`（免安裝）。壓縮檔內含主程式與發音人擴充用的登錄檔：

| 檔案 | 說明 |
| --- | --- |
| `SapiTtsTool.exe` | 主程式 |
| `Unlock_TW_Voices.reg` | 解鎖台灣 OneCore 發音人（雅婷、志偉）為 SAPI 發音人 |
| `Unlock_TW_Voices_Remove.reg` | 移除上述項目（還原用） |

> 程式未經數位簽章，第一次執行時 Windows SmartScreen 可能出現警告，請選「其他資訊 → 仍要執行」。

## 自行建置

專案檔案：

| 檔案 | 說明 |
| --- | --- |
| `SapiTtsTool.cpp` | 主程式（單一原始碼檔） |
| `resource.rc` / `app.ico` | 圖示資源（`resource.res` 由 `build.bat` 建置時產生） |
| `build.bat` | 建置腳本（雙擊即可，自動載入 x64 環境） |
| `Unlock_TW_Voices.reg` | 解鎖台灣 OneCore 發音人的登錄檔（見下方「發音人擴充」） |
| `Unlock_TW_Voices_Remove.reg` | 上述登錄檔的還原檔 |

建置步驟：

1. 直接**雙擊 `build.bat`**。腳本會自動找到已安裝的 Visual Studio（Community／Professional／Enterprise／Build Tools），載入 **x64** C++ 環境後建置，不需要先開「Developer Command Prompt」。
   - 如果 `SapiTtsTool.exe` 正在執行，腳本會先把它關閉再建置。
2. 成功後會產生 `SapiTtsTool.exe`，並自動清除建置過程產生的 `.obj` 與 `.manifest` 暫存檔。執行檔是 64 位元、靜態連結 C++ 執行階段（`/MT`，不需要另外安裝 Visual C++ Redistributable），manifest 已內嵌在 exe 裡，單獨複製這個 exe 也能使用新式控制項外觀。
3. 執行後可在「工作管理員」確認位元數：程式名稱後面沒有「(32 位元)」就是 64 位元版。

> **注意位元數**：SAPI 發音人分 32 位元與 64 位元兩套註冊。本專案以 x64 建置，只看得到 64 位元的發音人。`.reg` 檔兩套都會註冊；使用 NaturalVoiceSAPIAdapter 時請安裝 64 位元版（建議兩個都裝）。

## 設定 VB-CABLE

1. 從 [VB-Audio 官網](https://vb-audio.com/Cable/)下載 **VB-CABLE Driver**，解壓縮後以**系統管理員身分**執行安裝程式（`VBCABLE_Setup_x64.exe`），安裝完成後**重新開機**。
2. 安裝後 Windows 的「聲音」設定會多出兩個裝置：
   - 播放：**CABLE Input (VB-Audio Virtual Cable)**
   - 錄製：**CABLE Output (VB-Audio Virtual Cable)**
3. 確認 **CABLE Output 沒有被靜音**：「聲音 → 錄製 → CABLE Output → 內容 → 等級」，音量不是 0、喇叭圖示不是靜音狀態。（程式內的「虛擬麥克風音量」也可以直接調整。）

## 使用方法

1. 開啟 `SapiTtsTool.exe`。
2. **目標輸出裝置**選擇 `CABLE Input (VB-Audio Virtual Cable)`。
   - 如果標示為 `[已停用]`，按「**啟用裝置**」。
   - 如果清單裡沒有任何虛擬裝置，請確認 VB-CABLE 是否已安裝並重新開機；也可以取消勾選「僅顯示虛擬麥克風」查看全部裝置。
3. （選用）勾選「**啟用本地監聽**」，選擇你自己的喇叭或耳機，就能同時聽到送出去的聲音。
4. 在 **SAPI 發音人**選擇發音人，並調整語速與音量。
5. 在 Discord（或其他程式）的語音設定中，把**輸入裝置**設成 **CABLE Output (VB-Audio Virtual Cable)**。
6. 在文字框輸入內容，按「**▶ 開始發話**」（或 `Enter`）。
   - 想先確認聲音與唸法，可按「**♪ 預覽聲音**」，只會從本地喇叭播放。
   - 「虛擬麥克風音量」下方的橫條會即時顯示該麥克風收到的訊號，朗讀時有亮起來就代表聲音確實送進虛擬麥克風。

### Discord 建議設定

- 輸入裝置：`CABLE Output (VB-Audio Virtual Cable)`。
- 輸入模式使用「語音活動」，並開啟「自動偵測輸入靈敏度」（或把手動門檻調低）。
- 如果聲音被切掉或變小，可以暫時關閉降噪（Krisp）、回音消除、自動增益再測試。
- 在 Windows 取消 CABLE Output 靜音、改格式或重新啟用裝置之後，**請完全結束 Discord（右下角系統匣按右鍵 → 結束）再重新開啟**，否則 Discord 可能還抓著舊的裝置狀態而收不到聲音。

## 發音人擴充

SAPI 預設的發音人不多，有兩種方式可以增加選擇。

### 方法一：用登錄檔解鎖 OneCore 發音人（Yating 雅婷／Zhiwei 志偉）

Windows 設定裡下載的「語音」屬於 OneCore 發音人，預設只有內建的朗讀程式等能使用，傳統 SAPI 5 程式看不到。附件 `Unlock_TW_Voices.reg` 會把下列兩個台灣中文發音人註冊成 SAPI 發音人：

| 發音人 | 性別 |
| --- | --- |
| Microsoft Yating - Chinese (Traditional, Taiwan)（雅婷） | 女 |
| Microsoft Zhiwei - Chinese (Traditional, Taiwan)（志偉） | 男 |

登錄檔同時寫入 64 位元（`HKLM\SOFTWARE\Microsoft\Speech\Voices\Tokens`）與 32 位元（`HKLM\SOFTWARE\WOW6432Node\Microsoft\Speech\Voices\Tokens`）兩個位置，所以 32/64 位元程式都能看到。

**步驟：**

1. 先安裝語音資料：到 Windows「設定 → 時間與語言 → 語音」，新增 **中文（繁體，台灣）** 的語音。
2. 確認資料夾裡有語音檔案：`C:\Windows\Speech_OneCore\Engines\TTS\zh-TW\`，其中應該有 `M1028Yating`、`M1028Zhiwei` 與 `MSTTSLoczhTW.dat`。登錄檔指向的就是這些檔案，沒有的話，對應的發音人無法朗讀。
3. 對 `Unlock_TW_Voices.reg` 按兩下，在 UAC 與登錄編輯程式的確認視窗按「是」（需要系統管理員權限）。
4. 重新開啟本程式，發音人清單就會出現 `Microsoft Yating - Chinese (Traditional, Taiwan)` 與 `Microsoft Zhiwei - Chinese (Traditional, Taiwan)`。

**如何還原：** 執行附件的 `Unlock_TW_Voices_Remove.reg`（同樣需要系統管理員權限），或在登錄編輯程式手動刪除下列四個機碼：

```reg
Windows Registry Editor Version 5.00

[-HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Speech\Voices\Tokens\MSTTS_V110_zhTW_YatingM]
[-HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Speech\Voices\Tokens\MSTTS_V110_zhTW_ZhiweiM]
[-HKEY_LOCAL_MACHINE\SOFTWARE\WOW6432Node\Microsoft\Speech\Voices\Tokens\MSTTS_V110_zhTW_YatingM]
[-HKEY_LOCAL_MACHINE\SOFTWARE\WOW6432Node\Microsoft\Speech\Voices\Tokens\MSTTS_V110_zhTW_ZhiweiM]
```

> ⚠️ 這是直接修改系統登錄檔的做法，不是 Microsoft 官方支援的用法。執行前建議先建立系統還原點或備份登錄檔；Windows 更新後也有可能失效。

### 方法二：用 NaturalVoiceSAPIAdapter 安裝線上自然語音

[NaturalVoiceSAPIAdapter](https://github.com/gexgd0419/NaturalVoiceSAPIAdapter) 是一個 SAPI 5 語音引擎，可以讓任何支援 SAPI 5 的程式使用 Azure 的自然／神經網路語音，包括：

- Windows 11 朗讀程式（Narrator）的自然語音
- Microsoft Edge「大聲朗讀」的線上自然語音
- Azure AI Speech 服務的線上自然語音（需要自己的訂閱金鑰）

**安裝步驟（摘自該專案說明）：**

1. 到 [Releases](https://github.com/gexgd0419/NaturalVoiceSAPIAdapter/releases) 下載 zip 檔。
2. 解壓縮到一個**固定**的資料夾。安裝後不要移動、改名或刪除這些檔案；要搬動或刪除請先解除安裝。
3. 執行 `Installer.exe`。
4. 在「Installation Status」區塊查看 32 位元與 64 位元版本的安裝狀態。32 位元版給 32 位元程式用、64 位元版給 64 位元程式用；在 64 位元系統上若要讓所有程式都能使用，兩個都要安裝。**請至少安裝與本程式位元數相同的那一個。**
5. 按 Install（需要系統管理員權限）。
6. 選擇要啟用的語音種類。預設會啟用本機的朗讀程式語音（若系統支援）與 Microsoft Edge 大聲朗讀的線上語音：
   - 線上語音需要網路連線，延遲較高、穩定度較低。
   - 為避免發音人清單過長，預設只會列出你偏好語言與英文（美國）的語音，可按「Change...」調整要包含哪些語言（請確保有包含**中文（台灣）**）。
   - Azure 語音需要訂閱金鑰與區域：按「Set Azure key」填入，金鑰可在 [Azure Portal](https://portal.azure.com/) 的語音服務資源 → **Resource Management → Keys and Endpoint** 取得。
7. 關閉安裝視窗讓設定生效。之後想改設定可以再開啟 Installer，不需重新安裝，也不需要系統管理員權限。
8. 重新開啟本程式，新的自然語音會出現在 **SAPI 發音人**清單中（名稱通常含有 `Online (Natural)` 字樣）。

**注意事項：**

- 作者說明這個引擎使用從系統檔案取出的金鑰，比較像「hack」而不是正式方案；Microsoft 尚未開放第三方使用這些語音，未來可能因為系統更新而失效。
- 在 Windows 11 上，**最新版**的朗讀程式自然語音已無法搭配此引擎使用；若想用本機的朗讀程式語音，建議改用該專案 wiki 提供的[最後可用版本](https://github.com/gexgd0419/NaturalVoiceSAPIAdapter/wiki/Narrator-natural-voice-download-links)。如果安裝後朗讀程式本身壞掉，可以先移除所有朗讀程式語音包作為暫時解法。
- 只想要線上語音時，不需要處理朗讀程式語音，直接用預設的 Edge 線上語音即可。
- 可以用該專案附的 `x86` / `x64` 資料夾裡的 `TtsApplication.exe` 先測試引擎是否正常。

## 疑難排解

**按發話後，Discord 完全沒聲音**

1. 先看 Windows「聲音 → 錄製」，朗讀時 **CABLE Output** 的音量條有沒有跳動，同時看本程式音量橫條有沒有亮：
   - 有跳動：程式到 VB-CABLE 這段正常，問題在接收端（Discord）。
   - 沒跳動：問題在程式到 CABLE 之間，繼續看下面幾項。
2. CABLE Output 是否被靜音，或音量為 0。
3. 完全結束 Discord 後重新開啟（見上方「Discord 建議設定」）。
4. 「設定 → 隱私權與安全性 → 麥克風」，確認「麥克風存取」與「讓傳統型應用程式存取您的麥克風」都已開啟（桌面程式被擋住時 Windows 音量條仍會跳動，但程式會收到靜音）。
5. 到 Windows「音量混合器／應用程式音量和裝置喜好設定」，確認 `SapiTtsTool.exe` 沒有被指定成其他輸出裝置（那會覆蓋程式自己選的裝置）。
6. 把 CABLE Input 與 CABLE Output 的格式設成一致（例如 2 聲道、16 位元、48000 Hz），並取消「允許應用程式獨佔控制此裝置」。
7. Discord 語音設定中，把「音訊子系統」在「標準」與「舊版」之間切換再測試。

**目標清單裡沒有 CABLE Input**

確認 VB-CABLE 已安裝並重新開機；到 Windows「聲音」檢查裝置是否存在或被停用。找不到虛擬裝置時，「僅顯示虛擬麥克風」勾選會讓清單退回列出全部裝置。

**本地聽得到，但別人聽不到（或相反）**

本程式把「送到虛擬麥克風」與「本地監聽」分成兩條獨立輸出，請分別檢查目標輸出裝置與本地監聽裝置的選擇；預覽聲音只走本地喇叭，不代表虛擬麥克風有收到。

**發音人清單沒有想要的語音**

確認是否已依照上面兩種方法安裝，並注意程式位元數與 SAPI 發音人的位元數要一致。

**音量橫條不動**

橫條代表一般應用程式實際收到的訊號：只有送到虛擬麥克風的那一路會讓它亮起（預覽不會）；靜音、音量為 0、被隱私權設定擋住、或裝置被移除時，橫條都會是空的。

**安裝 VB-CABLE 後，Realtek 音效裝置從裝置管理員消失（系統完全無聲）**

在安裝並使用 VB-CABLE 虛擬音效卡後，裝置管理員中的 `Realtek(R) Audio` 與底層的 `High Definition Audio 控制器` 偶發性消失（顯示為半透明的未連線狀態），導致系統完全無聲，通常需要完全斷電重開機才能恢復。

建議將音訊格式統一，並關閉獨占模式：

1. 按下 `Win + R`，輸入 `mmsys.cpl` 並按 Enter 開啟傳統音效設定面板。
2. 在「播放」分頁中，分別開啟 **`CABLE Input`** 與 **`Realtek 喇叭`** 的「內容」→「進階」分頁。
3. 將兩者的「預設格式」統一設定為 **`24 位元, 48000 Hz (錄音室品質)`**。
4. 在同一分頁下的「獨占模式」區塊，取消勾選 **「允許應用程式獨占這個裝置」** 並按確定。
5. 切換至「錄製」分頁，開啟 **`CABLE Output`** 的「內容」→「進階」分頁，同樣將格式設為 **`24 位元, 48000 Hz`** 並取消勾選獨占模式後儲存。

## 已知限制與說明

- 虛擬麥克風的即時音量橫條需要對 CABLE Output 開一條讀取串流，所以程式開著時，Windows 11 可能一直顯示「正在使用麥克風」的圖示。
- 音量超過 100 時，SAPI 本身無法再放大，程式改為先把整段語音合成完、軟體放大後再播放：開始發聲前需要等整段合成完成（線上語音會比較久），放大太多也可能造成失真。音量 100 以下不受影響，仍是邊合成邊播放。
- 「啟用裝置」使用未公開的 Windows 介面（`IPolicyConfig`），而且只會用在虛擬裝置上；程式不會停用任何裝置，也不會變更預設裝置或安裝／移除驅動程式。
- 音訊與 SAPI 呼叫都在主執行緒執行；當音訊驅動本身卡住時，視窗可能暫時沒有回應。

## 授權與相關連結

本專案以 [GNU General Public License v3.0](https://www.gnu.org/licenses/gpl-3.0.html)（GPL-3.0）授權釋出，完整條款請見專案內的 `LICENSE` 檔案。

- [SapiTtsTool](https://github.com/WhiteCat0214/SapiTtsTool) (本專案)
- [VB-CABLE Driver（VB-Audio）](https://vb-audio.com/Cable/)
- [NaturalVoiceSAPIAdapter](https://github.com/gexgd0419/NaturalVoiceSAPIAdapter)（MIT License）
