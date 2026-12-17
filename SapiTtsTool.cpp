#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

#include <windows.h>
#include <windowsx.h>
#include <cmath>
#include <commctrl.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <sapi.h>
#include <math.h>
#include <stdlib.h>
#include <string>
#include <vector>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "sapi.lib")

// ============================================================================
// Windows 未公開 IPolicyConfig 介面定義 (用於程式化啟用/停用音效裝置)
// ============================================================================
interface DECLSPEC_UUID("f8679f50-850a-41cf-9c72-430f290290c8") IPolicyConfig;
class DECLSPEC_UUID("870af99c-171d-4f9e-af0d-e63df40c2bc9") CPolicyConfigClient;

interface IPolicyConfig : public IUnknown {
public:
    virtual HRESULT GetMixFormat(PCWSTR, WAVEFORMATEX**) = 0;
    virtual HRESULT GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX**) = 0;
    virtual HRESULT ResetDeviceFormat(PCWSTR) = 0;
    virtual HRESULT SetDeviceFormat(PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
    virtual HRESULT GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
    virtual HRESULT SetProcessingPeriod(PCWSTR, PINT64) = 0;
    virtual HRESULT GetShareMode(PCWSTR, struct DeviceShareMode*) = 0;
    virtual HRESULT SetShareMode(PCWSTR, struct DeviceShareMode*) = 0;
    virtual HRESULT GetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT SetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT SetDefaultEndpoint(PCWSTR wszDeviceId, ERole eRole) = 0;
    virtual HRESULT SetEndpointVisibility(PCWSTR wszDeviceId, INT bVisible) = 0;
};

// ============================================================================
// 純 COM 實作 SAPI 輔助函式 (不依賴 sphelper.h / atlbase.h)
// ============================================================================
HRESULT MySpEnumTokens(const WCHAR* pszCategoryId, IEnumSpObjectTokens** ppEnum) {
    ISpObjectTokenCategory* pCategory = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_SpObjectTokenCategory, nullptr, CLSCTX_ALL,
                                  IID_ISpObjectTokenCategory, (void**)&pCategory);
    if (SUCCEEDED(hr)) {
        hr = pCategory->SetId(pszCategoryId, FALSE);
        if (SUCCEEDED(hr)) {
            hr = pCategory->EnumTokens(nullptr, nullptr, ppEnum);
        }
        pCategory->Release();
    }
    return hr;
}

HRESULT MySpGetDescription(ISpObjectToken* pToken, WCHAR** ppszDescription) {
    if (!pToken || !ppszDescription) return E_POINTER;
    HRESULT hr = pToken->GetStringValue(nullptr, ppszDescription);
    if (FAILED(hr)) {
        hr = pToken->GetStringValue(L"Name", ppszDescription);
    }
    return hr;
}

// ============================================================================
// 控制項 ID 與自訂視窗訊息
// ============================================================================
#define IDC_COMBO_DEVICES   101
#define IDC_BTN_ENABLE      102
#define IDC_BTN_REFRESH     103
#define IDC_CHK_MONITOR     104
#define IDC_COMBO_MONITOR   105
#define IDC_COMBO_VOICES    106
#define IDC_SLIDER_RATE     107
#define IDC_SLIDER_VOL      108
#define IDC_LABEL_RATE      109
#define IDC_LABEL_VOL       110
#define IDC_EDIT_TEXT       111
#define IDC_BTN_SPEAK_STOP  112
#define IDC_BTN_CLEAR       113
#define IDC_BTN_PREVIEW     114
#define IDC_CHK_VIRTUAL     115
#define IDC_SLIDER_MICVOL   116
#define IDC_LABEL_MICVOL    117
#define IDC_CHK_MIC_MUTE    118
#define IDC_LEVEL_METER     119
#define IDC_QUICK_BASE      200     // 快速語音按鈕 200 ~ 209
#define IDC_QUICK_EDIT      210
#define IDC_QUICK_OVERLAY   211     // 開關浮動面板
#define IDT_HOOK_REFRESH    60      // 前景視窗改變後重新安裝掛鉤
#define QUICK_KEY_OVERLAY   10      // WM_QUICK_KEY 的 wParam：開關浮動面板 (組合鍵 + 開關按鍵)
#define IDC_QE_LABEL_BASE   500     // 快速語音編輯視窗
#define IDC_QE_NAME_BASE    520
#define IDC_QE_TEXT_BASE    540
#define IDC_QE_PREVIEW_BASE 560
#define IDC_QE_MOD          580
#define IDC_QE_GLOBAL       581
#define QUICK_HOTKEY_BASE   0x7100

#define WM_SAPI_EVENT       (WM_USER + 101)
#define WM_SAPI_MON_EVENT   (WM_USER + 102)
#define WM_AUDIO_DEVICES_CHANGED (WM_USER + 103)
#define WM_MIC_VOLUME_CHANGED    (WM_USER + 104)
#define WM_QUICK_KEY             (WM_USER + 106)     // 鍵盤掛鉤偵測到快速語音快捷鍵 (wParam = 組別 0 ~ 9)
#define IDT_DEVICE_REFRESH  1
#define IDT_LEVEL_METER     2
#define IDT_AMP_PLAY        3

struct AudioDeviceInfo {
    std::wstring id;
    std::wstring name;
    std::wstring deviceDesc;
    DWORD state;
    std::wstring pairedCaptureId;
    DWORD pairedCaptureState;
};

std::vector<AudioDeviceInfo> g_devices;
std::vector<AudioDeviceInfo> g_activeDevices;
std::vector<ISpObjectToken*> g_voiceTokens;

ISpVoice* g_pVoiceMain = nullptr;
ISpVoice* g_pVoiceMonitor = nullptr;
bool g_isSpeaking = false;
bool g_isPreviewing = false;        // 預覽(只送到本地喇叭)是否進行中
ULONG g_previewStreamNum = 0;       // 預覽的 SAPI stream 編號，用來忽略已被中斷的舊事件

HWND hComboDevices, hBtnEnable, hChkMonitor, hComboMonitor;
HWND hComboVoices, hSliderRate, hSliderVol, hLabelRate, hLabelVol, hEditText;
HWND hBtnSpeakStop, hBtnClear, hBtnPreview, hChkVirtual;
HWND hLabelMicVol, hSliderMicVol, hChkMicMute, hLevelMeter;

// ----------------------------------------------------------------------------
// 音量放大 (> 100%) 用的狀態，實作見「音量放大」區段
// ----------------------------------------------------------------------------
struct AmpEvent {
    ULONGLONG offset;     // SAPI 事件在輸出串流中的位移
    ULONG charPos;        // 對應文字框中的字元位置
    ULONG charLen;
};
struct AmpRenderer {
    IAudioClient* client = nullptr;
    IAudioRenderClient* render = nullptr;
    UINT32 bufFrames = 0;
    UINT64 posFrames = 0;     // 已寫入裝置緩衝區的幀數
    bool started = false;
};
enum { AMP_IDLE = 0, AMP_SYNTH = 1, AMP_PLAY = 2 };
int g_ampPhase = AMP_IDLE;          // 閒置 / 合成中 / 播放中
bool g_ampIsPreview = false;        // true：預覽 (只送到本地喇叭)
float g_ampGain = 1.0f;
ULONG g_ampStreamNum = 0;           // 合成的 SAPI stream 編號，用來忽略舊事件
ULONGLONG g_ampEndOffset = 0;       // END_INPUT_STREAM 的位移 (與事件位移同單位)
std::wstring g_ampTargetId, g_ampMonitorId;
ISpStream* g_pAmpSpStream = nullptr;
IStream* g_pAmpMem = nullptr;
std::vector<short> g_ampPcm;        // 48 kHz / 16 bit / 雙聲道交錯樣本
std::vector<AmpEvent> g_ampEvents;
size_t g_ampNextEvent = 0;
AmpRenderer g_amp[2];
int g_ampCount = 0;
void AmpCleanup();

// ----------------------------------------------------------------------------
// 快速語音 (預設文字) 的狀態，實作見「快速語音」區段
// ----------------------------------------------------------------------------
struct QuickPhrase {
    std::wstring name;     // 按鈕上顯示的名稱；空白時自動顯示 1 ~ 10
    std::wstring text;     // 朗讀內容
};
QuickPhrase g_quick[10];            // 第 10 組對應數字鍵 0
int g_quickMod = 0;                 // 快捷鍵修飾鍵組合 (索引見 g_quickMods)
bool g_quickIntercept = false;      // true：觸發快捷鍵時攔截，其他程式收不到按鍵
UINT g_quickToggleVk = VK_OEM_3;    // 開關浮動面板的按鍵 (與快捷鍵組合併用)，預設 `
bool g_quickAutoName = true;        // 名稱空白時用朗讀內容開頭當按鈕名稱
int g_quickSlot = -1;               // 目前正在朗讀的快速語音 (0 ~ 9)，-1 表示沒有
bool g_highlightEdit = true;        // 這次朗讀的文字是否來自主文字框 (是才反白字詞)
HWND g_qeHwnd = nullptr;            // 快速語音編輯視窗 (開啟時不為 nullptr)
HFONT g_hFont = nullptr;            // 主視窗使用的字型 (編輯視窗沿用)
HWND hQuickBtn[10] = {};
HWND hQuickEdit = nullptr;
HWND hQuickGroup = nullptr;
HWND hQuickTip = nullptr;

// 快速語音浮動面板的設定 (存在同一個 ini) 與視窗
bool g_ovShow = false;              // 下次啟動是否開啟面板
int  g_ovX = CW_USEDEFAULT;
int  g_ovY = CW_USEDEFAULT;
int  g_ovCols = 5;                  // 5 / 2 / 1 欄
int  g_ovScale = 100;               // 75 ~ 200 (%)
int  g_ovAlpha = 85;                // 不透明度 (%)
bool g_ovDark = true;
bool g_ovHideEmpty = false;         // 隱藏未設定的按鈕
bool g_ovHideTitle = false;         // 隱藏標題列
bool g_ovTakeFocus = false;         // 滑鼠移入面板時取得焦點
HWND g_ovHwnd = nullptr;
HWND g_ovMainWnd = nullptr;
static void OverlayRefresh();
HWND g_qePreview[10] = {};          // 編輯視窗每一列的預覽按鈕
int g_qePreviewSlot = -1;           // 編輯視窗目前預覽中的列 (0 ~ 9)，-1 表示沒有
void QuickEditSyncPreview();
void QuickSyncActiveButton();

// ============================================================================
// 狀態切換輔助函式：更新「開始發話 / 停止」按鈕與清除反白
// ============================================================================
void SetPreviewState(bool previewing) {
    g_isPreviewing = previewing;
    SetWindowTextW(hBtnPreview, previewing ? L"■ 停止預覽" : L"♪ 預覽聲音");
    QuickEditSyncPreview();      // 快速語音編輯視窗的預覽按鈕一併更新
    if (!previewing) {
        // 預覽結束或中斷：與正式發話相同，清除字詞反白 (快速語音的預覽不動主文字框)
        if (g_highlightEdit) {
            int len = GetWindowTextLengthW(hEditText);
            SendMessage(hEditText, EM_SETSEL, len, len);
        }
    }
}

// 中斷預覽：只清除本地監聽用的 voice
void StopPreview() {
    bool wasAmpPreview = (g_ampPhase != AMP_IDLE) && g_ampIsPreview;
    SetPreviewState(false);
    if (wasAmpPreview) {
        // 放大模式的預覽是用主 voice 合成、自己播放的
        AmpCleanup();
        if (g_pVoiceMain) g_pVoiceMain->Speak(nullptr, SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
    }
    if (g_pVoiceMonitor) g_pVoiceMonitor->Speak(nullptr, SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
}

void SetSpeakingState(bool speaking) {
    g_isSpeaking = speaking;
    // 正式發話期間不允許預覽，避免與本地監聽的 voice 互相干擾
    EnableWindow(hBtnPreview, speaking ? FALSE : TRUE);
    if (speaking) {
        SetWindowTextW(hBtnSpeakStop, L"■ 停止");
    } else {
        SetWindowTextW(hBtnSpeakStop, L"▶ 開始發話");
        g_quickSlot = -1;
        QuickSyncActiveButton();        // 朗讀完畢或停止：快速語音按鈕的藍框恢復
        if (g_highlightEdit) {
            // 結束時清除字詞反白 (快速語音不動主文字框，所以不處理)
            int len = GetWindowTextLengthW(hEditText);
            SendMessage(hEditText, EM_SETSEL, len, len);
        }
    }
}

void HandleSapiEvents();

void StopAllSpeech() {
    SetSpeakingState(false);
    SetPreviewState(false);
    AmpCleanup();     // 先結束放大模式的播放，再清除 voice 的佇列
    if (g_pVoiceMain) g_pVoiceMain->Speak(nullptr, SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
    if (g_pVoiceMonitor) g_pVoiceMonitor->Speak(nullptr, SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
    HandleSapiEvents();
    int len = GetWindowTextLengthW(hEditText);
    SendMessage(hEditText, EM_SETSEL, len, len);
}

// ============================================================================
// 輔助函式：啟用或停用指定 ID 的音效裝置
// ============================================================================
HRESULT SetDeviceState(const std::wstring& deviceId, bool enable) {
    IPolicyConfig* pPolicyConfig = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(CPolicyConfigClient), nullptr, CLSCTX_ALL,
                                  __uuidof(IPolicyConfig), (LPVOID*)&pPolicyConfig);
    if (SUCCEEDED(hr) && pPolicyConfig) {
        hr = pPolicyConfig->SetEndpointVisibility(deviceId.c_str(), enable ? 1 : 0);
        pPolicyConfig->Release();
    }
    return hr;
}

void GetDeviceNames(IMMDevice* pDevice, std::wstring& outFriendly, std::wstring& outInterface) {
    outFriendly = L"未知裝置";
    outInterface = L"";
    IPropertyStore* pProps = nullptr;
    if (SUCCEEDED(pDevice->OpenPropertyStore(STGM_READ, &pProps))) {
        PROPVARIANT varName;
        PropVariantInit(&varName);
        if (SUCCEEDED(pProps->GetValue(PKEY_Device_FriendlyName, &varName))) {
            if (varName.vt == VT_LPWSTR && varName.pwszVal) outFriendly = varName.pwszVal;
            PropVariantClear(&varName);
        }
        PropVariantInit(&varName);
        if (SUCCEEDED(pProps->GetValue(PKEY_DeviceInterface_FriendlyName, &varName))) {
            if (varName.vt == VT_LPWSTR && varName.pwszVal) outInterface = varName.pwszVal;
            PropVariantClear(&varName);
        }
        pProps->Release();
    }
}

// 判斷是否為虛擬音效裝置 (VB-Cable、VoiceMeeter 等)：勾選「僅顯示虛擬麥克風」時目標輸出裝置只列這類；本地監聽一律排除這類
static bool ContainsNoCase(const std::wstring& text, const wchar_t* key) {
    std::wstring a = text, b = key;
    if (!a.empty()) CharLowerBuffW(&a[0], (DWORD)a.size());
    if (!b.empty()) CharLowerBuffW(&b[0], (DWORD)b.size());
    return a.find(b) != std::wstring::npos;
}

bool IsVirtualAudioDevice(const std::wstring& friendly, const std::wstring& iface) {
    static const wchar_t* keys[] = { L"cable", L"vb-audio", L"voicemeeter", L"virtual", L"虛擬" };
    for (const wchar_t* k : keys) {
        if (ContainsNoCase(friendly, k) || ContainsNoCase(iface, k)) return true;
    }
    return false;
}

// ============================================================================
// 虛擬麥克風 (目標輸出裝置配對的錄音端，如 CABLE Output) 的音量與靜音控制
// 使用公開的 IAudioEndpointVolume，等同 Windows「錄製 → 內容 → 等級」；只允許操作虛擬裝置
// ============================================================================
class CMicVolumeCallback : public IAudioEndpointVolumeCallback {
    LONG m_ref;
    HWND m_hwnd;
public:
    explicit CMicVolumeCallback(HWND hwnd) : m_ref(1), m_hwnd(hwnd) {}

    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&m_ref); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return (ULONG)r;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IAudioEndpointVolumeCallback)) {
            *ppv = static_cast<IAudioEndpointVolumeCallback*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    // 在其他執行緒被呼叫：只投遞訊息，由主視窗讀取最新音量
    HRESULT STDMETHODCALLTYPE OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA) override {
        PostMessageW(m_hwnd, WM_MIC_VOLUME_CHANGED, 0, 0);
        return S_OK;
    }
};

IAudioEndpointVolume* g_pMicVol = nullptr;
CMicVolumeCallback* g_pMicVolCb = nullptr;

void ReleaseMicVolume() {
    if (g_pMicVol && g_pMicVolCb) g_pMicVol->UnregisterControlChangeNotify(g_pMicVolCb);
    if (g_pMicVolCb) { g_pMicVolCb->Release(); g_pMicVolCb = nullptr; }
    if (g_pMicVol) { g_pMicVol->Release(); g_pMicVol = nullptr; }
}

// ----------------------------------------------------------------------------
// 即時音量橫條：對虛擬麥克風 (錄音端) 開一條共用模式的 WASAPI 擷取串流，
// 計算收到的資料峰值。看到的就是一般應用程式 (如 Discord) 實際收到的訊號，
// 因此會反映該裝置的音量滑桿與靜音設定。
// ----------------------------------------------------------------------------
IAudioClient* g_pMeterClient = nullptr;
IAudioCaptureClient* g_pMeterCapture = nullptr;
float g_meterLevel = 0.0f;          // 顯示用位準 0.0 ~ 1.0 (已套用快升慢降)

void StopLevelMeter() {
    if (hLevelMeter) {
        KillTimer(GetParent(hLevelMeter), IDT_LEVEL_METER);
    }
    if (g_pMeterClient) g_pMeterClient->Stop();
    if (g_pMeterCapture) { g_pMeterCapture->Release(); g_pMeterCapture = nullptr; }
    if (g_pMeterClient) { g_pMeterClient->Release(); g_pMeterClient = nullptr; }
    g_meterLevel = 0.0f;
    if (hLevelMeter) InvalidateRect(hLevelMeter, nullptr, FALSE);
}

bool StartLevelMeter(const std::wstring& captureId) {
    StopLevelMeter();
    if (!hLevelMeter || captureId.empty()) return false;

    IMMDeviceEnumerator* pEnum = nullptr;
    IMMDevice* pDev = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), (void**)&pEnum);
    if (SUCCEEDED(hr) && pEnum) hr = pEnum->GetDevice(captureId.c_str(), &pDev);
    if (SUCCEEDED(hr) && pDev) {
        hr = pDev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&g_pMeterClient);
    }
    if (pDev) pDev->Release();
    if (pEnum) pEnum->Release();
    if (FAILED(hr) || !g_pMeterClient) { g_pMeterClient = nullptr; return false; }

    // 固定要求 48 kHz 雙聲道 32 位元浮點數，格式轉換交給 Windows 音訊引擎處理
    WAVEFORMATEX fmt = {};
    fmt.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    fmt.nChannels = 2;
    fmt.nSamplesPerSec = 48000;
    fmt.wBitsPerSample = 32;
    fmt.nBlockAlign = 8;
    fmt.nAvgBytesPerSec = 48000 * 8;
    fmt.cbSize = 0;

    hr = g_pMeterClient->Initialize(AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
        2000000, 0, &fmt, nullptr);   // 緩衝 200 ms
    if (SUCCEEDED(hr)) hr = g_pMeterClient->GetService(__uuidof(IAudioCaptureClient), (void**)&g_pMeterCapture);
    if (SUCCEEDED(hr)) hr = g_pMeterClient->Start();
    if (FAILED(hr)) { StopLevelMeter(); return false; }

    SetTimer(GetParent(hLevelMeter), IDT_LEVEL_METER, 33, nullptr);   // 約 30 fps
    return true;
}

// 計時器呼叫：取出擷取到的資料、算出峰值並更新橫條
void PumpLevelMeter() {
    if (!g_pMeterCapture) return;

    float peak = 0.0f;
    UINT32 packet = 0;
    for (;;) {
        HRESULT hr = g_pMeterCapture->GetNextPacketSize(&packet);
        if (FAILED(hr)) { StopLevelMeter(); return; }   // 裝置失效 (被移除或重置)：停止，等下次重新整理再綁定
        if (packet == 0) break;

        BYTE* data = nullptr;
        UINT32 frames = 0;
        DWORD flags = 0;
        if (FAILED(g_pMeterCapture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) break;
        if (data && !(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
            const float* samples = (const float*)data;
            size_t count = (size_t)frames * 2;
            for (size_t i = 0; i < count; i++) {
                float v = fabsf(samples[i]);
                if (v > peak) peak = v;
            }
        }
        g_pMeterCapture->ReleaseBuffer(frames);
    }

    // 峰值 -> dB -> 0~1 (-60 dB 以下視為無聲)
    float target = 0.0f;
    if (peak > 0.000001f) {
        target = (20.0f * log10f(peak) + 60.0f) / 60.0f;
        if (target < 0.0f) target = 0.0f;
        if (target > 1.0f) target = 1.0f;
    }

    // 快升慢降
    float before = g_meterLevel;
    if (target >= g_meterLevel) {
        g_meterLevel = target;
    } else {
        g_meterLevel -= 0.05f;
        if (g_meterLevel < target) g_meterLevel = target;
    }

    if (g_meterLevel != before && !IsIconic(GetParent(hLevelMeter))) {
        InvalidateRect(hLevelMeter, nullptr, FALSE);
    }
}

void SetMicVolumeUiState(const wchar_t* label, bool enabled) {
    SetWindowTextW(hLabelMicVol, label);
    EnableWindow(hSliderMicVol, enabled ? TRUE : FALSE);
    EnableWindow(hChkMicMute, enabled ? TRUE : FALSE);
}

// 從裝置讀取目前音量與靜音狀態，更新介面
void UpdateMicVolumeUi() {
    if (!g_pMicVol) return;

    float level = 0.0f;
    BOOL muted = FALSE;
    if (FAILED(g_pMicVol->GetMasterVolumeLevelScalar(&level)) || FAILED(g_pMicVol->GetMute(&muted))) {
        ReleaseMicVolume();   // 裝置可能已重置或失效，放掉舊介面，等下次重新整理再綁定
        SetMicVolumeUiState(L"虛擬麥克風音量: 無法讀取", false);
        return;
    }

    int pct = (int)(level * 100.0f + 0.5f);
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;

    // 使用者正在拖曳滑桿時不回寫位置，避免來回跳動
    if (GetCapture() != hSliderMicVol) {
        SendMessage(hSliderMicVol, TBM_SETPOS, TRUE, pct);
    }
    SendMessage(hChkMicMute, BM_SETCHECK, muted ? BST_CHECKED : BST_UNCHECKED, 0);

    wchar_t buf[64];
    wsprintfW(buf, L"虛擬麥克風音量: %d", pct);
    SetMicVolumeUiState(buf, true);
}

// 依目前選取的目標輸出裝置，重新綁定它配對的虛擬麥克風
void SyncMicVolumeToSelection() {
    ReleaseMicVolume();   // 每次都重新綁定，避免抓著失效的舊介面
    StopLevelMeter();

    int sel = (int)SendMessage(hComboDevices, CB_GETCURSEL, 0, 0);
    if (sel < 0 || sel >= (int)g_devices.size()) {
        SetMicVolumeUiState(L"虛擬麥克風音量: 未選擇", false);
        return;
    }
    const AudioDeviceInfo& dev = g_devices[sel];

    if (!IsVirtualAudioDevice(dev.name, dev.deviceDesc)) {
        SetMicVolumeUiState(L"虛擬麥克風音量: 不適用", false);   // 不去動實體麥克風
        return;
    }
    if (dev.pairedCaptureId.empty()) {
        SetMicVolumeUiState(L"虛擬麥克風音量: 無對應麥克風", false);
        return;
    }
    if (dev.pairedCaptureState != DEVICE_STATE_ACTIVE) {
        SetMicVolumeUiState(L"虛擬麥克風音量: 未啟用", false);
        return;
    }

    IMMDeviceEnumerator* pEnum = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), (void**)&pEnum);
    IMMDevice* pDev = nullptr;
    if (SUCCEEDED(hr) && pEnum) {
        hr = pEnum->GetDevice(dev.pairedCaptureId.c_str(), &pDev);
    }
    if (SUCCEEDED(hr) && pDev) {
        hr = pDev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, (void**)&g_pMicVol);
    }
    if (pDev) pDev->Release();
    if (pEnum) pEnum->Release();

    if (FAILED(hr) || !g_pMicVol) {
        g_pMicVol = nullptr;
        SetMicVolumeUiState(L"虛擬麥克風音量: 無法存取", false);
        return;
    }

    g_pMicVolCb = new CMicVolumeCallback(GetParent(hSliderMicVol));
    g_pMicVol->RegisterControlChangeNotify(g_pMicVolCb);
    UpdateMicVolumeUi();
    StartLevelMeter(dev.pairedCaptureId);   // 同時開始顯示即時音量橫條
}

bool NeedsEnable(const AudioDeviceInfo& dev) {
    if (dev.state == DEVICE_STATE_DISABLED) return true;
    if (!dev.pairedCaptureId.empty() && dev.pairedCaptureState == DEVICE_STATE_DISABLED) return true;
    return false;
}

// ============================================================================
// 重新整理所有播放裝置
// ============================================================================
void RefreshAudioDevices() {
    int prevSel = (int)SendMessage(hComboDevices, CB_GETCURSEL, 0, 0);
    std::wstring prevId = (prevSel >= 0 && prevSel < (int)g_devices.size()) ? g_devices[prevSel].id : L"";

    int prevMonSel = (int)SendMessage(hComboMonitor, CB_GETCURSEL, 0, 0);
    std::wstring prevMonId = (prevMonSel >= 0 && prevMonSel < (int)g_activeDevices.size()) ? g_activeDevices[prevMonSel].id : L"";

    SendMessage(hComboDevices, CB_RESETCONTENT, 0, 0);
    SendMessage(hComboMonitor, CB_RESETCONTENT, 0, 0);
    g_devices.clear();
    g_activeDevices.clear();

    IMMDeviceEnumerator* pEnumerator = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), (void**)&pEnumerator);
    if (FAILED(hr) || !pEnumerator) {
        // 音訊服務可能暫時不可用：清單已清空，確保按鈕狀態一致
        EnableWindow(hBtnEnable, FALSE);
        SyncMicVolumeToSelection();
        return;
    }

    // 取得 Windows 系統預設播放裝置 ID
    std::wstring sysDefaultId;
    IMMDevice* pDefaultDev = nullptr;
    if (SUCCEEDED(pEnumerator->GetDefaultAudioEndpoint(eRender, eConsole, &pDefaultDev)) && pDefaultDev) {
        LPWSTR pwszDefId = nullptr;
        if (SUCCEEDED(pDefaultDev->GetId(&pwszDefId)) && pwszDefId) {
            sysDefaultId = pwszDefId;
            CoTaskMemFree(pwszDefId);
        }
        pDefaultDev->Release();
    }

    struct CaptureInfo {
        std::wstring id;
        std::wstring friendly;
        std::wstring ifaceName;
        DWORD state;
    };
    std::vector<CaptureInfo> captures;
    IMMDeviceCollection* pCapCol = nullptr;
    if (SUCCEEDED(pEnumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE | DEVICE_STATE_DISABLED, &pCapCol))) {
        UINT capCount = 0;
        pCapCol->GetCount(&capCount);
        for (UINT i = 0; i < capCount; i++) {
            IMMDevice* pCapDev = nullptr;
            if (SUCCEEDED(pCapCol->Item(i, &pCapDev))) {
                LPWSTR pwszID = nullptr;
                DWORD dwState = 0;
                pCapDev->GetId(&pwszID);
                pCapDev->GetState(&dwState);
                std::wstring fName, iName;
                GetDeviceNames(pCapDev, fName, iName);
                captures.push_back({ pwszID ? pwszID : L"", fName, iName, dwState });
                if (pwszID) CoTaskMemFree(pwszID);
                pCapDev->Release();
            }
        }
        pCapCol->Release();
    }

    IMMDeviceCollection* pCollection = nullptr;
    hr = pEnumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE | DEVICE_STATE_DISABLED, &pCollection);
    if (SUCCEEDED(hr)) {
        UINT count = 0;
        pCollection->GetCount(&count);

        // 先收集所有播放裝置
        std::vector<AudioDeviceInfo> all;
        for (UINT i = 0; i < count; i++) {
            IMMDevice* pDevice = nullptr;
            if (SUCCEEDED(pCollection->Item(i, &pDevice))) {
                LPWSTR pwszID = nullptr;
                DWORD dwState = 0;
                pDevice->GetId(&pwszID);
                pDevice->GetState(&dwState);

                std::wstring friendlyName, ifaceName;
                GetDeviceNames(pDevice, friendlyName, ifaceName);

                AudioDeviceInfo info;
                info.id = pwszID ? pwszID : L"";
                info.name = friendlyName;
                info.deviceDesc = ifaceName;
                info.state = dwState;
                info.pairedCaptureState = DEVICE_STATE_ACTIVE;

                // 虛擬裝置優先用名稱配對 (CABLE Input → CABLE Output、CABLE In 16ch → CABLE Out 16ch)，
                // 避免同一個驅動有多組虛擬線路時，用介面名稱配對到錯誤的麥克風
                bool paired = false;
                if (IsVirtualAudioDevice(friendlyName, ifaceName)) {
                    std::wstring want = friendlyName;
                    size_t pos;
                    if ((pos = want.find(L"Input")) != std::wstring::npos) want.replace(pos, 5, L"Output");
                    else if ((pos = want.find(L" In ")) != std::wstring::npos) want.replace(pos, 4, L" Out ");
                    else want.clear();

                    if (!want.empty()) {
                        for (const auto& cap : captures) {
                            if (cap.friendly == want) {
                                info.pairedCaptureId = cap.id;
                                info.pairedCaptureState = cap.state;
                                paired = true;
                                break;
                            }
                        }
                    }
                }
                if (!paired && !ifaceName.empty()) {
                    for (const auto& cap : captures) {
                        if (cap.ifaceName == ifaceName) {
                            info.pairedCaptureId = cap.id;
                            info.pairedCaptureState = cap.state;
                            if (cap.state == DEVICE_STATE_DISABLED) break;
                        }
                    }
                }
                all.push_back(info);

                if (pwszID) CoTaskMemFree(pwszID);
                pDevice->Release();
            }
        }
        pCollection->Release();

        // 是否只列虛擬麥克風 (由「僅顯示虛擬麥克風」勾選框決定，預設勾選)
        bool virtualOnly = (SendMessage(hChkVirtual, BM_GETCHECK, 0, 0) == BST_CHECKED);

        // 勾選時若系統內完全沒有虛擬裝置，目標清單退而列出全部，避免程式無法使用
        bool anyVirtual = false;
        for (const auto& d : all) {
            if (IsVirtualAudioDevice(d.name, d.deviceDesc)) { anyVirtual = true; break; }
        }

        int newSel = 0;
        int newMonSel = 0;
        bool foundCable = false;

        for (const auto& info : all) {
            bool isVirtual = IsVirtualAudioDevice(info.name, info.deviceDesc);

            // 目標輸出裝置：勾選時只列虛擬裝置，取消勾選時列出全部 (皆含已停用者)
            if (!virtualOnly || isVirtual || !anyVirtual) {
                g_devices.push_back(info);
                int idx = (int)g_devices.size() - 1;

                std::wstring statusTag = L"[使用中] ";
                if (info.state == DEVICE_STATE_DISABLED) {
                    statusTag = L"[已停用] ";
                } else if (!info.pairedCaptureId.empty() && info.pairedCaptureState == DEVICE_STATE_DISABLED) {
                    statusTag = L"[需啟用錄音端] ";
                }
                std::wstring displayText = statusTag + info.name;
                SendMessage(hComboDevices, CB_ADDSTRING, 0, (LPARAM)displayText.c_str());

                if (!prevId.empty()) {
                    if (info.id == prevId) newSel = idx;
                } else if (!foundCable && info.name.find(L"CABLE Input") != std::wstring::npos) {
                    newSel = idx;
                    foundCable = true;
                } else if (!foundCable && info.id == sysDefaultId) {
                    newSel = idx;
                }
            }

            // 本地監聽裝置：只列真實喇叭 (排除虛擬裝置)，且必須為使用中
            if (!isVirtual && info.state == DEVICE_STATE_ACTIVE) {
                g_activeDevices.push_back(info);
                SendMessage(hComboMonitor, CB_ADDSTRING, 0, (LPARAM)info.name.c_str());
                int monIdx = (int)g_activeDevices.size() - 1;

                if (!prevMonId.empty()) {
                    if (info.id == prevMonId) newMonSel = monIdx;
                } else if (info.id == sysDefaultId) {
                    newMonSel = monIdx;
                }
            }
        }

        if (!g_devices.empty()) {
            SendMessage(hComboDevices, CB_SETCURSEL, newSel, 0);
            EnableWindow(hBtnEnable, NeedsEnable(g_devices[newSel]));
        } else {
            EnableWindow(hBtnEnable, FALSE);
        }
        if (!g_activeDevices.empty()) {
            SendMessage(hComboMonitor, CB_SETCURSEL, newMonSel, 0);
        }
    }
    SyncMicVolumeToSelection();
    pEnumerator->Release();
}

// ============================================================================
// 載入 SAPI 發音人列表
// ============================================================================
void LoadSapiVoices() {
    for (auto* token : g_voiceTokens) token->Release();
    g_voiceTokens.clear();
    SendMessage(hComboVoices, CB_RESETCONTENT, 0, 0);

    IEnumSpObjectTokens* pEnum = nullptr;
    if (SUCCEEDED(MySpEnumTokens(SPCAT_VOICES, &pEnum))) {
        ISpObjectToken* pToken = nullptr;
        while (pEnum->Next(1, &pToken, nullptr) == S_OK) {
            WCHAR* pszDesc = nullptr;
            if (SUCCEEDED(MySpGetDescription(pToken, &pszDesc))) {
                SendMessage(hComboVoices, CB_ADDSTRING, 0, (LPARAM)pszDesc);
                g_voiceTokens.push_back(pToken);
                CoTaskMemFree(pszDesc);
            } else {
                pToken->Release();
            }
        }
        pEnum->Release();
    }

    if (!g_voiceTokens.empty()) {
        SendMessage(hComboVoices, CB_SETCURSEL, 0, 0);
    }
}

// 將 SAPI 語音輸出綁定到指定的 MMDevice 端點。
// 先用 token 的 DeviceId 值比對，失敗再用 token ID 結尾比對；並檢查 SetOutput 的回傳值。
// outHr：成功為 S_OK；找不到對應的 SAPI 輸出為 ERROR_NOT_FOUND；SetOutput 失敗則為其 HRESULT。
bool BindSapiToDevice(ISpVoice* pVoice, const std::wstring& targetDeviceId, HRESULT* outHr = nullptr) {
    HRESULT result = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    bool matched = false;

    if (pVoice && !targetDeviceId.empty()) {
        IEnumSpObjectTokens* pEnum = nullptr;
        if (SUCCEEDED(MySpEnumTokens(SPCAT_AUDIOOUT, &pEnum))) {
            ISpObjectToken* pTok = nullptr;
            while (!matched && pEnum->Next(1, &pTok, nullptr) == S_OK) {
                bool hit = false;
                WCHAR* psz = nullptr;

                if (SUCCEEDED(pTok->GetStringValue(L"DeviceId", &psz)) && psz) {
                    hit = (_wcsicmp(targetDeviceId.c_str(), psz) == 0);
                    CoTaskMemFree(psz);
                }
                psz = nullptr;
                if (!hit && SUCCEEDED(pTok->GetId(&psz)) && psz) {
                    std::wstring tid = psz;
                    CoTaskMemFree(psz);
                    if (tid.size() >= targetDeviceId.size()) {
                        hit = (_wcsicmp(tid.c_str() + (tid.size() - targetDeviceId.size()),
                                        targetDeviceId.c_str()) == 0);
                    }
                }

                if (hit) {
                    result = pVoice->SetOutput(pTok, TRUE);
                    matched = SUCCEEDED(result);
                }
                pTok->Release();
            }
            pEnum->Release();
        }
    }
    if (outHr) *outHr = result;
    return matched;
}

void ApplyVoiceSettings(ISpVoice* pVoice) {
    if (!pVoice) return;
    int voiceSel = (int)SendMessage(hComboVoices, CB_GETCURSEL, 0, 0);
    if (voiceSel >= 0 && voiceSel < (int)g_voiceTokens.size()) {
        pVoice->SetVoice(g_voiceTokens[voiceSel]);
    }
    long rate = (long)SendMessage(hSliderRate, TBM_GETPOS, 0, 0);
    USHORT vol = (USHORT)SendMessage(hSliderVol, TBM_GETPOS, 0, 0);
    if (vol > 100) vol = 100;      // SAPI 的音量上限是 100；超過的部分由「音量放大」以軟體處理
    pVoice->SetRate(rate);
    pVoice->SetVolume(vol);
}

// ============================================================================
// 音量放大 (101% ~ 200%)
// SAPI 的 SetVolume 最大只有 100，要更大聲只能自己放大波形。流程：
//   主 voice 合成到記憶體 (48 kHz / 16 bit / 雙聲道 PCM) → 放大並軟性限幅 →
//   以 WASAPI 同一份資料播放到目標裝置 (及本地喇叭)。
// 音量 <= 100% 時完全不走這條路徑，維持原本直接輸出到裝置的方式。
// ============================================================================
static WAVEFORMATEX AmpFormat() {
    WAVEFORMATEX f = {};
    f.wFormatTag = WAVE_FORMAT_PCM;
    f.nChannels = 2;
    f.nSamplesPerSec = 48000;
    f.wBitsPerSample = 16;
    f.nBlockAlign = 4;
    f.nAvgBytesPerSec = 48000 * 4;
    f.cbSize = 0;
    return f;
}

static void AmpReleaseRenderer(AmpRenderer& r) {
    if (r.client) r.client->Stop();
    if (r.render) r.render->Release();
    if (r.client) r.client->Release();
    r = AmpRenderer();
}

// 停止並釋放放大模式的所有資源 (不改動按鈕狀態)
void AmpCleanup() {
    if (hEditText) KillTimer(GetParent(hEditText), IDT_AMP_PLAY);
    for (int i = 0; i < 2; i++) AmpReleaseRenderer(g_amp[i]);
    g_ampCount = 0;
    if (g_pAmpSpStream) { g_pAmpSpStream->Release(); g_pAmpSpStream = nullptr; }
    if (g_pAmpMem) { g_pAmpMem->Release(); g_pAmpMem = nullptr; }
    std::vector<short>().swap(g_ampPcm);
    g_ampEvents.clear();
    g_ampNextEvent = 0;
    g_ampEndOffset = 0;
    g_ampPhase = AMP_IDLE;
}

// 結束放大模式並還原按鈕狀態 (自然播放完畢時呼叫)
static void AmpFinish() {
    bool preview = g_ampIsPreview;
    AmpCleanup();
    if (preview) SetPreviewState(false);
    else SetSpeakingState(false);
}

// 把 SAPI 合成出來的整段波形放大，超過滿刻度的部分用 tanh 軟性限幅，避免硬削波的爆音
static void AmpApplyGain(std::vector<short>& pcm, float gain) {
    const float knee = 0.7f;
    for (size_t i = 0; i < pcm.size(); i++) {
        float v = ((float)pcm[i] / 32768.0f) * gain;
        float a = fabsf(v);
        if (a > knee) {
            float over = (a - knee) / (1.0f - knee);
            a = knee + (1.0f - knee) * tanhf(over);
        }
        int o = (int)(((v < 0.0f) ? -a : a) * 32767.0f);
        if (o > 32767) o = 32767;
        if (o < -32768) o = -32768;
        pcm[i] = (short)o;
    }
}

static bool AmpOpenRenderer(const std::wstring& deviceId, AmpRenderer& r) {
    if (deviceId.empty()) return false;

    IMMDeviceEnumerator* pEnum = nullptr;
    IMMDevice* pDev = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), (void**)&pEnum);
    if (SUCCEEDED(hr) && pEnum) hr = pEnum->GetDevice(deviceId.c_str(), &pDev);
    if (SUCCEEDED(hr) && pDev) hr = pDev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&r.client);
    if (pDev) pDev->Release();
    if (pEnum) pEnum->Release();
    if (FAILED(hr) || !r.client) { r = AmpRenderer(); return false; }

    WAVEFORMATEX fmt = AmpFormat();
    hr = r.client->Initialize(AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
        5000000, 0, &fmt, nullptr);       // 緩衝區 500 ms，格式轉換交給 Windows 音訊引擎
    if (SUCCEEDED(hr)) hr = r.client->GetBufferSize(&r.bufFrames);
    if (SUCCEEDED(hr)) hr = r.client->GetService(__uuidof(IAudioRenderClient), (void**)&r.render);
    if (FAILED(hr)) { AmpReleaseRenderer(r); return false; }

    r.posFrames = 0;
    r.started = false;
    return true;
}

// 計時器呼叫：把波形餵給各輸出裝置、依播放進度反白字詞、播完時收尾
void AmpPump() {
    if (g_ampPhase != AMP_PLAY) return;

    const UINT64 totalFrames = (UINT64)(g_ampPcm.size() / 2);
    bool allDone = true;
    bool havePlayed = false;
    UINT64 playedFrames = 0;

    for (int i = 0; i < g_ampCount; i++) {
        AmpRenderer& r = g_amp[i];
        if (!r.client) continue;

        UINT32 padding = 0;
        if (FAILED(r.client->GetCurrentPadding(&padding))) {
            AmpReleaseRenderer(r);        // 裝置失效 (被移除或重置)：放棄這個輸出，其他輸出繼續
            continue;
        }

        UINT64 before = r.posFrames;
        bool wrote = false;
        if (r.posFrames < totalFrames) {
            UINT32 avail = r.bufFrames - padding;
            UINT64 remain = totalFrames - r.posFrames;
            UINT32 n = (remain < (UINT64)avail) ? (UINT32)remain : avail;
            if (n > 0) {
                BYTE* pData = nullptr;
                if (SUCCEEDED(r.render->GetBuffer(n, &pData)) && pData) {
                    memcpy(pData, &g_ampPcm[(size_t)(r.posFrames * 2)], (size_t)n * 4);
                    r.render->ReleaseBuffer(n, 0);
                    r.posFrames += n;
                    wrote = true;
                }
            }
        }
        if (!r.started && r.posFrames > 0) {
            if (SUCCEEDED(r.client->Start())) r.started = true;
        }

        if (wrote || r.posFrames < totalFrames || padding > 0) allDone = false;
        if (!havePlayed) {
            playedFrames = (before > padding) ? (before - padding) : 0;
            havePlayed = true;
        }
    }

    if (!havePlayed) {      // 所有輸出裝置都失效了
        AmpFinish();
        return;
    }

    // 依播放進度反白字詞：事件位移換算成「佔整段的比例」，與位移的單位無關
    double totalUnits = (g_ampEndOffset > 0) ? (double)g_ampEndOffset : (double)totalFrames * 4.0;
    while (g_highlightEdit && g_ampNextEvent < g_ampEvents.size()) {
        const AmpEvent& ev = g_ampEvents[g_ampNextEvent];
        double frame = (totalUnits > 0.0) ? ((double)ev.offset / totalUnits * (double)totalFrames) : 0.0;
        if (frame > (double)playedFrames) break;
        SendMessage(hEditText, EM_SETSEL, (WPARAM)ev.charPos, (LPARAM)(ev.charPos + ev.charLen));
        SendMessage(hEditText, EM_SCROLLCARET, 0, 0);
        g_ampNextEvent++;
    }

    if (allDone) AmpFinish();
}

// 合成完成 (收到 END_INPUT_STREAM)：取出波形、放大、開啟輸出裝置並開始播放
static void AmpStartPlayback() {
    HWND hMain = GetParent(hEditText);

    if (g_pAmpSpStream) g_pAmpSpStream->Close();     // 確保資料已寫入記憶體串流

    std::vector<short>().swap(g_ampPcm);
    HGLOBAL hg = nullptr;
    if (g_pAmpMem && SUCCEEDED(GetHGlobalFromStream(g_pAmpMem, &hg)) && hg) {
        STATSTG st = {};
        g_pAmpMem->Stat(&st, STATFLAG_NONAME);
        SIZE_T size = (SIZE_T)st.cbSize.QuadPart;
        BYTE* p = (BYTE*)GlobalLock(hg);
        if (p && size > 0) {
            SIZE_T off = 0;
            // 保險：若資料開頭是 RIFF/WAVE 標頭，跳到 data 區塊
            if (size >= 12 && memcmp(p, "RIFF", 4) == 0 && memcmp(p + 8, "WAVE", 4) == 0) {
                SIZE_T q = 12;
                while (q + 8 <= size) {
                    UINT32 csz = 0;
                    memcpy(&csz, p + q + 4, 4);
                    if (memcmp(p + q, "data", 4) == 0) { off = q + 8; break; }
                    q += 8 + (SIZE_T)csz + (csz & 1);
                }
            }
            SIZE_T samples = (size > off) ? (size - off) / 2 : 0;
            samples &= ~(SIZE_T)1;                 // 雙聲道：取偶數個樣本
            if (samples > 0) {
                g_ampPcm.resize(samples);
                memcpy(&g_ampPcm[0], p + off, samples * 2);
            }
        }
        if (p) GlobalUnlock(hg);
    }
    if (g_pAmpSpStream) { g_pAmpSpStream->Release(); g_pAmpSpStream = nullptr; }
    if (g_pAmpMem) { g_pAmpMem->Release(); g_pAmpMem = nullptr; }

    if (g_ampPcm.empty()) { AmpFinish(); return; }

    AmpApplyGain(g_ampPcm, g_ampGain);

    bool targetFailed = false;
    g_ampCount = 0;
    if (!g_ampTargetId.empty()) {
        if (AmpOpenRenderer(g_ampTargetId, g_amp[g_ampCount])) g_ampCount++;
        else targetFailed = true;
    }
    if (!g_ampMonitorId.empty()) {
        if (AmpOpenRenderer(g_ampMonitorId, g_amp[g_ampCount])) g_ampCount++;
    }
    if (g_ampCount == 0) {
        AmpFinish();
        MessageBoxW(hMain, L"無法開啟輸出裝置，音量放大模式沒有聲音可以播放。\n裝置可能已被移除或停用，請重新整理裝置清單後再試。",
                    L"錯誤", MB_ICONERROR);
        return;
    }

    g_ampNextEvent = 0;
    g_ampPhase = AMP_PLAY;
    SetTimer(hMain, IDT_AMP_PLAY, 15, nullptr);
    AmpPump();                                  // 先填滿緩衝區並開始播放

    if (targetFailed && g_ampPhase == AMP_PLAY) {
        MessageBoxW(hMain, L"目標輸出裝置目前無法使用，這次只會播放到本地喇叭。",
                    L"輸出裝置無法使用", MB_ICONWARNING);
    }
}

// 開始放大模式：主 voice 非同步合成到記憶體，合成完成後 (HandleSapiEvents) 才開始播放
bool AmpBegin(const wchar_t* text, float gain, bool isPreview,
              const std::wstring& targetId, const std::wstring& monitorId) {
    HWND hMain = GetParent(hEditText);
    AmpCleanup();
    if (!g_pVoiceMain) return false;

    HRESULT hr = CreateStreamOnHGlobal(nullptr, TRUE, &g_pAmpMem);
    if (SUCCEEDED(hr)) {
        hr = CoCreateInstance(__uuidof(SpStream), nullptr, CLSCTX_ALL, __uuidof(ISpStream), (void**)&g_pAmpSpStream);
    }
    if (SUCCEEDED(hr)) {
        WAVEFORMATEX fmt = AmpFormat();
        hr = g_pAmpSpStream->SetBaseStream(g_pAmpMem, SPDFID_WaveFormatEx, &fmt);
    }
    if (SUCCEEDED(hr)) hr = g_pVoiceMain->SetOutput(g_pAmpSpStream, FALSE);   // FALSE：SAPI 會把引擎輸出轉成這個格式
    if (FAILED(hr)) {
        AmpCleanup();
        wchar_t errBuf[160];
        wsprintfW(errBuf, L"無法建立放大模式的合成串流 (錯誤碼 0x%08X)。", (unsigned)hr);
        MessageBoxW(hMain, errBuf, L"錯誤", MB_ICONERROR);
        return false;
    }

    ApplyVoiceSettings(g_pVoiceMain);          // 音量固定 100，放大由軟體處理

    g_ampGain = gain;
    g_ampIsPreview = isPreview;
    g_ampTargetId = targetId;
    g_ampMonitorId = monitorId;
    g_ampEvents.clear();
    g_ampNextEvent = 0;
    g_ampEndOffset = 0;
    g_ampPhase = AMP_SYNTH;

    if (isPreview) SetPreviewState(true);
    else SetSpeakingState(true);

    ULONG streamNum = 0;
    hr = g_pVoiceMain->Speak(text, SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_NOT_XML, &streamNum);
    if (FAILED(hr)) {
        AmpCleanup();
        if (isPreview) SetPreviewState(false);
        else SetSpeakingState(false);
        wchar_t errBuf[128];
        wsprintfW(errBuf, L"朗讀失敗 (錯誤碼 0x%08X)。", (unsigned)hr);
        MessageBoxW(hMain, errBuf, L"錯誤", MB_ICONERROR);
        return false;
    }
    g_ampStreamNum = streamNum;
    return true;
}

// ============================================================================
// 朗讀入口：主文字框的「開始發話」、「預覽聲音」與「快速語音」共用
//   highlight = true  文字來自主文字框：朗讀時反白字詞 (雲端發音人則把文字框反灰)
//   highlight = false 文字來自快速語音：不動主文字框，也不反白
// 回傳 true 表示已經開始朗讀／預覽。
// ============================================================================
static HWND MsgOwner() {
    return g_qeHwnd ? g_qeHwnd : GetParent(hEditText);
}

bool StartSpeakText(const std::wstring& text, bool highlight) {
    HWND hwnd = MsgOwner();
    if (text.empty() || !g_pVoiceMain) return false;

    if (g_isSpeaking) StopAllSpeech();
    if (g_isPreviewing) StopPreview();

    int devSel = (int)SendMessage(hComboDevices, CB_GETCURSEL, 0, 0);
    if (devSel < 0 || devSel >= (int)g_devices.size()) {
        MessageBoxW(hwnd, L"請先選擇一個輸出裝置。", L"提示", MB_ICONINFORMATION);
        return false;
    }
    if (g_devices[devSel].state == DEVICE_STATE_DISABLED) {
        MessageBoxW(hwnd, L"此裝置目前為停用狀態，請先點擊右側的「啟用裝置」！", L"裝置已停用", MB_ICONWARNING);
        return false;
    }

    g_highlightEdit = highlight;

    bool doMonitor = (SendMessage(hChkMonitor, BM_GETCHECK, 0, 0) == BST_CHECKED);
    int monSel = (int)SendMessage(hComboMonitor, CB_GETCURSEL, 0, 0);
    int volPos = (int)SendMessage(hSliderVol, TBM_GETPOS, 0, 0);
    
    if (volPos > 100) {
        // 雲端發音人，或音量超過 100%：改走「先取得／合成整段、軟體放大、再播放」的路徑
        std::wstring monId;
        bool monFailed = false;
        if (doMonitor) {
            if (monSel < 0 || monSel >= (int)g_activeDevices.size()) monFailed = true;
            else if (g_activeDevices[monSel].id != g_devices[devSel].id) monId = g_activeDevices[monSel].id;
        }
        bool beginOk = AmpBegin(text.c_str(), (float)volPos / 100.0f, false, g_devices[devSel].id, monId);
        if (beginOk && monFailed) {
            MessageBoxW(hwnd, L"本地監聽的喇叭目前無法使用 (可能已被移除或停用)。\n這次只會送到虛擬麥克風；已自動重新整理清單，請重新選擇喇叭。",
                        L"本地監聽無法使用", MB_ICONWARNING);
            RefreshAudioDevices();
        }
        return beginOk;
    }

    HRESULT hrBind = S_OK;
    if (!BindSapiToDevice(g_pVoiceMain, g_devices[devSel].id, &hrBind)) {
        wchar_t errBuf[256];
        wsprintfW(errBuf, L"SAPI 無法連接到此輸出裝置 (錯誤碼 0x%08X)。\n裝置可能已被移除或停用，已自動重新整理清單，請確認後再試。", (unsigned)hrBind);
        MessageBoxW(hwnd, errBuf, L"錯誤", MB_ICONERROR);
        RefreshAudioDevices();
        return false;
    }
    ApplyVoiceSettings(g_pVoiceMain);

    bool validMonitor = false;
    bool monitorFailed = false;   // 使用者要求監聽，但監聽裝置無法使用
    if (doMonitor && g_pVoiceMonitor) {
        if (monSel < 0 || monSel >= (int)g_activeDevices.size()) {
            monitorFailed = true;
        } else if (g_activeDevices[monSel].id != g_devices[devSel].id) {
            if (BindSapiToDevice(g_pVoiceMonitor, g_activeDevices[monSel].id)) {
                ApplyVoiceSettings(g_pVoiceMonitor);
                validMonitor = true;
            } else {
                monitorFailed = true;
            }
        }
    }

    // SPF_IS_NOT_XML：文字中的 < > & 不會被當成 SAPI XML 標籤解析
    const DWORD speakFlags = SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_NOT_XML;

    SetSpeakingState(true);
    HRESULT hrSpeak = g_pVoiceMain->Speak(text.c_str(), speakFlags, nullptr);
    if (FAILED(hrSpeak)) {
        SetSpeakingState(false);
        wchar_t errBuf[128];
        wsprintfW(errBuf, L"朗讀失敗 (錯誤碼 0x%08X)。", (unsigned)hrSpeak);
        MessageBoxW(hwnd, errBuf, L"錯誤", MB_ICONERROR);
        return false;
    }
    if (validMonitor) {
        g_pVoiceMonitor->Speak(text.c_str(), speakFlags, nullptr);
    }
    if (monitorFailed) {
        // 不再靜默失敗：告知本地喇叭無法使用，並自動更新清單
        MessageBoxW(hwnd, L"本地監聽的喇叭目前無法使用 (可能已被移除或停用)。\n這次只會送到虛擬麥克風；已自動重新整理清單，請重新選擇喇叭。",
                    L"本地監聽無法使用", MB_ICONWARNING);
        RefreshAudioDevices();
    }
    return true;
}

// 預覽：只播放到「本地監聽」選單選取的喇叭，不會送到虛擬麥克風
bool StartPreviewText(const std::wstring& text, bool highlight) {
    HWND hwnd = MsgOwner();
    if (text.empty() || !g_pVoiceMonitor) return false;

    if (g_isSpeaking) StopAllSpeech();
    if (g_isPreviewing) StopPreview();

    int monSel = (int)SendMessage(hComboMonitor, CB_GETCURSEL, 0, 0);
    if (monSel < 0 || monSel >= (int)g_activeDevices.size()) {
        MessageBoxW(hwnd, L"請先在「本地監聽」選擇一個喇叭。", L"提示", MB_ICONINFORMATION);
        return false;
    }

    g_highlightEdit = highlight;

    int previewVol = (int)SendMessage(hSliderVol, TBM_GETPOS, 0, 0);
    
    if (previewVol > 100) {
        // 雲端發音人，或音量超過 100%：用放大模式取得整段音訊並只播放到本地喇叭
        return AmpBegin(text.c_str(), (float)previewVol / 100.0f, true, std::wstring(), g_activeDevices[monSel].id);
    }

    HRESULT hrBind = S_OK;
    if (!BindSapiToDevice(g_pVoiceMonitor, g_activeDevices[monSel].id, &hrBind)) {
        wchar_t errBuf[256];
        wsprintfW(errBuf, L"SAPI 無法連接到此喇叭 (錯誤碼 0x%08X)。\n裝置可能已被移除或停用，已自動重新整理清單，請重新選擇。", (unsigned)hrBind);
        MessageBoxW(hwnd, errBuf, L"錯誤", MB_ICONERROR);
        RefreshAudioDevices();
        return false;
    }
    ApplyVoiceSettings(g_pVoiceMonitor);

    SetPreviewState(true);
    ULONG streamNum = 0;
    HRESULT hrSpeak = g_pVoiceMonitor->Speak(text.c_str(),
        SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_NOT_XML, &streamNum);
    if (FAILED(hrSpeak)) {
        SetPreviewState(false);
        wchar_t errBuf[128];
        wsprintfW(errBuf, L"預覽失敗 (錯誤碼 0x%08X)。", (unsigned)hrSpeak);
        MessageBoxW(hwnd, errBuf, L"錯誤", MB_ICONERROR);
        return false;
    }
    g_previewStreamNum = streamNum;
    return true;
}

// ============================================================================
// 快速語音：預設 10 組文字，按鈕或快捷鍵 (預設 Ctrl+Alt+1 ~ 0) 直接朗讀
//   - 設定存在 exe 旁邊的 ini (UTF-8)
//   - 快捷鍵用低階鍵盤掛鉤偵測 (遊戲中也能觸發)；「攔截快捷鍵」未勾選 (預設) 時按鍵仍會傳給其他程式
//   - 同一組在朗讀途中再按一次 = 停止；按另一組 = 中斷並改念新的
// ============================================================================
struct QuickModDef { const wchar_t* iniName; const wchar_t* label; UINT mods; bool ctrl, alt, shift; };
static const QuickModDef g_quickMods[] = {
    { L"CtrlAlt",   L"Ctrl+Alt",   MOD_CONTROL | MOD_ALT,   true,  true,  false },
    { L"CtrlShift", L"Ctrl+Shift", MOD_CONTROL | MOD_SHIFT, true,  false, true  },
    { L"Ctrl",      L"Ctrl",       MOD_CONTROL,             true,  false, false },
    { L"Alt",       L"Alt",        MOD_ALT,                 false, true,  false },
    { L"AltShift",  L"Alt+Shift",  MOD_ALT | MOD_SHIFT,     false, true,  true  },
};
static const int QUICK_MOD_COUNT = (int)(sizeof(g_quickMods) / sizeof(g_quickMods[0]));
static const size_t QUICK_NAME_MAX = 8;           // 按鈕名稱最多 8 字；按鈕上依實際寬度取前面的文字
static const wchar_t* QUICK_INI_NAME = L"SapiTtsTool.ini";

static std::wstring DigitText(int slot) {
    return (slot == 9) ? std::wstring(L"0") : std::to_wstring(slot + 1);
}
// 可用來開關浮動面板的按鍵 (不含 1 ~ 0)：符號鍵、A ~ Z、F1 ~ F12
static const struct { UINT vk; wchar_t ch; } g_quickSymKeys[] = {
    { VK_OEM_3, L'`' }, { VK_OEM_MINUS, L'-' }, { VK_OEM_PLUS, L'=' }, { VK_OEM_4, L'[' }, { VK_OEM_6, L']' },
    { VK_OEM_5, L'\\' }, { VK_OEM_1, L';' }, { VK_OEM_7, L'\'' }, { VK_OEM_COMMA, L',' }, { VK_OEM_PERIOD, L'.' }, { VK_OEM_2, L'/' },
};
static const int QUICK_SYM_COUNT = (int)ARRAYSIZE(g_quickSymKeys);
// 按鍵代碼 = 虛擬鍵碼；數字鍵台的 Enter 另加 0x100 (虛擬鍵碼與主鍵盤 Enter 相同)
static const UINT QUICK_NUM_ENTER = VK_RETURN | 0x100;
static const struct { UINT code; const wchar_t* name; } g_quickExtraKeys[] = {
    { VK_INSERT, L"Insert" }, { VK_DELETE, L"Delete" }, { VK_HOME, L"Home" }, { VK_END, L"End" },
    { VK_PRIOR, L"Page Up" }, { VK_NEXT, L"Page Down" },
    { VK_UP, L"上" }, { VK_DOWN, L"下" }, { VK_LEFT, L"左" }, { VK_RIGHT, L"右" },
    { VK_NUMPAD0, L"Num 0" }, { VK_NUMPAD1, L"Num 1" }, { VK_NUMPAD2, L"Num 2" }, { VK_NUMPAD3, L"Num 3" },
    { VK_NUMPAD4, L"Num 4" }, { VK_NUMPAD5, L"Num 5" }, { VK_NUMPAD6, L"Num 6" }, { VK_NUMPAD7, L"Num 7" },
    { VK_NUMPAD8, L"Num 8" }, { VK_NUMPAD9, L"Num 9" },
    { VK_ADD, L"Num +" }, { VK_SUBTRACT, L"Num -" }, { VK_MULTIPLY, L"Num *" }, { VK_DIVIDE, L"Num /" },
    { VK_DECIMAL, L"Num ." }, { QUICK_NUM_ENTER, L"Num Enter" },
};
static const int QUICK_TOGGLE_KEY_COUNT = QUICK_SYM_COUNT + 26 + 12 + (int)ARRAYSIZE(g_quickExtraKeys);

static UINT QuickToggleKeyAt(int i) {
    if (i < QUICK_SYM_COUNT) return g_quickSymKeys[i].vk;
    i -= QUICK_SYM_COUNT;
    if (i < 26) return (UINT)('A' + i);
    i -= 26;
    if (i < 12) return (UINT)(VK_F1 + i);
    return g_quickExtraKeys[i - 12].code;
}
static int QuickToggleKeyIndex(UINT code) {
    for (int i = 0; i < QUICK_TOGGLE_KEY_COUNT; i++) if (QuickToggleKeyAt(i) == code) return i;
    return -1;
}
static std::wstring QuickToggleKeyName(UINT code) {
    for (const auto& k : g_quickSymKeys) if (k.vk == code) return std::wstring(1, k.ch);
    for (const auto& k : g_quickExtraKeys) if (k.code == code) return k.name;
    if (code >= VK_F1 && code <= VK_F12) return L"F" + std::to_wstring(code - VK_F1 + 1);
    return std::wstring(1, (wchar_t)code);
}

// 由按鍵事件換算按鍵代碼。數字鍵台在 NumLock 關閉 (或按著 Shift) 時送出的是方向鍵等虛擬鍵碼，
// 與獨立方向鍵區的差別是沒有「延伸鍵」旗標，因此用掃描碼認回 Num 0 ~ 9 與小數點。
static UINT QuickKeyCode(UINT vk, UINT scan, bool extended) {
    if (!extended) {
        switch (scan) {
        case 0x52: return VK_NUMPAD0;
        case 0x4F: return VK_NUMPAD1;
        case 0x50: return VK_NUMPAD2;
        case 0x51: return VK_NUMPAD3;
        case 0x4B: return VK_NUMPAD4;
        case 0x4C: return VK_NUMPAD5;
        case 0x4D: return VK_NUMPAD6;
        case 0x47: return VK_NUMPAD7;
        case 0x48: return VK_NUMPAD8;
        case 0x49: return VK_NUMPAD9;
        case 0x53: return VK_DECIMAL;
        }
    }
    if (vk == VK_RETURN && extended) return QUICK_NUM_ENTER;
    return vk;
}

// 自動名稱：朗讀內容開頭最多 QUICK_NAME_MAX 個字元
static std::wstring QuickAutoNameFrom(const std::wstring& text) {
    std::wstring t = text;
    for (wchar_t& c : t) if (c == L'\r' || c == L'\n' || c == L'\t') c = L' ';
    size_t first = t.find_first_not_of(L' ');
    if (first == std::wstring::npos) return L"";
    t = t.substr(first, QUICK_NAME_MAX);
    if (!t.empty() && t.back() >= 0xD800 && t.back() <= 0xDBFF) t.pop_back();     // 不切開代理對
    while (!t.empty() && t.back() == L' ') t.pop_back();
    return t;
}

static std::wstring QuickHotkeyText(int slot) {
    std::wstring s = g_quickMods[g_quickMod].label;
    s += L"+";
    s += DigitText(slot);
    return s;
}
// 按鈕上顯示的文字：固定為「編號 名稱」，編號 1 ~ 10 (數字鍵 0 是第 10 組)；名稱空白時只顯示編號
static std::wstring QuickLabel(int slot) {
    std::wstring t = std::to_wstring(slot + 1);
    std::wstring name = g_quick[slot].name;
    if (name.empty() && g_quickAutoName) name = QuickAutoNameFrom(g_quick[slot].text);
    if (!name.empty()) t += L" " + name;
    return t;
}

// 按鈕上實際顯示的文字：超出寬度時從尾端截掉 (dc 需已選入按鈕字型)
static std::wstring QuickFitText(HDC dc, std::wstring t, int maxWidth) {
    while (!t.empty()) {
        SIZE sz = { 0, 0 };
        GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &sz);
        if (sz.cx <= maxWidth) break;
        wchar_t last = t.back();
        t.pop_back();
        if (last >= 0xDC00 && last <= 0xDFFF && !t.empty()) t.pop_back();   // 代理對 (emoji 等) 整個移除
    }
    while (!t.empty() && t.back() == L' ') t.pop_back();
    return t;
}

// 以主視窗按鈕的字型與寬度為準；按鈕、浮動面板、編輯頁灰字共用，三處字數才會一致
static std::wstring QuickShownText(int slot, const std::wstring& full) {
    HWND b = hQuickBtn[slot];
    if (!b) return full;
    HDC dc = GetDC(b);
    HGDIOBJ oldFont = SelectObject(dc, g_hFont);
    RECT rc;
    GetClientRect(b, &rc);
    std::wstring t = QuickFitText(dc, full, rc.right - MulDiv(8, GetDpiForWindow(b), 96));
    SelectObject(dc, oldFont);
    ReleaseDC(b, dc);
    return t;
}

static std::wstring TrimWs(const std::wstring& s) {
    size_t b = s.find_first_not_of(L" \t\r\n");
    if (b == std::wstring::npos) return std::wstring();
    size_t e = s.find_last_not_of(L" \t\r\n");
    return s.substr(b, e - b + 1);
}
static std::wstring OneLine(const std::wstring& s) {
    std::wstring r = s;
    for (size_t i = 0; i < r.size(); i++) {
        if (r[i] == L'\r' || r[i] == L'\n' || r[i] == L'\t') r[i] = L' ';
    }
    return r;
}

static std::wstring QuickIniPath() {
    wchar_t path[MAX_PATH * 2] = {};
    GetModuleFileNameW(nullptr, path, (DWORD)ARRAYSIZE(path));
    std::wstring s = path;
    size_t pos = s.find_last_of(L"\\/");
    if (pos != std::wstring::npos) s = s.substr(0, pos + 1);
    return s + QUICK_INI_NAME;
}

static bool ReadWholeFile(const std::wstring& path, std::string& data) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz = {};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart > (1 << 20)) { CloseHandle(h); return false; }
    data.assign((size_t)sz.QuadPart, '\0');
    DWORD got = 0;
    if (sz.QuadPart > 0) ReadFile(h, &data[0], (DWORD)sz.QuadPart, &got, nullptr);
    data.resize(got);
    CloseHandle(h);
    return true;
}

// 讀進來的檔案可能是 UTF-8 (含或不含 BOM) 或 UTF-16 LE (使用者用記事本另存時)
static std::wstring DecodeText(const std::string& raw) {
    if (raw.size() >= 2 && (unsigned char)raw[0] == 0xFF && (unsigned char)raw[1] == 0xFE) {
        return std::wstring((const wchar_t*)(raw.data() + 2), (raw.size() - 2) / 2);
    }
    size_t off = 0;
    if (raw.size() >= 3 && (unsigned char)raw[0] == 0xEF && (unsigned char)raw[1] == 0xBB && (unsigned char)raw[2] == 0xBF) off = 3;
    int n = MultiByteToWideChar(CP_UTF8, 0, raw.data() + off, (int)(raw.size() - off), nullptr, 0);
    std::wstring w((size_t)(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, raw.data() + off, (int)(raw.size() - off), &w[0], n);
    return w;
}
static std::string WideToUtf8(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

static void QuickLoad() {
    for (int i = 0; i < 10; i++) { g_quick[i].name.clear(); g_quick[i].text.clear(); }
    g_quickMod = 0;
    g_quickIntercept = false;
    g_quickToggleVk = VK_OEM_3;
    g_quickAutoName = true;
    g_ovShow = false;
    g_ovX = g_ovY = CW_USEDEFAULT;
    g_ovCols = 5;
    g_ovScale = 100;
    g_ovAlpha = 85;
    g_ovDark = true;
    g_ovHideEmpty = false;
    g_ovHideTitle = false;
    g_ovTakeFocus = false;

    std::string raw;
    if (!ReadWholeFile(QuickIniPath(), raw)) return;
    std::wstring all = DecodeText(raw);

    bool inSection = false;
    size_t i = 0;
    while (i < all.size()) {
        size_t e = all.find(L'\n', i);
        if (e == std::wstring::npos) e = all.size();
        std::wstring line = TrimWs(all.substr(i, e - i));
        i = e + 1;
        if (line.empty() || line[0] == L';' || line[0] == L'#') continue;
        if (line[0] == L'[') { inSection = (_wcsicmp(line.c_str(), L"[QuickPhrases]") == 0); continue; }
        if (!inSection) continue;

        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring key = TrimWs(line.substr(0, eq));
        std::wstring val = TrimWs(line.substr(eq + 1));

        if (_wcsicmp(key.c_str(), L"Modifier") == 0) {
            for (int m = 0; m < QUICK_MOD_COUNT; m++) {
                if (_wcsicmp(val.c_str(), g_quickMods[m].iniName) == 0) g_quickMod = m;
            }
        } else if (_wcsnicmp(key.c_str(), L"Overlay", 7) == 0) {
            const wchar_t* k = key.c_str() + 7;
            int v = _wtoi(val.c_str());
            auto oneOf = [v](std::initializer_list<int> list) { for (int x : list) if (x == v) return true; return false; };
            if (_wcsicmp(k, L"Show") == 0) g_ovShow = (v != 0);
            else if (_wcsicmp(k, L"X") == 0) g_ovX = v;
            else if (_wcsicmp(k, L"Y") == 0) g_ovY = v;
            else if (_wcsicmp(k, L"Columns") == 0) { if (oneOf({ 5, 2, 1 })) g_ovCols = v; }
            else if (_wcsicmp(k, L"Scale") == 0) { if (v >= 50 && v <= 200) g_ovScale = v; }
            else if (_wcsicmp(k, L"Opacity") == 0) { if (oneOf({ 100, 85, 70, 50 })) g_ovAlpha = v; }
            else if (_wcsicmp(k, L"Dark") == 0) g_ovDark = (v != 0);
            else if (_wcsicmp(k, L"HideEmpty") == 0) g_ovHideEmpty = (v != 0);
            else if (_wcsicmp(k, L"HideTitle") == 0) g_ovHideTitle = (v != 0);
            else if (_wcsicmp(k, L"TakeFocus") == 0) g_ovTakeFocus = (v != 0);
        } else if (_wcsicmp(key.c_str(), L"InterceptHotkeys") == 0) {
            g_quickIntercept = (val == L"1");
        } else if (_wcsicmp(key.c_str(), L"ToggleKey") == 0) {
            UINT vk = (UINT)_wtoi(val.c_str());
            if (QuickToggleKeyIndex(vk) >= 0) g_quickToggleVk = vk;
        } else if (_wcsicmp(key.c_str(), L"AutoName") == 0) {
            g_quickAutoName = (val != L"0");
        } else if (key.size() > 4 && _wcsnicmp(key.c_str(), L"Name", 4) == 0) {
            int n = _wtoi(key.c_str() + 4);
            if (n >= 1 && n <= 10) {
                g_quick[n - 1].name = val;
                if (g_quick[n - 1].name.size() > QUICK_NAME_MAX) g_quick[n - 1].name.resize(QUICK_NAME_MAX);
            }
        } else if (key.size() > 4 && _wcsnicmp(key.c_str(), L"Text", 4) == 0) {
            int n = _wtoi(key.c_str() + 4);
            if (n >= 1 && n <= 10) g_quick[n - 1].text = val;
        }
    }
}

static bool QuickSave() {
    std::wstring w;
    w += L"; 快速語音設定 (UTF-8)。Modifier：CtrlAlt / CtrlShift / Ctrl / Alt / AltShift；InterceptHotkeys：1 = 攔截快捷鍵；ToggleKey：開關浮動面板的按鍵代碼；AutoName：1 = 自動按鈕名稱\r\n";
    w += L"[QuickPhrases]\r\n";
    w += L"Modifier=" + std::wstring(g_quickMods[g_quickMod].iniName) + L"\r\n";
    w += std::wstring(L"InterceptHotkeys=") + (g_quickIntercept ? L"1" : L"0") + L"\r\n";
    w += L"ToggleKey=" + std::to_wstring(g_quickToggleVk) + L"\r\n";
    w += std::wstring(L"AutoName=") + (g_quickAutoName ? L"1" : L"0") + L"\r\n";
    for (int i = 0; i < 10; i++) {
        w += L"Name" + std::to_wstring(i + 1) + L"=" + OneLine(g_quick[i].name) + L"\r\n";
        w += L"Text" + std::to_wstring(i + 1) + L"=" + OneLine(g_quick[i].text) + L"\r\n";
    }
    auto put = [&w](const wchar_t* key, int v) { w += std::wstring(key) + L"=" + std::to_wstring(v) + L"\r\n"; };
    put(L"OverlayShow", g_ovShow ? 1 : 0);
    if (g_ovX != CW_USEDEFAULT && g_ovY != CW_USEDEFAULT) { put(L"OverlayX", g_ovX); put(L"OverlayY", g_ovY); }
    put(L"OverlayColumns", g_ovCols);
    put(L"OverlayScale", g_ovScale);
    put(L"OverlayOpacity", g_ovAlpha);
    put(L"OverlayDark", g_ovDark ? 1 : 0);
    put(L"OverlayHideEmpty", g_ovHideEmpty ? 1 : 0);
    put(L"OverlayHideTitle", g_ovHideTitle ? 1 : 0);
    put(L"OverlayTakeFocus", g_ovTakeFocus ? 1 : 0);
    std::string utf8 = WideToUtf8(w);

    HANDLE h = CreateFileW(QuickIniPath().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    static const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
    DWORD wr = 0;
    BOOL ok = WriteFile(h, bom, 3, &wr, nullptr);
    if (ok) ok = WriteFile(h, utf8.data(), (DWORD)utf8.size(), &wr, nullptr);
    CloseHandle(h);
    return ok != FALSE;
}

// 更新按鈕上的文字與分類框標題 (按鈕文字中的 & 要跳脫，避免被當成快速鍵底線)
static void QuickUpdateButtons() {
    for (int i = 0; i < 10; i++) {
        if (!hQuickBtn[i]) continue;
        std::wstring label = QuickShownText(i, QuickLabel(i));
        std::wstring esc;
        for (size_t k = 0; k < label.size(); k++) {
            esc += label[k];
            if (label[k] == L'&') esc += L'&';
        }
        SetWindowTextW(hQuickBtn[i], esc.c_str());
        EnableWindow(hQuickBtn[i], g_quick[i].text.empty() ? FALSE : TRUE);     // 未設定的組別反灰
    }
    if (hQuickGroup) {
        std::wstring title = L"快速語音 (" + std::wstring(g_quickMods[g_quickMod].label) + L"+1 ~ 0，" + g_quickMods[g_quickMod].label + L"+" + QuickToggleKeyName(g_quickToggleVk) + L" 開關浮動面板)";
        SetWindowTextW(hQuickGroup, title.c_str());
        // 標題文字長度改變時，重繪群組框所在區域，避免殘影
        HWND parent = GetParent(hQuickGroup);
        RECT rc;
        GetWindowRect(hQuickGroup, &rc);
        MapWindowPoints(nullptr, parent, (POINT*)&rc, 2);
        InvalidateRect(parent, &rc, TRUE);
    }
    OverlayRefresh();
}

// 正在朗讀的快速語音按鈕：用「預設按鈕」樣式 (藍色邊框) 標示，與「開始發話」按鈕相同；結束後恢復一般樣式
void QuickSyncActiveButton() {
    for (int i = 0; i < 10; i++) {
        if (!hQuickBtn[i]) continue;
        bool active = (g_quickSlot == i && g_isSpeaking);
        bool isDef = ((GetWindowLongPtrW(hQuickBtn[i], GWL_STYLE) & BS_TYPEMASK) == BS_DEFPUSHBUTTON);
        if (active != isDef) {
            SendMessage(hQuickBtn[i], BM_SETSTYLE, active ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON, TRUE);
        }
    }
    if (g_ovHwnd) InvalidateRect(g_ovHwnd, nullptr, FALSE);
}

// ----------------------------------------------------------------------------
// 快捷鍵偵測：低階鍵盤掛鉤 (WH_KEYBOARD_LL)。比 RegisterHotKey 更能在遊戲中運作。
//   - 掛鉤回呼必須很快回傳，所以只投遞訊息 (WM_QUICK_KEY)，實際朗讀交給主視窗處理
//   - 「攔截快捷鍵」未勾選 (預設) 時，按鍵照常傳給遊戲或其他程式；勾選則由本程式吃掉這組按鍵
//   - 只有內容不是空白的組別會觸發；組合鍵 + 開關按鍵用來開關浮動面板
// ----------------------------------------------------------------------------
HHOOK g_quickHook = nullptr;
static HWND g_quickMainWnd = nullptr;
static DWORD g_quickHookError = 0;
static bool g_quickKeyDown[10] = {};          // 這個數字鍵是否按著 (用來忽略按住不放的自動重複)
static bool g_quickKeySwallowed[10] = {};     // 這次按下是否已被我們吃掉 (放開時也要吃掉)

static bool g_quickToggleDown = false;        // 開關面板按鍵的按住狀態 (忽略自動重複)
static bool g_quickToggleSwallowed = false;
static bool g_quickFakeShiftUp = false;       // NumLock 開啟時按 Shift+數字鍵台，系統會插入假的「放開 Shift」

static bool QuickModifiersDown() {
    const QuickModDef& m = g_quickMods[g_quickMod];
    bool c = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    bool a = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    bool sh = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0 || g_quickFakeShiftUp;
    return c == m.ctrl && a == m.alt && sh == m.shift;
}

static int QuickSlotFromVk(DWORD vk) {
    if (vk >= '1' && vk <= '9') return (int)(vk - '1');
    if (vk == '0') return 9;
    return -1;
}

static LRESULT CALLBACK QuickKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION) {
        const KBDLLHOOKSTRUCT* kb = (const KBDLLHOOKSTRUCT*)lParam;
        if (kb->vkCode == VK_SHIFT || kb->vkCode == VK_LSHIFT || kb->vkCode == VK_RSHIFT) {
            // 假的 Shift 事件掃描碼帶有 0x200
            g_quickFakeShiftUp = (kb->scanCode & 0x200) && (wParam == WM_KEYUP || wParam == WM_SYSKEYUP);
        }
        if (QuickKeyCode(kb->vkCode, kb->scanCode, (kb->flags & LLKHF_EXTENDED) != 0) == g_quickToggleVk) {   // 開關浮動面板
            if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) {
                if (g_quickToggleDown && !QuickModifiersDown()) g_quickToggleDown = false;
                if (g_quickToggleDown) {
                    if (g_quickToggleSwallowed) return 1;
                } else if (!g_qeHwnd && QuickModifiersDown()) {
                    g_quickToggleDown = true;
                    g_quickToggleSwallowed = g_quickIntercept;
                    PostMessageW(g_quickMainWnd, WM_QUICK_KEY, QUICK_KEY_OVERLAY, 0);
                    if (g_quickIntercept) return 1;
                }
            } else if (g_quickToggleDown) {
                bool swallowed = g_quickToggleSwallowed;
                g_quickToggleDown = g_quickToggleSwallowed = false;
                if (swallowed) return 1;
            }
        }
        int slot = QuickSlotFromVk(kb->vkCode);          // 只處理主鍵盤區的數字鍵 (不含數字鍵台)
        if (slot >= 0) {        // 不排除模擬輸入：Parsec 等遠端控制送來的按鍵也要能觸發
            bool down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
            bool up = (wParam == WM_KEYUP || wParam == WM_SYSKEYUP);
            if (down) {
                if (g_quickKeyDown[slot] && !QuickModifiersDown()) {
                    g_quickKeyDown[slot] = false;        // 修飾鍵已放開卻沒收到放開事件：當作新的一次
                    g_quickKeySwallowed[slot] = false;
                }
                if (g_quickKeyDown[slot]) {
                    if (g_quickKeySwallowed[slot]) return 1;     // 自動重複：沿用上次的處理方式
                } else if (!g_qeHwnd && !g_quick[slot].text.empty() && QuickModifiersDown()) {
                    g_quickKeyDown[slot] = true;
                    g_quickKeySwallowed[slot] = g_quickIntercept;
                    PostMessageW(g_quickMainWnd, WM_QUICK_KEY, (WPARAM)slot, 0);
                    if (g_quickIntercept) return 1;
                }
            } else if (up && g_quickKeyDown[slot]) {
                bool swallowed = g_quickKeySwallowed[slot];
                g_quickKeyDown[slot] = false;
                g_quickKeySwallowed[slot] = false;
                if (swallowed) return 1;
            }
        }
    }
    return CallNextHookEx(g_quickHook, nCode, wParam, lParam);
}

static void QuickRemoveHook() {
    if (g_quickHook) {
        UnhookWindowsHookEx(g_quickHook);
        g_quickHook = nullptr;
    }
    for (int i = 0; i < 10; i++) { g_quickKeyDown[i] = false; g_quickKeySwallowed[i] = false; }
    g_quickToggleDown = g_quickToggleSwallowed = false;
    g_quickFakeShiftUp = false;
}

// 依目前設定安裝或移除掛鉤；回傳 false 表示需要掛鉤卻安裝失敗 (此時快捷鍵退回只在程式視窗內有效)
static bool QuickUpdateHook(HWND hwnd) {
    if (!g_quickHook) {
        g_quickMainWnd = hwnd;
        g_quickHook = SetWindowsHookExW(WH_KEYBOARD_LL, QuickKeyboardProc, GetModuleHandleW(nullptr), 0);
        if (!g_quickHook) {
            g_quickHookError = GetLastError();
            return false;
        }
    }
    return true;
}

// 朗讀快速語音：同一組在朗讀途中再按一次 = 停止；按另一組 = 中斷並改念新的
void QuickSpeak(int slot) {
    if (slot < 0 || slot > 9) return;
    const std::wstring& text = g_quick[slot].text;
    if (text.empty()) return;

    if (g_isSpeaking && g_quickSlot == slot) {
        StopAllSpeech();
        return;
    }
    if (StartSpeakText(text, false)) {
        g_quickSlot = slot;
        QuickSyncActiveButton();    // 正在朗讀的按鈕加上藍框 (與「開始發話」按鈕相同的預設按鈕樣式)
    }
}

// 程式視窗內的快捷鍵 (鍵盤掛鉤安裝失敗時的備援)；有處理則回傳 true
bool QuickHandleKey(const MSG& msg) {
    if (msg.message != WM_KEYDOWN && msg.message != WM_SYSKEYDOWN) return false;
    if (msg.lParam & 0x40000000) return false;                 // 按住不放的自動重複
    const QuickModDef& tm = g_quickMods[g_quickMod];
    if (QuickKeyCode((UINT)msg.wParam, (UINT)((msg.lParam >> 16) & 0xFF), (msg.lParam & 0x01000000) != 0) == g_quickToggleVk && ((GetKeyState(VK_CONTROL) & 0x8000) != 0) == tm.ctrl &&
        ((GetKeyState(VK_MENU) & 0x8000) != 0) == tm.alt && ((GetKeyState(VK_SHIFT) & 0x8000) != 0) == tm.shift) {
        SendMessageW(g_ovMainWnd, WM_QUICK_KEY, QUICK_KEY_OVERLAY, 0);
        return true;
    }
    int slot = -1;
    if (msg.wParam >= '1' && msg.wParam <= '9') slot = (int)(msg.wParam - '1');
    else if (msg.wParam == '0') slot = 9;
    if (slot < 0 || g_quick[slot].text.empty()) return false;

    const QuickModDef& m = g_quickMods[g_quickMod];
    bool c = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    bool a = (GetKeyState(VK_MENU) & 0x8000) != 0;
    bool sh = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    if (c != m.ctrl || a != m.alt || sh != m.shift) return false;

    QuickSpeak(slot);
    return true;
}

static std::wstring g_quickTipText;
static const wchar_t* QuickTipText(int slot) {
    g_quickTipText = L"[" + QuickHotkeyText(slot) + L"] ";
    if (!g_quick[slot].name.empty()) g_quickTipText += g_quick[slot].name + L"\n";
    g_quickTipText += g_quick[slot].text.empty() ? std::wstring(L"（未設定）") : g_quick[slot].text;
    return g_quickTipText.c_str();
}
static const wchar_t* QuickTipFor(HWND src) {
    for (int i = 0; i < 10; i++) {
        if (hQuickBtn[i] == src) return QuickTipText(i);
    }
    return L"";
}

// ============================================================================
// 快速語音浮動面板：置頂、不搶焦點的自繪視窗
//   - WS_EX_NOACTIVATE：點按鈕時，遊戲或其他程式仍是作用中視窗
//   - 拖曳標題列移動；右鍵選單調整配色／版面／大小／透明度；Ctrl+滾輪縮放
// ----------------------------------------------------------------------------
static const int OV_SCALES[] = { 50, 75, 100, 125, 150, 200 };
static const int OV_ALPHAS[] = { 100, 85, 70, 50 };
static const int OV_COLS[]   = { 5, 2, 1 };
enum { OV_HIT_NONE = -1, OV_HIT_CLOSE = 10 };
enum { OVM_DARK = 1, OVM_LIGHT, OVM_FOCUS, OVM_HIDE_TITLE, OVM_HIDE, OVM_EDIT, OVM_CLOSE, OVM_COLS = 100, OVM_ALPHA = 300, OVM_SCALE = 1000 };     // OVM_SCALE + 百分比
static const UINT_PTR OV_TIMER_TOP = 1;

static RECT g_ovBtn[10];            // 各組按鈕位置 (隱藏的組別為空矩形)
static RECT g_ovClose;
static int  g_ovTitleH = 24;
static int  g_ovHover = OV_HIT_NONE;
static int  g_ovPressed = OV_HIT_NONE;
static bool g_ovDragging = false;
static const int OV_SCALE_MIN = 50, OV_SCALE_MAX = 200;
enum { OVE_LEFT = 1, OVE_TOP = 2, OVE_RIGHT = 4, OVE_BOTTOM = 8 };
static int  g_ovResizing = 0;       // 正在拖曳的邊 (OVE_*)
static RECT g_ovResizeRect = {};    // 開始調整時的視窗位置
static POINT g_ovResizeFrom = {};   // 開始調整時的游標位置
static int  g_ovResizeScale = 100;  // 開始調整時的比例
static bool g_ovMenuOpen = false;
static POINT g_ovDragOff = {};
static HWND g_ovTip = nullptr;

static int OvPx(int v) {
    return MulDiv(v, (int)GetDpiForWindow(g_ovHwnd) * g_ovScale, 96 * 100);
}

// 依設定重新計算面板大小與按鈕位置，並確保面板留在螢幕範圍內
static void OverlayRefresh() {
    if (!g_ovHwnd) return;
    int count = 0;
    for (int i = 0; i < 10; i++) {
        SetRectEmpty(&g_ovBtn[i]);
        if (!g_ovHideEmpty || !g_quick[i].text.empty()) count++;
    }
    int cols = (count < g_ovCols) ? count : g_ovCols;

    int bw = OvPx(88), bh = OvPx(28), gap = OvPx(4), pad = OvPx(8);
    int minPad = MulDiv(9, GetDpiForWindow(g_ovHwnd), 96);
    if (pad < minPad) pad = minPad;
    g_ovTitleH = g_ovHideTitle ? 0 : OvPx(24);
    int w, h;
    if (count == 0) {
        w = OvPx(196);
        h = g_ovTitleH + pad * 2 + bh;
    } else {
        int rows = (count + cols - 1) / cols;
        w = pad * 2 + cols * bw + (cols - 1) * gap + 2;
        h = g_ovTitleH + pad * 2 + rows * bh + (rows - 1) * gap + 2;
        int k = 0;
        for (int i = 0; i < 10; i++) {
            if (g_ovHideEmpty && g_quick[i].text.empty()) continue;
            int x = 1 + pad + (k % cols) * (bw + gap);
            int y = 1 + g_ovTitleH + pad + (k / cols) * (bh + gap);
            SetRect(&g_ovBtn[i], x, y, x + bw, y + bh);
            k++;
        }
    }
    if (g_ovHideTitle) SetRectEmpty(&g_ovClose);
    else SetRect(&g_ovClose, w - g_ovTitleH - 1, 1, w - 1, 1 + g_ovTitleH);

    if (g_ovResizing) {
        // 調整大小中：固定對邊不動
        g_ovX = (g_ovResizing & OVE_LEFT) ? g_ovResizeRect.right - w : g_ovResizeRect.left;
        g_ovY = (g_ovResizing & OVE_TOP) ? g_ovResizeRect.bottom - h : g_ovResizeRect.top;
        SetWindowPos(g_ovHwnd, HWND_TOPMOST, g_ovX, g_ovY, w, h, SWP_NOACTIVATE);
    } else if (!g_ovDragging) {
        RECT want = { g_ovX, g_ovY, g_ovX + w, g_ovY + h };
        MONITORINFO mi = { sizeof(mi) };
        GetMonitorInfoW(MonitorFromRect(&want, MONITOR_DEFAULTTONEAREST), &mi);
        int x = g_ovX, y = g_ovY;
        if (x + w > mi.rcMonitor.right) x = mi.rcMonitor.right - w;
        if (y + h > mi.rcMonitor.bottom) y = mi.rcMonitor.bottom - h;
        if (x < mi.rcMonitor.left) x = mi.rcMonitor.left;
        if (y < mi.rcMonitor.top) y = mi.rcMonitor.top;
        SetWindowPos(g_ovHwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
    }
    if (g_ovTip) {
        for (int i = 0; i < 10; i++) {
            TOOLINFOW ti = {};
            ti.cbSize = sizeof(ti);
            ti.hwnd = g_ovHwnd;
            ti.uId = (UINT_PTR)i;
            ti.rect = g_ovBtn[i];
            SendMessage(g_ovTip, TTM_NEWTOOLRECTW, 0, (LPARAM)&ti);
        }
    }
    InvalidateRect(g_ovHwnd, nullptr, FALSE);
}

static void OvFill(HDC dc, const RECT& rc, COLORREF color) {
    SetDCBrushColor(dc, color);
    FillRect(dc, &rc, (HBRUSH)GetStockObject(DC_BRUSH));
}

static void OvFrame(HDC dc, RECT rc, COLORREF color, int thick) {
    SetDCBrushColor(dc, color);
    for (int i = 0; i < thick; i++) {
        FrameRect(dc, &rc, (HBRUSH)GetStockObject(DC_BRUSH));
        InflateRect(&rc, -1, -1);
    }
}

static void OvPaint(HWND hwnd) {
    struct Theme { COLORREF bg, bar, line, fg, btn, bd, hov, dbg, dbd, dfg, acc; };
    static const Theme light = { RGB(240,240,240), RGB(225,225,225), RGB(122,122,122), RGB(0,0,0),
        RGB(225,225,225), RGB(173,173,173), RGB(229,241,251), RGB(204,204,204), RGB(191,191,191), RGB(131,131,131), RGB(0,120,215) };
    static const Theme dark = { RGB(32,32,32), RGB(45,45,45), RGB(85,85,85), RGB(242,242,242),
        RGB(51,51,51), RGB(90,90,90), RGB(64,64,64), RGB(40,40,40), RGB(58,58,58), RGB(109,109,109), RGB(76,194,255) };
    const Theme& t = g_ovDark ? dark : light;

    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    HDC dc = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HGDIOBJ oldBmp = SelectObject(dc, bmp);
    HFONT font = CreateFontW(OvPx(18), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft JhengHei UI");
    HGDIOBJ oldFont = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);

    OvFill(dc, rc, t.bg);
    if (!g_ovHideTitle) {
        RECT bar = { 1, 1, rc.right - 1, 1 + g_ovTitleH };
        OvFill(dc, bar, t.bar);
        SetTextColor(dc, t.fg);
        RECT title = { OvPx(8), bar.top, g_ovClose.left, bar.bottom };
        DrawTextW(dc, L"≡ 快速語音", -1, &title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        if (g_ovHover == OV_HIT_CLOSE) {
            OvFill(dc, g_ovClose, RGB(232, 17, 35));
            SetTextColor(dc, RGB(255, 255, 255));
        }
        RECT close = g_ovClose;
        DrawTextW(dc, L"✕", -1, &close, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    bool any = false;
    for (int i = 0; i < 10; i++) {
        RECT b = g_ovBtn[i];
        if (IsRectEmpty(&b)) continue;
        any = true;
        bool off = g_quick[i].text.empty();
        bool playing = (g_quickSlot == i && g_isSpeaking);
        OvFill(dc, b, off ? t.dbg : (g_ovHover == i ? t.hov : t.btn));
        if (playing) OvFrame(dc, b, t.acc, OvPx(2) < 2 ? 2 : OvPx(2));
        else OvFrame(dc, b, off ? t.dbd : t.bd, 1);
        SetTextColor(dc, off ? t.dfg : t.fg);
        std::wstring label = QuickShownText(i, QuickLabel(i));
        DrawTextW(dc, label.c_str(), -1, &b, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    if (!any) {
        RECT hint = { 1, 1 + g_ovTitleH, rc.right - 1, rc.bottom - 1 };
        SetTextColor(dc, t.dfg);
        DrawTextW(dc, L"尚未設定快速語音", -1, &hint, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    OvFrame(dc, rc, t.line, 1);

    BitBlt(hdc, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldFont);
    SelectObject(dc, oldBmp);
    DeleteObject(font);
    DeleteObject(bmp);
    DeleteDC(dc);
    EndPaint(hwnd, &ps);
}

static int OvHitTest(POINT pt) {
    if (PtInRect(&g_ovClose, pt)) return OV_HIT_CLOSE;
    for (int i = 0; i < 10; i++) {
        if (PtInRect(&g_ovBtn[i], pt) && !g_quick[i].text.empty()) return i;
    }
    return OV_HIT_NONE;
}

// 游標位在哪一個可調整大小的邊 (面板用戶區座標)
static int OvEdgeAt(POINT pt) {
    if (PtInRect(&g_ovClose, pt)) return 0;
    UINT dpi = GetDpiForWindow(g_ovHwnd);
    int band = MulDiv(4, dpi, 96), corner = MulDiv(10, dpi, 96);
    RECT rc;
    GetClientRect(g_ovHwnd, &rc);
    bool l = pt.x < corner, r = pt.x >= rc.right - corner;
    bool t = pt.y < corner, b = pt.y >= rc.bottom - corner;
    if ((l || r) && (t || b)) return (l ? OVE_LEFT : OVE_RIGHT) | (t ? OVE_TOP : OVE_BOTTOM);
    if (pt.x < band) return OVE_LEFT;
    if (pt.x >= rc.right - band) return OVE_RIGHT;
    if (pt.y < band) return OVE_TOP;
    if (pt.y >= rc.bottom - band) return OVE_BOTTOM;
    return 0;
}

static LPCWSTR OvEdgeCursor(int e) {
    if (e == (OVE_LEFT | OVE_TOP) || e == (OVE_RIGHT | OVE_BOTTOM)) return IDC_SIZENWSE;
    if (e == (OVE_RIGHT | OVE_TOP) || e == (OVE_LEFT | OVE_BOTTOM)) return IDC_SIZENESW;
    if (e & (OVE_LEFT | OVE_RIGHT)) return IDC_SIZEWE;
    if (e) return IDC_SIZENS;
    return IDC_ARROW;
}

static void OvSetScale(int scale) {
    if (scale < OV_SCALE_MIN) scale = OV_SCALE_MIN;
    if (scale > OV_SCALE_MAX) scale = OV_SCALE_MAX;
    if (scale == g_ovScale) return;
    g_ovScale = scale;
    OverlayRefresh();
}

// 依游標位移換算比例 (長寬一起等比例縮放)；拖角落時取變化較大的方向
static void OvResizeTo(POINT cur) {
    double w = g_ovResizeRect.right - g_ovResizeRect.left, h = g_ovResizeRect.bottom - g_ovResizeRect.top;
    double dx = cur.x - g_ovResizeFrom.x, dy = cur.y - g_ovResizeFrom.y;
    if (g_ovResizing & OVE_LEFT) dx = -dx;
    if (g_ovResizing & OVE_TOP) dy = -dy;
    double rx = (g_ovResizing & (OVE_LEFT | OVE_RIGHT)) ? dx / w : 0.0;
    double ry = (g_ovResizing & (OVE_TOP | OVE_BOTTOM)) ? dy / h : 0.0;
    double r = (fabs(rx) > fabs(ry)) ? rx : ry;
    OvSetScale((int)(g_ovResizeScale * (1.0 + r) + 0.5));
}

static void OverlayApplyAlpha() {
    if (g_ovHwnd) SetLayeredWindowAttributes(g_ovHwnd, 0, (BYTE)(g_ovAlpha * 255 / 100), LWA_ALPHA);
}

static HWND g_ovPrevFg = nullptr;       // 取得焦點前的前景視窗

// 面板開啟時，主視窗的「浮動面板」按鈕加藍框
static void OverlaySyncMainButton() {
    HWND b = GetDlgItem(g_ovMainWnd, IDC_QUICK_OVERLAY);
    if (b) SendMessage(b, BM_SETSTYLE, g_ovHwnd ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON, TRUE);
}

static void OverlayClose() {
    g_ovShow = false;
    QuickSave();
    if (g_ovHwnd && GetForegroundWindow() == g_ovHwnd && g_ovPrevFg && IsWindow(g_ovPrevFg)) SetForegroundWindow(g_ovPrevFg);
    g_ovPrevFg = nullptr;
    if (g_ovHwnd) DestroyWindow(g_ovHwnd);
}

static const UINT_PTR OV_TIMER_FOCUS = 2;

static void OvForceForeground(HWND hwnd) {
    HWND fg = GetForegroundWindow();
    DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    bool attach = fgThread && fgThread != GetCurrentThreadId() && AttachThreadInput(GetCurrentThreadId(), fgThread, TRUE);
    SetForegroundWindow(hwnd);
    if (attach) AttachThreadInput(GetCurrentThreadId(), fgThread, FALSE);
}

// 游標離開面板後把焦點還給原本的視窗
static void OvCheckFocusReturn(HWND hwnd) {
    if (g_ovMenuOpen || g_ovDragging || g_ovResizing) return;
    POINT pt;
    RECT rc;
    GetCursorPos(&pt);
    GetWindowRect(hwnd, &rc);
    bool mine = (GetForegroundWindow() == hwnd);
    if (mine && PtInRect(&rc, pt)) return;
    if (mine && g_ovPrevFg && IsWindow(g_ovPrevFg)) SetForegroundWindow(g_ovPrevFg);
    g_ovPrevFg = nullptr;
    KillTimer(hwnd, OV_TIMER_FOCUS);
}

static void OvShowMenu(HWND hwnd, POINT screen) {
    HMENU menu = CreatePopupMenu();
    HMENU mTheme = CreatePopupMenu(), mCols = CreatePopupMenu(), mScale = CreatePopupMenu(), mAlpha = CreatePopupMenu();

    AppendMenuW(mTheme, MF_STRING, OVM_DARK, L"深色");
    AppendMenuW(mTheme, MF_STRING, OVM_LIGHT, L"淺色");
    CheckMenuRadioItem(mTheme, OVM_DARK, OVM_LIGHT, g_ovDark ? OVM_DARK : OVM_LIGHT, MF_BYCOMMAND);
    for (int i = 0; i < (int)ARRAYSIZE(OV_COLS); i++) {
        std::wstring s = std::to_wstring(OV_COLS[i]) + L"欄";
        AppendMenuW(mCols, MF_STRING | (g_ovCols == OV_COLS[i] ? MF_CHECKED : 0), OVM_COLS + i, s.c_str());
    }
    // 固定選項；目前比例不在其中時，依大小順序插入一項
    std::vector<int> scales(OV_SCALES, OV_SCALES + ARRAYSIZE(OV_SCALES));
    size_t at = 0;
    while (at < scales.size() && scales[at] < g_ovScale) at++;
    if (at == scales.size() || scales[at] != g_ovScale) scales.insert(scales.begin() + at, g_ovScale);
    for (int v : scales) {
        std::wstring s = std::to_wstring(v) + L"%";
        AppendMenuW(mScale, MF_STRING | (g_ovScale == v ? MF_CHECKED : 0), OVM_SCALE + v, s.c_str());
    }
    for (int i = 0; i < (int)ARRAYSIZE(OV_ALPHAS); i++) {
        std::wstring s = std::to_wstring(OV_ALPHAS[i]) + L"%";
        AppendMenuW(mAlpha, MF_STRING | (g_ovAlpha == OV_ALPHAS[i] ? MF_CHECKED : 0), OVM_ALPHA + i, s.c_str());
    }
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)mTheme, L"配色");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)mCols, L"版面");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)mScale, L"大小");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)mAlpha, L"不透明度");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (g_ovTakeFocus ? MF_CHECKED : 0), OVM_FOCUS, L"滑鼠移入時取得焦點");
    AppendMenuW(menu, MF_STRING | (g_ovHideTitle ? MF_CHECKED : 0), OVM_HIDE_TITLE, L"隱藏標題");
    AppendMenuW(menu, MF_STRING | (g_ovHideEmpty ? MF_CHECKED : 0), OVM_HIDE, L"隱藏未設定的按鈕");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, OVM_EDIT, L"快速語音編輯...");
    AppendMenuW(menu, MF_STRING, OVM_CLOSE, L"關閉面板");

    // 選單要在點到外面時自動收起，需暫時取得前景；結束後把前景還給原本的視窗
    HWND prev = GetForegroundWindow();
    OvForceForeground(hwnd);
    g_ovMenuOpen = true;
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, 0, hwnd, nullptr);
    g_ovMenuOpen = false;
    PostMessageW(hwnd, WM_NULL, 0, 0);
    if (cmd == OVM_EDIT) {
        // 切到主視窗並開啟編輯頁 (此時面板仍在前景，才能把前景交給主視窗)
        DestroyMenu(menu);
        g_ovPrevFg = nullptr;
        if (IsIconic(g_ovMainWnd)) ShowWindow(g_ovMainWnd, SW_RESTORE);
        SetForegroundWindow(g_ovMainWnd);
        PostMessageW(g_ovMainWnd, WM_COMMAND, MAKEWPARAM(IDC_QUICK_EDIT, BN_CLICKED), 0);
        return;
    }
    if (prev && prev != hwnd && GetForegroundWindow() == hwnd) SetForegroundWindow(prev);
    DestroyMenu(menu);      // 子選單一併釋放
    if (!cmd) return;

    if (cmd == OVM_CLOSE) { OverlayClose(); return; }
    if (cmd == OVM_DARK || cmd == OVM_LIGHT) g_ovDark = (cmd == OVM_DARK);
    else if (cmd == OVM_FOCUS) g_ovTakeFocus = !g_ovTakeFocus;
    else if (cmd == OVM_HIDE_TITLE) g_ovHideTitle = !g_ovHideTitle;
    else if (cmd == OVM_HIDE) g_ovHideEmpty = !g_ovHideEmpty;
    else if (cmd >= OVM_SCALE) g_ovScale = cmd - OVM_SCALE;
    else if (cmd >= OVM_ALPHA) g_ovAlpha = OV_ALPHAS[cmd - OVM_ALPHA];
    else if (cmd >= OVM_COLS) g_ovCols = OV_COLS[cmd - OVM_COLS];
    OverlayApplyAlpha();
    OverlayRefresh();
    QuickSave();
}

// 低階掛鉤以「最後安裝的最先收到」排序。遊戲或防護程式若較晚安裝且不往下傳，
// 本程式就收不到；因此前景視窗改變後重新安裝 (當下、2 秒後、5 秒後)。
static void RefreshHooksTick(HWND hwnd) {
    static HWND last = nullptr;
    static int age = 100;
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    if (fg && fg != last && pid != GetCurrentProcessId()) { last = fg; age = 0; }
    if (age > 5) return;
    if (age == 0 || age == 2 || age == 5) {
        bool held = g_quickToggleDown;
        for (bool k : g_quickKeyDown) held = held || k;
        if (g_quickHook && !held) {
            HHOOK fresh = SetWindowsHookExW(WH_KEYBOARD_LL, QuickKeyboardProc, GetModuleHandleW(nullptr), 0);
            if (fresh) { UnhookWindowsHookEx(g_quickHook); g_quickHook = fresh; }
        }
    }
    age++;
}

static LRESULT CALLBACK OverlayProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
    switch (msg) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_PAINT:
        OvPaint(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN: {
        if (g_ovTip) SendMessage(g_ovTip, TTM_POP, 0, 0);
        SetCapture(hwnd);
        if (int edge = OvEdgeAt(pt)) {              // 外緣：調整大小
            g_ovResizing = edge;
            GetWindowRect(hwnd, &g_ovResizeRect);
            GetCursorPos(&g_ovResizeFrom);
            g_ovResizeScale = g_ovScale;
            g_ovPressed = OV_HIT_NONE;
            SetCursor(LoadCursorW(nullptr, OvEdgeCursor(edge)));
            return 0;
        }
        g_ovPressed = OvHitTest(pt);
        if (g_ovPressed == OV_HIT_NONE) {           // 標題列、按鈕周圍的邊框與空位：開始拖曳
            g_ovDragging = true;
            g_ovDragOff = pt;
        }
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            POINT cur;
            GetCursorPos(&cur);
            ScreenToClient(hwnd, &cur);
            SetCursor(LoadCursorW(nullptr, OvEdgeCursor(OvEdgeAt(cur))));
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE: {
        if (g_ovResizing) {
            POINT cur;
            GetCursorPos(&cur);
            OvResizeTo(cur);
            return 0;
        }
        if (g_ovDragging) {
            POINT cur;
            GetCursorPos(&cur);
            g_ovX = cur.x - g_ovDragOff.x;
            g_ovY = cur.y - g_ovDragOff.y;
            SetWindowPos(hwnd, nullptr, g_ovX, g_ovY, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        if (g_ovTakeFocus && !g_ovMenuOpen && GetForegroundWindow() != hwnd) {
            g_ovPrevFg = GetForegroundWindow();
            OvForceForeground(hwnd);
            SetTimer(hwnd, OV_TIMER_FOCUS, 100, nullptr);
        }
        int hit = OvHitTest(pt);
        if (hit != g_ovHover) {
            g_ovHover = hit;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&tme);
        return 0;
    }
    case WM_MOUSELEAVE:
        g_ovHover = OV_HIT_NONE;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_LBUTTONUP: {
        int pressed = g_ovPressed;
        bool dragged = g_ovDragging || g_ovResizing;
        g_ovPressed = OV_HIT_NONE;
        g_ovDragging = false;
        g_ovResizing = 0;
        ReleaseCapture();
        if (dragged) {
            OverlayRefresh();       // 拉回螢幕範圍內
            RECT r;
            GetWindowRect(hwnd, &r);
            g_ovX = r.left;
            g_ovY = r.top;
            QuickSave();
        } else if (pressed != OV_HIT_NONE && pressed == OvHitTest(pt)) {
            if (pressed == OV_HIT_CLOSE) OverlayClose();
            else PostMessageW(g_ovMainWnd, WM_QUICK_KEY, (WPARAM)pressed, 0);    // 與快捷鍵走同一條路
        }
        return 0;
    }
    case WM_CAPTURECHANGED:
        g_ovDragging = false;
        g_ovResizing = 0;
        g_ovPressed = OV_HIT_NONE;
        return 0;
    case WM_RBUTTONUP:
        ClientToScreen(hwnd, &pt);
        OvShowMenu(hwnd, pt);
        return 0;
    case WM_MOUSEWHEEL: {
        if (!(GET_KEYSTATE_WPARAM(wParam) & MK_CONTROL) && !(GetAsyncKeyState(VK_CONTROL) & 0x8000)) return 0;
        static int wheel = 0;                       // 觸控板等高解析滾輪：累積滿一格才調整
        wheel += GET_WHEEL_DELTA_WPARAM(wParam);
        int steps = wheel / WHEEL_DELTA;
        wheel %= WHEEL_DELTA;
        if (steps) {
            OvSetScale(g_ovScale + steps);           // 每格 1%
            QuickSave();
        }
        return 0;
    }
    case WM_NOTIFY: {
        NMHDR* nm = (NMHDR*)lParam;
        if (nm && nm->code == TTN_GETDISPINFOW && nm->idFrom < 10) {
            NMTTDISPINFOW* di = (NMTTDISPINFOW*)lParam;
            di->lpszText = (LPWSTR)QuickTipText((int)nm->idFrom);
            return 0;
        }
        break;
    }
    case WM_TIMER:
        if (wParam == OV_TIMER_FOCUS) { OvCheckFocusReturn(hwnd); return 0; }
        // 有些全螢幕視窗也會置頂，定時把面板排回最上層 (選單或提示顯示中則略過)
        if (wParam == OV_TIMER_TOP && !g_ovMenuOpen && !(g_ovTip && IsWindowVisible(g_ovTip))) {
            SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        return 0;
    case WM_DPICHANGED:
    case WM_DISPLAYCHANGE:
        OverlayRefresh();
        return 0;
    case WM_CLOSE:
        OverlayClose();
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, OV_TIMER_TOP);
        g_ovHwnd = nullptr;
        g_ovTip = nullptr;          // 提示視窗是面板的附屬視窗，會一起銷毀
        g_ovHover = g_ovPressed = OV_HIT_NONE;
        g_ovDragging = false;
        g_ovResizing = 0;
        OverlaySyncMainButton();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void OverlayShow() {
    if (g_ovHwnd) return;
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = OverlayProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"SapiQuickOverlayWnd";
        RegisterClassW(&wc);
        registered = true;
    }
    if (g_ovX == CW_USEDEFAULT || g_ovY == CW_USEDEFAULT) {     // 第一次開啟：主螢幕上方偏中
        g_ovX = GetSystemMetrics(SM_CXSCREEN) / 2 - 240;
        g_ovY = 40;
    }
    g_ovHwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
        L"SapiQuickOverlayWnd", L"快速語音", WS_POPUP, g_ovX, g_ovY, 10, 10, nullptr, nullptr, hInst, nullptr);
    if (!g_ovHwnd) return;

    g_ovTip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, g_ovHwnd, nullptr, nullptr, nullptr);
    SendMessage(g_ovTip, TTM_SETMAXTIPWIDTH, 0, MulDiv(320, GetDpiForWindow(g_ovHwnd), 96));
    for (int i = 0; i < 10; i++) {
        TOOLINFOW ti = {};
        ti.cbSize = sizeof(ti);
        ti.uFlags = TTF_SUBCLASS;
        ti.hwnd = g_ovHwnd;
        ti.uId = (UINT_PTR)i;
        ti.lpszText = LPSTR_TEXTCALLBACKW;
        SendMessage(g_ovTip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
    }

    g_ovShow = true;
    OverlayApplyAlpha();
    OverlayRefresh();
    ShowWindow(g_ovHwnd, SW_SHOWNOACTIVATE);
    SetTimer(g_ovHwnd, OV_TIMER_TOP, 1000, nullptr);
    OverlaySyncMainButton();
}

// ----------------------------------------------------------------------------
// 快速語音編輯視窗 (強制回應視窗：開啟時主視窗停用)
// ----------------------------------------------------------------------------
static HWND g_qeName[10] = {}, g_qeText[10] = {}, g_qeLabel[10] = {};
static HWND g_qeMod = nullptr, g_qeGlobalChk = nullptr;
static HWND g_qeKey = nullptr, g_qeKeyLabel = nullptr, g_qeAutoChk = nullptr;
static HWND g_qeKeyWarn = nullptr;

// Ctrl+Alt+Delete 與 Ctrl+Alt+Num . 由 Windows 保留，程式收不到
static bool QuickIsReservedCombo(int mod, UINT code) {
    if (mod < 0 || mod >= QUICK_MOD_COUNT) return false;
    const QuickModDef& m = g_quickMods[mod];
    return m.ctrl && m.alt && !m.shift && (code == VK_DELETE || code == VK_DECIMAL);
}
static const int IDC_QE_TOGGLE_KEY = 3901, IDC_QE_AUTONAME = 3902;

// 名稱框的灰色提示：「編號」，勾選自動名稱時再加上朗讀內容開頭
static void QuickEditUpdateCue(int slot) {
    if (!g_qeAutoChk || slot < 0 || slot > 9) return;
    std::wstring cue = std::to_wstring(slot + 1);
    if (SendMessage(g_qeAutoChk, BM_GETCHECK, 0, 0) == BST_CHECKED) {
        wchar_t buf[1024] = {};
        GetWindowTextW(g_qeText[slot], buf, (int)ARRAYSIZE(buf));
        std::wstring name = QuickAutoNameFrom(buf);
        if (!name.empty()) cue = QuickShownText(slot, cue + L" " + name);
    }
    SendMessage(g_qeName[slot], EM_SETCUEBANNER, TRUE, (LPARAM)cue.c_str());
}

static void QuickEditUpdateLabels() {
    int sel = (int)SendMessage(g_qeMod, CB_GETCURSEL, 0, 0);
    if (sel < 0 || sel >= QUICK_MOD_COUNT) sel = 0;
    for (int i = 0; i < 10; i++) {
        std::wstring t = g_quickMods[sel].label;
        t += L"+";
        t += DigitText(i);
        SetWindowTextW(g_qeLabel[i], t.c_str());
    }
    int key = (int)SendMessage(g_qeKey, CB_GETCURSEL, 0, 0);
    if (key >= 0) {
        std::wstring t = g_quickMods[sel].label;
        t += L"+" + QuickToggleKeyName(QuickToggleKeyAt(key));
        SetWindowTextW(g_qeKeyLabel, t.c_str());
    }
    bool reserved = key >= 0 && QuickIsReservedCombo(sel, QuickToggleKeyAt(key));
    ShowWindow(g_qeKeyWarn, reserved ? SW_SHOW : SW_HIDE);
    EnableWindow(GetDlgItem(g_qeHwnd, IDOK), !reserved);
}

// 依預覽狀態更新編輯視窗的預覽按鈕：預覽中的那一列顯示「■ 停止預覽」，其餘顯示「♪ 預覽聲音」
void QuickEditSyncPreview() {
    if (!g_qeHwnd) return;
    for (int i = 0; i < 10; i++) {
        if (!g_qePreview[i]) continue;
        bool active = g_isPreviewing && g_qePreviewSlot == i;
        SetWindowTextW(g_qePreview[i], active ? L"■ 停止預覽" : L"♪ 預覽聲音");
    }
}

// 朗讀內容為空白的列，預覽按鈕反灰；內容被清空時，若正在預覽這一列就一併停止
static void QuickEditUpdatePreviewEnabled(int slot) {
    if (slot < 0 || slot > 9 || !g_qeText[slot] || !g_qePreview[slot]) return;
    wchar_t buf[1024] = {};
    GetWindowTextW(g_qeText[slot], buf, (int)ARRAYSIZE(buf));
    BOOL enable = TrimWs(buf).empty() ? FALSE : TRUE;
    if (!enable && g_isPreviewing && g_qePreviewSlot == slot) StopPreview();
    EnableWindow(g_qePreview[slot], enable);
}

// 預覽：用「編輯框裡目前的文字」(尚未儲存也可以)，只播放到本地喇叭；預覽中再按同一列 = 停止預覽
static void QuickEditPreview(int slot) {
    if (g_isPreviewing && g_qePreviewSlot == slot) {
        StopPreview();
        g_qePreviewSlot = -1;
        QuickEditSyncPreview();
        return;
    }
    wchar_t buf[1024] = {};
    GetWindowTextW(g_qeText[slot], buf, (int)ARRAYSIZE(buf));
    std::wstring text = TrimWs(buf);
    if (text.empty()) return;
    g_qePreviewSlot = slot;                       // 先記下是哪一列，StartPreviewText 內部更新按鈕時才會顯示在正確的列
    if (!StartPreviewText(text, false)) g_qePreviewSlot = -1;
    QuickEditSyncPreview();
}

static void QuickEditApply(HWND hwnd) {
    for (int i = 0; i < 10; i++) {
        wchar_t buf[1024] = {};
        GetWindowTextW(g_qeName[i], buf, (int)ARRAYSIZE(buf));
        g_quick[i].name = TrimWs(buf);
        if (g_quick[i].name.size() > QUICK_NAME_MAX) g_quick[i].name.resize(QUICK_NAME_MAX);
        buf[0] = L'\0';
        GetWindowTextW(g_qeText[i], buf, (int)ARRAYSIZE(buf));
        g_quick[i].text = TrimWs(buf);
    }
    int sel = (int)SendMessage(g_qeMod, CB_GETCURSEL, 0, 0);
    if (sel >= 0 && sel < QUICK_MOD_COUNT) g_quickMod = sel;
    g_quickIntercept = (SendMessage(g_qeGlobalChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
    g_quickAutoName = (SendMessage(g_qeAutoChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
    int key = (int)SendMessage(g_qeKey, CB_GETCURSEL, 0, 0);
    if (key >= 0) g_quickToggleVk = QuickToggleKeyAt(key);

    if (g_isPreviewing) StopPreview();
    if (g_isSpeaking && g_quickSlot >= 0) StopAllSpeech();

    if (!QuickSave()) {
        std::wstring msg = L"無法寫入設定檔，這次的修改只在程式執行期間有效：\n" + QuickIniPath() +
                           L"\n\n請確認 exe 所在的資料夾可以寫入 (例如不要放在需要系統管理員權限的位置)。";
        MessageBoxW(hwnd, msg.c_str(), L"儲存失敗", MB_ICONWARNING);
    }

    bool hookOk = QuickUpdateHook(GetParent(hEditText));
    QuickUpdateButtons();
    if (!hookOk) {
        std::wstring msg = L"無法安裝鍵盤掛鉤 (錯誤碼 " + std::to_wstring(g_quickHookError) +
                           L")，快捷鍵目前只能在程式視窗內使用；仍可用按鈕朗讀。";
        MessageBoxW(hwnd, msg.c_str(), L"快捷鍵無法使用", MB_ICONWARNING);
    }
    DestroyWindow(hwnd);
}

static LRESULT CALLBACK QuickEditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);
        if (id >= IDC_QE_TEXT_BASE && id < IDC_QE_TEXT_BASE + 10 && code == EN_CHANGE) {
            QuickEditUpdatePreviewEnabled(id - IDC_QE_TEXT_BASE);
            QuickEditUpdateCue(id - IDC_QE_TEXT_BASE);
            return 0;
        }
        if (id >= IDC_QE_PREVIEW_BASE && id < IDC_QE_PREVIEW_BASE + 10 && code == BN_CLICKED) {
            QuickEditPreview(id - IDC_QE_PREVIEW_BASE);
            return 0;
        }
        if ((id == IDC_QE_MOD || id == IDC_QE_TOGGLE_KEY) && code == CBN_SELCHANGE) { QuickEditUpdateLabels(); return 0; }
        if (id == IDC_QE_AUTONAME && code == BN_CLICKED) {
            for (int i = 0; i < 10; i++) QuickEditUpdateCue(i);
            return 0;
        }
        if (id == IDOK) {
            if (IsWindowEnabled(GetDlgItem(hwnd, IDOK))) QuickEditApply(hwnd);     // 保留組合時 Enter 也無效
            return 0;
        }
        if (id == IDCANCEL) {
            if (g_isPreviewing) StopPreview();
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }
    case WM_CTLCOLORSTATIC:
        if ((HWND)lParam == g_qeKeyWarn) {
            SetTextColor((HDC)wParam, RGB(200, 0, 0));
            SetBkMode((HDC)wParam, TRANSPARENT);
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }
        break;
    case DM_GETDEFID:           // 讓 IsDialogMessage 知道 Enter 對應「確定」
        return MAKELONG(IDOK, DC_HASDEFID);
    case WM_CLOSE:
        if (g_isPreviewing) StopPreview();
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        g_qeHwnd = nullptr;
        g_qePreviewSlot = -1;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ShowQuickEditor(HWND owner) {
    if (g_qeHwnd) { SetForegroundWindow(g_qeHwnd); return; }

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = QuickEditProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"SapiQuickEditWnd";
        RegisterClassW(&wc);
        registered = true;
    }

    int dpi = (int)GetDpiForWindow(owner);
    auto S2 = [&](int v) { return MulDiv(v, dpi, 96); };

    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    RECT rc = { 0, 0, S2(710), S2(548) };                       // 客戶區大小
    AdjustWindowRectExForDpi(&rc, style, FALSE, 0, (UINT)dpi);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    RECT ro;
    GetWindowRect(owner, &ro);
    int x = ro.left + ((ro.right - ro.left) - w) / 2;
    int y = ro.top + ((ro.bottom - ro.top) - h) / 2;
    if (y < 0) y = 0;

    g_qeHwnd = CreateWindowExW(0, L"SapiQuickEditWnd", L"快速語音編輯", style, x, y, w, h, owner, nullptr, hInst, nullptr);
    if (!g_qeHwnd) return;
    HWND hw = g_qeHwnd;
    for (int i = 0; i < 10; i++) g_qePreview[i] = nullptr;    // 清掉上一次開啟留下的舊控制項代碼
    g_qeAutoChk = nullptr;

    auto Label = [&](const wchar_t* text, int lx, int ly, int lw, int lh, int id = 0) {
        HWND c = CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE, S2(lx), S2(ly), S2(lw), S2(lh), hw, (HMENU)(INT_PTR)id, hInst, nullptr);
        SendMessage(c, WM_SETFONT, (WPARAM)g_hFont, TRUE);
        return c;
    };
    auto Edit = [&](int ex, int ey, int ew, int id, int limit) {
        HWND c = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
            S2(ex), S2(ey), S2(ew), S2(28), hw, (HMENU)(INT_PTR)id, hInst, nullptr);
        SendMessage(c, WM_SETFONT, (WPARAM)g_hFont, TRUE);
        SendMessage(c, EM_LIMITTEXT, (WPARAM)limit, 0);
        return c;
    };

    Label(L"快捷鍵", 16, 10, 100, 22);
    Label(L"按鈕名稱", 170, 10, 124, 22);
    Label(L"朗讀內容", 298, 10, 284, 22);

    for (int i = 0; i < 10; i++) {
        int ry = 36 + i * 34;
        g_qeLabel[i] = Label(L"", 16, ry + 4, 150, 22, IDC_QE_LABEL_BASE + i);
        g_qeName[i] = Edit(170, ry, 120, IDC_QE_NAME_BASE + i, (int)QUICK_NAME_MAX);
        g_qeText[i] = Edit(298, ry, 284, IDC_QE_TEXT_BASE + i, 500);
        SetWindowTextW(g_qeName[i], g_quick[i].name.c_str());
        SetWindowTextW(g_qeText[i], g_quick[i].text.c_str());
        HWND pv = CreateWindowW(L"BUTTON", L"♪ 預覽聲音", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
            S2(590), S2(ry), S2(104), S2(28), hw, (HMENU)(INT_PTR)(IDC_QE_PREVIEW_BASE + i), hInst, nullptr);
        SendMessage(pv, WM_SETFONT, (WPARAM)g_hFont, TRUE);
        g_qePreview[i] = pv;
    }

    // 第 10 組下方：開關浮動面板的按鍵
    g_qeKeyLabel = Label(L"", 16, 380, 152, 22);
    Label(L"開關浮動面板", 172, 380, 120, 22);
    g_qeKey = CreateWindowW(L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
        S2(298), S2(376), S2(130), S2(300), hw, (HMENU)(INT_PTR)IDC_QE_TOGGLE_KEY, hInst, nullptr);
    SendMessage(g_qeKey, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    for (int k = 0; k < QUICK_TOGGLE_KEY_COUNT; k++)
        SendMessage(g_qeKey, CB_ADDSTRING, 0, (LPARAM)QuickToggleKeyName(QuickToggleKeyAt(k)).c_str());
    SendMessage(g_qeKey, CB_SETCURSEL, QuickToggleKeyIndex(g_quickToggleVk), 0);
    g_qeKeyWarn = Label(L"此組合由 Windows 保留，無法使用", 440, 380, 260, 22);

    g_qeAutoChk = CreateWindowW(L"BUTTON", L"按鈕名稱空白時，自動使用朗讀內容的前幾個文字當作按鈕名稱",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
        S2(16), S2(412), S2(628), S2(24), hw, (HMENU)(INT_PTR)IDC_QE_AUTONAME, hInst, nullptr);
    SendMessage(g_qeAutoChk, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    SendMessage(g_qeAutoChk, BM_SETCHECK, g_quickAutoName ? BST_CHECKED : BST_UNCHECKED, 0);
    for (int i = 0; i < 10; i++) QuickEditUpdateCue(i);

    Label(L"快捷鍵組合:", 16, 446, 110, 22);
    g_qeMod = CreateWindowW(L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
        S2(130), S2(442), S2(170), S2(200), hw, (HMENU)(INT_PTR)IDC_QE_MOD, hInst, nullptr);
    SendMessage(g_qeMod, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    for (int m = 0; m < QUICK_MOD_COUNT; m++) SendMessage(g_qeMod, CB_ADDSTRING, 0, (LPARAM)g_quickMods[m].label);
    SendMessage(g_qeMod, CB_SETCURSEL, g_quickMod, 0);

    g_qeGlobalChk = CreateWindowW(L"BUTTON", L"攔截快捷鍵 (其他程式不會收到按鍵)", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
        S2(316), S2(444), S2(290), S2(24), hw, (HMENU)(INT_PTR)IDC_QE_GLOBAL, hInst, nullptr);
    SendMessage(g_qeGlobalChk, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    SendMessage(g_qeGlobalChk, BM_SETCHECK, g_quickIntercept ? BST_CHECKED : BST_UNCHECKED, 0);

    Label(L"內容空白的組別不會觸發快捷鍵；同一組在朗讀途中再按一次會停止。", 16, 478, 588, 22);

    HWND ok = CreateWindowW(L"BUTTON", L"確定", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        S2(510), S2(506), S2(90), S2(32), hw, (HMENU)(INT_PTR)IDOK, hInst, nullptr);
    SendMessage(ok, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    HWND cancel = CreateWindowW(L"BUTTON", L"取消", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        S2(606), S2(506), S2(90), S2(32), hw, (HMENU)(INT_PTR)IDCANCEL, hInst, nullptr);
    SendMessage(cancel, WM_SETFONT, (WPARAM)g_hFont, TRUE);

    QuickEditUpdateLabels();
    g_qePreviewSlot = -1;
    for (int i = 0; i < 10; i++) QuickEditUpdatePreviewEnabled(i);     // 內容空白的列，預覽按鈕反灰

    EnableWindow(owner, FALSE);
    ShowWindow(hw, SW_SHOW);
    SetFocus(g_qeText[0]);

    // 自己的訊息迴圈：IsDialogMessage 提供 Tab 切換、Enter = 確定、Esc = 取消
    MSG m;
    for (;;) {
        if (!g_qeHwnd) break;
        BOOL r = GetMessageW(&m, nullptr, 0, 0);
        if (r == 0) { PostQuitMessage((int)m.wParam); break; }
        if (r < 0) break;
        if (!g_qeHwnd || !IsDialogMessageW(g_qeHwnd, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
}

// ============================================================================
// 文字輸入框子類別處理：Enter 觸發開始/停止切換、Shift+Enter 換行
// ============================================================================
LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                  UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    if (msg == WM_KEYDOWN && wParam == VK_RETURN) {
        if ((GetKeyState(VK_SHIFT) & 0x8000) == 0) {
            HWND hMain = GetParent(hwnd);
            SendMessage(hMain, WM_COMMAND, MAKEWPARAM(IDC_BTN_SPEAK_STOP, BN_CLICKED), 0);
            return 0;
        }
    } else if (msg == WM_CHAR && wParam == VK_RETURN) {
        if ((GetKeyState(VK_SHIFT) & 0x8000) == 0) {
            return 0;
        }
    } else if (msg == WM_KEYDOWN && wParam == 'A' &&
               (GetKeyState(VK_CONTROL) & 0x8000) &&
               !(GetKeyState(VK_SHIFT) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000)) {
        // Ctrl+A：全選 (多行 EDIT 控制項本身不支援這個快捷鍵)
        SendMessage(hwnd, EM_SETSEL, 0, -1);
        return 0;
    } else if (msg == WM_CHAR && wParam == 0x01) {
        // Ctrl+A 產生的控制字元，吃掉以免發出提示音
        return 0;
    } else if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, EditSubclassProc, uIdSubclass);
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

// ============================================================================
// 處理 SAPI 事件 (字詞反白與朗讀結束偵測)
// ============================================================================
void HandleSapiEvents() {
    if (!g_pVoiceMain) return;

    SPEVENT eventItem;
    memset(&eventItem, 0, sizeof(SPEVENT));

    bool ampStartPlayback = false;

    while (g_pVoiceMain->GetEvents(1, &eventItem, nullptr) == S_OK) {
        if (g_ampPhase != AMP_IDLE) {
            // 音量放大模式：合成階段只蒐集事件，等播放時再依進度反白；播放階段忽略 voice 的事件
            if (g_ampPhase == AMP_SYNTH && eventItem.ulStreamNum == g_ampStreamNum) {
                if (eventItem.eEventId == SPEI_WORD_BOUNDARY) {
                    AmpEvent ev;
                    ev.offset = eventItem.ullAudioStreamOffset;
                    ev.charPos = (ULONG)eventItem.lParam;
                    ev.charLen = (ULONG)eventItem.wParam;
                    g_ampEvents.push_back(ev);
                } else if (eventItem.eEventId == SPEI_END_INPUT_STREAM) {
                    g_ampEndOffset = eventItem.ullAudioStreamOffset;
                    ampStartPlayback = true;
                }
            }
        }
        else if (eventItem.eEventId == SPEI_WORD_BOUNDARY) {
        	  if (g_isSpeaking && g_highlightEdit) {
                ULONG charPos = (ULONG)eventItem.lParam;
                ULONG charLen = (ULONG)eventItem.wParam;
                SendMessage(hEditText, EM_SETSEL, (WPARAM)charPos, (LPARAM)(charPos + charLen));
                SendMessage(hEditText, EM_SCROLLCARET, 0, 0);
            }
        }
        else if (eventItem.eEventId == SPEI_END_INPUT_STREAM) {
            if (g_isSpeaking) {
                SetSpeakingState(false);
            }
        }

        if (eventItem.elParamType == SPET_LPARAM_IS_POINTER ||
            eventItem.elParamType == SPET_LPARAM_IS_STRING) {
            CoTaskMemFree((void*)eventItem.lParam);
        } else if (eventItem.elParamType == SPET_LPARAM_IS_TOKEN ||
                   eventItem.elParamType == SPET_LPARAM_IS_OBJECT) {
            ((IUnknown*)eventItem.lParam)->Release();
        }
        memset(&eventItem, 0, sizeof(SPEVENT));
    }

    if (ampStartPlayback) AmpStartPlayback();
}

// 處理本地監聽 voice 的事件：只負責「預覽」的字詞反白與播放結束偵測，其餘事件一律丟棄
void HandleMonitorEvents() {
    if (!g_pVoiceMonitor) return;

    SPEVENT eventItem;
    memset(&eventItem, 0, sizeof(SPEVENT));

    while (g_pVoiceMonitor->GetEvents(1, &eventItem, nullptr) == S_OK) {
        // 只處理「預覽」的事件；正式發話時監聽 voice 的事件由主 voice 負責反白，這裡忽略
        bool isPreviewEvent = g_isPreviewing && eventItem.ulStreamNum == g_previewStreamNum;

        if (isPreviewEvent && g_highlightEdit && eventItem.eEventId == SPEI_WORD_BOUNDARY) {
            // 預覽時也反白目前朗讀的字詞 (與正式發話相同)
            ULONG charPos = (ULONG)eventItem.lParam;
            ULONG charLen = (ULONG)eventItem.wParam;
            SendMessage(hEditText, EM_SETSEL, (WPARAM)charPos, (LPARAM)(charPos + charLen));
            SendMessage(hEditText, EM_SCROLLCARET, 0, 0);
        }
        else if (isPreviewEvent && eventItem.eEventId == SPEI_END_INPUT_STREAM) {
            SetPreviewState(false);
        }

        if (eventItem.elParamType == SPET_LPARAM_IS_POINTER ||
            eventItem.elParamType == SPET_LPARAM_IS_STRING) {
            CoTaskMemFree((void*)eventItem.lParam);
        } else if (eventItem.elParamType == SPET_LPARAM_IS_TOKEN ||
                   eventItem.elParamType == SPET_LPARAM_IS_OBJECT) {
            ((IUnknown*)eventItem.lParam)->Release();
        }
        memset(&eventItem, 0, sizeof(SPEVENT));
    }
}

// ============================================================================
// 音訊裝置異動通知：裝置新增/移除/停用/預設裝置變更時，通知主視窗延後重新整理清單
// (回呼在其他執行緒執行，這裡只投遞訊息，不做任何 UI 或音訊操作)
// ============================================================================
class CDeviceNotifier : public IMMNotificationClient {
    LONG m_ref;
    HWND m_hwnd;
    void Notify() { PostMessageW(m_hwnd, WM_AUDIO_DEVICES_CHANGED, 0, 0); }
public:
    explicit CDeviceNotifier(HWND hwnd) : m_ref(1), m_hwnd(hwnd) {}

    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&m_ref); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return (ULONG)r;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
            *ppv = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { Notify(); return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { Notify(); return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { Notify(); return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) override { Notify(); return S_OK; }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }
};

IMMDeviceEnumerator* g_pDevEnum = nullptr;
CDeviceNotifier* g_pNotifier = nullptr;

// ============================================================================
// 下拉選單 (擁有者繪製)：選取欄與清單項目都用白底，不使用預設的灰底
// ============================================================================
void DrawComboItem(const DRAWITEMSTRUCT* dis) {
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    bool inEdit = (dis->itemState & ODS_COMBOBOXEDIT) != 0;      // 下拉選單關閉時的選取欄
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    bool highlight = !inEdit && (dis->itemState & ODS_SELECTED) != 0;   // 只有展開的清單才反白

    COLORREF bg = highlight ? GetSysColor(COLOR_HIGHLIGHT) : GetSysColor(COLOR_WINDOW);
    COLORREF fg = disabled ? GetSysColor(COLOR_GRAYTEXT)
                           : (highlight ? GetSysColor(COLOR_HIGHLIGHTTEXT) : GetSysColor(COLOR_WINDOWTEXT));

    HBRUSH hbr = CreateSolidBrush(bg);
    FillRect(hdc, &rc, hbr);
    DeleteObject(hbr);

    if ((int)dis->itemID >= 0) {
        int len = (int)SendMessage(dis->hwndItem, CB_GETLBTEXTLEN, dis->itemID, 0);
        if (len > 0) {
            std::wstring text(len + 1, L'\0');
            SendMessage(dis->hwndItem, CB_GETLBTEXT, dis->itemID, (LPARAM)&text[0]);
            text.resize(len);

            int pad = MulDiv(6, GetDpiForWindow(dis->hwndItem), 96);
            RECT rt = rc;
            rt.left += pad;
            rt.right -= pad;
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, fg);
            DrawTextW(hdc, text.c_str(), -1, &rt, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        }
    }

    if ((dis->itemState & ODS_FOCUS) && !(dis->itemState & ODS_NOFOCUSRECT)) {
        DrawFocusRect(hdc, &rc);
    }
}

// ============================================================================
// 即時音量橫條繪製：細長圓角直條，左黃右綠，未亮的為灰色 (雙緩衝避免閃爍)
// ============================================================================
void DrawLevelMeter(const DRAWITEMSTRUCT* dis) {
    RECT rc = dis->rcItem;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    HDC mem = CreateCompatibleDC(dis->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, w, h);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);

    RECT rcAll = { 0, 0, w, h };
    FillRect(mem, &rcAll, GetSysColorBrush(COLOR_BTNFACE));

    UINT dpi = GetDpiForWindow(dis->hwndItem);
    int barW = MulDiv(5, dpi, 96);
    int gap = MulDiv(4, dpi, 96);
    int pitch = barW + gap;
    int count = (w + gap) / pitch;
    if (count < 1) count = 1;
    int lit = (int)(g_meterLevel * count + 0.5f);

    HGDIOBJ oldPen = SelectObject(mem, GetStockObject(NULL_PEN));
    for (int i = 0; i < count; i++) {
        COLORREF c;
        if (i < lit) {
            // 左 (橘黃) -> 右 (綠) 的漸層，顏色依條的位置固定
            float t = (count > 1) ? (float)i / (float)(count - 1) : 0.0f;
            int r = (int)(250 + (110 - 250) * t);
            int g = (int)(190 + (175 - 190) * t);
            int b = (int)(70 + (70 - 70) * t);
            c = RGB(r, g, b);
        } else {
            c = RGB(200, 200, 206);   // 未亮
        }
        HBRUSH br = CreateSolidBrush(c);
        HGDIOBJ oldBr = SelectObject(mem, br);
        int x = i * pitch;
        RoundRect(mem, x, 0, x + barW + 1, h + 1, barW, barW);
        SelectObject(mem, oldBr);
        DeleteObject(br);
    }
    SelectObject(mem, oldPen);

    BitBlt(dis->hDC, rc.left, rc.top, w, h, mem, 0, 0, SRCCOPY);

    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

// ============================================================================
// 視窗訊息處理函式
// ============================================================================
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        UINT dpi = GetDpiForWindow(hwnd);
        auto S = [&](int val) { return MulDiv(val, dpi, 96); };

        HFONT hFont = CreateFontW(S(18), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft JhengHei UI");
        g_hFont = hFont;

        auto MakeLabel = [&](const wchar_t* text, int x, int y, int w, int h, int id = 0) {
            HWND hCtrl = CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE,
                S(x), S(y), S(w), S(h), hwnd, (HMENU)(INT_PTR)id, nullptr, nullptr);
            SendMessage(hCtrl, WM_SETFONT, (WPARAM)hFont, TRUE);
            return hCtrl;
        };

        // 版面 (96 DPI 邏輯像素；客戶區 608 x 774)
        //   分類框：左緣 14、寬 580 (左右外邊距各 14)，框與框之間距 12，距視窗上緣 12
        //   內容區：左緣 30、寬 548 (分類框內邊界 16)；第一列控制項距分類框上緣 26，最後一列距下緣 16

        // 分類框 (群組框)：先建立，讓它們位於最底層，不遮住裡面的控制項
        auto MakeGroup = [&](const wchar_t* title, int x, int y, int w, int h) {
            HWND hGroup = CreateWindowW(L"BUTTON", title, WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
                S(x), S(y), S(w), S(h), hwnd, nullptr, nullptr, nullptr);
            SendMessage(hGroup, WM_SETFONT, (WPARAM)hFont, TRUE);
            return hGroup;
        };

        // 下拉選單：擁有者繪製 (白底)，選取欄與清單項目高度皆為 24
        auto MakeCombo = [&](int id, int x, int y, int w) {
            HWND hCombo = CreateWindowW(L"COMBOBOX", nullptr,
                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL,
                S(x), S(y), S(w), S(200), hwnd, (HMENU)(INT_PTR)id, nullptr, nullptr);
            SendMessage(hCombo, WM_SETFONT, (WPARAM)hFont, TRUE);
            SendMessage(hCombo, CB_SETITEMHEIGHT, (WPARAM)-1, S(24));
            return hCombo;
        };

        MakeGroup(L"目標輸出裝置",      14,  12, 580, 165);
        MakeGroup(L"同時在本地監聽",    14, 189, 580, 100);
        MakeGroup(L"SAPI 發音人",       14, 301, 580, 135);
        hQuickGroup = MakeGroup(L"快速語音", 14, 448, 580, 102);
        MakeGroup(L"輸入要朗讀的文字",  14, 562, 580, 144);

        // ---- 分類框 1：目標輸出裝置 ----
        // 「僅顯示虛擬麥克風」：靠左，勾選框與下方下拉選單的左緣對齊
        hChkVirtual = CreateWindowW(L"BUTTON", L"僅顯示虛擬麥克風 (如 CABLE Input)",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
            S(30), S(38), S(340), S(24), hwnd, (HMENU)IDC_CHK_VIRTUAL, nullptr, nullptr);
        SendMessage(hChkVirtual, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessage(hChkVirtual, BM_SETCHECK, BST_CHECKED, 0);

        hComboDevices = MakeCombo(IDC_COMBO_DEVICES, 30, 68, 348);

        hBtnEnable = CreateWindowW(L"BUTTON", L"啟用裝置", WS_CHILD | WS_VISIBLE | WS_DISABLED,
            S(388), S(67), S(90), S(28), hwnd, (HMENU)IDC_BTN_ENABLE, nullptr, nullptr);
        SendMessage(hBtnEnable, WM_SETFONT, (WPARAM)hFont, TRUE);

        HWND hBtnRefresh = CreateWindowW(L"BUTTON", L"重新整理", WS_CHILD | WS_VISIBLE,
            S(488), S(67), S(90), S(28), hwnd, (HMENU)IDC_BTN_REFRESH, nullptr, nullptr);
        SendMessage(hBtnRefresh, WM_SETFONT, (WPARAM)hFont, TRUE);

        // 虛擬麥克風音量與靜音 (對應 Windows「錄製 → CABLE Output → 內容 → 等級」)
        // 標籤寬度依「最長的可能文字」量測；滑桿從標籤右側 10 之後開始，一直延伸到
        // 距「靜音」勾選框 (x=499) 左側 10 的位置，填滿這一列中間的空間
        const wchar_t* micTexts[] = {
            L"虛擬麥克風音量: --",     L"虛擬麥克風音量: 100",     L"虛擬麥克風音量: 無對應麥克風",
            L"虛擬麥克風音量: 無法讀取", L"虛擬麥克風音量: 無法存取", L"虛擬麥克風音量: 未選擇",
            L"虛擬麥克風音量: 不適用",   L"虛擬麥克風音量: 未啟用"
        };
        HDC hdcMic = GetDC(hwnd);
        HGDIOBJ hOldMicFont = SelectObject(hdcMic, hFont);
        int micLabelW = 0;
        for (const wchar_t* t : micTexts) {
            SIZE sz = { 0, 0 };
            GetTextExtentPoint32W(hdcMic, t, lstrlenW(t), &sz);
            if (sz.cx > micLabelW) micLabelW = sz.cx;
        }
        SelectObject(hdcMic, hOldMicFont);
        ReleaseDC(hwnd, hdcMic);
        micLabelW += S(4);
        int micSliderX = S(30) + micLabelW + S(10);
        int micSliderW = S(489) - micSliderX;

        hLabelMicVol = CreateWindowW(L"STATIC", L"虛擬麥克風音量: --", WS_CHILD | WS_VISIBLE,
            S(30), S(110), micLabelW, S(22), hwnd, (HMENU)IDC_LABEL_MICVOL, nullptr, nullptr);
        SendMessage(hLabelMicVol, WM_SETFONT, (WPARAM)hFont, TRUE);
        hSliderMicVol = CreateWindowW(TRACKBAR_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | WS_DISABLED | TBS_AUTOTICKS,
            micSliderX, S(104), micSliderW, S(35), hwnd, (HMENU)IDC_SLIDER_MICVOL, nullptr, nullptr);
        SendMessage(hSliderMicVol, TBM_SETRANGE, TRUE, MAKELONG(0, 100));
        SendMessage(hSliderMicVol, TBM_SETTICFREQ, 10, 0);
        SendMessage(hSliderMicVol, TBM_SETPOS, TRUE, 100);

        hChkMicMute = CreateWindowW(L"BUTTON", L"靜音", WS_CHILD | WS_VISIBLE | WS_DISABLED | BS_AUTOCHECKBOX,
            S(499), S(109), S(79), S(24), hwnd, (HMENU)IDC_CHK_MIC_MUTE, nullptr, nullptr);
        SendMessage(hChkMicMute, WM_SETFONT, (WPARAM)hFont, TRUE);

        // 即時音量橫條 (顯示虛擬麥克風目前收到的音量)
        hLevelMeter = CreateWindowW(L"STATIC", nullptr, WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
            S(30), S(145), S(548), S(16), hwnd, (HMENU)IDC_LEVEL_METER, nullptr, nullptr);

        // ---- 分類框 2：同時在本地監聽 ----
        hChkMonitor = CreateWindowW(L"BUTTON", L"啟用本地監聽 (只列喇叭/耳機)",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
            S(30), S(215), S(340), S(24), hwnd, (HMENU)IDC_CHK_MONITOR, nullptr, nullptr);
        SendMessage(hChkMonitor, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessage(hChkMonitor, BM_SETCHECK, BST_CHECKED, 0);

        hComboMonitor = MakeCombo(IDC_COMBO_MONITOR, 30, 245, 548);

        // ---- 分類框 3：SAPI 發音人 (含語速與音量) ----
        hComboVoices = MakeCombo(IDC_COMBO_VOICES, 30, 327, 548);

        hLabelRate = MakeLabel(L"語速: 0 (範圍 -10 ~ 10)", 30, 363, 259, 22, IDC_LABEL_RATE);
        hSliderRate = CreateWindowW(TRACKBAR_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS,
            S(30), S(385), S(259), S(35), hwnd, (HMENU)IDC_SLIDER_RATE, nullptr, nullptr);
        SendMessage(hSliderRate, TBM_SETRANGE, TRUE, MAKELONG(-10, 10));
        SendMessage(hSliderRate, TBM_SETPOS, TRUE, 0);

        hLabelVol = MakeLabel(L"音量: 100 (範圍 0 ~ 200)", 319, 363, 259, 22, IDC_LABEL_VOL);
        hSliderVol = CreateWindowW(TRACKBAR_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS,
            S(319), S(385), S(259), S(35), hwnd, (HMENU)IDC_SLIDER_VOL, nullptr, nullptr);
        SendMessage(hSliderVol, TBM_SETRANGE, TRUE, MAKELONG(0, 200));   // 101 ~ 200 為軟體放大
        SendMessage(hSliderVol, TBM_SETTICFREQ, 20, 0);   // 刻度分成 10 格 (每 20 一格)；拖曳仍以 1 為單位
        SendMessage(hSliderVol, TBM_SETPOS, TRUE, 100);

        // ---- 分類框 4：快速語音 (預設文字，按鈕或快捷鍵直接朗讀) ----
        for (int i = 0; i < 10; i++) {
            int col = i % 5;
            int row = i / 5;
            hQuickBtn[i] = CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                S(30 + col * 91), S(474 + row * 34), S(88), S(28), hwnd, (HMENU)(INT_PTR)(IDC_QUICK_BASE + i), nullptr, nullptr);
            SendMessage(hQuickBtn[i], WM_SETFONT, (WPARAM)hFont, TRUE);
        }
        hQuickEdit = CreateWindowW(L"BUTTON", L"編輯…", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
            S(490), S(474), S(88), S(28), hwnd, (HMENU)(INT_PTR)IDC_QUICK_EDIT, nullptr, nullptr);
        SendMessage(hQuickEdit, WM_SETFONT, (WPARAM)hFont, TRUE);
        HWND hOverlayBtn = CreateWindowW(L"BUTTON", L"浮動面板", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
            S(490), S(508), S(88), S(28), hwnd, (HMENU)(INT_PTR)IDC_QUICK_OVERLAY, nullptr, nullptr);
        SendMessage(hOverlayBtn, WM_SETFONT, (WPARAM)hFont, TRUE);
        g_ovMainWnd = hwnd;

        // 提示：滑鼠停在按鈕上時顯示「快捷鍵 + 內容」
        hQuickTip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, hwnd, nullptr, nullptr, nullptr);
        SendMessage(hQuickTip, TTM_SETMAXTIPWIDTH, 0, S(320));
        for (int i = 0; i < 10; i++) {
            TOOLINFOW ti = {};
            ti.cbSize = sizeof(ti);
            ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
            ti.hwnd = hwnd;
            ti.uId = (UINT_PTR)hQuickBtn[i];
            ti.lpszText = LPSTR_TEXTCALLBACKW;
            SendMessage(hQuickTip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
        }

        // ---- 分類框 5：輸入要朗讀的文字 ----
        MakeLabel(L"Enter 發話或停止 / Shift+Enter 換行 / Ctrl+A 全選 / Ctrl+Q 清除", 30, 588, 548, 22);
        hEditText = CreateWindowW(L"EDIT", L"你好，這是一段同時傳送到麥克風與耳機的語音。",
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL | ES_NOHIDESEL,
            S(30), S(614), S(548), S(76), hwnd, (HMENU)IDC_EDIT_TEXT, nullptr, nullptr);
        SendMessage(hEditText, WM_SETFONT, (WPARAM)hFont, TRUE);
        SetWindowSubclass(hEditText, EditSubclassProc, 1, 0);

        // ---- 底部按鈕列 (左右緣對齊分類框)：「清除文字」、「預覽聲音」、合併的「▶ 開始發話 / ■ 停止」 ----
        hBtnClear = CreateWindowW(L"BUTTON", L"清除文字", WS_CHILD | WS_VISIBLE,
            S(14), S(718), S(110), S(42), hwnd, (HMENU)IDC_BTN_CLEAR, nullptr, nullptr);
        SendMessage(hBtnClear, WM_SETFONT, (WPARAM)hFont, TRUE);

        // 預覽聲音：只播放到「本地監聽」選單選取的喇叭，不會送到虛擬麥克風
        hBtnPreview = CreateWindowW(L"BUTTON", L"♪ 預覽聲音", WS_CHILD | WS_VISIBLE,
            S(134), S(718), S(130), S(42), hwnd, (HMENU)IDC_BTN_PREVIEW, nullptr, nullptr);
        SendMessage(hBtnPreview, WM_SETFONT, (WPARAM)hFont, TRUE);

        hBtnSpeakStop = CreateWindowW(L"BUTTON", L"▶ 開始發話", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
            S(274), S(718), S(320), S(42), hwnd, (HMENU)IDC_BTN_SPEAK_STOP, nullptr, nullptr);
        SendMessage(hBtnSpeakStop, WM_SETFONT, (WPARAM)hFont, TRUE);

        CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, (void**)&g_pVoiceMain);
        CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, (void**)&g_pVoiceMonitor);

        if (g_pVoiceMain) {
            ULONGLONG interest = SPFEI(SPEI_WORD_BOUNDARY) | SPFEI(SPEI_END_INPUT_STREAM);
            g_pVoiceMain->SetInterest(interest, interest);
            g_pVoiceMain->SetNotifyWindowMessage(hwnd, WM_SAPI_EVENT, 0, 0);
        }

        if (g_pVoiceMonitor) {
            ULONGLONG monInterest = SPFEI(SPEI_WORD_BOUNDARY) | SPFEI(SPEI_END_INPUT_STREAM);
            g_pVoiceMonitor->SetInterest(monInterest, monInterest);
            g_pVoiceMonitor->SetNotifyWindowMessage(hwnd, WM_SAPI_MON_EVENT, 0, 0);
        }

        RefreshAudioDevices();
        LoadSapiVoices();

        // 快速語音：讀取設定、更新按鈕、安裝鍵盤掛鉤 (安裝失敗時快捷鍵退回只在程式視窗內有效)
        QuickLoad();
        QuickUpdateButtons();
        QuickUpdateHook(hwnd);
        SetTimer(hwnd, IDT_HOOK_REFRESH, 1000, nullptr);

        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                       __uuidof(IMMDeviceEnumerator), (void**)&g_pDevEnum)) && g_pDevEnum) {
            g_pNotifier = new CDeviceNotifier(hwnd);
            g_pDevEnum->RegisterEndpointNotificationCallback(g_pNotifier);
        }
        break;
    }

    case WM_SAPI_EVENT:
        HandleSapiEvents();
        break;

    case WM_SAPI_MON_EVENT:
        HandleMonitorEvents();
        break;

    case WM_AUDIO_DEVICES_CHANGED:
        // 去抖動：短時間內多次異動只在最後一次之後 0.5 秒重新整理一次
        SetTimer(hwnd, IDT_DEVICE_REFRESH, 500, nullptr);
        break;

    case WM_TIMER:
        if (wParam == IDT_HOOK_REFRESH) {
            RefreshHooksTick(hwnd);
        }
        else if (wParam == IDT_LEVEL_METER) {
            PumpLevelMeter();
        }
        else if (wParam == IDT_AMP_PLAY) {
            AmpPump();
        }
        else if (wParam == IDT_DEVICE_REFRESH) {
            // 發話/預覽進行中不重建清單，等結束後的下一次計時再處理
            if (!g_isSpeaking && !g_isPreviewing) {
                KillTimer(hwnd, IDT_DEVICE_REFRESH);
                RefreshAudioDevices();
            }
        }
        break;

    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT* mis = (MEASUREITEMSTRUCT*)lParam;
        if (mis && mis->CtlType == ODT_COMBOBOX) {
            mis->itemHeight = MulDiv(24, GetDpiForWindow(hwnd), 96);
            return TRUE;
        }
        break;
    }

    case WM_DRAWITEM: {
        DRAWITEMSTRUCT* dis = (DRAWITEMSTRUCT*)lParam;
        if (dis && dis->CtlType == ODT_COMBOBOX) {
            DrawComboItem(dis);
            return TRUE;
        }
        if (dis && dis->CtlType == ODT_STATIC && dis->CtlID == IDC_LEVEL_METER) {
            DrawLevelMeter(dis);
            return TRUE;
        }
        break;
    }

    case WM_CTLCOLORSTATIC: {
        // 標籤 (STATIC) 與滑桿背景：與視窗的對話方塊灰底一致
        HDC hdcStatic = (HDC)wParam;
        SetTextColor(hdcStatic, GetSysColor(COLOR_WINDOWTEXT));
        SetBkColor(hdcStatic, GetSysColor(COLOR_BTNFACE));
        return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    }

    case WM_MIC_VOLUME_CHANGED:
        UpdateMicVolumeUi();
        break;

    case WM_QUICK_KEY:
        if (!g_qeHwnd) {
            if (wParam == QUICK_KEY_OVERLAY) SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(IDC_QUICK_OVERLAY, BN_CLICKED), 0);
            else QuickSpeak((int)wParam);
        }
        return 0;

    case WM_NOTIFY: {
        NMHDR* nm = (NMHDR*)lParam;
        if (nm && nm->code == TTN_GETDISPINFOW) {
            NMTTDISPINFOW* di = (NMTTDISPINFOW*)lParam;
            di->lpszText = (LPWSTR)QuickTipFor((HWND)nm->idFrom);
            return 0;
        }
        break;
    }

    case WM_HSCROLL: {
        if ((HWND)lParam == hSliderMicVol) {
            int micPos = (int)SendMessage(hSliderMicVol, TBM_GETPOS, 0, 0);
            if (g_pMicVol) {
                g_pMicVol->SetMasterVolumeLevelScalar((float)micPos / 100.0f, nullptr);
            }
            wchar_t micBuf[64];
            wsprintfW(micBuf, L"虛擬麥克風音量: %d", micPos);
            SetWindowTextW(hLabelMicVol, micBuf);
            break;
        }

        int rate = (int)SendMessage(hSliderRate, TBM_GETPOS, 0, 0);
        int vol = (int)SendMessage(hSliderVol, TBM_GETPOS, 0, 0);

        wchar_t buf[64];
        wsprintfW(buf, L"語速: %d (範圍 -10 ~ 10)", rate);
        SetWindowTextW(hLabelRate, buf);

        wsprintfW(buf, L"音量: %d (範圍 0 ~ 200)", vol);
        SetWindowTextW(hLabelVol, buf);
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);

        if (id == IDC_COMBO_DEVICES && code == CBN_SELCHANGE) {
            int sel = (int)SendMessage(hComboDevices, CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)g_devices.size()) {
                EnableWindow(hBtnEnable, NeedsEnable(g_devices[sel]));
            }
            SyncMicVolumeToSelection();
        }
        else if (id == IDC_CHK_MIC_MUTE) {
            if (g_pMicVol) {
                BOOL wantMute = (SendMessage(hChkMicMute, BM_GETCHECK, 0, 0) == BST_CHECKED) ? TRUE : FALSE;
                if (FAILED(g_pMicVol->SetMute(wantMute, nullptr))) {
                    SyncMicVolumeToSelection();   // 設定失敗：重新綁定並還原實際狀態
                }
            }
        }
        else if (id == IDC_CHK_VIRTUAL) {
            RefreshAudioDevices();
        }
        else if (id == IDC_CHK_MONITOR) {
            bool checked = (SendMessage(hChkMonitor, BM_GETCHECK, 0, 0) == BST_CHECKED);
            EnableWindow(hComboMonitor, checked);
        }
        else if (id == IDC_BTN_ENABLE) {
            int sel = (int)SendMessage(hComboDevices, CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)g_devices.size()) {
                // 安全限制：「啟用裝置」使用未公開的 IPolicyConfig，只允許用在虛擬裝置，絕不動實體音效卡
                if (!IsVirtualAudioDevice(g_devices[sel].name, g_devices[sel].deviceDesc)) {
                    MessageBoxW(hwnd, L"為避免誤改實體音效裝置，本程式只允許啟用虛擬裝置 (如 VB-Cable)。\n請改到 Windows「聲音」設定中啟用此裝置。",
                                L"已略過", MB_ICONINFORMATION);
                    break;
                }
                HRESULT hr1 = S_OK;
                HRESULT hr2 = S_OK;

                if (g_devices[sel].state == DEVICE_STATE_DISABLED) {
                    hr1 = SetDeviceState(g_devices[sel].id, true);
                }
                if (!g_devices[sel].pairedCaptureId.empty() && g_devices[sel].pairedCaptureState == DEVICE_STATE_DISABLED) {
                    hr2 = SetDeviceState(g_devices[sel].pairedCaptureId, true);
                }

                if (FAILED(hr1) || FAILED(hr2)) {
                    MessageBoxW(hwnd, L"啟用裝置失敗！請嘗試「以系統管理員身分執行」本程式。", L"權限不足", MB_ICONWARNING);
                } else {
                    Sleep(350);
                    RefreshAudioDevices();
                }
            }
        }
        else if (id == IDC_BTN_REFRESH) {
            RefreshAudioDevices();
            LoadSapiVoices();
        }
        else if (id >= IDC_QUICK_BASE && id < IDC_QUICK_BASE + 10 && code == BN_CLICKED) {
            QuickSpeak(id - IDC_QUICK_BASE);
        }
        else if (id == IDC_QUICK_EDIT && code == BN_CLICKED) {
            ShowQuickEditor(hwnd);
        }
        else if (id == IDC_QUICK_OVERLAY && code == BN_CLICKED) {
            if (g_ovHwnd) OverlayClose();
            else { OverlayShow(); QuickSave(); }
        }
        else if (id == IDC_BTN_SPEAK_STOP) {
            if (g_isSpeaking) {
                StopAllSpeech();
                break;
            }
            int len = GetWindowTextLengthW(hEditText);
            if (len <= 0) break;
            std::wstring text(len + 1, L'\0');
            GetWindowTextW(hEditText, &text[0], len + 1);
            text.resize(wcslen(text.c_str()));
            StartSpeakText(text, true);
        }
        else if (id == IDC_BTN_PREVIEW) {
            if (g_isPreviewing) {
                StopPreview();
                break;
            }
            if (g_isSpeaking || !g_pVoiceMonitor) break;
            int len = GetWindowTextLengthW(hEditText);
            if (len <= 0) break;
            std::wstring text(len + 1, L'\0');
            GetWindowTextW(hEditText, &text[0], len + 1);
            text.resize(wcslen(text.c_str()));
            StartPreviewText(text, true);
        }
        else if (id == IDC_BTN_CLEAR) {
            if (g_isPreviewing) {
                StopPreview();
            }
            if (g_isSpeaking) {
                StopAllSpeech();
            }
            SetWindowTextW(hEditText, L"");
            SetFocus(hEditText);
        }
        break;
    }

    case WM_DESTROY:
        if (g_ovHwnd) DestroyWindow(g_ovHwnd);     // 保留 g_ovShow，下次啟動自動開啟
        QuickRemoveHook();
        KillTimer(hwnd, IDT_DEVICE_REFRESH);
        AmpCleanup();
        StopLevelMeter();
        ReleaseMicVolume();
        if (g_pDevEnum && g_pNotifier) {
            g_pDevEnum->UnregisterEndpointNotificationCallback(g_pNotifier);
        }
        if (g_pNotifier) { g_pNotifier->Release(); g_pNotifier = nullptr; }
        if (g_pDevEnum) { g_pDevEnum->Release(); g_pDevEnum = nullptr; }
        if (g_pVoiceMain) {
            g_pVoiceMain->SetNotifySink(nullptr);
            g_pVoiceMain->Release();
            g_pVoiceMain = nullptr;
        }
        if (g_pVoiceMonitor) {
            g_pVoiceMonitor->SetNotifySink(nullptr);
            g_pVoiceMonitor->Release();
            g_pVoiceMonitor = nullptr;
        }
        for (auto* token : g_voiceTokens) token->Release();
        g_voiceTokens.clear();
        PostQuitMessage(0);
        break;

    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return 0;
}

// ============================================================================
// 程式進入點
// ============================================================================
int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    INITCOMMONCONTROLSEX icex = { sizeof(icex), ICC_BAR_CLASSES };
    InitCommonControlsEx(&icex);

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);   // 一般對話方塊的淺灰底色
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(1));
    wc.lpszClassName = L"SapiTtsDualRouterWindow";
    RegisterClassW(&wc);

    UINT sysDpi = GetDpiForSystem();
    // 以「客戶區」大小 (96 DPI 下 608 x 774) 反推視窗外框尺寸，避免外框粗細造成邊界不對稱
    const DWORD winStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rcWin = { 0, 0, MulDiv(608, sysDpi, 96), MulDiv(774, sysDpi, 96) };
    AdjustWindowRectExForDpi(&rcWin, winStyle, FALSE, 0, sysDpi);
    int winW = rcWin.right - rcWin.left;
    int winH = rcWin.bottom - rcWin.top;

    HWND hwnd = CreateWindowW(wc.lpszClassName, L"SAPI 虛擬麥克風語音輸出工具",
        winStyle,
        CW_USEDEFAULT, CW_USEDEFAULT, winW, winH,
        nullptr, nullptr, hInstance, nullptr);

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);
    if (g_ovShow) OverlayShow();

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        // 快捷鍵 Ctrl+Q：清除文字 (視窗內任何控制項取得焦點時皆有效)
        if (msg.message == WM_KEYDOWN && msg.wParam == 'Q' &&
            (GetKeyState(VK_CONTROL) & 0x8000) &&
            !(GetKeyState(VK_SHIFT) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000)) {
            SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(IDC_BTN_CLEAR, BN_CLICKED), 0);
            continue;
        }
        // 快速語音的視窗內快捷鍵 (只有在鍵盤掛鉤沒有安裝時才使用，避免重複觸發)
        if (!g_quickHook && QuickHandleKey(msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    CoUninitialize();
    return 0;
}
