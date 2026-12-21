#!/usr/bin/env python3
"""
ProjectWMD — Native Animated Logo Patcher (FE_Logo_01.xDesc)
Replaces the 'WORMS' (and 'W.M.D') regions inside FE_LOGO_TPage_02 (512x512 DXT5 XImage
at offset 0x0083A4 + 0x2E) with the user's ProjectWMD_Logo artwork while keeping the
original Tank silhouette and animated Worm1 rig 100% intact and aligned.

Original backup is preserved at: re/extracted/FE_Logo_01.xDesc.orig
"""
from collections import deque
from pathlib import Path
import shutil
import struct
import numpy as np
from PIL import Image

ORIG_XDESC = Path("/home/mtdev/ProjectWMD/re/extracted/FE_Logo_01.xDesc.orig")
GAME_XDESC = Path("/mnt/HD2/SteamLibrary/steamapps/common/WormsWMD/uidata/ui_xom/FE_Logo_01.xDesc")
USER_LOGO  = Path("/home/mtdev/Downloads/ProjectWMD_Logo.jpeg")
PREVIEW_DIR = Path("/home/mtdev/ProjectWMD/re/extracted")

CTNR_OFF = 0x0083A4
DXT5_OFF = CTNR_OFF + 0x2E
DXT5_LEN = 0x40000  # 512 * 512 * 1 byte (16 bytes per 4x4 block)


def decode_dxt5(buf: bytes, w: int = 512, h: int = 512) -> np.ndarray:
    out = np.zeros((h, w, 4), dtype=np.uint8)
    off = 0
    for by in range(0, h, 4):
        for bx in range(0, w, 4):
            blk = buf[off:off + 16]
            off += 16
            a0, a1 = blk[0], blk[1]
            abits = int.from_bytes(blk[2:8], "little")
            alphas = [a0, a1]
            if a0 > a1:
                for i in range(1, 7):
                    alphas.append(((7 - i) * a0 + i * a1) // 7)
            else:
                for i in range(1, 5):
                    alphas.append(((5 - i) * a0 + i * a1) // 5)
                alphas.extend([0, 255])

            c0, c1, cbits = struct.unpack_from("<HHI", blk, 8)
            r0, g0, b0 = ((c0 >> 11) & 31) * 255 // 31, ((c0 >> 5) & 63) * 255 // 63, (c0 & 31) * 255 // 31
            r1, g1, b1 = ((c1 >> 11) & 31) * 255 // 31, ((c1 >> 5) & 63) * 255 // 63, (c1 & 31) * 255 // 31
            cols = (
                (r0, g0, b0),
                (r1, g1, b1),
                ((2 * r0 + r1) // 3, (2 * g0 + g1) // 3, (2 * b0 + b1) // 3),
                ((r0 + 2 * r1) // 3, (g0 + 2 * g1) // 3, (b0 + 2 * b1) // 3),
            )
            for i in range(16):
                ai = (abits >> (3 * i)) & 7
                ci = (cbits >> (2 * i)) & 3
                r, g, b = cols[ci]
                out[by + (i >> 2), bx + (i & 3)] = (r, g, b, alphas[ai])
    return out


def rgb888_to_565(r: int, g: int, b: int) -> int:
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def rgb565_to_888(c: int) -> tuple[int, int, int]:
    return (((c >> 11) & 31) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31)


def encode_bc3_block(block_rgba: np.ndarray) -> bytes:
    """High-quality single 4x4 RGBA -> 16-byte BC3 (DXT5) encoder."""
    flat = block_rgba.reshape(16, 4)
    a = flat[:, 3].astype(np.int32)
    a_min, a_max = int(a.min()), int(a.max())

    # Alpha block (8 bytes): use 8-level mode (a0 > a1) for smooth gradients, or 6-level if 0 & 255 + mid exist
    if a_min == a_max:
        a0, a1 = a_max, a_min
        abits = 0
    else:
        a0, a1 = a_max, a_min
        pal = np.array([a0, a1] + [((7 - i) * a0 + i * a1) // 7 for i in range(1, 7)], dtype=np.int32)
        diffs = np.abs(a[:, None] - pal[None, :])
        a_idx = np.argmin(diffs, axis=1)
        abits = 0
        for i in range(16):
            abits |= int(a_idx[i]) << (3 * i)
    alpha_bytes = bytes((a0, a1)) + abits.to_bytes(6, "little")

    # Color block (8 bytes): fit endpoints ONLY over visible pixels (a > 12) so transparent zeros never darken edges!
    rgb = flat[:, :3].astype(np.float32)
    vis = a > 12
    if not np.any(vis):
        return alpha_bytes + b"\x00" * 8

    vrgb = rgb[vis]
    # PCA principal axis endpoint selection (much sharper than raw bounding box on orange/maroon edges!)
    mean = vrgb.mean(axis=0)
    centered = vrgb - mean
    if len(vrgb) > 1 and np.any(centered != 0):
        cov = centered.T @ centered
        eigvals, eigvecs = np.linalg.eigh(cov)
        axis = eigvecs[:, 2]
        proj = centered @ axis
        p_min = vrgb[int(np.argmin(proj))]
        p_max = vrgb[int(np.argmax(proj))]
    else:
        p_min = vrgb[0]
        p_max = vrgb[0]

    c0 = rgb888_to_565(int(round(p_max[0])), int(round(p_max[1])), int(round(p_max[2])))
    c1 = rgb888_to_565(int(round(p_min[0])), int(round(p_min[1])), int(round(p_min[2])))
    if c0 < c1:
        c0, c1 = c1, c0
    if c0 == c1:
        return alpha_bytes + struct.pack("<HHI", c0, c1, 0)

    r0, g0, b0 = rgb565_to_888(c0)
    r1, g1, b1 = rgb565_to_888(c1)
    cpal = np.array([
        [r0, g0, b0],
        [r1, g1, b1],
        [(2 * r0 + r1) // 3, (2 * g0 + g1) // 3, (2 * b0 + b1) // 3],
        [(r0 + 2 * r1) // 3, (g0 + 2 * g1) // 3, (b0 + 2 * b1) // 3],
    ], dtype=np.float32)

    cdiffs = np.sum((rgb[:, None, :] - cpal[None, :, :]) ** 2, axis=2)
    c_idx = np.argmin(cdiffs, axis=1)
    cbits = 0
    for i in range(16):
        cbits |= int(c_idx[i]) << (2 * i)

    return alpha_bytes + struct.pack("<HHI", c0, c1, cbits)


def extract_project_and_wmd(user_logo_path: Path):
    """Extract clean transparent RGBA crops for 'PROJECT' and 'W.M.D' from ProjectWMD_Logo.jpeg."""
    im = Image.open(user_logo_path).convert("RGBA")
    arr = np.array(im, dtype=np.uint8)
    uh, uw, _ = arr.shape
    r = arr[:, :, 0].astype(np.int32)
    g = arr[:, :, 1].astype(np.int32)
    b = arr[:, :, 2].astype(np.int32)
    sat = np.maximum(np.maximum(r, g), b) - np.minimum(np.minimum(r, g), b)
    lum = (r * 299 + g * 587 + b * 114) // 1000

    # --- 1) Extract 'PROJECT' (middle orange/yellow text, zero white fill inside letters) ---
    # Restrict search strictly to the PROJECT vertical zone (y=415..865) with bright orange-yellow threshold
    # so dark maroon tank highlights above y=415 never pull the cut curve upward!
    orange_mask = (r > 195) & (g > 65) & (b < 80)
    orange_mask[:415, :] = False
    orange_mask[865:, :] = False
    top_orange = np.full(uw, -1, dtype=np.int32)
    for x in range(uw):
        ys = np.where(orange_mask[:, x])[0]
        if len(ys) > 0:
            top_orange[x] = int(ys[0])

    # Interpolate smooth upper curve across gaps between letters (P R O J E C T)
    valid_x = np.where(top_orange >= 0)[0]
    curve_y = np.interp(np.arange(uw), valid_x, top_orange[valid_x])
    # Fit a smooth quadratic arch across the top of PROJECT (exact natural bow of the logo!)
    coeffs = np.polyfit(valid_x, top_orange[valid_x], 2)
    arch_y = np.polyval(coeffs, np.arange(uw))
    # Follow actual letter top where close to the arch, else use the smooth arch (blocks tank bleed!)
    eff_top = np.where((top_orange >= 0) & (top_orange >= arch_y - 25.0), np.minimum(arch_y, top_orange), arch_y)

    # Cut cleanly 24px above the orange top edge (preserves full maroon outline, removes tank silhouette!)
    proj_y0 = 385
    proj_y1 = 875
    proj = arr[proj_y0:proj_y1, :, :].copy()
    ph, pw, _ = proj.shape

    yy = np.arange(proj_y0, proj_y1)[:, None]
    # Above (eff_top - 23) is the tank -> alpha = 0 (with 3px smooth feathering!)
    tank_cut = eff_top[None, :] - 23.0
    above_alpha = np.clip((yy - (tank_cut - 2.0)) / 3.0, 0.0, 1.0)

    # Remove ALL neutral white background & internal holes (P, R, O) cleanly with smooth edge un-matting!
    pr = proj[:, :, 0].astype(np.float32)
    pg = proj[:, :, 1].astype(np.float32)
    pb = proj[:, :, 2].astype(np.float32)
    psat = np.maximum(np.maximum(pr, pg), pb) - np.minimum(np.minimum(pr, pg), pb)
    plum = (pr * 0.299 + pg * 0.587 + pb * 0.114)

    # Neutral bright pixels (white JPEG background + anti-aliased fringe around maroon outline)
    # Maroon outline has plum ~ 40-100; pure white bg has plum ~ 255 & psat ~ 0
    # Compute smooth alpha for neutral fringe (psat < 35)
    bg_alpha = np.where(psat < 38.0, np.clip((235.0 - plum) / 75.0, 0.0, 1.0), 1.0)
    # Any pixel strictly white-ish (min channel > 195 and low sat) -> 0
    bg_alpha = np.where((np.minimum(np.minimum(pr, pg), pb) > 200.0) & (psat < 30.0), 0.0, bg_alpha)

    alpha = np.clip(above_alpha * bg_alpha, 0.0, 1.0)
    # Un-premultiply white halo on semi-transparent border pixels (0 < alpha < 0.95)
    fringe = (alpha > 0.02) & (alpha < 0.96)
    for ch in range(3):
        c = proj[:, :, ch].astype(np.float32)
        unmat = np.clip((c - 255.0 * (1.0 - alpha)) / np.maximum(alpha, 0.05), 0.0, 255.0)
        proj[:, :, ch] = np.where(fringe, unmat, c).astype(np.uint8)
    proj[:, :, 3] = (alpha * 255.0).astype(np.uint8)

    proj_im = Image.fromarray(proj, "RGBA")
    pbbox = proj_im.getbbox()
    proj_crop = proj_im.crop(pbbox)
    print(f"Extracted PROJECT crop: {proj_crop.size} (bbox={pbbox})")

    # --- 2) Extract 'W.M.D' (bottom white letters with maroon outline -> border flood-fill ONLY!) ---
    wmd_y0, wmd_y1 = 875, uh
    wmd_sub = arr[wmd_y0:wmd_y1, :, :].copy()
    wh, ww, _ = wmd_sub.shape
    wr = wmd_sub[:, :, 0].astype(np.int32)
    wg = wmd_sub[:, :, 1].astype(np.int32)
    wb = wmd_sub[:, :, 2].astype(np.int32)
    wsat = np.maximum(np.maximum(wr, wg), wb) - np.minimum(np.minimum(wr, wg), wb)
    wmin = np.minimum(np.minimum(wr, wg), wb)

    is_white = (wmin > 190) & (wsat < 32)
    bg = np.zeros((wh, ww), dtype=bool)
    q = deque()
    for x in range(ww):
        for y in (0, wh - 1):
            if is_white[y, x] and not bg[y, x]:
                bg[y, x] = True; q.append((x, y))
    for y in range(wh):
        for x in (0, ww - 1):
            if is_white[y, x] and not bg[y, x]:
                bg[y, x] = True; q.append((x, y))
    while q:
        cx, cy = q.popleft()
        for nx, ny in ((cx - 1, cy), (cx + 1, cy), (cx, cy - 1), (cx, cy + 1)):
            if 0 <= nx < ww and 0 <= ny < wh and not bg[ny, nx] and is_white[ny, nx]:
                bg[ny, nx] = True
                q.append((nx, ny))

    # 1-pixel anti-alias softening ONLY on pixels touching flood-filled bg (never touches interior white of W.M.D!)
    touch_bg = np.zeros_like(bg)
    touch_bg[1:, :] |= bg[:-1, :]
    touch_bg[:-1, :] |= bg[1:, :]
    touch_bg[:, 1:] |= bg[:, :-1]
    touch_bg[:, :-1] |= bg[:, 1:]
    fringe_w = touch_bg & (~bg)

    w_alpha = np.where(bg, 0.0, 1.0)
    wlum = (wr * 0.299 + wg * 0.587 + wb * 0.114)
    w_alpha = np.where(fringe_w, np.clip((235.0 - wlum) / 90.0, 0.0, 1.0), w_alpha)
    for ch in range(3):
        c = wmd_sub[:, :, ch].astype(np.float32)
        unmat = np.clip((c - 255.0 * (1.0 - w_alpha)) / np.maximum(w_alpha, 0.08), 0.0, 255.0)
        wmd_sub[:, :, ch] = np.where(fringe_w & (w_alpha > 0.02), unmat, c).astype(np.uint8)
    wmd_sub[:, :, 3] = (w_alpha * 255.0).astype(np.uint8)

    wmd_im = Image.fromarray(wmd_sub, "RGBA")
    wbbox = wmd_im.getbbox()
    wmd_crop = wmd_im.crop(wbbox)
    print(f"Extracted W.M.D crop:   {wmd_crop.size} (bbox={wbbox})")
    return proj_crop, wmd_crop


def paste_fit_center(canvas: Image.Image, src: Image.Image, x0: int, y0: int, x1: int, y1: int):
    bw, bh = x1 - x0 + 1, y1 - y0 + 1
    sw, sh = src.size
    sc = min(bw / sw, bh / sh)
    nw = max(1, int(round(sw * sc)))
    nh = max(1, int(round(sh * sc)))
    resized = src.resize((nw, nh), Image.Resampling.LANCZOS)
    px = x0 + (bw - nw) // 2
    py = y0 + (bh - nh) // 2
    canvas.paste(resized, (px, py), resized)
    print(f"  Pasted {nw}x{nh} at ({px}, {py}) inside box [{x0}..{x1}, {y0}..{y1}]")


def main():
    if not ORIG_XDESC.exists():
        ORIG_XDESC.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(GAME_XDESC, ORIG_XDESC)

    raw = bytearray(ORIG_XDESC.read_bytes())
    orig_dxt5 = bytes(raw[DXT5_OFF:DXT5_OFF + DXT5_LEN])

    # Decode original texture (OpenGL bottom-up -> flip to upright for editing)
    orig_gl = decode_dxt5(orig_dxt5, 512, 512)
    upright = Image.fromarray(orig_gl[::-1, :, :].copy(), "RGBA")

    proj_crop, wmd_crop = extract_project_and_wmd(USER_LOGO)

    # Clear ONLY the 'WORMS' band (upright y=80..196) and 'W.M.D' band (upright y=356..436),
    # leaving the middle 'TANK' band (upright y=200..352) 100% untouched!
    patched = upright.copy()
    clear_arr = np.array(patched)
    clear_arr[0:198, :, :] = 0      # clear TOP ('WORMS') band
    clear_arr[355:512, :, :] = 0    # clear BOT ('W.M.D') band
    patched = Image.fromarray(clear_arr, "RGBA")

    # Fit 'PROJECT' into the exact original 'WORMS' UV box: x=[88..424] (w=337), y=[91..188] (h=98)
    paste_fit_center(patched, proj_crop, 88, 91, 424, 188)
    # Fit 'W.M.D' into the exact original 'W.M.D' UV box: x=[142..365] (w=224), y=[362..421] (h=60)
    paste_fit_center(patched, wmd_crop, 142, 362, 365, 421)

    patched.save(PREVIEW_DIR / "logo_patched_upright.png")
    # Also save composite over sky-blue to visually inspect edges
    sky = Image.new("RGBA", (512, 512), (96, 128, 156, 255))
    sky.alpha_composite(patched)
    sky.save(PREVIEW_DIR / "logo_patched_on_sky.png")

    # Flip back to OpenGL bottom-up and encode ONLY modified 4x4 blocks (keep TANK blocks bit-identical!)
    patched_gl = np.array(patched)[::-1, :, :]
    out_dxt5 = bytearray(orig_dxt5)
    reencoded = 0
    for by in range(0, 512, 4):
        # Upright y range for this GL block: [512 - by - 4 .. 512 - by - 1]
        uy_top = 512 - by - 4
        uy_bot = 512 - by - 1
        # Skip the untouched TANK region (upright y=200..352) so TANK stays bit-for-bit identical!
        if uy_top >= 200 and uy_bot <= 352:
            continue
        for bx in range(0, 512, 4):
            blk_idx = (by // 4) * 128 + (bx // 4)
            off = blk_idx * 16
            blk_rgba = patched_gl[by:by + 4, bx:bx + 4, :]
            out_dxt5[off:off + 16] = encode_bc3_block(blk_rgba)
            reencoded += 1

    assert len(out_dxt5) == DXT5_LEN
    raw[DXT5_OFF:DXT5_OFF + DXT5_LEN] = out_dxt5
    GAME_XDESC.parent.mkdir(parents=True, exist_ok=True)
    GAME_XDESC.write_bytes(raw)
    print(f"SUCCESS! Patched {GAME_XDESC} ({len(raw)} bytes, reencoded {reencoded}/16384 DXT5 blocks; Tank blocks preserved bit-exact)")


if __name__ == "__main__":
    main()
