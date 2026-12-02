#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>

namespace md {

// Unique dwExtraInfo signature tagging all MapDrawer-generated SendInput events
// (drawing strokes, modifier toggles, emergency cleanup, and cursor restoration).
constexpr ULONG_PTR selfInputExtraInfo() noexcept {
#ifdef _WIN64
    return static_cast<ULONG_PTR>(0x4D445257A19C73E5ULL);
#else
    return static_cast<ULONG_PTR>(0x4D4473E5UL);
#endif
}

inline bool isSelfInjectedExtraInfo(ULONG_PTR extraInfo) noexcept {
    return extraInfo == selfInputExtraInfo();
}

// Builds a mouse INPUT event tagged with MapDrawer's self-input identifier.
INPUT makeTaggedMouseInput(DWORD flags, int32_t ax = 0, int32_t ay = 0) noexcept;

// Builds a keyboard INPUT event tagged with MapDrawer's self-input identifier.
INPUT makeTaggedKeyInput(WORD vk, bool keyUp) noexcept;

// Hook acceptance predicates: allow hardware and external/remote-injected events
// while ignoring MapDrawer's own SendInput traffic to prevent feedback loops.
inline bool shouldProcessMouseHookEvent(const MSLLHOOKSTRUCT& ms) noexcept {
    return !isSelfInjectedExtraInfo(ms.dwExtraInfo);
}

inline bool shouldProcessKeyboardHookEvent(const KBDLLHOOKSTRUCT& kb) noexcept {
    return !isSelfInjectedExtraInfo(kb.dwExtraInfo);
}

// WH_KEYBOARD_LL does not provide a repeat bit. Keep the down edge across
// picker state changes and seed it when RegisterHotKey opened on a held Enter.
class PickerEnterGate {
public:
    void begin(bool held) noexcept {
        if (held && !m_down) m_seeded=m_down=true;
    }
    bool press(bool openingChord = false, bool wasAsyncDown = true) noexcept {
        // An opener can release during hook installation. Only the seeded
        // edge may be recovered from Windows' pre-event asynchronous state.
        // A down we actually consumed must always wait for its observed up.
        if (m_seeded && !wasAsyncDown) m_down=false;
        m_seeded=false;
        const bool first=!m_down;
        m_down=true;
        return first && !openingChord;
    }
    void release() noexcept { m_seeded=m_down=false; }
private:
    bool m_down=false;
    bool m_seeded=false;
};

// Own complete button pairs without capturing anything outside the picker.
// A consumed down must have its up consumed even if the overlay has closed,
// and only a matching left up in the same session can activate a control.
class PickerClickGuard {
public:
    struct Result { bool consume = false; int activate = 0; };
    bool pending() const noexcept { return m_owned != 0; }
    Result handle(unsigned button, bool down, bool inside, int action, uint32_t session) noexcept {
        if (button>=5) return {};
        const unsigned mask=1u << button;
        if (down) {
            if ((m_owned & mask)!=0) return {true,0};
            if (!inside) return {};
            m_owned |= mask;
            if (button==0) { m_action=action; m_session=session; }
            return {true,0};
        }
        if ((m_owned & mask)==0) return {};
        m_owned &= ~mask;
        const bool matched = button==0 && inside && m_action==action && m_session==session;
        return {true,matched && !pending() ? action : 0};
    }
private:
    unsigned m_owned=0;
    int m_action=0;
    uint32_t m_session=0;
};

using AsyncKeyDownQueryFn = bool (*)(int vk);
bool defaultAsyncKeyDown(int vk) noexcept;

// Tracks left/right/generic modifier state inside WH_KEYBOARD_LL so batched or
// remote SendInput keystrokes see accurate Ctrl/Shift/Alt state before Windows
// commits async key tables, while still respecting modifiers held pre-hook.
class ModifierTracker {
public:
    void reset() noexcept;
    void onHookKeyEvent(DWORD vk, bool isDown) noexcept;

    bool ctrlDown(AsyncKeyDownQueryFn queryFn = &defaultAsyncKeyDown) const noexcept;
    bool shiftDown(AsyncKeyDownQueryFn queryFn = &defaultAsyncKeyDown) const noexcept;
    bool altDown(AsyncKeyDownQueryFn queryFn = &defaultAsyncKeyDown) const noexcept;

private:
    struct Group {
        bool sawLeft = false;
        bool leftDown = false;
        bool sawRight = false;
        bool rightDown = false;
        bool sawGeneric = false;
        bool genericDown = false;

        void reset() noexcept;
        void onEvent(bool isLeft, bool isRight, bool isGeneric, bool isDown) noexcept;
        bool isDown(int leftVk, int rightVk, int genericVk, AsyncKeyDownQueryFn queryFn) const noexcept;
    };

    Group m_ctrl;
    Group m_shift;
    Group m_alt;
};

// Decodes a printable/supported character from a WH_KEYBOARD_LL keydown event,
// supporting KEYEVENTF_UNICODE (VK_PACKET), zero-scancode injected events via
// MapVirtualKeyExW fallback, numpad digits, and Latin VK fallback.
wchar_t decodeSupportedKeyboardChar(DWORD vk,
                                    DWORD scanCode,
                                    bool shiftDown,
                                    bool ctrlDown,
                                    bool altDown,
                                    bool capsLockOn,
                                    HKL layout);

} // namespace md
