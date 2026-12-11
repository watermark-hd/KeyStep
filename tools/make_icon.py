#!/usr/bin/env python3
"""
make_icon.py - アプリのアイコン（.icns）を作る

Tiger（10.4）が読める従来形式（16/32/48/128px、RLE 圧縮の RGB + 8bit マスク）と、
最新の macOS 用の PNG 形式（256/512/1024px）を1つの .icns にまとめる。
Tiger は知らない種類（PNG 形式）を読み飛ばす。

使い方: python3 tools/make_icon.py 出力先.icns [確認用PNGの出力先]
        python3 tools/make_icon.py 出力先.ico     （Windows 用。16〜256px）
必要なもの: Pillow
"""
import struct
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

FONT_CANDIDATES = [
    "/System/Library/Fonts/ヒラギノ角ゴシック W6.ttc",
    "/System/Library/Fonts/Hiragino Sans GB.ttc",
]


def load_font(size):
    for path in FONT_CANDIDATES:
        try:
            return ImageFont.truetype(path, size)
        except OSError:
            continue
    return ImageFont.load_default()


def draw_master(S=1024):
    """1024px の原画を描く。キーキャップ「あ」と右上がりの線（成長）"""
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))

    # 背景: 角の丸い四角形（青から緑がかった青へのグラデーション）
    grad = Image.new("RGBA", (S, S))
    gd = ImageDraw.Draw(grad)
    top, bottom = (40, 110, 200), (20, 160, 170)
    for y in range(S):
        t = y / (S - 1)
        c = tuple(int(top[i] + (bottom[i] - top[i]) * t) for i in range(3))
        gd.line([(0, y), (S, y)], fill=c + (255,))
    mask = Image.new("L", (S, S), 0)
    m = int(S * 0.08)
    ImageDraw.Draw(mask).rounded_rectangle([m, m, S - m, S - m], radius=int(S * 0.2), fill=255)
    img.paste(grad, (0, 0), mask)

    d = ImageDraw.Draw(img)

    # キーキャップ（影 → 側面 → 上面）
    kx0, ky0, kx1, ky1 = int(S * 0.20), int(S * 0.22), int(S * 0.70), int(S * 0.72)
    shadow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(shadow).rounded_rectangle([kx0 + 14, ky0 + 30, kx1 + 14, ky1 + 34],
                                             radius=int(S * 0.07), fill=(0, 0, 0, 90))
    shadow = shadow.filter(ImageFilter.GaussianBlur(S * 0.02))
    img.alpha_composite(shadow)
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([kx0, ky0 + 26, kx1, ky1 + 26], radius=int(S * 0.07), fill=(200, 208, 220, 255))
    d.rounded_rectangle([kx0, ky0, kx1, ky1], radius=int(S * 0.07), fill=(250, 251, 253, 255))
    d.rounded_rectangle([kx0 + 30, ky0 + 24, kx1 - 30, ky1 - 40], radius=int(S * 0.05),
                        fill=(255, 255, 255, 255))

    # 「あ」
    font = load_font(int(S * 0.30))
    text = "あ"
    bbox = d.textbbox((0, 0), text, font=font)
    tw, th = bbox[2] - bbox[0], bbox[3] - bbox[1]
    cx, cy = (kx0 + kx1) / 2, (ky0 + ky1) / 2 - S * 0.01
    d.text((cx - tw / 2 - bbox[0], cy - th / 2 - bbox[1]), text, font=font, fill=(35, 60, 110, 255))

    # 右上がりの線（成長）
    pts = [(S * 0.50, S * 0.84), (S * 0.62, S * 0.74), (S * 0.71, S * 0.78), (S * 0.86, S * 0.56)]
    w = int(S * 0.045)
    d.line(pts, fill=(255, 170, 40, 255), width=w, joint="curve")
    for p in pts[:-1]:
        r = w * 0.55
        d.ellipse([p[0] - r, p[1] - r, p[0] + r, p[1] + r], fill=(255, 170, 40, 255))
    # 矢印の先
    tip = pts[-1]
    d.polygon([(tip[0] + S * 0.035, tip[1] - S * 0.055), (tip[0] - S * 0.06, tip[1] - S * 0.02),
               (tip[0] + S * 0.01, tip[1] + S * 0.06)], fill=(255, 170, 40, 255))
    return img


def packbits_icns(data):
    """icns の RLE（1チャンネル分）"""
    out = bytearray()
    i, n = 0, len(data)
    while i < n:
        # 同じ値の連続（3〜130）
        run = 1
        while i + run < n and run < 130 and data[i + run] == data[i]:
            run += 1
        if run >= 3:
            out.append(0x80 + run - 3)
            out.append(data[i])
            i += run
            continue
        # そのままの並び（1〜128）
        start = i
        while i < n and i - start < 128:
            if i + 2 < n and data[i] == data[i + 1] == data[i + 2]:
                break
            i += 1
        out.append(i - start - 1)
        out += data[start:i]
    return bytes(out)


def legacy_entries(img, size, rgb_type, mask_type, prefix=b""):
    im = img.resize((size, size), Image.LANCZOS)
    r, g, b, a = im.split()
    body = prefix + b"".join(packbits_icns(ch.tobytes()) for ch in (r, g, b))
    return [(rgb_type, body), (mask_type, a.tobytes())]


def png_bytes(img, size):
    import io
    buf = io.BytesIO()
    img.resize((size, size), Image.LANCZOS).save(buf, format="PNG")
    return buf.getvalue()


def main():
    out = sys.argv[1]
    master = draw_master()
    if len(sys.argv) > 2:
        master.save(sys.argv[2])
    if out.lower().endswith(".ico"):
        sizes = [(n, n) for n in (16, 20, 24, 32, 40, 48, 64, 128, 256)]
        master.resize((256, 256), Image.LANCZOS).save(out, format="ICO", sizes=sizes)
        return
    entries = []
    entries += legacy_entries(master, 16, b"is32", b"s8mk")
    entries += legacy_entries(master, 32, b"il32", b"l8mk")
    entries += legacy_entries(master, 48, b"ih32", b"h8mk")
    entries += legacy_entries(master, 128, b"it32", b"t8mk", prefix=b"\0\0\0\0")
    entries.append((b"ic08", png_bytes(master, 256)))
    entries.append((b"ic09", png_bytes(master, 512)))
    entries.append((b"ic10", png_bytes(master, 1024)))
    body = b"".join(t + struct.pack(">I", len(d) + 8) + d for t, d in entries)
    with open(out, "wb") as f:
        f.write(b"icns" + struct.pack(">I", len(body) + 8) + body)


if __name__ == "__main__":
    main()
