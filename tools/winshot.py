"""Screenshots and key presses for a window on Windows (reference runs in DOSBox).
   python tools/winshot.py shot <title-start> <out.png> [--client]
   python tools/winshot.py key <title-start> <vk-name> [ms]      e.g. esc, space, return, f, 1
   python tools/winshot.py list
Uses PrintWindow, so the window may be covered by others. Keys need the window in front;
the tool brings it to the front first."""
import ctypes, ctypes.wintypes as wt, sys, time

user32 = ctypes.windll.user32
gdi32 = ctypes.windll.gdi32
user32.SetProcessDPIAware()

def windows():
    res = []
    @ctypes.WINFUNCTYPE(ctypes.c_bool, wt.HWND, wt.LPARAM)
    def cb(h, _):
        if user32.IsWindowVisible(h):
            n = user32.GetWindowTextLengthW(h)
            if n:
                b = ctypes.create_unicode_buffer(n + 1)
                user32.GetWindowTextW(h, b, n + 1)
                res.append((h, b.value))
        return True
    user32.EnumWindows(cb, 0)
    return res

def find(title):
    for h, t in windows():
        if t.startswith(title):
            return h
    sys.exit('no window "%s"' % title)

def shot(h, out, client=True):
    from PIL import Image
    r = wt.RECT()
    if client:
        user32.GetClientRect(h, ctypes.byref(r))
    else:
        user32.GetWindowRect(h, ctypes.byref(r))
    w, hh = r.right - r.left, r.bottom - r.top
    hdc = user32.GetWindowDC(h)
    mdc = gdi32.CreateCompatibleDC(hdc)
    bmp = gdi32.CreateCompatibleBitmap(hdc, w, hh)
    gdi32.SelectObject(mdc, bmp)
    user32.PrintWindow(h, mdc, 3 if client else 2)   # PW_CLIENTONLY | PW_RENDERFULLCONTENT
    class BIH(ctypes.Structure):
        _fields_ = [('biSize', wt.DWORD), ('biWidth', wt.LONG), ('biHeight', wt.LONG),
                    ('biPlanes', wt.WORD), ('biBitCount', wt.WORD), ('biCompression', wt.DWORD),
                    ('biSizeImage', wt.DWORD), ('biXPelsPerMeter', wt.LONG),
                    ('biYPelsPerMeter', wt.LONG), ('biClrUsed', wt.DWORD), ('biClrImportant', wt.DWORD)]
    bi = BIH(ctypes.sizeof(BIH), w, -hh, 1, 32, 0, 0, 0, 0, 0, 0)
    buf = ctypes.create_string_buffer(w * hh * 4)
    gdi32.GetDIBits(mdc, bmp, 0, hh, buf, ctypes.byref(bi), 0)
    gdi32.DeleteObject(bmp); gdi32.DeleteDC(mdc); user32.ReleaseDC(h, hdc)
    Image.frombuffer('RGB', (w, hh), buf.raw, 'raw', 'BGRX', 0, 1).save(out)
    print(out, w, hh)

VK = {'esc': 0x1B, 'space': 0x20, 'return': 0x0D, 'enter': 0x0D, 'tab': 0x09,
      'left': 0x25, 'up': 0x26, 'right': 0x27, 'down': 0x28, 'ctrl': 0x11, 'alt': 0x12}

VK.update({'f%d' % i: 0x6F + i for i in range(1, 13)})

def vkey(name):
    return VK.get(name) or (ord(name.upper()) if len(name) == 1 else int(name, 0))

def key(h, name, ms=80):
    """name may be a combination such as ctrl+f5 (DOSBox: raw screenshot)."""
    vks = [vkey(n) for n in name.split('+')]
    user32.ShowWindow(h, 9)
    user32.SetForegroundWindow(h)
    time.sleep(0.3)
    for vk in vks:
        user32.keybd_event(vk, user32.MapVirtualKeyW(vk, 0), 0, 0)
        time.sleep(0.03)
    time.sleep(ms / 1000)
    for vk in reversed(vks):
        user32.keybd_event(vk, user32.MapVirtualKeyW(vk, 0), 2, 0)

if __name__ == '__main__':
    c = sys.argv[1]
    if c == 'list':
        for h, t in windows(): print(hex(h), t)
    elif c == 'shot':
        shot(find(sys.argv[2]), sys.argv[3], '--window' not in sys.argv)
    elif c == 'key':
        key(find(sys.argv[2]), sys.argv[3], int(sys.argv[4]) if len(sys.argv) > 4 else 80)
