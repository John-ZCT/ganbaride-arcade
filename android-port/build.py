"""Build the Android version.   usage: python build.py [release] [arcade [pretend]] [x86_64] [test [cpu]]
release = to pass on, in ../release: only our own code and the Chinese lettering, nothing of the game. Without it, the app also gets the Chinese story and the large cards, if they have been made.
arcade = the arcade version, an app of its own (home.ganbaride.arcade) beside the normal one; pretend = its lobby asks servers on this computer, for tests with the simulated phone. Needs only what Android Studio has installed: NDK, build-tools, platform and its Java. x86_64 = for the simulated phone, test = the runner without a window (pc-port/src/stub.c) as a command line program, which also has the converted code (pc-port/recomp.py), cpu = without the graphics chip, as on the PC"""
import subprocess, sys, os, glob, shutil, zipfile, secrets
from concurrent.futures import ThreadPoolExecutor
H = os.path.dirname(os.path.abspath(__file__)); os.chdir(H); P = '../pc-port/'
SDK = os.environ.get('ANDROID_HOME') or os.environ['LOCALAPPDATA'] + '/Android/Sdk'; last = lambda p: sorted(glob.glob(f'{SDK}/{p}/*'), key=lambda x: [int(n) if n.isdigit() else 0 for n in os.path.basename(x).replace('-', '.').split('.')])[-1].replace('\\', '/')
VERSION, NAME = 8, '1.7.1'
CC = last('ndk') + '/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe'; abi = 'x86_64' if 'x86_64' in sys.argv else 'arm64-v8a'; test = 'test' in sys.argv; release = 'release' in sys.argv; ar = 'arcade' in sys.argv; cpu = 'cpu' in sys.argv
TARGET = ['--target=' + ('x86_64' if abi == 'x86_64' else 'aarch64') + '-linux-android26']; OUT = f'obj/{abi}' + ('-cpu' if cpu else '') + '-test' * test; os.makedirs(OUT, exist_ok=True)
CF = TARGET + ['-fPIC', '-fno-strict-aliasing', '-fwrapv', '-fsigned-char', '-ffp-contract=off', '-fopenmp', '-g0'] + (['-msse4.1'] if abi == 'x86_64' else [])       # signed-char and fp-contract: count as on the PC

def cc(f):
    mock = ['-DWALK'] * (not test) + ['-DPRETEND'] if 'pretend' in sys.argv and f.endswith('/net.c') else ['-DWALK'] * (not test); o = f'{OUT}/{os.path.basename(f)[:-2]}{"-pretend" * ("-DPRETEND" in mock)}.o'; gen = '/gen/' in f; deps = [f, P + 'src/cpu.h'] + ([] if gen else [P + 'src/hw.h', P + 'src/port.h', P + 'src/gles.h', P + 'src/net.h', P + 'src/walk.h', P + 'src/arcade.h'])
    if os.path.exists(o) and os.path.getmtime(o) > max(map(os.path.getmtime, deps)): return o, 0, ''
    p = subprocess.run([CC, *CF, *mock, *(['-O1', '-w'] if gen else ['-O3' if 'gpu' in f else '-O2', '-DHR=4' if cpu else '-DGPU', '-Wall', '-Wno-parentheses', '-Wno-misleading-indentation', '-Wno-unused-result', '-Wno-logical-op-parentheses', '-Wno-bitwise-op-parentheses', '-Wno-shift-op-parentheses', '-Wno-dangling-else', '-Wno-logical-not-parentheses']), '-c', f, '-o', o], capture_output=True, text=True)
    return o, p.returncode, p.stderr
src = sorted(glob.glob(P + 'gen/*.c')) * test + sorted(f for f in glob.glob(P + 'src/*.c') if os.path.basename(f) not in ('main.c',) + (() if test else ('stub.c', 'selftest.c'))) + ([] if test else ['android.c'])
with ThreadPoolExecutor(max(1, os.cpu_count() - 6)) as ex: res = list(ex.map(cc, [f.replace('\\', '/') for f in src]))
for o, rc, err in res:
    if err: print(err[:3000])
if any(rc for _, rc, _ in res): sys.exit(1)
LD = [CC, *TARGET, '-fopenmp', '-static-openmp', *[o for o, *_ in res], '-lm', *([] if cpu else ['-lEGL', '-lGLESv3'])]
def run(*a, **k):
    p = subprocess.run([str(x) for x in a], capture_output=True, text=True, **k)
    if p.returncode: sys.exit(f'{a[0]}:\n' + (p.stderr or p.stdout)[:3000])
    return p.stdout
if test: run(*LD, '-pie', '-o', f'{OUT}/runner'); sys.exit(print('built runner ' + abi))

# the app: no Gradle, only the tools it would call
BT = last('build-tools'); JAR = last('platforms') + '/android.jar'; JDK = os.environ.get('JAVA_HOME') or 'C:/Program Files/Android/Android Studio/jbr'; ENV = dict(os.environ, JAVA_HOME=JDK); KEY = 'signing.keystore'; PASS = 'signing.pass'; APP = 'GanbaRide' + '-Arcade' * ar + '-pretend' * ('pretend' in sys.argv); APP = ('../release/' if release else '') + APP + '.apk' if abi == 'arm64-v8a' else f'{OUT}/{APP}-{abi}.apk'
run(*LD, '-shared', '-Wl,-soname,libgame.so', '-Wl,-z,max-page-size=16384', '-Wl,--no-undefined', '-s', '-llog', '-landroid', '-laaudio', '-o', f'{OUT}/libgame.so')
LIB = f'{OUT}/libgame.so'; OUT += '/arcade' * ar + '/release' * release; os.makedirs(OUT, exist_ok=True); man = open('AndroidManifest.xml', encoding='utf-8').read()
if ar: man = man.replace('    <uses-feature', ''.join(f'    <uses-permission android:name="android.permission.{x}" />\n' for x in ('INTERNET', 'ACCESS_WIFI_STATE', 'CHANGE_WIFI_MULTICAST_STATE')) + '    <uses-feature', 1).replace('@string/app"', '@string/app_arcade"').replace('@mipmap/icon"', '@mipmap/icon_arcade"')
open(f'{OUT}/AndroidManifest.xml', 'w', encoding='utf-8').write(man)
run(f'{BT}/aapt2', 'compile', '--dir', 'res', '-o', f'{OUT}/res.zip')
run(f'{BT}/aapt2', 'link', '-o', f'{OUT}/base.apk', '-I', JAR, '--manifest', f'{OUT}/AndroidManifest.xml', *(['--rename-manifest-package', 'home.ganbaride.arcade'] if ar else []), '--java', OUT, '--min-sdk-version', 26, '--target-sdk-version', 36, '--version-code', VERSION, '--version-name', NAME, f'{OUT}/res.zip')
shutil.rmtree(f'{OUT}/classes', ignore_errors=True); run(f'{JDK}/bin/javac', '-source', 11, '-target', 11, '-Xlint:-options', '-nowarn', '-encoding', 'utf-8', '-cp', JAR, '-d', f'{OUT}/classes', f'{OUT}/home/ganbaride/R.java', *glob.glob('java/home/ganbaride/*.java'))
run(f'{BT}/d8.bat', '--release', '--min-api', 26, '--lib', JAR, '--output', OUT, *glob.glob(f'{OUT}/classes/home/ganbaride/*.class'), env=ENV)
with zipfile.ZipFile(f'{OUT}/base.apk', 'a') as z:             # the game file itself is never in it
    z.write(f'{OUT}/classes.dex', 'classes.dex', zipfile.ZIP_DEFLATED); z.write(LIB, f'lib/{abi}/libgame.so')
    zh = 'zh-hant-menus.dat' if release or not os.path.exists(P + 'zh-hant.dat') else 'zh-hant.dat'
    for n in ('ja.dat', zh, *['cards-hd.dat'] * (not release)):
        if os.path.exists(P + n): z.write(P + n, 'assets/' + n, zipfile.ZIP_STORED if n == 'cards-hd.dat' else zipfile.ZIP_DEFLATED)
run(f'{BT}/zipalign', '-f', '-P', 16, 4, f'{OUT}/base.apk', f'{OUT}/aligned.apk')
if not os.path.exists(KEY):
    open(PASS, 'w').write(secrets.token_hex(16)); run(f'{JDK}/bin/keytool', '-genkeypair', '-keystore', KEY, '-storepass:file', PASS, '-alias', 'app', '-dname', 'CN=GanbaRide', '-keyalg', 'RSA', '-keysize', 2048, '-validity', 20000)      # keep both files, and to yourself: a phone takes an update only with the same key
run(f'{BT}/apksigner.bat', 'sign', '--v4-signing-enabled', 'false', '--ks', KEY, '--ks-pass', 'file:' + PASS, '--out', APP, f'{OUT}/aligned.apk', env=ENV); print('built', APP, os.path.getsize(APP) >> 20, 'MB')
