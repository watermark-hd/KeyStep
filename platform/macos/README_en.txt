KeyStep @VERSION@ (Mac)
=======================

KeyStep is a typing practice app that helps you type faster and more
accurately, step by step, while you watch your progress.
It includes common words, everyday sentences, short passages, terminal
commands, Python, JavaScript, C and SQLite (1,120 exercises in English).
The programming exercises come with a note explaining what each line does.
No internet connection or account is needed, and there are no ads.


* System requirements

  KeyStep-@VERSION@-mac.dmg
    macOS 10.13 or later (Intel / Apple silicon)

  KeyStep-@VERSION@-mac-legacy.dmg
    Mac OS X 10.4 Tiger to macOS 10.14 (PowerPC / Intel)


* Installing

  Open the disk image and drag "KeyStep" to the Applications folder.

  Recent versions of macOS may refuse to open the app the first time, saying
  the developer cannot be verified. If that happens:

    macOS 15 or later
      1. Double-click KeyStep and click "Done" in the window that appears
      2. Open "Privacy & Security" in System Settings
      3. Click "Open Anyway" near the bottom, then click "Open" again

    macOS 14 or earlier
      Control-click (or right-click) KeyStep, choose "Open", and click
      "Open" again in the window that appears

  After that, you can open it with a normal double-click.


* Language

  KeyStep follows your system language: Japanese on a Japanese Mac,
  English otherwise. To choose, use Practice > Language
  (the change takes effect the next time you start KeyStep).
  In English, the English exercises are shown and the keyboard guide
  starts with the US layout.


* How to use

  1. Choose a category, a mode and how typos are handled, then press "Start"
  2. Type the exercise shown (when you finish one correctly, the next appears)
  3. Press "Stop" (or wait one minute in the 1-minute test) to see your results

  Modes
    Free practice   No time limit. While you read a note (a pause of more than
                    1 second between exercises), the timer stops
    1-minute test   Measures your speed and accuracy for one minute
    Weak spots      Shows more exercises with the characters you often miss

  Typos
    Stop on error   A wrong key is not entered; you continue once you type
                    the right one
    Keep errors     Wrong keys stay in the input field; delete them and retype

  Buttons at the bottom
    Review This Session...  The exercises you typed this time, with notes
    History...              Your records and progress charts. You can set goals
    Weak Spots...           Keys (color-coded), characters and exercises you
                            often miss

  Practice menu
    Show History (Cmd-Y) / Show Weak Spots (Cmd-J)
    Show Keyboard (Cmd-K)   Shows or hides the keyboard guide (next key and finger)
    JIS Layout / US Layout  Switches the keyboard layout
    Add Exercises... (Cmd-N) Creates your own categories and exercises
    Open My Exercises Folder
    Language                Automatic / Japanese / English


* Making your own exercises

  Use Practice > Add Exercises... to create a category and add exercises.
  "Import TXT File..." adds all the exercises in a text file at once.

  Text file format:
    - One exercise per line
    - To add a note, type a tab after the exercise and then the note
    - Encoding: UTF-8 or Shift_JIS

  Your exercises are saved in this folder:

    ~/Library/Application Support/TypingApp/problems/

  You can also edit the files directly in a text editor (the file name
  becomes the category name).


* Where your records are saved

    ~/Library/Application Support/TypingApp/history.sqlite3

  You can export your records as CSV or JSON from the History window.


* Uninstalling

  Move KeyStep to the Trash. To also remove your records and exercises,
  move the folder ~/Library/Application Support/TypingApp to the Trash too.


* About

  Author: watermark_hd
  Website: https://oldmac.policy-log.jp/

  History is stored with SQLite (public domain).
