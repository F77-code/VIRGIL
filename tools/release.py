"""Package an already-built Windows x64 VST3 and separate Windows diagnostics."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import struct
import subprocess
from zipfile import ZipFile, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]


def read_pe(path):
    data = path.read_bytes()
    if data[:2] != b'MZ' or len(data) < 64:
        raise ValueError(f'Not a PE file: {path.name}')
    pe = struct.unpack_from('<I', data, 60)[0]
    if data[pe:pe+6] != b'PE\0\0\x64\x86':
        raise ValueError(f'Expected Windows x64: {path.name}')
    return data


def write_zip(path, entries):
    binaries = {n: b for n, b in entries.items() if n.endswith(('.exe', '.vst3', '.py'))}
    sums = ''.join(f'{hashlib.sha256(b).hexdigest()}  {n}\r\n' for n, b in binaries.items())
    with ZipFile(path, 'w', compression=ZIP_DEFLATED, compresslevel=9) as archive:
        for name, data in entries.items():
            archive.writestr(name, data)
        archive.writestr('SHA256.txt', sums)
    with ZipFile(path) as archive:
        if archive.testzip() is not None or any(archive.read(k) != v for k, v in binaries.items()):
            raise ValueError('Archive verification failed')
    print(path.name, hashlib.sha256(path.read_bytes()).hexdigest())


def build_setup(build, output, version, common, guide):
    """Build a Windows x64 bootstrapper from exactly the published payload."""
    build = build.resolve()
    stage = build / 'setup'
    stage.mkdir(exist_ok=True)
    licenses = b'\r\n\r\n'.join(name.encode('ascii') + b'\r\n' + data
                                for name, data in common.items()
                                if name.startswith('Licenses/') or name in ('LICENSE', 'SOURCE.txt'))
    assets = {
        101: common['scripts/VIRGIL/device_VIRGIL.py'],
        102: common['VIRGIL.vst3'],
        103: common['VIRGIL.exe'],
        104: guide,
        105: licenses,
    }
    manifest = (ROOT / 'tools/Import.manifest').read_text().replace('VIRGIL.Import', 'VIRGIL.Setup')
    (stage / 'Setup.manifest').write_text(manifest, encoding='utf-8')
    rc = '1 24 "Setup.manifest"\n'
    for number, data in assets.items():
        (stage / f'{number}.bin').write_bytes(data)
        rc += f'{number} RCDATA "{number}.bin"\n'
    nums = version.replace('.', ',')
    rc += f'''1 VERSIONINFO
FILEVERSION {nums},0
PRODUCTVERSION {nums},0
FILEOS 0x40004
FILETYPE 1
BEGIN
  BLOCK "StringFileInfo"
  BEGIN
    BLOCK "040904B0"
    BEGIN
      VALUE "CompanyName", "Virgil Audio"
      VALUE "FileDescription", "VIRGIL Setup for FL Studio"
      VALUE "ProductName", "VIRGIL"
      VALUE "ProductVersion", "{version}"
      VALUE "FileVersion", "{version}"
    END
  END
  BLOCK "VarFileInfo"
  BEGIN
    VALUE "Translation", 0x409, 1200
  END
END
'''
    (stage / 'Setup.rc').write_text(rc, encoding='ascii')
    llvm = build / 'llvm/bin'
    env = dict(os.environ, VIRGIL_SRC=str(ROOT), VIRGIL_COVERAGE='0')
    subprocess.run([llvm/'x86_64-w64-mingw32-windres', 'Setup.rc', '-o', 'Setup.o'], cwd=stage, check=True)
    subprocess.run([ROOT/'tools/cc', ROOT/'tools/Setup.cpp'], env=env, cwd=build, check=True)
    exe = stage / 'VIRGIL-Setup.exe'
    subprocess.run([ROOT/'tools/link', '-mwindows', 'obj/Setup.cpp.o', stage/'Setup.o', '-o', exe],
                   cwd=build, check=True)
    subprocess.run([llvm/'llvm-strip', exe], check=True)
    data = read_pe(exe)
    if not all(payload in data for payload in assets.values()):
        raise ValueError('Setup payload does not match the ZIP')
    path = output / f'VIRGIL-{version}-Setup.exe'
    path.write_bytes(data)
    print(path.name, hashlib.sha256(data).hexdigest())


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('build', type=Path, help='LLVM-MinGW build directory')
    parser.add_argument('output', type=Path)
    parser.add_argument('--setup', action='store_true', help='Also cross-compile the Windows installer')
    args = parser.parse_args()
    version = re.search(r'project\(Virgil VERSION ([0-9.]+)', (ROOT/'CMakeLists.txt').read_text()).group(1)
    build = args.build
    plugin = read_pe(build/'VIRGIL.vst3')
    sender = read_pe(build/'VIRGIL.exe')
    tests = read_pe(build/'VIRGIL-Check.exe')
    if f'VIRGIL {version} / Windows x64'.encode() not in plugin or b'GetPluginFactory\0' not in plugin:
        raise ValueError('Unexpected VST3 version or missing factory')
    if f'VIRGIL {version}\0'.encode('utf-16le') not in sender:
        raise ValueError('External tool version does not match CMakeLists.txt')
    controller = (ROOT/'scripts/VIRGIL/device_VIRGIL.py').read_bytes()
    if not controller or controller not in sender or (ROOT/'tools/Import.manifest').read_bytes() not in sender:
        raise ValueError('Rebuild VIRGIL.exe with the current controller and application manifest')
    guide = (ROOT/'docs/Guide-RU.txt').read_text(encoding='utf-8')
    if not guide.startswith(f'VIRGIL {version} '):
        raise ValueError('Guide version does not match CMakeLists.txt')
    modules = build/'JUCE-8.0.12/modules'
    notices = {
        'LLVM.txt': build/'llvm/LICENSE.TXT',
        'Ogg-Vorbis.txt': modules/'juce_audio_formats/codecs/oggvorbis/Ogg Vorbis Licence.txt',
        'HarfBuzz.txt': modules/'juce_graphics/fonts/harfbuzz/COPYING',
        'SheenBidi.txt': modules/'juce_graphics/unicode/sheenbidi/LICENSE',
        'PNG.txt': modules/'juce_graphics/image_formats/pnglib/LICENSE',
        'JPEG.txt': modules/'juce_graphics/image_formats/jpglib/README',
        'zlib.txt': modules/'juce_core/zip/zlib/README',
    }
    for name in ('JUCE-LICENSE.md','VST3-LICENSE.txt','ARA-LICENSE.txt','ARA-NOTICE.txt',
                 'Windows-MIDI-LICENSE.txt','NOTICE.txt'):
        notices[name] = ROOT/'licenses'/name
    common = {
        'VIRGIL.vst3': plugin,
        'VIRGIL.exe': sender,
        'scripts/VIRGIL/device_VIRGIL.py': controller,
        'LICENSE': (ROOT/'LICENSE').read_bytes(),
        'SOURCE.txt': (
            f'VIRGIL {version} - AGPL-3.0-only\r\n'
            f'https://github.com/F77-code/VIRGIL/releases/download/v{version}/'
            f'VIRGIL-{version}-Source.zip\r\n'
        ).encode('ascii'),
    }
    common.update({'Licenses/'+k: v.read_bytes() for k, v in notices.items()})
    args.output.mkdir(parents=True, exist_ok=True)
    if args.setup:
        build_setup(build, args.output, version, common, guide.replace('\n', '\r\n').encode('utf-8-sig'))
    tag = f'VIRGIL-{version}-Win64'
    write_zip(args.output/(tag+'-RU.zip'), {
        'START-HERE.txt': guide.replace('\n','\r\n').encode('utf-8-sig'),
        **common,
    })
    write_zip(args.output/(tag+'-Tests.zip'), {
        'VIRGIL-Check.exe': tests,
        'tests/controller_test.py': (ROOT/'tests/controller_test.py').read_bytes(),
        'docs/Guide-RU.txt': guide.replace('\n','\r\n').encode('utf-8-sig'),
        'TESTING.md': (ROOT/'TESTING.md').read_bytes(),
        **common,
    })


if __name__ == '__main__':
    main()
