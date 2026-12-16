#!/usr/bin/env python3
"""frames.py <build folder>: build/test-N.bin (what the phone was sent) -> build/test-N.png, through the SDK's own decoder."""
import os, pathlib, sys
sys.path.insert(0, os.path.join(os.environ.get('FRUITBASKET', '../FruitBasket'), 'sdk', 'layout'))
from phonekit.portrait import decode_frame
for f in sorted(pathlib.Path(sys.argv[1]).glob('test-*.bin')):
    decode_frame(f.read_bytes()).save(f.with_suffix('.png'))
    print('frames:', f.with_suffix('.png'))

from PIL import Image
from phonekit.picture import decode_bc7_mode6
for f in sorted(pathlib.Path(sys.argv[1]).glob('video-*.bin')):   # slot 0 as the layout stretches it
    Image.fromarray(decode_bc7_mode6(f.read_bytes(), 64, 64)).convert('RGB').resize((384, 216)).save(f.with_suffix('.png'))
    print('frames:', f.with_suffix('.png'))
