#!/usr/bin/env python3
"""
make_zip.py - Windows 版の配布用 zip を作る

使い方: make_zip.py <出力.zip> <まとめるフォルダ>

フォルダ名を最上位にして中身をすべて入れる。
ファイル名は Shift_JIS（CP932）で記録する。Windows 7 の「すべて展開」は
zip の UTF-8 の印を読まないため、UTF-8 にすると日本語のファイル名（問題TXT）が
文字化けする。日本語版 Windows は 7〜11 のどれも CP932 として読む。
"""
import os
import sys
import unicodedata
import zipfile


class CP932Info(zipfile.ZipInfo):
    def _encodeFilenameFlags(self):
        # UTF-8 の印（0x800）を付けずに CP932 で書く
        return self.filename.encode("cp932"), self.flag_bits & ~0x800


def main():
    if len(sys.argv) != 3:
        sys.exit("使い方: make_zip.py <出力.zip> <まとめるフォルダ>")
    out, src = sys.argv[1], os.path.normpath(sys.argv[2])
    top = os.path.basename(src)
    base = os.path.dirname(src)
    if os.path.exists(out):
        os.remove(out)
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for root, dirs, files in os.walk(src):
            dirs.sort()
            for name in sorted(files):
                if name.startswith("."):
                    continue
                path = os.path.join(root, name)
                # Mac のファイル名は分解形（NFD）のことがあるので合成形（NFC）にそろえる
                arc = unicodedata.normalize("NFC", os.path.relpath(path, base).replace(os.sep, "/"))
                info = CP932Info.from_file(path, arc)
                info.compress_type = zipfile.ZIP_DEFLATED
                with open(path, "rb") as f:
                    z.writestr(info, f.read(), compresslevel=9)
    print(out)


if __name__ == "__main__":
    main()
