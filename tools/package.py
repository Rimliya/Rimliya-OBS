"""Build the runtime and source archives with allowlisted content."""
from pathlib import Path
from hashlib import sha256
import json
import os
import shutil
import zipfile
import argparse
import tempfile

root=Path(__file__).resolve().parents[1]
os.chdir(root)
dist=Path('dist')
dist.mkdir(exist_ok=True)
version='0.1.3'
app=f'Rimliya-Studio-{version}'
runtime=dist/(app+'-OBS33-Win64.zip')
source=dist/(app+'-source.zip')
lic=Path('licenses')
lic.mkdir(exist_ok=True)
for src,out in [
    ('bili/LICENSE','Kaibo-GPL-2.txt'),('bili/THIRD_PARTY_NOTICES.md','Kaibo-THIRD-PARTY.md'),
    ('distro/LICENSE','DistroAV-GPL-2.txt'),('spout/LICENSE','OBS-Spout-GPL-2.txt'),
    ('spout-sdk/LICENSE','SpoutSDK-BSD.txt'),('brotli/LICENSE','Brotli-MIT.txt'),('obs/COPYING','OBS-COPYING.txt')]:
    shutil.copyfile(Path('upstream')/src,lic/out)
for file,name in [('upstream/bili/src/vendor/qrcodegen/qrcodegen.cpp','Nayuki-QR'),
                  ('upstream/bili/src/vendor/json11/json11.cpp','json11'),
                  ('.cache/deps/include/zlib.h','zlib')]:
    first=Path(file).read_text(encoding='utf-8-sig').split('*/',1)[0]
    (lic/(name+'.txt')).write_text(first+'*/\n',encoding='utf-8')
shutil.copyfile('upstream/bili/LICENSE','LICENSE')
shared=[Path(x) for x in ['README.md','docs/BUILD.md','docs/NOTICES.md','docs/performance/v0.1.2.md','LICENSE','prepare-preview.ps1','打开隔离体验版.cmd']]
shared+=sorted(lic.glob('*.txt'))+sorted(lic.glob('*.md'))
files={f.as_posix():f for f in shared}
for f in Path('stage/plugins').rglob('*'):
    if f.is_file():
        if f.suffix not in {'.dll','.qss','.ini','.json','.svg'}:raise RuntimeError(f)
        files[f.relative_to('stage').as_posix()]=f
dll='plugins/rimliya-obs/rimliya-obs.dll'
assert [k for k in files if k.endswith('.dll')]==[dll]
assert 'plugins/rimliya-obs/data/theme/tokens.json' in files
assert 'plugins/rimliya-obs/data/locale/zh-CN.ini' in files
payload=files[dll].read_bytes()
if b'RIM_FAKE_SESSION_ONLY' in payload or f'Studio {version} | Kaibo '.encode('ascii') not in payload:
    raise ValueError('Staged DLL is a test build or a different version. Rebuild before packaging.')
def digest(p):
    with p.open('rb') as f:
        import hashlib
        return hashlib.file_digest(f,'sha256').hexdigest()
def archive(path, entries):
    with zipfile.ZipFile(path,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=8) as z:
        for key,p in sorted(entries.items()):
            assert not p.is_symlink() and p.is_file(),p
            assert not any(part in key.lower() for part in ['credentials','user.ini','global.ini','basic.ini','service.json','private.key','rim-qa.dll'])
            z.write(p,key,compress_type=zipfile.ZIP_STORED if key.endswith('tar.gz') else zipfile.ZIP_DEFLATED)
        manifest=''.join(digest(p)+'  '+k+'\n' for k,p in sorted(entries.items()))
        z.writestr('SHA256SUMS.txt',manifest)
    with zipfile.ZipFile(path) as z:
        assert z.testzip() is None
        for key,p in entries.items():
            assert sha256(z.read(key)).hexdigest()==digest(p),key
    print(path,path.stat().st_size,digest(path))
def main():
    cli=argparse.ArgumentParser()
    cli.add_argument('--plugin-only',action='store_true')
    cli.add_argument('--source-only',action='store_true')
    args=cli.parse_args()
    if not args.source_only:
        archive(runtime,files)
    if not args.plugin_only:
        src={f.as_posix():f for f in shared}
        for pattern in ['releases/v*.md','performance/v*.md','images/v0.1.3/*.png']:
            for f in Path('docs').glob(pattern):
                src[f.as_posix()]=f
        for x in ['build.ps1','CMakeLists.txt','.gitignore']:
            src[x]=Path(x)
        for folder in ['src','tools','tests']:
            for f in Path(folder).rglob('*'):
                if f.is_file() and f.suffix in {'.ps1','.cpp','.hpp','.h','.cs','.py','.json'}:
                    src[f.as_posix()]=f
        deps=json.loads(Path('tools/sources.json').read_text(encoding='utf-8-sig'))
        for name,d in deps.items():
            if name.endswith('.tar.gz'):
                f=Path('.cache')/name
                assert digest(f)==d['sha256']
                src[f.as_posix()]=f
        archive(source,src)
    with zipfile.ZipFile(runtime) as z:
        target=Path('.cache')/('verified-'+digest(runtime)[:12])
        if not target.exists():
            z.extractall(target)
        for k,f in files.items():
            assert digest(target/k)==digest(f)
        (dist/'verified-dir.txt').write_text(str(target.resolve()),encoding='utf-8')
    (dist/'SHA256SUMS.txt').write_text(''.join(digest(f)+'  '+f.name+'\n' for f in (runtime,source) if f.exists()),encoding='ascii')
if __name__=='__main__':main()
