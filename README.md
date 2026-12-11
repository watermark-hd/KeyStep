# KeyStep

仕事で使う文字入力を、記録を見ながら着実に速く正確にするためのタイピング練習アプリです。
Mac OS X 10.4 Tiger（PowerPC）から最新の macOS、Windows 7 以降で動きます。

A typing practice app that tracks your progress, in Japanese and English. Runs on Mac OS X 10.4 Tiger (PowerPC) through the latest macOS, and Windows 7 or later.
The English version includes common words, sentences, short passages, and terminal / Python / JavaScript / C / SQLite exercises with notes (1,120 exercises). The language follows your system setting and can be changed from Practice > Language. See README_en.txt in the download ([Mac](platform/macos/README_en.txt) / [Windows](platform/windows/README_en.txt)).

## 特長

- 国語・社会・短文・長文のほか、ターミナルのコマンド、Python、JavaScript、C言語、SQLite の問題を収録（合計 1,930 問）。プログラミング系の問題には「何をするものか」の説明付き
- 練習方式：自由練習・1分間測定・苦手克服（間違えやすい文字・問題を多めに出題）
- 判定方式：誤入力で止める／誤入力も残す
- 次に押すキーと指を案内するキーボード表示（JIS／US 配列）
- 履歴と成長曲線（入力速度・正確性・移動平均・目標）、CSV／JSON への書き出し
- 苦手分析（キーごとの誤入力率のヒートマップ、苦手な文字・問題、誤りの傾向）
- 自分の問題の追加（1問ずつ、または TXT ファイルから一括登録。UTF-8／Shift_JIS）
- 日本語と英語の表示（OS の言語に合わせる。「練習」メニューの「表示言語」で変更可）。英語表示では英語の問題集（1,120 問）を出題
- インターネット接続・利用者登録は不要。広告なし

## ダウンロード

[Releases](../../releases) から入手できます。

| ファイル | 対象 |
|---|---|
| KeyStep-版-mac.dmg | macOS 10.13 以降（Intel／Apple シリコン） |
| KeyStep-版-mac-legacy.dmg | Mac OS X 10.4 Tiger 〜 macOS 10.14（PowerPC／Intel） |
| KeyStep-版-win64.zip | Windows 7 以降の 64 ビット版 |
| KeyStep-版-win32.zip | Windows 7 以降の 32 ビット版 |

インストールと使い方は、配布物に入っている README.txt（[Mac 版](platform/macos/README.txt)・[Windows 版](platform/windows/README.txt)）を見てください。
電子署名をしていないため、初回の起動時に確認の画面が出ます（開き方は README.txt にあります）。

## 構成

```
core/              共通コア（C99）：判定・計測・履歴（SQLite）・苦手分析・問題TXT
platform/macos/    Mac 版（Cocoa、nib を使わずコードで画面を作る）
platform/windows/  Windows 版（Win32 API）
tests/             共通コアのテスト
third_party/       SQLite（amalgamation）
tools/             アイコン・配布用 zip を作るスクリプト
[0-9]*.txt         付属の問題（1行1問、説明はタブ区切り）
problems_en/       英語表示のときの付属の問題
```

設計の考え方と決めごとは [typing_app_design.md](typing_app_design.md) にまとめています。

## ビルド

```sh
make test            # 共通コアのテスト
make app             # Mac 版（build/KeyStep.app）
make dmg             # Mac 版のディスクイメージ（macOS 10.13 以降向け）
make dmg-legacy      # 古い Mac 向け（Tiger の Xcode 2.5、gcc-4.0 と 10.4u SDK で実行）
make win             # Windows 版（MinGW-w64 でクロスビルド。32 ビット版は WIN_ARCH=i686）
make win-zip         # Windows 版の配布用 zip（64 ビット版・32 ビット版）
```

Windows 版のビルドには MinGW-w64（`brew install mingw-w64`）が、アイコンの作成には Pillow が必要です。

## ライセンス

[MIT ライセンス](LICENSE)です。付属の問題TXTも含みます。
SQLite（third_party/sqlite）はパブリックドメインです。

## 作者

watermark_hd — https://oldmac.policy-log.jp/

履歴の保存には [SQLite](https://www.sqlite.org/)（パブリックドメイン）を使用しています。
