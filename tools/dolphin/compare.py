"""Compare a recomp screenshot with a Dolphin one of the same screen.
usage: compare.py ORIGINAL.png RECOMP.png [OUT.png]
Trims black borders, lines the two up (they differ slightly in scale and offset), then reports how far the
pixels differ (0-255) and the share off by more than 32. OUT shows original, recomp and difference."""
import sys, numpy as np, cv2
def trim(im, edge=0):
    im = im[edge:im.shape[0] - edge, edge:im.shape[1] - edge]
    g = im.max(2); r = np.where(g.max(1) > 12)[0]; c = np.where(g.max(0) > 12)[0]
    return im[r[0]:r[-1] + 1, c[0]:c[-1] + 1]
def compare(a, b, out=None):
    A = cv2.resize(trim(cv2.imread(a)), (640, 360), interpolation=cv2.INTER_AREA)
    B = cv2.resize(trim(cv2.imread(b), 1), (640, 360), interpolation=cv2.INTER_AREA)
    mask = np.full((360, 640), 255, np.uint8); mask[:36, -110:] = 0  # recomp FPS counter
    best = None; g = [cv2.cvtColor(x, cv2.COLOR_BGR2GRAY) for x in (A, B)]
    for s in (1.0, 4 / 3):  # same layout, or a 4:3 recomp picture against a 16:9 original
        M = np.array([[s, 0, 320 * (1 - s)], [0, 1, 0]], np.float32)
        try: r = cv2.findTransformECC(g[0], g[1], M, cv2.MOTION_AFFINE, (cv2.TERM_CRITERIA_COUNT | cv2.TERM_CRITERIA_EPS, 200, 1e-6), mask, 5)
        except cv2.error: continue
        if best is None or r[0] > best[0]: best = r
    cc, M = best
    B2 = cv2.warpAffine(B, M, (640, 360), flags=cv2.INTER_LINEAR | cv2.WARP_INVERSE_MAP, borderMode=cv2.BORDER_REPLICATE)
    mask = cv2.warpAffine(mask, M, (640, 360), flags=cv2.INTER_NEAREST | cv2.WARP_INVERSE_MAP, borderValue=0)
    D = np.abs(A.astype(int) - B2).mean(2); D[mask == 0] = 0  # also ignore parts only the wider picture has
    if out: cv2.imwrite(out, np.hstack([A, B2, np.repeat(np.clip(D * 3, 0, 255)[..., None], 3, 2).astype(np.uint8)]))
    return dict(match=round(float(cc), 4), mean_diff=round(float(D[mask > 0].mean()), 2), off_pct=round(float((D[mask > 0] > 32).mean() * 100), 2),
                scale=(round(float(M[0, 0]), 3), round(float(M[1, 1]), 3)), shift=(round(float(M[0, 2]), 1), round(float(M[1, 2]), 1)))
if __name__ == '__main__': print(compare(*sys.argv[1:4]))
