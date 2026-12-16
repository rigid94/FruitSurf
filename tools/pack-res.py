#!/usr/bin/env python3
"""pack-res.py <res folder> <out file>: the engine's files as one blob for res.S (see res.c for the format)."""
import pathlib, struct, sys
root, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
blob = bytearray()
n = 0
for f in sorted(root.rglob('*')):
    if f.is_file():
        data = f.read_bytes()
        blob += str(f.relative_to(root)).replace('\\', '/').encode() + b'\0' + struct.pack('<I', len(data)) + data
        n += 1
blob += b'\0'
out.parent.mkdir(parents=True, exist_ok=True)
out.write_bytes(blob)
print('pack-res: %d files, %.1f MB' % (n, len(blob) / 1e6))
