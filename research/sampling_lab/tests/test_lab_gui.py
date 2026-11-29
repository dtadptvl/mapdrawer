import ctypes as c
from ctypes import wintypes as w
from pathlib import Path
import subprocess
import sys
import time


user = c.WinDLL('user32', use_last_error=True)
user.FindWindowW.argtypes = [w.LPCWSTR, w.LPCWSTR]
user.FindWindowW.restype = w.HWND
user.GetDlgItem.argtypes = [w.HWND, c.c_int]
user.GetDlgItem.restype = w.HWND
user.IsWindowEnabled.argtypes = [w.HWND]
user.IsWindowEnabled.restype = w.BOOL
user.GetWindowThreadProcessId.argtypes = [w.HWND, c.POINTER(w.DWORD)]
user.GetWindowThreadProcessId.restype = w.DWORD
user.SendMessageTimeoutW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM, w.UINT, w.UINT,
                                     c.POINTER(c.c_size_t)]
user.SendMessageTimeoutW.restype = w.LPARAM


def send(hwnd, msg, wp=0, lp=0):
    result = c.c_size_t()
    assert user.SendMessageTimeoutW(hwnd, msg, wp, lp, 2, 4000, c.byref(result))
    return result.value


def text(hwnd, control):
    buf = c.create_unicode_buffer(512)
    send(user.GetDlgItem(hwnd, control), 0x000D, len(buf), c.addressof(buf))
    return buf.value


exe = Path(sys.argv[1]).resolve(strict=True)
with subprocess.Popen([str(exe)]) as process:
    try:
        for _ in range(100):
            hwnd = user.FindWindowW('#32770', 'MapDrawer Sampling Lab 0.2.0')
            pid = w.DWORD()
            if hwnd and user.GetWindowThreadProcessId(hwnd, c.byref(pid)) and pid.value == process.pid:
                break
            assert process.poll() is None, 'Cannot start own Sampling Lab window; close any other instance'
            time.sleep(0.05)
        else:
            raise AssertionError('Dashboard did not open')
        assert 'calibration' in text(hwnd, 201).lower()
        assert not user.IsWindowEnabled(user.GetDlgItem(hwnd, 207))
        send(hwnd, 0x0111, 206)
        assert 'Confirm' in text(hwnd, 209)
        send(hwnd, 0x0111, 204)
        assert 'p95 error' in text(hwnd, 203)
    finally:
        process.terminate()
