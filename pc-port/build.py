"""Compile the port.   usage: python build.py [test [HR]]   Without test: ganbaride.exe and settings.exe here, and the arcade version in ../arcade-pc.   ("test" = runner without a window, HR = its picture size, 1 = as on the DS)"""
import subprocess, sys, os, glob
from concurrent.futures import ThreadPoolExecutor
os.chdir(os.path.dirname(os.path.abspath(__file__)))
CC = os.path.abspath('tools/w64devkit/bin/gcc.exe'); SDL = 'tools/SDL3-3.4.22/x86_64-w64-mingw32'
os.makedirs('obj', exist_ok=True); test = 'test' in sys.argv; HR = (sys.argv[2:] + ['1'])[0] if test else '4'
def cc(f):
    o = 'obj/' + os.path.basename(f)[:-2] + (HR if f.startswith('src') else '') + '.o'
    deps = [f, 'src/cpu.h'] + (['src/hw.h', 'src/net.h', 'src/arcade.h', 'src/skills.h'] if f.startswith('src') else [])
    if os.path.exists(o) and os.path.getmtime(o) > max(map(os.path.getmtime, deps)): return o, 0, ''
    opt = ['-O1', '-w'] if f.startswith('gen') else ['-O3' if 'gpu' in f else '-O2', '-fopenmp', '-msse4.1', '-DHR=' + HR, '-Wall', '-Wno-parentheses', '-Wno-misleading-indentation', '-Wno-unused-result']
    p = subprocess.run([CC, *opt, '-fno-strict-aliasing', '-fwrapv', '-c', f, '-o', o, f'-I{SDL}/include'], capture_output=True, text=True)
    return o, p.returncode, p.stderr
src = sorted(glob.glob('gen/*.c')) + [f.replace('\\', '/') for f in glob.glob('src/*.c') if os.path.basename(f) not in (('main.c',) if test else ('stub.c', 'selftest.c'))]
with ThreadPoolExecutor(max(1, os.cpu_count() - 4)) as ex: res = list(ex.map(cc, [f.replace('\\', '/') for f in src]))
for o, rc, err in res:
    if err: print(err[:3000])
if any(rc for _, rc, _ in res): sys.exit(1)
out = ('boot-test.exe' if HR == '1' else f'boot-test{HR}.exe') if test else 'ganbaride.exe'
p = subprocess.run([CC, '-fopenmp', '-o', out, *[o for o, *_ in res], *([] if test else ['-mwindows', f'-L{SDL}/lib', '-lSDL3', '-ldwmapi']), '-lws2_32'], capture_output=True, text=True)
if not test and not os.path.exists('SDL3.dll'): __import__('shutil').copy(SDL + '/bin/SDL3.dll', '.')
if not test:                                       # the settings program and the start window of the arcade version, with the C# compiler that is part of Windows
    import shutil; A = '../arcade-pc'; os.makedirs(A, exist_ok=True)
    for name, to in (('settings', '.'), ('settings', A), ('arcade', A)):
        q = subprocess.run([os.environ['WINDIR'] + r'\Microsoft.NET\Framework64\v4.0.30319\csc.exe', '/nologo', '/target:winexe', '/platform:x64', '/optimize+', '/codepage:65001', '/win32manifest:src\\settings.manifest', f'/out:{to}/{name}.exe', f'src\\{name}.cs'], capture_output=True, text=True, errors='replace')
        print(q.stdout[:3000] or f'built {to}/{name}.exe')
    for f in ('ganbaride.exe', 'SDL3.dll', 'zh-hant.dat', 'cards-hd.dat'):          # the arcade version's own folder. Its settings.ini and arcade.sav are never touched here
        if p.returncode == 0 and os.path.exists(f) and (not os.path.exists(f'{A}/{f}') or os.path.getmtime(f'{A}/{f}') != os.path.getmtime(f)): shutil.copy2(f, A)
print(p.stderr[:3000] or 'built ' + out); sys.exit(p.returncode)
