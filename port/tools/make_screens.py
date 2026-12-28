"""Pick the pixels that tell a screen of the game apart, from screenshots of a run.

    python make_screens.py <out.json> title=<png>,<png>,... menu=<png>,...

Points where every picture of one screen agrees and the other screens differ. run.py --drive
uses them to know what the game is showing. Needs numpy and Pillow; run.py needs neither.
"""
import json
import sys

import numpy as np
from PIL import Image

BOX = {"title": (430, 510, 850, 590), "menu": (380, 60, 900, 380),
       "newgame": (540, 188, 770, 226)}   # x0, y0, x1, y1 of 1280x720
sets = {}                                                            # newgame: the first row of the menu, selected
for a in sys.argv[2:]:
    name, files = a.split("=")
    sets[name] = np.stack([np.asarray(Image.open(f).convert("RGB")).astype(int) for f in files.split(",")])
out = {}
if "menu" in sets:
    sets["newgame"] = sets["menu"]
for name, s in sets.items():
    x0, y0, x1, y1 = BOX[name]
    c = s[:, y0:y1, x0:x1]
    mean, spread = c.mean(0), np.ptp(c, axis=0).max(-1)
    other = np.concatenate([o[:, y0:y1, x0:x1] for n, o in sets.items() if n[0] != name[0] and {n, name} != {"menu", "newgame"}])
    far = np.abs(other - mean).max(-1).min(0)
    ys, xs = np.nonzero((spread < 24) & (far > 60))
    pick = np.random.default_rng(1).permutation(len(ys))[:400]
    out[name] = [[int(xs[i] + x0), int(ys[i] + y0), *map(int, mean[ys[i], xs[i]])] for i in pick]
    print(name, len(ys), "points fit,", len(pick), "kept")
json.dump(out, open(sys.argv[1], "w"))
