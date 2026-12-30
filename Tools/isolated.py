"""Run scratch clients on a private noninteractive station, never on WinSta0."""
import argparse
from contextlib import contextmanager
import ctypes as c
from ctypes.wintypes import DWORD, BOOL, HANDLE, WORD, LPWSTR, LPCWSTR
from pathlib import Path
import subprocess
import sys
import uuid

user = c.WinDLL("user32", use_last_error=True)
kernel = c.WinDLL("kernel32", use_last_error=True)
ptr = c.c_void_p

class Startup(c.Structure):
    _fields_ = [('size', DWORD), ('reserved', LPWSTR), ('desktop', LPWSTR), ('title', LPWSTR),
                ('placement', DWORD * 7), ('flags', DWORD), ('show', WORD), ('bytes', WORD),
                ('aux', ptr), ('stdin', HANDLE), ('stdout', HANDLE), ('stderr', HANDLE)]

class Process(c.Structure):
    _fields_ = [('process', HANDLE), ('thread', HANDLE), ('pid', DWORD), ('tid', DWORD)]

def api(lib, name, result, *args):
    f = getattr(lib, name)
    f.restype, f.argtypes = result, args
    def call(*values):
        value = f(*values)
        if not value:
            raise c.WinError(c.get_last_error())
        return value
    return call

create = api(user, "CreateDesktopW", HANDLE, LPCWSTR, ptr, ptr, DWORD, DWORD, ptr)
close = api(user, "CloseDesktop", BOOL, HANDLE)
station_create = api(user, "CreateWindowStationW", HANDLE, LPCWSTR, DWORD, DWORD, ptr)
station_get = api(user, "GetProcessWindowStation", HANDLE)
station_set = api(user, "SetProcessWindowStation", BOOL, HANDLE)
station_close = api(user, "CloseWindowStation", BOOL, HANDLE)
input_desktop = api(user, "OpenInputDesktop", HANDLE, DWORD, BOOL, DWORD)
thread_desktop = api(user, "GetThreadDesktop", HANDLE, DWORD)
get_info = api(user, "GetUserObjectInformationW", BOOL, HANDLE, c.c_int, ptr, DWORD, ptr)
start = api(kernel, "CreateProcessW", BOOL, LPCWSTR, LPWSTR, ptr, ptr, BOOL, DWORD, ptr, LPCWSTR, ptr, ptr)
release = api(kernel, "CloseHandle", BOOL, HANDLE)
wait = kernel.WaitForSingleObject
wait.restype, wait.argtypes = DWORD, (HANDLE, DWORD)
exit_code = api(kernel, "GetExitCodeProcess", BOOL, HANDLE, ptr)
stop = api(kernel, "TerminateProcess", BOOL, HANDLE, DWORD)

def desktop_name(handle):
    name = c.create_unicode_buffer(256)
    get_info(handle, 2, name, c.sizeof(name), None)
    return name.value

def check_inactive(target):
    active = input_desktop(0, False, 1)
    try:
        if desktop_name(active).casefold() == target.casefold():
            raise RuntimeError("Test desktop is active")
    finally:
        close(active)

def check_station(handle, expected):
    flags = (DWORD * 3)()  # USEROBJECTFLAGS, dwFlags & WSF_VISIBLE
    get_info(handle, 1, flags, c.sizeof(flags), None)
    if (desktop_name(handle) != expected or expected.casefold() == "winsta0"
            or flags[2] & 1):
        raise RuntimeError("No private noninteractive window station. Skipping test.")

@contextmanager
def isolated_desktop():
    # A second desktop on WinSta0 can still share pointer clipping. Keep
    # the process away from the interactive station for its whole lifetime.
    # Do not save or restore the user's pointer, even on failure.
    name = 'HammTest_' + uuid.uuid4().hex
    previous = station_get()
    # Let Windows choose the station name for this logon. Explicit station
    # names require admin rights. Only the desktop needs a unique name.
    station = station_create(None, 0, 0x0000037F, None)
    try:
        station_name = desktop_name(station)
        check_station(station, station_name)
        station_set(station)
        try:
            handle = create(name, None, None, 0, 0x01ff, None)
        finally:
            station_set(previous)
        try:
            check_inactive(name)
            yield station_name, name, handle
        finally:
            close(handle)
    finally:
        station_close(station)

def probe(station, name):
    check_station(station_get(), station)
    if desktop_name(thread_desktop(kernel.GetCurrentThreadId())) != name:
        return 2
    # Create an ordinary hidden window only after confirming separation.
    create_window = api(user, 'CreateWindowExW', HANDLE, DWORD, LPCWSTR, LPCWSTR,
                        DWORD, c.c_int, c.c_int, c.c_int, c.c_int, HANDLE, HANDLE, HANDLE, ptr)
    hwnd = create_window(0, 'STATIC', 'HammVulkan desktop check', 0x80000000,
                         0, 0, 80, 40, None, None, None, None)
    try:
        tid = api(user, 'GetWindowThreadProcessId', DWORD, HANDLE, ptr)(hwnd, None)
        return 0 if desktop_name(thread_desktop(tid)) == name else 3
    finally:
        api(user, "DestroyWindow", BOOL, HANDLE)(hwnd)

def launch(station, name, argv, cwd, timeout):
    startup, proc = Startup(), Process()
    startup.size = c.sizeof(startup)
    startup.desktop = station + '\\' + name
    startup.flags, startup.show = 1, 0  # STARTF_USESHOWWINDOW, SW_HIDE
    cmd = c.create_unicode_buffer(subprocess.list2cmdline(argv))
    check_inactive(name)
    start(argv[0], cmd, None, None, False, subprocess.CREATE_NO_WINDOW,
          None, str(cwd), c.byref(startup), c.byref(proc))
    try:
        try:
            status = wait(proc.process, timeout * 1000)
            if status == 258:
                raise TimeoutError("Isolated process timed out")
            if status != 0:
                raise c.WinError(c.get_last_error())
            code = DWORD()
            exit_code(proc.process, c.byref(code))
            if code.value:
                raise subprocess.CalledProcessError(code.value, argv)
        finally:
            if wait(proc.process, 0) == 258:
                stop(proc.process, 1)
                wait(proc.process, 5000)
    finally:
        release(proc.thread)
        release(proc.process)

@contextmanager
def verified_desktop(cwd):
    """Prove that a child creates windows on the private station before use."""
    with isolated_desktop() as (station, name, handle):
        launch(station, name, [sys.executable, '-B', str(Path(__file__).resolve()), '--probe', station, name],
               cwd, 10)
        yield station, name, handle

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--self-test', action='store_true')
    mode.add_argument('--system', type=Path, help='System folder in the isolated test copy')
    parser.add_argument('--timeout', type=int, default=115)
    parser.add_argument('args', nargs=argparse.REMAINDER)
    opts = parser.parse_args()
    with verified_desktop(Path.cwd()) as (station, name, _):
        print('Hidden test window verified on separate desktop.', flush=True)
        print('Noninteractive window station verified in child process.', flush=True)
        if opts.self_test:
            return
        system = opts.system.resolve(strict=True)
        exe = (system / 'UT2004.exe').resolve(strict=True)
        args = opts.args[1:] if opts.args[:1] == ['--'] else opts.args
        routes = {f'{level}?Game=XGame.xDeathMatch?Mutator=HammRoute.{mode}?NumBots=0?MinPlayers=0?bAutoNumBots=False'
                  for level in ('DM-VulkanLab', 'DM-HammLab') for mode in ('Run', 'Stills')}
        captures = {f'{level}?Game=XGame.xDeathMatch?Mutator=HammRoute.Paydor?NumBots=0?MinPlayers=0?bAutoNumBots=False'
                    for level in ('DM-VulkanLab', 'DM-Icetomb')}
        routes.update(captures)
        if not 1 <= opts.timeout <= 3600 or not args or args[0] not in routes:
            parser.error('Supply a local test URL and a 1-3600 second timeout')
        if not system.parent.name.endswith('-Bench') or not (system.parent / '.hamm-source').is_file() or exe.parent != system:
            parser.error('Use a separate test copy')
        if any(s.lower().startswith(('-fullscreen', '-sound')) for s in args):
            parser.error('Tests must stay windowed and silent')
        # A running instance might receive the second launch via IPC.
        processes = subprocess.check_output(['tasklist.exe', '/FO', 'CSV', '/NH'],
                                            creationflags=subprocess.CREATE_NO_WINDOW)
        if any(line.lower().startswith((b'"ut2004', b'"unrealed')) for line in processes.splitlines()):
            raise RuntimeError('UT2004 or UnrealEd is already running. Skipping test.')
        launch(station, name, [str(exe), *args, '-newwindow', '-nosplash', '-windowed', '-nosound',
                      '-nomouse', '-nojoy', '-unattended', '-forcelogflush'], system, opts.timeout)

if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == '--probe':
        sys.exit(probe(sys.argv[2], sys.argv[3]))
    main()
