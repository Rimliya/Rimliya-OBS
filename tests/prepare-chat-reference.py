"""Prepare the old chat UI for an optional, instrumented comparison. No OBS events or network."""
from hashlib import sha256
from pathlib import Path
from zipfile import ZipFile

root = Path(__file__).resolve().parents[1]
archive = root / 'dist/Rimliya-Studio-0.1.1-source.zip'
with ZipFile(archive) as source:
    text = source.read('src/chat-ui.cpp')
if sha256(text).hexdigest() != 'f487e98b3f48386f48bd686feba486cde1c08f9c2bbabb1919eda9557e9b38a7':
    raise ValueError('Expected the published v0.1.1 chat UI')

# Only add the same test observer as the new renderer, after a row was drawn.
text = text.replace(b'namespace studio {',
                    b'namespace studio {\r\nvoid chatBenchVisible(const QString &,bool,qsizetype);')
text = text.replace(b'        y-=overlay?9:6;',
                    b'        chatBenchVisible(msg.key,overlay,0);\r\n        y-=overlay?9:6;')
if text.count(b'chatBenchVisible') != 2:
    raise ValueError('Reference instrumentation failed')
target = root / 'build/chat-0.1.1.cpp'
target.parent.mkdir(exist_ok=True)
target.write_bytes(text)
print('Prepared', target)
