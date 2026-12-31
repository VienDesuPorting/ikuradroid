# IkuraDroid Changelog

English translation of the Russian changelog ([CHANGELOG.md](CHANGELOG.md)), which remains the authoritative version. The history of the old 2015–2016 Android port lives in the README and the archived VK thread.

All releases older than 2.5.0 have been removed from GitHub Releases: after the rework that went into 2.5.0, the old builds are obsolete and no longer make sense. The current version is 2.6.4.

## 2.6.4 — 2026-12-31

- BGI/Ethornell: the BGI engine is built in, on the public OpenBGI core. Sakura no Uta with the Russian translation (the repack) launches and plays through. The repack is recognized automatically, down to its rebuilt ipl._bp: the needed options apply themselves, with no openbgi.json. The picture renders in the right colors, and the engine appears on the Engines screen.
- BGI/Ethornell: BGI titles get an in-game menu: the Save/Load/Backlog/Skip/Exit sheet. The sheet scrolls, its rows press the script's own buttons, Close closes the backlog and the screens, and Exit ends the game at once. The menu no longer dismisses on a stray swipe — it closes only by its top part, and the menu-summoning swipe no longer advances the text. The save screen no longer crashes the engine, closing the app from the recents list no longer leaves the music playing in the background, and the engine's own boxes land in the launcher's shared log. The library tile takes the title's name from the game's own files — so the cover is found. Changing the font does not apply to BGI titles: the repack's font is part of its encoding; the app warns with a toast, and the font help has gained a note.
- Audio: the music crackle in the novels is gone — the music plays smoothly, without stray clicks. Long listening sessions drain the battery less now, and the crackle note has left the README's known bugs.
- NScripter: the menu_waveon/menu_waveoff script commands are now supported — the menu volumes behave as on PC: waveoff mutes everything until the next waveon, and the channel volumes persist. Fixed a scenario crash on a text color.
- Ikura: work on Snow Sakura has begun. The title launches, but a playthrough has not been verified yet.
- Will: in Little My Maid the eye and lip animations work now — the lip animation runs together with the voice acting and stops together with it; the intro can be skipped only after its first viewing, as in the PC original; the points system works, shaping the player's actions as in the PC original. For titles on the Will engine, the sound effects on a held button (the emulation of the PC's mouse hover) and the menu button's click sound work correctly. Quitting no longer hangs — it completes at the end of the exit fade.
- Settings: the launcher has a dedicated screen now — the game font, the app theme, log sharing, update checks and reset.
- Scaling filter: the picture's sharpness is a choice — Linear (the engine default), Bicubic (Catmull-Rom on the GPU: visibly sharper at no CPU cost) or xBRZ (for pixel art, on the CPU). The aspect ratio is always preserved — the filter only affects sharpness; the in-app help now says exactly that. The filter is experimental for now.
- Library: a game's actions, on a long press of its tile, live in a Material 3 bottom sheet; the tiles respond to presses; the titles always reserve two lines, so the grid rows stay even. Covers are searched by the titles' original names — VNDB finds them more reliably than by the translator's captions.

## 2.6.2 — 2026-11-18

- Umineko no Naku Koro ni and Umineko no Naku Koro ni Chiru with the Russian fan patch: music no longer disappears mid-game. Some of the tracks sit in files with Japanese names, and the engine could not find them among the unpacked ones — the game ran in silence, while tracks with Latin names kept playing as if nothing happened. Chiru also complained about missing sound files. The files are now found no matter which tool unpacked the game.
- Umineko no Naku Koro ni with the Russian fan patch: garbage in the text after a click is gone — extra characters could appear when moving to the next line. The culprit was an ordinary parenthesis in the Russian text, which the engine took for the start of Japanese ruby markup.
- Umineko no Naku Koro ni with the Russian fan patch: in the line where the name "Rosa" is explained with kanji, a literal service code of the translation — "Ъ2423" — could print instead of the proper character. Such codes are now parsed the same way as in the original player of this translation and turn back into kanji.
- NScripter: on some newer devices, interference resembling analog TV noise and a doubled image of the menu appeared instead of the black bars around the picture. The bars are now always drawn plain black, on every device.
- The installation guide's fan-patch example now uses Umineko no Naku Koro ni: it has several archives and folders, which makes it easy to see what exactly goes into `patch/`.

## 2.6.0 — 2026-11-15

- NScripter: the NScripter interpreter is built in — a fork of ONScripter (the ONScripter-Droid base, 20230825) with CP1251 support. Russian fan translations now launch right in the app: both parts of Higanbana no Saku Yoru ni, Umineko no Naku Koro ni Hane and its other parts, Rose Guns Days: The Best — all playable on a real device. Save/load and the backlog run on the engine's own screens. Fan patches that ship as files on top of the original game work through the `patch/` folder — nothing needs merging: files from `patch/` override the same-named ones from the original archives.
- NScripter: Higurashi no Naku Koro ni with the Russian fan patch is playable. The title needs text rework that is not a priority right now; the issue will be addressed in a future version.
- Kana ~ Little Sister: the title now launches and is runnable. There remain open questions on the correct behavior of music, in-game choices and saves.
- Saves: fixed the save bug for titles on the Ikura GDL/Will engines, where saves were not written into the game folder and were lost after reinstalling the app. On first launch the old saves are migrated into the folders of their respective titles automatically.
- Ikura GDL: a series of engine fixes without which Kana ~ Little Sister would not launch or complete: crashes on scene transitions and hangs on menu screens.
- Compatibility: the compatibility table has moved into its own document, `COMPATIBILITY.md` (an English version exists too), and the statuses have become more honest — there are now four: playable / runnable / launches / not tested. The Engines screen shows the same marks for every title and links to the full table.

## 2.5.1 — 2026-10-03

- Heart de Roommate: background music plays again after loading a save — the same track that was playing when it was saved. The track is written into the save, and music stopped before saving stays off after the load. Old saves work as before.

## 2.5.0 — 2026-10-01

- Heart de Roommate: a real textbox with the graphics from the game files, and choices that actually work. The text is drawn with the font bundled with the app instead of the engine's built-in one. The textbox renders without distortion, and the scenario no longer stalls on an empty screen.
- Heart de Roommate: the dialog layout is aligned with the PC version. The speaker name sits on the top row, the quote below it, and the line spacing matches the original. Narration and continuation pages no longer start on the name row.
- Heart de Roommate: speaker names that the original never showed, taken from the Russian release data. Narration stays unnamed.
- Heart de Roommate: fixed the transparent rendering of 24-bit images. The picture is no longer covered by a black rectangle; 32-bit `GGA` keeps its regular alpha blending.
- Ikura: MPEG-1 video playback via `pl_mpeg`. Videos from archives and plain `.mpg`/`.avi` files in the game folder are supported; Critical Point can use `.dat` files carrying an MPEG stream. Playback can be skipped with a tap on the screen; on PC, with a mouse click or any key.
- Ikura: CD-DA tracks from `WMSC` can play. Also fixed the reading of compressed WAVs from `Crescendo` — IMA ADPCM now decodes properly.
- Ikura: added the animated `GP 15/16/17` transitions and support for `GSCRL (0x62)`, which pans the viewport across an oversized VRAM surface. The 24-bit `GGD` alignment is fixed along the way.
- Touch: input is closer to PC behavior — the choice highlight is visible while pressing and commits on release. Fixed the click coordinate shift on wide screens, where the letterbox math was applied a second time.
- Save/load: the native Android save/load calls now open a Java slot dialog. 40 slots with screenshots, dates and scene captions are available. Fixed the Cyrillic captions and saving into empty slots.
- Library: tiles are now 2:3 posters with VNDB covers. Automatic cover search, a cache and manual cover removal are added. Ikura GDL titles can be auto-named from their `SUF`.
- Exiting a game on Android no longer shows the second `Exit game?` prompt when the user has already chosen exit inside the game. The save on exit stays.
- The "Settings" row of the in-game menu is disabled for now and shows a notice that the feature will arrive later.
- Little My Maid is marked as untested again.
- The remaining `vilevn.pck` mentions are gone: the file is no longer needed, so it disappeared from the hints and the regular log too.

## 2.0.6 — 2026-09-21

- Crescendo: music plays again on the intro, in the menu and during gameplay. `SE` and `WMSC` are read as native `SM2MPX10`; the MIDI bank comes from the separate MIDI file.
- Fixed the playback of IMA ADPCM WAVs.
- Critical Point: fixed mirrored savegame thumbnails on some devices.
- Critical Point: loading a save resumes the current scene music. New saves store the track; old saves behave as before.

## 2.0.5 — 2026-09-21

- Critical Point: choices are back inside the text window, as in the original. Fixed the row positions and the tap handling outside the choices.
- Updated the version strings in `config.h`.

## 2.0.4 — 2026-09-21

- Critical Point: nameless text now starts on the same row as the regular dialog text.

## 2.0.3 — 2026-09-20

- Critical Point: the text window shows speaker names with the colors from the original game.
- Fixed the `SAY` read: the name no longer loses its first two characters.
- The dialog text is back inside the window.
- Added a text shadow.
- The window position (`12,300`) was checked against the original.

## 2.0.2 — 2026-09-20

- Critical Point: fixed the character sprite coordinates.
- The text window moved to the bottom, as in the original (`12,300`, 616x152).
- The headless test gained an optional periodic frame dump.
- Updated the version in `common/config.h`.

## 2.0.1 — 2026-09-19

- Crescendo: fixed the recognition of the English release with the original `CresD.suf`.
- ViLE was renamed to IkuraDroid in all user-visible messages and logs; GPL headers untouched.
- The Crescendo choices were verified on the English release.
- Removed debug leftovers from the log and fixed a format string.
- The PC build gained a `LOGCAT` fallback and a documented choice autodrive.

## 2.0.0 — 2026-09-18

- Updated the app icon for different Android versions.
- The launcher menu was restyled to match the tile context menu.

## 1.9.8 — 2026-09-17

- The "About" screen now opens as a modal window.
- Added a top-down swipe that closes game-drawn windows.
- The game menu can be opened with a bottom-up swipe from anywhere on the screen.
- Fixed the black screen when relaunching a game.
- Added launch-stage messages and proper handling of an SDL renderer creation error.
- Fixed the library freezing after exiting a game.
- SDL was upgraded from 2.0.3 to 2.30.12.
- The tile context menu now respects the safe area.
- Critical Point: the choice highlight and geometry are closer to the PC version, with rows enlarged for touch.
- Fixed the game window scaling after the SDL 2.30 switch.
- The synthesis of mouse events from touch is disabled on Android.
- Immersive mode is reapplied when focus returns.
- Exiting through the game menu no longer leaves the library in a broken state.

## 1.9.7 — 2026-09-11

- Critical Point: fixed the black screen during events with multi-layer EV graphics.
- The dialog and text are aligned with the PC version.
- The choices are back inside the text window.
- Fixed the first two letters of choice entries being eaten.
- After exiting a game the app no longer stays in landscape.
- `minSdk` raised to 24; CI workflows removed, release signing became optional.

## 1.9.6 — 2026-09-10

- `vilevn.pck` is no longer needed for Ikura GDL.
- Ikura GDL games are recognized by their own data files.

## 1.9.5 — 2026-09-10

- The game menu opening gesture was changed.
- `vile_log.txt` was renamed to `ikuradroid_log.txt`.
- `libvile.so` was renamed to `libikuradroid.so`, the logcat tag to `ikuradroid`.
- The README was updated and this changelog was added.

## 1.9.4 — 2026-09-09

- Fixed touches on the Little My Maid choices.
- Choice entries were spaced out for a finger.
- Taps inside the window during a choice no longer scroll the text.
- Fixed the version number.

## 1.9.3 — 2026-09-09

- The Little My Maid choices were brought to the PC version.
- Added the «ОЧКИ» (points) bar on the game window frame.

## 1.9.2 — 2026-09-09

- Fixed the choices in the Russian Will releases: Little My Maid no longer crashes, Critical Point keeps script sync.
- The `OP02` grammar was split for CP and LMM.

## 1.9.1 — 2026-09-09

- The library tile context menu opens under the tile.

## 1.9.0 — 2026-09-09

- The library was reworked: multiple root folders, a context menu, new tiles and an in-app game exit.
- Added a bottom-up swipe for the game menu.
- A desktop core build for Linux was prepared (`pc/`, `vile-pc`).

## 1.8.2 — 2026-09-09

- Added the **Little My Maid** module for Will.
- Will dialogs were brought closer to the PC originals.
- Mouse-event synthesis from touch was disabled in SDL 2.0.3.

## 1.8.1 — 2026-09-09

- Added protection against broken Will WIPF data.
- The engine log is written to a file in the game folder.
- Unpacking of uncompressed WIPF frames was added.

## 1.8.0 — 2026-09-09

- The library recognizes game folders for all supported engines.

## 1.7.0 — 2026-09-08

- A built-in file browser replaced the SAF picker.

## 1.6.0 — 2026-09-08

- The "Engines" screen moved to `engines.json`.

## 1.5.0 — 2026-09-08

- Added the gesture menu.
- Removed the duplicate menu sheets.

## 1.4.0 — 2026-09-06

- The project was fully renamed to IkuraDroid (`su.viende.ikuradroid`).

## 1.3.0 — 2026-09-05

- The menu moved to Material 3.
- Added CI and signed releases.
- Removed old code and fixed resource linking.

## 1.2.0 — 2026-09-05

- The library moved to SAF.
- Added Material 3 UI and the "Engines" screen.

## 1.1.0 — 2026-09-05

- Added DayNight / Material You, M3 dialogs and cards, an adaptive icon.
- Added an "About" screen with attribution and the port's origins.

## 1.0.0 — 2026-09-05

- Vile was renamed to IkuraDroid (`applicationId` — `su.viende.ikuradroid`).

## 0.54.4 — 2026-09-05

- The game font is installed automatically.
- Removed the unused `vilevn.pck`.

## 0.54.3 — 2026-09-05

- Fixed the library grid crash and version captions.

## 0.54.2 — 2026-09-05

- First public push of the revived port: ViLE builds under Android again on a modern NDK, libraries are built for AArch64, release APK builds are restored.
