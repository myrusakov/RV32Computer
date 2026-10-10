#include "riscv32/display_window.h"

#include "riscv32/machine.h"

#include <algorithm>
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
    bool open(Machine& machine, std::string& error);
    bool update(const Machine& machine, bool forceRedraw);
    void showStopped();

#ifdef _WIN32
    ~Implementation();

  private:
    static LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    void handleKey(WPARAM key, LPARAM flags, bool pressed);
    void handleMouse(WPARAM buttons, LPARAM position);
    void paint() const;
    bool pumpMessages();

    HWND _window = nullptr;
    Machine* _machine = nullptr;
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

uint16_t usbHidKeyCode(const WPARAM key, const LPARAM flags)
{
    if (key >= 'A' && key <= 'Z')
    {
        return static_cast<uint16_t>(0x04U + key - 'A');
    }
    if (key >= '1' && key <= '9')
    {
        return static_cast<uint16_t>(0x1eU + key - '1');
    }
    if (key == '0')
    {
        return 0x27U;
    }
    if (key >= VK_F1 && key <= VK_F12)
    {
        return static_cast<uint16_t>(0x3aU + key - VK_F1);
    }

    switch (key)
    {
    case VK_RETURN:
        return 0x28U;
    case VK_ESCAPE:
        return 0x29U;
    case VK_BACK:
        return 0x2aU;
    case VK_TAB:
        return 0x2bU;
    case VK_SPACE:
        return 0x2cU;
    case VK_OEM_MINUS:
        return 0x2dU;
    case VK_OEM_PLUS:
        return 0x2eU;
    case VK_OEM_4:
        return 0x2fU;
    case VK_OEM_6:
        return 0x30U;
    case VK_OEM_5:
        return 0x31U;
    case VK_OEM_1:
        return 0x33U;
    case VK_OEM_7:
        return 0x34U;
    case VK_OEM_3:
        return 0x35U;
    case VK_OEM_COMMA:
        return 0x36U;
    case VK_OEM_PERIOD:
        return 0x37U;
    case VK_OEM_2:
        return 0x38U;
    case VK_CAPITAL:
        return 0x39U;
    case VK_SNAPSHOT:
        return 0x46U;
    case VK_SCROLL:
        return 0x47U;
    case VK_PAUSE:
        return 0x48U;
    case VK_INSERT:
        return 0x49U;
    case VK_HOME:
        return 0x4aU;
    case VK_PRIOR:
        return 0x4bU;
    case VK_DELETE:
        return 0x4cU;
    case VK_END:
        return 0x4dU;
    case VK_NEXT:
        return 0x4eU;
    case VK_RIGHT:
        return 0x4fU;
    case VK_LEFT:
        return 0x50U;
    case VK_DOWN:
        return 0x51U;
    case VK_UP:
        return 0x52U;
    case VK_NUMLOCK:
        return 0x53U;
    case VK_SHIFT:
        return ((static_cast<uint64_t>(flags) >> 16U) & 0xffU) == 0x36U ? 0xe5U : 0xe1U;
    case VK_CONTROL:
        return (static_cast<uint64_t>(flags) & (uint64_t{1} << 24U)) != 0U ? 0xe4U : 0xe0U;
    case VK_MENU:
        return (static_cast<uint64_t>(flags) & (uint64_t{1} << 24U)) != 0U ? 0xe6U : 0xe2U;
    case VK_LWIN:
        return 0xe3U;
    case VK_RWIN:
        return 0xe7U;
    case VK_OEM_102:
        return 0x64U;
    default:
        return 0U;
    }
}

uint32_t mouseButtonMask(const WPARAM buttons)
{
    uint32_t mask = 0U;
    mask |= (buttons & MK_LBUTTON) != 0U ? MOUSE_BUTTON_LEFT : 0U;
    mask |= (buttons & MK_RBUTTON) != 0U ? MOUSE_BUTTON_RIGHT : 0U;
    mask |= (buttons & MK_MBUTTON) != 0U ? MOUSE_BUTTON_MIDDLE : 0U;
    mask |= (buttons & MK_XBUTTON1) != 0U ? MOUSE_BUTTON_X1 : 0U;
    mask |= (buttons & MK_XBUTTON2) != 0U ? MOUSE_BUTTON_X2 : 0U;
    return mask;
}
} // namespace

DisplayWindow::Implementation::~Implementation()
{
    if (_window != nullptr)
    {
        DestroyWindow(_window);
    }
}

bool DisplayWindow::Implementation::open(Machine& machine, std::string& error)
{
    _machine = &machine;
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
    case WM_KEYDOWN:
        if (implementation != nullptr)
        {
            implementation->handleKey(wParam, lParam, true);
        }
        return 0;
    case WM_KEYUP:
        if (implementation != nullptr)
        {
            implementation->handleKey(wParam, lParam, false);
        }
        return 0;
    case WM_SYSKEYDOWN:
        if (implementation != nullptr)
        {
            implementation->handleKey(wParam, lParam, true);
        }
        break;
    case WM_SYSKEYUP:
        if (implementation != nullptr)
        {
            implementation->handleKey(wParam, lParam, false);
        }
        break;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
        if (implementation != nullptr)
        {
            implementation->handleMouse(wParam, lParam);
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (implementation != nullptr && implementation->_machine != nullptr)
        {
            const auto wheelDelta = static_cast<int16_t>((wParam >> 16U) & 0xffffU);
            implementation->_machine->addMouseWheel(wheelDelta / WHEEL_DELTA);
        }
        return 0;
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

void DisplayWindow::Implementation::handleKey(const WPARAM key, const LPARAM flags, const bool pressed)
{
    if (_machine == nullptr)
    {
        return;
    }
    const uint16_t code = usbHidKeyCode(key, flags);
    if (code == 0U)
    {
        return;
    }
    const bool repeated = pressed && (static_cast<uint64_t>(flags) & (uint64_t{1} << 30U)) != 0U;
    _machine->pushKeyEvent(code, pressed, repeated);
}

void DisplayWindow::Implementation::handleMouse(const WPARAM buttons, const LPARAM position)
{
    if (_machine == nullptr || _window == nullptr)
    {
        return;
    }

    RECT clientRectangle{};
    if (GetClientRect(_window, &clientRectangle) == 0 || clientRectangle.right <= 0 || clientRectangle.bottom <= 0)
    {
        return;
    }
    const uint64_t positionBits = static_cast<uint64_t>(position);
    const int32_t rawX = static_cast<int16_t>(positionBits & 0xffffU);
    const int32_t rawY = static_cast<int16_t>((positionBits >> 16U) & 0xffffU);
    const uint32_t x = static_cast<uint32_t>(std::clamp(rawX, 0, static_cast<int32_t>(clientRectangle.right - 1))) *
                       FRAMEBUFFER_WIDTH / static_cast<uint32_t>(clientRectangle.right);
    const uint32_t y = static_cast<uint32_t>(std::clamp(rawY, 0, static_cast<int32_t>(clientRectangle.bottom - 1))) *
                       FRAMEBUFFER_HEIGHT / static_cast<uint32_t>(clientRectangle.bottom);
    _machine->setMouseState(x, y, mouseButtonMask(buttons));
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
bool DisplayWindow::Implementation::open(Machine&, std::string& error)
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

bool DisplayWindow::open(Machine& machine, std::string& error)
{
    return _implementation->open(machine, error);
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
