/*
 * TCController.h - メインウィンドウの制御
 */
#import <Cocoa/Cocoa.h>

#include "tc_history.h"
#include "tc_keyboard.h"
#include "tc_problemset.h"
#include "tc_session.h"

@class TCInputView;
@class TCHistoryController;
@class TCWeakController;
@class TCKeyboardView;
@class TCReviewController;
@class TCAddProblemController;

@interface TCController : NSObject
{
    NSWindow      *window;
    NSPopUpButton *genrePopup;
    NSPopUpButton *practicePopup;
    NSPopUpButton *judgePopup;
    NSButton      *startButton;
    NSButton      *stopButton;
    NSTextField   *problemField;
    NSTextField   *noteField;    /* 問題の説明（コマンドの意味など）。問題文のすぐ下に置く */
    TCInputView   *inputView;
    NSTextField   *statusField;
    TCKeyboardView *keyboardView;/* キーボードの絵（次のキーの案内・今回の誤入力） */
    NSView        *keyboardBox;  /* キーボードの入れ物（高さを変えて引き出しのように出し入れする） */
    NSButton      *keyboardButton;/* キーボードの表示・非表示（状態表示の行の右端） */
    NSTextField   *resultField;
    NSScrollView  *inputScroll;
    NSTextField   *reviewField;  /* 直前の問題と説明（次の問題を打ちながら読めるように） */
    NSButton      *reviewButton; /* 今回のおさらい */
    NSButton      *historyButton;
    NSButton      *weakButton;
    NSTextField   *genreLabel, *practiceLabel, *judgeLabel;

    /* 画面の高さ。問題文と説明の領域はジャンルごとに必要な高さにする */
    float          regionHeight; /* 問題文＋説明の領域の高さ（ジャンルで必要な高さ） */
    float          layoutRegion; /* 実際に使っている高さ（画面に収まるよう縮めることがある） */
    BOOL           setHasNotes;  /* 選んだジャンルに説明があるか */
    NSMutableDictionary *regionCache;  /* パス → [高さ, 説明の有無] */
    NSMutableArray *reviewItems; /* 今回の練習で完了した問題 [問題文, 説明] */
    TCReviewController *reviewController;
    TCAddProblemController *addController;

    NSArray       *genrePaths;   /* 問題TXTのパス（ジャンル選択の順） */
    NSArray       *genreSetIds;  /* 問題セットID（同じ順） */
    NSArray       *genreNames;   /* 表示名（同じ順） */
    NSTimer       *timer;

    tc_problemset  problems;
    BOOL           problemsLoaded;
    tc_session    *session;
    size_t        *order;        /* 出題順（問題番号を並べ替えたもの） */
    size_t         orderPos;
    double        *weights;      /* 苦手克服の出題の重み（苦手克服でなければ NULL） */
    size_t         current;      /* 出題中の問題番号 */
    BOOL           lastWasMiss;  /* 直前の入力が誤入力か（表示用） */
    BOOL           asciiProblems;/* 問題が半角英数記号のみか（フォント選択・キーの案内用） */

    /* キーボード */
    const tc_keyboard *keyboard;
    BOOL           keyboardShown;

    /* 表示言語の設定（"auto"・"ja"・"en"）。変更は次回の起動から */
    char           languageSetting[8];

    /* 履歴保存 */
    tc_history    *history;      /* 開けなかった場合は NULL（練習はできるが保存しない） */
    NSString      *historyError; /* 開けなかった理由（結果欄に表示する） */
    NSString      *currentSetId; /* 問題セットID（ファイル名、NFC） */
    NSString      *currentGenre;
    int64_t        startedUnix;  /* 練習開始日時 */
    TCHistoryController *historyController;  /* 履歴ウィンドウ（最初に開くときに作る） */
    TCWeakController    *weakController;     /* 苦手分析ウィンドウ（同上） */
}
- (void)showWindow;
- (void)showHistory:(id)sender;
- (void)showWeakAnalysis:(id)sender;
- (void)toggleKeyboard:(id)sender;
- (void)useJISLayout:(id)sender;
- (void)useUSLayout:(id)sender;
/* 表示言語（「練習」メニュー → 「表示言語」） */
- (void)useLanguageAuto:(id)sender;
- (void)useLanguageJapanese:(id)sender;
- (void)useLanguageEnglish:(id)sender;
- (void)showAddProblem:(id)sender;
- (void)openUserProblemFolder:(id)sender;
/* 自作の問題フォルダ（なければ作る） */
- (NSString *)userProblemDir;
/* ジャンルの一覧を読み直す（問題を追加した後など）。selectSetId を選ぶ（nil なら今の選択） */
- (void)reloadGenresSelecting:(NSString *)selectSetId;
- (BOOL)validateMenuItem:(NSMenuItem *)item;
@end
