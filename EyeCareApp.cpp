// EyeCareApp.cpp : 定义应用程序的入口点。
// 无需OpenCV，使用Windows Media Foundation进行摄像头运动检测

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wmcodecdsp.h>
#include <shellapi.h>
#include <commctrl.h>
#include <string>
#include <thread>
#include <atomic>
#include <vector>
#include <cstring>
#include <cmath>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

// 常量定义
#define ID_TRAY_APP_ICON 5000
#define ID_TRAY_EXIT 5001
#define ID_TIMER_CHECK 5002
#define WM_TRAYICON (WM_USER + 1)

#define CHECK_INTERVAL_MS (30 * 60 * 1000) // 30分钟
#define COUNTDOWN_MINUTES 5
#define COUNTDOWN_SECONDS (COUNTDOWN_MINUTES * 60)
#define CAMERA_CHECK_INTERVAL_MS 500 // 摄像头检测间隔
#define MOTION_THRESHOLD 5000 // 运动检测阈值（像素变化量）
#define FRAME_WIDTH 320
#define FRAME_HEIGHT 240

// 全局变量
HINSTANCE g_hInst = nullptr;
HWND g_hWnd = nullptr;
HWND g_hFullScreenWnd = nullptr;
NOTIFYICONDATA g_nid = {};
std::atomic<bool> g_isFullScreen(false);
std::atomic<bool> g_isCounting(false);
std::atomic<int> g_countdownSeconds(COUNTDOWN_SECONDS);
std::atomic<bool> g_personDetected(false);
std::atomic<bool> g_shouldExit(false);
std::atomic<bool> g_cameraInitialized(false);

HHOOK g_hKeyboardHook = nullptr;
HHOOK g_hMouseHook = nullptr;

// 摄像头相关
IMFSourceReader* g_pSourceReader = nullptr;
std::thread g_cameraThread;
std::atomic<bool> g_stopCamera(false);

// 临界区用于保护共享数据
CRITICAL_SECTION g_csFrameData;
std::vector<uint8_t> g_currentFrame;
std::vector<uint8_t> g_previousFrame;
bool g_hasPreviousFrame = false;

// 函数声明
LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
LRESULT CALLBACK FullScreenWndProc(HWND, UINT, WPARAM, LPARAM);
LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);
LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam);
void SetStartup(bool enable);
void ShowTrayIcon();
void HideTrayIcon();
void EnterFullScreenMode();
void ExitFullScreenMode();
void StartCountdown();
void StopCountdown();
void UpdateTrayTooltip(const std::wstring& text);
bool InitializeCamera();
void CleanupCamera();
void CameraCaptureLoop();
bool DetectMotion();
std::wstring GetExecutablePath();

int APIENTRY wWinMain(_In_ HINSTANCE hInstance,
                     _In_opt_ HINSTANCE hPrevInstance,
                     _In_ LPWSTR    lpCmdLine,
                     _In_ int       nCmdShow)
{
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);

    // 初始化COM
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    
    // 初始化Media Foundation
    MFStartup(MF_VERSION);
    
    // 初始化临界区
    InitializeCriticalSection(&g_csFrameData);

    g_hInst = hInstance;

    // 注册主窗口类
    WNDCLASSEXW wcex = {};
    wcex.cbSize = sizeof(WNDCLASSEX);
    wcex.style = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc = WndProc;
    wcex.hInstance = hInstance;
    wcex.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wcex.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wcex.lpszClassName = L"EyeCareAppClass";
    wcex.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wcex);

    // 注册全屏窗口类
    WNDCLASSEXW wcexFull = {};
    wcexFull.cbSize = sizeof(WNDCLASSEX);
    wcexFull.style = CS_HREDRAW | CS_VREDRAW;
    wcexFull.lpfnWndProc = FullScreenWndProc;
    wcexFull.hInstance = hInstance;
    wcexFull.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wcexFull.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wcexFull.lpszClassName = L"EyeCareFullScreenClass";
    wcexFull.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wcexFull);

    // 创建隐藏的主窗口
    g_hWnd = CreateWindowExW(
        WS_EX_TOOLWINDOW,
        L"EyeCareAppClass",
        L"Eye Care App",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, 0, CW_USEDEFAULT, 0,
        nullptr, nullptr, hInstance, nullptr
    );

    if (!g_hWnd) {
        return FALSE;
    }

    // 显示托盘图标
    ShowTrayIcon();

    // 设置定时器
    SetTimer(g_hWnd, ID_TIMER_CHECK, CHECK_INTERVAL_MS, nullptr);

    // 初始化摄像头
    if (InitializeCamera()) {
        g_cameraInitialized = true;
        g_stopCamera = false;
        g_cameraThread = std::thread(CameraCaptureLoop);
    }

    // 消息循环
    MSG msg;
    while (GetMessage(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
        
        if (g_shouldExit) {
            break;
        }
    }

    // 清理
    g_stopCamera = true;
    if (g_cameraThread.joinable()) {
        g_cameraThread.join();
    }
    
    CleanupCamera();
    DeleteCriticalSection(&g_csFrameData);
    HideTrayIcon();
    MFShutdown();
    CoUninitialize();

    return (int)msg.wParam;
}

// 主窗口过程
LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_TIMER:
        if (wParam == ID_TIMER_CHECK) {
            if (!g_isFullScreen) {
                EnterFullScreenMode();
            }
        }
        break;

    case WM_TRAYICON:
        if (lParam == WM_RBUTTONUP) {
            HMENU hMenu = CreatePopupMenu();
            AppendMenu(hMenu, MF_STRING, ID_TRAY_EXIT, L"退出");
            
            POINT pt;
            GetCursorPos(&pt);
            SetForegroundWindow(hWnd);
            TrackPopupMenu(hMenu, TPM_RIGHTALIGN, pt.x, pt.y, 0, hWnd, nullptr);
            DestroyMenu(hMenu);
        }
        break;

    case WM_COMMAND:
        if (LOWORD(wParam) == ID_TRAY_EXIT) {
            g_shouldExit = true;
            PostQuitMessage(0);
        }
        break;

    case WM_DESTROY:
        KillTimer(hWnd, ID_TIMER_CHECK);
        PostQuitMessage(0);
        break;

    default:
        return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}

// 全屏窗口过程
LRESULT CALLBACK FullScreenWndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_CREATE:
        // 创建显示倒计时和提示的静态文本
        CreateWindowW(L"STATIC", L"护眼时间到！请休息眼睛。\n\n前方无人检测中...",
            WS_CHILD | WS_VISIBLE | SS_CENTER | SS_MULTILINE,
            0, 0, 0, 0, hWnd, nullptr, g_hInst, nullptr);
        break;

    case WM_SIZE:
    {
        HWND hText = FindWindowExW(hWnd, nullptr, L"STATIC", nullptr);
        if (hText) {
            SetWindowPos(hText, nullptr, 0, 0, LOWORD(lParam), HIWORD(lParam), SWP_NOZORDER);
        }
        break;
    }

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        
        RECT rc;
        GetClientRect(hWnd, &rc);
        
        // 设置白色文字
        SetTextColor(hdc, RGB(255, 255, 255));
        SetBkMode(hdc, TRANSPARENT);
        
        // 绘制标题
        wchar_t title[256];
        swprintf_s(title, L"护眼时间到！请休息眼睛。\n\n剩余时间：%d 分 %d 秒\n\n%s",
            g_countdownSeconds / 60, g_countdownSeconds % 60,
            g_personDetected ? L"检测到有人 - 计时已暂停" : L"未检测到有人 - 计时进行中");
        
        DrawTextW(hdc, title, -1, &rc, DT_CENTER | DT_VCENTER | DT_MULTILINE);
        
        EndPaint(hWnd, &ps);
        break;
    }

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        // 屏蔽所有键盘输入（除了Alt+F4，但我们也要屏蔽它）
        return 0;

    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
        // 屏蔽所有鼠标输入
        return 0;

    case WM_CLOSE:
        // 阻止关闭窗口
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        break;

    default:
        return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}

// 全局键盘钩子
LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (g_isFullScreen && nCode == HC_ACTION) {
        // 在全屏模式下屏蔽所有键盘输入
        return 1;
    }
    return CallNextHookEx(g_hKeyboardHook, nCode, wParam, lParam);
}

// 全局鼠标钩子
LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (g_isFullScreen && nCode == HC_ACTION) {
        // 在全屏模式下屏蔽所有鼠标输入
        return 1;
    }
    return CallNextHookEx(g_hMouseHook, nCode, wParam, lParam);
}

// 设置开机自启
void SetStartup(bool enable)
{
    HKEY hKey;
    const wchar_t* szRegKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    
    if (RegOpenKeyExW(HKEY_CURRENT_USER, szRegKey, 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
        if (enable) {
            std::wstring exePath = GetExecutablePath();
            RegSetValueExW(hKey, L"EyeCareApp", 0, REG_SZ, 
                (const BYTE*)exePath.c_str(), (DWORD)((exePath.length() + 1) * sizeof(wchar_t)));
        } else {
            RegDeleteValueW(hKey, L"EyeCareApp");
        }
        RegCloseKey(hKey);
    }
}

// 显示托盘图标
void ShowTrayIcon()
{
    g_nid.cbSize = sizeof(NOTIFYICONDATA);
    g_nid.hWnd = g_hWnd;
    g_nid.uID = ID_TRAY_APP_ICON;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    wcscpy_s(g_nid.szTip, L"护眼应用 - 运行中");
    
    Shell_NotifyIconW(NIM_ADD, &g_nid);
}

// 隐藏托盘图标
void HideTrayIcon()
{
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
}

// 更新托盘提示
void UpdateTrayTooltip(const std::wstring& text)
{
    wcscpy_s(g_nid.szTip, text.c_str());
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

// 进入全屏模式
void EnterFullScreenMode()
{
    g_isFullScreen = true;
    g_countdownSeconds = COUNTDOWN_SECONDS;
    g_isCounting = true;
    g_personDetected = false;

    // 安装全局钩子
    g_hKeyboardHook = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboardProc, g_hInst, 0);
    g_hMouseHook = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc, g_hInst, 0);

    // 创建全屏窗口
    int screenWidth = GetSystemMetrics(SM_CXSCREEN);
    int screenHeight = GetSystemMetrics(SM_CYSCREEN);

    g_hFullScreenWnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_LAYERED,
        L"EyeCareFullScreenClass",
        L"护眼提醒",
        WS_POPUP,
        0, 0, screenWidth, screenHeight,
        nullptr, nullptr, g_hInst, nullptr
    );

    if (g_hFullScreenWnd) {
        ShowWindow(g_hFullScreenWnd, SW_SHOW);
        UpdateWindow(g_hFullScreenWnd);
        
        // 设置为最顶层并获取焦点
        SetWindowPos(g_hFullScreenWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        SetForegroundWindow(g_hFullScreenWnd);
        
        // 启动倒计时线程
        StartCountdown();
    }
}

// 退出全屏模式
void ExitFullScreenMode()
{
    g_isFullScreen = false;
    g_isCounting = false;
    
    StopCountdown();

    // 卸载钩子
    if (g_hKeyboardHook) {
        UnhookWindowsHookEx(g_hKeyboardHook);
        g_hKeyboardHook = nullptr;
    }
    if (g_hMouseHook) {
        UnhookWindowsHookEx(g_hMouseHook);
        g_hMouseHook = nullptr;
    }

    // 销毁全屏窗口
    if (g_hFullScreenWnd) {
        DestroyWindow(g_hFullScreenWnd);
        g_hFullScreenWnd = nullptr;
    }

    // 更新托盘提示
    UpdateTrayTooltip(L"护眼应用 - 等待下次检测");
}

// 启动倒计时线程
void StartCountdown()
{
    std::thread([]() {
        while (g_isCounting && g_countdownSeconds > 0) {
            if (!g_personDetected) {
                g_countdownSeconds--;
                
                // 刷新全屏窗口显示
                if (g_hFullScreenWnd) {
                    InvalidateRect(g_hFullScreenWnd, nullptr, TRUE);
                }
            }
            
            Sleep(1000);
        }
        
        if (g_countdownSeconds <= 0 && g_isCounting) {
            // 倒计时结束，退出全屏
            PostMessage(g_hWnd, WM_COMMAND, MAKEWPARAM(0, 0), 0);
            ExitFullScreenMode();
        }
    }).detach();
}

// 停止倒计时
void StopCountdown()
{
    // 倒计时线程会自动检测g_isCounting标志并退出
}

// 获取可执行文件路径
std::wstring GetExecutablePath()
{
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return std::wstring(L"\"") + path + L"\"";
}

// 初始化摄像头
bool InitializeCamera()
{
    HRESULT hr;
    
    // 创建源读取器
    hr = MFCreateAttributes(&g_pSourceReader, 1);
    if (FAILED(hr)) return false;
    
    // 设置硬件解码
    g_pSourceReader->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    
    // 创建视频捕获设备
    IMFActivate** ppDevices = nullptr;
    UINT32 count = 0;
    
    hr = MFEnumDeviceSources(nullptr, &ppDevices, &count);
    if (FAILED(hr) || count == 0) {
        if (ppDevices) {
            for (UINT32 i = 0; i < count; i++) {
                ppDevices[i]->Release();
            }
            CoTaskMemFree(ppDevices);
        }
        return false;
    }
    
    // 选择第一个摄像头
    IMFSourceReader* pReader = nullptr;
    hr = MFCreateSourceReaderFromDeviceActivate(ppDevices[0], &pReader);
    
    for (UINT32 i = 0; i < count; i++) {
        ppDevices[i]->Release();
    }
    CoTaskMemFree(ppDevices);
    
    if (FAILED(hr)) return false;
    
    g_pSourceReader = pReader;
    
    // 设置视频格式为RGB24
    IMFMediaType* pMediaType = nullptr;
    hr = MFCreateMediaType(&pMediaType);
    if (SUCCEEDED(hr)) {
        pMediaType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        pMediaType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB24);
        pMediaType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(pMediaType, MF_MT_FRAME_SIZE, FRAME_WIDTH, FRAME_HEIGHT);
        MFSetAttributeRatio(pMediaType, MF_MT_FRAME_RATE, 30, 1);
        MFSetAttributeRatio(pMediaType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        
        hr = g_pSourceReader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, pMediaType);
        pMediaType->Release();
    }
    
    return SUCCEEDED(hr);
}

// 清理摄像头资源
void CleanupCamera()
{
    if (g_pSourceReader) {
        g_pSourceReader->Release();
        g_pSourceReader = nullptr;
    }
}

// 摄像头捕获循环
void CameraCaptureLoop()
{
    if (!g_pSourceReader) return;
    
    IMFSample* pSample = nullptr;
    DWORD streamIndex, flags;
    LONGLONG timestamp;
    
    while (!g_stopCamera) {
        HRESULT hr = g_pSourceReader->ReadSample(
            MF_SOURCE_READER_FIRST_VIDEO_STREAM,
            0,
            &streamIndex,
            &flags,
            &timestamp,
            &pSample
        );
        
        if (SUCCEEDED(hr) && pSample && !(flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
            IMFMediaBuffer* pBuffer = nullptr;
            if (SUCCEEDED(pSample->GetBufferByIndex(0, &pBuffer))) {
                BYTE* pData = nullptr;
                DWORD cbMaxLength, cbCurrentLength;
                
                if (SUCCEEDED(pBuffer->Lock(&pData, nullptr, &cbCurrentLength))) {
                    // 复制帧数据到全局缓冲区
                    EnterCriticalSection(&g_csFrameData);
                    
                    g_previousFrame = g_currentFrame;
                    g_currentFrame.assign(pData, pData + cbCurrentLength);
                    g_hasPreviousFrame = true;
                    
                    LeaveCriticalSection(&g_csFrameData);
                    
                    pBuffer->Unlock();
                    
                    // 检测运动
                    if (g_hasPreviousFrame && g_currentFrame.size() == g_previousFrame.size()) {
                        bool motion = DetectMotion();
                        g_personDetected = motion;
                    }
                }
                
                pBuffer->Release();
            }
            
            pSample->Release();
        }
        
        Sleep(CAMERA_CHECK_INTERVAL_MS);
    }
}

// 简单的运动检测（帧差法）
bool DetectMotion()
{
    EnterCriticalSection(&g_csFrameData);
    
    if (!g_hasPreviousFrame || g_currentFrame.size() != g_previousFrame.size()) {
        LeaveCriticalSection(&g_csFrameData);
        return false;
    }
    
    int motionPixels = 0;
    size_t frameSize = g_currentFrame.size();
    
    // 比较当前帧和上一帧的像素差异
    for (size_t i = 0; i < frameSize; i += 3) { // RGB24格式，每像素3字节
        int diffR = abs((int)g_currentFrame[i] - (int)g_previousFrame[i]);
        int diffG = abs((int)g_currentFrame[i+1] - (int)g_previousFrame[i+1]);
        int diffB = abs((int)g_currentFrame[i+2] - (int)g_previousFrame[i+2]);
        
        int totalDiff = diffR + diffG + diffB;
        if (totalDiff > 30) { // 阈值判断是否有变化
            motionPixels++;
        }
    }
    
    LeaveCriticalSection(&g_csFrameData);
    
    // 如果变化的像素超过阈值，认为有运动
    return motionPixels > MOTION_THRESHOLD;
}
