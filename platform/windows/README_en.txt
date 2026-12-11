KeyStep @VERSION@ (Windows)
===========================

KeyStep is a typing practice app that helps you type faster and more
accurately, step by step, while you watch your progress.
It includes common words, everyday sentences, short passages, terminal
commands, Python, JavaScript, C and SQLite (1,120 exercises in English).
The programming exercises come with a note explaining what each line does.
No internet connection or account is needed, and there are no ads.


* System requirements

  KeyStep-@VERSION@-win64.zip
    64-bit Windows 7 or later (almost all Windows 10 / 11 PCs)

  KeyStep-@VERSION@-win32.zip
    32-bit Windows 7 or later

  If you are not sure which one you need, try win64 first.
  If it does not start, use win32.


* Installing

  1. Right-click the zip file and choose "Extract All"
     (if you open KeyStep.exe from inside the zip, no exercises are loaded)
  2. Put the extracted "KeyStep" folder anywhere you like, such as Documents
  3. Double-click KeyStep.exe in the folder

  If "Windows protected your PC" appears the first time, click
  "More info" and then "Run anyway". It will not appear again.

  If Smart App Control is turned on in Windows 11, the app may not open
  (it is not digitally signed).

  To start KeyStep from the Start menu or desktop, right-click KeyStep.exe
  and choose "Pin to Start" or "Create shortcut".
  Do not move or delete the problems folder next to KeyStep.exe.


* Language

  KeyStep follows the Windows display language: Japanese on Japanese
  Windows, English otherwise. To choose, use Practice > Language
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
    Keep errors     Wrong keys stay in the input field; delete them with
                    Backspace and retype

  Buttons at the bottom
    Review This Session...  The exercises you typed this time, with notes
    History...              Your records and progress charts. You can set goals
    Weak Spots...           Keys (color-coded), characters and exercises you
                            often miss

  Practice menu
    Show History (Ctrl+Y) / Show Weak Spots (Ctrl+J)
    Show Keyboard (Ctrl+K)   Shows or hides the keyboard guide (next key and finger)
    JIS Layout / US Layout   Switches the keyboard layout
    Add Exercises... (Ctrl+N) Creates your own categories and exercises
    Open My Exercises Folder
    Language                 Automatic / Japanese / English


* Making your own exercises

  Use Practice > Add Exercises... to create a category and add exercises.
  "Import TXT File..." adds all the exercises in a text file at once.

  Text file format:
    - One exercise per line
    - To add a note, type a tab after the exercise and then the note
    - Encoding: UTF-8 or Shift_JIS (files saved in Notepad work as they are)

  Your exercises are saved in this folder:

    %APPDATA%\TypingApp\problems\

  You can also edit the files directly in Notepad (the file name becomes
  the category name). Practice > Open My Exercises Folder opens it.


* Where your records are saved

    %APPDATA%\TypingApp\history.sqlite3

  You can export your records as CSV (opens in Excel) or JSON from the
  History window. Your records are kept when you update to a new version.


* Uninstalling

  Delete the KeyStep folder. To also remove your records and exercises,
  type %APPDATA% in the File Explorer address bar, open it, and delete
  the TypingApp folder there too.


* About

  Author: watermark_hd
  Website: https://oldmac.policy-log.jp/

  History is stored with SQLite (public domain).
