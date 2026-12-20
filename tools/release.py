"""Package an already-built Windows x64 VST3 and separate Windows diagnostics."""
import argparse
import hashlib
from pathlib import Path
import re
import struct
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
    binaries = {n: b for n, b in entries.items() if n.endswith(('.exe', '.vst3'))}
    sums = ''.join(f'{hashlib.sha256(b).hexdigest()}  {n}\r\n' for n, b in binaries.items())
    with ZipFile(path, 'w', compression=ZIP_DEFLATED, compresslevel=9) as archive:
        for name, data in entries.items():
            archive.writestr(name, data)
        archive.writestr('SHA256.txt', sums)
    with ZipFile(path) as archive:
        if archive.testzip() is not None or any(archive.read(k) != v for k, v in binaries.items()):
            raise ValueError('Archive verification failed')
    print(path.name, hashlib.sha256(path.read_bytes()).hexdigest())


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('build', type=Path, help='LLVM-MinGW build directory')
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    version = re.search(r'project\(Virgil VERSION ([0-9.]+)', (ROOT/'CMakeLists.txt').read_text()).group(1)
    build = args.build
    plugin = read_pe(build/'VIRGIL.vst3')
    tests = read_pe(build/'VIRGIL-Check.exe')
    if f'VIRGIL {version} / Windows x64'.encode() not in plugin or b'GetPluginFactory\0' not in plugin:
        raise ValueError('Unexpected VST3 version or missing factory')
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
    for name in ('JUCE-LICENSE.md','VST3-LICENSE.txt','ARA-LICENSE.txt','ARA-NOTICE.txt','NOTICE.txt'):
        notices[name] = ROOT/'licenses'/name
    common = {
        'VIRGIL.vst3': plugin,
        'LICENSE': (ROOT/'LICENSE').read_bytes(),
        'SOURCE.txt': (
            f'VIRGIL {version} - AGPL-3.0-only\r\n'
            f'https://github.com/F77-code/VIRGIL/releases/download/v{version}/'
            f'VIRGIL-{version}-Source.zip\r\n'
        ).encode('ascii'),
    }
    common.update({'Licenses/'+k: v.read_bytes() for k, v in notices.items()})
    args.output.mkdir(parents=True, exist_ok=True)
    tag = f'VIRGIL-{version}-Win64'
    write_zip(args.output/(tag+'-RU.zip'), {
        'START-HERE.pdf': (ROOT/'docs/Guide-RU.pdf').read_bytes(),
        'START-HERE.txt': guide.replace('\n','\r\n').encode('utf-8-sig'),
        **common,
    })
    write_zip(args.output/(tag+'-Tests.zip'), {
        'VIRGIL-Check.exe': tests,
        'TESTING.md': (ROOT/'TESTING.md').read_bytes(),
        **common,
    })


if __name__ == '__main__':
    main()
