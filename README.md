# crs68k-practice-by-claude
(AI-gen used) Practice mod for Cho Ren Sha 68K 1.10 Windows version
drop crs68k_practice.ini and dinput8.dll into your CRS68K folder 
alongside the .exe 
make sure you downloaded 
crs68k_110_build20250615_wip19.zip
sha256sum : ce2a588d21e4b1e200925c53b5c52645f031b499c42abb15088f5f597ad4d035

if you already unzipped check the executable
cho_ren_sha_68k.exe
sha256sum : e54e8c50473dd2b5b501110699c439ca318d5d5d637c6ad8d0133f36dd48ac4a


claude-generated practice tool for cho ren sha 1.10 Windows version
if you are against using any kind of ai-generated tool, you can sort of cobble 
together this functionality using XM6 emulator for save states, in combination
with cheat engine to vary speed
this of course runs the game at 55hz, but having it a bit slower for 
practicing i think is cool
also i know you can run the game in retroarch with the x68 core, that probably 
is better than the standalone emulator route

but if you'd like to use this it's got quality of life stuff. ship auto-fires 
unless you turn that off. on keyboard WASD works in addition to the arrow 
keys, so you can use either to control the ship. 
since Shift already works as bomb it's a good combo

instead of START and CONTINUE it now has START NEW RUN and PRACTICE
START NEW RUN starts a non-modified run of the actual game, with the exception
of auto-fire and WASD controls. the former can be turned off of course.
PRACTICE opens the practice menu 

I had claude do a bunch of testing to make sure the replays recorded in 
START NEW RUN are functional. 
But i cannot guarantee 100% that they will never desync. So if you want to 
ensure you have a replay to video-capture later, just do your attempts
on an unmodified version

note: you probably know this but there is a "Fullscreen?" popup that appears 
before crs68k launches.
this is of course part of the game and not the mod







=====================================
= text below here and everything    =
= else in this repository generated =
=  by Claude Opus 5.6 Extra         =
=====================================


Cho Ren Sha 68k practice tool v9
(auto-fire, WASD movement, and a practice mode with 151 start points in both
loops, save states, reload on hit and game speed)
For: Windows ver1.10, build 2025/06/15 WIP19 only. With any other build it
shows a warning and does nothing; the game still runs normally.

WHAT YOU NEED
  - Windows 10 or 11, 64-bit.
  - Cho Ren Sha 68k for Windows, ver1.10, build 2025/06/15 WIP19
    (crs68k_110_build20250615_wip19.zip). The game itself isn't included here.

INSTALL
  1. Close the game if it's running.
  2. Copy these two files into the game's folder, next to
     cho_ren_sha_68k.exe:
        dinput8.dll            the mod
        crs68k_practice.ini    the settings
  3. Start the game. If it asks "Fullscreen mode?", answer Yes or No (see
     FULL SCREEN below). The title screen should then say START NEW RUN and
     PRACTICE.
  To remove the mod, delete those two files. No game file is changed.

  Updating from an older version: replace dinput8.dll. You can keep your old
  .ini and its settings; settings it doesn't know yet get their defaults.

  If you copy only dinput8.dll, the mod still works. It starts with its
  default settings and makes a new .ini when you change something.

  Your controls and other game settings aren't part of the mod. To bring them
  along, also copy etc_dat\config.ini into the new game's etc_dat folder. Or
  set them again in CONFIGURE on the title screen. (On a new install a
  controller moves with the D-pad only. CONFIGURE is where you change that.)

FULL SCREEN
  - The game itself asks "Fullscreen mode?" when it starts, with or without
    the mod. A fresh copy of the game always asks. After that it asks at every
    start while it's set to full screen, and stops asking once it's set to a
    window.
  - The game waits for your answer. If it seems stuck on an empty window right
    after starting, the question is probably behind another window: look for it
    with Alt+Tab.
  - To change it later: CONFIGURE on the title screen, then DISPLAY.
      FULL NEAREST, FULL BILINEAR, FULL CRT EFFECT   full screen
      WINDOW ...                                     in a window
  - The game's readme recommends full screen, because a window adds input lag.
  - The mod works the same in both.

IF IT DOESN'T SHOW UP
  - Check that dinput8.dll is in the same folder as cho_ren_sha_68k.exe and
    is still named exactly that (not "dinput8 (1).dll").
  - Windows may block files that came from the internet. Right-click
    dinput8.dll, choose Properties, tick Unblock if it's there, then OK.
  - Antivirus programs sometimes remove files like this, because the mod
    loads by standing in for a Windows DLL. Check the quarantine if
    dinput8.dll disappears.
  - A warning about the version means the game is a different build.
  - Wine/Proton: set the dinput8 override to "native, builtin".

ALWAYS ON
  - W A S D move the ship and work in the menus, just like the arrow keys.
    The arrow keys, number pad and controller still work as before. When you
    enter your name for a high score, W A S D type letters.
  - Enter confirms in every menu, like Shot. It does nothing while you play
    or while a replay is running.
  - Auto-fire: the ship shoots without holding Shot. F2 turns it on and off,
    on the title screen or during play, and it stays that way next time.

START NEW RUN
  The normal game from stage 1-1, with nothing changed except auto-fire and
  W A S D. None of the practice settings or practice keys below work here, so
  you can't trigger one by accident. High scores and replays save as usual.

REPLAYS
  - A run from START NEW RUN that makes the high score list is saved as a
    replay in rep_dat, as always. Auto-fire and W A S D are recorded like any
    other input.
  - To watch one: REPLAY UTILITY on the title screen, pick it, Shot or Enter.
  - Pause/Start (PageUp on the keyboard) or Shot pauses it. Pick RESUME or
    QUIT with Up / Down (or W / S), then Shot or Enter.
  - When a replay ends, the scores are shown. Shot or Enter goes back to the
    list of replays.
  - The practice keys and auto-fire don't do anything during a replay.
  - Replays made with the mod also play in the game without it.
  - Practice runs save no replays.

PRACTICE
  Opens the practice menu (it takes the place of CONTINUE).
    Up / Down       pick a line
    Left / Right    change it (Shot also steps forward)
    Enter           start practicing right away, from any line (so does
                    Pause/Start; on BACK TO TITLE it goes back)
    Shot            on START PRACTICE: start
    Bomb            back to the title
  Everything you change is saved for next time.

  LOOP            1 or 2
  STAGE           1-6 and 0 (the final stage)
  START AT        START, PART 2, PART 3, ... (each section of the stage, with
                  how far in it is), MIDBOSS (stages 1, 5 and 0), BOSS, and
                  TRUE BOSS (stage 0 in loop 2 only)
  RELOAD ON HIT   YES         any hit, including one that only breaks the shield
                  DEATH ONLY  shield hits don't reload
                  NO          play on as normal
  GAME SPEED      20% to 200%
  INVINCIBLE
  AUTO-FIRE       the same setting as F2, so it also counts for new runs
  POWER, BOMBS, SHIELD, EXTRA LIVES   what you start practice with
  LOCK POWER      ON: the shot stays at the POWER level above. P items don't
                  raise it, and dying doesn't reset it to 0.

THE PAUSE MENU (practice only; a new run has the game's plain pause)
  Up / Down picks a line, Left / Right changes it, Enter or Shot confirms.
  RESUME          or just press Pause/Start again
  SECTION         shows the section you're in. Left / Right goes through the
                  sections before and after it, on into other stages and the
                  other loop (hold to scroll). Enter or Shot takes you there.
                  Without changing it, that restarts the section you're in.
  STAGE           the same in whole stages
  RELOAD ON HIT, GAME SPEED, INVINCIBLE, AUTO-FIRE
  POWER           the ship's power right now. Changing it takes effect at once
                  and is also what you start with next time.
  LOCK POWER      holds the power at the level it has now
  QUIT TO TITLE

KEYS DURING PRACTICE
  F8 / F9         previous / next section, right away (paused or not)
  F4              reload on hit on/off
  - and =         slower / faster (hold to keep going), Backspace = 100%
  F5 / F7         save / load state
  F6              invincibility on/off
  F3              lock the power at its current level, on/off
  F2              auto-fire on/off
  Xbox-style pad: hold BACK and press
    left/right previous/next section, LB save, RB load,
    Y reload on hit on/off, down/up slower/faster (D-pad or left stick)

GOOD TO KNOW
  - A state is saved automatically at your start point (for a boss, when its
    music starts), so F7 always takes you back there.
  - Changing sections starts over there with the power, bombs, shield and
    lives set in the practice menu, and the score at 0. The practice menu
    then remembers that section.
  - Started from the practice menu, midboss, part and boss runs show the
    "STAGE n" intro, then jump ahead. From the pause menu or F8/F9 they skip
    it. From there the game plays on normally.
  - One save slot, held in memory. It is lost when you quit the game.
  - Speed changes the game, not the music: the music keeps its normal tempo.
  - Practice runs skip name entry, so they save no replay or high score.
  - Some bosses take a while to show up (the stage 6 boss slowly drifts
    down from above the screen, about 17 seconds after the automatic save).
    That's how the game does it. To skip the wait, press F5 once the boss is
    there: from then on every reload puts you straight back in the fight.
  - Part start times come from a play-through. Stages run on a timer, so
    they match real play except around midbosses, which take as long as
    you need to kill them.
  - Reload delay, keys and pad buttons are set in the .ini. WASD=0 there
    turns W A S D movement off.
  - The source is in the source folder (sections.h is the recorded table of
    start points). Building needs MinGW-w64:
      x86_64-w64-mingw32-gcc -O2 -shared -o dinput8.dll crs68k_practice.c dinput8.def -s

CHANGED IN v9
  - Enter now closes the scores shown after a replay, and after the demo on
    the title screen. Before, only the game's own buttons did.

CHANGED IN v8
  - Enter now works in the menu you get when you pause a replay (RESUME /
    QUIT). Before, only Shot and Pause/Start did.
  - These instructions: new FULL SCREEN and REPLAYS sections.

CHANGED IN v7
  - LOCK POWER in the practice and pause menus (F3), and POWER in the pause
    menu.

CHANGED IN v6
  - The practice pause screen is a menu: change section or stage, change
    settings, quit. F8/F9 and BACK + left/right change section directly.
  - Enter confirms in the menus, and starts practice in the practice menu.

CHANGED IN v5
  - W A S D movement.
  - START and CONTINUE are now START NEW RUN and PRACTICE. The old TITLE START
    setting, the old F7/F8/F9 title keys and Left/Right on the title are gone.
  - Practice keys work in practice only.
  - "Hold fire" is now called auto-fire. It works the same.
