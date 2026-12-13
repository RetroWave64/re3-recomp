"""Assemble the on-device build's toolchain for the APK (no game code in it).

Usage: python tools/pack_ondevice.py   (run by tools/build_ondevice.sh, which sets the env)

The public APK can't hold the recompiled game, so it holds what makes it on the phone from the
user's own ResidentEvil3.exe: pcrecomp's lifter (Python, with this project's patches applied),
Termux's Python 3.14, capstone and clang/lld 21 for Android, the NDK's headers and link stubs,
and this project's runtime compiled ahead (it holds none of the game). Writes:

  build/ondevice/jniLibs/arm64-v8a/  libSDL2.so and the three programs, named lib*.so so
                                     Android installs them where apps may run programs
  build/ondevice/assets/toolchain.zip      everything else, unpacked by the app once
  build/ondevice/assets/toolchain.version  its hash: a new one is unpacked again
  build/ondevice/assets/game.version       the hash of what the game's objects are made from: all
                                           of it but the runtime (re3/rt), with the programs; the
                                           app keeps its objects while this stays the same, so a
                                           new runtime alone only links again

Env: HERE (repo), PCRECOMP, NDK_TC (the NDK's toolchains/llvm/prebuilt/<host>), PLMPEG,
TERMUX (folder for the downloaded .deb files and their contents).
"""
import hashlib
import os
import re
import shutil
import sys
import urllib.request
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from undeb import undeb  # noqa: E402

HERE = os.environ['HERE']
PCRECOMP = os.environ['PCRECOMP']
NDK_TC = os.environ['NDK_TC']
PLMPEG = os.environ['PLMPEG']
TERMUX = os.environ['TERMUX']
REPO = 'https://packages.termux.dev/apt/termux-main/pool/main'
# Pinned: the versions the on-device build was tested with (aarch64).
DEBS = [
    'c/clang/clang_21.1.8-3_aarch64.deb',
    'libl/libllvm/libllvm_21.1.8-3_aarch64.deb',
    'l/lld/lld_21.1.8-3_aarch64.deb',
    'libc/libc++/libc++_30_aarch64.deb',
    'z/zlib/zlib_1.4_aarch64.deb',
    'z/zstd/zstd_1.6.0_aarch64.deb',
    'libx/libxml2/libxml2_2.15.4-1_aarch64.deb',
    'libi/libiconv/libiconv_1.19.1_aarch64.deb',
    'libl/liblzma/liblzma_5.8.5_aarch64.deb',
    'libf/libffi/libffi_3.8.3_aarch64.deb',
    'p/python/python_3.14.10-2_aarch64.deb',
    'c/capstone/capstone_5.0.9_aarch64.deb',
    'liba/libandroid-support/libandroid-support_29-1_aarch64.deb',
    'libb/libbz2/libbz2_1.0.8-8_aarch64.deb',
    'libe/libexpat/libexpat_2.11.0_aarch64.deb',
]
LIBS = ['libLLVM.so', 'libclang-cpp.so', 'libc++_shared.so', 'libffi.so', 'libz.so.1', 'libzstd.so.1',
        'libxml2.so.16', 'libiconv.so', 'liblzma.so.5', 'libpython3.14.so', 'libandroid-support.so',
        'libcapstone.so', 'libbz2.so.1.0', 'libexpat.so.1']
PROGRAMS = {'libexe_clang.so': 'bin/clang-21', 'libexe_lld.so': 'bin/lld', 'libexe_python.so': 'bin/python3.14'}
STDLIB_DROP = {'test', 'idlelib', 'tkinter', 'turtledemo', 'ensurepip', 'pydoc_data', '__pycache__',
               'site-packages', 'config-3.14-aarch64-linux-android'}
LINK_STUBS = ['crtbegin_so.o', 'crtend_so.o', 'libc.so', 'libm.so', 'libdl.so', 'liblog.so', 'libandroid.so',
              'libGLESv3.so', 'libEGL.so']


def termux_root():
    debs = os.path.join(TERMUX, 'deb')
    os.makedirs(debs, exist_ok=True)
    for d in DEBS:
        name = os.path.basename(d)
        path = os.path.join(debs, name)
        if not os.path.isfile(path):
            print('downloading', name)
            urllib.request.urlretrieve(f'{REPO}/{d.replace("+", "%2B")}', path)
    root = os.path.join(TERMUX, 'root')
    if not os.path.isdir(root):
        for name in sorted(os.listdir(debs)):
            undeb(os.path.join(debs, name), root)
    return os.path.join(root, 'data', 'data', 'com.termux', 'files', 'usr')


def seeds(name='SEEDS'):
    """tools/lift.py's list: the address that starts each line (its comments name others)."""
    src = open(os.path.join(HERE, 'tools', 'lift.py'), encoding='utf-8').read()
    block = src[src.index('\n' + name + ' = [') + 1:]
    block = block[block.index('[') + 1:block.index(']')]
    out = []
    for line in block.splitlines():
        m = re.match(r'\s*0x([0-9A-Fa-f]+)', line)
        if m:
            out.append(m.group(1))
    return out


def main():
    usr = termux_root()
    out = os.path.join(HERE, 'build', 'ondevice')
    shutil.rmtree(out, ignore_errors=True)
    jni = os.path.join(out, 'jniLibs', 'arm64-v8a')
    assets = os.path.join(out, 'assets')
    os.makedirs(jni)
    os.makedirs(assets)
    shutil.copy(os.path.join(HERE, 'build', 'jniLibs', 'arm64-v8a', 'libSDL2.so'), jni)
    for name, src in PROGRAMS.items():
        shutil.copy(os.path.join(usr, src), os.path.join(jni, name))

    files = []                                     # (path in zip, path on disk)

    def tree(dst, src, drop=()):
        for base, dirs, names in os.walk(src):
            dirs[:] = [d for d in dirs if d not in drop]
            for n in names:
                p = os.path.join(base, n)
                files.append((dst + '/' + os.path.relpath(p, src).replace('\\', '/'), p))

    for lib in LIBS:
        files.append(('lib/' + lib, os.path.realpath(os.path.join(usr, 'lib', lib))))
    res = os.path.join(NDK_TC, 'lib', 'clang', '21')
    tree('clang/include', os.path.join(res, 'include'))
    files.append(('clang/lib/linux/libclang_rt.builtins-aarch64-android.a',
                  os.path.join(res, 'lib', 'linux', 'libclang_rt.builtins-aarch64-android.a')))
    files.append(('clang/lib/linux/aarch64/libunwind.a', os.path.join(res, 'lib', 'linux', 'aarch64', 'libunwind.a')))
    tree('sysroot/usr/include', os.path.join(NDK_TC, 'sysroot', 'usr', 'include'))
    for s in LINK_STUBS:
        files.append(('sysroot/lib/' + s, os.path.join(NDK_TC, 'sysroot', 'usr', 'lib', 'aarch64-linux-android', '30', s)))
    tree('py/lib/python3.14', os.path.join(usr, 'lib', 'python3.14'), STDLIB_DROP)
    import capstone
    tree('py/lib/python3.14/site-packages/capstone', os.path.dirname(capstone.__file__), {'lib', '__pycache__', 'include'})
    tree('pcrecomp/tools', os.path.join(PCRECOMP, 'tools'), {'__pycache__'})
    b = os.path.join(HERE, 'build', 'android')
    tree('re3/inc/sdl2', os.path.join(b, 'sdl2', 'include'))
    tree('re3/inc/sdl2cfg', os.path.join(b, 'sdl2', 'include-config-release', 'SDL2'))
    tree('re3/inc/compat', os.path.join(HERE, 'runtime', 'compat'))
    tree('re3/inc/recomp32', os.path.join(PCRECOMP, 'runtime', 'recomp32'))
    tree('re3/inc/win32hle', os.path.join(PCRECOMP, 'runtime', 'win32hle'))
    for n in os.listdir(PLMPEG):
        if n.endswith('.h'):
            files.append(('re3/inc/plmpeg/' + n, os.path.join(PLMPEG, n)))
    for n in sorted(os.listdir(os.path.join(b, 'obj'))):
        if n.startswith('rt_') and n.endswith('.o'):
            files.append(('re3/rt/' + n, os.path.join(b, 'obj', n)))
    seed_text = '\n'.join(seeds()) + '\n'
    merce_text = '\n'.join(seeds('MERCE_SEEDS')) + '\n'

    h = hashlib.sha256()
    g = hashlib.sha256()                           # game.version: the same but the runtime
    for name in sorted(PROGRAMS):
        g.update(name.encode() + b'\0' + hashlib.sha256(open(os.path.join(jni, name), 'rb').read()).digest())
    zpath = os.path.join(assets, 'toolchain.zip')
    with zipfile.ZipFile(zpath, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for arc, path in sorted(files):
            if arc.endswith('.c') and arc.startswith('re3/inc/'):
                continue                           # headers only
            data = open(path, 'rb').read()
            h.update(arc.encode() + b'\0' + hashlib.sha256(data).digest())
            if not arc.startswith('re3/rt/'):
                g.update(arc.encode() + b'\0' + hashlib.sha256(data).digest())
            z.writestr(arc, data)
        z.writestr('re3/seeds.txt', seed_text)
        h.update(seed_text.encode())
        g.update(seed_text.encode())
        z.writestr('re3/merce_seeds.txt', merce_text)
        h.update(merce_text.encode())
        g.update(merce_text.encode())
    with open(os.path.join(assets, 'toolchain.version'), 'w') as f:
        f.write(h.hexdigest()[:16] + '\n')
    with open(os.path.join(assets, 'game.version'), 'w') as f:
        f.write(g.hexdigest()[:16] + '\n')
    print(f'{len(files)} files, toolchain.zip {os.path.getsize(zpath) / 1e6:.0f} MB, version {h.hexdigest()[:16]}, game objects {g.hexdigest()[:16]}')


if __name__ == '__main__':
    main()
