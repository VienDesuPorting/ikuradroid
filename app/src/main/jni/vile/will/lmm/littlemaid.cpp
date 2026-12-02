/*
 * IkuraDroid - Little My Maid engine module
 * Copyright (c) 2026, VienDesu! Porting Team
 * All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 3 of the License.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include "littlemaid.h"
#include "lmmtv.h"
#include "../../common/cfg.h"
#include "../../common/savegame.h"
#include <cstdio>
#include <cerrno>

LittleMyMaid::LittleMyMaid(uString Path) : EngineWill(640,480) {
	// LMM scripts use the CP-era grammar: short argument blocks for
	// OP4A/OP21/OP22/OP25/OP26/OP0B/OP23 plus the LMM trap lengths
	script_v2=true;
	// LMM-only trap: OP02 choice items carry a leading u16 parameter
	// (byte-verified; CP items go straight to the caption)
	choice_params=true;

	// PC-faithful "opening already watched" latch. On the PC,
	// word_698770[2000] (= var 0x7D0) lives past the script flush and
	// survives every New Game for the process lifetime; S_001 shows
	// its skip prompt only when it is non-zero. Android has no
	// persistent .data, so restore it from the raw latch file before
	// the boot chain (the ctor prealloc already zeroed the
	// block). First launch ever: no file -> latch 0 -> autoplay once,
	// exactly like a fresh PC install.
	opening_watched=ReadOpeningLatch();

	// Add resources (ARC-8, same container family as Critical Point)
	AddBGM(new ArchiveWillARC(Path+"Bgm.arc"));
	AddVoices(new ArchiveWillARC(Path+"Voice.arc"));
	AddSE(new ArchiveWillARC(Path+"Se.arc"));
	AddScripts(new ArchiveWillARC(Path+"Rio.arc"));
	AddImages(new ArchiveWillARC(Path+"Chip.arc"));
	AddOther(new ArchiveWillARC(Path+"Chip.arc"));

	// Configure textview (dialog window from winbase0 + winip0 mask)
	DestroyWidget(textview);
	textview=new LMMTextview(this);
	AddWidget(textview,VL_TEXTVIEW);

	// Boot the script chain (START.SCR -> BRAND.SCR -> MAINMENU.SCR)
	EventGameDialog(VD_TITLE);
}

/*! \brief latch file: read side
 *
 *  Path mirrors Savegame::Savename (Cfg::Path::save + "/"), name
 *  "LMMaid.opening" - the dot keeps it out of the <NativeID><index>
 *  pattern the SDLActivity save-migration scan matches, so the file
 *  is never touched by anything but this code.
 */
bool LittleMyMaid::ReadOpeningLatch(){
	bool retval=false;
	uString path=Cfg::Path::save;
	if(path.length()){
		path+="/";
	}
	path+="LMMaid.opening";
	FILE *rf=fopen(path.c_str(),"rb");
	if(rf){
		int c=fgetc(rf);
		fclose(rf);
		retval=(c=='1');
	}
	if(!retval){
		// savegame seed: a save slot can only be written
		// in-game, past S_002's latch record, so any existing
		// savegame proves the opening was already watched. Covers
		// installs upgraded from older builds (no LMMaid.opening
		// was ever written there) and players who always exited
		// mid-opening (S_002 never loaded, the latch never armed -
		// and without the skip prompt there was no other way out,
		// a catch-22). NB: Savename prepends Cfg::Path::save itself
		for(int i=0;i<999 && !retval;i++){
			retval=EDL_ReadableFile(Savegame::Savename(NativeID(),i));
		}
	}
	return retval;
}

/*! \brief latch file: write side
 */
void LittleMyMaid::WriteOpeningLatch(){
	if(!opening_watched){
		return;
	}
	uString path=Cfg::Path::save;
	if(path.length()){
		path+="/";
	}
	path+="LMMaid.opening";
	FILE *wf=fopen(path.c_str(),"wb");
	if(wf){
		fputs("1\n",wf);
		fclose(wf);
	}
	else{
		LogError("LMM: cannot write opening latch %s (errno %d)",
			path.c_str(),errno);
	}
}

/*! \brief entering S_002 = the opening ended
 *
 *  Every S_001 route funnels into S_002 (watched fully via the tail
 *  jump at 0x426, skipped via the prompt route 0x420), and in-game
 *  quickloads land past it as well - so script entry alone is the
 *  most robust "opening done" signal, independent of whether the
 *  S_002@0x3b calc record itself executed.
 */
void LittleMyMaid::OnScriptLoaded(uString Script){
	if(Script=="S_002" && !opening_watched){
		opening_watched=true;
		WriteOpeningLatch();
	}
}

/*! \brief S_002@0x3b writes var[0x7D0]=1 - mirror the latch
 *
 *  Covers save/load round-trips that restore the whole var block
 *  without passing through OnScriptLoaded.
 */
void LittleMyMaid::OnPersistentVarWrite(Uint16 Reg,Uint16 Value){
	if(Reg==0x7D0){
		opening_watched=(Value!=0);
		WriteOpeningLatch();
	}
}

/*! \brief force the latch before the title chain runs
 *
 *  VD_TITLE fires from the ctor and from the in-game menu's
 *  "to the title"; both must see the latch, so var 0x7D0 is set
 *  from the engine-side flag (RAM this session, file across
 *  launches) before START.SCR loads. The S_001 first record then
 *  shows the skip prompt instead of autoplaying.
 */
void LittleMyMaid::OnTitleRestore(){
	SetVar(0x7D0,opening_watched?1:0);
}

/*! LMM choice layout (byte-verified scripts + PC reference screenshot)
 *
 *  The original prints the choice captions as plain white lines inside
 *  the dialog window: left-aligned at x=167, first line top y=32 with a
 *  ~20px pitch, and the SELECT caption above them at (111,7). The item
 *  rows stretch across the window body for comfortable touch input.
 */
void LittleMyMaid::LayoutTextSelection(Stringlist *items){
	// Touch usability: the PC original stacks 22px rows with no gaps,
	// which is fine for a mouse but unforgiving for a fingertip. Rows
	// are spaced 36px apart with 28px hit areas (8px dead gap between
	// items); menus of 4+ items fall back to tighter 28px rows to
	// stay inside the dialog window
	int count=0;
	uString text;
	for(;items->GetString(count,&text);count++);
	int step=count>3?28:36;
	int height=step-8;
	selection->SetFontSize(Cfg::Font::default_size);
	selection->SetAlignment(HA_LEFT,VA_CENTER);
	selection->SetColors(0x58585880,0xFFFFFFFF,0x00000000,0xFFFFFFFF);
	selection->SetBackgroundFill(false);
	// The dialog widget must own the window rectangle or touches
	// never reach the items: EngineBase::GetWidgetAt() hit-tests the
	// dialog itself (Widget::TestMouse) before DialogBase looks up
	// the buttons. The window spans the top 145 pixels (winbase0)
	selection->Move(0,0);
	selection->Resize(640,145);
	selection->SetSwallowMisses(true);
	for(int i=0;items->GetString(i,&text);i++){
		SDL_Rect area={167,26+i*step,368,height};
		selection->SetText(text,area,i);
	}
	((LMMTextview*)textview)->PrintSelectTitle();
}

/*! Hides the SELECT caption once an item is picked
 */
void LittleMyMaid::OnSelectClosed(){
	((LMMTextview*)textview)->HideSelectTitle();
}

const uString LittleMyMaid::NativeID(){
	return "LMMaid";
}

const uString LittleMyMaid::NativeName(){
	return "Little My Maid";
}

