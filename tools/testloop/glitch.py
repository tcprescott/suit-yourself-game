"""Find frames where a smaller copy of the picture sits in the top-left corner.

The game shrinks the picture there to make its blur and glow. The copy is normally painted over before the frame
is shown, so seeing it means some drawing was skipped."""
import sys

import cv2
import numpy as np


def corner_copy(path):
    """How much the corner looks like the whole picture, from 0 to 1, for the best of the sizes the game uses."""
    image = cv2.imread(path, cv2.IMREAD_GRAYSCALE)
    if image is None: return 0.0
    image = cv2.resize(image, (640, 480), interpolation=cv2.INTER_AREA).astype(np.float32)
    best = 0.0
    for size in (2, 4, 8):
        w, h = 640 // size, 480 // size
        whole = cv2.resize(image, (w, h), interpolation=cv2.INTER_AREA)
        corner = image[:h, :w]
        # Leave out the corner of the small copy itself, which holds a copy of the copy.
        mask = np.ones((h, w), bool); mask[:h // size, :w // size] = False
        a, b = whole[mask], corner[mask]
        if a.std() < 8 or b.std() < 8: continue
        best = max(best, float(np.corrcoef(a, b)[0, 1]))
    return round(best, 3)


if __name__ == "__main__":
    for p in sys.argv[1:]: print(corner_copy(p), p)
