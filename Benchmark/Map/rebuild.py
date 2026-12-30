"""Rebuild DM-VulkanLab using a private Windows UT2004 3374 copy on an inactive desktop."""
import argparse, ctypes as c, os, re, shutil, subprocess, sys, tempfile, time
from pathlib import Path
from preview import pixels,update
src=Path(__file__).resolve().parent
root=src.parents[1]
sys.path.insert(0,str(root/'Tools'))
import isolated as iso

def quiet():
    ps=subprocess.check_output(['tasklist.exe','/fo','csv','/nh'],creationflags=subprocess.CREATE_NO_WINDOW)
    if any(line.lower().startswith((b'"ut2004',b'"unrealed')) for line in ps.splitlines()):
        raise RuntimeError('UT2004 or UnrealEd is busy. No editor launched.')

def scratch(game,base,dxvk):
    game=game.resolve(strict=True)
    system=base/'System'
    for d in ('Maps','Textures','StaticMeshes','System','Cache','ScreenShots'):
        (base/d).mkdir()
    for f in (game/'System').iterdir():
        if not f.is_file() or f.name.lower() in ('d3d9.dll','dxgi.dll','d3d11.dll','hammlabmaterials.u'):continue
        if f.suffix.lower() in ('.u','.dll','.int','.ttf','.bmp') or f.name.lower() in (
                'unrealed.exe','ucc.exe','default.ini','defunrealed.ini','defuser.ini'):
            shutil.copyfile(f,system/f.name)
    if dxvk is not None:
        shutil.copyfile(dxvk.resolve(strict=True),system/'d3d9.dll')
    if (game/'System/editorres').is_dir():
        shutil.copytree(game/'System/editorres',system/'editorres')
    default=(system/'Default.ini').read_text(encoding='utf-8-sig')
    default=re.sub('(?m)^RenderDevice=.*','RenderDevice=D3D9Drv.D3D9RenderDevice',default)
    default=default.replace('UseSound=True','UseSound=False')
    for d in ('KarmaData','Speech'):
        default=default.replace('=../'+d,'='+(game/d).as_posix())
    paths=['Paths='+(game/d).as_posix()+'/*.'+suffix for d,suffix in (
        ('Maps','ut2'),('Textures','utx'),('StaticMeshes','usx'),('Sounds','uax'),('Animations','ukx'))]
    default=default.replace('Paths=../System/*.u','Paths=../System/*.u\n'+'\n'.join(paths))
    (system/'Ed.ini').write_text(default,encoding='utf-8')
    cfg=(system/'DefUnrealEd.ini').read_text(encoding='utf-8-sig').replace('AutoSave=True','AutoSave=False')
    (system/'UnrealEd.ini').write_text(cfg,encoding='utf-8')
    subprocess.run([sys.executable,'-B',str(src/'generate.py')],cwd=base,check=True)
    for line in (base/'build.txt').read_text().splitlines():
        m=re.fullmatch(r'OBJ LOAD FILE="\.\.\\((?:StaticMeshes|Textures)\\[\w.-]+)"',line)
        if m and m[1]!=r'Textures\HammLabMaterials.utx':
            shutil.copyfile(game/m[1],base/m[1])
    return system

def materials(system):
    """Import the static mipmapped calibration tiles into the texture package."""
    quiet()
    base=system.parent
    classes=base/'HammLabMaterials/Classes'
    classes.mkdir(parents=True)
    code=(src/'LabTiles.uc').read_text(encoding='ascii')
    imports=(base/'materials.txt').read_text(encoding='ascii')
    (classes/'LabTiles.uc').write_text(code.replace('// IMPORTS',imports),encoding='ascii')
    cfg=re.sub('(?im)^EditPackages=.*\n','',(system/'Ed.ini').read_text(encoding='utf-8'))
    cfg=cfg.replace('[Editor.EditorEngine]','[Editor.EditorEngine]\nEditPackages=Core\nEditPackages=Engine\nEditPackages=HammLabMaterials')
    (system/'LabTiles.ini').write_text(cfg,encoding='utf-8')
    with iso.verified_desktop(base) as (station,name,h):
        quiet()
        iso.launch(station,name,[str(system/'UCC.exe'),'make','-ini=LabTiles.ini','-nosound',
                         '-unattended','-log=LabTiles.log'],system,90)
    (system/'HammLabMaterials.u').rename(base/'Textures/HammLabMaterials.utx')

def invoke(desktop,pid,proc,macro,output):
    # Enumerate only windows of our own isolated process. Never use global
    # foreground-window, mouse or keyboard operations.
    win=iso.user
    callback=c.WINFUNCTYPE(iso.BOOL,iso.HANDLE,c.c_ssize_t)
    found={}
    frame='UnrealEdUnrealWEditorFrame'
    def seek(target):
        @callback
        def cb(hwnd,lp):
            p=iso.DWORD()
            win.GetWindowThreadProcessId(iso.HANDLE(hwnd),c.byref(p))
            if p.value==pid:
                cls=c.create_unicode_buffer(256)
                win.GetClassNameW(iso.HANDLE(hwnd),cls,256)
                if cls.value==target:
                    found[target]=iso.HANDLE(hwnd)
                    return 0
            return 1
        return cb
    start=time.monotonic()
    while time.monotonic()-start<55:
        if iso.wait(proc,0)!=258:raise RuntimeError('Editor exited during initialization')
        win.EnumDesktopWindows(iso.HANDLE(desktop),seek(frame),0)
        if frame in found:
            win.EnumChildWindows(found[frame],seek('Edit'),0)
            if 'Edit' in found:break
        time.sleep(.5)
    field=found['Edit']
    time.sleep(2)
    result=c.c_size_t()
    def send(msg,key,arg):
        if not win.SendMessageTimeoutW(field,msg,key,arg,0x0001,135000,c.byref(result)):
            raise c.WinError(c.get_last_error())
    send(12,0,c.c_wchar_p('EXEC ..\\'+macro+'.txt'))
    send(0x100,13,0x001C0001)
    send(0x101,13,c.c_ssize_t(0xC0010001))
    timeout=time.monotonic()+120
    while not output.exists() and time.monotonic()<timeout:
        if iso.wait(proc,0)!=258:break
        time.sleep(.5)
    if not output.is_file():raise RuntimeError('Editor did not complete its export')
    time.sleep(1)
    if output.suffix=='.t3d' and not output.read_bytes().strip().endswith(b'End Map'):raise RuntimeError('Incomplete map export')
    win.PostMessageW(found[frame],0x10,0,0)
    iso.wait(proc,5000)

def bake(system,macro,output):
    base=system.parent
    exe=(system/'UnrealEd.exe').resolve(strict=True)
    if exe.parent!=system.resolve() or 'steamapps' in str(exe).lower():
        raise ValueError('Not a scratch editor')
    quiet()
    with iso.verified_desktop(base) as (station,name,h):
        startup=iso.Startup();proc=iso.Process()
        startup.size=c.sizeof(startup)
        startup.desktop=station+'\\'+name
        startup.flags,startup.show=1,0
        args=[str(exe),'-ini=Ed.ini','-nosplash','-nobrowser','-nosound','-unattended','-forcelogflush']
        cmd=c.create_unicode_buffer(subprocess.list2cmdline(args))
        quiet()
        iso.check_inactive(name)
        iso.start(str(exe),cmd,None,None,False,subprocess.CREATE_NO_WINDOW,None,str(system),c.byref(startup),c.byref(proc))
        try:
            print('Private editor PID',proc.pid,flush=True)
            invoke(h,proc.pid,proc.process,macro,output)
        finally:
            # Close only the private process handle created here. Some versions
            # display a modal save prompt even after the explicit MAP SAVE.
            if iso.wait(proc.process,0)==258:
                iso.stop(proc.process,1)
                iso.wait(proc.process,5000)
            iso.release(proc.thread)
            iso.release(proc.process)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game',type=Path)
    parser.add_argument('--dxvk',type=Path,help='Optional custom D3D9 DLL for UnrealEd in the private build folder only')
    args=parser.parse_args()
    pixels()  # Check the preview before starting the private build tools.
    quiet()
    base=Path(tempfile.mkdtemp(prefix='HammMap-')).resolve()
    print('Staging:',base,flush=True)
    system=scratch(args.game,base,args.dxvk)
    materials(system)
    bake(system,'build',base/'HammOut.t3d')
    update(base/'Maps/DM-VulkanLab.ut2',base/'Textures/HammLabMaterials.utx',system/'DM-VulkanLab.ucl')
    for f in ('Maps/DM-VulkanLab.ut2','Textures/HammLabMaterials.utx','System/DM-VulkanLab.ucl',
              'DM-VulkanLab.t3d','build.txt','materials.txt'):
        shutil.copyfile(base/f,src/Path(f).name)
    print('Build complete',src)

if __name__=='__main__':main()
