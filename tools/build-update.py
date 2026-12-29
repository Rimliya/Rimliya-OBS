"""Build and exercise the offline Windows updater from the published base and current package."""
from hashlib import sha256
from pathlib import Path, PurePosixPath
import gzip
import os
import subprocess
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
DIST = ROOT / 'dist'
CACHE = ROOT / '.cache'
CSC = Path(os.environ['SystemRoot']) / 'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
EXE = DIST / 'Rimliya-Studio-0.1.3-Update.exe'
BASE_SHA = '666b6d97ba1247c9ca8abba287536e3366e0db1886bc8f3d0d725cb07f9e74bd'
TARGETS = ['rimliya-obs.dll']
PREFIX = 'plugins/rimliya-obs/'


def digest(blob):
    return sha256(blob).hexdigest()


def read_package(version):
    path = DIST / f'Rimliya-Studio-{version}-OBS33-Win64.zip'
    if version == '0.1.2' and digest(path.read_bytes()) != BASE_SHA:
        raise ValueError('Expected the published 0.1.2 archive')
    result = {}
    with zipfile.ZipFile(path) as z:
        for key in z.namelist():
            if not key.startswith(PREFIX):
                continue
            name = key[len(PREFIX):]
            if (not name or name.startswith('/') or '..' in PurePosixPath(name).parts
                    or any(c in name for c in ':\r\n\\ ') or name in result):
                raise ValueError(key)
            data = result[name] = z.read(key)
            if version == '0.1.3' and data != (ROOT / 'stage' / key).read_bytes():
                raise ValueError(f'Different staged file: {name}')
    if len(result) != 36 or b'RIM_FAKE_SESSION_ONLY' in result['rimliya-obs.dll']:
        raise ValueError('Unexpected plugin payload')
    if f'Studio {version} | Kaibo '.encode('ascii') not in result['rimliya-obs.dll']:
        raise ValueError(f'Plugin binary does not identify as {version}')
    return result


def main():
    old = read_package('0.1.2')
    new = read_package('0.1.3')
    if old.keys() != new.keys() or sorted(k for k in new if old[k] != new[k]) != TARGETS:
        raise ValueError('This updater supports only the 0.1.2 to 0.1.3 DLL change')
    CACHE.mkdir(exist_ok=True)
    if not CACHE.resolve().is_relative_to(ROOT):
        raise ValueError('Unsafe cache path')
    with tempfile.TemporaryDirectory(dir=CACHE, prefix='update-013-') as tmp:
        work = Path(tmp).resolve()
        if work.parent != CACHE.resolve():
            raise ValueError('Unsafe staging directory')
        lab = work / 'lab'
        (work / 'LAB-MARKER').touch()
        lines = []
        for key in sorted(old):
            windows_name = key.replace('/', '\\')
            lines.append(f'{digest(old[key])} {digest(new[key])} {windows_name}\n')
            (lab / key).parent.mkdir(parents=True, exist_ok=True)
            (lab / key).write_bytes(old[key])
        (work / 'manifest').write_text(''.join(lines), encoding='utf-8', newline='\n')
        args = [str(CSC), '/nologo', '/noconfig', '/optimize+', '/platform:x64', '/codepage:65001',
                '/r:System.dll', '/r:System.Windows.Forms.dll', '/resource:manifest,manifest']
        source = str(ROOT / 'tools/StudioUpdate.cs')
        for label, files in [('old', old), ('new', new)]:
            for index, key in enumerate(TARGETS):
                name = label + str(index)
                (work / name).write_bytes(gzip.compress(files[key], mtime=0))
                args.append(f'/resource:{name},{name}')
        subprocess.run([*args, '/target:exe', '/main:UpdateTests', '/out:verify.exe', source,
                        str(ROOT / 'tests/UpdateTests.cs')], cwd=work, check=True)
        subprocess.run([str(work / 'verify.exe')], cwd=work, check=True, timeout=35)
        if any((lab / key).read_bytes() != data for key, data in old.items()):
            raise ValueError('Rollback byte verification failed')
        subprocess.run([*args, '/target:winexe', '/main:StudioUpdate', f'/out:{EXE}', source], cwd=work, check=True)
    print(EXE.name, EXE.stat().st_size, digest(EXE.read_bytes()))


if __name__ == '__main__':
    main()
