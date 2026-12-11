#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

#include <windows.h>
#include <commctrl.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <sapi.h>
#include <math.h>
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

#define WM_SAPI_EVENT       (WM_USER + 101)
#define WM_SAPI_MON_EVENT   (WM_USER + 102)
#define WM_AUDIO_DEVICES_CHANGED (WM_USER + 103)
#define WM_MIC_VOLUME_CHANGED    (WM_USER + 104)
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

// ============================================================================
// 狀態切換輔助函式：更新「開始發話 / 停止」按鈕與清除反白
// ============================================================================
void SetPreviewState(bool previewing) {
    g_isPreviewing = previewing;
    SetWindowTextW(hBtnPreview, previewing ? L"■ 停止預覽" : L"♪ 預覽聲音");
    if (!previewing) {
        // 預覽結束或中斷：與正式發話相同，清除字詞反白
        int len = GetWindowTextLengthW(hEditText);
        SendMessage(hEditText, EM_SETSEL, len, len);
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
        int len = GetWindowTextLengthW(hEditText);
        SendMessage(hEditText, EM_SETSEL, len, len);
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
    while (g_ampNextEvent < g_ampEvents.size()) {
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
        	  if (g_isSpeaking) {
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

        if (isPreviewEvent && eventItem.eEventId == SPEI_WORD_BOUNDARY) {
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

        auto MakeLabel = [&](const wchar_t* text, int x, int y, int w, int h, int id = 0) {
            HWND hCtrl = CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE,
                S(x), S(y), S(w), S(h), hwnd, (HMENU)(INT_PTR)id, nullptr, nullptr);
            SendMessage(hCtrl, WM_SETFONT, (WPARAM)hFont, TRUE);
            return hCtrl;
        };

        // 版面 (96 DPI 邏輯像素；客戶區 589 x 660)
        //   分類框：左緣 14、寬 561 (左右外邊距各 14)，框與框之間距 12，距視窗上緣 12
        //   內容區：左緣 30、寬 529 (分類框內邊界 16)；第一列控制項距分類框上緣 26，最後一列距下緣 16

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

        MakeGroup(L"目標輸出裝置",      14,  12, 561, 165);
        MakeGroup(L"同時在本地監聽",    14, 189, 561, 100);
        MakeGroup(L"SAPI 發音人",       14, 301, 561, 135);
        MakeGroup(L"輸入要朗讀的文字",  14, 448, 561, 144);

        // ---- 分類框 1：目標輸出裝置 ----
        // 「僅顯示虛擬麥克風」：靠左，勾選框與下方下拉選單的左緣對齊
        hChkVirtual = CreateWindowW(L"BUTTON", L"僅顯示虛擬麥克風 (如 CABLE Input)",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
            S(30), S(38), S(340), S(24), hwnd, (HMENU)IDC_CHK_VIRTUAL, nullptr, nullptr);
        SendMessage(hChkVirtual, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessage(hChkVirtual, BM_SETCHECK, BST_CHECKED, 0);

        hComboDevices = MakeCombo(IDC_COMBO_DEVICES, 30, 68, 329);

        hBtnEnable = CreateWindowW(L"BUTTON", L"啟用裝置", WS_CHILD | WS_VISIBLE | WS_DISABLED,
            S(369), S(67), S(90), S(28), hwnd, (HMENU)IDC_BTN_ENABLE, nullptr, nullptr);
        SendMessage(hBtnEnable, WM_SETFONT, (WPARAM)hFont, TRUE);

        HWND hBtnRefresh = CreateWindowW(L"BUTTON", L"重新整理", WS_CHILD | WS_VISIBLE,
            S(469), S(67), S(90), S(28), hwnd, (HMENU)IDC_BTN_REFRESH, nullptr, nullptr);
        SendMessage(hBtnRefresh, WM_SETFONT, (WPARAM)hFont, TRUE);

        // 虛擬麥克風音量與靜音 (對應 Windows「錄製 → CABLE Output → 內容 → 等級」)
        // 標籤寬度依「最長的可能文字」量測；滑桿從標籤右側 10 之後開始，一直延伸到
        // 距「靜音」勾選框 (x=480) 左側 10 的位置，填滿這一列中間的空間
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
        int micSliderW = S(470) - micSliderX;

        hLabelMicVol = CreateWindowW(L"STATIC", L"虛擬麥克風音量: --", WS_CHILD | WS_VISIBLE,
            S(30), S(110), micLabelW, S(22), hwnd, (HMENU)IDC_LABEL_MICVOL, nullptr, nullptr);
        SendMessage(hLabelMicVol, WM_SETFONT, (WPARAM)hFont, TRUE);
        hSliderMicVol = CreateWindowW(TRACKBAR_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | WS_DISABLED | TBS_AUTOTICKS,
            micSliderX, S(104), micSliderW, S(35), hwnd, (HMENU)IDC_SLIDER_MICVOL, nullptr, nullptr);
        SendMessage(hSliderMicVol, TBM_SETRANGE, TRUE, MAKELONG(0, 100));
        SendMessage(hSliderMicVol, TBM_SETTICFREQ, 10, 0);
        SendMessage(hSliderMicVol, TBM_SETPOS, TRUE, 100);

        hChkMicMute = CreateWindowW(L"BUTTON", L"靜音", WS_CHILD | WS_VISIBLE | WS_DISABLED | BS_AUTOCHECKBOX,
            S(480), S(109), S(79), S(24), hwnd, (HMENU)IDC_CHK_MIC_MUTE, nullptr, nullptr);
        SendMessage(hChkMicMute, WM_SETFONT, (WPARAM)hFont, TRUE);

        // 即時音量橫條 (顯示虛擬麥克風目前收到的音量)
        hLevelMeter = CreateWindowW(L"STATIC", nullptr, WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
            S(30), S(145), S(529), S(16), hwnd, (HMENU)IDC_LEVEL_METER, nullptr, nullptr);

        // ---- 分類框 2：同時在本地監聽 ----
        hChkMonitor = CreateWindowW(L"BUTTON", L"啟用本地監聽 (只列喇叭/耳機)",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
            S(30), S(215), S(340), S(24), hwnd, (HMENU)IDC_CHK_MONITOR, nullptr, nullptr);
        SendMessage(hChkMonitor, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessage(hChkMonitor, BM_SETCHECK, BST_CHECKED, 0);

        hComboMonitor = MakeCombo(IDC_COMBO_MONITOR, 30, 245, 529);

        // ---- 分類框 3：SAPI 發音人 (含語速與音量) ----
        hComboVoices = MakeCombo(IDC_COMBO_VOICES, 30, 327, 529);

        hLabelRate = MakeLabel(L"語速: 0 (範圍 -10 ~ 10)", 30, 363, 250, 22, IDC_LABEL_RATE);
        hSliderRate = CreateWindowW(TRACKBAR_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS,
            S(30), S(385), S(250), S(35), hwnd, (HMENU)IDC_SLIDER_RATE, nullptr, nullptr);
        SendMessage(hSliderRate, TBM_SETRANGE, TRUE, MAKELONG(-10, 10));
        SendMessage(hSliderRate, TBM_SETPOS, TRUE, 0);

        hLabelVol = MakeLabel(L"音量: 100 (範圍 0 ~ 200)", 309, 363, 250, 22, IDC_LABEL_VOL);
        hSliderVol = CreateWindowW(TRACKBAR_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS,
            S(309), S(385), S(250), S(35), hwnd, (HMENU)IDC_SLIDER_VOL, nullptr, nullptr);
        SendMessage(hSliderVol, TBM_SETRANGE, TRUE, MAKELONG(0, 200));   // 101 ~ 200 為軟體放大
        SendMessage(hSliderVol, TBM_SETTICFREQ, 20, 0);   // 刻度分成 10 格 (每 20 一格)；拖曳仍以 1 為單位
        SendMessage(hSliderVol, TBM_SETPOS, TRUE, 100);

        // ---- 分類框 4：輸入要朗讀的文字 ----
        MakeLabel(L"Enter 發話或停止 / Shift+Enter 換行 / Ctrl+A 全選 / Ctrl+Q 清除", 30, 474, 529, 22);
        hEditText = CreateWindowW(L"EDIT", L"你好，這是一段同時傳送到麥克風與耳機的語音。",
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL | ES_NOHIDESEL,
            S(30), S(500), S(529), S(76), hwnd, (HMENU)IDC_EDIT_TEXT, nullptr, nullptr);
        SendMessage(hEditText, WM_SETFONT, (WPARAM)hFont, TRUE);
        SetWindowSubclass(hEditText, EditSubclassProc, 1, 0);

        // ---- 底部按鈕列 (左右緣對齊分類框)：「清除文字」、「預覽聲音」、合併的「▶ 開始發話 / ■ 停止」 ----
        hBtnClear = CreateWindowW(L"BUTTON", L"清除文字", WS_CHILD | WS_VISIBLE,
            S(14), S(604), S(110), S(42), hwnd, (HMENU)IDC_BTN_CLEAR, nullptr, nullptr);
        SendMessage(hBtnClear, WM_SETFONT, (WPARAM)hFont, TRUE);

        // 預覽聲音：只播放到「本地監聽」選單選取的喇叭，不會送到虛擬麥克風
        hBtnPreview = CreateWindowW(L"BUTTON", L"♪ 預覽聲音", WS_CHILD | WS_VISIBLE,
            S(134), S(604), S(130), S(42), hwnd, (HMENU)IDC_BTN_PREVIEW, nullptr, nullptr);
        SendMessage(hBtnPreview, WM_SETFONT, (WPARAM)hFont, TRUE);

        hBtnSpeakStop = CreateWindowW(L"BUTTON", L"▶ 開始發話", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
            S(274), S(604), S(301), S(42), hwnd, (HMENU)IDC_BTN_SPEAK_STOP, nullptr, nullptr);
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
        if (wParam == IDT_LEVEL_METER) {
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
        else if (id == IDC_BTN_SPEAK_STOP) {
            if (g_isSpeaking) {
                StopAllSpeech();
                break;
            }

            if (!g_pVoiceMain) break;

            if (g_isPreviewing) StopPreview();

            int devSel = (int)SendMessage(hComboDevices, CB_GETCURSEL, 0, 0);
            if (devSel < 0 || devSel >= (int)g_devices.size()) {
                MessageBoxW(hwnd, L"請先選擇一個輸出裝置。", L"提示", MB_ICONINFORMATION);
                break;
            }
            if (g_devices[devSel].state == DEVICE_STATE_DISABLED) {
                MessageBoxW(hwnd, L"此裝置目前為停用狀態，請先點擊右側的「啟用裝置」！", L"裝置已停用", MB_ICONWARNING);
                break;
            }

            int len = GetWindowTextLengthW(hEditText);
            if (len <= 0) break;

            int volPos = (int)SendMessage(hSliderVol, TBM_GETPOS, 0, 0);
            if (volPos > 100) {
                // 音量超過 100%：SAPI 本身最大只有 100，改走「先合成、軟體放大、再播放」的路徑
                bool ampWantMon = (SendMessage(hChkMonitor, BM_GETCHECK, 0, 0) == BST_CHECKED);
                int ampMonSel = (int)SendMessage(hComboMonitor, CB_GETCURSEL, 0, 0);
                std::wstring ampMonId;
                bool ampMonFailed = false;
                if (ampWantMon) {
                    if (ampMonSel < 0 || ampMonSel >= (int)g_activeDevices.size()) ampMonFailed = true;
                    else if (g_activeDevices[ampMonSel].id != g_devices[devSel].id) ampMonId = g_activeDevices[ampMonSel].id;
                }
                std::wstring ampText(len + 1, L'\0');
                GetWindowTextW(hEditText, &ampText[0], len + 1);
                if (AmpBegin(ampText.c_str(), (float)volPos / 100.0f, false, g_devices[devSel].id, ampMonId) && ampMonFailed) {
                    MessageBoxW(hwnd, L"本地監聽的喇叭目前無法使用 (可能已被移除或停用)。\n這次只會送到虛擬麥克風；已自動重新整理清單，請重新選擇喇叭。",
                                L"本地監聽無法使用", MB_ICONWARNING);
                    RefreshAudioDevices();
                }
                break;
            }

            HRESULT hrBind = S_OK;
            if (!BindSapiToDevice(g_pVoiceMain, g_devices[devSel].id, &hrBind)) {
                wchar_t errBuf[256];
                wsprintfW(errBuf, L"SAPI 無法連接到此輸出裝置 (錯誤碼 0x%08X)。\n裝置可能已被移除或停用，已自動重新整理清單，請確認後再試。", (unsigned)hrBind);
                MessageBoxW(hwnd, errBuf, L"錯誤", MB_ICONERROR);
                RefreshAudioDevices();
                break;
            }
            ApplyVoiceSettings(g_pVoiceMain);

            bool doMonitor = (SendMessage(hChkMonitor, BM_GETCHECK, 0, 0) == BST_CHECKED);
            int monSel = (int)SendMessage(hComboMonitor, CB_GETCURSEL, 0, 0);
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

            std::wstring text(len + 1, L'\0');
            GetWindowTextW(hEditText, &text[0], len + 1);

            // SPF_IS_NOT_XML：文字中的 < > & 不會被當成 SAPI XML 標籤解析
            const DWORD speakFlags = SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_NOT_XML;

            SetSpeakingState(true);
            HRESULT hrSpeak = g_pVoiceMain->Speak(text.c_str(), speakFlags, nullptr);
            if (FAILED(hrSpeak)) {
                SetSpeakingState(false);
                wchar_t errBuf[128];
                wsprintfW(errBuf, L"朗讀失敗 (錯誤碼 0x%08X)。", (unsigned)hrSpeak);
                MessageBoxW(hwnd, errBuf, L"錯誤", MB_ICONERROR);
                break;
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
        }
        else if (id == IDC_BTN_PREVIEW) {
            if (g_isPreviewing) {
                StopPreview();
                break;
            }
            if (g_isSpeaking || !g_pVoiceMonitor) break;

            int monSel = (int)SendMessage(hComboMonitor, CB_GETCURSEL, 0, 0);
            if (monSel < 0 || monSel >= (int)g_activeDevices.size()) {
                MessageBoxW(hwnd, L"請先在「本地監聽」選擇一個喇叭。", L"提示", MB_ICONINFORMATION);
                break;
            }

            int len = GetWindowTextLengthW(hEditText);
            if (len <= 0) break;

            int previewVol = (int)SendMessage(hSliderVol, TBM_GETPOS, 0, 0);
            if (previewVol > 100) {
                // 音量超過 100%：用放大模式合成並只播放到本地喇叭
                std::wstring ampText(len + 1, L'\0');
                GetWindowTextW(hEditText, &ampText[0], len + 1);
                AmpBegin(ampText.c_str(), (float)previewVol / 100.0f, true, std::wstring(), g_activeDevices[monSel].id);
                break;
            }

            HRESULT hrBind = S_OK;
            if (!BindSapiToDevice(g_pVoiceMonitor, g_activeDevices[monSel].id, &hrBind)) {
                wchar_t errBuf[256];
                wsprintfW(errBuf, L"SAPI 無法連接到此喇叭 (錯誤碼 0x%08X)。\n裝置可能已被移除或停用，已自動重新整理清單，請重新選擇。", (unsigned)hrBind);
                MessageBoxW(hwnd, errBuf, L"錯誤", MB_ICONERROR);
                RefreshAudioDevices();
                break;
            }
            ApplyVoiceSettings(g_pVoiceMonitor);

            std::wstring text(len + 1, L'\0');
            GetWindowTextW(hEditText, &text[0], len + 1);

            SetPreviewState(true);
            ULONG streamNum = 0;
            HRESULT hrSpeak = g_pVoiceMonitor->Speak(text.c_str(),
                SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_NOT_XML, &streamNum);
            if (FAILED(hrSpeak)) {
                SetPreviewState(false);
                wchar_t errBuf[128];
                wsprintfW(errBuf, L"預覽失敗 (錯誤碼 0x%08X)。", (unsigned)hrSpeak);
                MessageBoxW(hwnd, errBuf, L"錯誤", MB_ICONERROR);
                break;
            }
            g_previewStreamNum = streamNum;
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
    // 以「客戶區」大小 (96 DPI 下 589 x 660) 反推視窗外框尺寸，避免外框粗細造成邊界不對稱
    const DWORD winStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rcWin = { 0, 0, MulDiv(589, sysDpi, 96), MulDiv(660, sysDpi, 96) };
    AdjustWindowRectExForDpi(&rcWin, winStyle, FALSE, 0, sysDpi);
    int winW = rcWin.right - rcWin.left;
    int winH = rcWin.bottom - rcWin.top;

    HWND hwnd = CreateWindowW(wc.lpszClassName, L"SAPI 虛擬麥克風語音輸出工具",
        winStyle,
        CW_USEDEFAULT, CW_USEDEFAULT, winW, winH,
        nullptr, nullptr, hInstance, nullptr);

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        // 快捷鍵 Ctrl+Q：清除文字 (視窗內任何控制項取得焦點時皆有效)
        if (msg.message == WM_KEYDOWN && msg.wParam == 'Q' &&
            (GetKeyState(VK_CONTROL) & 0x8000) &&
            !(GetKeyState(VK_SHIFT) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000)) {
            SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(IDC_BTN_CLEAR, BN_CLICKED), 0);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    CoUninitialize();
    return 0;
}
