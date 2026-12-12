/**
 * This is open-source software licensed under the terms of the MIT License.
 *
 * Copyright (c) 2026 Petr Červinka - FortSoft <cervinka@fortsoft.eu>
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 **
 * Last modified for version 1.3.6.0
 */

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "AboutForm.h"
#include "AppSettings.h"
#include "HelpForm.h"
#include "FindForm.h"
#include "ModernPrintDialog.h"
#include "PrintSettings.h"
#include "main.h"
#include "Localization.h"
#include "MixedControls.h"
#include "ProgramIcons.h"
#include "PersistWindowState.h"
#include "PackedResource.h"
#include "Renderer.h"
#include "SelectionEdit.h"
#include "SystemDialogTemplate.h"
#include "Wow64Redirection.h"
#include "WindowRedrawScope.h"
#include "resource.h"
#include "MonitorInfo.h"
#include <windows.h>
#include <avrt.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <d2d1.h>
#include <richedit.h>
#include <richole.h>
#include <tom.h>
#include <wrl/client.h>
#include <RestartManager.h>
#include <shlobj.h>
#include <shellapi.h>
#include <usp10.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <winver.h>
#include <windowsx.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <exception>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "avrt.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "Version.lib")

/// Window classes and product constants
constexpr wchar_t PRODUCT_NAME[] = L"FlyingSolids";
constexpr wchar_t RENDER_CLASS[] = L"FortSoft.FlyingSolids.Render";
constexpr wchar_t SETTINGS_CLASS[] = L"FortSoft.FlyingSolids.Settings";
constexpr wchar_t INSTANCE_MUTEX[] = L"Local\\FortSoft.FlyingSolids.Standalone";
constexpr wchar_t INSTANCE_WINDOW_PROPERTY[] = L"FortSoft.FlyingSolids.Standalone.Window";
constexpr wchar_t WEBSITE_URL[] = L"https://fortsoft.eu/dispsavers/";
constexpr wchar_t SCREEN_SAVER_PATH_SUFFIX[] = L"\\FlyingSolids.scr";
constexpr wchar_t SCREEN_SAVER_EXTENSION[] = L".scr";
constexpr wchar_t STAGING_FILE_SUFFIX[] = L".installing";
constexpr wchar_t PNG_EXTENSION[] = L"png";
constexpr wchar_t MP4_EXTENSION[] = L"mp4";
constexpr wchar_t SHELL_OPEN_VERB[] = L"open";
constexpr wchar_t INSTALL_ELEVATED_ARGUMENT[] = L"/install-elevated";
constexpr wchar_t UNINSTALL_ELEVATED_ARGUMENT[] = L"/uninstall-elevated";
constexpr wchar_t KERNEL_LIBRARY[] = L"kernel32.dll";

/// Windows screen-saver registry constants
constexpr wchar_t DESKTOP_REGISTRY_PATH[] = L"Control Panel\\Desktop";
constexpr wchar_t SCREEN_SAVER_PATH_VALUE_NAME[] = L"SCRNSAVE.EXE";
constexpr wchar_t SCREEN_SAVER_ACTIVE_VALUE_NAME[] = L"ScreenSaveActive";

/// Settings-window layout and animation constants
constexpr int RECORDING_COMBO_WIDTH_DLU = 130;
constexpr int COMBO_BOX_MAX_VISIBLE_ITEMS = 13;
constexpr int MONITOR_COLUMN_COUNT = 8;
constexpr double SYSTEM_PREVIEW_SPEED_MULTIPLIER = 64.0;
constexpr wchar_t NO_ANIMATION_MONITORS[] = L"{none}";

/// Private messages, timers and subclass identifiers
constexpr UINT ENSURE_SETTINGS_CONTROL_VISIBLE = WM_APP + 1;
constexpr UINT RESTORE_SETTINGS_FOCUS = WM_APP + 2;
constexpr UINT ACTIVATE_APPLICATION_WINDOW = WM_APP + 3;
constexpr UINT UPDATE_SETTINGS_ACTION_BUTTONS = WM_APP + 4;
/// Nonzero wParam refreshes the system font before updating native control measurements.
constexpr UINT UPDATE_SETTINGS_CONTROL_METRICS = WM_APP + 5;
constexpr UINT UPDATE_MONITOR_ANIMATION_CONTROLS = WM_APP + 6;
constexpr UINT_PTR INFORMATION_TEXT_SUBCLASS_ID = 0xF504;
constexpr UINT_PTR COMBO_BOX_DROPDOWN_SUBCLASS_ID = 0xF505;
constexpr UINT SCREEN_SAVER_CHECK_INTERVAL = 1000;
constexpr UINT ANIMATION_CURSOR_HIDE_DELAY = 1000;

/// Optional Windows 7 power-request entry points, resolved without raising the minimum supported system.
using CreatePowerRequest = HANDLE(WINAPI*)(PREASON_CONTEXT);
using SetPowerRequest = BOOL(WINAPI*)(HANDLE, POWER_REQUEST_TYPE);
using GetSystemWow64DirectoryWFunction = UINT(WINAPI*)(LPWSTR, UINT);
using StartSession = DWORD(WINAPI*)(DWORD*, DWORD, WCHAR[]);
using EndSession = DWORD(WINAPI*)(DWORD);
using RegisterResources = DWORD(WINAPI*)(DWORD, UINT, LPCWSTR[], UINT, RM_UNIQUE_PROCESS[], UINT, LPCWSTR[]);
using GetList = DWORD(WINAPI*)(DWORD, UINT*, UINT*, RM_PROCESS_INFO[], LPDWORD);

/// Supported executable and screen-saver invocation modes.
enum class RunMode {
    Application,
    SettingsPreview,
    ScreenSaver,
    Preview,
    SelfTest,
    SelfTestAllMonitors
};

/// User-facing reason that prevents replacement of the installed saver file.
enum class ScreenSaverFileUse {
    None,
    Other,
    RunningSaver,
    SystemPreview,
    Settings
};

/// Z-order layers used to preserve clipped, full-width label controls.
enum class SettingsControlLayer {
    Foreground,
    Checkbox,
    Label
};

/// Controls describing one independent animation property.
struct AnimationControl {
    int id;
    AnimationProperty property;
    AnimationProperty dependency = AnimationProperty::Count;
};

/// Slider and label identifiers associated with one numeric animation property.
struct AnimationSliderControl {
    int id;
    int labelId;
    AnimationProperty property;
    int minimum;
    int maximum;
    int tickFrequency;
};

constexpr int ID_ANIMATION_PRIMARY = ID_CAMERA_STATIC;
constexpr int ID_ANIMATION_SECONDARY = ID_CAMERA_FLIGHT;
constexpr int ID_ANIMATION_GROUP = ID_SOLIDS_GROUP;
constexpr int ID_ALL_ANIMATIONS = ID_ALL_SOLIDS;
constexpr int ID_NO_ANIMATIONS = ID_NO_SOLIDS;
constexpr AnimationProperty ANIMATION_RADIO_PROPERTY = AnimationProperty::CameraFlight;
constexpr AnimationProperty ANIMATION_ENABLED_PROPERTY = AnimationProperty::EnabledSolids;
constexpr std::uint32_t ALL_ANIMATION_MASK = ALL_SOLID_MASK;
constexpr int ANIMATION_RADIO_IDS[]{ ID_CAMERA_STATIC, ID_CAMERA_FLIGHT };
constexpr int ANIMATION_TAB_CHECKBOX_IDS[]{ ID_AMBIENT_LIGHT, ID_RIM_LIGHT, ID_MAIN_LIGHT, ID_FILL_LIGHT };
constexpr AnimationSliderControl ANIMATION_SLIDERS[]{
    AnimationSliderControl{
        ID_OBJECT_SPEED,
        ID_OBJECT_SPEED_LABEL,
        AnimationProperty::ObjectSpeed,
        0,
        1600,
        100
    }, AnimationSliderControl{
        ID_CAMERA_SPEED,
        ID_CAMERA_SPEED_LABEL,
        AnimationProperty::CameraSpeed,
        0,
        1600,
        100
    }, AnimationSliderControl{
        ID_COPY_COUNT,
        ID_COPY_COUNT_LABEL,
        AnimationProperty::CopyCount,
        1,
        10,
        1
    }, AnimationSliderControl{
        ID_OBJECT_SIZE,
        ID_OBJECT_SIZE_LABEL,
        AnimationProperty::ObjectSize,
        50,
        200,
        25
    }
};

constexpr int OPAQUE_SETTINGS_LABEL_IDS[]{ ID_MONITOR_GROUP };
constexpr AnimationControl ANIMATION_CHECKBOXES[]{
    { ID_AMBIENT_LIGHT, AnimationProperty::AmbientLight },
    { ID_RIM_LIGHT, AnimationProperty::RimLight },
    { ID_MAIN_LIGHT, AnimationProperty::MainLight },
    { ID_FILL_LIGHT, AnimationProperty::FillLight }
};

/// Stable source metadata and displayed values of one monitor-list item.
struct MonitorListEntry {
    MonitorDetails details;
    std::array<std::wstring, MONITOR_COLUMN_COUNT> text;
};

/// Window categories belonging to processes that lock the saver file.
struct LockedScreenSaverWindows {
    std::vector<DWORD> processIds;
    bool settings = false;
    bool systemPreview = false;
    bool runningSaver = false;
};

/// Per-monitor animation window, simulation, renderer and worker thread.
struct RenderSurface {
    /// Initializes this monitor's independent simulation with the supplied seed.
    explicit RenderSurface(unsigned seed) : simulation(seed) {}

    /// Window and rendering state
    HWND window = nullptr;
    std::wstring monitorDevice;
    RECT bounds{};
    Simulation simulation;
    std::unique_ptr<Renderer> renderer;
    unsigned refreshRate = 60;
    double refreshFrequency = 60.0;
    POINT mousePosition{};
    ULONGLONG mouseMoved = 0;
    bool trackingMouse = false;
    bool cursorHidden = false;

    /// Render-thread state
    std::thread renderThread;
    std::mutex rendererMutex;
    std::atomic_bool stopRequested = false;
    std::atomic_uint renderedFrames = 0;
    std::mutex settingsMutex;
    MonitorAnimation runtimeSettings;
};

/// Process-wide state shared by the UI thread and all rendering threads.
struct Application {
    /// Instance, windows and operating-system handles
    HINSTANCE instance = nullptr;
    HWND controlWindow = nullptr;
    HWND previewParent = nullptr;
    HWND status = nullptr;
    HANDLE installProcess = nullptr;
    HANDLE screenSaverInhibition = nullptr;

    /// Invocation mode and owned model state
    RenderSurface* recordingSource = nullptr;
    RunMode mode = RunMode::Application;
    AppSettings settings{};
    std::vector<std::unique_ptr<RenderSurface>> surfaces;

    /// Application and screen-saver lifecycle
    std::atomic_bool paused = false;
    std::atomic_bool closing = false;
    bool confirmingClose = false;
    POINT initialMouse{};
    ULONGLONG saverStarted = 0;
    unsigned refreshRate = 60;

    /// Self-test state
    bool selfTestFailed = false;
    bool selfTestFlight = false;
    bool selfTestSnapshot = false;

    /// Screen-saver installation state
    bool changingScreenSaver = false;
    bool uninstallingScreenSaver = false;
};

/// Prepared native control values applied together after the complete monitor selection is known.
struct SettingsControlState {
    HWND window = nullptr;
    std::optional<bool> enabled;
    std::optional<UINT> check;
    std::optional<LONG> position;
    std::optional<std::wstring> caption;
    std::optional<bool> mixed;
};

/// Mutable state owned by one settings window.
struct SettingsWindowData {
    /// Settings model and monitor topology
    AppSettings original;
    AppSettings* settings = nullptr;
    std::vector<DisplayMonitor> monitors;
    std::vector<MonitorListEntry> monitorListEntries;
    std::vector<std::wstring> selectedAnimationDevices;
    int monitorSortColumn = -1;
    bool monitorSortAscending = true;
    bool monitorColumnsInitialized = false;
    bool monitorSelectionInitialized = false;
    bool monitorSelectionUpdatePending = false;

    /// Window resources
    HFONT systemDialogFont = nullptr;
    HWND lastFocusedControl = nullptr;
    HWND defaultButton = nullptr;
    HWND contentWindow = nullptr;
    DWORD scrollStyle = 0;

    /// Window mode and interaction state
    bool completed = false;
    bool appMode = false;
    bool screenSaverSettings = false;
    bool previewActive = false;
    AppLanguage language = LANG_EN_US;
    bool updating = false;

    /// Virtual content dimensions used by the scrollable layout
    int contentWidth = 0;
    int contentHeight = 0;
};

/// Settings reference and native font owned by one recording-settings dialog.
struct RecordingWindowData {
    AppSettings* settings = nullptr;
    HWND owner = nullptr;
    AppLanguage language = LANG_EN_US;
    HFONT font = nullptr;
    SIZE contentSize{};
    bool initialized = false;
    bool updatingLayout = false;
};

/// Retains native Unicode line-break analysis for the last information-edit text.
struct InformationWordBreakState {
    SCRIPT_STRING_ANALYSIS analysis = nullptr;
    std::wstring text;
};

/// Scroll-bar identifier, virtual extent and visible page size.
struct ScrollBarData {
    int bar;
    int extent;
    UINT page;
};

/// Child window paired with client-relative geometry for stable Z-order sorting.
struct PositionedControl {
    HWND window = nullptr;
    RECT rect{};
};

/// Font metrics used by the information-text renderer.
struct UiTextLine {
    LONG ascent;
    LONG descent;
    LONG gap;
};

/// Collects an immutable RTF snapshot without changing the RichEdit's selection or viewport.
struct PrintRtfCapture {
    std::vector<BYTE> bytes;
};

static const UINT printCompleteMessage = WM_APP + 62;
static const UINT modernPrintCompleteMessage = WM_APP + 9;

/// Application module and instance
static HINSTANCE hInstance = GetModuleHandleW(nullptr);
static Application* app = nullptr;
ProgramIcons programIcons;

/// Information windows
static HWND informationOwner = nullptr;
static HWND informationHelpWindow = nullptr;
static HWND informationAboutWindow = nullptr;
static HWND searchWindow = nullptr;
static thread_local HWND modalInformationOwner = nullptr;
static HANDLE printThread = nullptr;
static FindForm find;
static PrintSettings printSettings;
static PrintJob* activePrintJob = nullptr;
static ModernPrintDialog* modernPrint = nullptr;
static AppLanguage componentLanguage = LANG_EN_US;
static AppLanguage informationLanguage = LANG_EN_US;
static bool printDialogOpen = false;
static bool informationClosing = false;
static HelpForm helpForm;
static AboutForm aboutForm;
static PersistWindowState settingsWindowState;
static PersistWindowState aboutWindowState;
static HWND recordingSettingsWindow = nullptr;

/// Native Unicode line-break analysis
static InformationWordBreakState informationWordBreakState;

/// Cross-section forward declarations

/// Applies the selected animation monitors, creating or removing their render surfaces as needed.
static void ApplyAnimationMonitors();

/// Creates an animation window and initializes its independent simulation and renderer.
static bool AddRenderSurface(Application& application, const RECT& bounds, HWND parent, unsigned seed,
    const std::wstring& monitorDevice = std::wstring());

/// Starts installation or uninstallation according to the current screen-saver state.
static void RequestScreenSaverChange(HWND owner);

/// Extends settings text controls to the content edge and restores their clipping Z-order.
static void UpdateSettingsTextControlLayout(HWND parent);

/// Aligns settings text baselines using native control metrics.
static void UpdateSettingsControlMetrics(HWND window);

/// Installs the existing settings message handler on a native resource dialog.
static INT_PTR CALLBACK SettingsDialogProc(HWND window, UINT msg, WPARAM wParam, LPARAM lParam);

/// Measures current items in the dropdown font immediately before opening, adding borders, padding, and
/// scrollbar space. Limits the list to 13 visible items and keeps it at least as wide as its combo within
/// the monitor work area.
void UpdateComboBoxDropDownSize(HWND combo);

/// Returns the next available control in the declared settings tab sequence, retaining a disabled source as
/// its anchor.
static HWND FindSettingsTabTarget(HWND parent, const SettingsWindowData& data, HWND focused, bool backwards);

/// Updates the language and presentation mode of all open information windows.
static void RefreshInformationWindows(AppLanguage language);

/// Recomputes scroll ranges and preserves current virtual-content position.
static void UpdateSettingsScrollBars(HWND window, int contentWidth, int contentHeight, bool initialize);

/// Applies one horizontal or vertical scroll-bar request.
static bool ScrollSettingsWindow(HWND window, int bar, int request);

/// Converts a mouse-wheel gesture into virtual-content scrolling.
static bool ScrollSettingsWheel(HWND window, WPARAM wParam);

/// Clamps and applies an absolute settings scroll position.
static void SetSettingsScrollPosition(HWND window, int bar, int requestedPosition);

/// Scrolls the virtual client just enough to expose the newly focused control.
static void EnsureSettingsControlVisible(HWND window, HWND control);

/// Subclasses every tab stop that participates in explicit focus navigation.
static void InstallSettingsTabNavigation(HWND window);

/// Refreshes localized recording captions and metrics without replacing unconfirmed choices.
static void RefreshRecordingSettingsWindow(HWND window, RecordingWindowData& data);

/// Associates information windows with their owner and synchronizes search targets and language.
static void InitializeInformationCommands(HWND window, HWND help, HWND about, AppLanguage selectedLanguage);

/// Updates the shared information language and refreshes Find when it changes.
static void SetInformationLanguage(AppLanguage selectedLanguage);

/// Refreshes the Help and About search targets and closes Find when both forms are gone.
static void UpdateFindWindows(HWND help, HWND about);

/// Returns the text edit in the last active Help or About form, retaining that form during search input.
static HWND TextTarget();

/// Routes the modeless Find form and information-window keyboard commands.
static bool TranslateInformationMessage(MSG& message);

/// Handles search, print completion and Help commands for the owning information window.
static bool HandleInformationMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

/// Captures immutable text before opening the selected native printing path.
static void PrintReport();

/// Prints the captured pages and posts completion without accessing the originating edit.
static DWORD WINAPI PrintDocument(void* parameter);

/// Releases a completed classic print job on the UI thread.
static void CompletePrint(PrintJob* job);

/// Releases the notification reference and any still-active modern print source.
static void CompleteModernPrint(ModernPrintDialog* completed);

/// Closes Find, cancels outstanding print jobs and drains their queued completion notifications.
static void CloseInformationCommands();

/// Routes dialog-loop keyboard messages through the information-window command handlers.
static LRESULT CALLBACK InformationModalFilter(int code, WPARAM wParam, LPARAM lParam) {
    MSG* message = reinterpret_cast<MSG*>(lParam);
    if (code == MSGF_DIALOGBOX
            && message->message >= WM_KEYFIRST
            && message->message <= WM_KEYLAST
            && TranslateModalInformationMessage(modalInformationOwner, *message)) {
        return 1;
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

/// Saves captured Help placement without committing pending animation preferences.
static void SaveHelpWindowState(PersistWindowState* sender, const PersistWindowStateEventArgs&,
        void* context) {
    AppSettings* settings = static_cast<AppSettings*>(context);
    if (settings != nullptr) {
        settings->helpWindowState = sender->GetState();
        SaveInformationWindowPositions(*settings);
    }
}

/// Loads the Help template with the application's effective initial dialog font.
DLGTEMPLATE* LoadHelpFormTemplate(HINSTANCE instance, HWND owner) {
    return LoadSystemDialogTemplate(instance, IDD_HELP, owner);
}

/// Applies application-specific Help icons and native themes.
void ApplyHelpFormStyle(HWND window) {
    const int ids[] = {
        ID_INFO_TEXT,
        ID_INFO_CLOSE,
        ID_INFO_SIZE_GRIP
    };
    for (int id : ids) {
        SetWindowTheme(GetDlgItem(window, id), nullptr, nullptr);
    }
    SetWindowTheme(window, nullptr, nullptr);
    ApplyInformationFormIcons(window, app->instance);
}

/// Updates the Help captions and text from the owning application's current preferences.
void RefreshHelpForm(HWND window, HWND owner) {
    const SettingsWindowData* data =
        reinterpret_cast<const SettingsWindowData*>(GetWindowLongPtrW(owner, GWLP_USERDATA));
    if (data == nullptr) {
        return;
    }
    std::wstring title = std::wstring(PRODUCT_NAME) + L" — " + GetLocalizedText(data->language, TXT_HELP);
    SetWindowTextW(window, title.c_str());
    std::wstring text = InformationHelpText(data->language, data->appMode);
    SetDlgItemTextW(window, ID_INFO_TEXT, text.c_str());
    SetDlgItemTextW(window, ID_INFO_CLOSE, Mnemonic(data->language, TXT_CLOSE).c_str());
}

/// Attaches the application's Help text behavior and persisted placement.
bool InitializeHelpForm(HWND window, HWND owner, PersistWindowState& placement) {
    SettingsWindowData* data =
        reinterpret_cast<SettingsWindowData*>(GetWindowLongPtrW(owner, GWLP_USERDATA));
    if (data == nullptr || data->settings == nullptr) {
        return false;
    }
    HWND text = GetDlgItem(window, ID_INFO_TEXT);
    SendMessageW(text, EM_SETWORDBREAKPROC, 0, reinterpret_cast<LPARAM>(InformationWordBreakProc));
    if (!SetWindowSubclass(text, InformationTextSubclassProc, INFORMATION_TEXT_SUBCLASS_ID, 0)) {
        return false;
    }
    RefreshHelpForm(window, owner);
    SendMessageW(text, EM_SETSEL, 0, 0);
    placement.SetSavingOptions(PersistWindowStateSavingOptions::None);
    placement.SetDetectionOptions(WindowDetectionOptions::NoDetection);
    placement.SetUseWindowsDefaultLocation(false);
    placement.SetUseWindowsDefaultSize(false);
    placement.Load(data->settings->helpWindowState);
    placement.SetDisableSaveSize(false);
    placement.SetDisableSaveWindowState(false);
    placement.SetSavedHandler(SaveHelpWindowState, data->settings);
    const PersistWindowStateData& saved = placement.GetState();
    bool defaultPosition = saved.x == CW_USEDEFAULT || saved.y == CW_USEDEFAULT;
    if (defaultPosition && !PositionInformationWindowByWindowsDefault(window)
            || !placement.Attach(window, "HelpForm")) {
        return false;
    }
    UpdateInformationWindowsTopmost(owner);
    return true;
}

/// Handles application-specific Help messages without changing the shared form's lifetime.
INT_PTR HandleHelpFormMessage(HWND, HWND owner, PersistWindowState& placement, UINT message,
        WPARAM wParam, LPARAM) {
    if (message == WM_HELP) {
        SendMessageW(owner, WM_COMMAND, ID_HELP_CONTENTS, 0);
        return TRUE;
    }
    if (message == WM_SYSCOMMAND && (wParam & 0xFFF0) == SC_SCREENSAVE && ShouldInhibitScreenSaver()) {
        return TRUE;
    }
    if (message == WM_NCDESTROY) {
        ResetInformationWordBreak();
        placement.SetSavedHandler(nullptr);
    }
    return FALSE;
}

/// Synchronizes application commands after Help is shown or closed.
void HelpFormVisibilityChanged(HWND window, HWND) {
    UpdateFindWindows(window, aboutForm.GetWindow());
}

/// Appends search and printing instructions to the selected application or screen-saver help.
std::wstring InformationHelpText(AppLanguage language, bool applicationMode) {
    std::wstring text =
        GetLocalizedText(language, applicationMode ? TXT_APPLICATION_HELP : TXT_SCREEN_SAVER_HELP);
    text += L"\r\n\r\n";
    text += GetLocalizedText(language, TXT_INFORMATION_TOOLS_HELP);
    return text;
}

/// Persists the saved window placements through the application settings.
void SaveInformationWindowPositions(const AppSettings& settings) {
    settings.SaveWindowPositions();
}

/// Borrows the cached application icon at the requested native dimensions.
HICON LoadInformationFormIcon(HINSTANCE, int size) {
    return programIcons.LoadIconAtIndex(0, size, size);
}

/// Applies the shared small and large icons for the information window and its current DPI.
void ApplyInformationFormIcons(HWND window, HINSTANCE, int iconIndex) {
    programIcons.Apply(window, iconIndex);
}

/// Runs a native modal information dialog while routing its keyboard input through the shared handlers.
INT_PTR ShowModalInformationForm(HINSTANCE instance, const DLGTEMPLATE* definition, HWND owner,
        DLGPROC procedure, LPARAM parameter) {
    HWND previous = modalInformationOwner;
    modalInformationOwner = owner;
    HHOOK hook = SetWindowsHookExW(WH_MSGFILTER, InformationModalFilter, nullptr, GetCurrentThreadId());
    if (hook == nullptr) {
        modalInformationOwner = previous;
        OutputDebugStringW(L"Could not install the modal information-dialog message filter.\n");
        return -1;
    }
    INT_PTR result = DialogBoxIndirectParamW(instance, definition, owner, procedure, parameter);
    if (!UnhookWindowsHookEx(hook)) {
        OutputDebugStringW(L"Could not release the modal information-dialog message filter.\n");
    }
    modalInformationOwner = previous;
    return result;
}

/// Returns the effective DPI through the shared system-dialog implementation.
UINT WindowDpi(HWND window) {
    return GetSystemDialogDpi(window);
}

/// Creates an owned system dialog font for the target window's DPI.
HFONT CreateUiFont(HWND window) {
    return CreateSystemDialogFont(window);
}

/// Returns a control's window bounds mapped into its parent's client coordinates.
RECT ControlRect(HWND window, HWND parent) {
    RECT rectangle = RECT{};
    GetWindowRect(window, &rectangle);
    MapWindowPoints(HWND_DESKTOP, parent, reinterpret_cast<POINT*>(&rectangle), 2);
    return rectangle;
}

/// Positions and sizes a control without activation, Z-order changes or copied stale pixels.
void PlaceControl(HWND window, int x, int y, int width, int height) {
    SetWindowPos(window, nullptr, x, y, width > 0 ? width : 1, height > 0 ? height : 1,
        SWP_NOZORDER | SWP_NOACTIVATE);
}

/// Reads text metrics from the control's current font and reports whether measurement succeeded.
bool ReadControlMetrics(HWND control, TEXTMETRICW* metrics) {
    HDC dc = GetDC(control);
    if (!dc) {
        return false;
    }
    HFONT font = reinterpret_cast<HFONT>(SendMessageW(control, WM_GETFONT, 0, 0));
    HGDIOBJ old = font ? SelectObject(dc, font) : nullptr;
    bool success = GetTextMetricsW(dc, metrics) != FALSE;
    if (old) {
        SelectObject(dc, old);
    }
    ReleaseDC(control, dc);
    return success;
}

/// Returns the native selected-text rectangle used for combo-box baseline alignment.
bool ComboBoxTextRect(HWND combo, RECT* rectangle) {
    COMBOBOXINFO information = {};
    information.cbSize = sizeof(information);
    if (!GetComboBoxInfo(combo, &information)) {
        return false;
    }
    *rectangle = information.rcItem;
    return true;
}

/// Fits native combo selection and list-item heights to its current font and system borders.
void UpdateComboBoxMetrics(HWND combo) {
    LRESULT selectionHeight = SendMessageW(combo, CB_GETITEMHEIGHT, static_cast<WPARAM>(-1), 0);
    TEXTMETRICW metrics = TEXTMETRICW{};
    if (selectionHeight == CB_ERR || !ReadControlMetrics(combo, &metrics)) {
        return;
    }
    LONG height = metrics.tmHeight + 2 * GetSystemMetrics(SM_CYBORDER);
    if (selectionHeight != height) {
        SendMessageW(combo, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), height);
    }
    if (SendMessageW(combo, CB_GETITEMHEIGHT, 0, 0) != metrics.tmHeight) {
        SendMessageW(combo, CB_SETITEMHEIGHT, 0, metrics.tmHeight);
    }
}

/// Calculates the rendered text baseline in screen coordinates from native control content and font metrics.
LONG ControlTextBaseline(HWND control) {
    RECT rectangle = RECT{};
    GetClientRect(control, &rectangle);
    POINT origin = POINT{};
    ClientToScreen(control, &origin);
    TEXTMETRICW metrics = TEXTMETRICW{};
    ReadControlMetrics(control, &metrics);
    wchar_t name[32];
    GetClassNameW(control, name, 32);
    LONG textTop = 0;
    if (CompareStringOrdinal(name, -1, L"EDIT", -1, TRUE) == CSTR_EQUAL) {
        SendMessageW(control, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&rectangle));
        textTop = rectangle.top;
    } else if (CompareStringOrdinal(name, -1, L"COMBOBOX", -1, TRUE) == CSTR_EQUAL) {
        if (ComboBoxTextRect(control, &rectangle)) {
            textTop = rectangle.top + (rectangle.bottom - rectangle.top - metrics.tmHeight) / 2;
        }
    } else if (CompareStringOrdinal(name, -1, L"BUTTON", -1, TRUE) == CSTR_EQUAL) {
        HTHEME theme = GetWindowTheme(control);
        LONG textHeight = metrics.tmHeight;
        LONG type = GetWindowLongW(control, GWL_STYLE) & BS_TYPEMASK;
        if (!theme) {
            rectangle.bottom -= GetSystemMetrics(SM_CYBORDER);
        } else if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON) {
            RECT content = RECT{};
            if (SUCCEEDED(GetThemeBackgroundContentRect(theme, nullptr, 1, 1, &rectangle, &content))) {
                rectangle = content;
            }
        } else if (type == BS_CHECKBOX || type == BS_AUTOCHECKBOX) {
            SIZE glyph = SIZE{};
            if (SUCCEEDED(GetThemePartSize(theme, nullptr, 3, 1, nullptr, TS_TRUE, &glyph))
                    && glyph.cy > textHeight) {
                textHeight = glyph.cy;
            }
        }
        textTop = rectangle.top + (rectangle.bottom - rectangle.top - textHeight) / 2;
    } else if (CompareStringOrdinal(name, -1, L"STATIC", -1, TRUE) == CSTR_EQUAL
            && GetWindowLongW(control, GWL_STYLE) & SS_CENTERIMAGE) {
        textTop = (rectangle.bottom - rectangle.top - metrics.tmHeight) / 2;
    }
    return origin.y + textTop + metrics.tmAscent;
}

/// Moves a control vertically to match the reference control's rendered text baseline.
void AlignControlBaseline(HWND control, HWND reference) {
    LONG distance = ControlTextBaseline(reference) - ControlTextBaseline(control);
    if (distance) {
        RECT bounds = ControlRect(control, GetParent(control));
        SetWindowPos(control, nullptr, bounds.left, bounds.top + distance, 0, 0,
            SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    }
}

/// Fits an edit's text inset and height to current font and theme metrics, including edits inside combo
/// boxes.
void UpdateEditMetrics(HWND edit, HWND enclosingCombo) {
    HWND frameWindow = enclosingCombo ? enclosingCombo : edit;
    RECT bounds = RECT{};
    POINT client = POINT{};
    if (!GetWindowRect(frameWindow, &bounds) || !ClientToScreen(edit, &client)) {
        return;
    }
    TEXTMETRICW metrics = TEXTMETRICW{};
    if (!ReadControlMetrics(edit, &metrics)) {
        return;
    }
    LONG contentLeft = GetSystemMetrics(SM_CXEDGE) + GetSystemMetrics(SM_CXBORDER);
    LONG contentTop = GetSystemMetrics(SM_CYEDGE) + GetSystemMetrics(SM_CYBORDER);
    LONG contentBottom = contentTop;
    if (GetWindowTheme(frameWindow)) {
        HTHEME theme = OpenThemeData(nullptr, L"Combobox");
        if (theme) {
            RECT frame = RECT{ 0, 0, bounds.right - bounds.left, bounds.bottom - bounds.top };
            RECT content = RECT{};
            if (SUCCEEDED(GetThemeBackgroundContentRect(theme, nullptr, 5, 1, &frame, &content))) {
                contentLeft = content.left;
                contentTop = content.top;
                contentBottom = frame.bottom - content.bottom;
            }
            CloseThemeData(theme);
        }
    }
    LONG borderWidth = client.x - bounds.left - (enclosingCombo ? GetSystemMetrics(SM_CXBORDER) : 0);
    LONG leftMargin = contentLeft > borderWidth ? contentLeft - borderWidth : 0;
    DWORD margins = static_cast<DWORD>(SendMessageW(edit, EM_GETMARGINS, 0, 0));
    if (LOWORD(margins) != leftMargin) {
        SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN, MAKELPARAM(leftMargin, 0));
    }
    LONG height = metrics.tmHeight + contentTop + contentBottom + 2 * GetSystemMetrics(SM_CYBORDER);
    if (!enclosingCombo && height != bounds.bottom - bounds.top) {
        SetWindowPos(edit, nullptr, 0, 0, bounds.right - bounds.left, height,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

/// Copies a rich-text stream into memory and reports allocation failures to the native streaming API.
static DWORD CALLBACK CapturePrintRtf(DWORD_PTR cookie, LPBYTE bytes, LONG count, LONG* copied) {
    PrintRtfCapture* captured = reinterpret_cast<PrintRtfCapture*>(cookie);
    try {
        captured->bytes.insert(captured->bytes.end(), bytes, bytes + count);
        *copied = count;
        return ERROR_SUCCESS;
    } catch (const std::exception& error) {
        OutputDebugStringA("Capturing RTF for printing failed: ");
        OutputDebugStringA(error.what());
        OutputDebugStringA("\n");
        *copied = 0;
        return ERROR_NOT_ENOUGH_MEMORY;
    }
}

/// Reads one native character-format run through TOM without moving the visible selection.
static bool CapturePrintRun(ITextRange* range, UINT start, UINT end, PrintTextRun& run) {
    Microsoft::WRL::ComPtr<ITextFont> font;
    if (FAILED(range->GetFont(&font))) {
        return false;
    }
    BSTR rawName = nullptr;
    if (FAILED(font->GetName(&rawName))) {
        return false;
    }
    std::unique_ptr<wchar_t, decltype(&SysFreeString)> name(rawName, SysFreeString);
    float size = 0;
    LONG color = 0;
    LONG bold = tomFalse;
    LONG italic = tomFalse;
    LONG underline = tomFalse;
    LONG strike = tomFalse;
    bool captured = SUCCEEDED(font->GetSize(&size))
        && SUCCEEDED(font->GetForeColor(&color))
        && SUCCEEDED(font->GetBold(&bold))
        && SUCCEEDED(font->GetItalic(&italic))
        && SUCCEEDED(font->GetUnderline(&underline))
        && SUCCEEDED(font->GetStrikeThrough(&strike));
    if (!captured || !name || !*name || size <= 0) {
        return false;
    }
    run.start = start;
    run.length = end - start;
    run.color = color == tomAutoColor ? RGB(0, 0, 0) : static_cast<COLORREF>(color);
    run.heightTwips = static_cast<LONG>(size * 20.0f + 0.5f);
    run.weight = bold == tomTrue ? FW_BOLD : FW_NORMAL;
    run.italic = italic == tomTrue;
    run.underline = underline != tomFalse;
    run.strikeOut = strike == tomTrue;
    wcsncpy_s(run.family, name.get(), _TRUNCATE);
    return true;
}

/// Applies captured character formats to a complete modern layout or a page-relative text range.
static HRESULT FormatPrintLayout(const PrintJob* job, IUnknown* text, IUnknown* drawing, UINT start,
        UINT length) {
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> target;
    HRESULT result = text->QueryInterface(IID_PPV_ARGS(&layout));
    if (SUCCEEDED(result)) {
        result = drawing->QueryInterface(IID_PPV_ARGS(&target));
    }
    for (UINT index = 0; SUCCEEDED(result) && index < job->formatCount; ++index) {
        const PrintTextRun& run = job->formats[index];
        UINT first = std::max(start, run.start);
        UINT end = std::min(start + length, run.start + run.length);
        if (first >= end) {
            continue;
        }
        DWRITE_TEXT_RANGE range{ first - start, end - first };
        result = layout->SetFontFamilyName(run.family, range);
        if (SUCCEEDED(result)) {
            result = layout->SetFontSize(run.heightTwips / 15.0f, range);
        }
        if (SUCCEEDED(result)) {
            result = layout->SetFontWeight(static_cast<DWRITE_FONT_WEIGHT>(run.weight), range);
        }
        if (SUCCEEDED(result)) {
            DWRITE_FONT_STYLE style = run.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
            result = layout->SetFontStyle(style, range);
        }
        if (SUCCEEDED(result)) {
            result = layout->SetUnderline(run.underline, range);
        }
        if (SUCCEEDED(result)) {
            result = layout->SetStrikethrough(run.strikeOut, range);
        }
        D2D1_COLOR_F color{ GetRValue(run.color) / 255.0f, GetGValue(run.color) / 255.0f,
            GetBValue(run.color) / 255.0f, 1.0f };
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
        if (SUCCEEDED(result)) {
            result = target->CreateSolidColorBrush(color, &brush);
        }
        if (SUCCEEDED(result)) {
            result = layout->SetDrawingEffect(brush.Get(), range);
        }
    }
    return result;
}

/// Captures the RichEdit's RTF, native font and immutable modern-print formatting runs.
static bool CaptureRichPrintJob(PrintJob* job, HWND edit) {
    Microsoft::WRL::ComPtr<IRichEditOle> ole;
    if (!SendMessageW(edit, EM_GETOLEINTERFACE, 0, reinterpret_cast<LPARAM>(ole.GetAddressOf()))) {
        return false;
    }
    Microsoft::WRL::ComPtr<ITextDocument> document;
    Microsoft::WRL::ComPtr<ITextRange> range;
    if (FAILED(ole.As(&document)) || FAILED(document->Range(0, 0, &range))) {
        return false;
    }
    try {
        std::vector<PrintTextRun> formats;
        LONG position = 0;
        LONG length = lstrlenW(job->report);
        while (position < length) {
            LONG count = 0;
            LONG end = 0;
            bool measured = SUCCEEDED(range->SetRange(position, position + 1))
                && SUCCEEDED(range->Expand(tomCharFormat, &count))
                && SUCCEEDED(range->GetEnd(&end));
            end = std::min(end, length);
            PrintTextRun run{};
            if (!measured || end <= position || !CapturePrintRun(range.Get(), position, end, run)) {
                return false;
            }
            formats.push_back(run);
            position = end;
        }
        PrintRtfCapture rtf;
        EDITSTREAM stream{};
        stream.dwCookie = reinterpret_cast<DWORD_PTR>(&rtf);
        stream.pfnCallback = CapturePrintRtf;
        SendMessageW(edit, EM_STREAMOUT, SF_RTF, reinterpret_cast<LPARAM>(&stream));
        if (stream.dwError
                || rtf.bytes.empty()
                || rtf.bytes.size() > MAXDWORD
                || formats.size() > MAXDWORD / sizeof(PrintTextRun)) {
            return false;
        }
        job->richText = static_cast<BYTE*>(HeapAlloc(GetProcessHeap(), 0, rtf.bytes.size()));
        job->formats = static_cast<PrintTextRun*>(HeapAlloc(GetProcessHeap(), 0,
            formats.size() * sizeof(PrintTextRun)));
        if (!job->richText || !job->formats) {
            return false;
        }
        memcpy(job->richText, rtf.bytes.data(), rtf.bytes.size());
        memcpy(job->formats, formats.data(), formats.size() * sizeof(PrintTextRun));
        job->richTextSize = static_cast<ULONG>(rtf.bytes.size());
        job->formatCount = static_cast<UINT>(formats.size());
        job->formatLayout = FormatPrintLayout;
        CHARFORMAT2W font{};
        font.cbSize = sizeof(font);
        SendMessageW(edit, EM_GETCHARFORMAT, SCF_DEFAULT, reinterpret_cast<LPARAM>(&font));
        job->fontDpi = 1440;
        job->font.lfHeight = -font.yHeight;
        job->font.lfWidth = 0;
        job->font.lfWeight = font.dwEffects & CFE_BOLD ? FW_BOLD : FW_NORMAL;
        job->font.lfItalic = static_cast<BYTE>((font.dwEffects & CFE_ITALIC) != 0);
        job->font.lfUnderline = static_cast<BYTE>((font.dwEffects & CFE_UNDERLINE) != 0);
        job->font.lfStrikeOut = static_cast<BYTE>((font.dwEffects & CFE_STRIKEOUT) != 0);
        wcsncpy_s(job->font.lfFaceName, font.szFaceName, _TRUNCATE);
        return true;
    } catch (const std::exception& error) {
        OutputDebugStringA("Capturing character formats for printing failed: ");
        OutputDebugStringA(error.what());
        OutputDebugStringA("\n");
        return false;
    }
}

/// Captures text, rich formatting, font, DPI, margins and title independently of later edits.
PrintJob* CapturePrintJob(HWND owner, HWND edit, const wchar_t* title, const RECT& margins) {
    PrintJob* job = static_cast<PrintJob*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(PrintJob)));
    if (!job) {
        return nullptr;
    }
    job->target = owner;
    job->fontDpi = WindowDpi(edit);
    HFONT font = reinterpret_cast<HFONT>(SendMessageW(edit, WM_GETFONT, 0, 0));
    HFONT systemFont = font ? nullptr : CreateUiFont(edit);
    if (!font) {
        font = systemFont;
    }
    job->report = CopyControlText(edit);
    bool captured = job->report && GetObjectW(font, sizeof(job->font), &job->font) == sizeof(job->font);
    if (systemFont) {
        DeleteObject(systemFont);
    }
    wchar_t className[32]{};
    GetClassNameW(edit, className, ARRAYSIZE(className));
    if (captured && !_wcsicmp(className, MSFTEDIT_CLASS)) {
        captured = CaptureRichPrintJob(job, edit);
    }
    if (!captured) {
        FreePrintJob(job);
        return nullptr;
    }
    wcsncpy_s(job->title, title, _TRUNCATE);
    job->margins = margins;
    return job;
}

/// Captures the active report and attaches the printer selected through the classic print dialog.
PrintJob* ChooseReportPrinter(HWND owner, HWND edit, const wchar_t* title, PrintSettings& settings,
        wchar_t* error, int errorCapacity) {
    error[0] = 0;
    PrintJob* job = CapturePrintJob(owner, edit, title, settings.GetMargins());
    if (!job) {
        wcsncpy_s(error, errorCapacity, T(TXT_PRINT_FAILED), _TRUNCATE);
        return nullptr;
    }
    job->printer = settings.ChoosePrinter(owner, &job->printToFile, T(TXT_PRINT_FAILED),
        error, errorCapacity);
    if (!job->printer) {
        FreePrintJob(job);
        return nullptr;
    }
    return job;
}

/// Paginates and prints the captured text with its font and margins while honoring cancellation.
bool PrintReportPages(PrintJob* job) {
    if (job->canceled || !job->fontDpi) {
        return false;
    }
    PrintLayout layout;
    RECT area = PrintContentRect(job->printer, job->margins);
    if (!layout.Initialize(*job, job->printer, area, GetDeviceCaps(job->printer, LOGPIXELSX),
        GetDeviceCaps(job->printer, LOGPIXELSY))) {
        return false;
    }
    DOCINFOW document = DOCINFOW{};
    document.cbSize = sizeof(document);
    document.lpszDocName = job->title;
    document.lpszOutput = job->printToFile ? L"FILE:" : nullptr;
    bool started = !job->canceled && StartDocW(job->printer, &document) > 0;
    bool success = started;
    for (UINT page = 0; page < layout.GetPageCount() && success; ++page) {
        if (job->canceled || StartPage(job->printer) <= 0) {
            success = false;
            break;
        }
        success = layout.DrawPage(job->printer, page) && EndPage(job->printer) > 0;
    }
    if (success && !job->canceled) {
        success = EndDoc(job->printer) > 0;
    } else {
        success = false;
    }
    if (!success) {
        DWORD failure = GetLastError();
        if (failure == ERROR_CANCELLED || failure == ERROR_PRINT_CANCELLED) {
            InterlockedExchange(&job->canceled, 1);
        }
        if (started) {
            AbortDoc(job->printer);
        }
    }
    return success;
}

/// Returns a borrowed localized UI string in the current application language.
const wchar_t* T(TextId id) {
    return GetLocalizedText(componentLanguage, id);
}

/// Returns the language currently used by the shared information-window components.
int GetApplicationLanguage() {
    return componentLanguage;
}

/// Maps shared regular-expression diagnostic keys to the application's localized messages.
const wchar_t* GetLocalizedText(AppLanguage language, std::string_view key) {
    if (key == "regexInvalid") {
        return GetLocalizedText(language, TXT_REGEX_INVALID);
    }
    if (key == "regexEscape") {
        return GetLocalizedText(language, TXT_REGEX_ESCAPE);
    }
    if (key == "regexBracket") {
        return GetLocalizedText(language, TXT_REGEX_BRACKET);
    }
    if (key == "regexParenthesis") {
        return GetLocalizedText(language, TXT_REGEX_PARENTHESIS);
    }
    if (key == "regexRepeat") {
        return GetLocalizedText(language, TXT_REGEX_REPEAT);
    }
    if (key == "regexRange") {
        return GetLocalizedText(language, TXT_REGEX_RANGE);
    }
    if (key == "regexComplexity") {
        return GetLocalizedText(language, TXT_REGEX_COMPLEXITY);
    }
    return L"";
}

/// Associates information windows with their owner and synchronizes search targets and language.
static void InitializeInformationCommands(HWND window, HWND help, HWND about, AppLanguage selectedLanguage) {
    informationOwner = window;
    informationClosing = false;
    UpdateFindWindows(help, about);
    SetInformationLanguage(selectedLanguage);
}

/// Updates the shared information language and refreshes Find when it changes.
static void SetInformationLanguage(AppLanguage selectedLanguage) {
    componentLanguage = selectedLanguage;
    if (informationLanguage != selectedLanguage) {
        informationLanguage = selectedLanguage;
        find.RefreshLanguage();
    }
}

/// Refreshes the Help and About search targets and closes Find when both forms are gone.
static void UpdateFindWindows(HWND help, HWND about) {
    informationHelpWindow = help;
    informationAboutWindow = about;
    HWND target = TextTarget();
    find.SetTarget(target);
    if (target == nullptr && help == nullptr && about == nullptr) {
        find.Close();
    }
}

/// Returns the text edit in the last active Help or About form, retaining that form during search input.
static HWND TextTarget() {
    HWND active = GetActiveWindow();
    if (active != nullptr && (active == informationHelpWindow || active == informationAboutWindow)) {
        searchWindow = active;
    }
    if (searchWindow != nullptr
            && (searchWindow == informationHelpWindow || searchWindow == informationAboutWindow)) {
        return GetDlgItem(searchWindow, ID_INFO_TEXT);
    }
    searchWindow = nullptr;
    return nullptr;
}

/// Routes the modeless Find form and information-window keyboard commands.
static bool TranslateInformationMessage(MSG& message) {
    find.SetTarget(TextTarget());
    HWND active = GetActiveWindow();
    if (message.message == WM_KEYDOWN
            && active != nullptr
            && (active == informationHelpWindow || active == informationAboutWindow)) {
        bool control = GetKeyState(VK_CONTROL) < 0;
        if (control && message.wParam == L'F') {
            find.Show(informationOwner, app->settings.GetRegistryPath());
            return true;
        }
        if (message.wParam == VK_F3) {
            find.FindNext(informationOwner, GetKeyState(VK_SHIFT) < 0);
            return true;
        }
        if (control && message.wParam == L'P') {
            PrintReport();
            return true;
        }
    }
    return find.Translate(&message);
}

/// Handles search, print completion and Help commands for the owning information window.
static bool HandleInformationMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (window != informationOwner) {
        return false;
    }
    if (message == findVisibilityChangedMessage) {
        UpdateInformationWindowsTopmost(informationOwner);
        return true;
    }
    if (message == findMatchMessage) {
        HWND target = reinterpret_cast<HWND>(wParam);
        HWND dialog = reinterpret_cast<HWND>(lParam);
        if (target == informationHelpWindow || target == informationAboutWindow) {
            ShowWindow(target, SW_SHOWNOACTIVATE);
            SetWindowPos(target, dialog, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
        return true;
    }
    if (message == printCompleteMessage) {
        CompletePrint(reinterpret_cast<PrintJob*>(lParam));
        return true;
    }
    if (message == modernPrintCompleteMessage) {
        CompleteModernPrint(reinterpret_cast<ModernPrintDialog*>(lParam));
        return true;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == ID_HELP_CONTENTS) {
        SendMessageW(informationOwner, WM_COMMAND, ID_HELP, 0);
        return true;
    }
    return false;
}

/// Captures immutable text before opening the selected native printing path.
static void PrintReport() {
    if (informationClosing || printThread || modernPrint || printDialogOpen) {
        return;
    }
    HWND edit = TextTarget();
    if (edit == nullptr) {
        return;
    }
    HWND window = GetParent(edit);
    wchar_t title[MAX_PATH] = {};
    GetWindowTextW(window, title, ARRAYSIZE(title));
    if (UseModernPrintDialog() && !IsUserAnAdmin()) {
        PrintJob* snapshot = CapturePrintJob(informationOwner, edit, title, printSettings.GetMargins());
        if (snapshot == nullptr) {
            MessageBoxW(window, T(TXT_PRINT_FAILED), PRODUCT_NAME, MB_OK | MB_ICONERROR);
            return;
        }
        modernPrint = CreateModernPrint(snapshot, printSettings, modernPrintCompleteMessage);
        if (modernPrint == nullptr) {
            MessageBoxW(window, T(TXT_PRINT_FAILED), PRODUCT_NAME, MB_OK | MB_ICONERROR);
            return;
        }
        HRESULT result = ShowModernPrint(modernPrint, window);
        if (SUCCEEDED(result)) {
            return;
        }
        if (modernPrint != nullptr) {
            CloseModernPrint(modernPrint);
            modernPrint = nullptr;
        }
        if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED) || informationClosing || !IsWindow(window)) {
            return;
        }
    }
    wchar_t error[512] = {};
    printDialogOpen = true;
    PrintJob* job = ChooseReportPrinter(window, edit, title, printSettings, error, ARRAYSIZE(error));
    printDialogOpen = false;
    if (job == nullptr) {
        if (*error) {
            MessageBoxW(window, error, PRODUCT_NAME, MB_OK | MB_ICONERROR);
        }
        return;
    }
    job->target = informationOwner;
    activePrintJob = job;
    printThread = CreateThread(nullptr, 0, PrintDocument, job, 0, nullptr);
    if (printThread == nullptr) {
        FreePrintJob(job);
        activePrintJob = nullptr;
        MessageBoxW(window, T(TXT_PRINT_FAILED), PRODUCT_NAME, MB_OK | MB_ICONERROR);
    }
}

/// Prints the captured pages and posts completion without accessing the originating edit.
static DWORD WINAPI PrintDocument(void* parameter) {
    PrintJob* job = static_cast<PrintJob*>(parameter);
    job->success = PrintReportPages(job);
    PostMessageW(job->target, printCompleteMessage, 0, reinterpret_cast<LPARAM>(job));
    return 0;
}

/// Releases a completed classic print job on the UI thread.
static void CompletePrint(PrintJob* job) {
    if (job != activePrintJob) {
        return;
    }
    WaitForSingleObject(printThread, INFINITE);
    CloseHandle(printThread);
    printThread = nullptr;
    bool failed = !job->success && !job->canceled;
    FreePrintJob(job);
    activePrintJob = nullptr;
    if (failed && !informationClosing) {
        MessageBoxW(informationOwner, T(TXT_PRINT_FAILED), PRODUCT_NAME, MB_OK | MB_ICONERROR);
    }
}

/// Releases the notification reference and any still-active modern print source.
static void CompleteModernPrint(ModernPrintDialog* completed) {
    if (completed != modernPrint) {
        ReleaseModernPrint(completed);
        return;
    }
    bool failed = CloseModernPrint(modernPrint);
    modernPrint = nullptr;
    ReleaseModernPrint(completed);
    if (failed && !informationClosing) {
        MessageBoxW(informationOwner, T(TXT_PRINT_FAILED), PRODUCT_NAME, MB_OK | MB_ICONERROR);
    }
}

/// Closes Find, cancels outstanding print jobs and drains their queued completion notifications.
static void CloseInformationCommands() {
    informationClosing = true;
    find.Close();
    find.SetTarget(nullptr);
    if (modernPrint != nullptr) {
        CloseModernPrint(modernPrint);
        modernPrint = nullptr;
    }
    if (printThread != nullptr) {
        InterlockedExchange(&activePrintJob->canceled, 1);
        CancelDC(activePrintJob->printer);
        WaitForSingleObject(printThread, INFINITE);
        CloseHandle(printThread);
        FreePrintJob(activePrintJob);
        printThread = nullptr;
        activePrintJob = nullptr;
    }
    if (informationOwner != nullptr) {
        MSG pending = {};
        while (PeekMessageW(&pending, informationOwner, modernPrintCompleteMessage,
                modernPrintCompleteMessage, PM_REMOVE)) {
            ReleaseModernPrint(reinterpret_cast<ModernPrintDialog*>(pending.lParam));
        }
        while (PeekMessageW(&pending, informationOwner, printCompleteMessage,
                printCompleteMessage, PM_REMOVE)) {
            OutputDebugStringW(L"Discarded a completed print notification during shutdown.\r\n");
        }
    }
    informationOwner = nullptr;
    informationHelpWindow = nullptr;
    informationAboutWindow = nullptr;
    searchWindow = nullptr;
}

/// Resolves an explicit language preference or falls back to the operating system.
static AppLanguage ResolvedLanguage(const AppSettings& settings) {
    if (settings.language >= 0 && settings.language < static_cast<int>(LANG_COUNT)) {
        return static_cast<AppLanguage>(settings.language);
    }
    return DetectSystemLanguage();
}

/// Returns the language currently visible in application-owned windows.
static AppLanguage ActiveLanguage() {
    if (app) {
        return ResolvedLanguage(app->settings);
    }
    return DetectSystemLanguage();
}

/// Appends one monitor reported by EnumDisplayMonitors to the caller's collection.
static BOOL CALLBACK CollectDisplayMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM parameter) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) {
        return TRUE;
    }
    std::vector<DisplayMonitor>* monitors = reinterpret_cast<std::vector<DisplayMonitor>*>(parameter);
    monitors->push_back(DisplayMonitor{
        info.rcMonitor,
        info.rcWork,
        info.szDevice,
        (info.dwFlags & MONITORINFOF_PRIMARY) != 0
    });
    return TRUE;
}

/// Orders displays with the primary first, then by their top and left screen coordinates.
static bool CompareDisplayMonitors(const DisplayMonitor& left, const DisplayMonitor& right) {
    if (left.primary != right.primary) {
        return left.primary;
    }
    if (left.rect.top != right.rect.top) {
        return left.rect.top < right.rect.top;
    }
    return left.rect.left < right.rect.left;
}

/// Enumerates displays with the primary monitor first and stable geometric ordering.
static std::vector<DisplayMonitor> AvailableMonitors() {
    std::vector<DisplayMonitor> monitors;
    EnumDisplayMonitors(nullptr, nullptr, CollectDisplayMonitor, reinterpret_cast<LPARAM>(&monitors));
    std::stable_sort(monitors.begin(), monitors.end(), CompareDisplayMonitors);
    return monitors;
}

/// Initializes stable per-monitor camera defaults from the current topology.
static void InitializeMonitorAnimations(AppSettings& settings, const std::vector<DisplayMonitor>& monitors) {
    std::vector<std::wstring> devices;
    devices.reserve(monitors.size());
    for (const DisplayMonitor& monitor : monitors) {
        devices.push_back(monitor.device);
    }
    settings.InitializeMonitorAnimations(devices);
}

/// Chooses the saved monitor, otherwise the first available secondary display.
static std::size_t PreferredMonitorIndex(const std::vector<DisplayMonitor>& monitors,
        const std::wstring& device) {
    for (std::size_t index = 0; index < monitors.size(); index++) {
        if (!device.empty() && _wcsicmp(monitors[index].device.c_str(), device.c_str()) == 0) {
            return index;
        }
    }
    for (std::size_t index = 0; index < monitors.size(); index++) {
        if (!monitors[index].primary) {
            return index;
        }
    }
    return 0;
}

/// Tests membership in the semicolon-delimited monitor-device setting.
static bool MonitorDeviceSelected(const std::wstring& devices, const std::wstring& device) {
    std::size_t begin = 0;
    while (begin <= devices.size()) {
        const std::size_t end = devices.find(L';', begin);
        const std::wstring token =
            devices.substr(begin, end == std::wstring::npos ? std::wstring::npos : end - begin);
        if (!token.empty() && _wcsicmp(token.c_str(), device.c_str()) == 0) {
            return true;
        }
        if (end == std::wstring::npos) {
            break;
        }
        begin = end + 1;
    }
    return false;
}

/// Serializes selected monitor device names for registry storage.
static std::wstring JoinMonitorDevices(const std::vector<DisplayMonitor>& monitors,
        const std::vector<std::size_t>& indices) {
    std::wstring result;
    for (const std::size_t index : indices) {
        if (index >= monitors.size()) {
            continue;
        }
        if (!result.empty()) {
            result += L';';
        }
        result += monitors[index].device;
    }
    return result;
}

/// Resolves persisted device names to indices in the current monitor topology.
static std::vector<std::size_t> SelectedMonitorIndices(const std::vector<DisplayMonitor>& monitors,
        const std::wstring& devices) {
    std::vector<std::size_t> result;
    for (std::size_t index = 0; index < monitors.size(); index++) {
        if (MonitorDeviceSelected(devices, monitors[index].device)) {
            result.push_back(index);
        }
    }
    return result;
}

/// Reports whether standalone animation is explicitly disabled on every monitor.
static bool NoAnimationMonitorsSelected(const std::wstring& devices) {
    return _wcsicmp(devices.c_str(), NO_ANIMATION_MONITORS) == 0;
}

/// Finds a device in the current monitor topology without depending on ListView row order.
static std::size_t MonitorIndexForDevice(const std::vector<DisplayMonitor>& monitors,
        const std::wstring& device) {
    for (std::size_t index = 0; index < monitors.size(); index++) {
        if (_wcsicmp(monitors[index].device.c_str(), device.c_str()) == 0) {
            return index;
        }
    }
    return monitors.size();
}

/// Finds an existing animation surface by its persistent monitor device name.
static RenderSurface* MonitorSurface(const std::wstring& device) {
    if (app) {
        for (const std::unique_ptr<RenderSurface>& surface : app->surfaces) {
            if (_wcsicmp(surface->monitorDevice.c_str(), device.c_str()) == 0) {
                return surface.get();
            }
        }
    }
    return nullptr;
}

/// Returns the output whose recording remains active across monitor-selection changes.
static RenderSurface* RecordingSurface() {
    return app ? app->recordingSource : nullptr;
}

/// Keeps capture and status commands on the recording source, otherwise using the first active surface.
static RenderSurface* PrimarySurface() {
    RenderSurface* recording = RecordingSurface();
    if (recording) {
        return recording;
    }
    if (app && !app->surfaces.empty()) {
        return app->surfaces.front().get();
    }
    return nullptr;
}

/// Reports whether the primary surface has a rendered frame and can accept capture commands.
static bool HasReadyPrimarySurface() {
    RenderSurface* surface = PrimarySurface();
    return surface
        && surface->renderer
        && surface->renderedFrames.load(std::memory_order_relaxed) != 0
        && !surface->stopRequested.load(std::memory_order_relaxed);
}

/// Reports whether any animation surface can accept a global pause or resume command.
static bool HasReadyAnimationSurface() {
    if (!app) {
        return false;
    }
    for (const std::unique_ptr<RenderSurface>& surface : app->surfaces) {
        if (surface->renderer
                && surface->renderedFrames.load(std::memory_order_relaxed) != 0
                && !surface->stopRequested.load(std::memory_order_relaxed)) {
            return true;
        }
    }
    return false;
}

/// Reports whether a top-level window is shown on the current virtual desktop and is not minimized.
static bool IsUncloakedWindowVisible(HWND window) {
    if (!IsWindowVisible(window) || IsIconic(window)) {
        return false;
    }
    DWORD cloaked = 0;
    DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    return cloaked == 0;
}

/// Reports whether the animation's desktop is currently displayed rather than locked or switched away.
static bool IsAnimationDesktopVisible() {
    HDESK inputDesktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (!inputDesktop) {
        return false;
    }
    wchar_t inputName[256]{};
    wchar_t threadName[256]{};
    DWORD req = 0;
    bool visible = GetUserObjectInformationW(inputDesktop, UOI_NAME, inputName, sizeof(inputName), &req);
    if (visible) {
        const HDESK threadDesktop = GetThreadDesktop(GetCurrentThreadId());
        visible = GetUserObjectInformationW(threadDesktop, UOI_NAME, threadName, sizeof(threadName), &req)
            && _wcsicmp(inputName, threadName) == 0;
    }
    CloseDesktop(inputDesktop);
    return visible;
}

/// Reports whether a covering window can be treated as opaque when checking animation visibility.
static bool IsOpaqueWindow(HWND window) {
    if ((GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_LAYERED) == 0) {
        return true;
    }
    COLORREF colorKey = 0;
    BYTE alpha = 0;
    DWORD flags = 0;
    return GetLayeredWindowAttributes(window, &colorKey, &alpha, &flags)
        && (flags & LWA_COLORKEY) == 0
        && ((flags & LWA_ALPHA) == 0 || alpha == 255);
}

/// Removes one opaque window's shape from the remaining visible animation region.
static void SubtractCoveringWindow(HRGN visible, HWND window) {
    RECT bounds{};
    if (!GetWindowRect(window, &bounds)) {
        return;
    }
    HRGN covering = CreateRectRgn(0, 0, 0, 0);
    if (!covering) {
        return;
    }
    if (GetWindowRgn(window, covering) != ERROR) {
        OffsetRgn(covering, bounds.left, bounds.top);
    } else {
        SetRectRgn(covering, bounds.left, bounds.top, bounds.right, bounds.bottom);
    }
    CombineRgn(visible, visible, covering, RGN_DIFF);
    DeleteObject(covering);
}

/// Reports whether any on-screen part of an animation client area remains uncovered by opaque windows.
static bool IsAnimationWindowVisible(HWND window) {
    if (!IsUncloakedWindowVisible(window)) {
        return false;
    }
    RECT bounds{};
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (!GetClientRect(window, &bounds)
            || !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONULL), &monitor)) {
        return false;
    }
    MapWindowPoints(window, HWND_DESKTOP, reinterpret_cast<POINT*>(&bounds), 2);
    if (!IntersectRect(&bounds, &bounds, &monitor.rcMonitor)) {
        return false;
    }
    HRGN visible = CreateRectRgn(bounds.left, bounds.top, bounds.right, bounds.bottom);
    if (!visible) {
        return false;
    }
    for (HWND covering = GetWindow(window, GW_HWNDPREV);
            covering;
            covering = GetWindow(covering, GW_HWNDPREV)) {
        if (IsUncloakedWindowVisible(covering) && IsOpaqueWindow(covering)) {
            SubtractCoveringWindow(visible, covering);
        }
        if (GetRgnBox(visible, &bounds) == NULLREGION) {
            break;
        }
    }
    const bool uncovered = GetRgnBox(visible, &bounds) > NULLREGION;
    DeleteObject(visible);
    return uncovered;
}

/// Enables screen-saver inhibition only for an opted-in, unpaused standalone animation that is actually
/// visible.
bool ShouldInhibitScreenSaver() {
    if (!app
            || app->mode != RunMode::Application
            || !app->settings.preventScreenSaver
            || app->paused.load(std::memory_order_relaxed)
            || app->closing.load(std::memory_order_relaxed)
            || !IsAnimationDesktopVisible()) {
        return false;
    }
    for (const std::unique_ptr<RenderSurface>& surface : app->surfaces) {
        const MonitorAnimation& animation = app->settings.AnimationForMonitor(surface->monitorDevice);
        if (animation.Value(ANIMATION_ENABLED_PROPERTY) != 0
                && surface->renderer
                && surface->renderedFrames.load(std::memory_order_relaxed) != 0
                && !surface->stopRequested.load(std::memory_order_relaxed)
                && IsAnimationWindowVisible(surface->window)) {
            return true;
        }
    }
    return false;
}

/// Releases the process-owned display request without changing the user's screen-saver configuration.
static void ReleaseScreenSaverInhibition(Application& application) {
    if (application.screenSaverInhibition) {
        CloseHandle(application.screenSaverInhibition);
        application.screenSaverInhibition = nullptr;
    }
}

/// Uses a Windows 7 display request while animation is visible; older systems retain native SC_SCREENSAVE
/// handling.
static void UpdateScreenSaverInhibition() {
    if (!app) {
        return;
    }
    if (!ShouldInhibitScreenSaver()) {
        ReleaseScreenSaverInhibition(*app);
        return;
    }
    if (app->screenSaverInhibition) {
        return;
    }
    HMODULE kernel = GetModuleHandleW(KERNEL_LIBRARY);
    if (!kernel) {
        return;
    }
    const CreatePowerRequest createRequest =
        reinterpret_cast<CreatePowerRequest>(GetProcAddress(kernel, "PowerCreateRequest"));
    const SetPowerRequest setRequest =
        reinterpret_cast<SetPowerRequest>(GetProcAddress(kernel, "PowerSetRequest"));
    if (!createRequest || !setRequest) {
        return;
    }
    REASON_CONTEXT reason{};
    reason.Version = POWER_REQUEST_CONTEXT_VERSION;
    reason.Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
    reason.Reason.SimpleReasonString = const_cast<wchar_t*>(GetLocalizedText(ActiveLanguage(),
        TXT_PREVENT_SCREEN_SAVER));
    HANDLE request = createRequest(&reason);
    if (request == INVALID_HANDLE_VALUE) {
        return;
    }
    if (!setRequest(request, PowerRequestDisplayRequired)) {
        CloseHandle(request);
        return;
    }
    app->screenSaverInhibition = request;
}

/// Publishes UI settings atomically to every render thread.
static void SyncRuntimeSettings(Application& application) {
    for (const std::unique_ptr<RenderSurface>& surface : application.surfaces) {
        const std::lock_guard lock(surface->settingsMutex);
        surface->runtimeSettings = application.settings.AnimationForMonitor(surface->monitorDevice);
    }
}

/// Takes one coherent snapshot without holding a lock during simulation, rendering or presentation.
static MonitorAnimation SurfaceAnimationSettings(RenderSurface& surface) {
    const std::lock_guard lock(surface.settingsMutex);
    return surface.runtimeSettings;
}

/// Removes leading and trailing Unicode whitespace.
static std::wstring Trim(std::wstring value) {
    while (!value.empty() && iswspace(value.front())) {
        value.erase(value.begin());
    }
    while (!value.empty() && iswspace(value.back())) {
        value.pop_back();
    }
    return value;
}

/// Returns the fully qualified path of the running module.
static std::wstring ExecutablePath() {
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    path.resize(length);
    return path;
}

/// Chooses the first existing shell folder from a preferred and fallback pair.
static std::wstring ExistingKnownFolder(int primaryFolder, int fallbackFolder) {
    wchar_t path[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, primaryFolder, nullptr, SHGFP_TYPE_CURRENT, path))) {
        const DWORD attributes = GetFileAttributesW(path);
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            return path;
        }
    }
    path[0] = L'\0';
    if (SUCCEEDED(SHGetFolderPathW(nullptr, fallbackFolder, nullptr, SHGFP_TYPE_CURRENT, path))) {
        const DWORD attributes = GetFileAttributesW(path);
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            return path;
        }
    }
    return std::wstring{};
}

/// Creates a collision-resistant local file name from the current wall-clock time.
static std::wstring TimestampedFileName(const wchar_t* extension) {
    SYSTEMTIME localTime{};
    GetLocalTime(&localTime);
    wchar_t name[96]{};
    swprintf_s(name, L"%s-%04u-%02u-%02u-%02u-%02u-%02u.%s", PRODUCT_NAME, localTime.wYear, localTime.wMonth,
        localTime.wDay, localTime.wHour, localTime.wMinute, localTime.wSecond, extension);
    return name;
}

/// Reports whether the running image uses the screen-saver file extension.
static bool IsScrExecutable() {
    const std::wstring path = ExecutablePath();
    const std::size_t dot = path.find_last_of(L'.');
    return dot != std::wstring::npos && _wcsicmp(path.c_str() + dot, SCREEN_SAVER_EXTENSION) == 0;
}

/// Returns the canonical native-system-directory path of the installed saver.
static std::wstring ScreenSaverDestinationPath() {
    wchar_t systemDirectory[MAX_PATH]{};
    const UINT length = GetSystemDirectoryW(systemDirectory, MAX_PATH);
    if (length > 0 && length < MAX_PATH) {
        return std::wstring(systemDirectory) + SCREEN_SAVER_PATH_SUFFIX;
    }
    return std::wstring{};
}

/// Enumerates historical installation paths that may require cleanup.
static std::vector<std::wstring> LegacyScreenSaverPaths() {
    std::vector<std::wstring> paths;
    wchar_t windowsDirectory[MAX_PATH]{};
    const UINT windowsLength = GetWindowsDirectoryW(windowsDirectory, MAX_PATH);
    if (windowsLength > 0 && windowsLength < MAX_PATH) {
        paths.emplace_back(std::wstring(windowsDirectory) + SCREEN_SAVER_PATH_SUFFIX);
    }
    wchar_t wow64Directory[MAX_PATH]{};
    const HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    const GetSystemWow64DirectoryWFunction getSystemWow64Directory =
        reinterpret_cast<GetSystemWow64DirectoryWFunction>(kernel
            ? GetProcAddress(kernel, "GetSystemWow64DirectoryW")
            : nullptr);
    const UINT wow64Length = getSystemWow64Directory ? getSystemWow64Directory(wow64Directory, MAX_PATH) : 0;
    if (wow64Length > 0 && wow64Length < MAX_PATH) {
        paths.emplace_back(std::wstring(wow64Directory) + SCREEN_SAVER_PATH_SUFFIX);
    }
    return paths;
}

/// Compares two nonempty Windows paths case-insensitively.
static bool SamePath(const std::wstring& first, const std::wstring& second) {
    return !first.empty() && !second.empty() && _wcsicmp(first.c_str(), second.c_str()) == 0;
}

/// Removes one known file and treats an already absent file as success.
static bool RemoveFileIfPresent(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
    }
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return false;
    }
    if ((attributes & FILE_ATTRIBUTE_READONLY) != 0
            && !SetFileAttributesW(path.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY)) {
        return false;
    }
    return DeleteFileW(path.c_str()) != FALSE;
}

/// Removes only known legacy copies outside the canonical destination.
static bool RemoveLegacyScreenSaverCopies() {
    const std::wstring destination = ScreenSaverDestinationPath();
    for (const std::wstring& path : LegacyScreenSaverPaths()) {
        if (!SamePath(path, destination) && !RemoveFileIfPresent(path)) {
            return false;
        }
    }
    return true;
}

/// Recognizes canonical and historical installation paths.
static bool IsProductScreenSaverPath(const std::wstring& path) {
    if (SamePath(path, ScreenSaverDestinationPath())) {
        return true;
    }
    for (const std::wstring& legacy : LegacyScreenSaverPaths()) {
        if (SamePath(path, legacy)) {
            return true;
        }
    }
    return false;
}

/// Tests whether the canonical screen-saver file currently exists.
static bool IsScreenSaverInstalled() {
    const std::wstring destination = ScreenSaverDestinationPath();
    if (destination.empty()) {
        return false;
    }
    const Wow64Redirection wow64Redirection;
    const DWORD attributes = GetFileAttributesW(destination.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

/// Classifies a Restart Manager process by inspecting its top-level windows.
static BOOL CALLBACK InspectLockedScreenSaverWindow(HWND window, LPARAM parameter) {
    LockedScreenSaverWindows& state = *reinterpret_cast<LockedScreenSaverWindows*>(parameter);
    DWORD processId = 0;
    GetWindowThreadProcessId(window, &processId);
    if (std::find(state.processIds.begin(), state.processIds.end(), processId) == state.processIds.end()) {
        return TRUE;
    }
    wchar_t className[96]{};
    GetClassNameW(window, className, static_cast<int>(std::size(className)));
    if (_wcsicmp(className, SETTINGS_CLASS) == 0) {
        state.settings = true;
    } else if (_wcsicmp(className, RENDER_CLASS) == 0) {
        if ((GetWindowLongPtrW(window, GWL_STYLE) & WS_CHILD) != 0) {
            state.systemPreview = true;
        } else {
            state.runningSaver = true;
        }
    }
    return TRUE;
}

/// Uses Restart Manager to identify how the installed saver is currently used.
static ScreenSaverFileUse CurrentScreenSaverFileUse() {
    const std::wstring path = ScreenSaverDestinationPath();
    if (path.empty()) {
        return ScreenSaverFileUse::None;
    }
    const HMODULE restartManager = LoadLibraryW(L"rstrtmgr.dll");
    if (!restartManager) {
        return ScreenSaverFileUse::None;
    }
    const StartSession startSession =
        reinterpret_cast<StartSession>(GetProcAddress(restartManager, "RmStartSession"));
    const EndSession endSession =
        reinterpret_cast<EndSession>(GetProcAddress(restartManager, "RmEndSession"));
    const RegisterResources registerResources =
        reinterpret_cast<RegisterResources>(GetProcAddress(restartManager, "RmRegisterResources"));
    const GetList getList = reinterpret_cast<GetList>(GetProcAddress(restartManager, "RmGetList"));
    if (!startSession || !endSession || !registerResources || !getList) {
        FreeLibrary(restartManager);
        return ScreenSaverFileUse::None;
    }
    DWORD session = 0;
    WCHAR sessionKey[CCH_RM_SESSION_KEY + 1]{};
    LockedScreenSaverWindows windows;
    if (startSession(&session, 0, sessionKey) == ERROR_SUCCESS) {
        LPCWSTR files[]{ path.c_str() };
        if (registerResources(session, 1, files, 0, nullptr, 0, nullptr) == ERROR_SUCCESS) {
            UINT needed = 0;
            UINT count = 0;
            DWORD rebootReasons = 0;
            DWORD status = getList(session, &needed, &count, nullptr, &rebootReasons);
            if (status == ERROR_MORE_DATA && needed > 0) {
                std::vector<RM_PROCESS_INFO> processes(needed);
                count = needed;
                status = getList(session, &needed, &count, processes.data(), &rebootReasons);
                if (status == ERROR_SUCCESS) {
                    for (UINT index = 0; index < count; index++) {
                        windows.processIds.push_back(processes[index].Process.dwProcessId);
                    }
                }
            }
        }
        endSession(session);
    }
    FreeLibrary(restartManager);
    if (windows.processIds.empty()) {
        return ScreenSaverFileUse::None;
    }
    EnumChildWindows(GetDesktopWindow(), InspectLockedScreenSaverWindow, reinterpret_cast<LPARAM>(&windows));
    if (windows.settings) {
        return ScreenSaverFileUse::Settings;
    }
    if (windows.systemPreview) {
        return ScreenSaverFileUse::SystemPreview;
    }
    if (windows.runningSaver) {
        return ScreenSaverFileUse::RunningSaver;
    }
    return ScreenSaverFileUse::Other;
}

/// Produces a precise localized recovery instruction after uninstall failure.
static std::wstring UninstallationFailureStatus(AppLanguage language) {
    switch (CurrentScreenSaverFileUse()) {
        case ScreenSaverFileUse::Settings:
            return GetLocalizedText(language, TXT_UNINSTALLATION_BLOCKED_BY_SETTINGS);
        case ScreenSaverFileUse::SystemPreview:
            return GetLocalizedText(language, TXT_UNINSTALLATION_BLOCKED_BY_SYSTEM_PREVIEW);
        case ScreenSaverFileUse::RunningSaver:
            return GetLocalizedText(language, TXT_UNINSTALLATION_BLOCKED_BY_RUNNING_SAVER);
        default:
            return GetLocalizedText(language, TXT_UNINSTALLATION_FAILED);
    }
}

/// Extracts the preview-parent handle from the conventional /p argument.
static HWND ParseParentHandle(const std::wstring& commandLine) {
    const wchar_t* text = commandLine.c_str();
    while (*text && !iswdigit(*text)) {
        ++text;
    }
    return reinterpret_cast<HWND>(static_cast<ULONG_PTR>(_wcstoui64(text, nullptr, 0)));
}

/// Reads the rational monitor refresh rate through the existing modern API and Vista display-mode path.
static double CurrentRefreshRate(HWND window) {
    const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) {
        return 60.0;
    }
    DisplayMonitor display;
    display.device = info.szDevice;
    const std::vector<DisplayMonitor> displays{ display };
    const std::vector<MonitorDetails> details = ReadMonitorDetails(displays);
    if (!details.empty() && details.front().refreshRate.Denominator != 0) {
        const DISPLAYCONFIG_RATIONAL rate = details.front().refreshRate;
        const double frequency = static_cast<double>(rate.Numerator) / rate.Denominator;
        if (frequency >= 24.0 && frequency <= 360.0) {
            return frequency;
        }
    }
    return 120.0;
}

/// Acquires the standalone-instance mutex without waiting for another running instance.
static HANDLE AcquireApplicationInstance(bool& primary, const wchar_t* name = INSTANCE_MUTEX) {
    primary = false;
    HANDLE mutex = CreateMutexW(nullptr, FALSE, name);
    if (!mutex) {
        return nullptr;
    }
    const DWORD result = WaitForSingleObject(mutex, 0);
    primary = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
    if (!primary && result != WAIT_TIMEOUT) {
        CloseHandle(mutex);
        return nullptr;
    }
    return mutex;
}

/// Releases and closes the mutex owned by the primary standalone instance.
static void ReleaseApplicationInstance(HANDLE mutex) {
    ReleaseMutex(mutex);
    CloseHandle(mutex);
}

/// Finds the standalone settings window without matching screen-saver settings windows.
static BOOL CALLBACK FindApplicationWindow(HWND window, LPARAM parameter) {
    if (GetPropW(window, INSTANCE_WINDOW_PROPERTY)) {
        HWND& found = *reinterpret_cast<HWND*>(parameter);
        found = window;
        return FALSE;
    }
    return TRUE;
}

/// Restores and raises the existing standalone window, then refreshes it and its controls.
static void ActivateApplicationWindow(HWND window) {
    ShowWindow(window, IsIconic(window) ? SW_RESTORE : SW_SHOW);
    SetWindowPos(window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(window);
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
}

/// Hands foreground permission to the primary instance and posts an activation request after startup.
static bool ActivateExistingApplication() {
    for (int attempt = 0; attempt < 200; attempt++) {
        HWND window = nullptr;
        EnumWindows(FindApplicationWindow, reinterpret_cast<LPARAM>(&window));
        if (window) {
            DWORD process = 0;
            GetWindowThreadProcessId(window, &process);
            AllowSetForegroundWindow(process);
            return PostMessageW(window, ACTIVATE_APPLICATION_WINDOW, 0, 0) != FALSE;
        }
        Sleep(25);
    }
    return false;
}

/// Returns the settings panel, or the settings window when no separate panel is used.
static HWND SettingsContentWindow(HWND window) {
    SettingsWindowData* data =
        reinterpret_cast<SettingsWindowData*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    return data && data->contentWindow ? data->contentWindow : window;
}

/// Replaces the single status-bar part without changing application state.
static void SetStatus(const wchar_t* text) {
    if (app && app->status) {
        if (app->changingScreenSaver) {
            text = GetLocalizedText(ActiveLanguage(), app->uninstallingScreenSaver
                ? TXT_UNINSTALLING_SCREEN_SAVER
                : TXT_INSTALLING_SCREEN_SAVER);
        }
        SendMessageW(app->status, SB_SETTEXTW, 0, reinterpret_cast<LPARAM>(text));
    }
}

/// Reads recording state without waiting for the primary render thread.
static bool PrimaryIsRecording() {
    RenderSurface* surface = PrimarySurface();
    if (!surface || !surface->renderer) {
        return false;
    }
    return surface->renderer->IsRecording();
}

/// Chooses the persistent status text implied by current runtime state.
static const wchar_t* CurrentStatusText() {
    const AppLanguage stringsLanguage = ActiveLanguage();
    if (!HasReadyPrimarySurface()) {
        return GetLocalizedText(ActiveLanguage(), TXT_READY_STATUS);
    }
    if (PrimaryIsRecording()) {
        return GetLocalizedText(stringsLanguage, TXT_RECORDING);
    }
    if (app && app->paused.load(std::memory_order_relaxed)) {
        return GetLocalizedText(ActiveLanguage(), TXT_PAUSED_STATUS);
    }
    return GetLocalizedText(stringsLanguage, TXT_ANIMATION_RUNNING);
}

/// Restores persistent status after a transient notification expires.
static void RestoreCurrentStatus() {
    UpdateScreenSaverInhibition();
    SetStatus(CurrentStatusText());
}

/// Shows a notification for ten seconds before restoring persistent status.
static void ShowTransientStatus(const wchar_t* text) {
    SetStatus(text);
    if (!app || !app->controlWindow) {
        return;
    }
    KillTimer(app->controlWindow, ID_STATUS_RESET_TIMER);
    SetTimer(app->controlWindow, ID_STATUS_RESET_TIMER, 10000, nullptr);
}

/// Moves focus from a disabled control to the next available tab stop without overriding another focused
/// window.
static void RestoreDisabledControlFocus(HWND control, const SettingsWindowData* data = nullptr) {
    if (!IsWindow(control) || IsWindowEnabled(control)) {
        return;
    }
    HWND focused = GetFocus();
    if (focused && focused != control && !IsChild(control, focused)) {
        return;
    }
    if (GetActiveWindow() != GetAncestor(control, GA_ROOT)) {
        return;
    }
    HWND parent = GetParent(control);
    HWND next = data
        ? FindSettingsTabTarget(parent, *data, control, false)
        : GetNextDlgTabItem(parent, control, FALSE);
    if (next && next != control) {
        SetFocus(next);
    }
}

/// Applies a standalone control state change and retains keyboard navigation when the focused control is
/// disabled.
static void EnableSettingsControl(HWND control, bool enabled, const SettingsWindowData* data = nullptr) {
    HWND focused = GetFocus();
    const bool restore = !enabled && focused && (focused == control || IsChild(control, focused));
    EnableWindow(control, enabled);
    if (restore) {
        RestoreDisabledControlFocus(control, data);
    }
}

/// Applies only changed values while keeping every affected control unpainted until the batch is complete.
static void ApplySettingsControlStates(std::vector<SettingsControlState> states) {
    HWND focused = GetFocus();
    HWND disabledFocus = nullptr;
    std::vector<std::unique_ptr<WindowRedrawScope>> redraw;
    redraw.reserve(states.size());
    for (SettingsControlState& state : states) {
        if (!state.window) {
            continue;
        }
        if (state.enabled
                && static_cast<bool>(IsWindowEnabled(state.window)) == *state.enabled) {
            state.enabled.reset();
        }
        if (state.check
                && static_cast<UINT>(SendMessageW(state.window, BM_GETCHECK, 0, 0)) == *state.check) {
            state.check.reset();
        }
        if (state.position
                && static_cast<LONG>(SendMessageW(state.window, TBM_GETPOS, 0, 0)) == *state.position) {
            state.position.reset();
        }
        if (state.mixed && MixedControls::IsMixed(state.window) == *state.mixed) {
            state.mixed.reset();
        }
        if (state.caption) {
            const int length = GetWindowTextLengthW(state.window);
            std::wstring current(static_cast<std::size_t>(length) + 1, L'\0');
            if (length > 0) {
                GetWindowTextW(state.window, current.data(), length + 1);
            }
            current.resize(static_cast<std::size_t>(length));
            if (current == *state.caption) {
                state.caption.reset();
            }
        }
        if (!state.enabled && !state.check && !state.position && !state.caption && !state.mixed) {
            state.window = nullptr;
            continue;
        }
        redraw.push_back(std::make_unique<WindowRedrawScope>(state.window));
    }
    for (const SettingsControlState& state : states) {
        if (!state.window) {
            continue;
        }
        if (state.mixed) {
            MixedControls::SetMixed(state.window, *state.mixed);
        }
        if (state.enabled) {
            if (!*state.enabled && (focused == state.window || IsChild(state.window, focused))) {
                disabledFocus = state.window;
            }
            EnableWindow(state.window, *state.enabled);
        }
        if (state.check) {
            SendMessageW(state.window, BM_SETCHECK, *state.check, 0);
        }
        if (state.position) {
            SendMessageW(state.window, TBM_SETPOS, TRUE, *state.position);
        }
        if (state.caption) {
            SetWindowTextW(state.window, state.caption->c_str());
        }
    }
    redraw.clear();
    if (disabledFocus) {
        const SettingsWindowData* data = reinterpret_cast<const SettingsWindowData*>(
            GetWindowLongPtrW(GetParent(disabledFocus), GWLP_USERDATA));
        RestoreDisabledControlFocus(disabledFocus, data);
    }
}

/// Prepares action-button availability without changing or painting any native controls.
static void AppendSettingsActionButtonStates(HWND window, const SettingsWindowData& data,
        const MonitorSelection& selection, std::vector<SettingsControlState>& states) {
    const bool mixed = selection.IsMixed(ANIMATION_ENABLED_PROPERTY);
    const std::uint32_t enabled = selection.values.Value(ANIMATION_ENABLED_PROPERTY);
    states.push_back(SettingsControlState{
        GetDlgItem(window, ID_ALL_ANIMATIONS),
        selection.available && (enabled != ALL_ANIMATION_MASK || mixed),
        std::nullopt,
        std::nullopt,
        std::nullopt,
        selection.available && mixed
    });
    states.push_back(SettingsControlState{
        GetDlgItem(window, ID_NO_ANIMATIONS),
        selection.available && (enabled != 0 || mixed),
        std::nullopt,
        std::nullopt,
        std::nullopt,
        selection.available && mixed
    });
    if (data.appMode) {
        const bool animationReady = HasReadyPrimarySurface();
        states.push_back(SettingsControlState{ GetDlgItem(window, ID_RECORD_TOGGLE), animationReady });
        states.push_back(SettingsControlState{ GetDlgItem(window, ID_SNAPSHOT), animationReady });
        states.push_back(SettingsControlState{ GetDlgItem(window, ID_PAUSE), HasReadyAnimationSurface() });
    }
}

/// Enables only settings actions that can change the current state or operate on a rendered animation.
static void UpdateSettingsActionButtons(HWND window) {
    UpdateScreenSaverInhibition();
    window = GetAncestor(window, GA_ROOT);
    const SettingsWindowData* data =
        reinterpret_cast<const SettingsWindowData*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!data || !data->settings) {
        return;
    }
    const MonitorSelection selection = data->settings->SelectionForMonitors(data->selectedAnimationDevices);
    std::vector<SettingsControlState> states;
    AppendSettingsActionButtonStates(SettingsContentWindow(window), *data, selection, states);
    ApplySettingsControlStates(std::move(states));
}

/// Synchronizes the record button caption and enabled settings actions with the current animation state.
static void UpdateRecordingButton() {
    if (!app || !app->controlWindow) {
        return;
    }
    const AppLanguage stringsLanguage = ActiveLanguage();
    SetDlgItemTextW(SettingsContentWindow(app->controlWindow), ID_RECORD_TOGGLE, PrimaryIsRecording()
        ? GetLocalizedText(stringsLanguage, TXT_STOP_RECORDING)
        : GetLocalizedText(stringsLanguage, TXT_START_RECORDING));
    UpdateSettingsActionButtons(app->controlWindow);
}

/// Stops capture for the retained recording output while holding its renderer lock.
static bool PrepareSurfaceRecordingStop(RenderSurface& surface) {
    if (app->recordingSource != &surface) {
        return false;
    }
    const std::lock_guard<std::mutex> lock(surface.rendererMutex);
    surface.renderer->PrepareRecordingStop();
    return true;
}

/// Stops capture under the renderer lock, then finalizes the MP4 without blocking the surface's animation
/// thread.
static bool StopSurfaceRecording(RenderSurface& surface) {
    if (!PrepareSurfaceRecordingStop(surface)) {
        return false;
    }
    surface.renderer->FinishRecordingStop();
    return true;
}

/// Starts recording one animation surface while holding its renderer lock.
static bool StartSurfaceRecording(RenderSurface& surface, const wchar_t* file, unsigned recordingRate) {
    const std::lock_guard lock(surface.rendererMutex);
    return surface.renderer->StartRecording(file, recordingRate, app->settings.recording);
}

/// Tests recording support while holding the renderer lock, without retaining the lock during a dialog.
static bool CheckSurfaceRecordingSupport(RenderSurface& surface, unsigned recordingRate) {
    const std::lock_guard lock(surface.rendererMutex);
    return surface.renderer->CheckRecordingSupport(recordingRate, app->settings.recording);
}

/// Tests image capture support while holding the renderer lock, without retaining the lock during a dialog.
static bool CheckSurfaceSnapshotSupport(RenderSurface& surface) {
    const std::lock_guard lock(surface.rendererMutex);
    return surface.renderer->CheckSnapshotSupport();
}

/// Saves one animation surface while holding its renderer lock.
static bool SaveSurfaceSnapshot(RenderSurface& surface, const wchar_t* file,
        SnapshotFormat format = SnapshotFormat::Png) {
    const std::lock_guard lock(surface.rendererMutex);
    return surface.renderer->SaveSnapshot(file, format);
}

/// Finalizes recording and reports encoder failures that occur before or during finalization.
static void StopRecording() {
    RenderSurface* surface = PrimarySurface();
    if (!surface || !surface->renderer) {
        return;
    }
    HRESULT error = surface->renderer->RecordingError();
    if (!StopSurfaceRecording(*surface)) {
        return;
    }
    app->recordingSource = nullptr;
    KillTimer(app->controlWindow, ID_RECORD_CHECK_TIMER);
    if (SUCCEEDED(error)) {
        error = surface->renderer->RecordingError();
    }
    ShowTransientStatus(GetLocalizedText(ActiveLanguage(),
        FAILED(error) ? TXT_RECORDING_FAILED : TXT_RECORDING_SAVED));
    UpdateRecordingButton();
}

/// Prompts for an MP4 path and starts recording at the monitor refresh rate.
static void StartRecording(HWND owner) {
    RenderSurface* surface = PrimarySurface();
    if (!app || app->mode != RunMode::Application || !surface || !surface->renderer) {
        return;
    }
    if (PrimaryIsRecording()) {
        StopRecording();
    }
    const unsigned recordingRate = surface->refreshRate;
    if (!CheckSurfaceRecordingSupport(*surface, recordingRate)) {
        MessageBoxW(owner, GetLocalizedText(ActiveLanguage(), TXT_RECORDING_FAILED), PRODUCT_NAME,
            MB_OK | MB_ICONERROR);
        return;
    }
    wchar_t file[MAX_PATH]{};
    wcscpy_s(file, TimestampedFileName(MP4_EXTENSION).c_str());
    const std::wstring initialDirectory = ExistingKnownFolder(CSIDL_MYVIDEO, CSIDL_PERSONAL);
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.lpstrFilter = L"MPEG-4 (*.mp4)\0*.mp4\0\0";
    dialog.lpstrFile = file;
    dialog.nMaxFile = MAX_PATH;
    dialog.lpstrDefExt = MP4_EXTENSION;
    dialog.lpstrInitialDir = initialDirectory.empty() ? nullptr : initialDirectory.c_str();
    dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&dialog)) {
        return;
    }
    surface = PrimarySurface();
    if (!surface || !surface->renderer || app->closing.load(std::memory_order_relaxed)) {
        return;
    }
    const bool started = StartSurfaceRecording(*surface, file, surface->refreshRate);
    if (started) {
        app->recordingSource = surface;
        KillTimer(app->controlWindow, ID_STATUS_RESET_TIMER);
        SetTimer(app->controlWindow, ID_RECORD_CHECK_TIMER, 250, nullptr);
        SetStatus(GetLocalizedText(ActiveLanguage(), TXT_RECORDING));
    } else {
        ShowTransientStatus(GetLocalizedText(ActiveLanguage(), TXT_RECORDING_FAILED));
    }
    UpdateRecordingButton();
}

/// Prompts for an image path and format, reacquires the current output and reports the snapshot result.
static void SaveSnapshot(HWND owner) {
    RenderSurface* surface = PrimarySurface();
    if (!app || app->mode != RunMode::Application || !surface || !surface->renderer) {
        return;
    }
    if (!CheckSurfaceSnapshotSupport(*surface)) {
        MessageBoxW(owner, GetLocalizedText(ActiveLanguage(), TXT_SNAPSHOT_FAILED), PRODUCT_NAME,
            MB_OK | MB_ICONERROR);
        return;
    }
    wchar_t file[MAX_PATH]{};
    wcscpy_s(file, TimestampedFileName(PNG_EXTENSION).c_str());
    const std::wstring initialDirectory = ExistingKnownFolder(CSIDL_MYPICTURES, CSIDL_PERSONAL);
    SnapshotFormat format = SnapshotFormat::Png;
    const HRESULT selected = ImageExport::ChoosePath(owner,
        initialDirectory.empty() ? nullptr : initialDirectory.c_str(), file, format);
    if (selected == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
        return;
    }
    if (FAILED(selected)) {
        MessageBoxW(owner, GetLocalizedText(ActiveLanguage(), TXT_SNAPSHOT_FAILED), PRODUCT_NAME,
            MB_OK | MB_ICONERROR);
        return;
    }
    surface = PrimarySurface();
    if (!surface || !surface->renderer || app->closing.load(std::memory_order_relaxed)) {
        return;
    }
    if (SaveSurfaceSnapshot(*surface, file, format)) {
        ShowTransientStatus(GetLocalizedText(ActiveLanguage(), TXT_SNAPSHOT_SAVED));
    } else {
        ShowTransientStatus(GetLocalizedText(ActiveLanguage(), TXT_SNAPSHOT_FAILED));
    }
}

/// Confirms every user-requested application close before finalizing an active recording.
static void CloseApplication() {
    if (!app || app->closing.load(std::memory_order_relaxed) || app->confirmingClose) {
        return;
    }
    RenderSurface* recording = RecordingSurface();
    if (recording) {
        app->confirmingClose = true;
        HWND owner = GetActiveWindow();
        if (!owner || IsIconic(owner)) {
            owner = recording->window ? recording->window : app->controlWindow;
        }
        const int result = MessageBoxW(owner, GetLocalizedText(ActiveLanguage(), TXT_RECORDING_CLOSE_WARNING),
            PRODUCT_NAME, MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2);
        app->confirmingClose = false;
        if (result != IDOK) {
            return;
        }
    }
    if (app->closing.exchange(true, std::memory_order_relaxed)) {
        return;
    }
    ReleaseScreenSaverInhibition(*app);
    StopRecording();
    PostQuitMessage(0);
}

/// Normalizes a prospective mnemonic key for case-insensitive comparison.
static wchar_t MnemonicKey(wchar_t character) {
    CharUpperBuffW(&character, 1);
    return character;
}

/// Assigns the preferred or first available single-character mnemonic to a caption.
std::wstring UniqueMnemonic(const wchar_t* text, std::vector<wchar_t>& usedMnemonics) {
    std::wstring plainText;
    std::size_t preferredPosition = std::wstring::npos;
    for (std::size_t index = 0; text[index] != L'\0'; index++) {
        if (text[index] == L'&' && text[index + 1] != L'\0') {
            if (text[index + 1] == L'&') {
                plainText += L'&';
                ++index;
            } else if (preferredPosition == std::wstring::npos) {
                preferredPosition = plainText.size();
            }
            continue;
        }
        plainText += text[index];
    }
    std::size_t mnemonicPosition = std::wstring::npos;
    if (preferredPosition < plainText.size()) {
        const wchar_t key = MnemonicKey(plainText[preferredPosition]);
        if (iswalnum(plainText[preferredPosition])
                && std::find(usedMnemonics.begin(), usedMnemonics.end(), key) == usedMnemonics.end()) {
            mnemonicPosition = preferredPosition;
        }
    }
    if (mnemonicPosition == std::wstring::npos) {
        for (std::size_t index = 0; index < plainText.size(); index++) {
            const wchar_t key = MnemonicKey(plainText[index]);
            if (iswalnum(plainText[index])
                    && std::find(usedMnemonics.begin(), usedMnemonics.end(), key) == usedMnemonics.end()) {
                mnemonicPosition = index;
                break;
            }
        }
    }
    std::wstring result;
    for (std::size_t index = 0; index < plainText.size(); index++) {
        if (index == mnemonicPosition) {
            result += L'&';
        }
        if (plainText[index] == L'&') {
            result += L'&';
        }
        result += plainText[index];
    }
    if (mnemonicPosition != std::wstring::npos) {
        usedMnemonics.push_back(MnemonicKey(plainText[mnemonicPosition]));
    }
    return result;
}

/// Assigns unique mnemonics to visible settings labels and tab-stop buttons.
static void AssignSettingsMnemonics(HWND parent) {
    parent = SettingsContentWindow(parent);
    std::vector<wchar_t> usedMnemonics;
    for (HWND control = GetWindow(parent, GW_CHILD); control; control = GetWindow(control, GW_HWNDNEXT)) {
        const LONG_PTR style = GetWindowLongPtrW(control, GWL_STYLE);
        if ((style & WS_VISIBLE) == 0) {
            continue;
        }
        wchar_t className[32]{};
        GetClassNameW(control, className, static_cast<int>(std::size(className)));
        const int length = GetWindowTextLengthW(control);
        std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
        if (length > 0) {
            GetWindowTextW(control, text.data(), length + 1);
        }
        text.resize(static_cast<std::size_t>(length));
        const bool button = _wcsicmp(className, L"BUTTON") == 0 && (style & WS_TABSTOP) != 0;
        const bool label = _wcsicmp(className, L"STATIC") == 0 && text.find(L':') != std::wstring::npos;
        if (!button && !label) {
            continue;
        }
        const std::wstring caption = UniqueMnemonic(text.c_str(), usedMnemonics);
        SetWindowTextW(control, caption.c_str());
    }
}

/// Avoids invalidation when a control already displays the requested text.
static void SetWindowTextIfChanged(HWND control, const std::wstring& text) {
    if (!control) {
        return;
    }
    const int length = GetWindowTextLengthW(control);
    std::wstring current(static_cast<std::size_t>(length) + 1, L'\0');
    if (length > 0) {
        GetWindowTextW(control, current.data(), length + 1);
    }
    current.resize(static_cast<std::size_t>(length));
    if (current != text) {
        SetWindowTextW(control, text.c_str());
    }
}

/// Reapplies a control's assigned mnemonic after a dynamic caption update.
static std::wstring PreserveControlMnemonic(HWND control, const wchar_t* newText) {
    std::wstring result = newText ? newText : L"";
    if (!control) {
        return result;
    }
    const int length = GetWindowTextLengthW(control);
    std::wstring current(static_cast<std::size_t>(length) + 1, L'\0');
    if (length > 0) {
        GetWindowTextW(control, current.data(), length + 1);
    }
    current.resize(static_cast<std::size_t>(length));
    const std::size_t marker = current.find(L'&');
    if (marker == std::wstring::npos || marker + 1 >= current.size()) {
        return result;
    }
    const wchar_t mnemonic = static_cast<wchar_t>(towlower(current[marker + 1]));
    const std::wstring::iterator position = std::find_if(result.begin(), result.end(), [=](wchar_t value) {
        return towlower(value) == mnemonic;
    });
    if (position != result.end()) {
        result.insert(position - result.begin(), 1, L'&');
    }
    return result;
}

/// Returns the caption format of one project-specific animation slider.
static const wchar_t* AnimationSliderFormat(AnimationProperty property, AppLanguage language) {
    switch (property) {
        case AnimationProperty::ObjectSpeed: return GetLocalizedText(language, TXT_OBJECT_SPEED);
        case AnimationProperty::CameraSpeed: return GetLocalizedText(language, TXT_CAMERA_SPEED);
        case AnimationProperty::CopyCount: return GetLocalizedText(language, TXT_COPY_COUNT);
        case AnimationProperty::ObjectSize: return GetLocalizedText(language, TXT_OBJECT_SIZE);
        default: return L"";
    }
}

/// Formats one slider caption without changing or painting its native label.
static std::wstring AnimationSliderCaption(HWND label, const SettingsWindowData& data,
        const MonitorSelection& selection, const AnimationSliderControl& control) {
    std::wstring caption = AnimationSliderFormat(control.property, data.language);
    if (!selection.available || selection.IsMixed(control.property)) {
        const std::size_t number = caption.find(L"%d");
        if (number != std::wstring::npos) {
            caption.replace(number, 2, L"—");
        }
    }
    wchar_t text[96]{};
    swprintf_s(text, caption.c_str(), static_cast<int>(selection.values.Value(control.property)));
    return PreserveControlMnemonic(label, text);
}

/// Updates one slider caption with its current localized numeric value.
static void UpdateSliderLabel(HWND window, const SettingsWindowData& data, int sliderId) {
    window = SettingsContentWindow(window);
    for (const AnimationSliderControl& control : ANIMATION_SLIDERS) {
        if (control.id != sliderId) {
            continue;
        }
        const MonitorSelection selection = data.settings->SelectionForMonitors(data.selectedAnimationDevices);
        HWND label = GetDlgItem(window, control.labelId);
        SetWindowTextIfChanged(label, AnimationSliderCaption(label, data, selection, control));
        return;
    }
}

/// Refreshes every slider caption in the settings window.
static void UpdateSliderLabels(HWND window, const SettingsWindowData& data) {
    for (const AnimationSliderControl& control : ANIMATION_SLIDERS) {
        UpdateSliderLabel(window, data, control.id);
    }
}

/// Fits monitor columns once on first display, reserving space for every heading's sort arrow.
static void InitializeMonitorColumnWidths(HWND list, SettingsWindowData& data) {
    if (data.monitorColumnsInitialized || list == nullptr) {
        return;
    }
    HWND header = ListView_GetHeader(list);
    if (header == nullptr || Header_GetItemCount(header) != MONITOR_COLUMN_COUNT) {
        return;
    }
    HDC dc = GetDC(header);
    if (dc == nullptr) {
        return;
    }
    HFONT font = reinterpret_cast<HFONT>(SendMessageW(header, WM_GETFONT, 0, 0));
    HGDIOBJ previousFont = font == nullptr ? nullptr : SelectObject(dc, font);
    for (int column = 0; column < MONITOR_COLUMN_COUNT; column++) {
        wchar_t caption[256]{};
        HDITEMW item{};
        item.mask = HDI_TEXT;
        item.pszText = caption;
        item.cchTextMax = static_cast<int>(std::size(caption));
        if (!Header_GetItem(header, column, &item)) {
            continue;
        }
        SIZE extent{};
        GetTextExtentPoint32W(dc, caption, static_cast<int>(wcslen(caption)), &extent);
        int headerWidth = static_cast<int>(extent.cx) + 2 * GetSystemMetrics(SM_CXEDGE) + 8
            + GetSystemMetrics(SM_CXVSCROLL);
        ListView_SetColumnWidth(list, column, LVSCW_AUTOSIZE);
        int contentWidth = ListView_GetColumnWidth(list, column);
        ListView_SetColumnWidth(list, column, std::max(headerWidth, contentWidth));
    }
    if (previousFont != nullptr && previousFont != HGDI_ERROR) {
        SelectObject(dc, previousFont);
    }
    ReleaseDC(header, dc);
    data.monitorColumnsInitialized = true;
}

/// Compares one numeric monitor value without converting it to displayed text.
template<typename Value>
static int CompareMonitorValues(Value left, Value right) {
    if (left < right) {
        return -1;
    }
    if (left > right) {
        return 1;
    }
    return 0;
}

/// Compares exact fractional refresh rates, placing unavailable values before known values in ascending
/// order.
static int CompareMonitorRefreshRates(const DISPLAYCONFIG_RATIONAL& left,
        const DISPLAYCONFIG_RATIONAL& right) {
    const bool leftKnown = left.Numerator != 0 && left.Denominator != 0;
    const bool rightKnown = right.Numerator != 0 && right.Denominator != 0;
    const int availability = CompareMonitorValues(leftKnown, rightKnown);
    if (availability != 0 || !leftKnown) {
        return availability;
    }
    const std::uint64_t leftValue = static_cast<std::uint64_t>(left.Numerator) * right.Denominator;
    const std::uint64_t rightValue = static_cast<std::uint64_t>(right.Numerator) * left.Denominator;
    return CompareMonitorValues(leftValue, rightValue);
}

/// Compares stable monitor indices by the chosen column, retaining source order for equal values.
static int CALLBACK CompareMonitorListEntries(LPARAM left, LPARAM right, LPARAM sortData) {
    const SettingsWindowData* data = reinterpret_cast<const SettingsWindowData*>(sortData);
    const std::size_t leftIndex = static_cast<std::size_t>(left);
    const std::size_t rightIndex = static_cast<std::size_t>(right);
    if (!data
            || leftIndex >= data->monitorListEntries.size()
            || rightIndex >= data->monitorListEntries.size()
            || data->monitorSortColumn < 0
            || data->monitorSortColumn >= MONITOR_COLUMN_COUNT) {
        return 0;
    }
    const MonitorListEntry& leftEntry = data->monitorListEntries[leftIndex];
    const MonitorListEntry& rightEntry = data->monitorListEntries[rightIndex];
    int comparison = 0;
    if (data->monitorSortColumn == 3) {
        comparison = CompareMonitorRefreshRates(leftEntry.details.refreshRate,
            rightEntry.details.refreshRate);
    } else if (data->monitorSortColumn == 4) {
        const UINT leftDepth = leftEntry.details.bitsPerColor != 0
            ? leftEntry.details.bitsPerColor
            : leftEntry.details.bitsPerPixel;
        const UINT rightDepth = rightEntry.details.bitsPerColor != 0
            ? rightEntry.details.bitsPerColor
            : rightEntry.details.bitsPerPixel;
        comparison = CompareMonitorValues(leftDepth, rightDepth);
        if (comparison == 0) {
            comparison = _wcsicmp(leftEntry.text[4].c_str(), rightEntry.text[4].c_str());
        }
    } else {
        comparison = _wcsicmp(leftEntry.text[data->monitorSortColumn].c_str(),
            rightEntry.text[data->monitorSortColumn].c_str());
    }
    if (comparison != 0) {
        return data->monitorSortAscending ? comparison : -comparison;
    }
    if (leftIndex < rightIndex) {
        return -1;
    }
    return leftIndex > rightIndex ? 1 : 0;
}

/// Applies the chosen monitor order and heading arrow without changing source monitor identities.
static void ApplyMonitorListSort(HWND list, const SettingsWindowData& data) {
    if (list == nullptr || data.monitorSortColumn < 0 || data.monitorSortColumn >= MONITOR_COLUMN_COUNT) {
        return;
    }
    ListView_SortItems(list, CompareMonitorListEntries, reinterpret_cast<LPARAM>(&data));
    HWND header = ListView_GetHeader(list);
    if (header == nullptr) {
        return;
    }
    for (int column = 0; column < MONITOR_COLUMN_COUNT; column++) {
        HDITEMW item{};
        item.mask = HDI_FORMAT;
        if (!Header_GetItem(header, column, &item)) {
            continue;
        }
        item.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN);
        if (column == data.monitorSortColumn) {
            item.fmt |= data.monitorSortAscending ? HDF_SORTUP : HDF_SORTDOWN;
        }
        Header_SetItem(header, column, &item);
    }
}

/// Selects or reverses monitor sorting after a heading click without changing column widths.
static void SortMonitorListByColumn(HWND list, SettingsWindowData& data, int column) {
    if (list == nullptr || column < 0 || column >= MONITOR_COLUMN_COUNT) {
        return;
    }
    if (data.monitorSortColumn == column) {
        data.monitorSortAscending = !data.monitorSortAscending;
    } else {
        data.monitorSortColumn = column;
        data.monitorSortAscending = true;
    }
    const bool updating = data.updating;
    data.updating = true;
    WindowRedrawScope redraw(list);
    ApplyMonitorListSort(list, data);
    data.updating = updating;
}

/// Reads checked source monitor indices from stable item data, independent of the displayed row order.
static std::vector<std::size_t> CheckedMonitorIndices(HWND list, const SettingsWindowData& data) {
    std::vector<std::size_t> selected;
    const int rowCount = ListView_GetItemCount(list);
    for (int row = 0; row < rowCount; row++) {
        if (!ListView_GetCheckState(list, row)) {
            continue;
        }
        LVITEMW item{};
        item.mask = LVIF_PARAM;
        item.iItem = row;
        if (!ListView_GetItem(list, &item)) {
            continue;
        }
        const std::size_t index = static_cast<std::size_t>(item.lParam);
        if (index < data.monitors.size()) {
            selected.push_back(index);
        }
    }
    std::sort(selected.begin(), selected.end());
    return selected;
}

/// Identifies the recording monitor through stable item data, including bulk ListView changes.
static bool IsRecordingMonitorRow(HWND list, const SettingsWindowData& data, int row) {
    RenderSurface* recording = RecordingSurface();
    if (!data.appMode || !recording) {
        return false;
    }
    if (row == -1) {
        return true;
    }
    LVITEMW item{};
    item.mask = LVIF_PARAM;
    item.iItem = row;
    if (row < 0 || !ListView_GetItem(list, &item)) {
        return false;
    }
    const std::size_t index = static_cast<std::size_t>(item.lParam);
    return index < data.monitors.size()
        && _wcsicmp(data.monitors[index].device.c_str(), recording->monitorDevice.c_str()) == 0;
}

/// Rejects only attempts to uncheck the recording monitor, preserving all other ListView interaction.
static bool ShouldPreventMonitorUncheck(const NMLISTVIEW& change, const SettingsWindowData& data) {
    return !data.updating
        && data.appMode
        && (change.uChanged & LVIF_STATE) != 0
        && ((change.uOldState ^ change.uNewState) & LVIS_STATEIMAGEMASK) != 0
        && (change.uNewState & LVIS_STATEIMAGEMASK) == INDEXTOSTATEIMAGEMASK(1)
        && IsRecordingMonitorRow(change.hdr.hwndFrom, data, change.iItem);
}

/// Restores the protected checkbox if a programmatic ListView update bypassed its change notification.
static void RestoreRecordingMonitorCheckState(HWND list, SettingsWindowData& data) {
    const bool updating = data.updating;
    data.updating = true;
    const int count = ListView_GetItemCount(list);
    for (int row = 0; row < count; row++) {
        if (IsRecordingMonitorRow(list, data, row) && !ListView_GetCheckState(list, row)) {
            ListView_SetCheckState(list, row, TRUE);
        }
    }
    data.updating = updating;
}

/// Selects all monitor rows with Ctrl+A without changing checkbox states.
static LRESULT CALLBACK MonitorListSubclassProc(HWND window, UINT msg, WPARAM wParam, LPARAM lParam,
        UINT_PTR subclassId, DWORD_PTR referenceData) {
    UNREFERENCED_PARAMETER(referenceData);
    bool selectAll = msg == WM_KEYDOWN
        && wParam == L'A'
        && GetKeyState(VK_CONTROL) < 0
        && GetKeyState(VK_MENU) >= 0;
    if (selectAll) {
        ListView_SetItemState(window, -1, LVIS_SELECTED, LVIS_SELECTED);
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(window, MonitorListSubclassProc, subclassId);
    }
    return DefSubclassProc(window, msg, wParam, lParam);
}

/// Returns selected monitor identities through stable item data, never sorted row positions.
static std::vector<std::size_t> SelectedAnimationMonitorIndices(HWND list, const SettingsWindowData& data) {
    std::vector<std::size_t> selected;
    for (int row = ListView_GetNextItem(list, -1, LVNI_SELECTED);
            row >= 0;
            row = ListView_GetNextItem(list, row, LVNI_SELECTED)) {
        LVITEMW item{};
        item.mask = LVIF_PARAM;
        item.iItem = row;
        if (ListView_GetItem(list, &item)) {
            const std::size_t index = static_cast<std::size_t>(item.lParam);
            if (index < data.monitors.size()) {
                selected.push_back(index);
            }
        }
    }
    return selected;
}

/// Reads the current row selection without repainting controls or persisting transient intermediate
/// selections.
static std::vector<std::size_t> UpdateSelectedAnimationDevices(HWND window, SettingsWindowData& data) {
    window = SettingsContentWindow(window);
    const std::vector<std::size_t> selected =
        SelectedAnimationMonitorIndices(GetDlgItem(window, ID_MONITOR_LIST), data);
    data.selectedAnimationDevices.clear();
    for (const std::size_t index : selected) {
        data.selectedAnimationDevices.push_back(data.monitors[index].device);
    }
    return selected;
}

/// Prepares only the object switches belonging to this project's animation.
static void AppendAnimationObjectControlStates(HWND window, const MonitorSelection& selection,
        std::vector<SettingsControlState>& states) {
    for (unsigned index = 0; index < SOLID_COUNT; index++) {
        HWND checkbox = GetDlgItem(window, ID_SOLID_FIRST + index);
        UINT state = BST_UNCHECKED;
        if (selection.available) {
            if ((selection.mixedSolids & 1U << index) != 0) {
                state = BST_INDETERMINATE;
            } else if ((selection.values.enabledSolids & 1U << index) != 0) {
                state = BST_CHECKED;
            }
        }
        states.push_back(SettingsControlState{
            checkbox,
            selection.available,
            state,
            std::nullopt,
            std::nullopt
        });
    }
}

/// Persists row selection independently of pending animation settings and output checkboxes.
static void RememberSelectedAnimationMonitors(SettingsWindowData& data,
        const std::vector<std::size_t>& selected) {
    if (data.updating || !data.monitorSelectionInitialized || !data.settings) {
        return;
    }
    const std::wstring devices = selected.empty()
        ? NO_ANIMATION_MONITORS
        : JoinMonitorDevices(data.monitors, selected);
    const bool allSelected = data.monitors.empty()
        ? data.settings->allAnimationMonitorsSelected
        : selected.size() == data.monitors.size();
    if (devices == data.settings->selectedAnimationMonitors
            && allSelected == data.settings->allAnimationMonitorsSelected) {
        return;
    }
    data.settings->selectedAnimationMonitors = devices;
    data.settings->allAnimationMonitorsSelected = allSelected;
    data.settings->SaveWindowPositions();
}

/// Appends selected monitor row names to the localized settings title without changing output checkboxes.
static void UpdateSettingsWindowCaption(HWND window, const SettingsWindowData& data,
        const std::vector<std::size_t>& selected) {
    const AppLanguage stringsLanguage = data.language;
    std::wstring caption = data.appMode
        ? GetLocalizedText(stringsLanguage, TXT_CONTROL_TITLE)
        : GetLocalizedText(stringsLanguage, TXT_SETTINGS_TITLE);
    bool first = true;
    for (const std::size_t index : selected) {
        if (index >= data.monitorListEntries.size() || data.monitorListEntries[index].text[0].empty()) {
            continue;
        }
        caption += first ? L" — " : L", ";
        caption += data.monitorListEntries[index].text[0];
        first = false;
    }
    SetWindowTextIfChanged(GetAncestor(window, GA_ROOT), caption);
}

/// Prepares the complete selected-monitor state before changing or repainting any controls.
static void UpdateMonitorAnimationControls(HWND window, SettingsWindowData& data) {
    data.monitorSelectionUpdatePending = false;
    window = SettingsContentWindow(window);
    const std::vector<std::size_t> selected = UpdateSelectedAnimationDevices(window, data);
    RememberSelectedAnimationMonitors(data, selected);
    const MonitorSelection selection = data.settings->SelectionForMonitors(data.selectedAnimationDevices);
    std::vector<SettingsControlState> states;
    states.push_back(SettingsControlState{ GetDlgItem(window, ID_ANIMATION_GROUP), selection.available });
    for (std::size_t index = 0; index < std::size(ANIMATION_RADIO_IDS); index++) {
        HWND radio = GetDlgItem(window, ANIMATION_RADIO_IDS[index]);
        const bool checked = selection.available
            && !selection.IsMixed(ANIMATION_RADIO_PROPERTY)
            && selection.values.Value(ANIMATION_RADIO_PROPERTY) == index;
        states.push_back(SettingsControlState{
            radio,
            selection.available,
            checked ? BST_CHECKED : BST_UNCHECKED,
            std::nullopt,
            std::nullopt,
            selection.available && selection.IsMixed(ANIMATION_RADIO_PROPERTY)
        });
    }
    for (const AnimationControl& control : ANIMATION_CHECKBOXES) {
        HWND checkbox = GetDlgItem(window, control.id);
        if (checkbox) {
            const bool available = selection.available;
            const bool enabled = available
                && (control.dependency == AnimationProperty::Count
                    || selection.IsMixed(control.dependency)
                    || selection.values.Value(control.dependency) != 0);
            UINT state = BST_UNCHECKED;
            if (available) {
                if (selection.IsMixed(control.property)) {
                    state = BST_INDETERMINATE;
                } else if (selection.values.Value(control.property) != 0) {
                    state = BST_CHECKED;
                }
            }
            states.push_back(SettingsControlState{
                checkbox,
                enabled,
                state,
                std::nullopt,
                std::nullopt
            });
        }
    }
    AppendAnimationObjectControlStates(window, selection, states);
    for (const AnimationSliderControl& control : ANIMATION_SLIDERS) {
        HWND slider = GetDlgItem(window, control.id);
        states.push_back(SettingsControlState{
            slider,
            selection.available,
            std::nullopt,
            static_cast<LONG>(selection.values.Value(control.property)),
            std::nullopt,
            selection.available && selection.IsMixed(control.property)
        });
        HWND label = GetDlgItem(window, control.labelId);
        states.push_back(SettingsControlState{
            label,
            selection.available,
            std::nullopt,
            std::nullopt,
            AnimationSliderCaption(label, data, selection, control)
        });
    }
    AppendSettingsActionButtonStates(window, data, selection, states);
    const bool updating = data.updating;
    data.updating = true;
    ApplySettingsControlStates(std::move(states));
    data.updating = updating;
    UpdateSettingsWindowCaption(window, data, selected);
    UpdateScreenSaverInhibition();
}

/// Coalesces native row notifications and paints only the final selection after the current input is
/// processed.
static void ScheduleMonitorAnimationControlsUpdate(HWND window, SettingsWindowData& data) {
    UpdateSelectedAnimationDevices(window, data);
    if (!data.monitorSelectionUpdatePending) {
        data.monitorSelectionUpdatePending =
            PostMessageW(GetAncestor(window, GA_ROOT), UPDATE_MONITOR_ANIMATION_CONTROLS, 0, 0) != FALSE;
        if (!data.monitorSelectionUpdatePending) {
            UpdateMonitorAnimationControls(window, data);
        }
    }
}

/// Publishes selected-monitor edits using the existing live-preview and save policy.
static void CommitMonitorAnimation(HWND window, SettingsWindowData& data, bool save = true) {
    if ((data.appMode || data.previewActive) && app) {
        SyncRuntimeSettings(*app);
    }
    if (data.appMode && save) {
        data.settings->Save();
    }
    UpdateMonitorAnimationControls(window, data);
}

/// Changes one property only; other properties and unselected display identities remain untouched.
static void SetSelectedMonitorValue(HWND window, SettingsWindowData& data, AnimationProperty property,
        std::uint32_t value, bool save = true) {
    data.settings->SetMonitorValue(data.selectedAnimationDevices, property, value);
    CommitMonitorAnimation(window, data, save);
}

/// Updates the common monitor-column captions without changing column widths or row contents.
static void UpdateMonitorListColumns(HWND list, AppLanguage language) {
    const MonitorColumnText strings = MonitorColumnsText(language);
    const wchar_t* titles[]{
        GetLocalizedText(language, TXT_MONITOR),
        strings.model,
        GetLocalizedText(language, TXT_RESOLUTION),
        strings.refreshRate,
        strings.bitDepth,
        strings.colorFormat,
        strings.colorSpace,
        GetLocalizedText(language, TXT_POSITION)
    };
    LVCOLUMNW column{};
    column.mask = LVCF_TEXT;
    for (int index = 0; index < MONITOR_COLUMN_COUNT; index++) {
        column.pszText = const_cast<LPWSTR>(titles[index]);
        ListView_SetColumn(list, index, &column);
    }
}

/// Formats the shared monitor details once for display and native list sorting.
static void UpdateMonitorListEntry(MonitorListEntry& entry, const DisplayMonitor& monitor,
        const MonitorDetails& details, AppLanguage language) {
    entry.details = details;
    entry.text[0] = MonitorDisplayName(monitor.device);
    if (monitor.primary) {
        entry.text[0] += std::wstring(L" (") + GetLocalizedText(language, TXT_PRIMARY) + L")";
    }
    entry.text[1] = details.model.empty() ? L"—" : details.model;
    wchar_t value[96]{};
    swprintf_s(value, L"%ld × %ld", monitor.rect.right - monitor.rect.left,
        monitor.rect.bottom - monitor.rect.top);
    entry.text[2] = value;
    entry.text[3] = MonitorRefreshRateText(details);
    entry.text[4] = MonitorBitDepthText(details, language);
    entry.text[5] = MonitorColorFormatText(details.colorEncoding);
    entry.text[6] = MonitorColorSpaceText(details.colorSpace);
    swprintf_s(value, L"x=%ld, y=%ld", monitor.rect.left, monitor.rect.top);
    entry.text[7] = value;
}

/// Inserts one monitor row with the stable display index used by sorting and selection handling.
static int InsertMonitorListEntry(HWND list, std::size_t index, MonitorListEntry& entry) {
    LVITEMW item{};
    item.mask = LVIF_TEXT | LVIF_PARAM;
    item.iItem = static_cast<int>(index);
    item.pszText = entry.text[0].data();
    item.lParam = static_cast<LPARAM>(index);
    const int row = ListView_InsertItem(list, &item);
    for (int columnIndex = 1; columnIndex < MONITOR_COLUMN_COUNT; columnIndex++) {
        ListView_SetItemText(list, row, columnIndex, entry.text[columnIndex].data());
    }
    return row;
}

/// Rebuilds monitor rows while keeping output checkboxes separate from persistent row selection.
static void PopulateMonitorList(HWND window, SettingsWindowData& data) {
    window = SettingsContentWindow(window);
    HWND list = GetDlgItem(window, ID_MONITOR_LIST);
    if (!list) {
        return;
    }
    std::vector<std::wstring> editedDevices = data.selectedAnimationDevices;
    if (!data.monitorSelectionInitialized && !data.settings->allAnimationMonitorsSelected) {
        for (const DisplayMonitor& monitor : data.monitors) {
            if (MonitorDeviceSelected(data.settings->selectedAnimationMonitors, monitor.device)) {
                editedDevices.push_back(monitor.device);
            }
        }
    }
    InitializeMonitorAnimations(*data.settings, data.monitors);
    const bool updating = data.updating;
    data.updating = true;
    WindowRedrawScope redraw(list);
    UpdateMonitorListColumns(list, data.language);
    ListView_DeleteAllItems(list);
    const std::vector<MonitorDetails> monitorDetails = ReadMonitorDetails(data.monitors);
    data.monitorListEntries.resize(data.monitors.size());
    std::vector<std::size_t> selected =
        SelectedMonitorIndices(data.monitors, data.settings->animationMonitorDevice);
    bool selEmpty = selected.empty();
    if (selEmpty
            && !data.monitors.empty()
            && !NoAnimationMonitorsSelected(data.settings->animationMonitorDevice)) {
        selected.push_back(PreferredMonitorIndex(data.monitors, data.settings->animationMonitorDevice));
        selEmpty = false;
    }
    if (data.appMode) {
        data.settings->animationMonitorDevice = selEmpty
            ? NO_ANIMATION_MONITORS
            : JoinMonitorDevices(data.monitors, selected);
    }
    for (std::size_t index = 0; index < data.monitors.size(); index++) {
        const DisplayMonitor& monitor = data.monitors[index];
        MonitorListEntry& entry = data.monitorListEntries[index];
        UpdateMonitorListEntry(entry, monitor, monitorDetails[index], data.language);
        const int row = InsertMonitorListEntry(list, index, entry);
        if (data.appMode) {
            ListView_SetCheckState(list, row, std::find(selected.begin(), selected.end(), index)
                != selected.end());
        }
        if (data.settings->allAnimationMonitorsSelected
            || std::find(editedDevices.begin(), editedDevices.end(), monitor.device)
                != editedDevices.end()) {
            ListView_SetItemState(list, row, LVIS_SELECTED, LVIS_SELECTED);
        }
    }
    if (ListView_GetNextItem(list, -1, LVNI_FOCUSED) < 0 && !data.monitors.empty()) {
        const int initial = data.appMode && !selEmpty ? static_cast<int>(selected.front()) : 0;
        ListView_SetItemState(list, initial, LVIS_FOCUSED, LVIS_FOCUSED);
    }
    ApplyMonitorListSort(list, data);
    const int focusedRow = ListView_GetNextItem(list, -1, LVNI_FOCUSED);
    if (focusedRow >= 0) {
        ListView_EnsureVisible(list, focusedRow, FALSE);
    }
    data.monitorSelectionInitialized = true;
    data.updating = updating;
    UpdateMonitorAnimationControls(window, data);
}

/// Applies localized captions only to this project's animation controls.
static void ApplyAnimationCaptions(HWND window, const SettingsWindowData& data) {
    const AppLanguage stringsLanguage = data.language;
    SetDlgItemTextW(window, ID_CAMERA_STATIC, GetLocalizedText(stringsLanguage, TXT_OBSERVE_SPACE));
    SetDlgItemTextW(window, ID_CAMERA_FLIGHT, GetLocalizedText(stringsLanguage, TXT_FLY_THROUGH_SPACE));
    SetDlgItemTextW(window, ID_AMBIENT_LIGHT, GetLocalizedText(data.language, TXT_AMBIENT_LIGHT));
    SetDlgItemTextW(window, ID_RIM_LIGHT, GetLocalizedText(data.language, TXT_RIM_LIGHT));
    SetDlgItemTextW(window, ID_MAIN_LIGHT, GetLocalizedText(stringsLanguage, TXT_MAIN_LIGHT));
    SetDlgItemTextW(window, ID_FILL_LIGHT, GetLocalizedText(stringsLanguage, TXT_FILL_LIGHT));
    SetDlgItemTextW(window, ID_SOLIDS_GROUP, GetLocalizedText(stringsLanguage, TXT_SOLID_OBJECTS));
    for (std::size_t index = 0; index < SOLID_COUNT; index++) {
        SetDlgItemTextW(window, ID_SOLID_FIRST + static_cast<int>(index), GetLocalizedText(stringsLanguage,
            SOLID_TEXT_IDS[index]));
    }
}

/// Applies one language atomically to all settings and information windows.
static void ApplyLocalizedCaptions(HWND window, SettingsWindowData& data) {
    const AppLanguage stringsLanguage = data.language;
    data.updating = true;
    window = SettingsContentWindow(window);
    SetDlgItemTextW(window, ID_LANGUAGE_LABEL, GetLocalizedText(stringsLanguage, TXT_LANGUAGE));
    if (data.appMode) {
        SetDlgItemTextW(window, ID_SYSTEM_SCREEN_SAVER,
            GetLocalizedText(data.language, TXT_SYSTEM_SCREEN_SAVER));
        SetDlgItemTextW(window, ID_PREVENT_SCREEN_SAVER, GetLocalizedText(data.language,
            TXT_PREVENT_SCREEN_SAVER));
        if (data.settings) {
            SendDlgItemMessageW(window, ID_PREVENT_SCREEN_SAVER, BM_SETCHECK,
                data.settings->preventScreenSaver ? BST_CHECKED : BST_UNCHECKED, 0);
        }
    }
    ApplyAnimationCaptions(window, data);
    SetDlgItemTextW(window, ID_ALL_ANIMATIONS, GetLocalizedText(stringsLanguage, TXT_ENABLE_ALL));
    SetDlgItemTextW(window, ID_NO_ANIMATIONS, GetLocalizedText(stringsLanguage, TXT_DISABLE_ALL));
    SetDlgItemTextW(window, ID_OK, GetLocalizedText(stringsLanguage, TXT_OK));
    SetDlgItemTextW(window, ID_CANCEL, GetLocalizedText(stringsLanguage, TXT_CANCEL));
    SetDlgItemTextW(window, ID_PREVIEW_TOGGLE, data.previewActive
        ? GetLocalizedText(data.language, TXT_DISABLE_PREVIEW)
        : GetLocalizedText(data.language, TXT_ENABLE_PREVIEW));
    SetDlgItemTextW(window, ID_RECORD_TOGGLE, PrimaryIsRecording()
        ? GetLocalizedText(stringsLanguage, TXT_STOP_RECORDING)
        : GetLocalizedText(stringsLanguage, TXT_START_RECORDING));
    SetDlgItemTextW(window, ID_PAUSE, app && app->paused
        ? GetLocalizedText(stringsLanguage, TXT_RESUME)
        : GetLocalizedText(stringsLanguage, TXT_PAUSE));
    SetDlgItemTextW(window, ID_INSTALL, IsScreenSaverInstalled()
        ? GetLocalizedText(data.language, TXT_UNINSTALL_SCREEN_SAVER)
        : GetLocalizedText(stringsLanguage, TXT_INSTALL_SCREEN_SAVER));
    SetDlgItemTextW(window, ID_RECORDING_SETTINGS, GetLocalizedText(data.language,
        TXT_RECORDING_SETTINGS_TITLE));
    SetDlgItemTextW(window, ID_SNAPSHOT, GetLocalizedText(data.language, TXT_SNAPSHOT));
    SetDlgItemTextW(window, ID_HELP, GetLocalizedText(data.language, TXT_HELP));
    SetDlgItemTextW(window, ID_ABOUT, GetLocalizedText(data.language, TXT_ABOUT));
    if (data.appMode) {
        RestoreCurrentStatus();
    }
    SetDlgItemTextW(window, ID_MONITOR_GROUP, GetLocalizedText(stringsLanguage, TXT_ANIMATION_MONITOR));
    UpdateSliderLabels(window, data);
    PopulateMonitorList(window, data);
    AssignSettingsMnemonics(window);
    UpdateSettingsTextControlLayout(window);
    RefreshInformationWindows(data.language);
    data.updating = false;
    UpdateSettingsActionButtons(window);
}

/// Reports whether one production surface can use its own output's vertical-blank clock.
/// Self-tests retain their timer path without depending on a display being available.
static bool UsesPresentationPacing(RenderSurface& surface, bool inspect) {
    const std::lock_guard lock(surface.rendererMutex);
    return !inspect && surface.renderer->UsesVerticalBlankWait();
}

/// Returns one animation surface's current render dimensions.
static void GetSurfaceDimensions(RenderSurface& surface, unsigned& width, unsigned& height) {
    const std::lock_guard lock(surface.rendererMutex);
    width = surface.renderer->Width();
    height = surface.renderer->Height();
}

/// Draws one animation surface while holding its renderer lock.
static void DrawSurface(RenderSurface& surface, const SceneState& scene, bool inspect) {
    const std::lock_guard lock(surface.rendererMutex);
    surface.renderer->Draw(scene, inspect, 1);
}

/// Counts one completed frame and asks the UI thread to enable animation actions after the first frame.
static void CompleteSurfaceFrame(Application& application, RenderSurface& surface) {
    const unsigned previousFrames = surface.renderedFrames.fetch_add(1, std::memory_order_relaxed);
    if (previousFrames == 0 && application.mode == RunMode::Application && application.controlWindow) {
        PostMessageW(application.controlWindow, UPDATE_SETTINGS_ACTION_BUTTONS, 0, 0);
    }
}

/// Waits only for the part of a monitor period not already consumed by rendering and Present.
static void WaitForRenderDeadline(HANDLE timer, double deadline, LONGLONG frequency) {
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    const double remaining = deadline - static_cast<double>(now.QuadPart);
    if (remaining <= 0.0 || frequency <= 0) {
        return;
    }
    if (timer) {
        LARGE_INTEGER due{};
        due.QuadPart = -std::max(1LL, static_cast<LONGLONG>(std::ceil(remaining * 10000000.0 / frequency)));
        if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) {
            if (WaitForSingleObject(timer, INFINITE) == WAIT_OBJECT_0) {
                return;
            }
        }
    }
    Sleep(static_cast<DWORD>(std::max(1.0, std::floor(remaining * 1000.0 / frequency))));
}

/// Creates the same high-resolution timer for legacy presentation and a lost output clock.
static HANDLE CreateRenderFrameTimer() {
    constexpr DWORD HIGH_RESOLUTION_TIMER = 0x00000002;
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, HIGH_RESOLUTION_TIMER, TIMER_ALL_ACCESS);
    if (!timer) {
        timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    }
    return timer;
}

/// Advances the unchanged solid simulation on this monitor's independent refresh-paced worker.
/// Flip presentation waits for the output itself; legacy timing waits only after a fast Present.
static void RenderSurfaceLoop(Application* application, RenderSurface* surface) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    DWORD multimediaTaskIndex = 0;
    HANDLE multimediaTask = AvSetMmThreadCharacteristicsW(L"Games", &multimediaTaskIndex);
    if (multimediaTask) {
        AvSetMmThreadPriority(multimediaTask, AVRT_PRIORITY_HIGH);
    }
    LARGE_INTEGER frequency{};
    QueryPerformanceFrequency(&frequency);
    const double rate = std::clamp(surface->refreshFrequency, 24.0, 360.0);
    const double frameSeconds = 1.0 / rate;
    const double periodTicks = static_cast<double>(frequency.QuadPart) / rate;
    const bool inspect = application->mode == RunMode::SelfTest
        || application->mode == RunMode::SelfTestAllMonitors;
    bool presentationPaced = UsesPresentationPacing(*surface, inspect);
    HANDLE timer = nullptr;
    if (!presentationPaced) {
        timer = CreateRenderFrameTimer();
    }
    while (!application->closing.load(std::memory_order_relaxed)
            && !surface->stopRequested.load(std::memory_order_relaxed)) {
        const HRESULT waitResult = presentationPaced ? surface->renderer->WaitForNextFrame() : S_OK;
        if (application->closing.load(std::memory_order_relaxed)
                || surface->stopRequested.load(std::memory_order_relaxed)) {
            break;
        }
        if (FAILED(waitResult)) {
            timer = CreateRenderFrameTimer();
            presentationPaced = false;
            continue;
        }
        LARGE_INTEGER frameStarted{};
        QueryPerformanceCounter(&frameStarted);
        unsigned width = 0;
        unsigned height = 0;
        GetSurfaceDimensions(*surface, width, height);
        const MonitorAnimation animation = SurfaceAnimationSettings(*surface);
        if (!application->paused.load(std::memory_order_relaxed)) {
            surface->simulation.SetViewport(width, height);
            const double simulationSeconds = frameSeconds
                * (application->mode == RunMode::Preview ? SYSTEM_PREVIEW_SPEED_MULTIPLIER : 1.0);
            surface->simulation.Step(simulationSeconds, animation.objectSpeedPercent / 100.0f,
                animation.cameraSpeedPercent / 100.0f, animation.cameraFlight, animation.enabledSolids,
                animation.copyCount, animation.objectSizePercent / 100.0f,
                application->mode == RunMode::Preview ? 16 : 1);
        }
        SceneState scene = surface->simulation.State();
        scene.mainLight = animation.mainLight;
        scene.fillLight = animation.fillLight;
        scene.ambientLight = animation.ambientLight;
        scene.rimLight = animation.rimLight;
        DrawSurface(*surface, scene, inspect);
        CompleteSurfaceFrame(*application, *surface);
        if (!presentationPaced) {
            WaitForRenderDeadline(timer, static_cast<double>(frameStarted.QuadPart) + periodTicks,
                frequency.QuadPart);
        }
    }
    if (timer) {
        CloseHandle(timer);
    }
    if (multimediaTask) {
        AvRevertMmThreadCharacteristics(multimediaTask);
    }
}

/// Starts the worker thread owned by a fully initialized render surface.
static void StartRenderSurface(Application& application, RenderSurface& surface) {
    surface.stopRequested.store(false, std::memory_order_relaxed);
    surface.renderedFrames.store(0, std::memory_order_relaxed);
    surface.renderThread = std::thread(RenderSurfaceLoop, &application, &surface);
}

/// Requests and joins one render thread.
static void StopRenderSurface(RenderSurface& surface) {
    surface.stopRequested.store(true, std::memory_order_relaxed);
    if (surface.renderThread.joinable()) {
        surface.renderThread.join();
    }
}

/// Stops every render worker before windows or shared state are destroyed.
static void StopAllRenderSurfaces(Application& application) {
    for (std::unique_ptr<RenderSurface>& surface : application.surfaces) {
        StopRenderSurface(*surface);
    }
}

/// Returns the selected language; selector indices follow the language enum directly.
static AppLanguage LanguageFromCombo(HWND combo) {
    return static_cast<AppLanguage>(SendMessageW(combo, CB_GETCURSEL, 0, 0));
}

/// Adds supported language names in their defined display order.
static void PopulateLanguageCombo(HWND combo) {
    for (int language = 0; language < LANG_COUNT; language++) {
        const wchar_t* name = GetLocalizedText(static_cast<AppLanguage>(language), TXT_LANGUAGE_NAME);
        SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name));
    }
}

/// Applies the current system message font to one descendant control.
static BOOL CALLBACK ApplySystemDialogFont(HWND child, LPARAM fontParameter) {
    SendMessageW(child, WM_SETFONT, fontParameter, TRUE);
    return TRUE;
}

/// Applies the complete system message font to Settings and its descendants before releasing the old font.
static bool RefreshSettingsFont(HWND window, SettingsWindowData& data) {
    HFONT font = CreateSystemDialogFont(window);
    if (font == nullptr) {
        OutputDebugStringW(L"Could not recreate the Settings system font.\r\n");
        return false;
    }
    HFONT previousFont = data.systemDialogFont;
    data.systemDialogFont = font;
    SendMessageW(window, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    EnumChildWindows(window, ApplySystemDialogFont, reinterpret_cast<LPARAM>(font));
    if (previousFont != nullptr) {
        DeleteObject(previousFont);
    }
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    return true;
}

/// Aligns a settings push button or checkbox with adjacent text using their shared application font.
/// Accounts for classic buttons' inclusive text rectangles and preserves size, horizontal position,
/// and Z order.
static void AlignSettingsButton(HWND button, HWND reference) {
    AlignSettingsControl(button, reference);
}

/// Aligns a label with the native combo-box text origin.
static void AlignSettingsLabel(HWND label, HWND reference) {
    AlignSettingsControl(label, reference);
}

/// Opens the Windows screen-saver control panel without changing its current settings.
static bool OpenSystemScreenSaverSettings(HWND owner) {
    BOOL wow64 = FALSE;
    if (!IsWow64Process(GetCurrentProcess(), &wow64)) {
        return false;
    }
    wchar_t directory[MAX_PATH]{};
    const UINT length = GetWindowsDirectoryW(directory, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        return false;
    }
    const std::wstring executable = std::wstring(directory, length)
        + (wow64 ? L"\\Sysnative\\control.exe" : L"\\System32\\control.exe");
    const HINSTANCE result = ShellExecuteW(owner, L"open", executable.c_str(),
        L"desk.cpl,screensaver,@screensaver", nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(result) > 32;
}

/// Reuses the first control's RC row height as one rounded pixel distance between every text baseline.
static void AlignSettingsControlRows(HWND window, const int* ids, std::size_t count) {
    HWND reference = GetDlgItem(window, ids[0]);
    RECT bounds{};
    if (!GetWindowRect(reference, &bounds)) {
        return;
    }
    const LONG rowDistance = bounds.bottom - bounds.top;
    for (std::size_t index = 1; index < count; ++index) {
        HWND control = GetDlgItem(window, ids[index]);
        AlignSettingsControl(control, reference, rowDistance);
        reference = control;
    }
}

/// Aligns settings rows after the shared font, theme, DPI or native control metrics change.
static void UpdateSettingsControlMetrics(HWND window) {
    window = SettingsContentWindow(window);
    UpdateComboBoxDropDownSize(GetDlgItem(window, ID_LANGUAGE));
    AlignSettingsControl(GetDlgItem(window, ID_LANGUAGE_LABEL), GetDlgItem(window, ID_LANGUAGE));
    const int sceneRows[][2]{
        { ID_CAMERA_STATIC, ID_CAMERA_FLIGHT },
        { ID_AMBIENT_LIGHT, ID_RIM_LIGHT },
        { ID_MAIN_LIGHT, ID_FILL_LIGHT }
    };
    for (const int(&column)[2] : sceneRows) {
        AlignSettingsControlRows(window, column, std::size(column));
    }
    const int solidRows[][10]{
        {
            ID_SOLID_CUBE,
            ID_SOLID_OBLIQUE_PYRAMIDAL_CUT,
            ID_SOLID_PENTAGONAL_PRISM,
            ID_SOLID_PENTAGONAL_BIPYRAMID,
            ID_SOLID_OBLIQUE_CONICAL_CUT,
            ID_SOLID_HOLLOW_CYLINDER,
            ID_SOLID_SPHERE,
            ID_SOLID_SPHERE_WITHOUT_ONE_CAP,
            ID_SOLID_PROLATE_ELLIPSOID,
            ID_SOLID_CAPSULE
        }, {
            ID_SOLID_PYRAMID,
            ID_SOLID_PERPENDICULAR_PYRAMIDAL_CUT,
            ID_SOLID_HEXAGONAL_PRISM,
            ID_SOLID_CONE,
            ID_SOLID_PERPENDICULAR_CONICAL_CUT,
            ID_SOLID_ROUNDED_HOLLOW_CYLINDER,
            ID_SOLID_HEMISPHERE,
            ID_SOLID_SPHERE_WITHOUT_CAPS,
            ID_SOLID_OBLATE_ELLIPSOID,
            ID_SOLID_SPHEROPLATELET
        }, {
            ID_SOLID_PYRAMIDAL_FRUSTUM,
            ID_SOLID_TRIANGULAR_PRISM,
            ID_SOLID_OCTAHEDRON,
            ID_SOLID_CONICAL_FRUSTUM,
            ID_SOLID_CYLINDER,
            ID_SOLID_PARABOLOID,
            ID_SOLID_SPHERICAL_CAP,
            ID_SOLID_ELLIPSOID,
            ID_SOLID_EGG,
            ID_SOLID_TORUS
        }
    };
    for (const int(&column)[10] : solidRows) {
        AlignSettingsControlRows(window, column, std::size(column));
    }
    HWND preventScreenSaver = GetDlgItem(window, ID_PREVENT_SCREEN_SAVER);
    if (preventScreenSaver) {
        AlignSettingsControl(preventScreenSaver, GetDlgItem(window, ID_LANGUAGE));
        AlignSettingsControl(GetDlgItem(window, ID_SYSTEM_SCREEN_SAVER), GetDlgItem(window, ID_LANGUAGE));
    }
}

/// Sizes the settings panel above the fixed status bar without changing control geometry.
static void LayoutSettingsContent(HWND window, const SettingsWindowData& data) {
    if (!data.contentWindow) {
        return;
    }
    RECT client{};
    RECT status{};
    GetClientRect(window, &client);
    if (data.appMode) {
        SendMessageW(app->status, WM_SIZE, 0, 0);
        GetWindowRect(app->status, &status);
    }
    const int height = std::max(0L, client.bottom - client.top - (status.bottom - status.top));
    SetWindowPos(data.contentWindow, nullptr, 0, 0, client.right - client.left, height,
        SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

/// Moves all virtual-content controls together after a scroll-position change.
static void MoveSettingsChildren(HWND window, int deltaX, int deltaY) {
    window = SettingsContentWindow(window);
    HDWP positions = BeginDeferWindowPos(24);
    for (HWND child = GetWindow(window, GW_CHILD); child != nullptr;) {
        HWND next = GetWindow(child, GW_HWNDNEXT);
        if (!app || child != app->status) {
            RECT rect{};
            GetWindowRect(child, &rect);
            MapWindowPoints(HWND_DESKTOP, window, reinterpret_cast<POINT*>(&rect), 2);
            positions = DeferWindowPos(positions, child, nullptr, rect.left + deltaX,
                rect.top + deltaY, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        child = next;
    }
    if (positions) {
        EndDeferWindowPos(positions);
    }
    InvalidateRect(window, nullptr, TRUE);
}

/// Recomputes scroll ranges and preserves current virtual-content position.
static void UpdateSettingsScrollBars(HWND window, int contentWidth, int contentHeight, bool initialize) {
    window = SettingsContentWindow(window);
    RECT client{};
    GetClientRect(window, &client);
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    const ScrollBarData bars[]{
        ScrollBarData{
            SB_HORZ,
            contentWidth,
            static_cast<UINT>(std::max(0L, client.right - client.left))
        }, ScrollBarData{
            SB_VERT,
            contentHeight,
            static_cast<UINT>(std::max(0L, client.bottom - client.top))
        }
    };
    for (const ScrollBarData& bar : bars) {
        const LONG_PTR flag = bar.bar == SB_HORZ ? WS_HSCROLL : WS_VSCROLL;
        if ((style & flag) == 0) {
            continue;
        }
        SCROLLINFO current{};
        current.cbSize = sizeof(current);
        current.fMask = SIF_POS;
        GetScrollInfo(window, bar.bar, &current);
        const int oldPosition = current.nPos;
        SCROLLINFO information{};
        information.cbSize = sizeof(information);
        information.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
        information.nMin = 0;
        information.nMax = std::max(0, bar.extent - 1);
        information.nPage = bar.page;
        information.nPos = initialize ? 0 : oldPosition;
        SetScrollInfo(window, bar.bar, &information, TRUE);
        information.fMask = SIF_POS;
        GetScrollInfo(window, bar.bar, &information);
        if (!initialize && information.nPos != oldPosition) {
            MoveSettingsChildren(window,
                bar.bar == SB_HORZ ? oldPosition - information.nPos : 0,
                bar.bar == SB_VERT ? oldPosition - information.nPos : 0);
        }
    }
}

/// Applies one horizontal or vertical scroll-bar request.
static bool ScrollSettingsWindow(HWND window, int bar, int request) {
    window = SettingsContentWindow(window);
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    const LONG_PTR flag = bar == SB_HORZ ? WS_HSCROLL : WS_VSCROLL;
    if ((style & flag) == 0) {
        return false;
    }
    SCROLLINFO information{};
    information.cbSize = sizeof(information);
    information.fMask = SIF_ALL;
    if (!GetScrollInfo(window, bar, &information)) {
        return false;
    }
    const int oldPosition = information.nPos;
    int position = oldPosition;
    constexpr int lineSize = 24;
    switch (request) {
        case SB_LINELEFT:
            position -= lineSize;
            break;
        case SB_LINERIGHT:
            position += lineSize;
            break;
        case SB_PAGELEFT:
            position -= static_cast<int>(information.nPage);
            break;
        case SB_PAGERIGHT:
            position += static_cast<int>(information.nPage);
            break;
        case SB_THUMBPOSITION:
        case SB_THUMBTRACK:
            position = information.nTrackPos;
            break;
        case SB_LEFT:
            position = information.nMin;
            break;
        case SB_RIGHT:
            position = information.nMax;
            break;
        default:
            return true;
    }
    const int maximum = information.nMax - std::max(0, static_cast<int>(information.nPage) - 1);
    position = std::clamp(position, information.nMin, std::max(information.nMin, maximum));
    information.fMask = SIF_POS;
    information.nPos = position;
    SetScrollInfo(window, bar, &information, TRUE);
    information.fMask = SIF_POS;
    GetScrollInfo(window, bar, &information);
    position = information.nPos;
    if (position != oldPosition) {
        MoveSettingsChildren(window,
            bar == SB_HORZ ? oldPosition - position : 0,
            bar == SB_VERT ? oldPosition - position : 0);
    }
    return true;
}

/// Converts a mouse-wheel gesture into virtual-content scrolling.
static bool ScrollSettingsWheel(HWND window, WPARAM wParam) {
    window = SettingsContentWindow(window);
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    const bool horizontal = (GET_KEYSTATE_WPARAM(wParam) & MK_SHIFT) != 0 && (style & WS_HSCROLL) != 0;
    const int bar = horizontal ? SB_HORZ : SB_VERT;
    if (bar == SB_VERT && (style & WS_VSCROLL) == 0) {
        return false;
    }
    const int steps = GET_WHEEL_DELTA_WPARAM(wParam) / WHEEL_DELTA;
    const int request = steps > 0 ? SB_LINELEFT : SB_LINERIGHT;
    for (int index = 0; index < std::abs(steps) * 3; index++) {
        ScrollSettingsWindow(window, bar, request);
    }
    return true;
}

/// Clamps and applies an absolute settings scroll position.
static void SetSettingsScrollPosition(HWND window, int bar, int requestedPosition) {
    window = SettingsContentWindow(window);
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    const LONG_PTR flag = bar == SB_HORZ ? WS_HSCROLL : WS_VSCROLL;
    if ((style & flag) == 0) {
        return;
    }
    SCROLLINFO information{};
    information.cbSize = sizeof(information);
    information.fMask = SIF_ALL;
    if (!GetScrollInfo(window, bar, &information)) {
        return;
    }
    const int oldPosition = information.nPos;
    const int maximum = information.nMax - std::max(0, static_cast<int>(information.nPage) - 1);
    information.fMask = SIF_POS;
    information.nPos = std::clamp(requestedPosition, information.nMin, std::max(information.nMin, maximum));
    SetScrollInfo(window, bar, &information, TRUE);
    information.fMask = SIF_POS;
    GetScrollInfo(window, bar, &information);
    if (information.nPos != oldPosition) {
        MoveSettingsChildren(window,
            bar == SB_HORZ ? oldPosition - information.nPos : 0,
            bar == SB_VERT ? oldPosition - information.nPos : 0);
    }
}

/// Scrolls the virtual client just enough to expose the newly focused control.
static void EnsureSettingsControlVisible(HWND window, HWND control) {
    window = SettingsContentWindow(window);
    if (!control || GetParent(control) != window) {
        return;
    }
    RECT rect{};
    GetWindowRect(control, &rect);
    MapWindowPoints(HWND_DESKTOP, window, reinterpret_cast<POINT*>(&rect), 2);
    RECT client{};
    GetClientRect(window, &client);
    constexpr int margin = 8;
    SCROLLINFO horizontal{};
    horizontal.cbSize = sizeof(horizontal);
    horizontal.fMask = SIF_POS;
    if (GetScrollInfo(window, SB_HORZ, &horizontal)) {
        const int viewportWidth = static_cast<int>(client.right - client.left);
        const int controlWidth = static_cast<int>(rect.right - rect.left);
        int requested = horizontal.nPos;
        if (rect.left < margin) {
            requested += rect.left - margin;
        } else if (controlWidth <= viewportWidth - 2 * margin && rect.right > viewportWidth - margin) {
            requested += rect.right - (viewportWidth - margin);
        }
        SetSettingsScrollPosition(window, SB_HORZ, requested);
    }
    SCROLLINFO vertical{};
    vertical.cbSize = sizeof(vertical);
    vertical.fMask = SIF_POS;
    if (GetScrollInfo(window, SB_VERT, &vertical)) {
        const int viewportHeight = static_cast<int>(client.bottom - client.top);
        const int controlHeight = static_cast<int>(rect.bottom - rect.top);
        int requested = vertical.nPos;
        if (rect.top < margin) {
            requested += rect.top - margin;
        } else if (controlHeight <= viewportHeight - 2 * margin && rect.bottom > viewportHeight - margin) {
            requested += rect.bottom - (viewportHeight - margin);
        }
        SetSettingsScrollPosition(window, SB_VERT, requested);
    }
}

/// Selects the focused native pushbutton as the Enter default, otherwise restoring the form's original
/// default.
static void UpdateSettingsDefaultButton(HWND window, SettingsWindowData& data, HWND focused) {
    HWND button = nullptr;
    if (!data.appMode) {
        button = GetDlgItem(SettingsContentWindow(window), ID_OK);
    }
    if (data.defaultButton == nullptr) {
        data.defaultButton = button;
    }
    if (IsChild(window, focused) && IsWindowVisible(focused) && IsWindowEnabled(focused)) {
        LRESULT dialogCode = SendMessageW(focused, WM_GETDLGCODE, 0, 0);
        bool pushButton = (dialogCode & (DLGC_DEFPUSHBUTTON | DLGC_UNDEFPUSHBUTTON)) != 0;
        if (pushButton) {
            button = focused;
        }
    }
    if (button == data.defaultButton) {
        return;
    }
    if (data.defaultButton != nullptr && IsWindow(data.defaultButton)) {
        SendMessageW(data.defaultButton, BM_SETSTYLE, BS_PUSHBUTTON, TRUE);
    }
    data.defaultButton = button;
    if (button != nullptr) {
        SendMessageW(button, BM_SETSTYLE, BS_DEFPUSHBUTTON, TRUE);
    }
}

/// Tracks native default-button state and requests visibility after tab-stop focus changes.
static LRESULT CALLBACK SettingsTabStopSubclass(HWND control, UINT msg, WPARAM wParam, LPARAM lParam,
        UINT_PTR subclassId, DWORD_PTR referenceData) {
    UNREFERENCED_PARAMETER(referenceData);
    HWND parent = GetParent(control);
    SettingsWindowData* data =
        reinterpret_cast<SettingsWindowData*>(GetWindowLongPtrW(parent, GWLP_USERDATA));
    if (data && (msg == WM_SETFONT || msg == WM_THEMECHANGED || msg == WM_DPICHANGED_AFTERPARENT)) {
        PostMessageW(GetAncestor(control, GA_ROOT), UPDATE_SETTINGS_CONTROL_METRICS, 0, 0);
    }
    if (msg == WM_SETFOCUS) {
        if (data) {
            data->lastFocusedControl = control;
            UpdateSettingsDefaultButton(GetAncestor(control, GA_ROOT), *data, control);
        }
        PostMessageW(parent, ENSURE_SETTINGS_CONTROL_VISIBLE, reinterpret_cast<WPARAM>(control), 0);
    } else if (msg == WM_KILLFOCUS) {
        if (data) {
            UpdateSettingsDefaultButton(GetAncestor(control, GA_ROOT), *data, reinterpret_cast<HWND>(wParam));
        }
    } else if (msg == WM_NCDESTROY) {
        if (data && control == data->defaultButton) {
            data->defaultButton = nullptr;
        }
        RemoveWindowSubclass(control, SettingsTabStopSubclass, subclassId);
    }
    return DefSubclassProc(control, msg, wParam, lParam);
}

/// Subclasses every tab stop that participates in explicit focus navigation.
static void InstallSettingsTabNavigation(HWND window) {
    window = SettingsContentWindow(window);
    for (HWND control = GetWindow(window, GW_CHILD); control; control = GetWindow(control, GW_HWNDNEXT)) {
        if ((GetWindowLongPtrW(control, GWL_STYLE) & WS_TABSTOP) != 0) {
            SetWindowSubclass(control, SettingsTabStopSubclass, 1, 0);
        }
    }
}

/// Classifies one settings control for Z-order reconstruction.
static SettingsControlLayer GetSettingsControlLayer(HWND control) {
    wchar_t className[32]{};
    GetClassNameW(control, className, static_cast<int>(std::size(className)));
    if (_wcsicmp(className, L"STATIC") == 0) {
        if ((GetWindowLongPtrW(control, GWL_STYLE) & SS_TYPEMASK) == SS_ETCHEDHORZ
                || (GetWindowLongPtrW(control, GWL_EXSTYLE) & (WS_EX_STATICEDGE | WS_EX_CLIENTEDGE)) != 0) {
            return SettingsControlLayer::Foreground;
        }
        return SettingsControlLayer::Label;
    }
    if (_wcsicmp(className, L"BUTTON") == 0) {
        const UINT type = static_cast<UINT>(GetWindowLongPtrW(control, GWL_STYLE) & BS_TYPEMASK);
        if (type == BS_CHECKBOX
                || type == BS_AUTOCHECKBOX
                || type == BS_3STATE
                || type == BS_AUTO3STATE
                || type == BS_RADIOBUTTON
                || type == BS_AUTORADIOBUTTON) {
            return SettingsControlLayer::Checkbox;
        }
    }
    return SettingsControlLayer::Foreground;
}

/// Orders settings controls by layer and position while preserving foreground order.
static bool CompareSettingsControls(const PositionedControl& left, const PositionedControl& rightControl) {
    const SettingsControlLayer leftLayer = GetSettingsControlLayer(left.window);
    const SettingsControlLayer rightLayer = GetSettingsControlLayer(rightControl.window);
    if (leftLayer != rightLayer) {
        return static_cast<int>(leftLayer) < static_cast<int>(rightLayer);
    }
    if (leftLayer == SettingsControlLayer::Foreground) {
        return false;
    }
    if (left.rect.left == rightControl.rect.left) {
        return left.rect.top < rightControl.rect.top;
    }
    return left.rect.left > rightControl.rect.left;
}

/// Appends the project-specific object controls to the shared tab sequence.
static void AppendAnimationObjectTabOrder(std::vector<int>& order) {
    for (std::size_t index = 0; index < SOLID_COUNT; index++) {
        order.push_back(ID_SOLID_FIRST + static_cast<int>(index));
    }
}

/// Returns the explicit tab sequence for standalone or screen-saver settings.
static std::vector<int> SettingsTabOrder(const SettingsWindowData& data) {
    std::vector<int> order{ ID_LANGUAGE };
    if (data.appMode) {
        order.push_back(ID_PREVENT_SCREEN_SAVER);
        order.push_back(ID_SYSTEM_SCREEN_SAVER);
    }
    for (const AnimationSliderControl& control : ANIMATION_SLIDERS) {
        order.push_back(control.id);
    }
    order.push_back(ID_ANIMATION_PRIMARY);
    for (const int id : ANIMATION_TAB_CHECKBOX_IDS) {
        order.push_back(id);
    }
    AppendAnimationObjectTabOrder(order);
    order.push_back(ID_ALL_ANIMATIONS);
    order.push_back(ID_NO_ANIMATIONS);
    if (data.appMode) {
        order.push_back(ID_PAUSE);
        order.push_back(ID_HELP);
        order.push_back(ID_ABOUT);
        order.push_back(ID_MONITOR_LIST);
        order.push_back(ID_RECORDING_SETTINGS);
        order.push_back(ID_RECORD_TOGGLE);
        order.push_back(ID_SNAPSHOT);
        order.push_back(ID_INSTALL);
    } else {
        if (data.screenSaverSettings) {
            order.push_back(ID_PREVIEW_TOGGLE);
        }
        order.push_back(ID_HELP);
        order.push_back(ID_ABOUT);
        order.push_back(ID_MONITOR_LIST);
        order.push_back(ID_OK);
        order.push_back(ID_CANCEL);
    }
    return order;
}

/// Returns the next available control in the declared settings tab sequence, retaining a disabled source as
/// its anchor.
static HWND FindSettingsTabTarget(HWND parent, const SettingsWindowData& data, HWND focused, bool backwards) {
    parent = SettingsContentWindow(parent);
    std::vector<HWND> controls;
    for (const int id : SettingsTabOrder(data)) {
        HWND control = GetDlgItem(parent, id);
        const bool radioGroup = id == ID_ANIMATION_PRIMARY;
        if (radioGroup) {
            for (const int radioId : ANIMATION_RADIO_IDS) {
                HWND radio = GetDlgItem(parent, radioId);
                if (focused == radio || IsChild(radio, focused)) {
                    control = radio;
                    break;
                }
                if (SendDlgItemMessageW(parent, radioId, BM_GETCHECK, 0, 0) == BST_CHECKED) {
                    control = radio;
                }
            }
        }
        if (control) {
            const bool anchor = focused == control || IsChild(control, focused);
            if (anchor
                || IsWindowVisible(control)
                    && IsWindowEnabled(control)
                    && (radioGroup || (GetWindowLongPtrW(control, GWL_STYLE) & WS_TABSTOP) != 0)) {
                controls.push_back(control);
            }
        }
    }
    if (controls.empty()) {
        return nullptr;
    }
    std::vector<HWND>::iterator current = controls.begin();
    for (; current != controls.end(); current++) {
        if (focused == *current || IsChild(*current, focused)) {
            break;
        }
    }
    std::size_t next = 0;
    if (current == controls.end()) {
        return nullptr;
    } else {
        const std::size_t index = static_cast<std::size_t>(current - controls.begin());
        next = backwards ? (index + controls.size() - 1) % controls.size() : (index + 1) % controls.size();
    }
    HWND target = controls[next];
    return IsWindowVisible(target) && IsWindowEnabled(target) ? target : nullptr;
}

/// Moves settings page controls through their declared tab order and exposes keyboard focus cues.
/// Leaves ordinary pushbutton transitions to native dialog processing.
static bool MoveSettingsTabFocus(HWND parent, const SettingsWindowData& data, bool backwards) {
    parent = SettingsContentWindow(parent);
    HWND focused = GetFocus();
    HWND target = FindSettingsTabTarget(parent, data, focused, backwards);
    if (!target) {
        return false;
    }
    wchar_t className[32]{};
    GetClassNameW(focused, className, static_cast<int>(std::size(className)));
    const LONG_PTR buttonType = GetWindowLongPtrW(focused, GWL_STYLE) & BS_TYPEMASK;
    const bool nativeNavigation = _wcsicmp(className, L"BUTTON") == 0
        && (buttonType == BS_PUSHBUTTON || buttonType == BS_DEFPUSHBUTTON)
        && GetNextDlgTabItem(parent, focused, backwards) == target;
    if (!nativeNavigation) {
        SetFocus(target);
    }
    const WPARAM showKeyboardCues = MAKEWPARAM(UIS_CLEAR, UISF_HIDEFOCUS | UISF_HIDEACCEL);
    SendMessageW(parent, WM_CHANGEUISTATE, showKeyboardCues, 0);
    SendMessageW(target, WM_UPDATEUISTATE, showKeyboardCues, 0);
    if (target == GetDlgItem(parent, ID_MONITOR_LIST) && ListView_GetItemCount(target) > 0) {
        int item = ListView_GetNextItem(target, -1, LVNI_FOCUSED);
        if (item < 0) {
            item = ListView_GetNextItem(target, -1, LVNI_SELECTED);
        }
        if (item < 0) {
            item = 0;
        }
        ListView_SetItemState(target, item, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(target, item, FALSE);
        RedrawWindow(target, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    }
    return !nativeNavigation;
}

/// Restores native clipping styles and Z-order without changing resource control geometry.
static void UpdateSettingsTextControlLayout(HWND parent) {
    parent = SettingsContentWindow(parent);
    RECT client{};
    if (!parent || !GetClientRect(parent, &client)) {
        return;
    }
    std::vector<PositionedControl> controls;
    for (HWND control = GetWindow(parent, GW_CHILD); control; control = GetWindow(control, GW_HWNDNEXT)) {
        RECT rect{};
        if (!GetWindowRect(control, &rect)) {
            continue;
        }
        MapWindowPoints(HWND_DESKTOP, parent, reinterpret_cast<POINT*>(&rect), 2);
        const SettingsControlLayer layer = GetSettingsControlLayer(control);
        if (layer != SettingsControlLayer::Foreground) {
            const int id = GetDlgCtrlID(control);
            const bool sliderLabel = std::any_of(std::begin(ANIMATION_SLIDERS), std::end(ANIMATION_SLIDERS),
                [id](const AnimationSliderControl& control) { return control.labelId == id; });
            const bool opaqueLabel = sliderLabel
                || std::find(std::begin(OPAQUE_SETTINGS_LABEL_IDS), std::end(OPAQUE_SETTINGS_LABEL_IDS), id)
                    != std::end(OPAQUE_SETTINGS_LABEL_IDS);
            LONG_PTR style = GetWindowLongPtrW(control, GWL_STYLE);
            style |= WS_CLIPSIBLINGS;
            if (layer == SettingsControlLayer::Label) {
                style |= SS_LEFTNOWORDWRAP;
                const LONG_PTR extended = GetWindowLongPtrW(control, GWL_EXSTYLE);
                SetWindowLongPtrW(control, GWL_EXSTYLE, opaqueLabel
                    ? extended & ~WS_EX_TRANSPARENT
                    : extended | WS_EX_TRANSPARENT);
            }
            SetWindowLongPtrW(control, GWL_STYLE, style);
        }
        controls.push_back(PositionedControl{ control, rect });
    }
    std::stable_sort(controls.begin(), controls.end(), CompareSettingsControls);
    HWND previous = nullptr;
    for (const PositionedControl& control : controls) {
        SetWindowPos(control.window, previous, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOCOPYBITS);
        previous = control.window;
    }
}

/// Replaces clipboard contents with Unicode text, transferring the allocation to Windows only on success.
bool CopyTextToClipboard(HWND owner, const std::wstring& text) {
    SIZE_T bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (memory == nullptr) {
        return false;
    }
    void* target = GlobalLock(memory);
    if (target == nullptr) {
        GlobalFree(memory);
        return false;
    }
    CopyMemory(target, text.c_str(), bytes);
    GlobalUnlock(memory);
    if (!OpenClipboard(owner)) {
        GlobalFree(memory);
        return false;
    }
    bool copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
    if (!copied) {
        GlobalFree(memory);
    }
    CloseClipboard();
    return copied;
}

/// Resolves the standalone Close caption through the application's existing mnemonic allocator.
std::wstring Mnemonic(AppLanguage language, TextId id) {
    std::vector<wchar_t> usedMnemonics;
    return UniqueMnemonic(GetLocalizedText(language, id), usedMnemonics);
}

/// Recognizes Unicode whitespace for license text and descriptive-text layout.
bool IsUnicodeWhitespace(wchar_t character) {
    WORD type = 0;
    return GetStringTypeW(CT_CTYPE1, &character, 1, &type) && (type & C1_SPACE) != 0;
}

/// Returns an owned copy of a control's current Unicode text.
std::wstring GetControlText(HWND control) {
    int length = GetWindowTextLengthW(control);
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    int copied = GetWindowTextW(control, text.data(), static_cast<int>(text.size()));
    text.resize(copied);
    return text;
}

/// Lets information windows handle Enter, Escape and Tab from their read-only text fields.
LRESULT CALLBACK InformationTextSubclassProc(HWND window, UINT msg, WPARAM wParam, LPARAM lParam,
        UINT_PTR subclassId, DWORD_PTR referenceData) {
    UNREFERENCED_PARAMETER(referenceData);
    if (msg == WM_GETDLGCODE) {
        LRESULT result = DefSubclassProc(window, msg, wParam, lParam);
        if (wParam == VK_RETURN || wParam == VK_ESCAPE || wParam == VK_TAB) {
            result &= ~DLGC_WANTALLKEYS;
        }
        return result;
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(window, InformationTextSubclassProc, subclassId);
    }
    return DefSubclassProc(window, msg, wParam, lParam);
}

/// Releases the cached Unicode boundary analysis and its retained text.
void ResetInformationWordBreak() {
    if (informationWordBreakState.analysis != nullptr) {
        if (FAILED(ScriptStringFree(&informationWordBreakState.analysis))) {
            OutputDebugStringW(L"ScriptStringFree failed while clearing Unicode word-break analysis.\r\n");
        }
        informationWordBreakState.analysis = nullptr;
    }
    informationWordBreakState.text.clear();
}

/// Supplies the same native Unicode word and cluster boundaries to the Help and About edits.
int CALLBACK InformationWordBreakProc(wchar_t* text, int position, int length, int code) {
    if (length <= 0) {
        return 0;
    }
    position = std::clamp(position, 0, length);
    if (informationWordBreakState.text.size() != static_cast<size_t>(length)
            || wmemcmp(informationWordBreakState.text.c_str(), text, length) != 0) {
        ResetInformationWordBreak();
        informationWordBreakState.text.assign(text, length);
        HRESULT status = ScriptStringAnalyse(nullptr, informationWordBreakState.text.c_str(), length, 0, -1,
            SSA_BREAK, 0, nullptr, nullptr, nullptr, nullptr, nullptr, &informationWordBreakState.analysis);
        if (FAILED(status)) {
            ResetInformationWordBreak();
            if (code == WB_ISDELIMITER) {
                return position < length && IsUnicodeWhitespace(text[position]);
            }
            return code == WB_LEFT ? 0 : length;
        }
    }
    const SCRIPT_LOGATTR* attributes = ScriptString_pLogAttr(informationWordBreakState.analysis);
    if (code == WB_ISDELIMITER) {
        return position < length && attributes[position].fWhiteSpace;
    }
    if (code == WB_LEFT) {
        if (position == length) {
            position--;
        }
        while (position > 0
            && (!attributes[position].fCharStop
                || !attributes[position].fSoftBreak && !attributes[position - 1].fWhiteSpace)) {
            position--;
        }
    } else if (code == WB_RIGHT) {
        if (position < length) {
            position++;
        }
        while (position < length
            && (!attributes[position].fCharStop
                || !attributes[position].fSoftBreak && !attributes[position - 1].fWhiteSpace)) {
            position++;
        }
    }
    return position;
}

/// Returns the native combo box contained in a ComboBoxEx control, or the supplied window otherwise.
static HWND GetSettingsComboBox(HWND window) {
    wchar_t className[32] = {};
    GetClassNameW(window, className, ARRAYSIZE(className));
    if (_wcsicmp(className, WC_COMBOBOXEXW) == 0) {
        return reinterpret_cast<HWND>(SendMessageW(window, CBEM_GETCOMBOCONTROL, 0, 0));
    }
    return window;
}

/// Calculates the button text's client-relative top using native theme, glyph and font metrics.
static LONG GetSettingsButtonTextTop(HWND button, const WINDOWINFO& information, const TEXTMETRICW& metrics) {
    RECT content = {
        0,
        0,
        information.rcClient.right - information.rcClient.left,
        information.rcClient.bottom - information.rcClient.top
    };
    LONG textHeight = metrics.tmHeight;
    HTHEME theme = OpenThemeData(button, L"Button");
    if (theme == nullptr) {
        content.bottom -= GetSystemMetrics(SM_CYBORDER);
    } else {
        LONG_PTR type = GetWindowLongPtrW(button, GWL_STYLE) & BS_TYPEMASK;
        if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON) {
            RECT themedContent = {};
            if (SUCCEEDED(GetThemeBackgroundContentRect(theme, nullptr, BP_PUSHBUTTON, PBS_NORMAL,
                    &content, &themedContent))) {
                content = themedContent;
            }
        } else if (type == BS_CHECKBOX
                || type == BS_AUTOCHECKBOX
                || type == BS_3STATE
                || type == BS_AUTO3STATE) {
            SIZE glyph = {};
            if (SUCCEEDED(GetThemePartSize(theme, nullptr, BP_CHECKBOX, CBS_UNCHECKEDNORMAL, nullptr,
                    TS_TRUE, &glyph))) {
                textHeight = std::max(textHeight, glyph.cy);
            }
        }
        CloseThemeData(theme);
    }
    return content.top + (content.bottom - content.top - textHeight) / 2;
}

/// Measures one control's rendered text baseline using its own font and native content rectangle.
static bool GetSettingsControlBaseline(HWND control, LONG* baseline) {
    WINDOWINFO information = {};
    information.cbSize = sizeof(information);
    if (control == nullptr || !GetWindowInfo(control, &information)) {
        return false;
    }
    HDC dc = GetDC(control);
    if (dc == nullptr) {
        return false;
    }
    HFONT font = reinterpret_cast<HFONT>(SendMessageW(control, WM_GETFONT, 0, 0));
    HGDIOBJ previousFont = font == nullptr ? nullptr : SelectObject(dc, font);
    TEXTMETRICW metrics = {};
    bool measured = GetTextMetricsW(dc, &metrics) != FALSE;
    if (previousFont != nullptr && previousFont != HGDI_ERROR) {
        SelectObject(dc, previousFont);
    }
    ReleaseDC(control, dc);
    if (!measured) {
        return false;
    }
    wchar_t className[32] = {};
    GetClassNameW(control, className, ARRAYSIZE(className));
    LONG textTop = information.rcClient.top;
    if (_wcsicmp(className, WC_COMBOBOXW) == 0 || _wcsicmp(className, WC_COMBOBOXEXW) == 0) {
        COMBOBOXINFO combo = {};
        combo.cbSize = sizeof(combo);
        if (!GetComboBoxInfo(GetSettingsComboBox(control), &combo)) {
            return false;
        }
        textTop += combo.rcItem.top + (combo.rcItem.bottom - combo.rcItem.top - metrics.tmHeight) / 2;
    } else if (_wcsicmp(className, L"EDIT") == 0) {
        RECT text = {};
        SendMessageW(control, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&text));
        textTop += text.top;
    } else if (_wcsicmp(className, L"BUTTON") == 0) {
        textTop += GetSettingsButtonTextTop(control, information, metrics);
    } else if (_wcsicmp(className, L"STATIC") == 0
            && (GetWindowLongPtrW(control, GWL_STYLE) & SS_CENTERIMAGE) != 0) {
        textTop += (information.rcClient.bottom - information.rcClient.top - metrics.tmHeight) / 2;
    }
    *baseline = textTop + metrics.tmAscent;
    return true;
}

/// Calculates the displacement between independently measured control and reference text baselines.
static LONG GetSettingsControlBaselineAdjustment(HWND control, HWND reference, LONG baselineDistance) {
    LONG controlBaseline = 0;
    LONG referenceBaseline = 0;
    if (!GetSettingsControlBaseline(control, &controlBaseline)
            || !GetSettingsControlBaseline(reference, &referenceBaseline)) {
        return 0;
    }
    return referenceBaseline + baselineDistance - controlBaseline;
}

/// Moves a control vertically without changing its size, activation or Z order.
static void OffsetSettingsControl(HWND control, LONG distance) {
    RECT bounds = {};
    if (distance == 0 || control == nullptr || !GetWindowRect(control, &bounds)) {
        return;
    }
    POINT position = { bounds.left, bounds.top + distance };
    ScreenToClient(GetParent(control), &position);
    SetWindowPos(control, nullptr, position.x, position.y, 0, 0,
        SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
}

/// Aligns a settings label, edit, combo, push button, or checkbox to adjacent text plus an optional baseline
/// distance. Uses native content rectangles and preserves size, horizontal position, and Z order.
void AlignSettingsControl(HWND control, HWND reference, LONG baselineDistance) {
    OffsetSettingsControl(control,
        GetSettingsControlBaselineAdjustment(control, reference, baselineDistance));
}

/// Derives text-line metrics from the selected font and glyph extents without clipping the supplied text.
static UiTextLine GetUiTextLine(HDC dc, const std::wstring& text) {
    TEXTMETRICW metrics = {};
    GetTextMetricsW(dc, &metrics);
    UiTextLine line = { metrics.tmAscent, metrics.tmDescent, metrics.tmExternalLeading };
    UINT size = GetOutlineTextMetricsW(dc, 0, nullptr);
    if (size == 0) {
        return line;
    }
    std::vector<BYTE> data(size);
    OUTLINETEXTMETRICW* outline = reinterpret_cast<OUTLINETEXTMETRICW*>(data.data());
    if (GetOutlineTextMetricsW(dc, size, outline) == 0) {
        return line;
    }
    UiTextLine typographic = {
        outline->otmAscent,
        std::abs(outline->otmDescent),
        static_cast<LONG>(outline->otmLineGap)
    };
    MAT2 transform = {
        FIXED{ 0, 1 },
        FIXED{ 0, 0 },
        FIXED{ 0, 0 },
        FIXED{ 0, 1 }
    };
    for (wchar_t character : text) {
        if (IsUnicodeWhitespace(character)) {
            continue;
        }
        GLYPHMETRICS glyph = {};
        if (GetGlyphOutlineW(dc, character, GGO_METRICS, &glyph, 0, nullptr, &transform) != GDI_ERROR) {
            typographic.ascent = std::max(typographic.ascent, glyph.gmptGlyphOrigin.y);
            typographic.descent = std::max(typographic.descent,
                static_cast<LONG>(glyph.gmBlackBoxY) - glyph.gmptGlyphOrigin.y);
        }
    }
    if (typographic.ascent + typographic.descent + typographic.gap
            < metrics.tmHeight + metrics.tmExternalLeading) {
        line = typographic;
    }
    return line;
}

/// Removes mnemonic markers from a caption while preserving escaped ampersands.
static std::wstring RemoveCaptionMnemonic(const std::wstring& caption) {
    std::wstring text;
    for (size_t index = 0; index < caption.size(); index++) {
        if (caption[index] != L'&') {
            text += caption[index];
        } else if (index + 1 < caption.size() && caption[index + 1] == L'&') {
            text += L'&';
            index++;
        }
    }
    return text;
}

/// Draws or measures descriptive text using the same word wrapping and current font's line height.
static int DrawWordWrappedText(HDC dc, const std::wstring& text, const RECT& bounds,
        UINT prefix = DT_NOPREFIX) {
    TEXTMETRICW metrics = {};
    if (!GetTextMetricsW(dc, &metrics)) {
        return 0;
    }
    UiTextLine layout = GetUiTextLine(dc, text);
    int lineHeight = std::max(1L, layout.ascent + layout.descent + layout.gap);
    bool measure = (prefix & DT_CALCRECT) != 0;
    int saved = SaveDC(dc);
    if (!measure) {
        IntersectClipRect(dc, bounds.left, bounds.top, bounds.right, bounds.bottom);
    }
    int maximumWidth = bounds.right - bounds.left;
    int y = bounds.top;
    size_t position = 0;
    std::wstring line;
    while (position < text.size() && (measure || y < bounds.bottom)) {
        if (text[position] == L'\r' || text[position] == L'\n') {
            if (!measure && !line.empty()) {
                RECT lineRect = {
                    bounds.left,
                    y + layout.ascent - metrics.tmAscent,
                    bounds.right,
                    y + layout.ascent + metrics.tmDescent
                };
                DrawTextW(dc, line.c_str(), -1, &lineRect, DT_LEFT | DT_TOP | DT_SINGLELINE | prefix);
            }
            line.clear();
            wchar_t newline = text[position++];
            if (position < text.size() && newline == L'\r' && text[position] == L'\n') {
                position++;
            }
            y += lineHeight;
            continue;
        }
        while (position < text.size()
                && IsUnicodeWhitespace(text[position])
                && text[position] != L'\r'
                && text[position] != L'\n') {
            position++;
        }
        size_t wordStart = position;
        while (position < text.size() && !IsUnicodeWhitespace(text[position])) {
            position++;
        }
        if (wordStart == position) {
            continue;
        }
        std::wstring word = text.substr(wordStart, position - wordStart);
        std::wstring candidate = line.empty() ? word : line + L" " + word;
        SIZE extent = {};
        std::wstring measured = prefix & DT_NOPREFIX ? candidate : RemoveCaptionMnemonic(candidate);
        GetTextExtentPoint32W(dc, measured.c_str(), static_cast<int>(measured.size()), &extent);
        if (!line.empty() && extent.cx > maximumWidth) {
            if (!measure) {
                RECT lineRect = {
                    bounds.left,
                    y + layout.ascent - metrics.tmAscent,
                    bounds.right,
                    y + layout.ascent + metrics.tmDescent
                };
                DrawTextW(dc, line.c_str(), -1, &lineRect, DT_LEFT | DT_TOP | DT_SINGLELINE | prefix);
            }
            y += lineHeight;
            line = word;
        } else {
            line = candidate;
        }
    }
    if (!line.empty() && (measure || y < bounds.bottom)) {
        if (!measure) {
            RECT lineRect = {
                bounds.left,
                y + layout.ascent - metrics.tmAscent,
                bounds.right,
                y + layout.ascent + metrics.tmDescent
            };
            DrawTextW(dc, line.c_str(), -1, &lineRect, DT_LEFT | DT_TOP | DT_SINGLELINE | prefix);
        }
        y += lineHeight;
    }
    RestoreDC(dc, saved);
    return y - bounds.top;
}

/// Paints owner-drawn product text using the control font, enabled-state color and parent background.
INT_PTR DrawWrappedTextItem(const DRAWITEMSTRUCT* item) {
    int savedState = SaveDC(item->hDC);
    DrawThemeParentBackground(item->hwndItem, item->hDC, nullptr);
    SetBkMode(item->hDC, TRANSPARENT);
    SetTextColor(item->hDC, GetSysColor(IsWindowEnabled(item->hwndItem) ? COLOR_WINDOWTEXT : COLOR_GRAYTEXT));
    HFONT font = reinterpret_cast<HFONT>(SendMessageW(item->hwndItem, WM_GETFONT, 0, 0));
    if (font != nullptr) {
        SelectObject(item->hDC, font);
    }
    std::wstring text = GetControlText(item->hwndItem);
    RECT textRect = item->rcItem;
    UINT prefix = DT_NOPREFIX;
    DrawWordWrappedText(item->hDC, text, textRect, prefix);
    RestoreDC(item->hDC, savedState);
    return TRUE;
}

/// Creates a nonactivating tooltip for a child control, destroying it if registration fails.
HWND CreateControlTooltip(HWND parent, HWND control, const wchar_t* text) {
    if (parent == nullptr || control == nullptr || text == nullptr) {
        return nullptr;
    }
    HWND tooltip = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW,
        nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT,
        CW_USEDEFAULT, CW_USEDEFAULT, parent, nullptr, app->instance, nullptr);
    if (tooltip == nullptr) {
        return nullptr;
    }
    TOOLINFOW information = {};
    information.cbSize = sizeof(information);
    information.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    information.hwnd = parent;
    information.uId = reinterpret_cast<UINT_PTR>(control);
    information.lpszText = const_cast<wchar_t*>(text);
    if (!SendMessageW(tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&information))) {
        DestroyWindow(tooltip);
        return nullptr;
    }
    return tooltip;
}

/// Returns a dialog child's window rectangle mapped to its parent's client coordinates.
static RECT InformationControlRect(HWND window, int id) {
    RECT rect = {};
    GetWindowRect(GetDlgItem(window, id), &rect);
    MapWindowPoints(HWND_DESKTOP, window, reinterpret_cast<POINT*>(&rect), 2);
    return rect;
}

/// Positions an information-window child without activation or Z-order changes, enforcing positive
/// dimensions.
void PlaceInformationControl(HWND window, int id, int x, int y, int width, int height) {
    HWND control = GetDlgItem(window, id);
    int controlWidth = std::max(1, width);
    int controlHeight = std::max(1, height);
    UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
    SetWindowPos(control, nullptr, x, y, controlWidth, controlHeight, flags);
}

/// Measures a label's wrapped height at the requested width using its actual font, or returns zero if a DC is
/// unavailable.
int InformationLabelHeight(HWND control, int width) {
    HDC dc = GetDC(control);
    if (dc == nullptr) {
        return 0;
    }
    std::wstring text = GetControlText(control);
    HFONT font = reinterpret_cast<HFONT>(SendMessageW(control, WM_GETFONT, 0, 0));
    HGDIOBJ oldFont = font == nullptr ? nullptr : SelectObject(dc, font);
    RECT bounds = { 0, 0, std::max(1, width), 0 };
    int height = DrawWordWrappedText(dc, text, bounds, DT_CALCRECT | DT_NOPREFIX);
    if (oldFont != nullptr) {
        SelectObject(dc, oldFont);
    }
    ReleaseDC(control, dc);
    return height;
}

/// Measures native dialog base units from the supplied interface font.
bool GetDialogFontBaseUnits(HFONT font, SIZE* units) {
    HDC dc = GetDC(nullptr);
    if (dc == nullptr) {
        return false;
    }
    HGDIOBJ previous = font == nullptr ? nullptr : SelectObject(dc, font);
    SIZE alphabet = {};
    TEXTMETRICW metrics = {};
    bool measured = GetTextExtentPoint32W(dc, L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz",
        52, &alphabet) && GetTextMetricsW(dc, &metrics);
    if (measured) {
        units->cx = (alphabet.cx / 26 + 1) / 2;
        units->cy = metrics.tmHeight;
    }
    if (previous != nullptr) {
        SelectObject(dc, previous);
    }
    ReleaseDC(nullptr, dc);
    return measured;
}

/// Converts current information-dialog font units to native pixel dimensions.
SIZE InformationDialogUnits(HFONT font, int x, int y) {
    SIZE units = {};
    if (!GetDialogFontBaseUnits(font, &units)) {
        return SIZE{};
    }
    return SIZE{ MulDiv(x, units.cx, 4), MulDiv(y, units.cy, 8) };
}

/// Skips a native dialog-template string or ordinal resource identifier.
static const WORD* SkipDialogTemplateString(const WORD* value) {
    if (*value == 0xFFFF) {
        return value + 2;
    }
    while (*value != 0) {
        value++;
    }
    return value + 1;
}

/// Scales a control's authored dimensions from its extended dialog resource using the current font.
static SIZE DialogResourceControlSize(int resourceId, int id, HFONT font) {
    HRSRC resource = FindResourceW(hInstance, MAKEINTRESOURCEW(resourceId), RT_DIALOG);
    HGLOBAL loaded = resource == nullptr ? nullptr : LoadResource(hInstance, resource);
    const WORD* definition = loaded == nullptr ? nullptr : static_cast<const WORD*>(LockResource(loaded));
    if (definition == nullptr || SizeofResource(hInstance, resource) < 26 || definition[1] != 0xFFFF) {
        return SIZE{};
    }
    WORD count = definition[8];
    const WORD* item = SkipDialogTemplateString(definition + 13);
    item = SkipDialogTemplateString(item);
    item = SkipDialogTemplateString(item);
    if ((definition[6] & DS_SETFONT) != 0) {
        item = SkipDialogTemplateString(item + 3);
    }
    for (WORD index = 0; index < count; index++) {
        item = reinterpret_cast<const WORD*>(reinterpret_cast<UINT_PTR>(item) + 3 & ~UINT_PTR{ 3 });
        int controlId = item[10] | item[11] << 16;
        if (controlId == id) {
            return InformationDialogUnits(font, static_cast<short>(item[8]), static_cast<short>(item[9]));
        }
        item = SkipDialogTemplateString(item + 12);
        item = SkipDialogTemplateString(item);
        WORD bytes = *item++;
        item = reinterpret_cast<const WORD*>(reinterpret_cast<const BYTE*>(item) + bytes);
    }
    return SIZE{};
}

/// Uses the template dimensions and widens the Close button for its current text when necessary.
SIZE InformationButtonSize(HWND window, HFONT font, int resourceId) {
    SIZE button = DialogResourceControlSize(resourceId, ID_INFO_CLOSE, font);
    SIZE ideal = {};
    HWND closeButton = GetDlgItem(window, ID_INFO_CLOSE);
    if (!SendMessageW(closeButton, BCM_GETIDEALSIZE, 0, reinterpret_cast<LPARAM>(&ideal))) {
        HDC dc = GetDC(closeButton);
        if (dc != nullptr) {
            HFONT controlFont = reinterpret_cast<HFONT>(SendMessageW(closeButton, WM_GETFONT, 0, 0));
            HGDIOBJ previous = controlFont == nullptr ? nullptr : SelectObject(dc, controlFont);
            std::wstring text = GetControlText(closeButton);
            RECT bounds = {};
            DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &bounds, DT_CALCRECT | DT_SINGLELINE);
            SIZE padding = InformationDialogUnits(font, 12, 0);
            ideal.cx = bounds.right + padding.cx + 2 * GetSystemMetrics(SM_CXEDGE);
            if (previous != nullptr) {
                SelectObject(dc, previous);
            }
            ReleaseDC(closeButton, dc);
        }
    }
    button.cx = std::max(button.cx, ideal.cx);
    return button;
}

/// Captures the form's screen position, using and translating its normal placement when minimized.
static void SaveFormPosition(HWND window, int* x, int* y) {
    if (window == nullptr) {
        return;
    }
    RECT rect{};
    if (IsIconic(window)) {
        WINDOWPLACEMENT placement{};
        placement.length = sizeof(placement);
        if (!GetWindowPlacement(window, &placement)) {
            return;
        }
        rect = placement.rcNormalPosition;
        const bool toolWindow = GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW;
        if (!toolWindow) {
            const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
            MONITORINFO information{};
            information.cbSize = sizeof(information);
            if (!GetMonitorInfoW(monitor, &information)) {
                return;
            }
            OffsetRect(&rect, information.rcWork.left - information.rcMonitor.left,
                information.rcWork.top - information.rcMonitor.top);
        }
    } else if (!GetWindowRect(window, &rect)) {
        return;
    }
    *x = rect.left;
    *y = rect.top;
}

/// Relocalizes all currently open information and recording-settings windows.
static void RefreshInformationWindows(AppLanguage language) {
    helpForm.RefreshLanguage();
    aboutForm.Refresh(language);
    SetInformationLanguage(language);
    UpdateFindWindows(helpForm.GetWindow(), aboutForm.GetWindow());
    if (recordingSettingsWindow && IsWindow(recordingSettingsWindow)) {
        RecordingWindowData* data =
            reinterpret_cast<RecordingWindowData*>(GetWindowLongPtrW(recordingSettingsWindow, DWLP_USER));
        if (data) {
            data->language = language;
            RefreshRecordingSettingsWindow(recordingSettingsWindow, *data);
        }
    }
}

/// Refreshes both information forms from the owning settings window's current language.
void RefreshInformationWindows(HWND owner) {
    const SettingsWindowData* data =
        reinterpret_cast<const SettingsWindowData*>(GetWindowLongPtrW(owner, GWLP_USERDATA));
    if (data != nullptr) {
        RefreshInformationWindows(data->language);
        InitializeInformationCommands(owner, helpForm.GetWindow(), aboutForm.GetWindow(), data->language);
    }
}

/// Restores and activates a valid window, temporarily attaching input queues when the foreground thread
/// differs.
static bool SetForegroundWindowEx(HWND window) {
    if (window == nullptr || !IsWindow(window)) {
        return false;
    }
    DWORD currentThread = GetCurrentThreadId();
    DWORD foregroundThread = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
    if (foregroundThread != 0 && foregroundThread != currentThread) {
        AttachThreadInput(currentThread, foregroundThread, TRUE);
    }
    ShowWindow(window, SW_SHOWNORMAL);
    BringWindowToTop(window);
    bool result = SetForegroundWindow(window) != FALSE;
    if (foregroundThread != 0 && foregroundThread != currentThread) {
        AttachThreadInput(currentThread, foregroundThread, FALSE);
    }
    return result;
}

/// Keeps a saved form position inside the nearest monitor's work area without changing default placement.
static void ClampFormPosition(int* x, int* y, int width, int height) {
    if (*x == CW_USEDEFAULT || *y == CW_USEDEFAULT) {
        return;
    }
    RECT desired = { *x, *y, *x + width, *y + height };
    HMONITOR monitor = MonitorFromRect(&desired, MONITOR_DEFAULTTONEAREST);
    MONITORINFO information = {};
    information.cbSize = sizeof(information);
    if (monitor == nullptr || !GetMonitorInfoW(monitor, &information)) {
        return;
    }
    int workLeft = static_cast<int>(information.rcWork.left);
    int workTop = static_cast<int>(information.rcWork.top);
    int workRight = static_cast<int>(information.rcWork.right);
    int workBottom = static_cast<int>(information.rcWork.bottom);
    *x = std::clamp(*x, workLeft, std::max(workLeft, workRight - width));
    *y = std::clamp(*y, workTop, std::max(workTop, workBottom - height));
}

/// Closes independent information and recording-settings windows before their settings storage is released.
static void CloseInformationWindows() {
    CloseInformationCommands();
    helpForm.Close();
    aboutForm.Close();
    if (recordingSettingsWindow != nullptr) {
        SendMessageW(recordingSettingsWindow, WM_CLOSE, 0, 0);
    }
}

/// Keeps independent information and recording-settings windows synchronized with the settings form's
/// topmost policy.
void UpdateInformationWindowsTopmost(HWND settingsWindow) {
    HWND position = HWND_NOTOPMOST;
    if ((GetWindowLongPtrW(settingsWindow, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0) {
        position = HWND_TOPMOST;
    }
    const HWND windows[]{
        helpForm.GetWindow(),
        aboutForm.GetWindow(),
        find.GetWindow(),
        recordingSettingsWindow
    };
    for (HWND window : windows) {
        if (window != nullptr) {
            SetWindowPos(window, position, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }
}

/// Reports whether a visible standalone form overlaps any visible animation surface.
static bool AnimationOverlapsControlWindow(HWND window) {
    if (!app || !IsWindowVisible(window) || IsIconic(window)) {
        return false;
    }
    RECT controlBounds{};
    if (!GetWindowRect(window, &controlBounds)) {
        return false;
    }
    for (const std::unique_ptr<RenderSurface>& surface : app->surfaces) {
        if (!surface->window || !IsWindowVisible(surface->window) || IsIconic(surface->window)) {
            continue;
        }
        RECT animationBounds{};
        RECT overlap{};
        if (GetWindowRect(surface->window, &animationBounds)
                && IntersectRect(&overlap, &controlBounds, &animationBounds)) {
            return true;
        }
    }
    return false;
}

/// Keeps only an animation-overlapped standalone form and its information windows topmost.
static void UpdateControlWindowTopmost(HWND window) {
    if (!app || !window || window != app->controlWindow) {
        return;
    }
    const bool required = AnimationOverlapsControlWindow(window);
    const bool topmost = (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    if (required == topmost) {
        return;
    }
    HWND position = HWND_NOTOPMOST;
    if (required) {
        position = HWND_TOPMOST;
    }
    SetWindowPos(window, position, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    UpdateInformationWindowsTopmost(window);
}

/// Obtains native CW_USEDEFAULT placement from an invisible overlapped window and moves the hidden dialog
/// there.
bool PositionInformationWindowByWindowsDefault(HWND window) {
    RECT bounds = {};
    if (!GetWindowRect(window, &bounds)) {
        return false;
    }
    HWND positionWindow = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPED, CW_USEDEFAULT, CW_USEDEFAULT,
        bounds.right - bounds.left, bounds.bottom - bounds.top, nullptr, nullptr, app->instance, nullptr);
    if (positionWindow == nullptr) {
        return false;
    }
    bool positioned = GetWindowRect(positionWindow, &bounds) != FALSE;
    DestroyWindow(positionWindow);
    if (!positioned) {
        return false;
    }
    return SetWindowPos(window, nullptr, bounds.left, bounds.top, 0, 0,
        SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE;
}

/// Creates or activates the independent Help or About form using the application's current preferences.
static void ShowInformationWindow(HWND owner, bool help, AppLanguage language) {
    const SettingsWindowData* settingsData =
        reinterpret_cast<const SettingsWindowData*>(GetWindowLongPtrW(owner, GWLP_USERDATA));
    if (settingsData == nullptr || settingsData->settings == nullptr) {
        return;
    }
    if (help) {
        helpForm.Show(owner);
    } else {
        aboutForm.Show(owner, app->instance, *settingsData->settings, aboutWindowState, language, false);
    }
    InitializeInformationCommands(owner, helpForm.GetWindow(), aboutForm.GetWindow(), language);
}

/// Enables the controls specific to TV recording.
static void UpdateRecordingSettingsControls(HWND window) {
    const bool enabled = SendDlgItemMessageW(window, ID_RECORD_TV, BM_GETCHECK, 0, 0) == BST_CHECKED;
    constexpr int controls[]{ ID_RECORD_SIZE, ID_RECORD_RATE, ID_RECORD_SIZE_LABEL, ID_RECORD_RATE_LABEL };
    for (int id : controls) {
        EnableSettingsControl(GetDlgItem(window, id), enabled);
    }
}

/// Adjusts a dropdown's pending position and size to the monitor work area before it becomes visible.
/// Removes its subclass when the native list window is destroyed.
static LRESULT CALLBACK ComboBoxDropDownSubclassProc(HWND window, UINT msg, WPARAM wParam, LPARAM lParam,
        UINT_PTR subclassId, DWORD_PTR referenceData) {
    if (msg == WM_WINDOWPOSCHANGING) {
        WINDOWPOS* position = reinterpret_cast<WINDOWPOS*>(lParam);
        HWND combo = reinterpret_cast<HWND>(referenceData);
        HMONITOR monitor = MonitorFromWindow(combo, MONITOR_DEFAULTTONEAREST);
        MONITORINFO information = {};
        information.cbSize = sizeof(information);
        RECT current = {};
        RECT comboRect = {};
        if (position != nullptr
                && GetMonitorInfoW(monitor, &information)
                && GetWindowRect(window, &current)
                && GetWindowRect(combo, &comboRect)) {
            LONG workWidth = information.rcWork.right - information.rcWork.left;
            if (workWidth > 0) {
                LONG currentWidth = position->flags & SWP_NOSIZE
                    ? current.right - current.left
                    : position->cx;
                LONG minimumWidth = std::max(1L, comboRect.right - comboRect.left);
                LONG width = std::max(minimumWidth, std::min(currentWidth, workWidth));
                LONG left = position->flags & SWP_NOMOVE ? current.left : position->x;
                LONG maximumLeft = information.rcWork.right - width;
                LONG minimumLeft = std::min(information.rcWork.left, maximumLeft);
                LONG fittedLeft = std::clamp(left, minimumLeft, maximumLeft);
                if (width != currentWidth) {
                    position->cx = width;
                    if (position->flags & SWP_NOSIZE) {
                        position->cy = current.bottom - current.top;
                    }
                    position->flags &= ~SWP_NOSIZE;
                }
                if (fittedLeft != left) {
                    position->x = fittedLeft;
                    if (position->flags & SWP_NOMOVE) {
                        position->y = current.top;
                    }
                    position->flags &= ~SWP_NOMOVE;
                }
            }
        }
    } else if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(window, ComboBoxDropDownSubclassProc, subclassId);
    }
    return DefSubclassProc(window, msg, wParam, lParam);
}

/// Measures current items in the dropdown font immediately before opening, adding borders, padding, and
/// scrollbar space. Limits the list to 13 visible items and keeps it at least as wide as its combo within
/// the monitor work area.
void UpdateComboBoxDropDownSize(HWND combo) {
    if (combo == nullptr) {
        return;
    }
    SendMessageW(GetSettingsComboBox(combo), CB_SETMINVISIBLE, COMBO_BOX_MAX_VISIBLE_ITEMS, 0);
    COMBOBOXINFO information = {};
    information.cbSize = sizeof(information);
    HWND list = combo;
    if (GetComboBoxInfo(GetSettingsComboBox(combo), &information) && information.hwndList != nullptr) {
        list = information.hwndList;
        SetWindowSubclass(information.hwndList, ComboBoxDropDownSubclassProc, COMBO_BOX_DROPDOWN_SUBCLASS_ID,
            reinterpret_cast<DWORD_PTR>(combo));
    }
    HDC dc = GetDC(list);
    if (dc == nullptr) {
        return;
    }
    HFONT font = reinterpret_cast<HFONT>(SendMessageW(list, WM_GETFONT, 0, 0));
    if (font == nullptr) {
        font = reinterpret_cast<HFONT>(SendMessageW(combo, WM_GETFONT, 0, 0));
    }
    if (font == nullptr) {
        ReleaseDC(list, dc);
        return;
    }
    HGDIOBJ previousFont = SelectObject(dc, font);
    LONG maximumWidth = 0;
    int count = static_cast<int>(SendMessageW(combo, CB_GETCOUNT, 0, 0));
    for (int index = 0; index < count; index++) {
        int length = static_cast<int>(SendMessageW(combo, CB_GETLBTEXTLEN, index, 0));
        if (length <= 0) {
            continue;
        }
        std::wstring text(length + 1, L'\0');
        if (SendMessageW(combo, CB_GETLBTEXT, index, reinterpret_cast<LPARAM>(text.data())) == CB_ERR) {
            continue;
        }
        SIZE size = {};
        if (GetTextExtentPoint32W(dc, text.c_str(), length, &size)) {
            ABC spacing = {};
            wchar_t lastCharacter = text[length - 1];
            if (GetCharABCWidthsW(dc, lastCharacter, lastCharacter, &spacing)) {
                size.cx += std::max(0, -spacing.abcC);
            }
            maximumWidth = std::max(maximumWidth, size.cx);
        }
    }
    SelectObject(dc, previousFont);
    ReleaseDC(list, dc);
    LONG width = maximumWidth + 2 * GetSystemMetrics(SM_CXEDGE);
    DWORD listStyle = WS_BORDER;
    DWORD listExtendedStyle = 0;
    if (information.hwndList != nullptr) {
        listStyle = static_cast<DWORD>(GetWindowLongPtrW(information.hwndList, GWL_STYLE));
        listExtendedStyle = static_cast<DWORD>(GetWindowLongPtrW(information.hwndList, GWL_EXSTYLE));
    }
    RECT listRect = { 0, 0, width, 1 };
    if (AdjustWindowRectEx(&listRect, listStyle, FALSE, listExtendedStyle)) {
        width = listRect.right - listRect.left;
    } else {
        width += 2 * GetSystemMetrics(SM_CXBORDER);
    }
    width += GetSystemMetrics(SM_CXVSCROLL);
    RECT rect = {};
    if (GetWindowRect(combo, &rect)) {
        width = std::max(width, rect.right - rect.left);
    }
    SendMessageW(combo, CB_SETDROPPEDWIDTH, width, 0);
}

/// Converts dialog units using the supplied font metrics rather than fixed pixel assumptions.
SIZE DialogUnits(HFONT font, int x, int y) {
    HDC dc = GetDC(nullptr);
    SIZE extent = SIZE{};
    TEXTMETRICW metrics = TEXTMETRICW{};
    if (!dc) {
        return SIZE{ x, y };
    }
    HGDIOBJ old = SelectObject(dc, font);
    GetTextExtentPoint32W(dc, L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz", 52, &extent);
    GetTextMetricsW(dc, &metrics);
    SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    int baseX = (extent.cx / 26 + 1) / 2;
    return SIZE{ MulDiv(x, baseX, 4), MulDiv(y, metrics.tmHeight, 8) };
}

/// Copies control text into a null-terminated process-heap buffer owned by the caller.
wchar_t* CopyControlText(HWND control) {
    int length = GetWindowTextLengthW(control);
    wchar_t* text = static_cast<wchar_t*>(HeapAlloc(GetProcessHeap(), 0,
        (static_cast<SIZE_T>(length) + 1) * sizeof(wchar_t)));
    if (text) {
        GetWindowTextW(control, text, length + 1);
    }
    return text;
}

/// Expands a native button only as needed for its current localized text and native padding.
SIZE PreferredButtonSize(HWND button, const SIZE& minimum) {
    SIZE size = SIZE{};
    if (!SendMessageW(button, BCM_GETIDEALSIZE, 0, reinterpret_cast<LPARAM>(&size))) {
        wchar_t* text = CopyControlText(button);
        HDC dc = GetDC(button);
        if (text && dc) {
            HFONT font = reinterpret_cast<HFONT>(SendMessageW(button, WM_GETFONT, 0, 0));
            HGDIOBJ previous = font ? SelectObject(dc, font) : nullptr;
            RECT bounds = RECT{};
            DrawTextW(dc, text, -1, &bounds, DT_CALCRECT | DT_SINGLELINE);
            SIZE padding = DialogUnits(font, 12, 0);
            size.cx = bounds.right + padding.cx + 2 * GetSystemMetrics(SM_CXEDGE);
            size.cy = bounds.bottom + 2 * GetSystemMetrics(SM_CYEDGE);
            if (previous) {
                SelectObject(dc, previous);
            }
        }
        if (dc) {
            ReleaseDC(button, dc);
        }
        if (text) {
            HeapFree(GetProcessHeap(), 0, text);
        }
    }
    if (size.cx < minimum.cx) {
        size.cx = minimum.cx;
    }
    if (size.cy < minimum.cy) {
        size.cy = minimum.cy;
    }
    return size;
}

/// Uses reference row spacing, native font metrics and 8-DLU margins independently of the owner form.
static SIZE LayoutRecordingSettings(HWND window) {
    const RecordingWindowData* recordingData =
        reinterpret_cast<const RecordingWindowData*>(GetWindowLongPtrW(window, DWLP_USER));
    HFONT font = recordingData == nullptr ? nullptr : recordingData->font;
    const SIZE margins = DialogUnits(font, 8, 8);
    const int margin = margins.cx;
    const int top = margins.cy;
    const SIZE spacing = DialogUnits(font, 2, 5);
    int radioHeight = 21;
    for (int id : { ID_RECORD_VIEWPORT, ID_RECORD_TV }) {
        SIZE preferred{};
        SendDlgItemMessageW(window, id, BCM_GETIDEALSIZE, 0, reinterpret_cast<LPARAM>(&preferred));
        radioHeight = std::max(radioHeight, static_cast<int>(preferred.cy));
    }
    constexpr int radioStep = 20;
    const int rowGap = std::max(9L, spacing.cy);
    const SIZE acceptMinimum = DialogResourceControlSize(IDD_RECORDING_SETTINGS, IDOK, font);
    const SIZE cancelMinimum = DialogResourceControlSize(IDD_RECORDING_SETTINGS, IDCANCEL, font);
    const SIZE accept = PreferredButtonSize(GetDlgItem(window, IDOK), acceptMinimum);
    const SIZE cancel = PreferredButtonSize(GetDlgItem(window, IDCANCEL), cancelMinimum);
    const int buttonWidth = std::max(accept.cx, cancel.cx);
    const int buttonGap = DialogUnits(font, 6, 0).cx;
    const int labelGap = std::max(4L, spacing.cx);
    const int bottomMargin = margins.cy;
    const SIZE comboGeometry = DialogUnits(font, RECORDING_COMBO_WIDTH_DLU, 90);
    const int comboWidth = comboGeometry.cx;
    const int width = DialogUnits(font, 249, 0).cx;
    const int comboLeft = width - margin - comboWidth;
    const int labelLeft = margin + DialogUnits(font, 9, 0).cx;
    const int textWidth = width - 2 * margin;
    const int televisionTop = std::max(top + radioStep + 4,
        top + radioHeight + static_cast<int>(DialogUnits(font, 0, 1).cy));
    SetWindowPos(GetDlgItem(window, ID_RECORD_VIEWPORT), nullptr, margin, top, textWidth, radioHeight,
        SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(GetDlgItem(window, ID_RECORD_TV), nullptr, margin, televisionTop, textWidth, radioHeight,
        SWP_NOZORDER | SWP_NOACTIVATE);
    const int firstComboTop = televisionTop + radioHeight + rowGap;
    SetWindowPos(GetDlgItem(window, ID_RECORD_SIZE), nullptr, comboLeft, firstComboTop, comboWidth,
        comboGeometry.cy, SWP_NOZORDER | SWP_NOACTIVATE);
    RECT comboBounds{};
    GetWindowRect(GetDlgItem(window, ID_RECORD_SIZE), &comboBounds);
    const int comboHeight = comboBounds.bottom - comboBounds.top;
    const int secondComboTop = firstComboTop + comboHeight + rowGap;
    SetWindowPos(GetDlgItem(window, ID_RECORD_RATE), nullptr, comboLeft, secondComboTop, comboWidth,
        comboGeometry.cy, SWP_NOZORDER | SWP_NOACTIVATE);
    const int labelHeight = std::max(22L, DialogUnits(font, 0, 8).cy);
    const int labelWidth = comboLeft - labelLeft - labelGap;
    SetWindowPos(GetDlgItem(window, ID_RECORD_SIZE_LABEL), nullptr, labelLeft, firstComboTop, labelWidth,
        labelHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(GetDlgItem(window, ID_RECORD_RATE_LABEL), nullptr, labelLeft, secondComboTop, labelWidth,
        labelHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    const int noteTop = secondComboTop + comboHeight + rowGap;
    const int noteHeight = DialogUnits(font, 0, 8).cy;
    SetWindowPos(GetDlgItem(window, ID_RECORD_NOTE), nullptr, margin, noteTop, textWidth, noteHeight,
        SWP_NOZORDER | SWP_NOACTIVATE);
    const int buttonsTop = noteTop + noteHeight + rowGap;
    const int cancelLeft = width - margin - buttonWidth;
    SetWindowPos(GetDlgItem(window, IDOK), nullptr, cancelLeft - buttonGap - buttonWidth, buttonsTop,
        buttonWidth, acceptMinimum.cy, SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(GetDlgItem(window, IDCANCEL), nullptr, cancelLeft, buttonsTop, buttonWidth,
        cancelMinimum.cy, SWP_NOZORDER | SWP_NOACTIVATE);
    AlignSettingsLabel(GetDlgItem(window, ID_RECORD_SIZE_LABEL), GetDlgItem(window, ID_RECORD_SIZE));
    AlignSettingsLabel(GetDlgItem(window, ID_RECORD_RATE_LABEL), GetDlgItem(window, ID_RECORD_RATE));
    AlignSettingsButton(GetDlgItem(window, IDCANCEL), GetDlgItem(window, IDOK));
    UpdateComboBoxDropDownSize(GetDlgItem(window, ID_RECORD_SIZE));
    UpdateComboBoxDropDownSize(GetDlgItem(window, ID_RECORD_RATE));
    const RECT acceptBounds = InformationControlRect(window, IDOK);
    const RECT cancelBounds = InformationControlRect(window, IDCANCEL);
    const SIZE size{ width, std::max(acceptBounds.bottom, cancelBounds.bottom) + bottomMargin };
    return size;
}

/// Fits virtual content into the monitor work area and returns the required native scroll-bar styles.
static DWORD FitSettingsContent(HWND window, HWND contentWindow, const SIZE& contentSize) {
    RECT client{};
    RECT outer{};
    GetClientRect(window, &client);
    GetWindowRect(window, &outer);
    int frameWidth = outer.right - outer.left - client.right;
    int frameHeight = outer.bottom - outer.top - client.bottom;
    if (window == contentWindow) {
        const LONG_PTR windowStyle = GetWindowLongPtrW(window, GWL_STYLE);
        if (windowStyle & WS_VSCROLL) {
            frameWidth -= GetSystemMetrics(SM_CXVSCROLL);
        }
        if (windowStyle & WS_HSCROLL) {
            frameHeight -= GetSystemMetrics(SM_CYHSCROLL);
        }
    }
    MONITORINFO monitor{ sizeof(monitor) };
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
    const int workWidth = monitor.rcWork.right - monitor.rcWork.left;
    const int workHeight = monitor.rcWork.bottom - monitor.rcWork.top;
    const int desiredWidth = contentSize.cx + frameWidth;
    const int desiredHeight = contentSize.cy + frameHeight;
    const int verticalWidth = GetSystemMetrics(SM_CXVSCROLL);
    const int horizontalHeight = GetSystemMetrics(SM_CYHSCROLL);
    bool horizontal = desiredWidth > workWidth;
    bool vertical = desiredHeight > workHeight;
    int width = 0;
    int height = 0;
    for (int pass = 0; pass < 2; ++pass) {
        width = std::min(workWidth, desiredWidth + (vertical ? verticalWidth : 0));
        height = std::min(workHeight, desiredHeight + (horizontal ? horizontalHeight : 0));
        horizontal = width - (vertical ? verticalWidth : 0) < desiredWidth;
        vertical = height - (horizontal ? horizontalHeight : 0) < desiredHeight;
    }
    width = std::min(workWidth, desiredWidth + (vertical ? verticalWidth : 0));
    height = std::min(workHeight, desiredHeight + (horizontal ? horizontalHeight : 0));
    const DWORD scrollStyle = (horizontal ? WS_HSCROLL : 0) | (vertical ? WS_VSCROLL : 0);
    const LONG_PTR previousStyle = GetWindowLongPtrW(contentWindow, GWL_STYLE);
    const LONG_PTR style = previousStyle & ~(WS_HSCROLL | WS_VSCROLL) | scrollStyle;
    if (style != previousStyle) {
        SetWindowLongPtrW(contentWindow, GWL_STYLE, style);
        SetWindowPos(contentWindow, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    const int x = std::clamp(static_cast<int>(outer.left), static_cast<int>(monitor.rcWork.left),
        static_cast<int>(monitor.rcWork.right) - width);
    const int y = std::clamp(static_cast<int>(outer.top), static_cast<int>(monitor.rcWork.top),
        static_cast<int>(monitor.rcWork.bottom) - height);
    SetWindowPos(window, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    return scrollStyle;
}

/// Fits recording settings to the work area while preserving scroll position and control geometry.
static void FitRecordingSettingsWindow(HWND window, RecordingWindowData& data) {
    SCROLLINFO horizontal{};
    horizontal.cbSize = sizeof(horizontal);
    horizontal.fMask = SIF_POS;
    GetScrollInfo(window, SB_HORZ, &horizontal);
    SCROLLINFO vertical{};
    vertical.cbSize = sizeof(vertical);
    vertical.fMask = SIF_POS;
    GetScrollInfo(window, SB_VERT, &vertical);
    data.updatingLayout = true;
    data.contentSize = LayoutRecordingSettings(window);
    FitSettingsContent(window, window, data.contentSize);
    UpdateSettingsScrollBars(window, data.contentSize.cx, data.contentSize.cy, true);
    SetSettingsScrollPosition(window, SB_HORZ, horizontal.nPos);
    SetSettingsScrollPosition(window, SB_VERT, vertical.nPos);
    EnsureSettingsControlVisible(window, GetFocus());
    data.updatingLayout = false;
}

/// Recreates the shared system font and recalculates dialog geometry after metric, theme or DPI changes.
static void RefreshRecordingSettingsFont(HWND window, RecordingWindowData& data) {
    programIcons.Apply(window);
    const HFONT previous = data.font;
    data.font = CreateSystemDialogFont(window);
    if (data.font) {
        SendMessageW(window, WM_SETFONT, reinterpret_cast<WPARAM>(data.font), FALSE);
        EnumChildWindows(window, ApplySystemDialogFont, reinterpret_cast<LPARAM>(data.font));
        if (previous) {
            DeleteObject(previous);
        }
    } else {
        data.font = previous;
    }
    FitRecordingSettingsWindow(window, data);
}

/// Refreshes localized recording captions and fits the buttons without altering unconfirmed choices.
static void RefreshRecordingSettingsWindow(HWND window, RecordingWindowData& data) {
    programIcons.Apply(window);
    const AppLanguage stringsLanguage = data.language;
    const AppLanguage commonLanguage = data.language;
    SetWindowTextW(window,
        GetLocalizedText(stringsLanguage, TXT_RECORDING_SETTINGS_TITLE));
    SetDlgItemTextW(window, ID_RECORD_VIEWPORT,
        GetLocalizedText(stringsLanguage, TXT_RECORDING_SETTINGS_VIEWPORT));
    SetDlgItemTextW(window, ID_RECORD_TV,
        GetLocalizedText(stringsLanguage, TXT_RECORDING_SETTINGS_TELEVISION));
    SetDlgItemTextW(window, ID_RECORD_SIZE_LABEL,
        GetLocalizedText(stringsLanguage, TXT_RECORDING_SETTINGS_RESOLUTION));
    SetDlgItemTextW(window, ID_RECORD_RATE_LABEL,
        GetLocalizedText(stringsLanguage, TXT_RECORDING_SETTINGS_FRAME_RATE));
    SetDlgItemTextW(window, ID_RECORD_NOTE,
        GetLocalizedText(stringsLanguage, TXT_RECORDING_SETTINGS_NOTE));
    SetDlgItemTextW(window, IDOK,
        GetLocalizedText(commonLanguage, TXT_OK));
    SetDlgItemTextW(window, IDCANCEL,
        GetLocalizedText(commonLanguage, TXT_CANCEL));
    FitRecordingSettingsWindow(window, data);
}

/// Restores saved recording-window coordinates or centers its first opening, using shared work-area clamping.
static void RestoreRecordingSettingsPosition(HWND window, const RecordingWindowData& data) {
    RECT dialogBounds{};
    if (!GetWindowRect(window, &dialogBounds)) {
        return;
    }
    const int width = dialogBounds.right - dialogBounds.left;
    const int height = dialogBounds.bottom - dialogBounds.top;
    int left = data.settings->recordingSettingsX;
    int top = data.settings->recordingSettingsY;
    if (left == std::numeric_limits<int>::min() || top == std::numeric_limits<int>::min()) {
        RECT ownerBounds{};
        if (!GetWindowRect(data.owner, &ownerBounds)) {
            return;
        }
        left = ownerBounds.left + (ownerBounds.right - ownerBounds.left - width) / 2;
        top = ownerBounds.top + (ownerBounds.bottom - ownerBounds.top - height) / 2;
    }
    ClampFormPosition(&left, &top, width, height);
    SetWindowPos(window, nullptr, left, top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

/// Remembers an initialized recording window without committing unconfirmed output choices.
static void SaveRecordingSettingsPosition(HWND window, const RecordingWindowData* data) {
    if (!data || !data->initialized || !data->settings) {
        return;
    }
    SaveFormPosition(window, &data->settings->recordingSettingsX, &data->settings->recordingSettingsY);
    data->settings->SaveWindowPositions();
}

/// Initializes localized captions, TV presets and the currently saved recording choices.
static void InitializeRecordingSettings(HWND window, RecordingWindowData& data) {
    SendMessageW(window, DM_SETDEFID, IDOK, 0);
    CheckRadioButton(window, ID_RECORD_VIEWPORT, ID_RECORD_TV,
        data.settings->recording.television ? ID_RECORD_TV : ID_RECORD_VIEWPORT);
    for (unsigned index = 0; index < 3; index++) {
        SendDlgItemMessageW(window, ID_RECORD_SIZE, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(RecordingResolutionText(index)));
    }
    for (unsigned index = 0; index < 4; index++) {
        SendDlgItemMessageW(window, ID_RECORD_RATE, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(RecordingRateText(index)));
    }
    SendDlgItemMessageW(window, ID_RECORD_SIZE, CB_SETCURSEL, data.settings->recording.resolution, 0);
    SendDlgItemMessageW(window, ID_RECORD_RATE, CB_SETCURSEL, data.settings->recording.rate, 0);
    UpdateRecordingSettingsControls(window);
    RefreshRecordingSettingsWindow(window, data);
    RefreshRecordingSettingsFont(window, data);
    RestoreRecordingSettingsPosition(window, data);
    FitRecordingSettingsWindow(window, data);
    InstallSettingsTabNavigation(window);
}

/// Saves confirmed output choices without altering an active recording session.
static void SaveRecordingSettings(HWND window, RecordingWindowData& data) {
    RecordingOptions selected;
    selected.television = SendDlgItemMessageW(window, ID_RECORD_TV, BM_GETCHECK, 0, 0) == BST_CHECKED;
    selected.resolution =
        std::clamp(int(SendDlgItemMessageW(window, ID_RECORD_SIZE, CB_GETCURSEL, 0, 0)), 0, 2);
    selected.rate = std::clamp(int(SendDlgItemMessageW(window, ID_RECORD_RATE, CB_GETCURSEL, 0, 0)), 0, 3);
    data.settings->recording = selected;
    data.settings->Save();
}

/// Uses native modeless dialog keyboard handling and owns recording-settings window resources.
static INT_PTR CALLBACK RecordingSettingsProc(HWND window, UINT msg, WPARAM wParam, LPARAM lParam) {
    RecordingWindowData* data = reinterpret_cast<RecordingWindowData*>(GetWindowLongPtrW(window, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        data = reinterpret_cast<RecordingWindowData*>(lParam);
        SetWindowLongPtrW(window, DWLP_USER, lParam);
        if (data) {
            InitializeRecordingSettings(window, *data);
        }
        return TRUE;
    }
    switch (msg) {
        case WM_SIZE:
            if (data && !data->updatingLayout && wParam != SIZE_MINIMIZED) {
                UpdateSettingsScrollBars(window, data->contentSize.cx, data->contentSize.cy, false);
            }
            return TRUE;
        case WM_HSCROLL:
            if (lParam == 0 && ScrollSettingsWindow(window, SB_HORZ, LOWORD(wParam))) {
                return TRUE;
            }
            break;
        case WM_VSCROLL:
            if (lParam == 0 && ScrollSettingsWindow(window, SB_VERT, LOWORD(wParam))) {
                return TRUE;
            }
            break;
        case WM_MOUSEWHEEL:
            if (ScrollSettingsWheel(window, wParam)) {
                return TRUE;
            }
            break;
        case ENSURE_SETTINGS_CONTROL_VISIBLE:
            EnsureSettingsControlVisible(window, reinterpret_cast<HWND>(wParam));
            return TRUE;
        case WM_HELP:
            if (data) {
                SendMessageW(data->owner, WM_COMMAND, ID_HELP, 0);
            }
            return TRUE;
        case WM_COMMAND:
            if (!data) {
                break;
            }
            if (HIWORD(wParam) == CBN_DROPDOWN
                    && (LOWORD(wParam) == ID_RECORD_SIZE || LOWORD(wParam) == ID_RECORD_RATE)) {
                UpdateComboBoxDropDownSize(reinterpret_cast<HWND>(lParam));
                return TRUE;
            }
            switch (LOWORD(wParam)) {
                case ID_RECORD_VIEWPORT:
                case ID_RECORD_TV:
                    UpdateRecordingSettingsControls(window);
                    return TRUE;
                case IDOK:
                    SaveRecordingSettings(window, *data);
                    DestroyWindow(window);
                    return TRUE;
                case IDCANCEL:
                    DestroyWindow(window);
                    return TRUE;
            }
            break;
        case WM_CLOSE:
            DestroyWindow(window);
            return TRUE;
        case WM_SYSCOMMAND:
            if ((wParam & 0xFFF0) == SC_SCREENSAVE && ShouldInhibitScreenSaver()) {
                return TRUE;
            }
            if ((wParam & 0xFFF0) == SC_MINIMIZE) {
                SaveRecordingSettingsPosition(window, data);
            }
            break;
        case WM_EXITSIZEMOVE:
            if (data) {
                FitRecordingSettingsWindow(window, *data);
            }
            SaveRecordingSettingsPosition(window, data);
            return TRUE;
        case WM_DPICHANGED:
            if (data) {
                const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
                SetWindowPos(window, nullptr, suggested->left, suggested->top,
                    suggested->right - suggested->left, suggested->bottom - suggested->top,
                    SWP_NOZORDER | SWP_NOACTIVATE);
                RefreshRecordingSettingsFont(window, *data);
            }
            return TRUE;
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED:
        case WM_DISPLAYCHANGE:
            if (data) {
                RefreshRecordingSettingsFont(window, *data);
            }
            break;
        case WM_DESTROY:
            SaveRecordingSettingsPosition(window, data);
            break;
        case WM_NCDESTROY:
            if (window == recordingSettingsWindow) {
                recordingSettingsWindow = nullptr;
            }
            if (data) {
                if (data->font) {
                    DeleteObject(data->font);
                    data->font = nullptr;
                }
                SetWindowLongPtrW(window, DWLP_USER, 0);
                if (data->initialized) {
                    delete data;
                }
            }
            break;
    }
    return FALSE;
}

/// Creates or restores independent modeless recording settings, matching Help and About activation and
/// topmost policy.
static void ShowRecordingSettings(HWND owner, SettingsWindowData& settingsData) {
    if (recordingSettingsWindow && IsWindow(recordingSettingsWindow)) {
        SetForegroundWindowEx(recordingSettingsWindow);
        return;
    }
    if (!settingsData.settings) {
        return;
    }
    std::unique_ptr<RecordingWindowData> data = std::make_unique<RecordingWindowData>();
    data->settings = settingsData.settings;
    data->owner = owner;
    data->language = settingsData.language;
    DLGTEMPLATE* definition = LoadSystemDialogTemplate(app->instance, IDD_RECORDING_SETTINGS, nullptr);
    if (definition == nullptr) {
        return;
    }
    recordingSettingsWindow = CreateDialogIndirectParamW(app->instance, definition, nullptr,
        RecordingSettingsProc, reinterpret_cast<LPARAM>(data.get()));
    HeapFree(GetProcessHeap(), 0, definition);
    if (!recordingSettingsWindow) {
        return;
    }
    data->initialized = true;
    data.release();
    UpdateInformationWindowsTopmost(owner);
    ShowWindow(recordingSettingsWindow, SW_SHOW);
    SetForegroundWindowEx(recordingSettingsWindow);
}

/// Stops and destroys every full-monitor surface created by settings preview.
static void DestroySettingsPreviewSurfaces(Application& application) {
    StopAllRenderSurfaces(application);
    for (std::unique_ptr<RenderSurface>& surface : application.surfaces) {
        if (surface->window) {
            DestroyWindow(surface->window);
        }
    }
    application.surfaces.clear();
}

/// Ends settings preview and returns the process to standalone UI mode.
static void StopSettingsPreview(HWND settingsWindow, SettingsWindowData& data) {
    if (!data.previewActive || !app) {
        return;
    }
    DestroySettingsPreviewSurfaces(*app);
    app->mode = RunMode::Application;
    data.previewActive = false;
    SetWindowPos(settingsWindow, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    UpdateInformationWindowsTopmost(settingsWindow);
}

/// Starts an independent preview surface on every available monitor.
static bool StartSettingsPreview(HWND settingsWindow, SettingsWindowData& data) {
    if (!app || data.previewActive) {
        return data.previewActive;
    }
    DestroySettingsPreviewSurfaces(*app);
    app->mode = RunMode::SettingsPreview;
    SyncRuntimeSettings(*app);
    bool created = true;
    const std::vector<DisplayMonitor> monitors = AvailableMonitors();
    if (monitors.empty()) {
        const RECT bounds{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
        created = AddRenderSurface(*app, bounds, nullptr, 0);
    } else {
        for (std::size_t index = 0; index < monitors.size(); index++) {
            if (!AddRenderSurface(*app, monitors[index].rect, nullptr,
                static_cast<unsigned>(index + 1), monitors[index].device)) {
                created = false;
                break;
            }
        }
    }
    if (!created || app->surfaces.empty()) {
        DestroySettingsPreviewSurfaces(*app);
        app->mode = RunMode::Application;
        MessageBoxW(settingsWindow, GetLocalizedText(data.language, TXT_RENDERER_FAILED), PRODUCT_NAME,
            MB_OK | MB_ICONERROR);
        return false;
    }
    data.previewActive = true;
    SetWindowPos(settingsWindow, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    UpdateInformationWindowsTopmost(settingsWindow);
    SetForegroundWindow(settingsWindow);
    return true;
}

/// Attaches position-only persistence to the EXE or SCR settings window.
static bool AttachSettingsWindowState(HWND window, bool applicationMode) {
    settingsWindowState.SetDetectionOptions(WindowDetectionOptions::NoDetection);
    settingsWindowState.SetDisableSaveSize(true);
    settingsWindowState.SetDisableSaveWindowState(true);
    settingsWindowState.SetUseWindowsDefaultSize(false);
    return settingsWindowState.Attach(window,
        applicationMode ? "ApplicationSettings" : "ScreenSaverSettings");
}

/// Restores original preferences while preserving remembered window positions and selected monitor rows.
static void RestoreOriginalSettings(SettingsWindowData& data) {
    data.original.selectedAnimationMonitors = data.settings->selectedAnimationMonitors;
    data.original.allAnimationMonitorsSelected = data.settings->allAnimationMonitorsSelected;
    data.original.helpWindowState = data.settings->helpWindowState;
    data.original.aboutWindowState = data.settings->aboutWindowState;
    data.original.recordingSettingsX = data.settings->recordingSettingsX;
    data.original.recordingSettingsY = data.settings->recordingSettingsY;
    *data.settings = data.original;
}

/// Tests whether a message belongs to a window or one of its descendants.
static bool MessageTargetsWindow(const MSG& msg, HWND window) {
    return window && (msg.hwnd == window || IsChild(window, msg.hwnd));
}

/// Forwards a panel notification and preserves its dialog message result.
static INT_PTR ForwardSettingsPanelNotification(HWND window, UINT msg, WPARAM wParam, LPARAM lParam) {
    const LRESULT result = SendMessageW(GetParent(window), msg, wParam, lParam);
    SetWindowLongPtrW(window, DWLP_MSGRESULT, result);
    return TRUE;
}

/// Forwards panel notifications to the settings window and updates the panel's native scroll bars.
static INT_PTR CALLBACK SettingsPanelProc(HWND window, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsWindowData* data =
        reinterpret_cast<SettingsWindowData*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (msg == WM_INITDIALOG) {
        SetWindowLongPtrW(window, GWLP_USERDATA, lParam);
        return FALSE;
    }
    switch (msg) {
        case WM_COMMAND:
        case WM_HSCROLL:
        case WM_VSCROLL:
        case WM_MOUSEWHEEL:
        case ENSURE_SETTINGS_CONTROL_VISIBLE:
            SendMessageW(GetParent(window), msg, wParam, lParam);
            return TRUE;
        case WM_NOTIFY:
        case DM_GETDEFID:
            return ForwardSettingsPanelNotification(window, msg, wParam, lParam);
        case WM_SIZE:
            if (data) {
                UpdateSettingsScrollBars(window, data->contentWidth, data->contentHeight, false);
            }
            return TRUE;
    }
    return FALSE;
}

/// Initializes the resource monitor list with native columns and the selected invocation mode.
static void InitializeSettingsMonitorList(HWND monitorList, const SettingsWindowData& data) {
    ListView_SetExtendedListViewStyle(monitorList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES
        | LVS_EX_DOUBLEBUFFER | (data.appMode ? LVS_EX_CHECKBOXES : 0U));
    LVCOLUMNW column{};
    column.mask = LVCF_TEXT | LVCF_SUBITEM;
    column.pszText = const_cast<LPWSTR>(L"");
    for (int index = 0; index < MONITOR_COLUMN_COUNT; index++) {
        column.iSubItem = index;
        ListView_InsertColumn(monitorList, index, &column);
    }
    SetWindowSubclass(monitorList, MonitorListSubclassProc, ID_MONITOR_LIST, 0);
}

/// Attaches mixed-value feedback to sliders, radio buttons and per-monitor action buttons only.
static bool AttachMixedSettingsControls(HWND window) {
    std::vector<int> ids{ ID_ALL_ANIMATIONS, ID_NO_ANIMATIONS };
    for (const AnimationSliderControl& control : ANIMATION_SLIDERS) {
        ids.push_back(control.id);
    }
    for (const int id : ANIMATION_RADIO_IDS) {
        ids.push_back(id);
    }
    for (const int id : ids) {
        if (!MixedControls::Attach(GetDlgItem(window, id))) {
            return false;
        }
    }
    return true;
}

/// Creates the resource panel; Windows maps every control from DLU using the current dialog font.
static LRESULT CreateSettingsControls(HWND window, SettingsWindowData& data) {
    if (data.appMode) {
        if (!SetPropW(window, INSTANCE_WINDOW_PROPERTY, window)) {
            return -1;
        }
        app->status = GetDlgItem(window, ID_STATUS);
        if (!app->status) {
            return -1;
        }
    }
    const int panelId = data.appMode ? IDD_SETTINGS_PANEL : IDD_SCREEN_SAVER_SETTINGS_PANEL;
    DLGTEMPLATE* definition = LoadSystemDialogTemplate(app->instance, panelId, window);
    if (definition == nullptr) {
        return -1;
    }
    data.contentWindow = CreateDialogIndirectParamW(app->instance, definition, window,
        SettingsPanelProc, reinterpret_cast<LPARAM>(&data));
    HeapFree(GetProcessHeap(), 0, definition);
    if (!data.contentWindow) {
        return -1;
    }
    if (!RefreshSettingsFont(window, data)) {
        return -1;
    }
    if (data.appMode) {
        SendMessageW(app->status, WM_SETFONT, SendMessageW(window, WM_GETFONT, 0, 0), FALSE);
    } else if (!data.screenSaverSettings) {
        ShowWindow(GetDlgItem(data.contentWindow, ID_PREVIEW_TOGGLE), SW_HIDE);
    }
    RECT content{};
    GetClientRect(data.contentWindow, &content);
    data.contentWidth = content.right;
    data.contentHeight = content.bottom;
    HWND panel = data.contentWindow;
    HWND language = GetDlgItem(panel, ID_LANGUAGE);
    PopulateLanguageCombo(language);
    SendMessageW(language, CB_SETCURSEL, data.language, 0);
    for (const AnimationSliderControl& slider : ANIMATION_SLIDERS) {
        SendDlgItemMessageW(panel, slider.id, TBM_SETRANGE, TRUE, MAKELONG(slider.minimum, slider.maximum));
        SendDlgItemMessageW(panel, slider.id, TBM_SETTICFREQ, slider.tickFrequency, 0);
    }
    InitializeSettingsMonitorList(GetDlgItem(panel, ID_MONITOR_LIST), data);
    if (!AttachMixedSettingsControls(panel)) {
        return -1;
    }
    if (data.appMode) {
        SetTimer(window, ID_SCREEN_SAVER_CHECK_TIMER, SCREEN_SAVER_CHECK_INTERVAL, nullptr);
    }
    ApplyLocalizedCaptions(window, data);
    UpdateSettingsControlMetrics(window);
    LayoutSettingsContent(window, data);
    InstallSettingsTabNavigation(panel);
    UpdateSettingsScrollBars(window, data.contentWidth, data.contentHeight, true);
    InitializeMonitorColumnWidths(GetDlgItem(panel, ID_MONITOR_LIST), data);
    return 0;
}

/// Handles only the object switches belonging to this project's animation.
static bool HandleAnimationObjectCommand(HWND window, SettingsWindowData& data, int id) {
    if (id < ID_SOLID_FIRST || id >= ID_SOLID_FIRST + SOLID_COUNT) {
        return false;
    }
    const unsigned index = id - ID_SOLID_FIRST;
    const bool enabled =
        SendDlgItemMessageW(SettingsContentWindow(window), id, BM_GETCHECK, 0, 0) != BST_CHECKED;
    data.settings->SetMonitorSolid(data.selectedAnimationDevices, index, enabled);
    CommitMonitorAnimation(window, data);
    return true;
}

/// Applies animation-control commands only to the selected display identities.
static bool HandleAnimationSettingsCommand(HWND window, SettingsWindowData& data, int id) {
    if (HandleAnimationObjectCommand(window, data, id)) {
        return true;
    }
    if (id == ID_ALL_ANIMATIONS || id == ID_NO_ANIMATIONS) {
        SetSelectedMonitorValue(window, data, ANIMATION_ENABLED_PROPERTY,
            id == ID_ALL_ANIMATIONS ? ALL_ANIMATION_MASK : 0U);
        return true;
    }
    for (std::size_t index = 0; index < std::size(ANIMATION_RADIO_IDS); index++) {
        if (id == ANIMATION_RADIO_IDS[index]) {
            SetSelectedMonitorValue(window, data, ANIMATION_RADIO_PROPERTY,
                static_cast<std::uint32_t>(index));
            return true;
        }
    }
    for (const AnimationControl& control : ANIMATION_CHECKBOXES) {
        if (control.id == id) {
            const bool enabled =
                SendDlgItemMessageW(SettingsContentWindow(window), id, BM_GETCHECK, 0, 0) != BST_CHECKED;
            SetSelectedMonitorValue(window, data, control.property, enabled);
            return true;
        }
    }
    return false;
}

/// Fits the native DLU panel and status bar into the current monitor without stretching the resource
/// controls.
static void FitSettingsWindow(HWND window, SettingsWindowData& data) {
    RECT content{
        0,
        0,
        data.appMode ? APPLICATION_CONTENT_WIDTH_DLU : SCREEN_SAVER_CONTENT_WIDTH_DLU,
        data.appMode ? APPLICATION_CONTENT_HEIGHT_DLU : SCREEN_SAVER_CONTENT_HEIGHT_DLU
    };
    MapDialogRect(data.contentWindow, &content);
    data.contentWidth = content.right;
    data.contentHeight = content.bottom;
    RECT status{};
    if (data.appMode) {
        SendMessageW(app->status, WM_SIZE, 0, 0);
        GetWindowRect(app->status, &status);
    }
    const int statusHeight = status.bottom - status.top;
    const SIZE contentSize{ data.contentWidth, data.contentHeight + statusHeight };
    data.scrollStyle = FitSettingsContent(window, data.contentWindow, contentSize);
    LayoutSettingsContent(window, data);
    UpdateSettingsScrollBars(window, data.contentWidth, data.contentHeight, false);
    UpdateSettingsTextControlLayout(window);
}

/// Updates the pause caption while retaining its assigned mnemonic and avoiding unchanged text writes.
static void UpdatePauseButton() {
    HWND button = GetDlgItem(SettingsContentWindow(app->controlWindow), ID_PAUSE);
    const TextId text = app->paused.load(std::memory_order_relaxed) ? TXT_RESUME : TXT_PAUSE;
    SetWindowTextIfChanged(button, PreserveControlMnemonic(button, GetLocalizedText(ActiveLanguage(), text)));
}

/// Owns settings controls, commands, scrolling, focus and persistence.
/// Posted focus restoration never overrides a direct child-control click made while the message was pending.
static LRESULT CALLBACK SettingsProc(HWND window, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (HandleInformationMessage(window, msg, wParam, lParam)) {
        return TRUE;
    }
    SettingsWindowData* data =
        reinterpret_cast<SettingsWindowData*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        data = static_cast<SettingsWindowData*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(data));
    }
    const HWND controls = SettingsContentWindow(window);
    switch (msg) {
        case WM_HELP:
            SendMessageW(window, WM_COMMAND, ID_HELP, 0);
            return TRUE;
        case WM_CREATE:
            if (data) {
                return CreateSettingsControls(window, *data);
            }
            return -1;
        case WM_SHOWWINDOW:
            if (wParam && data) {
                InitializeMonitorColumnWidths(GetDlgItem(controls, ID_MONITOR_LIST), *data);
            }
            break;
        case DM_GETDEFID:
            if (data) {
                if (data->defaultButton && IsWindow(data->defaultButton)) {
                    return MAKELRESULT(GetDlgCtrlID(data->defaultButton), DC_HASDEFID);
                }
                if (data->appMode) {
                    return 0;
                }
                return MAKELRESULT(ID_OK, DC_HASDEFID);
            }
            break;
        case ACTIVATE_APPLICATION_WINDOW:
            if (data) {
                if (data->appMode) {
                    ActivateApplicationWindow(window);
                }
            }
            return 0;
        case UPDATE_SETTINGS_ACTION_BUTTONS:
            UpdatePauseButton();
            UpdateSettingsActionButtons(window);
            RestoreCurrentStatus();
            return 0;
        case UPDATE_MONITOR_ANIMATION_CONTROLS:
            if (data && data->monitorSelectionUpdatePending) {
                UpdateMonitorAnimationControls(window, *data);
            }
            return 0;
        case UPDATE_SETTINGS_CONTROL_METRICS:
            if (data) {
                if (wParam) {
                    RefreshSettingsFont(window, *data);
                }
                programIcons.Apply(window);
                UpdateSettingsControlMetrics(window);
                if (data->contentWindow) {
                    if (data->appMode) {
                        SendMessageW(app->status, WM_SETFONT, SendMessageW(window, WM_GETFONT, 0, 0), FALSE);
                    }
                    FitSettingsWindow(window, *data);
                }
            }
            return 0;
        case WM_SETTINGCHANGE:
        case WM_DPICHANGED:
            if (data) {
                PostMessageW(window, UPDATE_SETTINGS_CONTROL_METRICS, TRUE, 0);
            }
            break;
        case WM_DISPLAYCHANGE:
            if (data) {
                data->monitors = AvailableMonitors();
                PopulateMonitorList(window, *data);
                if ((data->appMode || data->previewActive) && app) {
                    SyncRuntimeSettings(*app);
                }
            }
            break;
        case WM_THEMECHANGED:
        case WM_SYSCOLORCHANGE:
            if (data) {
                PostMessageW(window, UPDATE_SETTINGS_CONTROL_METRICS, TRUE, 0);
                RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
            }
            break;
        case ENSURE_SETTINGS_CONTROL_VISIBLE:
            if (data) {
                EnsureSettingsControlVisible(window, reinterpret_cast<HWND>(wParam));
            }
            return 0;
        case RESTORE_SETTINGS_FOCUS:
            if (data) {
                if (GetActiveWindow() == window
                        && data->lastFocusedControl
                        && IsWindow(data->lastFocusedControl)
                        && IsChild(window, data->lastFocusedControl)
                        && IsWindowVisible(data->lastFocusedControl)
                        && IsWindowEnabled(data->lastFocusedControl)) {
                    HWND focused = GetFocus();
                    if (!focused || !IsChild(window, focused)) {
                        SetFocus(data->lastFocusedControl);
                        const WPARAM showKeyboardCues =
                            MAKEWPARAM(UIS_CLEAR, UISF_HIDEFOCUS | UISF_HIDEACCEL);
                        SendMessageW(window, WM_CHANGEUISTATE, showKeyboardCues, 0);
                        SendMessageW(data->lastFocusedControl, WM_UPDATEUISTATE, showKeyboardCues, 0);
                        RedrawWindow(data->lastFocusedControl, nullptr, nullptr,
                            RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
                    }
                }
            }
            return 0;
        case WM_ACTIVATE:
            if (data) {
                if (LOWORD(wParam) == WA_INACTIVE) {
                    HWND focused = GetFocus();
                    if (focused && IsChild(window, focused)) {
                        data->lastFocusedControl = focused;
                    }
                } else if (data->lastFocusedControl) {
                    PostMessageW(window, RESTORE_SETTINGS_FOCUS, 0, 0);
                }
            }
            break;
        case WM_WINDOWPOSCHANGED:
            if (data) {
                if (data->appMode) {
                    UpdateControlWindowTopmost(window);
                    UpdateScreenSaverInhibition();
                }
            }
            break;
        case WM_SIZE:
            if (data) {
                if (wParam != SIZE_MINIMIZED) {
                    LayoutSettingsContent(window, *data);
                    UpdateSettingsScrollBars(window, data->contentWidth, data->contentHeight, false);
                }
            }
            return 0;
        case WM_TIMER:
            if (wParam == ID_SCREEN_SAVER_CHECK_TIMER) {
                UpdateScreenSaverInhibition();
                return 0;
            }
            if (wParam == ID_STATUS_RESET_TIMER) {
                KillTimer(window, ID_STATUS_RESET_TIMER);
                RestoreCurrentStatus();
                return 0;
            }
            if (wParam == ID_RECORD_CHECK_TIMER) {
                RenderSurface* source = RecordingSurface();
                if (source
                        && (FAILED(source->renderer->RecordingError()) || !source->renderer->IsRecording())) {
                    StopRecording();
                }
                return 0;
            }
            if (wParam == ID_INSTALL_POLL_TIMER && app && app->installProcess) {
                DWORD exitCode = STILL_ACTIVE;
                if (GetExitCodeProcess(app->installProcess, &exitCode) && exitCode == STILL_ACTIVE) {
                    return 0;
                }
                KillTimer(window, ID_INSTALL_POLL_TIMER);
                const bool uninstalling = app->uninstallingScreenSaver;
                CloseHandle(app->installProcess);
                app->installProcess = nullptr;
                app->changingScreenSaver = false;
                app->uninstallingScreenSaver = false;
                EnableSettingsControl(GetDlgItem(controls, ID_INSTALL), true);
                if (data) {
                    HWND button = GetDlgItem(controls, ID_INSTALL);
                    const TextId text = IsScreenSaverInstalled()
                        ? TXT_UNINSTALL_SCREEN_SAVER
                        : TXT_INSTALL_SCREEN_SAVER;
                    SetWindowTextIfChanged(button,
                        PreserveControlMnemonic(button, GetLocalizedText(data->language, text)));
                }
                if (uninstalling && exitCode != 0) {
                    const std::wstring failure = UninstallationFailureStatus(ActiveLanguage());
                    ShowTransientStatus(failure.c_str());
                } else if (uninstalling) {
                    ShowTransientStatus(GetLocalizedText(ActiveLanguage(), TXT_UNINSTALLATION_SUCCEEDED));
                } else if (exitCode == 0) {
                    ShowTransientStatus(GetLocalizedText(ActiveLanguage(), TXT_INSTALLATION_SUCCEEDED));
                } else {
                    ShowTransientStatus(GetLocalizedText(ActiveLanguage(), TXT_INSTALLATION_FAILED));
                }
                return 0;
            }
            break;
        case WM_HSCROLL:
            if (data) {
                if (lParam == 0 && ScrollSettingsWindow(window, SB_HORZ, LOWORD(wParam))) {
                    return 0;
                }
                if (data->settings && !data->updating && lParam != 0) {
                    const HWND slider = reinterpret_cast<HWND>(lParam);
                    const int id = GetDlgCtrlID(slider);
                    for (const AnimationSliderControl& control : ANIMATION_SLIDERS) {
                        if (control.id == id) {
                            const std::uint32_t value =
                                static_cast<std::uint32_t>(SendMessageW(slider, TBM_GETPOS, 0, 0));
                            SetSelectedMonitorValue(window, *data, control.property, value, LOWORD(wParam)
                                == TB_ENDTRACK);
                            break;
                        }
                    }
                }
            }
            return 0;
        case WM_VSCROLL:
            if (data) {
                if (lParam == 0 && ScrollSettingsWindow(window, SB_VERT, LOWORD(wParam))) {
                    return 0;
                }
            }
            break;
        case WM_MOUSEWHEEL:
            if (data) {
                if (ScrollSettingsWheel(window, wParam)) {
                    return 0;
                }
            }
            break;
        case WM_COMMAND:
            if (data) {
                if (LOWORD(wParam) == ID_LANGUAGE && HIWORD(wParam) == CBN_DROPDOWN) {
                    UpdateComboBoxDropDownSize(reinterpret_cast<HWND>(lParam));
                    return 0;
                }
                if (LOWORD(wParam) == ID_CANCEL && data->appMode) {
                    SendMessageW(window, WM_CLOSE, 0, 0);
                    return 0;
                }
                if (LOWORD(wParam) == ID_HELP) {
                    ShowInformationWindow(window, true, data->language);
                    return 0;
                }
                if (LOWORD(wParam) == ID_ABOUT) {
                    ShowInformationWindow(window, false, data->language);
                    return 0;
                }
                if (LOWORD(wParam) == ID_PREVIEW_TOGGLE && data->screenSaverSettings) {
                    if (data->previewActive) {
                        StopSettingsPreview(window, *data);
                    } else {
                        StartSettingsPreview(window, *data);
                    }
                    ApplyLocalizedCaptions(window, *data);
                    return 0;
                }
                if (LOWORD(wParam) == ID_LANGUAGE && HIWORD(wParam) == CBN_SELCHANGE && !data->updating) {
                    data->language = LanguageFromCombo(GetDlgItem(controls, ID_LANGUAGE));
                    data->settings->language = static_cast<int>(data->language);
                    ApplyLocalizedCaptions(window, *data);
                    if (data->appMode) {
                        data->settings->Save();
                    }
                    return 0;
                }
                if (data->settings
                        && !data->updating
                        && HIWORD(wParam) == BN_CLICKED
                        && HandleAnimationSettingsCommand(window, *data, LOWORD(wParam))) {
                    return 0;
                }
                if (data->appMode && app) {
                    switch (LOWORD(wParam)) {
                        case ID_SYSTEM_SCREEN_SAVER:
                            if (data->appMode && !OpenSystemScreenSaverSettings(window)) {
                                ShowTransientStatus(GetLocalizedText(data->language, TXT_SYSTEM_SCREEN_SAVER_FAILED));
                            }
                            return 0;
                        case ID_PREVENT_SCREEN_SAVER:
                            if (data->settings) {
                                data->settings->preventScreenSaver = SendDlgItemMessageW(controls,
                                    ID_PREVENT_SCREEN_SAVER, BM_GETCHECK, 0, 0) == BST_CHECKED;
                                data->settings->Save();
                                UpdateScreenSaverInhibition();
                            }
                            return 0;
                        case ID_RECORD_TOGGLE:
                            if (PrimaryIsRecording()) {
                                StopRecording();
                            } else {
                                StartRecording(window);
                            }
                            return 0;
                        case ID_PAUSE:
                            app->paused.store(!app->paused.load(std::memory_order_relaxed),
                                std::memory_order_relaxed);
                            UpdatePauseButton();
                            RestoreCurrentStatus();
                            return 0;
                        case ID_INSTALL:
                            RequestScreenSaverChange(window);
                            return 0;
                        case ID_SNAPSHOT:
                            SaveSnapshot(window);
                            return 0;
                        case ID_RECORDING_SETTINGS:
                            ShowRecordingSettings(window, *data);
                            return 0;
                    }
                }
                if (LOWORD(wParam) == ID_OK && data->settings) {
                    data->settings->Save();
                    data->completed = true;
                    StopSettingsPreview(window, *data);
                    DestroyWindow(window);
                    return 0;
                }
                if (LOWORD(wParam) == ID_CANCEL && data->settings) {
                    RestoreOriginalSettings(*data);
                    data->settings->Save();
                    StopSettingsPreview(window, *data);
                    DestroyWindow(window);
                    return 0;
                }
            }
            break;
        case WM_NOTIFY:
            if (data) {
                const NMHDR* notification = reinterpret_cast<NMHDR*>(lParam);
                if (notification->code == NM_CUSTOMDRAW && MixedControls::IsMixed(notification->hwndFrom)) {
                    return MixedControls::CustomDraw(*reinterpret_cast<const NMCUSTOMDRAW*>(lParam));
                }
                for (const AnimationSliderControl& control : ANIMATION_SLIDERS) {
                    if (notification->idFrom != static_cast<UINT_PTR>(control.id)) {
                        continue;
                    }
                    if (notification->code == NM_CLICK
                            && data->settings
                            && !data->updating
                            && MixedControls::IsMixed(notification->hwndFrom)) {
                        const std::uint32_t value = static_cast<std::uint32_t>(
                            SendMessageW(notification->hwndFrom, TBM_GETPOS, 0, 0));
                        SetSelectedMonitorValue(window, *data, control.property, value);
                        return 0;
                    }
                    break;
                }
            }
            if (reinterpret_cast<NMHDR*>(lParam)->idFrom == ID_MONITOR_LIST
                    && reinterpret_cast<NMHDR*>(lParam)->code == NM_CUSTOMDRAW) {
                NMLVCUSTOMDRAW* customDraw = reinterpret_cast<NMLVCUSTOMDRAW*>(lParam);
                if (customDraw->nmcd.dwDrawStage == CDDS_PREPAINT) {
                    return CDRF_NOTIFYPOSTPAINT;
                }
                if (customDraw->nmcd.dwDrawStage == CDDS_POSTPAINT) {
                    HWND list = customDraw->nmcd.hdr.hwndFrom;
                    if (GetFocus() == list
                            && (SendMessageW(list, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS) == 0) {
                        const int item = ListView_GetNextItem(list, -1, LVNI_FOCUSED);
                        RECT itemRect{};
                        RECT clientRect{};
                        const bool canDrawFocusRect = item >= 0
                            && ListView_GetItemRect(list, item, &itemRect, LVIR_BOUNDS)
                            && GetClientRect(list, &clientRect);
                        if (canDrawFocusRect) {
                            itemRect.left = clientRect.left + 1;
                            itemRect.right = clientRect.right - 1;
                            DrawFocusRect(customDraw->nmcd.hdc, &itemRect);
                        }
                    }
                    return CDRF_DODEFAULT;
                }
            }
            if (data) {
                if (data->settings && reinterpret_cast<NMHDR*>(lParam)->idFrom == ID_MONITOR_LIST) {
                    if (reinterpret_cast<NMHDR*>(lParam)->code == LVN_COLUMNCLICK) {
                        const NMLISTVIEW* click = reinterpret_cast<NMLISTVIEW*>(lParam);
                        SortMonitorListByColumn(click->hdr.hwndFrom, *data, click->iSubItem);
                        return 0;
                    }
                    if (data->appMode && reinterpret_cast<NMHDR*>(lParam)->code == NM_DBLCLK) {
                        const NMITEMACTIVATE* click = reinterpret_cast<NMITEMACTIVATE*>(lParam);
                        if (click->iItem >= 0) {
                            HWND list = GetDlgItem(controls, ID_MONITOR_LIST);
                            const bool checked = ListView_GetCheckState(list, click->iItem) != FALSE;
                            if (!checked || !IsRecordingMonitorRow(list, *data, click->iItem)) {
                                ListView_SetCheckState(list, click->iItem, !checked);
                            }
                        }
                        return 0;
                    }
                    if (reinterpret_cast<NMHDR*>(lParam)->code == LVN_ITEMCHANGING) {
                        const NMLISTVIEW* change = reinterpret_cast<NMLISTVIEW*>(lParam);
                        if (ShouldPreventMonitorUncheck(*change, *data)) {
                            return TRUE;
                        }
                    }
                    if (reinterpret_cast<NMHDR*>(lParam)->code == LVN_ITEMCHANGED) {
                        const NMLISTVIEW* change = reinterpret_cast<NMLISTVIEW*>(lParam);
                        if (ShouldPreventMonitorUncheck(*change, *data)) {
                            RestoreRecordingMonitorCheckState(change->hdr.hwndFrom, *data);
                        }
                        const bool stateImageChanged = data->appMode
                            && !data->updating
                            && (change->uChanged & LVIF_STATE) != 0
                            && ((change->uOldState ^ change->uNewState) & LVIS_STATEIMAGEMASK) != 0;
                        if (stateImageChanged) {
                            HWND list = GetDlgItem(controls, ID_MONITOR_LIST);
                            const std::vector<std::size_t> selected = CheckedMonitorIndices(list, *data);
                            data->settings->animationMonitorDevice = selected.empty()
                                ? NO_ANIMATION_MONITORS
                                : JoinMonitorDevices(data->monitors, selected);
                            if (data->appMode) {
                                data->settings->Save();
                                ApplyAnimationMonitors();
                            }
                        }
                        const bool selectionChanged = !data->updating
                            && (change->uChanged & LVIF_STATE) != 0
                            && ((change->uOldState ^ change->uNewState) & LVIS_SELECTED) != 0;
                        if (selectionChanged) {
                            ScheduleMonitorAnimationControlsUpdate(window, *data);
                        }
                    }
                }
            }
            break;
        case WM_SYSCOMMAND:
            if ((wParam & 0xFFF0) == SC_SCREENSAVE && ShouldInhibitScreenSaver()) {
                return 0;
            }
            break;
        case WM_CLOSE:
            if (data) {
                if (data->appMode) {
                    data->settings->Save();
                    CloseApplication();
                    return 0;
                }
                if (data->settings) {
                    RestoreOriginalSettings(*data);
                    data->settings->Save();
                }
                StopSettingsPreview(window, *data);
            }
            DestroyWindow(window);
            return 0;
        case WM_NCDESTROY:
            CloseInformationWindows();
            if (app && app->controlWindow == window) {
                app->controlWindow = nullptr;
            }
            if (data) {
                if (data->systemDialogFont) {
                    DeleteObject(data->systemDialogFont);
                    data->systemDialogFont = nullptr;
                }
            }
            break;
    }
    return DefDlgProcW(window, msg, wParam, lParam);
}

/// Routes application Help and independent dialog keys for the focused window.
static bool HandleInformationDialogMessage(MSG& msg) {
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_F1
            && app && app->controlWindow) {
        SendMessageW(app->controlWindow, WM_COMMAND, ID_HELP, 0);
        return true;
    }
    UpdateFindWindows(helpForm.GetWindow(), aboutForm.GetWindow());
    if (TranslateInformationMessage(msg)) {
        return true;
    }
    HWND focusedWindow = GetAncestor(GetFocus(), GA_ROOT);
    if (helpForm.GetWindow() != nullptr
            && focusedWindow == helpForm.GetWindow()
            && IsDialogMessageW(helpForm.GetWindow(), &msg)) {
        return true;
    }
    if (aboutForm.GetWindow() != nullptr
            && focusedWindow == aboutForm.GetWindow()
            && IsDialogMessageW(aboutForm.GetWindow(), &msg)) {
        return true;
    }
    if (recordingSettingsWindow != nullptr
            && focusedWindow == recordingSettingsWindow
            && IsDialogMessageW(recordingSettingsWindow, &msg)) {
        return true;
    }
    return false;
}

/// Routes dialog-loop input through the information and recording-settings windows.
bool TranslateModalInformationMessage(HWND owner, MSG& message) {
    if (message.message == WM_KEYDOWN && message.wParam == VK_F1) {
        SendMessageW(owner, WM_COMMAND, ID_HELP, 0);
        return true;
    }
    return HandleInformationDialogMessage(message);
}

/// Runs the modal-style screen-saver settings window and commits on OK.
static bool ShowSettings(HINSTANCE instance, HWND owner, AppSettings& settings) {
    std::unique_ptr<SettingsWindowData> data = std::make_unique<SettingsWindowData>();
    data->monitors = AvailableMonitors();
    InitializeMonitorAnimations(settings, data->monitors);
    data->original = settings;
    data->settings = &settings;
    data->screenSaverSettings = IsScrExecutable();
    data->language = ResolvedLanguage(settings);
    DLGTEMPLATE* definition = LoadSystemDialogTemplate(instance, IDD_SCREEN_SAVER_SETTINGS, owner);
    if (!definition) {
        return false;
    }
    if (owner) {
        EnableWindow(owner, FALSE);
    }
    HWND window = CreateDialogIndirectParamW(instance, definition, owner, SettingsDialogProc,
        reinterpret_cast<LPARAM>(data.get()));
    HeapFree(GetProcessHeap(), 0, definition);
    if (!window || !IsWindow(window)) {
        if (owner) {
            EnableWindow(owner, TRUE);
        }
        return false;
    }
    SetWindowTextW(window, GetLocalizedText(data->language, TXT_SETTINGS_TITLE));
    if (!AttachSettingsWindowState(window, false)) {
        DestroyWindow(window);
        if (owner) {
            EnableWindow(owner, TRUE);
        }
        return false;
    }
    FitSettingsWindow(window, *data);
    settingsWindowState.Show();
    MSG msg{};
    while (IsWindow(window) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_F1) {
            SendMessageW(window, WM_COMMAND, ID_HELP, 0);
            continue;
        }
        if (HandleInformationDialogMessage(msg)) {
            continue;
        }
        if (msg.message == WM_KEYDOWN
                && msg.wParam == VK_TAB
                && GetKeyState(VK_CONTROL) >= 0
                && MessageTargetsWindow(msg, window)
                && MoveSettingsTabFocus(window, *data, (GetKeyState(VK_SHIFT) & 0x8000) != 0)) {
            continue;
        }
        if (!IsDialogMessageW(window, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (IsWindow(window)) {
        DestroyWindow(window);
    }
    if (owner) {
        EnableWindow(owner, TRUE);
    }
    if (owner) {
        SetForegroundWindow(owner);
    }
    return data->completed;
}

/// Reconciles checked monitors without replacing unaffected surfaces or the active recording source.
static void ApplyAnimationMonitors() {
    if (!app || app->mode != RunMode::Application) {
        return;
    }
    const std::vector<DisplayMonitor> monitors = AvailableMonitors();
    if (monitors.empty()) {
        return;
    }
    std::vector<std::size_t> requested =
        SelectedMonitorIndices(monitors, app->settings.animationMonitorDevice);
    const bool noMonitors = NoAnimationMonitorsSelected(app->settings.animationMonitorDevice);
    if (requested.empty() && !noMonitors) {
        requested.push_back(PreferredMonitorIndex(monitors, app->settings.animationMonitorDevice));
    }
    RenderSurface* recording = RecordingSurface();
    if (recording) {
        const std::size_t index = MonitorIndexForDevice(monitors, recording->monitorDevice);
        if (index < monitors.size()
                && std::find(requested.begin(), requested.end(), index) == requested.end()) {
            requested.push_back(index);
        }
    }
    std::sort(requested.begin(), requested.end());
    for (std::size_t index = 0; index < app->surfaces.size();) {
        RenderSurface& surface = *app->surfaces[index];
        const std::size_t monitor = MonitorIndexForDevice(monitors, surface.monitorDevice);
        const bool keep = &surface == recording
            || monitor < monitors.size()
                && std::find(requested.begin(), requested.end(), monitor) != requested.end()
                && EqualRect(&surface.bounds, &monitors[monitor].rect);
        if (keep) {
            index++;
            continue;
        }
        StopRenderSurface(surface);
        if (surface.window) {
            DestroyWindow(surface.window);
        }
        app->surfaces.erase(app->surfaces.begin() + static_cast<std::ptrdiff_t>(index));
    }
    std::vector<std::size_t> created;
    for (const std::size_t index : requested) {
        if (index < monitors.size() && (MonitorSurface(monitors[index].device)
            || AddRenderSurface(*app, monitors[index].rect, nullptr, static_cast<unsigned>(index + 1),
                monitors[index].device))) {
            created.push_back(index);
        }
    }
    if (app->surfaces.empty() && !requested.empty()) {
        const std::size_t fallback = PreferredMonitorIndex(monitors, L"");
        if (AddRenderSurface(*app, monitors[fallback].rect, nullptr, static_cast<unsigned>(fallback + 1),
                monitors[fallback].device)) {
            created.push_back(fallback);
        }
    }
    for (std::size_t index = 0; index < created.size(); index++) {
        for (std::size_t surface = index; surface < app->surfaces.size(); surface++) {
            if (_wcsicmp(app->surfaces[surface]->monitorDevice.c_str(),
                    monitors[created[index]].device.c_str()) == 0) {
                std::swap(app->surfaces[index], app->surfaces[surface]);
                break;
            }
        }
    }
    app->settings.animationMonitorDevice = created.empty()
        ? NO_ANIMATION_MONITORS
        : JoinMonitorDevices(monitors, created);
    if (recording && !MonitorDeviceSelected(app->settings.animationMonitorDevice, recording->monitorDevice)) {
        app->settings.animationMonitorDevice = created.empty()
            ? recording->monitorDevice
            : app->settings.animationMonitorDevice + L';' + recording->monitorDevice;
    }
    app->settings.Save();
    app->refreshRate = 0;
    for (const std::unique_ptr<RenderSurface>& surface : app->surfaces) {
        app->refreshRate = std::max(app->refreshRate, surface->refreshRate);
    }
    if (app->refreshRate == 0) {
        app->refreshRate = 60;
    }
    UpdateRecordingButton();
    RestoreCurrentStatus();
    UpdateControlWindowTopmost(app->controlWindow);
    SetForegroundWindow(app->controlWindow);
}

/// Installs the existing settings message handler on a native resource dialog.
static INT_PTR CALLBACK SettingsDialogProc(HWND window, UINT msg, WPARAM, LPARAM lParam) {
    if (msg == WM_INITDIALOG) {
        SettingsWindowData* data = reinterpret_cast<SettingsWindowData*>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, lParam);
        SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(SettingsProc));
        if (CreateSettingsControls(window, *data) != 0) {
            DestroyWindow(window);
        } else {
            programIcons.Apply(window);
        }
    }
    return FALSE;
}

/// Creates the modeless standalone control window and transfers its state ownership.
static HWND CreateApplicationWindow(Application& application, SettingsWindowData*& data) {
    DLGTEMPLATE* definition =
        LoadSystemDialogTemplate(application.instance, IDD_APPLICATION_SETTINGS, nullptr);
    if (definition == nullptr) {
        data = nullptr;
        return nullptr;
    }
    data = new SettingsWindowData{};
    data->original = application.settings;
    data->settings = &application.settings;
    data->monitors = AvailableMonitors();
    data->appMode = true;
    data->language = ResolvedLanguage(application.settings);
    HWND window = CreateDialogIndirectParamW(application.instance, definition, nullptr,
        SettingsDialogProc, reinterpret_cast<LPARAM>(data));
    HeapFree(GetProcessHeap(), 0, definition);
    if (!window || !IsWindow(window)) {
        delete data;
        data = nullptr;
        return nullptr;
    }
    if (!AttachSettingsWindowState(window, true)) {
        DestroyWindow(window);
        delete data;
        data = nullptr;
        return nullptr;
    }
    FitSettingsWindow(window, *data);
    settingsWindowState.Show();
    return window;
}

/// Writes and verifies the embedded screen-saver file in the native system directory.
static bool WriteScreenSaverFile(const std::wstring& destination, const std::wstring& staging,
        const void* bytes, DWORD resourceSize) {
    const Wow64Redirection wow64Redirection;
    DeleteFileW(staging.c_str());
    const HANDLE file = CreateFileW(staging.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD written = 0;
    const bool saved = WriteFile(file, bytes, resourceSize, &written, nullptr)
        && written == resourceSize
        && FlushFileBuffers(file);
    CloseHandle(file);
    if (!saved) {
        DeleteFileW(staging.c_str());
        return false;
    }
    const DWORD destinationAttributes = GetFileAttributesW(destination.c_str());
    if (destinationAttributes != INVALID_FILE_ATTRIBUTES
            && (destinationAttributes & FILE_ATTRIBUTE_READONLY) != 0) {
        SetFileAttributesW(destination.c_str(), destinationAttributes & ~FILE_ATTRIBUTE_READONLY);
    }
    if (!MoveFileExW(staging.c_str(), destination.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(staging.c_str());
        return false;
    }
    WIN32_FILE_ATTRIBUTE_DATA installedFile{};
    return GetFileAttributesExW(destination.c_str(), GetFileExInfoStandard, &installedFile)
        && installedFile.nFileSizeHigh == 0
        && installedFile.nFileSizeLow == resourceSize;
}

/// Removes the installed screen-saver file from the native system directory.
static bool DeleteScreenSaverFile(const std::wstring& destination) {
    const Wow64Redirection wow64Redirection;
    DeleteFileW((destination + STAGING_FILE_SUFFIX).c_str());
    const DWORD attributes = GetFileAttributesW(destination.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return false;
    }
    if ((attributes & FILE_ATTRIBUTE_READONLY) != 0) {
        SetFileAttributesW(destination.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY);
    }
    return DeleteFileW(destination.c_str()) != FALSE;
}

/// Installs the embedded SCR atomically and selects it for the current user.
static bool InstallScreenSaverElevated() {
    const std::wstring destination = ScreenSaverDestinationPath();
    if (destination.empty()) {
        return false;
    }
    const std::wstring staging = destination + STAGING_FILE_SUFFIX;
    const HRSRC resource =
        FindResourceW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDR_EMBEDDED_SCREEN_SAVER), RT_RCDATA);
    if (!resource) {
        return false;
    }
    const DWORD resourceSize = SizeofResource(GetModuleHandleW(nullptr), resource);
    const HGLOBAL loaded = LoadResource(GetModuleHandleW(nullptr), resource);
    const void* bytes = loaded ? LockResource(loaded) : nullptr;
    if (!bytes || resourceSize == 0) {
        return false;
    }
    BYTE* unpacked = nullptr;
    DWORD unpackedSize = 0;
    if (!UnpackLibraryBytes(static_cast<const BYTE*>(bytes), resourceSize, &unpacked, &unpackedSize)) {
        return false;
    }
    const bool written = WriteScreenSaverFile(destination, staging, unpacked, unpackedSize);
    HeapFree(GetProcessHeap(), 0, unpacked);
    if (!written) {
        return false;
    }
    HKEY key = nullptr;
    const LSTATUS createResult = RegCreateKeyExW(HKEY_CURRENT_USER, DESKTOP_REGISTRY_PATH, 0, nullptr, 0,
        KEY_WRITE, nullptr, &key, nullptr);
    if (createResult != ERROR_SUCCESS) {
        return false;
    }
    const LONG pathResult = RegSetValueExW(key, SCREEN_SAVER_PATH_VALUE_NAME, 0, REG_SZ,
        reinterpret_cast<const BYTE*>(destination.c_str()),
        static_cast<DWORD>((destination.size() + 1) * sizeof(wchar_t)));
    constexpr wchar_t active[] = L"1";
    const LONG activeResult = RegSetValueExW(key, SCREEN_SAVER_ACTIVE_VALUE_NAME, 0, REG_SZ,
        reinterpret_cast<const BYTE*>(active), sizeof(active));
    RegCloseKey(key);
    if (pathResult != ERROR_SUCCESS || activeResult != ERROR_SUCCESS) {
        return false;
    }
    SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, TRUE, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(DESKTOP_REGISTRY_PATH),
        SMTO_ABORTIFHUNG, 1000, nullptr);
    RemoveLegacyScreenSaverCopies();
    return true;
}

/// Removes the canonical SCR and clears selection only when it points to this product.
static bool UninstallScreenSaverElevated() {
    const std::wstring destination = ScreenSaverDestinationPath();
    if (destination.empty()) {
        return false;
    }
    if (!DeleteScreenSaverFile(destination)) {
        return false;
    }
    HKEY key = nullptr;
    const LONG openResult = RegOpenKeyExW(HKEY_CURRENT_USER, DESKTOP_REGISTRY_PATH, 0,
        KEY_QUERY_VALUE | KEY_SET_VALUE, &key);
    if (openResult == ERROR_FILE_NOT_FOUND) {
        return true;
    }
    if (openResult != ERROR_SUCCESS) {
        return false;
    }
    std::vector<wchar_t> selectedPath(32768, L'\0');
    DWORD type = 0;
    DWORD size = static_cast<DWORD>(selectedPath.size() * sizeof(wchar_t));
    const LONG queryResult = RegQueryValueExW(key, SCREEN_SAVER_PATH_VALUE_NAME, nullptr, &type,
        reinterpret_cast<BYTE*>(selectedPath.data()), &size);
    bool selected = false;
    if (queryResult == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ)) {
        selectedPath[std::min(size / sizeof(wchar_t), static_cast<DWORD>(selectedPath.size() - 1))] = L'\0';
        selected = IsProductScreenSaverPath(selectedPath.data());
    } else if (queryResult != ERROR_FILE_NOT_FOUND) {
        RegCloseKey(key);
        return false;
    }
    LONG pathResult = ERROR_SUCCESS;
    LONG activeResult = ERROR_SUCCESS;
    if (selected) {
        pathResult = RegDeleteValueW(key, SCREEN_SAVER_PATH_VALUE_NAME);
        if (pathResult == ERROR_FILE_NOT_FOUND) {
            pathResult = ERROR_SUCCESS;
        }
        constexpr wchar_t inactive[] = L"0";
        activeResult = RegSetValueExW(key, SCREEN_SAVER_ACTIVE_VALUE_NAME, 0, REG_SZ,
            reinterpret_cast<const BYTE*>(inactive), sizeof(inactive));
    }
    RegCloseKey(key);
    if (pathResult != ERROR_SUCCESS || activeResult != ERROR_SUCCESS) {
        return false;
    }
    if (selected) {
        SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, FALSE, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
        SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0,
            reinterpret_cast<LPARAM>(DESKTOP_REGISTRY_PATH), SMTO_ABORTIFHUNG, 1000, nullptr);
    }
    return true;
}

/// Starts the elevated install or uninstall helper and polls it asynchronously.
static void RequestScreenSaverChange(HWND owner) {
    if (!app || app->changingScreenSaver) {
        return;
    }
    const bool uninstall = IsScreenSaverInstalled();
    const std::wstring executable = ExecutablePath();
    SHELLEXECUTEINFOW execute{};
    execute.cbSize = sizeof(execute);
    execute.fMask = SEE_MASK_NOCLOSEPROCESS;
    execute.hwnd = owner;
    execute.lpVerb = L"runas";
    execute.lpFile = executable.c_str();
    execute.lpParameters = uninstall ? UNINSTALL_ELEVATED_ARGUMENT : INSTALL_ELEVATED_ARGUMENT;
    execute.nShow = SW_SHOWNORMAL;
    app->changingScreenSaver = true;
    app->uninstallingScreenSaver = uninstall;
    KillTimer(owner, ID_STATUS_RESET_TIMER);
    SetStatus(GetLocalizedText(ActiveLanguage(),
        uninstall ? TXT_UNINSTALLING_SCREEN_SAVER : TXT_INSTALLING_SCREEN_SAVER));
    UpdateWindow(app->status);
    EnableSettingsControl(GetDlgItem(SettingsContentWindow(owner), ID_INSTALL), false,
        reinterpret_cast<const SettingsWindowData*>(GetWindowLongPtrW(owner, GWLP_USERDATA)));
    if (!ShellExecuteExW(&execute) || !execute.hProcess) {
        app->changingScreenSaver = false;
        app->uninstallingScreenSaver = false;
        EnableSettingsControl(GetDlgItem(SettingsContentWindow(owner), ID_INSTALL), true);
        if (uninstall) {
            ShowTransientStatus(GetLocalizedText(ActiveLanguage(), TXT_UNINSTALLATION_FAILED));
        } else {
            ShowTransientStatus(GetLocalizedText(ActiveLanguage(), TXT_INSTALLATION_FAILED));
        }
        return;
    }
    app->installProcess = execute.hProcess;
    SetTimer(owner, ID_INSTALL_POLL_TIMER, 100, nullptr);
}

/// Applies the screen-saver startup grace period and mouse-motion threshold.
static bool SaverShouldExitOnMouse() {
    if (!app || app->mode != RunMode::ScreenSaver || GetTickCount64() - app->saverStarted < 900) {
        return false;
    }
    POINT current{};
    GetCursorPos(&current);
    return std::abs(current.x - app->initialMouse.x) > 4 || std::abs(current.y - app->initialMouse.y) > 4;
}

/// Raises standalone animation surfaces on an explicit click without restoring the control window or forcing
/// TopMost.
static void ActivateApplicationAnimation(HWND window) {
    if (!app || app->mode != RunMode::Application || !IsWindowVisible(window) || IsIconic(window)) {
        return;
    }
    for (const std::unique_ptr<RenderSurface>& surface : app->surfaces) {
        if (surface->window
                && surface->window != window
                && IsWindowVisible(surface->window)
                && !IsIconic(surface->window)) {
            SetWindowPos(surface->window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }
    SetWindowPos(window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetForegroundWindow(window);
}

/// Shows the cursor after movement and schedules hiding while an EXE animation is idle.
static void UpdateAnimationCursor(HWND window, RenderSurface& surface) {
    POINT current{};
    if (!GetCursorPos(&current)) {
        return;
    }
    if (!surface.trackingMouse
            || current.x != surface.mousePosition.x
            || current.y != surface.mousePosition.y) {
        surface.mousePosition = current;
        surface.mouseMoved = GetTickCount64();
        surface.cursorHidden = false;
        SetTimer(window, ID_ANIMATION_CURSOR_TIMER, ANIMATION_CURSOR_HIDE_DELAY, nullptr);
        if (!surface.trackingMouse) {
            TRACKMOUSEEVENT tracking{ sizeof(tracking), TME_LEAVE, window, 0 };
            surface.trackingMouse = TrackMouseEvent(&tracking) != FALSE;
        }
    }
    SetCursor(surface.cursorHidden ? nullptr : LoadCursorW(nullptr, IDC_ARROW));
}

/// Handles surface resize, explicit standalone activation and mode-specific animation exit controls.
static LRESULT CALLBACK RenderProc(HWND window, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        programIcons.Apply(window);
        CREATESTRUCTW* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    RenderSurface* surface = reinterpret_cast<RenderSurface*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    switch (msg) {
        case WM_HELP:
            if (app && app->controlWindow) {
                SendMessageW(app->controlWindow, WM_COMMAND, ID_HELP, 0);
                return TRUE;
            }
            break;
        case WM_DPICHANGED:
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED:
            programIcons.Apply(window);
            break;
        case WM_WINDOWPOSCHANGED:
            if (app && app->mode == RunMode::Application) {
                UpdateControlWindowTopmost(app->controlWindow);
                UpdateScreenSaverInhibition();
            }
            break;
        case WM_SIZE:
            if (surface) {
                if (surface->renderer) {
                    const std::lock_guard lock(surface->rendererMutex);
                    surface->renderer->Resize(LOWORD(lParam), HIWORD(lParam));
                }
            }
            return 0;
        case WM_KEYDOWN:
            if (app) {
                if (app->mode == RunMode::ScreenSaver) {
                    CloseApplication();
                    return 0;
                }
                if (app->mode == RunMode::Application) {
                    if (wParam == VK_ESCAPE) {
                        CloseApplication();
                    } else if (wParam == VK_F9) {
                        StartRecording(app->controlWindow);
                    } else if (wParam == VK_F10) {
                        StopRecording();
                    } else if (wParam == VK_SPACE) {
                        app->paused.store(!app->paused.load(std::memory_order_relaxed),
                            std::memory_order_relaxed);
                        PostMessageW(app->controlWindow, UPDATE_SETTINGS_ACTION_BUTTONS, 0, 0);
                    }
                    return 0;
                }
            }
            break;
        case WM_SETCURSOR:
            if (app && app->mode == RunMode::Application && surface && LOWORD(lParam) == HTCLIENT) {
                UpdateAnimationCursor(window, *surface);
                return TRUE;
            }
            break;
        case WM_TIMER:
            if (app && app->mode == RunMode::Application && surface && wParam == ID_ANIMATION_CURSOR_TIMER) {
                KillTimer(window, ID_ANIMATION_CURSOR_TIMER);
                const ULONGLONG elapsed = GetTickCount64() - surface->mouseMoved;
                if (elapsed < ANIMATION_CURSOR_HIDE_DELAY) {
                    SetTimer(window, ID_ANIMATION_CURSOR_TIMER,
                        static_cast<UINT>(ANIMATION_CURSOR_HIDE_DELAY - elapsed), nullptr);
                } else {
                    POINT current{};
                    if (GetCursorPos(&current) && WindowFromPoint(current) == window) {
                        surface->cursorHidden = true;
                        SetCursor(nullptr);
                    }
                }
                return 0;
            }
            break;
        case WM_MOUSELEAVE:
            if (app && app->mode == RunMode::Application && surface) {
                KillTimer(window, ID_ANIMATION_CURSOR_TIMER);
                surface->trackingMouse = false;
                surface->cursorHidden = false;
                return 0;
            }
            break;
        case WM_MOUSEMOVE:
            if (app && app->mode == RunMode::Application && surface) {
                UpdateAnimationCursor(window, *surface);
            } else if (SaverShouldExitOnMouse()) {
                CloseApplication();
            }
            return 0;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
            if (app) {
                if (app->mode == RunMode::ScreenSaver && GetTickCount64() - app->saverStarted >= 900) {
                    CloseApplication();
                } else if (app->mode == RunMode::Application) {
                    ActivateApplicationAnimation(window);
                }
            }
            return 0;
        case WM_ACTIVATEAPP:
            if (app) {
                if (app->mode == RunMode::ScreenSaver
                        && !wParam
                        && GetTickCount64() - app->saverStarted >= 900) {
                    CloseApplication();
                }
            }
            return 0;
        case WM_SYSCOMMAND:
            if ((wParam & 0xFFF0) == SC_SCREENSAVE && ShouldInhibitScreenSaver()) {
                return 0;
            }
            break;
        case WM_CLOSE:
            CloseApplication();
            return 0;
        case WM_ERASEBKGND:
            return 1;
    }
    return DefWindowProcW(window, msg, wParam, lParam);
}

/// Registers render, settings and information window classes.
static bool RegisterClasses(HINSTANCE instance) {
    WNDCLASSEXW render{};
    render.cbSize = sizeof(render);
    render.hInstance = instance;
    render.lpfnWndProc = RenderProc;
    render.lpszClassName = RENDER_CLASS;
    render.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    render.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    WNDCLASSEXW settings = render;
    settings.lpfnWndProc = DefDlgProcW;
    settings.cbWndExtra = DLGWINDOWEXTRA;
    settings.lpszClassName = SETTINGS_CLASS;
    settings.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    return RegisterClassExW(&render) && RegisterClassExW(&settings);
}

/// Creates a render window with ownership and activation styles appropriate to its mode.
static HWND CreateRenderWindow(Application& application, RenderSurface& surface, const RECT& requestedBounds,
        HWND requestedParent = nullptr) {
    DWORD style = WS_POPUP;
    DWORD extendedStyle = 0;
    HWND parent = requestedParent;
    int x = requestedBounds.left;
    int y = requestedBounds.top;
    int width = requestedBounds.right - requestedBounds.left;
    int height = requestedBounds.bottom - requestedBounds.top;
    if (application.mode == RunMode::Preview) {
        style = WS_CHILD | WS_VISIBLE;
    } else if (application.mode == RunMode::SelfTest) {
        style = WS_POPUP;
        width = 320;
        height = 240;
    } else if (application.mode == RunMode::SelfTestAllMonitors) {
        style = WS_POPUP;
    } else {
        style |= WS_VISIBLE;
        extendedStyle |= WS_EX_TOOLWINDOW;
        if (application.mode == RunMode::ScreenSaver) {
            extendedStyle |= WS_EX_TOPMOST;
        }
        if (application.mode == RunMode::Application || application.mode == RunMode::SettingsPreview) {
            extendedStyle |= WS_EX_NOACTIVATE;
        }
    }
    return CreateWindowExW(extendedStyle, RENDER_CLASS, PRODUCT_NAME, style, x, y, width, height, parent,
        nullptr, application.instance, &surface);
}

/// Creates, initializes and starts one independent animation surface.
static bool AddRenderSurface(Application& application, const RECT& bounds, HWND parent, unsigned seed,
        const std::wstring& monitorDevice) {
    std::unique_ptr<RenderSurface> surface = std::make_unique<RenderSurface>(seed);
    surface->monitorDevice = monitorDevice;
    surface->runtimeSettings = application.settings.AnimationForMonitor(monitorDevice);
    surface->bounds = bounds;
    surface->renderer = std::make_unique<Renderer>();
    surface->window = CreateRenderWindow(application, *surface, bounds, parent);
    if (!surface->window || !surface->renderer->Initialize(surface->window)) {
        if (surface->window) {
            DestroyWindow(surface->window);
        }
        return false;
    }
    surface->refreshFrequency = CurrentRefreshRate(surface->window);
    surface->refreshRate = static_cast<unsigned>(std::lround(surface->refreshFrequency));
    RenderSurface* startedSurface = surface.get();
    application.surfaces.push_back(std::move(surface));
    StartRenderSurface(application, *startedSurface);
    return true;
}

/// Restarts detached standalone animation with the same preferred monitor selection as default startup.
static void StartDefaultApplicationAnimation(Application& application, SettingsWindowData& data) {
    if (!application.surfaces.empty()) {
        return;
    }
    application.settings.animationMonitorDevice.clear();
    ApplyAnimationMonitors();
    const bool wasUpdating = data.updating;
    data.updating = true;
    data.monitors = AvailableMonitors();
    PopulateMonitorList(application.controlWindow, data);
    data.updating = wasUpdating;
    if (application.surfaces.empty()) {
        ShowTransientStatus(GetLocalizedText(data.language, TXT_RENDERER_FAILED));
        return;
    }
    application.paused.store(false, std::memory_order_relaxed);
    HWND controls = SettingsContentWindow(application.controlWindow);
    const std::wstring pauseCaption = PreserveControlMnemonic(GetDlgItem(controls, ID_PAUSE),
        GetLocalizedText(data.language, TXT_PAUSE));
    SetDlgItemTextW(controls, ID_PAUSE, pauseCaption.c_str());
    UpdateRecordingButton();
    RestoreCurrentStatus();
}

/// Handles standalone Enter with no fixed accept button and explicit Tab order before native dialog
/// processing.
static bool HandleApplicationKeyMessage(Application& application, SettingsWindowData* appSettingsData,
        const MSG& msg) {
    if (msg.message == WM_KEYDOWN
            && msg.wParam == VK_RETURN
            && application.mode == RunMode::Application
            && appSettingsData
            && MessageTargetsWindow(msg, application.controlWindow)
            && GetAncestor(GetFocus(), GA_ROOT) == application.controlWindow) {
        HWND focused = GetFocus();
        const LRESULT dialogCode = SendMessageW(focused, WM_GETDLGCODE, msg.wParam,
            reinterpret_cast<LPARAM>(&msg));
        const bool pushButton = (dialogCode & (DLGC_DEFPUSHBUTTON | DLGC_UNDEFPUSHBUTTON)) != 0;
        if (!pushButton && (dialogCode & DLGC_WANTALLKEYS) == 0) {
            StartDefaultApplicationAnimation(application, *appSettingsData);
            return true;
        }
    }
    if (msg.message == WM_KEYDOWN
            && msg.wParam == VK_TAB
            && GetKeyState(VK_CONTROL) >= 0
            && appSettingsData
            && MessageTargetsWindow(msg, application.controlWindow)
            && MoveSettingsTabFocus(application.controlWindow, *appSettingsData, (GetKeyState(VK_SHIFT)
                & 0x8000) != 0)) {
        return true;
    }
    return false;
}

/// Offers a msg to dialogs in order and dispatches it when none handles it.
static void DispatchApplicationMessage(Application& application, MSG& msg) {
    const bool dialogHandled = application.controlWindow && IsDialogMessageW(application.controlWindow, &msg);
    if (!dialogHandled) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

/// Processes at most 32 queued messages and preserves WM_QUIT handling.
static void ProcessApplicationMessages(Application& application, SettingsWindowData* appSettingsData,
        MSG& msg) {
    unsigned dispatchedMessages = 0;
    while (dispatchedMessages < 32 && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            application.closing.store(true, std::memory_order_relaxed);
            break;
        }
        if (HandleInformationDialogMessage(msg)) {
            ++dispatchedMessages;
            continue;
        }
        if (HandleApplicationKeyMessage(application, appSettingsData, msg)) {
            ++dispatchedMessages;
            continue;
        }
        DispatchApplicationMessage(application, msg);
        ++dispatchedMessages;
    }
}

/// Reports whether a surface has rendered the three frames required by self-tests.
static bool HasSelfTestFrames(const std::unique_ptr<RenderSurface>& surface) {
    return surface->renderedFrames.load(std::memory_order_relaxed) >= 3;
}

/// Checks the visible pixel count while holding the surface renderer lock.
static bool IsSelfTestSurfaceEmpty(const std::unique_ptr<RenderSurface>& surface) {
    const std::lock_guard lock(surface->rendererMutex);
    return surface->renderer->LastVisiblePixelCount() == 0;
}

/// Checks a snapshot's PNG signature and closes its file handle.
static bool HasPngSignature(const wchar_t* path) {
    const HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    unsigned char signature[8]{};
    DWORD read = 0;
    const bool saved = file != INVALID_HANDLE_VALUE
        && ReadFile(file, signature, sizeof(signature), &read, nullptr)
        && read == sizeof(signature)
        && signature[0] == 0x89
        && signature[1] == 'P'
        && signature[2] == 'N'
        && signature[3] == 'G';
    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
    }
    return saved;
}

/// Saves, validates and removes a temporary snapshot of the primary self-test surface.
static bool SaveSelfTestSnapshot(Application& application) {
    wchar_t directory[MAX_PATH]{};
    wchar_t temporary[MAX_PATH]{};
    bool saved = GetTempPathW(MAX_PATH, directory) != 0
        && GetTempFileNameW(directory, L"FSS", 0, temporary) != 0;
    if (saved) {
        DeleteFileW(temporary);
        const std::wstring snapshot = std::wstring(temporary) + L".png";
        saved = SaveSurfaceSnapshot(*application.surfaces.front(), snapshot.c_str());
        if (saved) {
            saved = HasPngSignature(snapshot.c_str());
        }
        DeleteFileW(snapshot.c_str());
    }
    return saved;
}

/// Completes frame and optional snapshot checks when every self-test surface is ready.
static void CompleteSelfTest(Application& application) {
    if (application.mode == RunMode::SelfTest || application.mode == RunMode::SelfTestAllMonitors) {
        const bool enoughFrames =
            std::all_of(application.surfaces.begin(), application.surfaces.end(), HasSelfTestFrames);
        if (enoughFrames) {
            application.selfTestFailed =
                std::any_of(application.surfaces.begin(), application.surfaces.end(), IsSelfTestSurfaceEmpty);
            if (!application.selfTestFailed
                    && application.selfTestSnapshot
                    && !application.surfaces.empty()) {
                application.selfTestFailed = !SaveSelfTestSnapshot(application);
            }
            CloseApplication();
        }
    }
}

/// Waits for queued input, polling only in automatic self-test modes.
static void WaitForApplicationMessages(Application& application) {
    if (!application.closing.load(std::memory_order_relaxed)) {
        DWORD timeout;
        if (application.mode == RunMode::SelfTest || application.mode == RunMode::SelfTestAllMonitors) {
            timeout = 10U;
        } else {
            timeout = INFINITE;
        }
        MsgWaitForMultipleObjectsEx(0, nullptr, timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}

/// Runs message batches, self-test completion and waiting until the application closes.
static void RunApplicationMessageLoop(Application& application, SettingsWindowData* appSettingsData) {
    MSG msg{};
    while (!application.closing.load(std::memory_order_relaxed)) {
        ProcessApplicationMessages(application, appSettingsData, msg);
        if (application.closing.load(std::memory_order_relaxed)) {
            break;
        }
        CompleteSelfTest(application);
        WaitForApplicationMessages(application);
    }
}

/// Parses the invocation mode, creates requested surfaces and runs the process message loop.
int APIENTRY wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE previousInstance,
        _In_ LPWSTR commandLineRaw, _In_ int showCommand) {
    UNREFERENCED_PARAMETER(previousInstance);
    UNREFERENCED_PARAMETER(showCommand);
    INITCOMMONCONTROLSEX controls{
        sizeof(controls),
        ICC_BAR_CLASSES | ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES | ICC_LINK_CLASS
    };
    InitCommonControlsEx(&controls);
    const std::wstring commandLine = Trim(commandLineRaw ? commandLineRaw : L"");
    std::wstring lower = commandLine;
    std::transform(lower.begin(), lower.end(), lower.begin(), towlower);
    if (lower.rfind(INSTALL_ELEVATED_ARGUMENT, 0) == 0 || lower.rfind(UNINSTALL_ELEVATED_ARGUMENT, 0) == 0) {
        const bool uninstall = lower.rfind(UNINSTALL_ELEVATED_ARGUMENT, 0) == 0;
        const bool succeeded = uninstall ? UninstallScreenSaverElevated() : InstallScreenSaverElevated();
        return succeeded ? 0 : 1;
    }
    const bool scr = IsScrExecutable();
    Application application{};
    wchar_t local[MAX_PATH] = {};
    HRESULT libraryResult =
        SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, local);
    if (SUCCEEDED(libraryResult)) {
        std::wstring cacheRoot = std::wstring(local) + L"\\FortSoft\\DispSavers";
        libraryResult = programIcons.Initialize(instance, cacheRoot);
    }
    if (FAILED(libraryResult)) {
        const std::wstring error = std::wstring(PRODUCT_NAME) + L" could not initialize Resources.dll: "
            + std::to_wstring(static_cast<unsigned long>(libraryResult)) + L"\n";
        OutputDebugStringW(error.c_str());
        return 1;
    }
    application.instance = instance;
    application.settings.Load(scr ? SettingsProfile::ScreenSaver : SettingsProfile::Standalone);
    InitializeMonitorAnimations(application.settings, AvailableMonitors());
    app = &application;
    if (!RegisterClasses(instance)) {
        return 1;
    }
    if (!lower.empty() && lower[0] == L'/' && lower.size() >= 2 && lower[1] == L'c'
            || scr && commandLine.empty()) {
        ShowSettings(instance, nullptr, application.settings);
        return 0;
    }
    if (!lower.empty() && lower[0] == L'/' && lower.size() >= 2 && lower[1] == L'p') {
        application.mode = RunMode::Preview;
        application.previewParent = ParseParentHandle(commandLine);
        if (!IsWindow(application.previewParent)) {
            return 1;
        }
        const SettingsProfile profile = application.settings.profile;
        application.settings = AppSettings{};
        application.settings.profile = profile;
    } else if (lower == L"/test") {
        application.mode = RunMode::SelfTest;
    } else if (lower == L"/test-snapshot") {
        application.mode = RunMode::SelfTest;
        application.selfTestSnapshot = true;
    } else if (lower == L"/test-flight") {
        application.mode = RunMode::SelfTest;
        application.selfTestFlight = true;
    } else if (lower == L"/test-dense") {
        application.mode = RunMode::SelfTest;
    } else if (lower == L"/test-monitors") {
        application.mode = RunMode::SelfTestAllMonitors;
    } else if (scr || !lower.empty() && lower[0] == L'/' && lower.size() >= 2 && lower[1] == L's') {
        application.mode = RunMode::ScreenSaver;
    }
    std::unique_ptr<void, decltype(&ReleaseApplicationInstance)> instanceMutex(nullptr,
        ReleaseApplicationInstance);
    if (application.mode == RunMode::Application) {
        bool primary = false;
        HANDLE mutex = AcquireApplicationInstance(primary);
        if (!mutex) {
            return 1;
        }
        if (!primary) {
            const bool activated = ActivateExistingApplication();
            CloseHandle(mutex);
            return activated ? 0 : 1;
        }
        instanceMutex.reset(mutex);
    }
    if (application.mode == RunMode::SelfTest || application.mode == RunMode::SelfTestAllMonitors) {
        application.settings.monitorAnimations.clear();
        InitializeMonitorAnimations(application.settings, AvailableMonitors());
        if (application.mode == RunMode::SelfTest) {
            MonitorAnimation& animation = application.settings.AnimationForMonitor(L"");
            animation.cameraFlight = application.selfTestFlight || lower == L"/test-dense";
            if (lower == L"/test-dense") {
                animation.objectSpeedPercent = 1600;
                animation.cameraSpeedPercent = 1600;
                animation.copyCount = static_cast<int>(MAX_COPIES_PER_SOLID);
            }
        }
    }
    SyncRuntimeSettings(application);
    bool surfacesCreated = true;
    SettingsWindowData* appSettingsData = nullptr;
    if (application.mode == RunMode::Application) {
        application.controlWindow = CreateApplicationWindow(application, appSettingsData);
        if (!application.controlWindow) {
            return 1;
        }
        SetForegroundWindow(application.controlWindow);
        const std::vector<DisplayMonitor> monitors = AvailableMonitors();
        if (monitors.empty()) {
            if (!NoAnimationMonitorsSelected(application.settings.animationMonitorDevice)) {
                const RECT animationBounds{
                    0,
                    0,
                    GetSystemMetrics(SM_CXSCREEN),
                    GetSystemMetrics(SM_CYSCREEN)
                };
                surfacesCreated = AddRenderSurface(application, animationBounds, nullptr, 0);
            }
        } else {
            std::vector<std::size_t> selected =
                SelectedMonitorIndices(monitors, application.settings.animationMonitorDevice);
            if (selected.empty()
                    && !NoAnimationMonitorsSelected(application.settings.animationMonitorDevice)) {
                selected.push_back(PreferredMonitorIndex(monitors,
                    application.settings.animationMonitorDevice));
            }
            if (selected.empty()) {
                application.settings.animationMonitorDevice = NO_ANIMATION_MONITORS;
            } else {
                application.settings.animationMonitorDevice = JoinMonitorDevices(monitors, selected);
            }
            for (const std::size_t index : selected) {
                if (!AddRenderSurface(application, monitors[index].rect, nullptr,
                    static_cast<unsigned>(index + 1), monitors[index].device)) {
                    surfacesCreated = false;
                    break;
                }
            }
        }
    } else if (application.mode == RunMode::Preview) {
        RECT bounds{};
        GetClientRect(application.previewParent, &bounds);
        surfacesCreated = AddRenderSurface(application, bounds, application.previewParent, 0);
    } else if (application.mode == RunMode::ScreenSaver || application.mode == RunMode::SelfTestAllMonitors) {
        const std::vector<DisplayMonitor> monitors = AvailableMonitors();
        if (monitors.empty()) {
            const RECT bounds{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
            surfacesCreated = AddRenderSurface(application, bounds, nullptr, 0);
        }
        for (std::size_t index = 0; index < monitors.size(); index++) {
            if (!AddRenderSurface(application, monitors[index].rect, nullptr,
                static_cast<unsigned>(index + 1), monitors[index].device)) {
                surfacesCreated = false;
                break;
            }
        }
    } else if (application.mode == RunMode::SelfTest) {
        surfacesCreated = AddRenderSurface(application, RECT{ 0, 0, 320, 240 }, nullptr, 0);
    }
    if (!surfacesCreated || application.surfaces.empty() && application.mode != RunMode::Application) {
        StopAllRenderSurfaces(application);
        for (std::unique_ptr<RenderSurface>& surface : application.surfaces) {
            if (surface->window) {
                DestroyWindow(surface->window);
            }
        }
        MessageBoxW(nullptr, GetLocalizedText(ActiveLanguage(), TXT_RENDERER_FAILED), PRODUCT_NAME,
            MB_OK | MB_ICONERROR);
        CloseInformationWindows();
        if (application.controlWindow) {
            DestroyWindow(application.controlWindow);
        }
        delete appSettingsData;
        return 1;
    }
    application.refreshRate = 0;
    for (const std::unique_ptr<RenderSurface>& surface : application.surfaces) {
        application.refreshRate = std::max(application.refreshRate, surface->refreshRate);
    }
    if (application.refreshRate == 0) {
        application.refreshRate = 60;
    }
    if (application.mode == RunMode::Application) {
        UpdateControlWindowTopmost(application.controlWindow);
        SetForegroundWindow(application.controlWindow);
    } else if (application.mode == RunMode::ScreenSaver) {
        GetCursorPos(&application.initialMouse);
        application.saverStarted = GetTickCount64();
        ShowCursor(FALSE);
        SetForegroundWindow(application.surfaces.front()->window);
    }
    RunApplicationMessageLoop(application, appSettingsData);
    ReleaseScreenSaverInhibition(application);
    StopAllRenderSurfaces(application);
    for (std::unique_ptr<RenderSurface>& surface : application.surfaces) {
        const std::lock_guard lock(surface->rendererMutex);
        surface->renderer->StopRecording();
    }
    if (application.installProcess) {
        CloseHandle(application.installProcess);
    }
    if (application.mode == RunMode::ScreenSaver) {
        ShowCursor(TRUE);
    }
    CloseInformationWindows();
    if (application.controlWindow) {
        DestroyWindow(application.controlWindow);
    }
    delete appSettingsData;
    app = nullptr;
    if (application.selfTestFailed) {
        return 2;
    }
    return 0;
}
