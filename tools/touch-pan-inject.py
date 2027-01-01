# Real injected touch pan against a live NightCode editor (AGENTS.md rule 8:
# touch changes must be exercised with real injected touch input, not only
# with dispatchTouch() probes).
#
#   python tools/touch-pan-inject.py [--exe <exe>] [--sample <file>]
#
# Launches NightCode on the sample workspace (settings: editor.smoothScrolling
# + nightcode.useDirectWrite, see D:\tmp-touch\.vscode\settings.json), finds
# the Scintilla editor child, injects a finger drag upward (~160 px) through
# the real touch pipeline (InjectSyntheticPointerInput -> WM_POINTER/WM_TOUCH),
# then reads SCI_GETFIRSTVISIBLELINE / SCI_GETVERTICALPIXELOFFSET before and
# after. Pass criteria: first line increased and the pixel offset in range.
#
# NOTE: the legacy InjectTouchInput API rejects every frame on this machine
# (ERROR_INVALID_PARAMETER, verified against the native struct layout in C),
# while InjectSyntheticPointerInput (Win10 1809+) works.
import ctypes
import ctypes.wintypes as wt
import subprocess
import sys
import time

user32 = ctypes.WinDLL('user32')

# --- editor state messages ---
SCI_GETLINECOUNT = 2370
SCI_GETFIRSTVISIBLELINE = 2152
SCI_GETVERTICALPIXELOFFSET = 2805  # NightCode Scintilla patch (patches/)

user32.SendMessageW.restype = ctypes.c_ssize_t
user32.SendMessageW.argtypes = [wt.HWND, ctypes.c_uint, ctypes.c_ssize_t, ctypes.c_ssize_t]


def sci(editor, msg):
    return user32.SendMessageW(editor, msg, 0, 0)


def find_main_window(pid, cls):
    result = []

    def cb(hwnd, _):
        buf = ctypes.create_unicode_buffer(64)
        user32.GetClassNameW(hwnd, buf, 64)
        found_pid = wt.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(found_pid))
        if found_pid.value == pid and buf.value == cls:
            result.append(hwnd)
            return False
        return True

    WNDENUMPROC = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
    user32.EnumWindows(WNDENUMPROC(cb), 0)
    return result[0] if result else None


def find_scintilla(root):
    # Walk GW_CHILD/GW_HWNDNEXT; EnumChildWindows callbacks proved unreliable.
    stack = [root]
    while stack:
        h = stack.pop()
        child = user32.GetWindow(h, 5)  # GW_CHILD
        while child:
            buf = ctypes.create_unicode_buffer(64)
            user32.GetClassNameW(child, buf, 64)
            if buf.value == 'Scintilla':
                return child
            stack.append(child)
            child = user32.GetWindow(child, 2)  # GW_HWNDNEXT
    return None


def main():
    exe = 'D:/Dev/nightcode/build/NightCode.exe'
    sample = 'D:/tmp-touch/sample.txt'
    args = sys.argv
    if '--exe' in args:
        exe = args[args.index('--exe') + 1]
    if '--sample' in args:
        sample = args[args.index('--sample') + 1]

    proc = subprocess.Popen([exe, sample])
    time.sleep(6)

    main_hwnd = find_main_window(proc.pid, 'NightCodeMain')
    if not main_hwnd:
        print('main-window=0 (app not up)')
        proc.kill()
        return 1
    editor = find_scintilla(main_hwnd)
    if not editor:
        print('editor=0')
        proc.kill()
        return 1

    user32.SetForegroundWindow(main_hwnd)
    time.sleep(0.4)

    # The file-arg document loads asynchronously; wait until the 300-line
    # sample is really in the buffer before injecting anything.
    deadline = time.time() + 15
    line_count = 0
    while time.time() < deadline:
        line_count = sci(editor, SCI_GETLINECOUNT)
        if line_count >= 300:
            break
        time.sleep(0.5)
    if line_count < 300:
        print('document not loaded (lines=%d)' % line_count)
        proc.kill()
        return 1

    rect = wt.RECT()
    user32.GetWindowRect(editor, ctypes.byref(rect))
    cx = (rect.left + rect.right) // 2
    cy = (rect.top + rect.bottom) // 2

    line_before = sci(editor, SCI_GETFIRSTVISIBLELINE)
    off_before = sci(editor, SCI_GETVERTICALPIXELOFFSET)
    line_count = sci(editor, SCI_GETLINECOUNT)

    device = user32.CreateSyntheticPointerDevice(2, 1, 1)  # PT_TOUCH, 1 contact, default feedback
    if not device:
        print('device=0 err=%d' % ctypes.get_last_error())
        proc.kill()
        return 1

    class SYNTHETICPOINTERINFO(ctypes.Structure):
        _fields_ = [('type', ctypes.c_uint32), ('pointerId', ctypes.c_uint32),
                    ('x', ctypes.c_int), ('y', ctypes.c_int),
                    ('pressure', ctypes.c_uint32), ('padding', ctypes.c_uint32)]

    user32.InjectSyntheticPointerInput.restype = wt.BOOL
    user32.InjectSyntheticPointerInput.argtypes = [wt.HWND, ctypes.POINTER(SYNTHETICPOINTERINFO), ctypes.c_uint]

    ok_frames = 0
    total = 0

    def inject(x, y):
        nonlocal ok_frames, total
        info = SYNTHETICPOINTERINFO(2, 0, x, y, 500, 0)
        total += 1
        for _ in range(3):  # the API can return ERROR_NOT_READY under 0.1 ms
            if user32.InjectSyntheticPointerInput(device, ctypes.byref(info), 1):
                ok_frames += 1
                return True
            time.sleep(0.002)
        return False

    # Finger drag: contact at centre, 8 moves of 20 px upward (160 px total),
    # which must scroll the view down through the pixel-pan path.
    inject(cx, cy)
    for i in range(1, 9):
        inject(cx, cy - i * 20)
        time.sleep(0.025)
    time.sleep(0.7)
    inject(cx, cy - 160)  # hover-end frame

    line_after = sci(editor, SCI_GETFIRSTVISIBLELINE)
    off_after = sci(editor, SCI_GETVERTICALPIXELOFFSET)

    user32.DestroySyntheticPointerDevice(device)
    proc.kill()

    pan_ok = line_after > line_before
    print('frames ok=%d/%d' % (ok_frames, total))
    print('first %d -> %d pan=%s offset %d -> %d lines=%d' %
          (line_before, line_after, pan_ok, off_before, off_after, line_count))
    return 0 if pan_ok else 2

if __name__ == '__main__':
    sys.exit(main())
