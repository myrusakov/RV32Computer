#include "riscv32/display_window.h"

#include "riscv32/machine.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace riscv32
{
class DisplayWindow::Implementation
{
  public:
    bool open(std::string& error);
    bool update(const Machine& machine, bool forceRedraw);
    void showStopped();

#ifdef _WIN32
    ~Implementation();

  private:
    static LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    void paint() const;
    bool pumpMessages();

    HWND _window = nullptr;
    std::vector<uint32_t> _pixels = std::vector<uint32_t>(FRAMEBUFFER_SIZE);
    std::chrono::steady_clock::time_point _lastRedraw{};
#endif
};

#ifdef _WIN32
namespace
{
constexpr wchar_t WINDOW_CLASS_NAME[] = L"RV32EmulatorFramebuffer";
constexpr wchar_t WINDOW_TITLE[] = L"RV32 framebuffer";
constexpr wchar_t STOPPED_WINDOW_TITLE[] = L"RV32 framebuffer - program stopped";
constexpr auto REDRAW_INTERVAL = std::chrono::milliseconds(16);
} // namespace

DisplayWindow::Implementation::~Implementation()
{
    if (_window != nullptr)
    {
        DestroyWindow(_window);
    }
}

bool DisplayWindow::Implementation::open(std::string& error)
{
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = windowProcedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    windowClass.lpszClassName = WINDOW_CLASS_NAME;

    if (RegisterClassExW(&windowClass) == 0U && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        error = "Cannot register the framebuffer window class";
        return false;
    }

    RECT rectangle{0, 0, static_cast<LONG>(FRAMEBUFFER_WIDTH), static_cast<LONG>(FRAMEBUFFER_HEIGHT)};
    constexpr DWORD style = WS_OVERLAPPEDWINDOW;
    if (AdjustWindowRect(&rectangle, style, FALSE) == 0)
    {
        error = "Cannot calculate the framebuffer window size";
        return false;
    }

    _window = CreateWindowExW(0, WINDOW_CLASS_NAME, WINDOW_TITLE, style, CW_USEDEFAULT, CW_USEDEFAULT,
                              rectangle.right - rectangle.left, rectangle.bottom - rectangle.top, nullptr, nullptr,
                              instance, this);
    if (_window == nullptr)
    {
        error = "Cannot create the framebuffer window";
        return false;
    }

    ShowWindow(_window, SW_SHOW);
    UpdateWindow(_window);
    return true;
}

bool DisplayWindow::Implementation::update(const Machine& machine, const bool forceRedraw)
{
    if (!pumpMessages())
    {
        return false;
    }

    const auto now = std::chrono::steady_clock::now();
    if (!forceRedraw && now - _lastRedraw < REDRAW_INTERVAL)
    {
        return true;
    }

    const std::vector<uint8_t>& framebuffer = machine.framebuffer();
    std::array<uint32_t, PALETTE_ENTRY_COUNT> palette{};
    for (std::size_t i = 0; i < palette.size(); ++i)
    {
        palette[i] = machine.paletteColor(i);
    }
    for (std::size_t i = 0; i < framebuffer.size(); ++i)
    {
        _pixels[i] = palette[framebuffer[i]];
    }
    _lastRedraw = now;
    InvalidateRect(_window, nullptr, FALSE);
    UpdateWindow(_window);
    return pumpMessages();
}

void DisplayWindow::Implementation::showStopped()
{
    if (_window != nullptr)
    {
        SetWindowTextW(_window, STOPPED_WINDOW_TITLE);
    }
}

LRESULT CALLBACK DisplayWindow::Implementation::windowProcedure(const HWND window, const UINT message,
                                                                const WPARAM wParam, const LPARAM lParam)
{
    auto* implementation = reinterpret_cast<Implementation*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE)
    {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        implementation = static_cast<Implementation*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(implementation));
    }

    switch (message)
    {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        if (implementation != nullptr)
        {
            implementation->paint();
            return 0;
        }
        break;
    case WM_CLOSE:
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        if (implementation != nullptr)
        {
            implementation->_window = nullptr;
        }
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void DisplayWindow::Implementation::paint() const
{
    if (_window == nullptr)
    {
        return;
    }

    PAINTSTRUCT paintStructure{};
    const HDC deviceContext = BeginPaint(_window, &paintStructure);
    RECT clientRectangle{};
    GetClientRect(_window, &clientRectangle);

    BITMAPINFO bitmapInfo{};
    bitmapInfo.bmiHeader.biSize = sizeof(bitmapInfo.bmiHeader);
    bitmapInfo.bmiHeader.biWidth = static_cast<LONG>(FRAMEBUFFER_WIDTH);
    bitmapInfo.bmiHeader.biHeight = -static_cast<LONG>(FRAMEBUFFER_HEIGHT);
    bitmapInfo.bmiHeader.biPlanes = 1;
    bitmapInfo.bmiHeader.biBitCount = 32;
    bitmapInfo.bmiHeader.biCompression = BI_RGB;

    StretchDIBits(deviceContext, 0, 0, clientRectangle.right, clientRectangle.bottom, 0, 0, FRAMEBUFFER_WIDTH,
                  FRAMEBUFFER_HEIGHT, _pixels.data(), &bitmapInfo, DIB_RGB_COLORS, SRCCOPY);
    EndPaint(_window, &paintStructure);
}

bool DisplayWindow::Implementation::pumpMessages()
{
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0)
    {
        if (message.message == WM_QUIT)
        {
            return false;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return _window != nullptr;
}
#else
bool DisplayWindow::Implementation::open(std::string& error)
{
    error = "Live framebuffer windows are currently supported only on Windows";
    return false;
}

bool DisplayWindow::Implementation::update(const Machine&, const bool)
{
    return false;
}

void DisplayWindow::Implementation::showStopped() {}
#endif

DisplayWindow::DisplayWindow() : _implementation(std::make_unique<Implementation>()) {}

DisplayWindow::~DisplayWindow() = default;

bool DisplayWindow::open(std::string& error)
{
    return _implementation->open(error);
}

bool DisplayWindow::update(const Machine& machine, const bool forceRedraw)
{
    return _implementation->update(machine, forceRedraw);
}

void DisplayWindow::showStopped()
{
    _implementation->showStopped();
}
} // namespace riscv32
