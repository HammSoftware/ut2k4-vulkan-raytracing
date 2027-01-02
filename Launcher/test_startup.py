"""Exercise the installer on a noninteractive station without modifying game files."""
import argparse
from base64 import b64encode
from contextlib import contextmanager, redirect_stdout
import ctypes as c
from ctypes.wintypes import BOOL, DWORD, HANDLE, LPWSTR, RECT
import io
import mmap
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import traceback

root = Path(__file__).absolute().parents[1]
sys.path.insert(0, str(root/'Tools'))
import isolated as iso

user = iso.user
ptr = c.c_void_p
callback = c.WINFUNCTYPE(BOOL, HANDLE, ptr)
user.GetWindowThreadProcessId.argtypes = HANDLE, ptr
user.GetWindowTextW.argtypes = user.GetClassNameW.argtypes = HANDLE, LPWSTR, c.c_int
user.IsWindowEnabled.argtypes = (HANDLE,)
user.EnumDesktopWindows.argtypes = user.EnumChildWindows.argtypes = HANDLE, callback, ptr
user.PostMessageW.argtypes = HANDLE, c.c_uint, ptr, ptr
user.GetWindowRect.argtypes = HANDLE, c.POINTER(RECT)
user.GetClientRect.argtypes = HANDLE, c.POINTER(RECT)
user.GetWindowLongW.argtypes = HANDLE, c.c_int
user.GetParent.argtypes = (HANDLE,)
user.GetParent.restype = HANDLE
user.MapWindowPoints.argtypes = HANDLE, HANDLE, ptr, c.c_uint
user.GetDlgItem.argtypes = HANDLE, c.c_int
user.GetDlgItem.restype = HANDLE
user.GetDlgCtrlID.argtypes = (HANDLE,)
user.SendMessageTimeoutW.argtypes = (HANDLE, c.c_uint, ptr, ptr, c.c_uint, c.c_uint,
                                     c.POINTER(c.c_size_t))


def private_desktop(target):
    # OpenInputDesktop is only available to the supervisor on WinSta0.
    # Here we can directly verify the actual process station and UI thread.
    station, name = target
    iso.check_station(iso.station_get(), station)
    desk = iso.thread_desktop(iso.kernel.GetCurrentThreadId())
    if iso.desktop_name(desk) != name:
        raise RuntimeError('Launcher test worker is on the wrong desktop')
    return desk


def windows(pid, handle, children=False):
    found = []

    @callback
    def collect(hwnd, data):
        owner = DWORD()
        user.GetWindowThreadProcessId(hwnd, c.byref(owner))
        # IsWindowVisible also considers the desktop, which is deliberately
        # invisible on this station. Check the form/control's own WS_VISIBLE.
        if owner.value == pid and user.GetWindowLongW(hwnd, -16) & 0x10000000:
            title, cls = c.create_unicode_buffer(256), c.create_unicode_buffer(256)
            user.GetWindowTextW(hwnd, title, len(title))
            user.GetClassNameW(hwnd, cls, len(cls))
            found.append((hwnd, title.value, cls.value))
        return True

    enumerate_windows = user.EnumChildWindows if children else user.EnumDesktopWindows
    c.set_last_error(0)
    if not enumerate_windows(handle, collect, None) and not children:
        # The isolated desktop can still be empty while the first window
        # is being created. The caller polls until its startup deadline.
        error = c.get_last_error()
        if error or found:
            raise c.WinError(error)
    return found


def window_text(hwnd):
    # GetWindowText may return an empty string for controls in another process.
    # Use the system-marshalled WM_GETTEXT, bounded in both size and time.
    buffer = c.create_unicode_buffer(32768)
    copied = c.c_size_t()
    if not user.SendMessageTimeoutW(hwnd, 0x000D, len(buffer), c.byref(buffer),
                                    0x0002, 1500, c.byref(copied)):
        raise RuntimeError('Timed out reading dialog text')
    return buffer.value.strip()


def button(controls, label):
    matches = [h for h, t, cls in controls if t == label and '.BUTTON.' in cls.upper()]
    if len(matches) != 1 or not user.IsWindowEnabled(matches[0]):
        raise RuntimeError('Missing, duplicate or disabled button: ' + label)
    return matches[0]


def rect(hwnd):
    bounds = RECT()
    if not user.GetWindowRect(hwnd, c.byref(bounds)):
        raise c.WinError(c.get_last_error())
    return bounds


def check_layout(main, controls):
    style = user.GetWindowLongW(main, -16)  # GWL_STYLE
    if not style or style & (0x00040000 | 0x00010000):  # WS_THICKFRAME | WS_MAXIMIZEBOX
        raise RuntimeError(f'Expected a fixed main window without Maximize, style={style:#x}')
    client = RECT()
    if not user.GetClientRect(main, c.byref(client)):
        raise c.WinError(c.get_last_error())
    # Compare in the layout's 900 x 692 units. Child rectangles may round
    # independently when the test machine uses fractional DPI scaling.
    expected = [
        ('Check for updates', 574, 28, 186, 40), ('About', 772, 28, 97, 40),
        ('Patch info', 711, 84, 158, 30), ('Browse…', 711, 120, 158, 46)]
    for y in (213, 318, 423, 528):
        expected.extend([('Install', 554, y, 137, 43), ('Uninstall', 703, y, 146, 43)])
    expected.extend([('Launch Lab', 410, 528, 132, 43),
                     ('Refresh', 505, 622, 99, 43), ('View log', 615, 622, 99, 43),
                     ('Launch game', 726, 622, 143, 43)])
    actual = []
    for h, text, cls in controls:
        if '.BUTTON.' in cls.upper():
            r = rect(h)
            user.MapWindowPoints(None, main, c.byref(r), 2)
            y = 692*r.top/client.bottom
            if ((text in ('Update', 'Install…') and abs(y-213) <= 4) or
                    (text == 'Upgrade' and abs(y-528) <= 4)):
                text = 'Install'
            actual.append((text, 900*r.left/client.right, y,
                           900*(r.right-r.left)/client.right, 692*(r.bottom-r.top)/client.bottom))
    if len(actual) != len(expected):
        raise RuntimeError(f'Expected {len(expected)} buttons, found {len(actual)}')
    for found, wanted in zip(sorted(actual), sorted(expected)):
        if found[0] != wanted[0] or any(abs(a-b) > 4 for a, b in zip(found[1:], wanted[1:])):
            raise RuntimeError(f'Button bounds {found}, expected {wanted}')


def dark_title(hwnd):
    # Inspect the actual window. DrawToBitmap does not paint DWM decorations.
    dark = BOOL()
    query = c.windll.dwmapi.DwmGetWindowAttribute
    query.argtypes = HANDLE, DWORD, ptr, DWORD
    for key in (20, 19):
        if query(hwnd, key, c.byref(dark), c.sizeof(dark)) == 0:
            return bool(dark.value)
    return None


def command(name, parent, target, control_id=0):
    private_desktop(name)
    if not user.PostMessageW(parent, 0x111, control_id, target):  # WM_COMMAND / BN_CLICKED
        raise c.WinError(c.get_last_error())


def wait_enabled(name, proc, parent):
    deadline = time.monotonic() + 5
    while not user.IsWindowEnabled(parent):
        private_desktop(name)
        if iso.wait(proc.process, 50) != 258 or time.monotonic() > deadline:
            raise RuntimeError('Dialog did not close')


def check_updates(name, proc, desk, main, controls):
    command(name, main, button(controls, 'Check for updates'))
    deadline = time.monotonic() + 30
    while time.monotonic() < deadline and iso.wait(proc.process, 75) == 258:
        private_desktop(name)
        for dialog, title, cls in windows(proc.pid, desk):
            if cls != '#32770':
                continue
            children = windows(proc.pid, dialog, True)
            texts = [window_text(h) for h, _, kind in children if kind == 'Static']
            message = ' '.join(' '.join(t.split()) for t in texts if t)
            if not message:
                continue
            print(f'Update result [{title}] {message}', flush=True)
            # A release prompt is the end of the network test. Never dispatch
            # Yes, an Enter key, a default action or a coordinate-based click.
            no = user.GetDlgItem(dialog, 7)  # IDNO
            visible = {h for h, _, kind in children if kind == 'Button'}
            single = next(iter(visible)) if len(visible) == 1 else None
            if title == 'Driver update' and no in visible:
                command(name, dialog, no, 7)
                print('Declined the download.', flush=True)
            elif title == 'Driver updates' and single and user.GetDlgCtrlID(single) in (1, 2):
                # Windows can identify the only button of MB_OK as IDCANCEL.
                command(name, dialog, single, user.GetDlgCtrlID(single))
                if 'timed out' in message.lower():
                    raise RuntimeError(message)
            else:
                raise RuntimeError(f'Update check failed [{title}] {message}')
            wait_enabled(name, proc, main)
            return
    raise RuntimeError('No update result dialog appeared')


def wait_dialog(name, proc, desk, title, ready='Close'):
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline and iso.wait(proc.process, 50) == 258:
        private_desktop(name)
        for dialog, text, cls in windows(proc.pid, desk):
            if cls == '#32770':
                raise RuntimeError('Unexpected dialog: ' + text)
            if text == title:
                children = windows(proc.pid, dialog, True)
                if any(t == ready for _, t, _ in children):
                    return dialog, children
    raise RuntimeError('Dialog unavailable: ' + title)


def check_reader(name, fields, rich):
    viewport = user.GetParent(rich)
    if viewport not in {h for h, _, _ in fields}:
        raise RuntimeError('Expected the Readme text inside its own scrolling viewport')
    if any(user.GetWindowLongW(h, -16) & 0x00300000 for h in (viewport, rich)):
        raise RuntimeError('Readme should have no native scrollbars')

    def send(hwnd, message, wparam=0, lparam=0):
        private_desktop(name)
        result = c.c_size_t()
        if not user.SendMessageTimeoutW(hwnd, message, wparam, lparam, 2, 1500, c.byref(result)):
            raise RuntimeError(f'Readme message {message:#x} timed out')
        return result.value

    def point(x, y):
        return (x & 0xffff) | ((y & 0xffff) << 16)

    def unselected(action):
        # EM_GETSEL packs both offsets into the result for this short guide.
        # No process-local selection pointers or RichEdit WM_USER messages.
        pair = send(rich, 0x00b0) & 0xffffffff
        if pair == 0xffffffff or (pair & 0xffff) != (pair >> 16):
            raise RuntimeError(f'Readme selection after {action}: {pair:#x}')

    def drag(hwnd, start, end):
        send(hwnd, 0x0201, 1, start)  # WM_LBUTTONDOWN / MK_LBUTTON
        try:
            send(hwnd, 0x0200, 1, end)  # WM_MOUSEMOVE
        finally:
            send(hwnd, 0x0202, 0, end)  # WM_LBUTTONUP

    def key(vk):
        send(viewport, 0x0100, vk, 1)  # WM_KEYDOWN
        send(viewport, 0x0101, vk, 0xc0000001)
        return rect(viewport).top - rect(rich).top

    area = rect(viewport)
    width, height = area.right - area.left, area.bottom - area.top
    title = point(width // 20, height // 32)
    drag(rich, title, point(width // 3, height // 5))
    unselected('drag')
    send(rich, 0x0203, 1, title)  # WM_LBUTTONDBLCLK
    send(rich, 0x0202, 0, title)
    unselected('double click')
    send(rich, 0x0102, 1, 1)  # Ctrl+A character, without changing global keyboard state
    unselected('Ctrl+A character')

    start = key(0x24)  # Home
    page = key(0x22)   # Page Down
    end = key(0x23)    # End
    if abs(start) > 1 or not start < page <= end or key(0x24) != start:
        raise RuntimeError(f'Readme keyboard scrolling failed: {start}, {page}, {end}')
    # WM_MOUSEWHEEL takes screen coordinates even though it targets just this control.
    send(viewport, 0x020a, (-120 & 0xffff) << 16, point(area.left + width//2, area.top + height//2))
    if not start < area.top - rect(rich).top <= end:
        raise RuntimeError('Readme mouse wheel did not scroll the document')
    key(0x24)
    x = width - round(9 * width / 704)
    drag(viewport, point(x, round(height * .04)), point(x, height - 4))
    content = rect(rich)
    if area.top - content.top != end or abs(area.bottom - content.bottom) > 1:
        raise RuntimeError('Dragging the Readme thumb did not reach the same position as End')
    key(0x24)
    unselected('scrolling')


# On a noninteractive station WinForms throws InvalidOperationException
# from ShowDialog. Load the actual forms from the same installer and
# show them modelessly instead, without changing its code or visibility flags.
DIALOG_HOST = r"""
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Windows.Forms
if ([Windows.Forms.SystemInformation]::UserInteractive) { exit 3 }
[Windows.Forms.Application]::EnableVisualStyles()
[Windows.Forms.Application]::SetCompatibleTextRenderingDefault($false)
[Windows.Forms.Application]::SetUnhandledExceptionMode('ThrowException')
$exe=[IO.Path]::Combine([Environment]::CurrentDirectory,'Vulkan for UT2K4.exe')
$assembly=[Reflection.Assembly]::Load([IO.File]::ReadAllBytes($exe))
$panel=$assembly.GetType('Hamm.PanelDialog',$true)
$icon=[Drawing.Icon]::ExtractAssociatedIcon($exe)
$flags=[Reflection.BindingFlags]'Public,NonPublic,Static'
$about=$panel.GetMethod('About',$flags).Invoke($null,@([single]1,$icon))
$reader=$panel.GetMethod('Reader',$flags).Invoke($null,@([single]1,$icon))
$patch=$panel.GetMethod('PatchInfo',$flags).Invoke($null,@($null,[single]1,$icon))
$reader.add_FormClosed({ $about.Enabled=$true })
$about.add_Shown({ $reader.Owner=$about; $reader.Show(); $about.Enabled=$false; $patch.Show() })
[Windows.Forms.Application]::Run($about)
"""


def check_dialogs(name, proc, desk, main):
    info, fields = wait_dialog(name, proc, desk, 'UT2004 patch information')
    expected_links = {'OldUnreal 3374 RC3  ·  Windows patch and release notes',
                      'All OldUnreal patches for UT2004', 'Vulkan for UT2K4 driver releases'}
    if not expected_links.issubset({title for _, title, _ in fields}):
        raise RuntimeError('Missing UT2004 or renderer patch links')
    command(name, info, button(fields, 'Close'))
    about, items = wait_dialog(name, proc, desk, 'About')
    readme, fields = wait_dialog(name, proc, desk, 'Readme')
    links = {'www.hamm-software.com', 'HammSoftware/ut2k4-vulkan-raytracing'}
    if not links.issubset({t for _, t, _ in items}):
        raise RuntimeError('Missing About link')
    themes = [dark_title(h) for h in (main, about, readme)]
    if any(t is not None for t in themes) and not all(themes):
        raise RuntimeError(f'Inconsistent title bar theme: {themes}')
    rich = [h for h, _, cls in fields if 'RICHEDIT' in cls.upper()]
    if len(rich) != 1:
        raise RuntimeError('Expected one WinForms RichTextBox in Readme')
    document = window_text(rich[0])
    if (len(document.splitlines()) < 2 or document.startswith(r'{\rtf')
            or 'runs natively inside UT2004' not in document or 'docs/screenshots/' in document
            or 'GPU support' not in document or 'Frame generation NVIDIA 2× or 4×' not in document
            or '| ---' in document or '| Radeon' in document
            or '## Install' in document or '**Launch game**' in document):
        raise RuntimeError('Readme is empty or displays unparsed markup')
    check_reader(name, fields, rich[0])
    command(name, readme, button(fields, 'Close'))
    wait_enabled(name, proc, about)
    close = button(items, 'Close')
    left, right, panel = rect(button(items, 'Readme')), rect(close), rect(about)
    if (left.right > right.left or left.left + left.right >= panel.left + panel.right
            or abs(left.top + left.bottom - right.top - right.bottom) > 4):
        raise RuntimeError('Readme should be left-aligned on the same row as Close')
    command(name, about, close)
    if iso.wait(proc.process, 5000) != 0:
        raise RuntimeError('Dialog host did not close')


def recovery_fixture(exe, game_source, target, desk):
    # Never point the launcher at the source game. Only the two ABI pins need
    # real input, all other files and both UT2004.exe markers are scratch data.
    with tempfile.TemporaryDirectory(prefix='Hamm-Recovery-') as tmp:
        scratch = Path(tmp).resolve(strict=True)
        package, game = scratch/'Package', scratch/'Test game & settings'
        system = game/'System'
        for folder in (system, package/'Driver', package/'System'):
            folder.mkdir(parents=True)
        for file in (exe.name, 'VERSION', 'Driver/VulkanDrv.dll', 'Driver/VulkanMenu.u'):
            shutil.copyfile(exe.parent/file, package/file)
        for dll in ('Core.dll', 'Engine.dll'):
            shutil.copyfile(game_source/'System'/dll, system/dll)
        # FindGame checks the package first. Force discovery into this sandbox
        # even before WM_SETTEXT selects the separate, compatible test folder.
        for folder in (package/'System', system):
            (folder/'UT2004.exe').write_bytes(b'Not an executable')
        (system/'UT2004.ini').write_bytes(
            b'[Engine.Engine]\r\nGUIController=GUI2K4.UT2K4GUIController\r\nRenderDevice=D3DDrv.D3DRenderDevice\r\n')
        check_window(package/exe.name, False, target, desk, game)


def check_recovery(name, proc, desk, main, controls, package, game):
    system = game/'System'
    driver = system/'VulkanDrv.dll'
    marker = system/'UT2004.exe'
    ini = system/'UT2004.ini'
    before_ini, before_files = ini.read_bytes(), set(system.iterdir())
    edits = [h for h, _, cls in controls if '.EDIT.' in cls.upper()]
    if len(edits) != 1 or window_text(edits[0]) != str(package):
        raise RuntimeError('Expected the disposable auto-detect target')
    result = c.c_size_t()
    path = c.create_unicode_buffer(str(game))
    if not user.SendMessageTimeoutW(edits[0], 0x000c, 0, c.byref(path), 2, 1500, c.byref(result)) or not result.value:
        raise RuntimeError('Could not set the disposable test game path')

    def wait_driver(label):
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline and iso.wait(proc.process, 60) == 258:
            private_desktop(name)
            items = windows(proc.pid, main, True)
            matches = [h for h, text, cls in items if text == label and '.BUTTON.' in cls.upper()]
            if matches and user.IsWindowEnabled(main):
                first = min(matches, key=lambda h: rect(h).top)
                if user.IsWindowEnabled(first):
                    return first
        raise RuntimeError('Driver button not available: ' + label)

    def verify_target():
        if (window_text(edits[0]) != str(game) or game.parent != package.parent or
                game.resolve() != game or marker.read_bytes() != b'Not an executable'):
            raise RuntimeError('Refusing to click outside the disposable game')

    def click_driver(label):
        target = wait_driver(label)
        verify_target()
        command(name, main, target)

    def confirm(title, accept, cancel=False):
        prompt, fields = wait_dialog(name, proc, desk, title, 'Cancel')
        if user.IsWindowEnabled(main):
            raise RuntimeError('Launcher remained active during confirmation')
        decline, proceed = button(fields, 'Cancel'), button(fields, accept)
        verify_target()
        command(name, prompt, decline if cancel else proceed)
        wait_enabled(name, proc, main)

    # Reproduce an external rebuild followed by uninstall. The receipt and
    # menu must go away, but the user's modified DLL must survive.
    click_driver('Install')
    wait_driver('Uninstall')
    if driver.read_bytes() != (package/'Driver'/driver.name).read_bytes():
        raise RuntimeError('Initial install did not place the driver')
    edited = b'Edited local driver'
    driver.write_bytes(edited)
    original_id = driver.stat().st_ino
    click_driver('Uninstall')
    confirm('Uninstall Vulkan driver?', 'Uninstall')
    for cancel in (True, False):
        wait_driver('Install…')
        if (set(system.iterdir()) != before_files | {driver} or ini.read_bytes() != before_ini or
                driver.read_bytes() != edited or driver.stat().st_ino != original_id):
            raise RuntimeError('Uninstall or Cancel lost the original file or left unexpected changes')
        click_driver('Install…')
        confirm('Back up existing files', 'Back up & install', cancel)

    wait_driver('Uninstall')
    backups = list(system.glob('VulkanDrv.dll.*.bak'))
    if (len(backups) != 1 or backups[0].read_bytes() != edited or backups[0].stat().st_ino != original_id or
            not (system/'.ut2004-option-Driver.dat').stat().st_size or
            ini.read_bytes() != before_ini.replace(b'GUI2K4.UT2K4GUIController', b'VulkanMenu.MenuController') or
            any((system/f).read_bytes() != (package/'Driver'/f).read_bytes() for f in ('VulkanDrv.dll', 'VulkanMenu.u'))):
        raise RuntimeError('Driver recovery did not preserve the original and publish the complete install')
    command(name, main, button(controls, 'View log'))
    log, fields = wait_dialog(name, proc, desk, 'Activity log')
    button(fields, 'Copy details')  # Check availability without touching the clipboard.
    command(name, log, button(fields, 'Details'))
    log, fields = wait_dialog(name, proc, desk, 'Activity log', 'Overview')
    documents = [window_text(h) for h, _, cls in fields if 'RICHEDIT' in cls.upper()]
    if not any(backups[0].name in text for text in documents):
        raise RuntimeError('Activity details did not show the actual backup name')
    command(name, log, button(fields, 'Overview'))
    log, fields = wait_dialog(name, proc, desk, 'Activity log', 'Details')
    command(name, log, button(fields, 'Close'))
    wait_enabled(name, proc, main)
    print('GUI install, external edit, uninstall, cancel and reinstall passed. Backup, receipt, INI, menu and activity details verified.')


def check(exe, selftest=False, online=False, recovery_game=None):
    if not exe.is_file() or exe.name != 'Vulkan for UT2K4.exe':
        raise ValueError('Missing installer executable')
    with iso.verified_desktop(exe.parent) as (station, name, _):
        if selftest:
            iso.launch(station, name, [str(exe), '--selftest'], exe.parent, 30)
            return
        # EnumDesktopWindows and USER handles are local to the station.
        # Keep the entire UI test, including the launcher, inside a fresh
        # worker. iso.launch deliberately doesn't inherit the console.
        args = [sys.executable, '-B', str(Path(__file__).resolve()), '--worker',
                station, name, str(exe)]
        if online:
            args.append('--check-updates')
        if recovery_game:
            args.extend(['--recovery-game', str(recovery_game.resolve(strict=True))])
        with mmap.mmap(-1, 65536, tagname=name) as report:
            try:
                iso.launch(station, name, args, exe.parent, 120)
            finally:
                print(report[:].split(b'\0', 1)[0].decode('utf-8'), end='', flush=True)


def worker(exe, online, target, recovery_game=None):
    if not exe.is_file() or exe.name != 'Vulkan for UT2K4.exe':
        raise ValueError('Missing installer executable')
    desk = private_desktop(target)
    if hasattr(user, 'SetThreadDpiAwarenessContext'):
        user.SetThreadDpiAwarenessContext(ptr(-4))  # DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    with mmap.mmap(-1, 65536, tagname=target[1]) as report, redirect_stdout(io.StringIO()) as log:
        try:
            if recovery_game:
                recovery_fixture(exe, recovery_game, target, desk)
                return
            check_window(exe, online, target, desk)
            print('Fixed frame, button bounds, UT2004 patch links, modeless About links, Readme selection, '
                  'scrolling and exit checked on a private station.')
        except Exception:
            traceback.print_exc(file=log)
            raise
        finally:
            report.write(log.getvalue().encode('utf-8')[:65535])


@contextmanager
def child(name, cwd, argv):
    proc = iso.Process()
    try:
        startup = iso.Startup()
        startup.size = c.sizeof(startup)
        startup.desktop = '\\'.join(name)
        cmd = c.create_unicode_buffer(subprocess.list2cmdline(argv))
        private_desktop(name)
        iso.start(argv[0], cmd, None, None, False, subprocess.CREATE_NO_WINDOW,
                  None, str(cwd), c.byref(startup), c.byref(proc))
        yield proc
        code = DWORD()
        iso.exit_code(proc.process, c.byref(code))
        if code.value:
            raise RuntimeError('Exit code ' + str(code.value))
    finally:
        if proc.process:
            if iso.wait(proc.process, 0) == 258:
                iso.stop(proc.process, 1)
                iso.wait(proc.process, 3000)
            iso.release(proc.thread)
            iso.release(proc.process)


def check_window(exe, online, name, desk, recovery=None):
    with child(name, exe.parent, [str(exe)]) as proc:
        deadline = time.monotonic() + 15
        stable = 0
        visible, controls, buttons = [], [], []
        while time.monotonic() < deadline:
            if iso.wait(proc.process, 100) != 258:
                raise RuntimeError('Launcher closed during startup')
            private_desktop(name)
            visible = windows(proc.pid, desk)
            for hwnd, title, cls in visible:
                if 'Framework' in title or cls == '#32770':
                    raise RuntimeError('Unexpected dialog: ' + title)
            forms = [h for h, t, _ in visible if t == 'Vulkan for UT2K4']
            if len(forms) != 1 or not user.IsWindowEnabled(forms[0]):
                stable = 0
                continue
            main = forms[0]
            controls = windows(proc.pid, main, True)
            if not any('.EDIT.' in cls.upper() for _, _, cls in controls):
                stable = 0
                continue
            buttons = sorted(t for _, t, cls in controls if '.BUTTON.' in cls.upper())
            expected = ['About','Patch info','Browse…','Refresh','View log','Launch game','Launch Lab','Check for updates']
            driver = next((t for t in buttons if t in ('Update', 'Install…')), 'Install')
            # Driver, NVIDIA, AMD/Intel and test map each own a button pair.
            expected += ['Uninstall'] * 4 + [driver, 'Install', 'Install',
                                             'Upgrade' if 'Upgrade' in buttons else 'Install']
            if buttons != sorted(expected):
                stable = 0
                continue
            stable += 1
            if stable >= 10:
                # The managed launcher should run natively on both Windows 11
                # architectures, even when the x64 game needs emulation.
                query = iso.api(iso.kernel, 'IsWow64Process2', BOOL, HANDLE, ptr, ptr)
                emulated, native = c.c_ushort(), c.c_ushort()
                query(proc.process, c.byref(emulated), c.byref(native))
                if native.value == 0xAA64 and sys.getwindowsversion().build < 26100 and emulated.value == 0x8664:
                    print('Windows before 24H2 runs the AnyCPU installer under x64 emulation')
                elif emulated.value or native.value not in (0x8664, 0xAA64):
                    raise RuntimeError(f'Unexpected launcher architecture {emulated.value:#x} on {native.value:#x}')
                else:
                    print('Native installer process on', 'x64' if native.value == 0x8664 else 'Arm64')
                check_layout(main, controls)
                if recovery is not None:
                    check_recovery(name, proc, desk, main, controls, exe.parent, recovery)
                    user.PostMessageW(main, 0x10, None, None)
                    if iso.wait(proc.process, 5000) != 0:
                        raise RuntimeError('Recovery test window did not close')
                    return
                button(controls, 'Patch info')
                if online:
                    check_updates(name, proc, desk, main, controls)
                button(controls, 'About')
                shell = str(Path(os.environ['SystemRoot'])/'System32/WindowsPowerShell/v1.0/powershell.exe')
                code = b64encode(DIALOG_HOST.encode('utf-16le')).decode('ascii')
                with child(name, exe.parent, [shell, '-STA', '-NoProfile', '-NonInteractive',
                                              '-EncodedCommand', code]) as host:
                    check_dialogs(name, host, desk, main)
                user.PostMessageW(main, 0x10, None, None)  # WM_CLOSE, only this test process.
                if iso.wait(proc.process, 5000) != 0:
                    raise RuntimeError('Launcher did not close')
                return
        raise RuntimeError(f'Main form or controls not ready: {len(visible)} windows, '
                           f'{len(controls)} controls, buttons: {buttons!r}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--selftest', action='store_true')
    mode.add_argument('--check-updates', action='store_true',
                      help='Check GitHub Releases through the installer and decline any download')
    mode.add_argument('--recovery-game', type=Path, metavar='UT2004',
                      help='Copy Core.dll and Engine.dll from UT2004 to test backup and reinstall in a disposable game')
    parser.add_argument('--worker', nargs=2, help=argparse.SUPPRESS)
    parser.add_argument('exe', nargs='?', type=Path, default=root/'Launcher'/'out'/'Vulkan for UT2K4.exe')
    args = parser.parse_args()
    if args.worker:
        worker(args.exe.absolute(), args.check_updates, args.worker, args.recovery_game)
    else:
        check(args.exe.absolute(), args.selftest, args.check_updates, args.recovery_game)
