"""Compile the port.   usage: python build.py [release | test [HR]]
Without a word: ganbaride.exe and settings.exe here, and the arcade version in ../arcade-pc.
release = the two versions as one file each, in ../release: only our own code and the Chinese lettering, nothing of the game (it needs zh-hant-menus.dat and ja.dat, see ../zh-hant/build_pc.py)
test    = runner without a window, HR = its picture size, 1 = as on the DS. It also has the game's code converted to C (recomp.py), to compare the two ways"""
import subprocess, sys, os, glob, gzip, shutil
from concurrent.futures import ThreadPoolExecutor
os.chdir(os.path.dirname(os.path.abspath(__file__)))
CC = os.path.abspath('tools/w64devkit/bin/gcc.exe'); SDL = 'tools/SDL3-3.4.22/x86_64-w64-mingw32'
os.makedirs('obj', exist_ok=True); test = 'test' in sys.argv; HR = (sys.argv[2:] + ['1'])[0] if test else '4'
def cc(f):
    o = 'obj/' + os.path.basename(f)[:-2] + (HR if test else HR + 'w') * f.startswith('src') + '.o'
    deps = [f, 'src/cpu.h'] + (['src/hw.h', 'src/net.h', 'src/arcade.h', 'src/skills.h', 'src/walk.h'] if f.startswith('src') else [])
    if os.path.exists(o) and os.path.getmtime(o) > max(map(os.path.getmtime, deps)): return o, 0, ''
    opt = ['-O1', '-w'] if f.startswith('gen') else ['-O3' if 'gpu' in f else '-O2', '-fopenmp', '-msse4.1', '-DHR=' + HR, *([] if test else ['-DWALK']), '-Wall', '-Wno-parentheses', '-Wno-misleading-indentation', '-Wno-unused-result']
    p = subprocess.run([CC, *opt, '-fno-strict-aliasing', '-fwrapv', '-c', f, '-o', o, f'-I{SDL}/include'], capture_output=True, text=True)
    return o, p.returncode, p.stderr
src = sorted(glob.glob('gen/*.c')) * test + [f.replace('\\', '/') for f in glob.glob('src/*.c') if os.path.basename(f) not in (('main.c',) if test else ('stub.c', 'selftest.c'))]
with ThreadPoolExecutor(max(1, os.cpu_count() - 4)) as ex: res = list(ex.map(cc, [f.replace('\\', '/') for f in src]))
for o, rc, err in res:
    if err: print(err[:3000])
if any(rc for _, rc, _ in res): sys.exit(1)
release = 'release' in sys.argv; out = ('boot-test.exe' if HR == '1' else f'boot-test{HR}.exe') if test else 'obj/ganbaride.exe' if release else 'ganbaride.exe'
p = subprocess.run([CC, '-fopenmp', '-o', out, *[o for o, *_ in res], *([] if test else ['-mwindows', f'-L{SDL}/lib', '-lSDL3', '-ldwmapi']), *(['-s'] if release else []), '-lws2_32'], capture_output=True, text=True)
print(p.stderr[:3000] or 'built ' + out)
if test or p.returncode: sys.exit(p.returncode)

def cs(to, *a):                                    # the settings and the start window, with the C# compiler that is part of Windows
    q = subprocess.run([os.environ['WINDIR'] + r'\Microsoft.NET\Framework64\v4.0.30319\csc.exe', '/nologo', '/target:winexe', '/platform:x64', '/optimize+', '/codepage:65001', '/win32manifest:src\\settings.manifest', '/out:' + to, 'src\\settings.cs', *a], capture_output=True, text=True, errors='replace')
    print(q.stdout[:3000] or 'built ' + to); q.returncode and sys.exit(1)
if release:
    R = '../release'; os.makedirs(R, exist_ok=True); inside = []
    for f in (out, SDL + '/bin/SDL3.dll', 'zh-hant-menus.dat', 'ja.dat'):
        n = os.path.basename(f) + '.gz'; open('obj/' + n, 'wb').write(gzip.compress(open(f, 'rb').read(), 9, mtime=0)); inside.append(f'/resource:obj\\{n},{n}')
    for name, word in (('GanbaRide', []), ('GanbaRide-Arcade', ['/define:ARCADE'])): cs(f'{R}/{name}.exe', 'src\\start.cs', '/main:Start', *word, *inside)
else:
    A = '../arcade-pc'; os.makedirs(A, exist_ok=True); cs('settings.exe'); cs(A + '/arcade.exe', 'src\\start.cs', '/main:Start', '/define:ARCADE')
    if not os.path.exists('SDL3.dll'): shutil.copy(SDL + '/bin/SDL3.dll', '.')
    for f in ('ganbaride.exe', 'settings.exe', 'SDL3.dll', 'zh-hant.dat' if os.path.exists('zh-hant.dat') else 'zh-hant-menus.dat', 'ja.dat', 'cards-hd.dat'):          # the arcade version's own folder. Its settings.ini and arcade.sav are never touched here
        if os.path.exists(f) and (not os.path.exists(f'{A}/{f}') or os.path.getmtime(f'{A}/{f}') != os.path.getmtime(f)): shutil.copy2(f, A)
