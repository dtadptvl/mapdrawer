#include "hook_input.hpp"
#include "font.hpp"

namespace md {

INPUT makeTaggedMouseInput(DWORD flags, int32_t ax, int32_t ay) noexcept {
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dx = ax;
    in.mi.dy = ay;
    in.mi.dwFlags = flags;
    in.mi.dwExtraInfo = selfInputExtraInfo();
    return in;
}

INPUT makeTaggedKeyInput(WORD vk, bool keyUp) noexcept {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    in.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    in.ki.dwFlags = keyUp ? KEYEVENTF_KEYUP : 0;
    in.ki.dwExtraInfo = selfInputExtraInfo();
    return in;
}

bool defaultAsyncKeyDown(int vk) noexcept {
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

void ModifierTracker::Group::reset() noexcept {
    *this = Group{};
}

void ModifierTracker::Group::onEvent(bool isLeft, bool isRight, bool isGeneric, bool isDown) noexcept {
    if (isLeft) {
        sawLeft = true;
        leftDown = isDown;
    } else if (isRight) {
        sawRight = true;
        rightDown = isDown;
    } else if (isGeneric) {
        sawGeneric = true;
        genericDown = isDown;
    }
}

bool ModifierTracker::Group::isDown(int leftVk, int rightVk, int genericVk, AsyncKeyDownQueryFn queryFn) const noexcept {
    if (leftDown || rightDown || genericDown) {
        return true;
    }
    if (sawGeneric && !sawLeft && !sawRight) {
        return genericDown;
    }
    if (sawLeft || sawRight) {
        const bool l = sawLeft ? leftDown : queryFn(leftVk);
        const bool r = sawRight ? rightDown : queryFn(rightVk);
        return l || r;
    }
    return queryFn(genericVk) || queryFn(leftVk) || queryFn(rightVk);
}

void ModifierTracker::reset() noexcept {
    m_ctrl.reset();
    m_shift.reset();
    m_alt.reset();
}

void ModifierTracker::onHookKeyEvent(DWORD vk, bool isDown) noexcept {
    m_ctrl.onEvent(vk == VK_LCONTROL, vk == VK_RCONTROL, vk == VK_CONTROL, isDown);
    m_shift.onEvent(vk == VK_LSHIFT, vk == VK_RSHIFT, vk == VK_SHIFT, isDown);
    m_alt.onEvent(vk == VK_LMENU, vk == VK_RMENU, vk == VK_MENU, isDown);
}

bool ModifierTracker::ctrlDown(AsyncKeyDownQueryFn queryFn) const noexcept {
    return m_ctrl.isDown(VK_LCONTROL, VK_RCONTROL, VK_CONTROL, queryFn);
}

bool ModifierTracker::shiftDown(AsyncKeyDownQueryFn queryFn) const noexcept {
    return m_shift.isDown(VK_LSHIFT, VK_RSHIFT, VK_SHIFT, queryFn);
}

bool ModifierTracker::altDown(AsyncKeyDownQueryFn queryFn) const noexcept {
    return m_alt.isDown(VK_LMENU, VK_RMENU, VK_MENU, queryFn);
}

wchar_t decodeSupportedKeyboardChar(DWORD vk,
                                    DWORD scanCode,
                                    bool shiftDown,
                                    bool ctrlDown,
                                    bool altDown,
                                    bool capsLockOn,
                                    HKL layout) {
    if (vk == VK_PACKET) {
        if (ctrlDown || altDown) {
            return 0;
        }
        wchar_t c = static_cast<wchar_t>(scanCode & 0xFFFFu);
        if (c >= L'a' && c <= L'z') {
            c = static_cast<wchar_t>(c - L'a' + L'A');
        }
        return isSupportedInputChar(c) ? c : 0;
    }

    if (vk == VK_SPACE) {
        return L' ';
    }

    BYTE kbState[256] = {};
    if (shiftDown) kbState[VK_SHIFT] = 0x80;
    if (capsLockOn) kbState[VK_CAPITAL] = 0x01;

    const UINT effectiveScan = (scanCode != 0)
        ? static_cast<UINT>(scanCode)
        : MapVirtualKeyExW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC, layout);

    wchar_t buf[8] = {};
    const int ret = ToUnicodeEx(static_cast<UINT>(vk), effectiveScan, kbState, buf, 8, 0, layout);
    if (ret > 0) {
        wchar_t c = buf[0];
        if (c >= L'a' && c <= L'z') {
            c = static_cast<wchar_t>(c - L'a' + L'A');
        }
        if (isSupportedInputChar(c)) {
            return c;
        }
    }

    // Fallback for direct Latin keys when keyboard layout is non-Latin (e.g., IME/Cyrillic).
    if (!ctrlDown && !altDown) {
        if (vk >= 'A' && vk <= 'Z') {
            return static_cast<wchar_t>(vk);
        }
        if (vk >= '0' && vk <= '9' && !shiftDown) {
            return static_cast<wchar_t>(vk);
        }
        if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
            return static_cast<wchar_t>(L'0' + (vk - VK_NUMPAD0));
        }
    }

    return 0;
}

} // namespace md
