// ==WindhawkMod==
// @id              split-quick-settings
// @name            Split Quick Settings
// @description     Splits the Quick Settings button in the Windows 11 tray (network, sound, battery) into separate buttons
// @version         0.1.0
// @author          Kiologyn
// @github          https://github.com/Kiologyn
// @homepage        https://github.com/Kiologyn/split-quick-settings
// @license         GPL-3.0
// @include         explorer.exe
// @architecture    x86-64
// @compilerOptions -lole32 -loleaut32 -lruntimeobject -lshell32 -luuid
// ==/WindhawkMod==

// ==WindhawkModReadme==
/*
# Split Quick Settings

Splits the Quick Settings button of the Windows 11 tray (network, sound,
battery) into separate buttons, one per icon, on every taskbar.

The network, sound and battery buttons show the system's own icons, so they
look and change exactly like the original ones (signal, volume level, mute,
charging). Bluetooth, Quick Settings, Project and Cast buttons can be added.

- **Click** opens the matching panel: network list, Quick Settings, Bluetooth
  devices, Project, Cast. What network and sound open can be changed.
- **Right click** shows the icon's system menu. The sound menu also opens the
  classic Sound window; "Perform speed test" opens speedtest.net (can be
  changed).
- **Mouse wheel** over the sound button changes the volume, **middle click**
  mutes it. Middle click on Bluetooth turns it on or off. Each can be turned
  off.
- **Order**: the buttons stand where the original button was, in the order of
  the Buttons list, left to right; to reorder, pick another button in a row.
- **Gap**: the gap between the icons comes from Button width. Automatic gives
  each icon the usual room; a fixed width centres every icon in it, so smaller
  values bring the icons closer together.
- Works on all taskbars and monitors (with
  [Taskbar multi-tray](https://windhawk.net/mods/taskbar-multi-tray) for
  secondary monitors), at the top or bottom of the screen, with small or
  normal taskbar icons, at any display scale.

The original button is hidden while the mod runs and comes back when the mod
is disabled.
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
/*
- buttons:
  - network
  - sound
  - battery
  $name: Buttons
  $description: >-
    In order, left to right; to reorder, pick another button in a row. A button
    listed twice is shown once. Network, sound and battery are shown only where
    Windows shows them (no battery button on a desktop without a battery).
  $options:
  - network: Network
  - sound: Sound
  - battery: Battery
  - bluetooth: Bluetooth
  - quickSettings: Quick Settings
  - project: Project
  - cast: Cast
- iconSize: 115
  $name: Icon size, %
  $description: 100 is the size of the original icons
- iconSizes:
  - network: 0
  - sound: 0
  - battery: 100
  - bluetooth: 0
  - quickSettings: 0
  - project: 0
  - cast: 0
  $name: Icon size of each button, %
  $description: >-
    Overrides Icon size for one button; 0 uses Icon size. The battery icon is
    wider than the others, so it looks bigger at the same size.
- buttonWidth: 0
  $name: Button width
  $description: >-
    Sets the gap between the icons. The same for all buttons, in pixels at 100%
    display scale, with the icon centred: smaller values bring the icons closer
    together. 0: automatic, the icon's width plus the usual room around it.
- taskbars: all
  $name: Taskbars
  $options:
  - all: All taskbars
  - primary: Primary taskbar only
- network:
  - click: networks
    $name: Click opens
    $options:
    - networks: Network list
    - quickSettings: Quick Settings
  - speedTest: https://www.speedtest.net/run
    $name: Speed test opens
    $description: >-
      The page that "Perform speed test" in the network menu opens. Leave empty
      for the one Windows opens.
  $name: Network
- sound:
  - click: quickSettings
    $name: Click opens
    $options:
    - quickSettings: Quick Settings
    - output: Sound output
  - wheelVolume: true
    $name: Mouse wheel changes the volume
  - wheelStep: 2
    $name: Volume step per wheel notch, %
  - middleClickMute: true
    $name: Middle click mutes
  - showPercent: false
    $name: Show volume percent
  $name: Sound
- bluetooth:
  - middleClickToggle: true
    $name: Middle click turns Bluetooth on or off
  $name: Bluetooth
*/
// ==/WindhawkModSettings==

#include <windhawk_utils.h>

#undef GetCurrentTime

#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <shellapi.h>

#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.UI.Xaml.Automation.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Data.h>
#include <winrt/Windows.UI.Xaml.Input.h>
#include <winrt/Windows.UI.Xaml.Markup.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/base.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

using namespace winrt::Windows::UI::Xaml;
namespace wf = winrt::Windows::Foundation;
namespace wfc = winrt::Windows::Foundation::Collections;
namespace wr = winrt::Windows::Devices::Radios;
using winrt::Windows::System::DispatcherQueue;
using winrt::Windows::System::DispatcherQueuePriority;
using winrt::Windows::System::DispatcherQueueTimer;

// ---------------------------------------------------------------------------
// Buttons and settings

enum class Kind { Network, Sound, Battery, Bluetooth, QuickSettings, Project, Cast };

struct KindInfo {
    PCWSTR id;
    PCWSTR dataModel;  // class of the system icon's data model, or null for our own glyph
    PCWSTR glyph;      // Segoe Fluent Icons glyph for buttons without a system icon
    PCWSTR name;
};

const KindInfo kKinds[] = {
    {L"network", L"SystemTray.NetworkSystemTrayIconDataModel", nullptr, L"Network"},
    {L"sound", L"SystemTray.VolumeSystemTrayIconDataModel", nullptr, L"Sound"},
    {L"battery", L"SystemTray.PowerSystemTrayIconDataModel", nullptr, L"Battery"},
    {L"bluetooth", nullptr, L"", L"Bluetooth"},
    {L"quickSettings", nullptr, L"", L"Quick Settings"},
    {L"project", nullptr, L"", L"Project"},
    {L"cast", nullptr, L"", L"Cast"},
};

const KindInfo& Info(Kind k) { return kKinds[(int)k]; }

struct Settings {
    std::vector<Kind> buttons;
    double iconScale = 1.15;
    double kindScale[std::size(kKinds)] = {};  // 0: iconScale
    int buttonWidth = 0;
    bool primaryOnly = false;
    bool networkOpensQuickSettings = false;
    std::wstring speedTestUrl;
    bool soundOpensOutput = false;
    bool wheelVolume = true;
    int wheelStep = 2;
    bool middleClickMute = true;
    bool showPercent = false;
    bool bluetoothMiddleClickToggle = true;
} g_settings;

std::wstring StringSetting(PCWSTR name) {
    PCWSTR s = Wh_GetStringSetting(name);
    std::wstring v = s ? s : L"";
    Wh_FreeStringSetting(s);
    return v;
}

void LoadSettings() {
    Settings s;
    for (int i = 0; i < 32; i++) {
        PCWSTR raw = Wh_GetStringSetting(L"buttons[%d]", i);
        std::wstring v = raw ? raw : L"";
        Wh_FreeStringSetting(raw);
        if (v.empty()) break;
        for (int k = 0; k < (int)std::size(kKinds); k++) {
            if (v == kKinds[k].id &&
                std::find(s.buttons.begin(), s.buttons.end(), (Kind)k) == s.buttons.end()) {
                s.buttons.push_back((Kind)k);
            }
        }
    }
    int size = Wh_GetIntSetting(L"iconSize");
    s.iconScale = std::clamp(size, 50, 300) / 100.0;
    for (size_t k = 0; k < std::size(kKinds); k++) {
        int v = Wh_GetIntSetting((std::wstring(L"iconSizes.") + kKinds[k].id).c_str());
        s.kindScale[k] = v > 0 ? std::clamp(v, 50, 300) / 100.0 : 0;
    }
    s.buttonWidth = std::clamp(Wh_GetIntSetting(L"buttonWidth"), 0, 200);
    s.primaryOnly = StringSetting(L"taskbars") == L"primary";
    s.networkOpensQuickSettings = StringSetting(L"network.click") == L"quickSettings";
    s.speedTestUrl = StringSetting(L"network.speedTest");
    s.speedTestUrl.erase(0, s.speedTestUrl.find_first_not_of(L' '));
    s.speedTestUrl.erase(s.speedTestUrl.find_last_not_of(L' ') + 1);
    s.soundOpensOutput = StringSetting(L"sound.click") == L"output";
    s.wheelVolume = Wh_GetIntSetting(L"sound.wheelVolume") != 0;
    s.wheelStep = std::clamp(Wh_GetIntSetting(L"sound.wheelStep"), 1, 50);
    s.middleClickMute = Wh_GetIntSetting(L"sound.middleClickMute") != 0;
    s.showPercent = Wh_GetIntSetting(L"sound.showPercent") != 0;
    s.bluetoothMiddleClickToggle = Wh_GetIntSetting(L"bluetooth.middleClickToggle") != 0;
    g_settings = std::move(s);
}

bool HasButton(Kind k) {
    return std::find(g_settings.buttons.begin(), g_settings.buttons.end(), k) != g_settings.buttons.end();
}

// ---------------------------------------------------------------------------
// Global state

std::atomic<bool> g_unloading;
std::atomic<int> g_pendingUi;  // UI-thread callbacks queued and not yet run
std::atomic<bool> g_started;   // the UI-thread side (timer, trays) is running
std::atomic<bool> g_syncQueued;
DispatcherQueue g_dispatcher{nullptr};  // the taskbar thread
DispatcherQueueTimer g_timer{nullptr};

// Runs fn later on the taskbar thread.
void PostToUi(std::function<void()> fn, bool low = false) {
    auto dq = g_dispatcher;
    if (!dq || g_unloading) return;
    g_pendingUi++;
    bool ok = false;
    try {
        ok = dq.TryEnqueue(low ? DispatcherQueuePriority::Low : DispatcherQueuePriority::Normal,
                           [fn = std::move(fn)] {
                               if (!g_unloading) {
                                   try {
                                       fn();
                                   } catch (...) {
                                       Wh_Log(L"UI callback failed: %08X", winrt::to_hresult());
                                   }
                               }
                               g_pendingUi--;
                           });
    } catch (...) {
    }
    if (!ok) g_pendingUi--;
}

// Runs fn on a new thread that keeps the mod's DLL loaded until it ends.
void RunWorker(std::function<void()> fn) {
    HMODULE self = nullptr;
    GetModuleHandleEx(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (PCWSTR)&RunWorker, &self);
    auto* heap = new std::function<void()>(std::move(fn));
    HANDLE thread = CreateThread(
        nullptr, 0,
        [](void* param) -> DWORD {
            auto* fn = (std::function<void()>*)param;
            HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            try {
                (*fn)();
            } catch (...) {
                Wh_Log(L"worker failed: %08X", winrt::to_hresult());
            }
            delete fn;
            if (SUCCEEDED(hr)) CoUninitialize();
            HMODULE self = nullptr;
            GetModuleHandleEx(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                  GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              (PCWSTR)&RunWorker, &self);
            FreeLibraryAndExitThread(self, 0);
        },
        heap, 0, nullptr);
    if (thread) {
        CloseHandle(thread);
    } else {
        delete heap;
        if (self) FreeLibrary(self);
    }
}

// ---------------------------------------------------------------------------
// System tray internals, found through symbols

struct Native {
    GUID* IIconViewModel = nullptr;
    GUID* IIconConfiguration = nullptr;
    GUID* IIconContentView = nullptr;
    GUID* IIconContentViewModel = nullptr;
    GUID* ITextIconContentViewModel = nullptr;
    GUID* ITextIconContent = nullptr;
    void* viewModel_get_Configuration = nullptr;
    void* viewModel_get_ContentVM = nullptr;
    void* viewModel_get_GlyphFontSize = nullptr;
    void* configuration_get_DataModel = nullptr;
    void* textContent_put_ViewModel = nullptr;
    void* batteryContent_put_ViewModel = nullptr;
    void* textContent_put_GlyphFontSize = nullptr;
    void* contentVM_get_ToolTipText = nullptr;
    void* contentVM_get_AutomationPropertyName = nullptr;
    void* textContentVM_get_ContextMenu = nullptr;
    // A click on a system icon: its data model's OnIconClicked opens Quick Settings on the main page.
    GUID* IIconDataModel = nullptr;
    void* networkModel_OnIconClicked = nullptr;
    void* volumeModel_OnIconClicked = nullptr;
    void* powerModel_OnIconClicked = nullptr;
    using MakeIconClickedEventArgs_t = void**(WINAPI*)(void** result, const GUID* id, const wf::Point* point,
                                                      const wf::Rect* rect, bool* secondaryAction,
                                                      bool* secondClickOfDoubleClick, bool* third,
                                                      const int* inputDeviceKind);
    MakeIconClickedEventArgs_t makeIconClickedEventArgs = nullptr;
} g_native;

void* CTaskBand_vftable;
void* CSecondaryTaskBand_vftable;
using GetTaskbarHost_t = void*(WINAPI*)(void*, void**);
GetTaskbarHost_t CTaskBand_GetTaskbarHost;
GetTaskbarHost_t CSecondaryTaskBand_GetTaskbarHost;
void* TaskbarHost_FrameHeight;
using Decref_t = void(WINAPI*)(void*);
Decref_t Ref_count_base_Decref;

// Calls the method `fn` of the interface `iid` of obj. The slot is found by matching the method's
// address in the interface's vtable, so no slot number is hard-coded.
template <typename... Args>
HRESULT AbiCall(wf::IInspectable const& obj, const GUID* iid, void* fn, Args... args) {
    if (!obj || !iid || !fn) return E_POINTER;
    void* itf = nullptr;
    HRESULT hr = ((IUnknown*)winrt::get_abi(obj))->QueryInterface(*iid, &itf);
    if (FAILED(hr) || !itf) return E_NOINTERFACE;
    hr = E_NOTIMPL;
    void** vtable = *(void***)itf;
    for (int i = 6; i < 64; i++) {
        if (vtable[i] == fn) {
            hr = ((HRESULT(WINAPI*)(void*, Args...))vtable[i])(itf, args...);
            break;
        }
    }
    ((IUnknown*)itf)->Release();
    return hr;
}

wf::IInspectable AbiGetObject(wf::IInspectable const& obj, const GUID* iid, void* fn) {
    void* out = nullptr;
    if (SUCCEEDED(AbiCall(obj, iid, fn, &out)) && out) {
        return {out, winrt::take_ownership_from_abi};
    }
    return nullptr;
}

winrt::hstring AbiGetString(wf::IInspectable const& obj, const GUID* iid, void* fn) {
    void* out = nullptr;
    winrt::hstring s;
    if (SUCCEEDED(AbiCall(obj, iid, fn, &out)) && out) winrt::attach_abi(s, out);
    return s;
}

double AbiGetDouble(wf::IInspectable const& obj, const GUID* iid, void* fn, double fallback) {
    double v = 0;
    return SUCCEEDED(AbiCall(obj, iid, fn, &v)) && v > 0 ? v : fallback;
}

// The kind of a Quick Settings item (an IconViewModel), from its data model's class.
std::optional<Kind> KindOfItem(wf::IInspectable const& item) {
    auto config = AbiGetObject(item, g_native.IIconViewModel, g_native.viewModel_get_Configuration);
    auto model = AbiGetObject(config, g_native.IIconConfiguration, g_native.configuration_get_DataModel);
    if (!model) return std::nullopt;
    auto name = winrt::get_class_name(model);
    for (int k = 0; k < (int)std::size(kKinds); k++) {
        if (kKinds[k].dataModel && name == kKinds[k].dataModel) return (Kind)k;
    }
    return std::nullopt;
}

XamlRoot GetTaskbarXamlRoot(HWND taskbar) {
    WCHAR cls[64];
    GetClassName(taskbar, cls, ARRAYSIZE(cls));
    bool secondary = !_wcsicmp(cls, L"Shell_SecondaryTrayWnd");
    void* vftable = secondary ? CSecondaryTaskBand_vftable : CTaskBand_vftable;
    auto getHost = secondary ? CSecondaryTaskBand_GetTaskbarHost : CTaskBand_GetTaskbarHost;
    if (!vftable || !getHost || !TaskbarHost_FrameHeight || !Ref_count_base_Decref) return nullptr;

    HWND band = secondary ? FindWindowEx(taskbar, nullptr, L"WorkerW", nullptr)
                          : (HWND)GetProp(taskbar, L"TaskbandHWND");
    if (!band) return nullptr;
    void* p = (void*)GetWindowLongPtr(band, 0);
    if (!p) return nullptr;
    for (int i = 0; *(void**)p != vftable; i++) {
        if (i == 20) return nullptr;
        p = (void**)p + 1;
    }

    // The offset of the XAML element in TaskbarHost: `sub rsp, x; add rcx, offset` at the start of
    // TaskbarHost::FrameHeight.
    const BYTE* code = (const BYTE*)TaskbarHost_FrameHeight;
    size_t offset;
    if (code[0] == 0x48 && code[1] == 0x83 && code[2] == 0xEC && code[4] == 0x48 &&
        code[5] == 0x83 && code[6] == 0xC1 && code[7] <= 0x7F) {
        offset = code[7];
    } else {
        Wh_Log(L"Unsupported TaskbarHost::FrameHeight");
        return nullptr;
    }

    void* host[2]{};  // std::shared_ptr<TaskbarHost>
    getHost(p, host);
    if (!host[0]) return nullptr;
    XamlRoot root{nullptr};
    try {
        auto* unknown = *(IUnknown**)((BYTE*)host[0] + offset);
        FrameworkElement element{nullptr};
        if (unknown) unknown->QueryInterface(winrt::guid_of<FrameworkElement>(), winrt::put_abi(element));
        if (element) root = element.XamlRoot();
    } catch (...) {
    }
    Ref_count_base_Decref(host[1]);
    return root;
}

// ---------------------------------------------------------------------------
// Audio

winrt::com_ptr<IAudioEndpointVolume> DefaultEndpointVolume() {
    winrt::com_ptr<IMMDeviceEnumerator> enumerator;
    winrt::com_ptr<IMMDevice> device;
    winrt::com_ptr<IAudioEndpointVolume> volume;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator), enumerator.put_void())) ||
        FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, device.put())) ||
        FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, volume.put_void()))) {
        return nullptr;
    }
    return volume;
}

std::optional<int> VolumePercent() {
    auto volume = DefaultEndpointVolume();
    float level;
    if (!volume || FAILED(volume->GetMasterVolumeLevelScalar(&level))) return std::nullopt;
    return (int)std::lround(level * 100);
}

void ChangeVolume(int deltaPercent) {
    auto volume = DefaultEndpointVolume();
    float level;
    if (!volume || FAILED(volume->GetMasterVolumeLevelScalar(&level))) return;
    int next = std::clamp((int)std::lround(level * 100) + deltaPercent, 0, 100);
    volume->SetMasterVolumeLevelScalar(next / 100.0f, nullptr);
    BOOL muted;
    if (deltaPercent > 0 && SUCCEEDED(volume->GetMute(&muted)) && muted) volume->SetMute(FALSE, nullptr);
}

void ToggleMute() {
    auto volume = DefaultEndpointVolume();
    BOOL muted;
    if (volume && SUCCEEDED(volume->GetMute(&muted))) volume->SetMute(!muted, nullptr);
}

// ---------------------------------------------------------------------------
// Bluetooth radio

std::mutex g_radioLock;
wr::Radio g_radio{nullptr};
winrt::event_token g_radioToken{};
std::atomic<bool> g_radioWatching;
std::atomic<int> g_bluetoothState{-1};  // -1 unknown or no radio, 0 off, 1 on
void UpdateBluetoothButtons();

void WatchBluetooth() {
    if (g_radioWatching.exchange(true)) return;
    RunWorker([] {
        try {
            wr::Radio::RequestAccessAsync().get();
            for (auto const& radio : wr::Radio::GetRadiosAsync().get()) {
                if (radio.Kind() != wr::RadioKind::Bluetooth) continue;
                std::lock_guard lock(g_radioLock);
                if (g_unloading) return;
                g_radio = radio;
                g_radioToken = radio.StateChanged([](wr::Radio const& r, auto const&) {
                    g_bluetoothState = r.State() == wr::RadioState::On ? 1 : 0;
                    PostToUi(UpdateBluetoothButtons);
                });
                g_bluetoothState = radio.State() == wr::RadioState::On ? 1 : 0;
                PostToUi(UpdateBluetoothButtons);
                break;
            }
        } catch (...) {
            Wh_Log(L"Bluetooth radio: %08X", winrt::to_hresult());
        }
    });
}

void StopWatchingBluetooth() {
    std::lock_guard lock(g_radioLock);
    if (g_radio) {
        try {
            g_radio.StateChanged(g_radioToken);
        } catch (...) {
        }
        g_radio = nullptr;
    }
}

void ToggleBluetooth() {
    RunWorker([] {
        wr::Radio radio{nullptr};
        {
            std::lock_guard lock(g_radioLock);
            radio = g_radio;
        }
        if (!radio) return;
        auto target = radio.State() == wr::RadioState::On ? wr::RadioState::Off : wr::RadioState::On;
        auto result = radio.SetStateAsync(target).get();
        Wh_Log(L"Bluetooth -> %d: %d", (int)target, (int)result);
    });
}

// ---------------------------------------------------------------------------
// Actions

void Launch(std::vector<std::wstring> uris) {
    RunWorker([uris = std::move(uris)] {
        for (auto const& uri : uris) {
            SHELLEXECUTEINFOW info{sizeof(info)};
            info.fMask = SEE_MASK_FLAG_NO_UI;
            info.lpVerb = L"open";
            info.lpFile = uri.c_str();
            info.nShow = SW_SHOWNORMAL;
            if (ShellExecuteExW(&info)) {
                Wh_Log(L"Opened %s", uri.c_str());
                return;
            }
            Wh_Log(L"Can't open %s: %u", uri.c_str(), GetLastError());
        }
    });
}

void RunProgram(std::wstring file, std::wstring params) {
    RunWorker([file = std::move(file), params = std::move(params)] {
        SHELLEXECUTEINFOW info{sizeof(info)};
        info.fMask = SEE_MASK_FLAG_NO_UI;
        info.lpVerb = L"open";
        info.lpFile = file.c_str();
        info.lpParameters = params.c_str();
        info.nShow = SW_SHOWNORMAL;
        if (ShellExecuteExW(&info)) {
            Wh_Log(L"Ran %s %s", file.c_str(), params.c_str());
        } else {
            Wh_Log(L"Can't run %s %s: %u", file.c_str(), params.c_str(), GetLastError());
        }
    });
}

// The classic Sound window (playback and recording devices).
void OpenSoundControlPanel() { RunProgram(L"control.exe", L"mmsys.cpl"); }

// WindowsUdk InputDeviceKind, as the system icons pass it.
enum InputDevice { kTouch = 1, kMouse = 2, kKeyboard = 3, kPen = 4 };

// Clicks a system icon the way its own view does: its data model opens Quick Settings on the main
// page, with the icon's tile focused. The ms-controlcenter: link instead reopens the last page shown
// (the Bluetooth or volume page after those were open).
bool ClickSystemIcon(wf::IInspectable const& item, int device) {
    if (!item || !g_native.IIconDataModel || !g_native.makeIconClickedEventArgs) return false;
    auto config = AbiGetObject(item, g_native.IIconViewModel, g_native.viewModel_get_Configuration);
    auto model = AbiGetObject(config, g_native.IIconConfiguration, g_native.configuration_get_DataModel);
    if (!model) return false;
    GUID id{};
    wf::Point point{};
    wf::Rect rect{};
    bool secondary = false, doubleClick = false, third = false;
    void* args = nullptr;
    g_native.makeIconClickedEventArgs(&args, &id, &point, &rect, &secondary, &doubleClick, &third, &device);
    if (!args) return false;
    HRESULT hr = E_NOTIMPL;
    for (void* fn : {g_native.networkModel_OnIconClicked, g_native.volumeModel_OnIconClicked,
                     g_native.powerModel_OnIconClicked}) {
        if (!fn) continue;
        hr = AbiCall(model, g_native.IIconDataModel, fn, args);
        if (hr != E_NOTIMPL) break;
    }
    ((IUnknown*)args)->Release();
    Wh_Log(L"%s clicked: %08X", winrt::get_class_name(model).c_str(), hr);
    return SUCCEEDED(hr);
}

// `item` is the system icon of the button, or any system icon of its taskbar for our own buttons.
void OpenQuickSettings(wf::IInspectable const& item, int device) {
    if (!ClickSystemIcon(item, device)) Launch({L"ms-controlcenter:", L"ms-actioncenter:controlcenter/"});
}

void Click(Kind kind, wf::IInspectable const& item, int device) {
    switch (kind) {
        case Kind::Network:
            if (g_settings.networkOpensQuickSettings) OpenQuickSettings(item, device);
            else Launch({L"ms-availablenetworks:"});
            break;
        case Kind::Sound:
            if (g_settings.soundOpensOutput)
                Launch({L"ms-actioncenter:controlcenter/volume", L"ms-controlcenter:volume"});
            else OpenQuickSettings(item, device);
            break;
        case Kind::Bluetooth:
            Launch({L"ms-controlcenter:bluetooth", L"ms-actioncenter:controlcenter/bluetooth"});
            break;
        case Kind::Project:
            Launch({L"ms-settings-displays-topology:projection"});
            break;
        case Kind::Cast:
            Launch({L"ms-controlcenter:cast", L"ms-actioncenter:controlcenter/cast"});
            break;
        case Kind::Battery:
        case Kind::QuickSettings:
            OpenQuickSettings(item, device);
            break;
    }
}

// Returns true when the middle click did something.
bool MiddleClick(Kind kind) {
    if (kind == Kind::Sound && g_settings.middleClickMute) {
        ToggleMute();
        return true;
    }
    if (kind == Kind::Bluetooth && g_settings.bluetoothMiddleClickToggle) {
        ToggleBluetooth();
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Trays

struct Button {
    Kind kind;
    FrameworkElement root{nullptr};
    FrameworkElement icon{nullptr};  // the system icon's content view, or our glyph
    Controls::TextBlock percent{nullptr};
    Controls::ToolTip tip{nullptr};
    wf::IInspectable item{nullptr};       // IconViewModel of the system icon
    wf::IInspectable contentVM{nullptr};  // its TextIconContentViewModel
    winrt::event_token contentToken{};
};

struct Tray {
    HWND wnd = nullptr;
    FrameworkElement ccb{nullptr};  // the original ControlCenterButton
    Controls::Panel parent{nullptr};
    Controls::StackPanel panel{nullptr};
    std::vector<wf::IInspectable> items;
    std::vector<Button> buttons;
    double glyphSize = 0;
    int64_t visibilityToken = 0;
    int64_t itemsSourceToken = 0;
    winrt::event_token itemsToken{};
    winrt::event_token layoutToken{};
    bool hadLocalVisibility = false;
    bool visibilityTouched = false;  // someone else changed it after we attached
    bool settingVisibility = false;
    Visibility wanted = Visibility::Visible;
};

std::vector<std::unique_ptr<Tray>> g_trays;

constexpr PCWSTR kXamlNs =
    L"xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\" xmlns:SystemTray=\"using:SystemTray\"";

FrameworkElement LoadXaml(PCWSTR element) {
    std::wstring xaml = L"<";
    xaml += element;
    xaml += L" ";
    xaml += kXamlNs;
    xaml += L"/>";
    return Markup::XamlReader::Load(xaml).as<FrameworkElement>();
}

FrameworkElement FindByName(DependencyObject const& root, PCWSTR name) {
    std::vector<std::pair<DependencyObject, int>> stack{{root, 0}};
    while (!stack.empty()) {
        auto [obj, depth] = stack.back();
        stack.pop_back();
        if (auto fe = obj.try_as<FrameworkElement>(); fe && fe.Name() == name) return fe;
        if (depth >= 30) continue;
        int n = Media::VisualTreeHelper::GetChildrenCount(obj);
        for (int i = n - 1; i >= 0; i--) stack.push_back({Media::VisualTreeHelper::GetChild(obj, i), depth + 1});
    }
    return nullptr;
}

std::vector<wf::IInspectable> ItemsOf(FrameworkElement const& ccb) {
    std::vector<wf::IInspectable> out;
    if (auto ic = ccb.try_as<Controls::ItemsControl>()) {
        for (auto const& item : ic.Items()) out.push_back(item);
    }
    return out;
}

double BaseGlyphSize(Tray const& t) {
    for (auto const& item : t.items) {
        double v = AbiGetDouble(item, g_native.IIconViewModel, g_native.viewModel_get_GlyphFontSize, 0);
        if (v > 0) return v;
    }
    return 16;
}

double IconScale(Kind k) {
    double v = g_settings.kindScale[(int)k];
    return v > 0 ? v : g_settings.iconScale;
}

// The battery content view ignores its GlyphFontSize: its glyph text blocks (in a Grid; the
// percent text sits in the StackPanel) keep their own size. Scale them from that size, kept in
// their Tag, and again whenever the system sets it back.
void ScaleBatteryGlyphs(DependencyObject const& o) {
    int n = Media::VisualTreeHelper::GetChildrenCount(o);
    for (int i = 0; i < n; i++) {
        auto child = Media::VisualTreeHelper::GetChild(o, i);
        auto text = child.try_as<Controls::TextBlock>();
        if (!text || !o.try_as<Controls::Grid>()) {
            ScaleBatteryGlyphs(child);
            continue;
        }
        if (!text.Tag()) {
            text.Tag(winrt::box_value(text.FontSize()));
            text.RegisterPropertyChangedCallback(Controls::TextBlock::FontSizeProperty(), [](auto&& sender, auto&&) {
                auto text = sender.template as<Controls::TextBlock>();
                double want = winrt::unbox_value_or<double>(text.Tag(), 0) * IconScale(Kind::Battery);
                double now = text.FontSize();
                // The size is stored as a float, so ours comes back slightly off.
                if (g_unloading || std::abs(now - want) < 0.01 || now <= 0) return;
                text.Tag(winrt::box_value(now));  // the system's new size
                text.FontSize(now * IconScale(Kind::Battery));
            });
        }
        double base = winrt::unbox_value_or<double>(text.Tag(), 16);
        text.FontSize(base * IconScale(Kind::Battery));
        Wh_Log(L"Battery glyph %.1f -> %.1f", base, text.FontSize());
    }
}

void ApplySize(Tray& t, Button& b) {
    double size = t.glyphSize * IconScale(b.kind);
    if (b.kind == Kind::Battery) {
        ScaleBatteryGlyphs(b.icon);
    } else if (b.contentVM) {
        AbiCall(b.icon, g_native.ITextIconContent, g_native.textContent_put_GlyphFontSize, size);
    } else if (auto box = b.icon.try_as<Controls::Grid>()) {
        auto text = box.Children().GetAt(0).as<Controls::TextBlock>();
        text.FontSize(size);
        // The Bluetooth glyph's ink sits left of its advance box's centre.
        if (b.kind == Kind::Bluetooth) {
            Media::TranslateTransform shift;
            shift.X(std::round(size * 0.07));
            text.RenderTransform(shift);
        }
    }
}

// Our glyphs sit in a box of the same size as the system icons' content view, so they are placed
// (and rounded to pixels) exactly like the system icons next to them.
void MatchOwnIcons(Tray& t) {
    double width = 0, height = 0, scale = 0;
    for (auto& b : t.buttons) {
        if (b.contentVM && b.kind != Kind::Battery && b.icon.ActualWidth() > 0) {
            width = b.icon.ActualWidth();
            height = b.icon.ActualHeight();
            scale = IconScale(b.kind);
            break;
        }
    }
    for (auto& b : t.buttons) {
        if (b.contentVM) continue;
        // A glyph bigger than the system icon would be clipped by its box.
        if (width > 0 && IconScale(b.kind) <= scale) {
            b.icon.Width(width);
            b.icon.Height(height);
        } else {
            b.icon.Width(std::round(t.glyphSize * IconScale(b.kind)) + 8);
            b.icon.ClearValue(FrameworkElement::HeightProperty());
        }
    }
}

void UpdateText(Button& b) {
    winrt::hstring tip, name;
    if (b.contentVM) {
        tip = AbiGetString(b.contentVM, g_native.IIconContentViewModel, g_native.contentVM_get_ToolTipText);
        name = AbiGetString(b.contentVM, g_native.IIconContentViewModel,
                            g_native.contentVM_get_AutomationPropertyName);
    } else if (b.kind == Kind::Bluetooth && g_bluetoothState >= 0) {
        tip = g_bluetoothState ? L"Bluetooth: on" : L"Bluetooth: off";
    }
    if (tip.empty()) tip = Info(b.kind).name;
    if (name.empty()) name = tip;
    if (b.tip) b.tip.Content(winrt::box_value(tip));
    Automation::AutomationProperties::SetName(b.root, name);

    if (b.percent) {
        auto percent = VolumePercent();
        b.percent.Text(percent ? std::to_wstring(*percent) + L"%" : L"");
    }
}

void UpdateBluetoothButtons() {
    for (auto& t : g_trays) {
        for (auto& b : t->buttons) {
            if (b.kind != Kind::Bluetooth) continue;
            b.icon.Opacity(g_bluetoothState == 0 ? 0.45 : 1.0);
            UpdateText(b);
        }
    }
}

void OnContentChanged(wf::IInspectable const& sender) {
    for (auto& t : g_trays) {
        for (auto& b : t->buttons) {
            if (b.contentVM == sender) UpdateText(b);
        }
    }
}

void ShowMenu(Button const& b, FrameworkElement const& target, std::optional<wf::Point> at) {
    Controls::MenuFlyout menu;
    Controls::MenuFlyout native{nullptr};
    std::vector<Controls::MenuFlyoutItemBase> borrowed;

    // The system menu of the icon: its items are moved into a menu of our own for the time it is
    // open. Showing the system menu itself on another taskbar's XAML island can crash Explorer.
    if (b.contentVM) {
        auto m = AbiGetObject(b.contentVM, g_native.ITextIconContentViewModel,
                              g_native.textContentVM_get_ContextMenu);
        native = m.try_as<Controls::MenuFlyout>();
        Wh_Log(L"%s menu: %s, %u items", Info(b.kind).id, m ? winrt::get_class_name(m).c_str() : L"none",
               native ? native.Items().Size() : 0);
        if (native) {
            for (auto const& item : native.Items()) borrowed.push_back(item);
            native.Items().Clear();
            for (auto const& item : borrowed) menu.Items().Append(item);
        }
    }

    auto add = [&](PCWSTR text, std::function<void()> action) {
        Controls::MenuFlyoutItem item;
        item.Text(text);
        item.Click([action](auto const&, auto const&) { action(); });
        menu.Items().Append(item);
    };
    if (borrowed.empty()) {
        switch (b.kind) {
            case Kind::Network:
                add(L"Network and Internet settings", [] { Launch({L"ms-settings:network-status"}); });
                break;
            case Kind::Sound:
                add(L"Volume mixer", [] { Launch({L"ms-settings:apps-volume"}); });
                add(L"Sound settings", [] { Launch({L"ms-settings:sound"}); });
                break;
            case Kind::Battery:
                add(L"Power settings", [] { Launch({L"ms-settings:powersleep"}); });
                break;
            case Kind::Bluetooth:
                if (g_bluetoothState >= 0) {
                    add(g_bluetoothState ? L"Turn off Bluetooth" : L"Turn on Bluetooth", ToggleBluetooth);
                }
                add(L"Bluetooth settings", [] { Launch({L"ms-settings:bluetooth"}); });
                break;
            default:
                break;
        }
    }
    if (b.kind == Kind::Sound) add(L"Sound control panel", OpenSoundControlPanel);
    if (!menu.Items().Size()) return;

    menu.Closed([native, borrowed](wf::IInspectable const& sender, auto const&) {
        if (borrowed.empty()) return;
        try {
            sender.as<Controls::MenuFlyout>().Items().Clear();
            // Windows may have rebuilt its menu meanwhile: then the borrowed items are dropped.
            if (native && native.Items().Size() == 0) {
                for (auto const& item : borrowed) native.Items().Append(item);
            }
        } catch (...) {
            Wh_Log(L"Returning menu items failed: %08X", winrt::to_hresult());
        }
    });
    if (at) {
        menu.ShowAt(target, *at);
    } else {
        menu.ShowAt(target);
    }
}

Button* FindButton(wf::IInspectable const& root) {
    for (auto& t : g_trays) {
        for (auto& b : t->buttons) {
            if (b.root == root) return &b;
        }
    }
    return nullptr;
}

void ClickButton(Button const& b, int device) {
    wf::IInspectable item = b.item;
    // Our own Quick Settings button opens it through a system icon of the same taskbar.
    for (auto& t : g_trays) {
        if (item) break;
        for (auto& other : t->buttons) {
            if (&other == &b) {
                for (auto const& i : t->items) {
                    if (KindOfItem(i)) {
                        item = i;
                        break;
                    }
                }
                break;
            }
        }
    }
    Click(b.kind, item, device);
}

void AttachInput(FrameworkElement const& root) {
    root.Tapped([](wf::IInspectable const& sender, Input::TappedRoutedEventArgs const& e) {
        if (auto* b = FindButton(sender)) {
            using winrt::Windows::Devices::Input::PointerDeviceType;
            auto type = e.PointerDeviceType();
            ClickButton(*b, type == PointerDeviceType::Touch ? kTouch : type == PointerDeviceType::Pen ? kPen : kMouse);
        }
        e.Handled(true);
    });
    root.RightTapped([](wf::IInspectable const& sender, Input::RightTappedRoutedEventArgs const& e) {
        auto* b = FindButton(sender);
        if (!b) return;
        auto target = sender.as<FrameworkElement>();
        ShowMenu(*b, target, e.GetPosition(target));
        // Quick Settings, Project and Cast have no menu: the taskbar's own menu appears.
        if (b->kind <= Kind::Bluetooth) e.Handled(true);
    });
    root.PointerPressed([](wf::IInspectable const& sender, Input::PointerRoutedEventArgs const& e) {
        auto* b = FindButton(sender);
        if (!b) return;
        auto point = e.GetCurrentPoint(sender.as<UIElement>());
        if (point.Properties().IsMiddleButtonPressed() && MiddleClick(b->kind)) e.Handled(true);
    });
    root.PointerWheelChanged([](wf::IInspectable const& sender, Input::PointerRoutedEventArgs const& e) {
        auto* b = FindButton(sender);
        if (!b || b->kind != Kind::Sound || !g_settings.wheelVolume) return;
        auto props = e.GetCurrentPoint(sender.as<UIElement>()).Properties();
        if (props.IsHorizontalMouseWheel()) return;
        // Smooth-scrolling mice send parts of a notch: they add up.
        static int remainder = 0;
        static ULONGLONG last = 0;
        ULONGLONG now = GetTickCount64();
        if (now - last > 1000) remainder = 0;
        last = now;
        int total = remainder + props.MouseWheelDelta();
        int notches = total / WHEEL_DELTA;
        remainder = total % WHEEL_DELTA;
        if (notches) {
            ChangeVolume(notches * g_settings.wheelStep);
            if (b->percent) UpdateText(*b);
        }
        e.Handled(true);
    });
    root.KeyDown([](wf::IInspectable const& sender, Input::KeyRoutedEventArgs const& e) {
        auto* b = FindButton(sender);
        if (!b) return;
        using winrt::Windows::System::VirtualKey;
        auto key = e.Key();
        if (key == VirtualKey::Enter || key == VirtualKey::Space) {
            ClickButton(*b, kKeyboard);
            e.Handled(true);
        } else if (key == VirtualKey::Application || (key == VirtualKey::F10 && (GetKeyState(VK_SHIFT) & 0x8000))) {
            ShowMenu(*b, sender.as<FrameworkElement>(), std::nullopt);
            e.Handled(true);
        }
    });
}

FrameworkElement CreateIcon(Button& b) {
    if (b.contentVM) {
        bool battery = b.kind == Kind::Battery;
        auto view = LoadXaml(battery ? L"SystemTray:BatteryIconContent" : L"SystemTray:TextIconContent");
        HRESULT hr = AbiCall(view, g_native.IIconContentView,
                             battery ? g_native.batteryContent_put_ViewModel : g_native.textContent_put_ViewModel,
                             winrt::get_abi(b.contentVM));
        winrt::check_hresult(hr);
        // Input goes to our button only: the system icon's own click and menu handling stays out.
        view.IsHitTestVisible(false);
        if (battery) view.Loaded([](auto&& sender, auto&&) { ScaleBatteryGlyphs(sender.template as<DependencyObject>()); });
        if (auto control = view.try_as<Controls::Control>()) control.IsTabStop(false);
        return view;
    }
    Controls::TextBlock text;
    text.Text(Info(b.kind).glyph);
    text.FontFamily(Media::FontFamily(L"Segoe Fluent Icons"));
    text.VerticalAlignment(VerticalAlignment::Center);
    text.HorizontalAlignment(HorizontalAlignment::Center);
    Controls::Grid box;
    box.Children().Append(text);
    box.IsHitTestVisible(false);
    return box;
}

void BuildButton(Tray& t, Kind kind, wf::IInspectable const& item) {
    Button b{kind};
    b.item = item;
    if (item) {
        b.contentVM = AbiGetObject(item, g_native.IIconViewModel, g_native.viewModel_get_ContentVM);
        if (!b.contentVM) throw winrt::hresult_error(E_FAIL, L"no content view model");
    }

    b.root = LoadXaml(L"SystemTray:OmniButton");
    auto control = b.root.as<Controls::Control>();
    auto original = t.ccb.as<Controls::Control>();
    if (auto style = original.Style()) control.Style(style);
    control.Padding(original.Padding());
    bool horizontal = t.panel.Orientation() == Controls::Orientation::Horizontal;
    bool fixedWidth = g_settings.buttonWidth > 0;
    if (fixedWidth) {
        // The whole width is the button's: the icon is centred in it.
        auto p = original.Padding();
        control.Padding(horizontal ? Thickness{0, p.Top, 0, p.Bottom} : Thickness{p.Left, 0, p.Right, 0});
    }
    control.IsTabStop(true);
    control.UseSystemFocusVisuals(true);
    b.root.MinWidth(0);
    // A Grid, not the default StackPanel, so the content is centred in the full taskbar height.
    b.root.as<Controls::ItemsControl>().ItemsPanel(
        Markup::XamlReader::Load(std::wstring(L"<ItemsPanelTemplate ") + kXamlNs + L"><Grid/></ItemsPanelTemplate>")
            .as<Controls::ItemsPanelTemplate>());
    b.root.Name(std::wstring(L"SplitQuickSettings_") + Info(kind).id);

    b.icon = CreateIcon(b);
    Controls::StackPanel content;
    content.Orientation(t.panel.Orientation());
    // Stretched across the taskbar's thickness, as the system icons are in the original button:
    // their glyph is centred in that full height.
    content.VerticalAlignment(horizontal ? VerticalAlignment::Stretch : VerticalAlignment::Center);
    content.HorizontalAlignment(horizontal ? HorizontalAlignment::Center : HorizontalAlignment::Stretch);
    // Room around the icon, like the other tray icons have.
    if (!fixedWidth) content.Margin(horizontal ? Thickness{4, 0, 4, 0} : Thickness{0, 4, 0, 4});
    content.Children().Append(b.icon);
    if (kind == Kind::Sound && g_settings.showPercent) {
        b.percent = Controls::TextBlock();
        b.percent.VerticalAlignment(VerticalAlignment::Center);
        b.percent.HorizontalAlignment(HorizontalAlignment::Center);
        b.percent.Margin(t.panel.Orientation() == Controls::Orientation::Horizontal ? Thickness{2, 0, 4, 0}
                                                                                    : Thickness{0, 0, 0, 2});
        b.percent.IsHitTestVisible(false);
        content.Children().Append(b.percent);
    }
    b.root.as<Controls::ItemsControl>().Items().Append(content);
    if (fixedWidth) {
        // With the volume percent the button only grows, so the percent is never cut off.
        double w = g_settings.buttonWidth;
        if (horizontal) {
            b.percent ? b.root.MinWidth(w) : b.root.Width(w);
        } else {
            b.percent ? b.root.MinHeight(w) : b.root.Height(w);
        }
    }

    b.tip = Controls::ToolTip();
    Controls::ToolTipService::SetToolTip(b.root, b.tip);
    AttachInput(b.root);

    if (b.contentVM) {
        if (auto notify = b.contentVM.try_as<Data::INotifyPropertyChanged>()) {
            b.contentToken = notify.PropertyChanged([](wf::IInspectable const& sender, auto const&) {
                OnContentChanged(sender);
            });
        }
    }
    t.buttons.push_back(std::move(b));
    auto& added = t.buttons.back();
    ApplySize(t, added);
    UpdateText(added);
    if (kind == Kind::Bluetooth) {
        added.icon.Opacity(g_bluetoothState == 0 ? 0.45 : 1.0);
    }
    if (added.contentVM) {
        added.icon.SizeChanged([wnd = t.wnd](auto const&, auto const&) {
            for (auto& t : g_trays) {
                if (t->wnd == wnd) MatchOwnIcons(*t);
            }
        });
    }
    t.panel.Children().Append(added.root);
}

void ClearButtons(Tray& t) {
    for (auto& b : t.buttons) {
        if (b.contentVM && b.contentToken) {
            try {
                b.contentVM.as<Data::INotifyPropertyChanged>().PropertyChanged(b.contentToken);
            } catch (...) {
            }
        }
    }
    t.buttons.clear();
    if (t.panel) t.panel.Children().Clear();
}

void BuildButtons(Tray& t) {
    ClearButtons(t);
    t.glyphSize = BaseGlyphSize(t);
    for (Kind kind : g_settings.buttons) {
        wf::IInspectable item{nullptr};
        if (Info(kind).dataModel) {
            for (auto const& i : t.items) {
                if (KindOfItem(i) == kind) {
                    item = i;
                    break;
                }
            }
            if (!item) continue;  // Windows doesn't show this icon here
        }
        BuildButton(t, kind, item);
    }
    MatchOwnIcons(t);
}

Tray* FindTrayByOriginal(DependencyObject const& ccb) {
    for (auto& t : g_trays) {
        if (t->ccb == ccb) return t.get();
    }
    return nullptr;
}

void HideOriginal(Tray& t) {
    t.settingVisibility = true;
    try {
        t.ccb.Visibility(Visibility::Collapsed);
    } catch (...) {
    }
    t.settingVisibility = false;
}

// Keeps our buttons right after the original button: Taskbar multi-tray moves the secondary clock
// in front of it on secondary taskbars.
void KeepInPlace(Tray& t) {
    if (auto grid = t.parent.try_as<Controls::Grid>()) {
        if (Controls::Grid::GetColumn(t.panel) != Controls::Grid::GetColumn(t.ccb))
            Controls::Grid::SetColumn(t.panel, Controls::Grid::GetColumn(t.ccb));
        if (Controls::Grid::GetRow(t.panel) != Controls::Grid::GetRow(t.ccb))
            Controls::Grid::SetRow(t.panel, Controls::Grid::GetRow(t.ccb));
    }
    auto children = t.parent.Children();
    uint32_t ccbIndex, panelIndex;
    if (children.IndexOf(t.ccb, ccbIndex) && children.IndexOf(t.panel, panelIndex) && panelIndex != ccbIndex + 1) {
        children.Move(panelIndex, panelIndex < ccbIndex ? ccbIndex : ccbIndex + 1);
    }
}

void RemoveTray(Tray& t) {
    try {
        ClearButtons(t);
        if (t.panel) {
            if (t.layoutToken) t.panel.LayoutUpdated(t.layoutToken);
            uint32_t index;
            if (t.parent && t.parent.Children().IndexOf(t.panel, index)) t.parent.Children().RemoveAt(index);
        }
        if (t.ccb) {
            if (t.visibilityToken) t.ccb.UnregisterPropertyChangedCallback(UIElement::VisibilityProperty(), t.visibilityToken);
            if (t.itemsSourceToken)
                t.ccb.UnregisterPropertyChangedCallback(Controls::ItemsControl::ItemsSourceProperty(), t.itemsSourceToken);
            if (t.itemsToken) t.ccb.as<Controls::ItemsControl>().Items().VectorChanged(t.itemsToken);
            t.settingVisibility = true;
            if (!t.visibilityTouched && !t.hadLocalVisibility) {
                t.ccb.ClearValue(UIElement::VisibilityProperty());
            } else {
                t.ccb.Visibility(t.wanted);
            }
        }
    } catch (...) {
        Wh_Log(L"RemoveTray: %08X", winrt::to_hresult());
    }
}

void RemoveAll() {
    for (auto& t : g_trays) RemoveTray(*t);
    g_trays.clear();
}




void QueueSync();

bool AttachTray(HWND wnd, FrameworkElement const& ccb) {
    auto items = ItemsOf(ccb);
    auto parent = Media::VisualTreeHelper::GetParent(ccb).try_as<Controls::Panel>();
    if (items.empty() || !parent) return false;

    auto t = std::make_unique<Tray>();
    t->wnd = wnd;
    t->ccb = ccb;
    t->parent = parent;
    t->items = std::move(items);
    t->panel = Controls::StackPanel();
    t->panel.Name(L"SplitQuickSettings");
    auto parentStack = parent.try_as<Controls::StackPanel>();
    t->panel.Orientation(parentStack ? parentStack.Orientation() : Controls::Orientation::Horizontal);
    t->panel.VerticalAlignment(ccb.VerticalAlignment());
    t->panel.HorizontalAlignment(ccb.HorizontalAlignment());

    try {
        BuildButtons(*t);
        uint32_t index;
        if (!parent.Children().IndexOf(ccb, index)) return false;
        parent.Children().InsertAt(index + 1, t->panel);
        KeepInPlace(*t);
    } catch (...) {
        Wh_Log(L"Building buttons failed: %08X", winrt::to_hresult());
        ClearButtons(*t);
        uint32_t index;
        if (parent.Children().IndexOf(t->panel, index)) parent.Children().RemoveAt(index);
        return false;
    }

    // Hide the original and keep it hidden: Windows or other mods (Taskbar multi-tray) may make it
    // visible again. What they want is remembered: our buttons are shown only when it would be.
    t->hadLocalVisibility = ccb.ReadLocalValue(UIElement::VisibilityProperty()) != DependencyProperty::UnsetValue();
    t->wanted = ccb.Visibility();
    t->panel.Visibility(t->wanted);
    HideOriginal(*t);
    t->visibilityToken = ccb.RegisterPropertyChangedCallback(
        UIElement::VisibilityProperty(), [](DependencyObject const& sender, DependencyProperty const&) {
            Tray* t = FindTrayByOriginal(sender);
            if (!t || t->settingVisibility || g_unloading) return;
            t->visibilityTouched = true;
            t->wanted = t->ccb.Visibility();
            t->panel.Visibility(t->wanted);
            if (t->wanted == Visibility::Visible) HideOriginal(*t);
        });
    t->itemsSourceToken = ccb.RegisterPropertyChangedCallback(
        Controls::ItemsControl::ItemsSourceProperty(),
        [](DependencyObject const&, DependencyProperty const&) { QueueSync(); });
    t->itemsToken = ccb.as<Controls::ItemsControl>().Items().VectorChanged(
        [](auto const&, auto const&) { QueueSync(); });
    t->layoutToken = t->panel.LayoutUpdated([wnd](auto const&, auto const&) {
        for (auto& t : g_trays) {
            if (t->wnd != wnd) continue;
            auto children = t->parent.Children();
            uint32_t ccbIndex, panelIndex;
            if (children.IndexOf(t->ccb, ccbIndex) && children.IndexOf(t->panel, panelIndex) &&
                panelIndex != ccbIndex + 1) {
                QueueSync();
            }
        }
    });

    Wh_Log(L"Attached to %p: %zu buttons, glyph %.1f", wnd, t->buttons.size(), t->glyphSize);
    g_trays.push_back(std::move(t));
    return true;
}

std::vector<HWND> TaskbarWindows() {
    std::vector<HWND> out;
    EnumWindows(
        [](HWND wnd, LPARAM param) -> BOOL {
            DWORD pid;
            GetWindowThreadProcessId(wnd, &pid);
            if (pid != GetCurrentProcessId()) return TRUE;
            WCHAR cls[64];
            GetClassName(wnd, cls, ARRAYSIZE(cls));
            bool primary = !_wcsicmp(cls, L"Shell_TrayWnd");
            bool secondary = !_wcsicmp(cls, L"Shell_SecondaryTrayWnd");
            if (primary || (secondary && !g_settings.primaryOnly)) ((std::vector<HWND>*)param)->push_back(wnd);
            return TRUE;
        },
        (LPARAM)&out);
    return out;
}

bool SameItems(Tray const& t) {
    auto ic = t.ccb.as<Controls::ItemsControl>();
    auto items = ic.Items();
    if (items.Size() != t.items.size()) return false;
    for (uint32_t i = 0; i < items.Size(); i++) {
        if (items.GetAt(i) != t.items[i]) return false;
    }
    return true;
}

// Brings every taskbar to the wanted state. Cheap when nothing changed.
void Sync() {
    if (g_unloading) return;
    auto windows = TaskbarWindows();
    for (size_t i = 0; i < g_trays.size();) {
        auto& t = *g_trays[i];
        if (std::find(windows.begin(), windows.end(), t.wnd) == windows.end()) {
            RemoveTray(t);
            g_trays.erase(g_trays.begin() + i);
        } else {
            i++;
        }
    }
    for (HWND wnd : windows) {
        try {
            auto root = GetTaskbarXamlRoot(wnd);
            auto it = std::find_if(g_trays.begin(), g_trays.end(), [&](auto& t) { return t->wnd == wnd; });
            if (it != g_trays.end()) {
                auto& t = **it;
                bool valid = root && t.ccb.XamlRoot() == root &&
                             Media::VisualTreeHelper::GetParent(t.ccb) == t.parent &&
                             Media::VisualTreeHelper::GetParent(t.panel) == t.parent;
                if (valid && SameItems(t)) {
                    KeepInPlace(t);
                    if (BaseGlyphSize(t) != t.glyphSize) {
                        t.glyphSize = BaseGlyphSize(t);
                        for (auto& b : t.buttons) ApplySize(t, b);
                    }
                    continue;
                }
                Wh_Log(L"Rebuilding %p (%s)", wnd, valid ? L"items changed" : L"tray recreated");
                RemoveTray(t);
                g_trays.erase(it);
            }
            if (!root || !root.Content()) continue;
            if (auto ccb = FindByName(root.Content(), L"ControlCenterButton")) AttachTray(wnd, ccb);
        } catch (...) {
            Wh_Log(L"Sync %p: %08X", wnd, winrt::to_hresult());
        }
    }
}

void QueueSync() {
    if (g_syncQueued.exchange(true)) return;
    PostToUi(
        [] {
            g_syncQueued = false;
            Sync();
        },
        true);
}

// On the taskbar thread.
void Start() {
    if (g_unloading || g_started.exchange(true)) return;
    g_dispatcher = DispatcherQueue::GetForCurrentThread();
    if (!g_dispatcher) {
        g_started = false;
        return;
    }
    g_timer = g_dispatcher.CreateTimer();
    g_timer.Interval(std::chrono::seconds(2));
    g_timer.Tick([](auto const&, auto const&) {
        try {
            Sync();
        } catch (...) {
        }
    });
    g_timer.Start();
    Sync();
}

void Stop() {
    if (g_timer) {
        g_timer.Stop();
        g_timer = nullptr;
    }
    RemoveAll();
}

void RunOnTaskbarThread(std::function<void()> fn) {
    HWND wnd = FindWindow(L"Shell_TrayWnd", nullptr);
    DWORD pid;
    if (!wnd || !GetWindowThreadProcessId(wnd, &pid) || pid != GetCurrentProcessId()) return;
    DWORD thread = GetWindowThreadProcessId(wnd, nullptr);
    if (thread == GetCurrentThreadId()) {
        fn();
        return;
    }
    static const UINT msg = RegisterWindowMessage(L"Windhawk_RunFromWindowThread_" WH_MOD_ID);
    HHOOK hook = SetWindowsHookEx(
        WH_CALLWNDPROC,
        [](int code, WPARAM w, LPARAM l) -> LRESULT {
            auto* cwp = (CWPSTRUCT*)l;
            if (code == HC_ACTION && cwp->message == msg) {
                try {
                    (*(std::function<void()>*)cwp->lParam)();
                } catch (...) {
                    Wh_Log(L"taskbar thread: %08X", winrt::to_hresult());
                }
            }
            return CallNextHookEx(nullptr, code, w, l);
        },
        nullptr, thread);
    if (!hook) return;
    SendMessage(wnd, msg, 0, (LPARAM)&fn);
    UnhookWindowsHookEx(hook);
}

// ---------------------------------------------------------------------------
// Hooks

// A new system tray icon view: a taskbar or its tray is being created.
using IconView_ctor_t = void*(WINAPI*)(void*);
IconView_ctor_t IconView_ctor_Original;
void* WINAPI IconView_ctor_Hook(void* self) {
    void* result = IconView_ctor_Original(self);
    if (!g_unloading) {
        if (!g_started) {
            try {
                if (!g_dispatcher) g_dispatcher = DispatcherQueue::GetForCurrentThread();
                PostToUi(Start, true);
            } catch (...) {
            }
        } else {
            QueueSync();
        }
    }
    return result;
}

// "Perform speed test" in the network menu (the original button's and ours).
using NetworkPerformSpeedTestClicked_t = void(WINAPI*)(void*, void*, void*);
NetworkPerformSpeedTestClicked_t NetworkPerformSpeedTestClicked_Original;
void WINAPI NetworkPerformSpeedTestClicked_Hook(void* self, void* sender, void* args) {
    std::wstring url = g_unloading ? L"" : g_settings.speedTestUrl;
    if (url.empty()) return NetworkPerformSpeedTestClicked_Original(self, sender, args);
    Launch({url});
}

// The modules the system tray's types may live in, newest first. Before SystemTray.dll (Taskbar.View.dll
// 2604), they lived in Taskbar.View.dll.
const PCWSTR kSystemTrayModules[] = {L"SystemTray.dll", L"Taskbar.View.dll", L"ExplorerExtensions.dll"};

std::atomic<bool> g_systemTrayHooked;
std::atomic<bool> g_systemTrayRecheck;
std::mutex g_systemTrayLock;
std::vector<HMODULE> g_systemTrayTried;

bool HookSystemTray(HMODULE module);

// Hooks the first loaded module that has the system tray's types. Each module is tried once, and the
// search goes on until one has them: when Explorer starts, Taskbar.View.dll loads before SystemTray.dll
// and, on current builds, doesn't have them.
bool TryHookSystemTray(bool apply) {
    // Looking up symbols can load libraries, which comes back here through the LoadLibraryExW hook.
    thread_local bool busy = false;
    if (busy || g_systemTrayHooked) return g_systemTrayHooked;
    struct Reset {
        ~Reset() { busy = false; }
    } reset;
    busy = true;

    // Never waits: the LoadLibraryExW hook can run under the loader lock, which the thread doing the
    // search may need. A thread that finds the search busy leaves a recheck for the searching thread.
    g_systemTrayRecheck = true;
    while (g_systemTrayRecheck && !g_systemTrayHooked) {
        std::unique_lock lock(g_systemTrayLock, std::try_to_lock);
        if (!lock) return false;
        while (g_systemTrayRecheck.exchange(false)) {
            for (PCWSTR name : kSystemTrayModules) {
                HMODULE module = GetModuleHandle(name);
                if (!module || std::find(g_systemTrayTried.begin(), g_systemTrayTried.end(), module) !=
                                   g_systemTrayTried.end()) {
                    continue;
                }
                g_systemTrayTried.push_back(module);
                g_native = {};
                if (HookSystemTray(module)) {
                    Wh_Log(L"System tray types found in %s; icon click: %s", name,
                           g_native.IIconDataModel && g_native.makeIconClickedEventArgs &&
                                   (g_native.networkModel_OnIconClicked || g_native.volumeModel_OnIconClicked ||
                                    g_native.powerModel_OnIconClicked)
                               ? L"native"
                               : L"link only");
                    g_systemTrayHooked = true;
                    if (apply) Wh_ApplyHookOperations();
                    return true;
                }
                Wh_Log(L"No system tray types in %s", name);
            }
        }
    }
    return g_systemTrayHooked;
}

bool HookSystemTray(HMODULE module) {
#define SYM_PRODUCE(cls, itf, method) \
    L"public: virtual int __cdecl winrt::impl::produce<struct winrt::SystemTray::implementation::" cls ",struct winrt::SystemTray::" itf ">::" method
#define SYM_GUID(itf) L"struct guid::guid const winrt::impl::guid_v<struct winrt::SystemTray::" itf ">"
    WindhawkUtils::SYMBOL_HOOK hooks[] = {
        {{SYM_GUID(L"IIconViewModel")}, (void**)&g_native.IIconViewModel},
        {{SYM_GUID(L"IIconConfiguration")}, (void**)&g_native.IIconConfiguration},
        {{SYM_GUID(L"IIconContentView")}, (void**)&g_native.IIconContentView},
        {{SYM_GUID(L"IIconContentViewModel")}, (void**)&g_native.IIconContentViewModel, nullptr, true},
        {{SYM_GUID(L"ITextIconContentViewModel")}, (void**)&g_native.ITextIconContentViewModel, nullptr, true},
        {{SYM_GUID(L"ITextIconContent")}, (void**)&g_native.ITextIconContent, nullptr, true},
        {{SYM_GUID(L"IIconDataModel")}, (void**)&g_native.IIconDataModel, nullptr, true},
        {{SYM_PRODUCE(L"NetworkSystemTrayIconDataModel", L"IIconDataModel", L"OnIconClicked(void *)")},
         &g_native.networkModel_OnIconClicked, nullptr, true},
        {{SYM_PRODUCE(L"VolumeSystemTrayIconDataModel", L"IIconDataModel", L"OnIconClicked(void *)")},
         &g_native.volumeModel_OnIconClicked, nullptr, true},
        {{SYM_PRODUCE(L"PowerSystemTrayIconDataModel", L"IIconDataModel", L"OnIconClicked(void *)")},
         &g_native.powerModel_OnIconClicked, nullptr, true},
        {{L"auto __cdecl winrt::make<struct winrt::SystemTray::implementation::IconClickedEventArgs,"
          L"struct winrt::guid const &,struct winrt::Windows::Foundation::Point const &,"
          L"struct winrt::Windows::Foundation::Rect const &,bool &,bool &,bool &,"
          L"enum winrt::WindowsUdk::UI::Shell::InputDeviceKind const &>("
          L"struct winrt::guid const &,struct winrt::Windows::Foundation::Point const &,"
          L"struct winrt::Windows::Foundation::Rect const &,bool &,bool &,bool &,"
          L"enum winrt::WindowsUdk::UI::Shell::InputDeviceKind const &)"},
         (void**)&g_native.makeIconClickedEventArgs, nullptr, true},
        {{SYM_PRODUCE(L"IconViewModel", L"IIconViewModel", L"get_Configuration(void * *)")},
         &g_native.viewModel_get_Configuration},
        {{SYM_PRODUCE(L"IconViewModel", L"IIconViewModel", L"get_ContentVM(void * *)")},
         &g_native.viewModel_get_ContentVM},
        {{SYM_PRODUCE(L"IconViewModel", L"IIconViewModel", L"get_GlyphFontSize(double *)")},
         &g_native.viewModel_get_GlyphFontSize, nullptr, true},
        {{SYM_PRODUCE(L"IconConfiguration", L"IIconConfiguration", L"get_DataModel(void * *)")},
         &g_native.configuration_get_DataModel},
        {{SYM_PRODUCE(L"TextIconContent", L"IIconContentView", L"put_IconContentViewModel(void *)")},
         &g_native.textContent_put_ViewModel},
        {{SYM_PRODUCE(L"BatteryIconContent", L"IIconContentView", L"put_IconContentViewModel(void *)")},
         &g_native.batteryContent_put_ViewModel},
        {{SYM_PRODUCE(L"TextIconContent", L"ITextIconContent", L"put_GlyphFontSize(double)")},
         &g_native.textContent_put_GlyphFontSize, nullptr, true},
        {{SYM_PRODUCE(L"TextIconContentViewModel", L"IIconContentViewModel", L"get_ToolTipText(void * *)")},
         &g_native.contentVM_get_ToolTipText, nullptr, true},
        {{SYM_PRODUCE(L"TextIconContentViewModel", L"IIconContentViewModel", L"get_AutomationPropertyName(void * *)")},
         &g_native.contentVM_get_AutomationPropertyName, nullptr, true},
        {{SYM_PRODUCE(L"TextIconContentViewModel", L"ITextIconContentViewModel", L"get_ContextMenu(void * *)")},
         &g_native.textContentVM_get_ContextMenu, nullptr, true},
        {{L"public: __cdecl winrt::SystemTray::implementation::IconView::IconView(void)"},
         &IconView_ctor_Original, IconView_ctor_Hook, true},
        {{L"private: void __cdecl winrt::SystemTray::implementation::NetworkSystemTrayIconDataModel::"
          L"NetworkPerformSpeedTestClicked(struct winrt::Windows::Foundation::IInspectable const &,"
          L"struct winrt::Windows::UI::Xaml::RoutedEventArgs const &)"},
         &NetworkPerformSpeedTestClicked_Original, NetworkPerformSpeedTestClicked_Hook, true},
    };
#undef SYM_PRODUCE
#undef SYM_GUID
    return WindhawkUtils::HookSymbols(module, hooks, ARRAYSIZE(hooks));
}

bool HookTaskbar() {
    HMODULE module = LoadLibraryEx(L"taskbar.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return false;
    WindhawkUtils::SYMBOL_HOOK hooks[] = {
        {{LR"(const CTaskBand::`vftable'{for `ITaskListWndSite'})"}, &CTaskBand_vftable},
        {{LR"(const CSecondaryTaskBand::`vftable'{for `ITaskListWndSite'})"}, &CSecondaryTaskBand_vftable, nullptr, true},
        {{LR"(public: virtual class std::shared_ptr<class TaskbarHost> __cdecl CTaskBand::GetTaskbarHost(void)const )"},
         (void**)&CTaskBand_GetTaskbarHost},
        {{LR"(public: virtual class std::shared_ptr<class TaskbarHost> __cdecl CSecondaryTaskBand::GetTaskbarHost(void)const )"},
         (void**)&CSecondaryTaskBand_GetTaskbarHost, nullptr, true},
        {{LR"(public: int __cdecl TaskbarHost::FrameHeight(void)const )"}, &TaskbarHost_FrameHeight},
        {{LR"(public: void __cdecl std::_Ref_count_base::_Decref(void))"}, (void**)&Ref_count_base_Decref},
    };
    return WindhawkUtils::HookSymbols(module, hooks, ARRAYSIZE(hooks));
}

using LoadLibraryExW_t = decltype(&LoadLibraryExW);
LoadLibraryExW_t LoadLibraryExW_Original;
HMODULE WINAPI LoadLibraryExW_Hook(LPCWSTR name, HANDLE file, DWORD flags) {
    HMODULE module = LoadLibraryExW_Original(name, file, flags);
    // Only for the load of a module the types may live in: other libraries are also loaded from DllMain,
    // under the loader lock, where looking up symbols can deadlock.
    if (module && !g_systemTrayHooked && !g_unloading &&
        std::any_of(std::begin(kSystemTrayModules), std::end(kSystemTrayModules),
                    [module](PCWSTR m) { return GetModuleHandle(m) == module; })) {
        TryHookSystemTray(true);
    }
    return module;
}

// ---------------------------------------------------------------------------
// Mod lifecycle

BOOL Wh_ModInit() {
    LoadSettings();
    if (!HookTaskbar()) {
        Wh_Log(L"taskbar.dll symbols not found");
        return FALSE;
    }
    if (!TryHookSystemTray(false)) {
        Wh_Log(L"System tray module not loaded yet");
        auto loadLibrary = (LoadLibraryExW_t)GetProcAddress(GetModuleHandle(L"kernelbase.dll"), "LoadLibraryExW");
        WindhawkUtils::SetFunctionHook(loadLibrary, LoadLibraryExW_Hook, &LoadLibraryExW_Original);
    }
    return TRUE;
}

void Wh_ModAfterInit() {
    if (!g_systemTrayHooked) TryHookSystemTray(true);
    if (HasButton(Kind::Bluetooth)) WatchBluetooth();
    RunOnTaskbarThread(Start);
}

void Wh_ModBeforeUninit() {
    g_unloading = true;
    RunOnTaskbarThread(Stop);
}

void Wh_ModUninit() {
    StopWatchingBluetooth();
    for (int i = 0; i < 200 && g_pendingUi > 0; i++) Sleep(10);
}

void Wh_ModSettingsChanged() {
    LoadSettings();
    if (HasButton(Kind::Bluetooth)) WatchBluetooth();
    RunOnTaskbarThread([] {
        RemoveAll();
        Sync();
    });
}
