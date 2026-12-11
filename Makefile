# KeyStep（タイピング練習アプリ）のビルド
# 利用者に見える名前は KeyStep。記録の保存場所（TypingApp フォルダ）と Mac のバンドルIDは
# 以前の版の記録・設定を引き継ぐため、仮の名前（TypingApp）のまま変えない。
#
#   make            共通コア（SQLite を含む）とテストをビルド
#   make test       テストを実行
#   make app        Mac 版（最新 macOS 用: x86_64 / arm64、10.13 以降）
#   make app-legacy Mac 版（Tiger 機で実行: ppc / i386 Universal Binary、10.4 以降）
#   make dmg        配布用ディスクイメージ（make app の版。最新 macOS で実行。アドホック署名する）
#   make dmg-legacy 配布用ディスクイメージ（make app-legacy の版。Tiger 機で実行）
#   make win        Windows 版（MinGW-w64 でクロスビルド。WIN_ARCH=x86_64 または i686）
#   make clean      生成物を削除
#
# 版は core/tc_version.h の TC_APP_VERSION だけで決める（Info.plist・README・ファイル名に反映）。
#
# コンパイラの指定例:
#   make CC=gcc-4.0                 (Tiger の Apple GCC)
#   make CC=/usr/local/bin/gcc-14   (Tigerbrew の GCC 14)
#   make CC=x86_64-w64-mingw32-gcc  (Windows 向けクロスビルド)
#
# アイコン（platform/macos/TypingApp.icns）は tools/make_icon.py で作る（Pillow が必要）。
#
# 注意: SQLite（約 960 万バイト）のコンパイルは iBook G4 で約 3〜4 分かかる。
#       一度作った .o は再利用されるので、make clean は必要なときだけ行う。

CC      ?= cc
AR      ?= ar
RANLIB  ?= ranlib
CFLAGS  ?= -O2
BUILD   ?= build
LDLIBS  ?= -lm

# 共通コアは警告を厳しくする
CORE_CFLAGS = $(CFLAGS) -std=c99 -Wall -Wextra -pedantic -Ithird_party/sqlite

# SQLite の設定
#   THREADSAFE=0            アプリは1スレッドから使うため不要な排他処理を省く
#   OMIT_LOAD_EXTENSION     拡張の動的読み込みは使わない（dlopen が不要になる）
#   ENABLE_LOCKING_STYLE=0  10.5 以降の API（gethostuuid）を使わず、Tiger でも動かす
#   DQS=0                   文字列を "..." で書く古い書き方を許さない
SQLITE_DEFS = -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION \
              -DSQLITE_ENABLE_LOCKING_STYLE=0 -DSQLITE_DQS=0 -DSQLITE_DEFAULT_MEMSTATUS=0
SQLITE_SRC  = third_party/sqlite/sqlite3.c

CORE_SRC = core/tc_utf8.c core/tc_problemset.c core/tc_session.c core/tc_history.c core/tc_weak.c core/tc_keyboard.c core/tc_lang.c
CORE_OBJ = $(CORE_SRC:core/%.c=$(BUILD)/%.o)
VERSION := $(shell sed -n 's/.*TC_APP_VERSION "\(.*\)".*/\1/p' core/tc_version.h)

CORE_HDR = core/tc_version.h core/tc_common.h core/tc_utf8.h core/tc_problemset.h core/tc_session.h core/tc_history.h \
           core/tc_history_internal.h core/tc_weak.h core/tc_keyboard.h core/tc_lang.h
SQLITE_OBJ = $(BUILD)/sqlite3.o
LIB      = $(BUILD)/libtcore.a
TEST     = $(BUILD)/test_core

all: $(LIB) $(TEST)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/%.o: core/%.c $(CORE_HDR) | $(BUILD)
	$(CC) $(CORE_CFLAGS) -c $< -o $@

$(SQLITE_OBJ): $(SQLITE_SRC) | $(BUILD)
	$(CC) $(CFLAGS) $(SQLITE_DEFS) -c $(SQLITE_SRC) -o $@

$(LIB): $(CORE_OBJ) $(SQLITE_OBJ)
	rm -f $@
	$(AR) rc $@ $(CORE_OBJ) $(SQLITE_OBJ)
	$(RANLIB) $@

$(TEST): tests/test_core.c $(LIB) $(CORE_HDR)
	$(CC) $(CORE_CFLAGS) tests/test_core.c $(LIB) $(LDLIBS) -o $@

test: $(TEST)
	./$(TEST) data/sample.txt [0-9]*.txt

# ---- Mac 版 ----
MAC_SRC   = platform/macos/main.m platform/macos/TCController.m platform/macos/TCInputView.m \
            platform/macos/TCHistoryController.m platform/macos/TCChartView.m \
            platform/macos/TCKeyboardView.m platform/macos/TCWeakController.m \
            platform/macos/TCReviewController.m platform/macos/TCAddProblemController.m $(CORE_SRC)
MAC_HDR   = platform/macos/TCController.h platform/macos/TCInputView.h platform/macos/TCStrings.h \
            platform/macos/TCHistoryController.h platform/macos/TCChartView.h \
            platform/macos/TCKeyboardView.h platform/macos/TCWeakController.h \
            platform/macos/TCReviewController.h platform/macos/TCAddProblemController.h $(CORE_HDR)
MAC_MINOS ?= 10.13
MAC_ARCH ?= -arch x86_64 -arch arm64 -mmacosx-version-min=$(MAC_MINOS)
MAC_FLAGS = -O2 -std=gnu99 -Wall -Wno-deprecated-declarations -Icore -Iplatform/macos -Ithird_party/sqlite
MAC_SQLITE_OBJ = $(BUILD)/mac-sqlite3.o
APP       = $(BUILD)/KeyStep.app

app: $(APP)

$(MAC_SQLITE_OBJ): $(SQLITE_SRC) | $(BUILD)
	$(CC) -O2 $(MAC_ARCH) $(SQLITE_DEFS) -c $(SQLITE_SRC) -o $@

$(APP): $(MAC_SRC) $(MAC_HDR) $(MAC_SQLITE_OBJ) platform/macos/Info.plist platform/macos/TypingApp.icns $(wildcard problems_en/*.txt)
	rm -rf $@
	mkdir -p $@/Contents/MacOS $@/Contents/Resources/problems/en $@/Contents/Resources/en.lproj $@/Contents/Resources/ja.lproj
	$(CC) $(MAC_FLAGS) $(MAC_ARCH) $(MAC_SRC) $(MAC_SQLITE_OBJ) -framework Cocoa -o $@/Contents/MacOS/KeyStep
	sed -e 's/@VERSION@/$(VERSION)/g' -e 's/@MINOS@/$(MAC_MINOS)/g' platform/macos/Info.plist > $@/Contents/Info.plist
	cp platform/macos/TypingApp.icns $@/Contents/Resources/
	printf 'APPL????' > $@/Contents/PkgInfo
	cp [0-9]*.txt $@/Contents/Resources/problems/
	cp problems_en/[0-9]*.txt $@/Contents/Resources/problems/en/

app-legacy:
	$(MAKE) app CC=gcc-4.0 BUILD=build-legacy MAC_MINOS=10.4 \
	  MAC_ARCH="-arch ppc -arch i386 -isysroot /Developer/SDKs/MacOSX10.4u.sdk -mmacosx-version-min=10.4"

# ---- Windows 版 ----
# Mac などで MinGW-w64 を使って作る（brew install mingw-w64）。
#   C ランタイムは Windows 7 にも最初からある msvcrt.dll を使う（UCRT は Windows 7 では更新が必要なため）。
#   printf の類は MinGW 自前の実装を使い、C99 どおりに動かす。
WIN_ARCH  ?= x86_64
WIN_TOOL   = $(WIN_ARCH)-w64-mingw32
WIN_CC     = $(WIN_TOOL)-gcc -mcrtdll=msvcrt-os
WIN_BUILD  = build-win-$(WIN_ARCH)
WIN_SRC    = platform/windows/main.c platform/windows/tc_win_util.c platform/windows/tc_win_text.c platform/windows/tc_win_keyboard.c \
             platform/windows/tc_win_history.c platform/windows/tc_win_weak.c platform/windows/tc_win_add.c $(CORE_SRC)
WIN_HDR    = platform/windows/tc_win_util.h platform/windows/tc_win_text.h platform/windows/tc_win_keyboard.h platform/windows/tc_win_windows.h platform/windows/resource.h $(CORE_HDR)
WIN_FLAGS  = -O2 -std=gnu99 -Wall -Wextra -municode -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 \
             -D__USE_MINGW_ANSI_STDIO=1 -Icore -Iplatform/windows -Ithird_party/sqlite
WIN_DIR    = $(WIN_BUILD)/KeyStep
WIN_APP    = $(WIN_DIR)/KeyStep.exe

win: $(WIN_APP)

$(WIN_BUILD)/win-sqlite3.o: $(SQLITE_SRC)
	mkdir -p $(WIN_BUILD)
	$(WIN_CC) -O2 $(SQLITE_DEFS) -c $(SQLITE_SRC) -o $@

$(WIN_BUILD)/TypingApp-res.o: platform/windows/TypingApp.rc platform/windows/TypingApp.ico \
                              platform/windows/TypingApp.manifest platform/windows/resource.h core/tc_version.h
	mkdir -p $(WIN_BUILD)
	$(WIN_TOOL)-windres -c 65001 -Icore -Iplatform/windows platform/windows/TypingApp.rc -O coff -o $@

$(WIN_APP): $(WIN_SRC) $(WIN_HDR) $(WIN_BUILD)/win-sqlite3.o $(WIN_BUILD)/TypingApp-res.o [0-9]*.txt $(wildcard problems_en/*.txt)
	rm -rf $(WIN_DIR)
	mkdir -p $(WIN_DIR)/problems/en
	$(WIN_CC) $(WIN_FLAGS) -mwindows -static $(WIN_SRC) $(WIN_BUILD)/win-sqlite3.o $(WIN_BUILD)/TypingApp-res.o \
	  -limm32 -lcomctl32 -lcomdlg32 -lgdi32 -lshell32 -lole32 -o $@
	$(WIN_TOOL)-strip $@
	cp [0-9]*.txt $(WIN_DIR)/problems/
	cp problems_en/[0-9]*.txt $(WIN_DIR)/problems/en/

# ---- 配布用ディスクイメージ ----
# 中身：KeyStep.app、Applications へのリンク、README.txt・README_en.txt（BOM 付き UTF-8。Tiger のテキストエディットでも読める）
DIST     = dist
DMG_NAME = KeyStep-$(VERSION)-mac
DMG_SIGN = codesign --force -s -

dmg: $(APP)
	$(MAKE) dmg-image APP_DIR=$(BUILD) DMG_FILE=$(DMG_NAME).dmg

dmg-legacy:
	$(MAKE) app-legacy
	$(MAKE) dmg-image APP_DIR=build-legacy DMG_FILE=$(DMG_NAME)-legacy.dmg DMG_SIGN=true

dmg-image:
	rm -rf $(APP_DIR)/dmg $(DIST)/$(DMG_FILE)
	mkdir -p $(APP_DIR)/dmg $(DIST)
	ditto $(APP_DIR)/KeyStep.app $(APP_DIR)/dmg/KeyStep.app
	$(DMG_SIGN) $(APP_DIR)/dmg/KeyStep.app
	ln -s /Applications $(APP_DIR)/dmg/Applications
	printf '\357\273\277' > $(APP_DIR)/dmg/README.txt
	sed 's/@VERSION@/$(VERSION)/g' platform/macos/README.txt >> $(APP_DIR)/dmg/README.txt
	sed 's/@VERSION@/$(VERSION)/g' platform/macos/README_en.txt > $(APP_DIR)/dmg/README_en.txt
	hdiutil create -srcfolder $(APP_DIR)/dmg -fs HFS+ -volname "KeyStep $(VERSION)" \
	  -format UDZO -imagekey zlib-level=9 -o $(DIST)/$(DMG_FILE)
	# 拡張属性（FinderInfo など）を消す。付いたままだと、新しい Mac から Tiger のファイル共有へ
	# Finder でコピーしたときに「一部のデータを読み込めない」で失敗することがある（Tiger には xattr がないので失敗は無視）
	-xattr -c $(DIST)/$(DMG_FILE) 2>/dev/null
	rm -rf $(APP_DIR)/dmg

# ---- Windows 版の配布用 zip（64 ビット版と 32 ビット版） ----
# 中身：KeyStep\KeyStep.exe、problems、README.txt・README_en.txt（BOM 付き UTF-8・CRLF。Windows 7 のメモ帳でも読める）
win-zip:
	$(MAKE) win-zip-arch WIN_ARCH=x86_64 ZIP_SUFFIX=win64
	$(MAKE) win-zip-arch WIN_ARCH=i686 ZIP_SUFFIX=win32

win-zip-arch: $(WIN_APP)
	mkdir -p $(DIST)
	printf '\357\273\277' > $(WIN_DIR)/README.txt
	sed -e 's/@VERSION@/$(VERSION)/g' -e 's/$$/\r/' platform/windows/README.txt >> $(WIN_DIR)/README.txt
	sed -e 's/@VERSION@/$(VERSION)/g' -e 's/$$/\r/' platform/windows/README_en.txt > $(WIN_DIR)/README_en.txt
	python3 tools/make_zip.py $(DIST)/KeyStep-$(VERSION)-$(ZIP_SUFFIX).zip $(WIN_DIR)

# ---- 追加問題集の配布用 zip（problem_packs の中身） ----
PACK_NAME = KeyStep-問題集-1
packs-zip:
	rm -rf $(BUILD)/$(PACK_NAME)
	mkdir -p $(BUILD)/$(PACK_NAME) $(DIST)
	cp problem_packs/*.txt $(BUILD)/$(PACK_NAME)/
	python3 tools/make_zip.py $(DIST)/KeyStep-problems-1.zip $(BUILD)/$(PACK_NAME)

clean:
	rm -rf $(BUILD) build-legacy build-win-*

.PHONY: all test clean app app-legacy dmg dmg-legacy dmg-image win win-zip win-zip-arch packs-zip
