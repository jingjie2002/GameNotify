"""Cache license texts from fixed upstream revisions; never executes downloaded content."""
from pathlib import Path
import hashlib
import io
import json
import tarfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
DEST = ROOT / 'tools/runtime-licenses'
DEST.mkdir(parents=True, exist_ok=True)
sources = {
    'Qt-LGPL3.txt': 'https://raw.githubusercontent.com/qt/qtbase/v5.15.2/LICENSE.LGPL3',
    'Qt-GPL3.txt': 'https://raw.githubusercontent.com/qt/qtbase/v5.15.2/LICENSE.GPL3',
    'Qt-ANGLE.txt': 'https://raw.githubusercontent.com/qt/qtbase/v5.15.2/src/3rdparty/angle/LICENSE',
    'Qt-WebP.txt': 'https://raw.githubusercontent.com/qt/qtimageformats/v5.15.2/src/3rdparty/libwebp/COPYING',
    'Qt-HarfBuzz.txt': 'https://raw.githubusercontent.com/qt/qtbase/v5.15.2/src/3rdparty/harfbuzz-ng/COPYING',
    'ElaWidgetTools.txt': 'https://raw.githubusercontent.com/Liniyous/ElaWidgetTools/454cac2d57a47d3cc28577dc817793aec1881ca7/LICENSE',
    'OpenSSL.txt': 'https://raw.githubusercontent.com/openssl/openssl/openssl-3.0.16/LICENSE.txt',
    'libpng.txt': 'https://raw.githubusercontent.com/pnggroup/libpng/v1.6.39/LICENSE',
    'zstd.txt': 'https://raw.githubusercontent.com/facebook/zstd/v1.5.6/LICENSE',
    'zlib.txt': 'https://raw.githubusercontent.com/madler/zlib/v1.2.13/LICENSE',
}
records = []
for name, url in sources.items():
    path = DEST / name
    if not path.exists():
        with urllib.request.urlopen(url, timeout=30) as response:
            data = response.read(300000)
        if len(data) < 100 or b'<html' in data[:1000].lower():
            raise RuntimeError('License response was not plain text: ' + name)
        path.write_bytes(data)
    records.append({'file': name, 'url': url, 'sha256': hashlib.sha256(path.read_bytes()).hexdigest()})
name = 'IJG-JPEG.txt'
path = DEST / name
url = 'https://www.ijg.org/files/jpegsrc.v9e.tar.gz'
if not path.exists():
    with urllib.request.urlopen(url, timeout=30) as response:
        data = response.read(2000000)
    with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as archive:
        source = archive.extractfile('jpeg-9e/README')
        assert source is not None
        path.write_bytes(source.read())
records.append({'file': name, 'url': url, 'archive_member': 'jpeg-9e/README', 'sha256': hashlib.sha256(path.read_bytes()).hexdigest()})
name = 'MSVC-Runtime.docx'
path = DEST / name
url = 'https://visualstudio.microsoft.com/wp-content/uploads/2021/09/Visual-C-Runtime-2015-2022-License-1.docx'
if not path.exists():
    with urllib.request.urlopen(url, timeout=30) as response:
        data = response.read(1000000)
    if not data.startswith(b'PK'):
        raise RuntimeError('Microsoft license response was not a DOCX file.')
    path.write_bytes(data)
records.append({'file': name, 'url': url, 'sha256': hashlib.sha256(path.read_bytes()).hexdigest()})
(DEST / 'sources.json').write_text(json.dumps(records,indent=2)+'\n',encoding='utf-8')
print('Cached ' + str(len(records)) + ' fixed upstream license texts.')
