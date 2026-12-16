"""Rebuild both source archives from the tested tree without including local builds."""
from pathlib import Path
from hashlib import sha256
from zipfile import ZipFile, ZIP_DEFLATED

root = Path(__file__).resolve().parents[1]
for entry in (root / 'docs/evidence/sources.sha256').read_text().splitlines():
    digest, filename = entry.split(maxsplit=1)
    if sha256((root / filename).read_bytes()).hexdigest() != digest:
        print(f'Warning: {filename} differs from the hardware evidence. Repeat the trials for new results.')

host = ['host/index.html', 'tests/load.mjs', 'tests/recovery.mjs', 'tests/replay.test.mjs']
firmware = ['firmware/CMakeLists.txt', 'firmware/sdkconfig.defaults', 'firmware/main/CMakeLists.txt',
            'firmware/main/*.c', 'firmware/main/*.h', 'tests/*.c', 'tests/stub/**/*.h', 'README.md',
            'docs/*.md', 'docs/evidence/**/*', 'tests/package.py', *host]
for name, patterns in [('host', host), ('firmware', firmware)]:
    path = root / 'submission' / (name + '.zip')
    path.parent.mkdir(exist_ok=True)
    files = sorted({f for pattern in patterns for f in root.glob(pattern) if f.is_file()})
    with ZipFile(path, 'w', compression=ZIP_DEFLATED) as archive:
        for f in files:
            archive.write(f, f.relative_to(root))
    with ZipFile(path) as archive:
        for f in files:
            if archive.read(str(f.relative_to(root))) != f.read_bytes():
                raise RuntimeError(f'Archive mismatch for {f}')
    print(f'{name}: verified {len(files)} files')
