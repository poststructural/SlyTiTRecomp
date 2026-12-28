"""Finds 128x128 tile seams in screenshots: tiles.py PNG... (needs numpy and Pillow).

score = how much larger the jump between neighbouring pixels is on the 128-pixel grid than 1 to 3 pixels
beside it, over both directions. A whole picture gives about 1; one shown between two stages of the game's
smoothing, whose tiles are turned on their side, gives 3 and more. Under 720 lines or a flat picture: no score.
"""
import sys
import numpy as np
from PIL import Image


def score(path):
    p = np.asarray(Image.open(path).convert("RGB"), dtype=np.int16)
    if p.shape[:2] != (720, 1280) or p.std() < 2:
        return None
    jx = np.abs(np.diff(p, axis=1)).sum(2).mean(0)      # jx[i]: between column i and i+1
    jy = np.abs(np.diff(p, axis=0)).sum(2).mean(1)
    on, off = 0.0, 0.0
    for j, n in ((jx, 1280), (jy, 720)):
        for s in range(128, n, 128):
            on += j[s - 1]
            off += np.mean([j[s - 1 + d] for d in (-3, -2, 2, 3)])
    return on / (off + 0.5)


if __name__ == "__main__":
    bad = [(s, f) for f in sys.argv[1:] if (s := score(f)) is not None and s > 2]
    print(f"{len(sys.argv) - 1} pictures, {len(bad)} with tile seams", *(f"{s:.1f} {f}" for s, f in bad), sep="\n  ")
