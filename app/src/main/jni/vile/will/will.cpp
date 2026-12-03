/*
 * ViLE - Visual Library Engine
 * Copyright (c) 2010-2011, ViLE Team (team@vilevn.org)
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
/*
 *  IkuraDroid modification notice - 2026
 *
 *  This file is modified for IkuraDroid (su.viende.ikuradroid) - the
 *  ViLE-based Android visual novel player - and differs from the
 *  original ViLE 0.4.13 source.
 *
 *  Base: ViLE 0.4.13 by the ViLE Team <team@vilevn.org>. The Android
 *  port continues the original VILE for Android (2015-2016) and is
 *  modified for IkuraDroid by the VienDesu! Porting Team
 *  <github.com/VienDesuPorting/ikuradroid>.
 *
 *  Distributed under the same GNU GPL (version 3) as the original
 *  ViLE; this notice supplements the original copyright.
 */

#include "will.h"
#include "../res/converters/cwill.h"

EngineWill::EngineWill(int Width,int Height) : EngineVN(Width,Height){
	// Set defaults
	effect=0;
	clearOverlays = false;
	first = true;
	prev_backgroudSurface=0;
	backgroudSurface = 0;
	aniSurface =0;
	prev_aniSurface=0;

    for(int i=0;i<3;i++)
    {
        overlaySurfaces[i]=0;
        prev_overlaySurfaces[i]=0;
    }

	for(int i=0;i<3;i++){
		sprite_x[i]=0;
		sprite_y[i]=0;
	}
	sprite_positions=false;	// OP48 x/y placement: Critical Point enables it

	table_data=0;
	table_mouseindex=0;
	anim_data=0;
	sprite_anim=0;
	sprite_showing=-1;
	voice_armed=false;	// LMM lip-sync watchdog: no voice clip playing yet
	script=0;
	choicecount=0;
	ticks_value=0;
	ticks_stamp=SDL_GetTicks();
	wait_deadline=0;
	soundwait_channel=-1;
	bg_layer_enabled=true;
	transit_mask=0;
	transit_maskcount=0;
	armed_channel[0]=-1;		// no clip loaded on the sound channels yet
	armed_channel[1]=-1;
	splash_channel=-1;		// splash hold: no splash SE parked yet
	blink_slot=-1;			// menu button blink player idle
	blink_pc=0;
	blink_next_tick=0;
	blink_last_index=0xFFFFFFFF;
	blink_start=0;
	musicloop=-1;			// OP21 rep byte: loop by default
	state=WILLSTATE_NORMAL;
	script_v2=false;	// YumeMiru-era grammar; CriticalPoint enables the shorter CP blocks
	say_idword=false;	// OP42 SAY: LMM-era [u32?][name] 0x20 [text] grammar; CP overrides
	choice_params=false;	// OP02 items: leading u16 parameter exists in LMM only
	compose_background=false;	// layered WIPF backgrounds: Critical Point EV graphics only

	// Load gui interface
	int owidth=Width/3;
	display=new Widget(0,0,Width,Height);
	overlay[0]=new Widget(owidth*0,0,Width,Height);
	overlay[1]=new Widget(owidth*1,0,Width,Height);
	overlay[2]=new Widget(owidth*2,0,Width,Height);
	textview=new Textview(this);

	selection=new Selection(this);
	AddWidget(display,VL_BACKGROUND);
	AddWidget(overlay[0],VL_BACKGROUND);
	AddWidget(overlay[1],VL_BACKGROUND);
	AddWidget(overlay[2],VL_BACKGROUND);
	AddWidget(textview,VL_TEXTVIEW);
	AddWidget(selection,VL_CHOICES);

	// PC-exact variable block: the interpreter's word_698770 spans
	// 2000 words of .data (the OP03 flush memsets only 0xFA0 bytes
	// = words 0..1999, so word 0x7D0 = index 2000 lives PAST the
	// flush - LMM's "opening already watched" latch). A DVector only
	// grows on write, so without this preload a fresh launch reads
	// GetSint16(0x7D0) from unallocated heap (garbage -> the S_001
	// skip-prompt vs autoplay decision was random per launch).
	// Preallocate the whole block zeroed, exactly like the zeroed
	// .data section the PC process starts with.
	for(Uint32 i=0;i<=0x7D0;i++){
		vars.SetSint16(i,0);
	}
}

EngineWill::~EngineWill(){
	Stop();
	if(table_data){
		if(table_data->surface){
			SDL_FreeSurface(table_data->surface);
		}
		delete table_data;
	}
	if(anim_data){
		for(int i=0;anim_data->frames[i];i++){
			SDL_FreeSurface(anim_data->frames[i]);
		}
		delete anim_data;
	}
	if(sprite_anim){
		// LMM sprite ANM player is freed through StopSpriteAnimation
		StopSpriteAnimation();
	}
	if(effect){
		SDL_FreeSurface(effect);
	}
	if(transit_mask){
		for(int i=0;transit_mask[i];i++){
			SDL_FreeSurface(transit_mask[i]);
		}
		delete [] transit_mask;
	}
    if(prev_backgroudSurface){
		SDL_FreeSurface(prev_backgroudSurface);
	}

    if(backgroudSurface){
		SDL_FreeSurface(backgroudSurface);
	}

    if(aniSurface){
		SDL_FreeSurface(aniSurface);
	}

    if(prev_aniSurface){
		SDL_FreeSurface(prev_aniSurface);
	}

	// LMM sprite ANM player
	StopSpriteAnimation();


	for(int i=0;i<3;i++)
    {
        if(overlaySurfaces[i])
            SDL_FreeSurface(overlaySurfaces[i]);
        if(overlaySurfaces[i])
            SDL_FreeSurface(prev_overlaySurfaces[i]);
    }

}

/*! \brief Tells wether a script is loaded
 *  \returns True if a script is properly loaded
 */
bool EngineWill::Running(){
	return script && script->buffer;
}

/*! \brief Stops the engine and flushes any script data
 */
void EngineWill::Stop(){
	while(script){
		if(script->buffer){
			delete [] script->buffer;
		}
		SCRIPT *tmp=script->nextptr;
		delete script;
		script=tmp;
	}
}

/*! \brief Jumps to an absolute position in the current script
 *  \param Byteposition in the script
 */
bool EngineWill::Jump(unsigned int Position){
	bool retval=false;
	if(script){
		if(Position<script->length){
			script->index=Position;
			state=WILLSTATE_NORMAL;
			retval=true;
		}
	}
	return retval;
}

/*! \brief Extracts positional data from WIPF images
 *  \param Name Name of image resource
 *  \param Index Framenumber in image resource
 *  \paeam Rect Rect to be populated with position data
 *
 *  WIPF images has coordinates stored in the header, and the SDL_Surface
 *  structure cannot hold the X and Y positions. This method parses out the
 *  necessary parameters without touching the graphics.
 */
bool EngineWill::GetImagePosition(uString Name,Uint8 Index,SDL_Rect *Rect){
	bool retval;
	RWops *Object=LoadOther(Name,"wip");
	if(Object){
		Uint8 hdr[24];
		Object->Seek(0,SEEK_SET);
		Object->Read(hdr,8);
		unsigned int count=hdr[4]|(hdr[5]<<8);
		if(hdr[0]=='W' && hdr[1]=='I' && hdr[2]=='P' && hdr[3]=='F'){
			unsigned int pos=8+(Index*24);
			if(count>Index){
				Object->Seek(pos,SEEK_SET);
				if(Object->Read(hdr,24)==24){
					int w=hdr[0]|(hdr[1]<<8)|(hdr[2]<<16)|(hdr[3]<<24);
					int h=hdr[4]|(hdr[5]<<8)|(hdr[6]<<16)|(hdr[7]<<24);
					int x=hdr[8]|(hdr[9]<<8)|(hdr[10]<<16)|(hdr[11]<<24);
					int y=hdr[12]|(hdr[13]<<8)|(hdr[14]<<16)|(hdr[15]<<24);
					if(Rect){
						Rect->x=x;
						Rect->y=y;
						Rect->w=w;
						Rect->h=h;
						retval=true;
					}
				}

			}
		}
		delete Object;
	}
	return retval;
}

/*! \brief Reads a script variable
 *  \param Address Variable index (word_698770 in the PC original)
 *
 *  The scripts calculate every gameplay value through OP03 set_var;
 *  game modules read them back for engine-side presentation. LMM keeps
 *  its four affection gauges in 0x07C6..0x07CF (max caps and scores,
 *  initialised to 100 in S_001 of the Russian release).
 */
Sint16 EngineWill::GetVar(Uint16 Address){
	return vars.GetSint16(Address);
}

/*! \brief Writes a script variable (LMM latch emulation)
 */
void EngineWill::SetVar(Uint16 Address,Sint16 Value){
	vars.SetSint16(Address,Value);
}

/*! \brief Loads and parses a Will ANM file
 *  \param Name Name of animation file
 *
 *  Note that the animation infrastructure is often used for other purposes.
 *  such as menu graphics and properties.
 */
WILLANIMATION *EngineWill::LoadAnimation(uString Name){
	WILLANIMATION *retval=0;
	RWops *blob=0;
	if((blob=LoadOther(Name,"anm")) && blob->Size()){
		int size=blob->Size();
		unsigned char buffer[size];
		if(blob->Read(buffer,size)==size){
			// Guard the name extraction against unterminated data
			buffer[size-1]=0;
			retval=new WILLANIMATION();
			retval->name=(char*)buffer;
			retval->frames=EngineVN::LoadAnimation(retval->name);
			retval->masked=false;
			if(retval->frames){
				// The animation table is a fixed size structure;
				// refuse to read past the buffer if the file is short
				if(size>=80211){
					for(int i=0;i<100;i++){
						for(int j=0;j<402;j++){
							int a=9+(((i*401)+j)*2);
							retval->entries[i][j]=GETWORD(buffer+a);
						}
					}
				}
				else{
					LogError("Animation table too small: %s (%d bytes)",Name.c_str(),size);
				}
			for(int i=0;i<100;i++){
				retval->visible[i]=true;
			}
			// ANM playback state: decode the 100x804 slot grid the PC
			// loader reads (anm_load 0x40BB50). Per slot: u32 loop flag
			// then 100 interleaved (frame u32, hold_ms u32) pairs; the
			// frame column terminates at 0xFFFFFFFF. The legacy flat
			// opcode-stream reading misparsed this file format.
			// BOUNDS: the grid needs 9+804*100 bytes; short menu .ANMs
			// (device crash: menuan, 8329 bytes) used to be read to
			// slot 100 anyway and walked off the stack buffer. Read
			// only whole slots that fit, and stop each pair walk at
			// the end of the region.
			int full_slots=(size-9)/804;
			if(full_slots>100){
				full_slots=100;
			}
			for(int s=0;s<full_slots;s++){
				const unsigned char *slot=buffer+9+(804*s);
				retval->anim_loop[s]=GETDWORD(slot);
				int n=0;
				for(int k=0;k<100;k++){
					Uint32 f=GETDWORD(slot+4+(8*k));
					if(f==0xFFFFFFFF){
						break;
					}
					retval->anim_frames[s][k]=f;
					retval->anim_times[s][k]=GETDWORD(slot+8+(8*k));
					n++;
				}
				retval->anim_count[s]=n;
			}
			if(full_slots<100){
				LogVerbose("Animation slot grid truncated: %s (%d bytes, %d slots)",
						Name.c_str(),size,full_slots);
			}
			retval->active_slot=-1;
			retval->pc=0;
			retval->track_start=0;
			retval->next_tick=0;
			retval->playing=0;
			retval->last_index=0;
			}
			else{
				LogError("Failed to load animation frames: %s",buffer);
				delete retval;
				retval=0;
			}
		}
		delete blob;
	}
	return retval;
}

/*! \brief Loads a Will table
 *  \param Name Table resource
 */
WILLTABLE *EngineWill::LoadTable(uString Name){
	WILLTABLE *retval=0;
	RWops *blob=0;
	if((blob=LoadOther(Name,"tbl")) && blob->Size()){
		int size=blob->Size();
		unsigned char buffer[size];
		if(blob->Read(buffer,size)==size){
			retval=new WILLTABLE();
			retval->count=GETDWORD(buffer);
			retval->surface=LoadImage((char*)buffer+4);
//LogTest("NAME:%s IMAGE:%s COUNT:%d",Name.c_str(),buffer+4,retval->count);
			if(retval->surface){
				// CP-era tables are compact: "count" flag entries
				// follow the 13 byte header and there is no keymap.
				// Bound every read to the actual buffer - the fixed
				// 0xFF-entry loops used to overread short tables
				// (MAINMENU.TBL is 241 bytes) by about a kilobyte.
				int flagspace=(size-13)/4;
				if(flagspace>0xFE){
					flagspace=0xFE;
				}
				for(int i=0;i<flagspace;i++){
					retval->flags[i+1]=GETDWORD(buffer+4+9+(i*4));
				}
				int keymapspace=(size-(4+9+(0xFE*4)))/0x10;
				if(keymapspace>0x12){
					keymapspace=0x12;
				}
				for(int i=0;i<keymapspace;i++){
					for(int j=0;j<0x10;j++){
						int p=4+9+(0xFe*4)+(i*0x10)+j;
						retval->keymap[i][j]=GETBYTE(buffer+p);
					}
				}
				LogTest("Will table: %s (%dx%d, %d zones)",
						Name.c_str(),retval->surface->w,
						retval->surface->h,retval->count);
			}
			else{
				LogError("Failed to load table graphic: %s",buffer+4);
				delete retval;
				retval=0;
			}
		}
		delete blob;
	}
	return retval;
}

/*! \brief Loads a masked Will image (msk+wip=>alpha)
 *  \param Resource name
 */
SDL_Surface *EngineWill::LoadMaskedImage(uString Name){
	SDL_Surface *mask=LoadImage(Name,"msk");
	SDL_Surface *image=LoadImage(Name,"wip");
	if(mask && image){
		// Copy mask
		int w=EDL_MIN(mask->w,image->w);
		int h=EDL_MIN(mask->h,image->h);
		if(SDL_MUSTLOCK(mask)){
			if(SDL_LockSurface(mask)<0){
				return image;
			}
		}
		if(SDL_MUSTLOCK(image)){
			if(SDL_LockSurface(image)<0){
				return 0;
			}
		}
		for(int y=0;y<h;y++){
			for(int x=0;x<w;x++){
				Uint8 *srcp=static_cast<Uint8*>(mask->pixels)+
					(y*mask->pitch)+(x*mask->format->BytesPerPixel);
				Uint8 *dstp=static_cast<Uint8*>(image->pixels)+
					(y*image->pitch)+(x*image->format->BytesPerPixel);
				dstp[3]=srcp[0];
			}
		}
		if(SDL_MUSTLOCK(mask)){
			SDL_UnlockSurface(mask);
		}
		if(SDL_MUSTLOCK(image)){
			SDL_UnlockSurface(image);
		}
	}

	if(mask){

		SDL_FreeSurface(mask);
	}

	return image;
}

/*! \brief Loads a masked Will image (msk+wip=>alpha)
 *  \param Resource name
 */
SDL_Surface **EngineWill::LoadMaskedAnimation(uString Name){
	SDL_Surface **mask=EngineVN::LoadAnimation(Name,"msk");
	SDL_Surface **image=EngineVN::LoadAnimation(Name,"wip");
	// Masked pairs only exist for the heroines and the dialog chrome
	// (winbase0); menu/table animations such as MAINMENU's mainan carry
	// no .MSK companion and EngineVN::LoadAnimation hands back a null
	// pointer for those. The merge loop below used to dereference
	// mask[0] right away - a guaranteed SIGSEGV on the MAINMENU pass
	// through OP43. Report "no masked pair" to the caller instead and
	// let it take the legacy unmasked path.
	if(!mask || !image){
		if(mask){
			for(int i=0;mask[i];i++){
				SDL_FreeSurface(mask[i]);
			}
			delete [] mask;
		}
		if(image){
			for(int i=0;image[i];i++){
				SDL_FreeSurface(image[i]);
			}
			delete [] image;
		}
		return 0;
	}
	for(int i=0;mask[i] && image[i];i++){
		// Copy mask
		int w=EDL_MIN(mask[i]->w,image[i]->w);
		int h=EDL_MIN(mask[i]->h,image[i]->h);
		if(SDL_MUSTLOCK(mask[i])){
			if(SDL_LockSurface(mask[i])<0){
				return 0;
			}
		}
		if(SDL_MUSTLOCK(image[i])){
			if(SDL_LockSurface(image[i])<0){
				return 0;
			}
		}
		for(int y=0;y<h;y++){
			for(int x=0;x<w;x++){
				Uint8 *srcp=static_cast<Uint8*>(mask[i]->pixels)+
					(y*mask[i]->pitch)+(x*mask[i]->format->BytesPerPixel);
				Uint8 *dstp=static_cast<Uint8*>(image[i]->pixels)+
					(y*image[i]->pitch)+(x*image[i]->format->BytesPerPixel);
				dstp[3]=srcp[0];
			}
		}
		if(SDL_MUSTLOCK(mask[i])){
			SDL_UnlockSurface(mask[i]);
		}
		if(SDL_MUSTLOCK(image[i])){
			SDL_UnlockSurface(image[i]);
		}
	}
	if(mask){
		for(int i=0;mask[i];i++){
			SDL_FreeSurface(mask[i]);
		}
		delete [] mask;
	}
	return image;
}


/*! \brief Loads a Will script and pushes it on top of the stack
 *  \param Script Name of the script file
 *  \return True if script loaded
 */
bool EngineWill::LoadWillScript(uString Script){
	bool retval=false;
	RWops *blob=0;
	if((blob=LoadScript(Script,"wsc"))){
		// Extract and verify data
		LogVerbose("Loading Will script: %s",Script.c_str());
		int tlength=blob->Seek(0,SEEK_END);
		if(tlength>(int)0){
			// Replace blob
			blob->Seek(0,SEEK_SET);
			unsigned char *tbuffer=new unsigned char[tlength];
			if(blob->Read(tbuffer,tlength)>(int)0){
				// Decrypt script data
				int p=2%8;
				for(int i=0;i<tlength;i++){
					tbuffer[i]=(tbuffer[i]>>p)|(tbuffer[i]<<(8-p));
				}

				// Push script data to stack
				SCRIPT *tmp=new SCRIPT;
				tmp->name=Script;
				tmp->buffer=tbuffer;
				tmp->length=tlength;
				tmp->index=0;
				tmp->save=0;
				tmp->nextptr=script;
				script=tmp;
				retval=true;

				// Game hook (LMM latches "opening watched" here)
				OnScriptLoaded(Script);

				// Force new start
				textview->ClearText();
				state=WILLSTATE_NORMAL;
			}
		}
		delete blob;
	}
	return retval;
}

bool EngineWill::EventBackgroundMouseMove(int X,int Y){
	if(state==WILLSTATE_GUI){
		if(table_data && table_data->surface){
			SDL_Surface *s=table_data->surface;
			if(X>0 &&X<s->w && Y>0 && Y<s->h){
				Uint8 *pixels=static_cast<Uint8*>
					(s->pixels)+(Y*s->pitch)+
					(X*s->format->BytesPerPixel);
				if(pixels[0]!=table_mouseindex){
					// hover sound: the PC menu pass (MAINMENU
					// 0x150-0x166, CHARSEL 0x15B-0x166, the LMM twins
					// 0x1A1-0x1B7) restarts the armed select clip
					// when the cursor enters a NEW zone - never when
					// it leaves one (the kind==0 branch skips the
					// replay). The port's OP51 does not wake on
					// moves, so sound it engine-side; the highlight
					// blit below is the visual half of that same
					// pass
					if(pixels[0] && armed_channel[0]==0 &&
							armed_sound[0].length()){
						PlaySound(armed_sound[0],0,0);
						LogVerbose("Menu hover: %s@0",
								armed_sound[0].c_str());
					}
					// Get image position and blit it
					table_mouseindex=pixels[0];
					SDL_Rect r;
					if(GetImagePosition(anim_data->name,table_mouseindex,&r)){
						SDL_Surface *frame=anim_data->frames[table_mouseindex];
						if(frame){
							display->Blit(frame,0,&r);
						}
					}
				}
			}
		}
	}
	else{
		return EngineVN::EventBackgroundMouseMove(X,Y);
	}
	return false;
}

bool EngineWill::EventBackgroundMouseLeftDown(int X,int Y){
	bool retval=false;
	LogTest("Will GUI: left down at %d,%d (state=%d, table=%s)",
	                X,Y,(int)state,table_data?"ok":"none");
	if(state==WILLSTATE_GUI){
		if(table_data && table_data->surface){
			SDL_Surface *s=table_data->surface;
			if(X>0 &&X<s->w && Y>0 && Y<s->h){
				Uint8 *pixels=static_cast<Uint8*>
					(s->pixels)+(Y*s->pitch)+
					(X*s->format->BytesPerPixel);
				if(pixels[0]){
					// Set click vars
					vars.SetUint16(table_varclick,1);
					vars.SetUint16(table_varkind,pixels[0]);
					// no handler sound here. The PC press
					// effect is the script's own click-pass record
					// ("26 01 01 00 00" - restart the armed
					// click@ch1 and stall until it ran out), which
					// the VM executes right after this resume
					state=WILLSTATE_NORMAL;
					retval=true;
					LogTest("Will GUI click: zone %d at %d,%d",pixels[0],X,Y);
				}
				else{
					LogTest("Will GUI click: miss at %d,%d",X,Y);
				}
			}
		}
	}
	else{
		retval=EngineVN::EventBackgroundMouseLeftDown(X,Y);
	}
	return retval;
}

bool EngineWill::EventBackgroundMouseRightDown(int X,int Y){
	bool retval=false;
	if(state==WILLSTATE_GUI){
		if(table_data && table_data->surface){
			// Set click vars
			vars.SetUint16(table_varclick,-1);
			vars.SetUint16(table_varkind,0);
			state=WILLSTATE_NORMAL;
		}
	}
	else{
		retval=EngineVN::EventBackgroundMouseRightDown(X,Y);
	}
	return retval;
}

bool EngineWill::EventLoad(int Index){
	bool retval=false;
	Savegame *load=new Savegame(NativeID(),Index);
	if(load->Read()){
		// Clear existing data
		selection->SetVisible(false);
		textview->ClearText();
		OnSelectClosed();
		Stop();
		StopMusic();
		StopSound(VA_ALL);
		musicname="";

		// Recreate script stack
		Uint32 count=0;
		load->LoadUint32("size",&count);
		for(int i=count;i>0;i--){
			uString name;
			Uint32 index;
			load->LoadString(EDL_Format("name-%d",i-1),&name);
			load->LoadUint32(EDL_Format("index-%d",i-1),&index);
			LoadWillScript(name);
			script->index=index;
			script->save=index;
		}
		load->LoadVector("variables",&vars);
		load->LoadString("musicname",&musicname);
		musicloop=-1;
		load->LoadUint32("musicloop",(Uint32*)&musicloop);
		state=WILLSTATE_NORMAL;

		// Load graphics
		SDL_Surface *tmps;
		if(load->LoadSurface("screen-display",&tmps)){
			display->Blit(tmps);
			SDL_FreeSurface(tmps);
		}

		// Restart the track the saved scene was playing
		if(musicname.length()){
			PlayMusic(musicname,musicloop);
		}

		// Close dialog
		retval=true;
	}
	delete load;
	return retval;
}

bool EngineWill::EventSave(int Index){
	// Gather date string
	uString date=EDL_DateString(EDL_UnixTime());
	uString time=EDL_TimeString(EDL_UnixTime());
	uString datetime=date+uString(" ")+time;

	// Store script data
	Savegame *save=new Savegame(NativeID(),Index);
	int count=0;
	SCRIPT *tmpptr=script;
	while(tmpptr){
		int index=tmpptr->nextptr?tmpptr->index:tmpptr->save;
		save->SaveString(EDL_Format("name-%d",count),tmpptr->name);
		save->SaveUint32(EDL_Format("index-%d",count),index);
		tmpptr=tmpptr->nextptr;
		count++;
	}
	save->SaveUint32("size",count);
	save->SaveVector("variables",&vars);
	save->SaveString("savedate",datetime);
	save->SaveString("savemsg",GetSavename());
	save->SaveString("musicname",musicname);
	save->SaveUint32("musicloop",(Uint32)musicloop);

	// Store graphics
	SDL_Surface *screen=EDL_CreateSurface(NativeWidth(),NativeHeight());
	Paint(screen,VL_BACKGROUND);
	// 192x144: readers take the dimensions from the blob itself,
	// so the bump is transparent to Java UI and native dialogs.
	save->SaveSurface("screen-thumb",screen,192,144);
	save->SaveSurface("screen-display",screen);
	SDL_FreeSurface(screen);

	// Close dialogs
	save->Write();
	delete save;
	return true;
}

void EngineWill::EventSelect(int Selection){
	selection->SetVisible(false);
	OnSelectClosed();
	// Seek to the picked item's routing instruction; the regular
	// opcode handlers then perform the jump/call/goto themselves
	if(script && Selection>=0 && Selection<choicecount){
		Jump(choiceroutes[Selection]);
		return;
	}
	// Legacy fallback: name routing through the jumptable
	uString name=jumptable.GetString(Selection);
	if(name.length()){
		LoadWillScript(name);
	}
}

void EngineWill::EventGameDialog(VN_DIALOGS Dialog){
	if(Dialog==VD_TITLE){
		DestroyLayer(VL_OVERLAY);
		DestroyLayer(VL_EXTRAS);
		textview->SetVisible(false);
		selection->SetVisible(false);
		OnSelectClosed();
		// Game hook (LMM forces the 0x7D0 "opening watched"
		// latch here, before the boot chain reloads the scripts)
		OnTitleRestore();
		LoadWillScript("start");
	}
	else{
		EngineVN::EventGameDialog(Dialog);
	}
}

/*! \brief Default script-load hook (no-op; see will.h)
 */
void EngineWill::OnScriptLoaded(uString Script){
}

/*! \brief Default persistent-var hook (no-op; see will.h)
 */
void EngineWill::OnPersistentVarWrite(Uint16 Reg,Uint16 Value){
}

/*! \brief Default title-restore hook (no-op; see will.h)
 */
void EngineWill::OnTitleRestore(){
}

bool EngineWill::EventGameTick(){
	// LMM sprite ANM: advance the mouth/eye track on wall clock before
	// the state machine looks at anything else; the voice watchdog
	// (channel went quiet -> kill-at-terminator) runs alongside
	TickVoiceAnimation();
	TickSpriteAnimation();
	if(state==WILLSTATE_WAITCLICK){
		bool skip=keyok || keyctrl() || GetSkipmode();
		if(skip && textview->GetRemainingText()){
			textview->CompleteText();
			keyok=false;
		}
		else if(skip){
			StopSound(VA_VOICES);
			state=WILLSTATE_NORMAL;
			textview->ClearText();
			// the PC message pump hides the text window on
			// click-advance (dword_45FCA0=0 in the 45FC98 path;
			// Critical Point keeps the exact Maid semantics) -
			// the next OP41/OP42 shows it again. Without this the
			// chrome stayed visible through the S_002 title card
			// (user report: textbox over the CRITICAL POINT
			// заставка). LMM choices stay unaffected: OP02 hides
			// the window itself before the buttons show.
			textview->SetVisible(false);
			keyok=false;
		}
	}
	else if(state==WILLSTATE_WAITTIME){
		// Two wait sources share this state (PC): the OP0B/OP05
		// timer deadline and the OP25 sound wait. A parked channel
		// takes precedence - the PC dispatcher re-enters its idle
		// pass on dword_69AEE8[7*ch] until the clip goes quiet, and
		// only then falls back to the script stream.
		// an armed skip (dword_45FC8C on the PC) also breaks a
		// parked sound wait - the skip key handler mutes the channel
		// (sub_4212E0(3,0,0,0)) and the wait flag dies with it
		if(soundwait_channel!=-1){
			if(GetSkipmode() || keyctrl()){
				StopSound(soundwait_channel);
				soundwait_channel=-1;
				state=WILLSTATE_NORMAL;
			}
			else if(!IsSoundPlaying(soundwait_channel)){
				soundwait_channel=-1;
				state=WILLSTATE_NORMAL;
			}
		}
		// OP05 timer wait: block until the OP0B deadline passes,
		// then drop the timer so the next OP0C poll reads expired
		else if(SDL_TICKS_PASSED(SDL_GetTicks(),wait_deadline)){
			ticks_value=0;
			state=WILLSTATE_NORMAL;
		}
	}

	// menu button blink (OP45 fire byte): walk the slot program
	// on wall clock exactly like the sprite player - at most one
	// step per tick, cumulative hold times - and recompose the
	// button frame each time the step changes. A non-looping
	// program releases the VM wait when it runs out; a looping one
	// only stops when the zone branch's OP4F retires the menu.
	if(blink_slot!=-1 && anim_data){
		Uint32 now=SDL_GetTicks();
		int slot=blink_slot;
		int count=anim_data->anim_count[slot];
		if(SDL_TICKS_PASSED(now,blink_next_tick)){
			blink_pc++;
			if(blink_pc>=count){
				if(anim_data->anim_loop[slot]){
					// Looping program: restart the walk (the PC
					// ticker rewinds the clock at the terminator)
					blink_pc=0;
					blink_start=now;
					blink_next_tick=now+anim_data->anim_times[slot][0];
				}
				else{
					// One-shot program finished: the pressed-frame
					// flash is done, release the VM (PC v11 drop)
					LogVerbose("Menu blink: slot %d finished",slot);
					blink_slot=-1;
					if(state==WILLSTATE_WAITTIME && soundwait_channel==-1){
						state=WILLSTATE_NORMAL;
					}
				}
			}
			else{
				blink_next_tick=now+anim_data->anim_times[slot][blink_pc];
			}
		}
		if(blink_slot!=-1){
			Uint32 frame=anim_data->anim_frames[slot][blink_pc];
			if(frame!=blink_last_index && frame!=0xFFFFFFFF &&
					frame<100 && anim_data->frames[frame]){
				SDL_Rect r;
				if(GetImagePosition(anim_data->name,(Uint8)frame,&r)){
					display->Blit(anim_data->frames[frame],0,&r);
				}
				blink_last_index=frame;
			}
		}
	}
	return !(state==WILLSTATE_NORMAL && !textview->GetRemainingText());
}


bool EngineWill::EventGameProcess(){
	bool retval=true;
	if(script && script->buffer && script->index<script->length){
		Uint8 opcode=GETBYTE(script->buffer+script->index);
		script->index++;
//LogTest("PROCESS: 0x%02X",opcode);
#ifdef IKURADROID_AUTODRIVE
		// TEMPORARY test hook: follow the executed opcodes while
		// tracing a headless run (IKURADROID_TRACE keeps the flood
		// opt-in; without it this costs one getenv per opcode).
		if(getenv("IKURADROID_TRACE")){
			LogTest("TRACE OP %02X idx=%08X",opcode,script->index);
		}
#endif
		// Flow opcodes
		if(opcode==0x01)			retval=OP01();
		else if(opcode==0x02)		retval=OP02();
		else if(opcode==0x03)		retval=OP03();
		else if(opcode==0x04)		retval=OP04();
		else if(opcode==0x06)		retval=OP06();
		else if(opcode==0x07)		retval=OP07();
		else if(opcode==0x09)		retval=OP09();
		else if(opcode==0x0A)		retval=OP0A();
		else if(opcode==0xFF)		retval=OPFF();

		// Audio opcodes
		else if(opcode==0x21)		retval=OP21();
		else if(opcode==0x22)		retval=OP22();
		else if(opcode==0x23)		retval=OP23();
		else if(opcode==0x25)		retval=OP25();
		else if(opcode==0x26)		retval=OP26();
		else if(opcode==0x27 && script_v2)	retval=OP27();
		else if(opcode==0x28)		retval=script_v2?OP28():OPXX(3);
		else if(opcode==0x52)		retval=OP52();

		// Display codes
		else if(opcode==0x46)		retval=OP46();
		else if(opcode==0x47)		retval=OP47();
		else if(opcode==0x48)		retval=OP48();
		else if(opcode==0x49)		retval=OP49();
		else if(opcode==0x64)		retval=OP64();
		else if(opcode==0x68)		retval=OP68();
		else if(opcode==0x73)		retval=OP73();
		else if(opcode==0x74)		retval=OP74();
		else if(opcode==0xB8)		retval=OPB8();

		// Other
		else if(opcode==0x05)		retval=OP05();
		else if(opcode==0x08)		retval=OP08();
		else if(opcode==0x0B)		retval=OP0B();
		else if(opcode==0x0C)		retval=OP0C();
		else if(opcode==0x41)		retval=OP41();
		else if(opcode==0x42)		retval=OP42();
		else if(opcode==0x43)		retval=OP43();
		else if(opcode==0x45)		retval=OP45();
		else if(opcode==0x4A)		retval=OP4A();
		else if(opcode==0x4B)		retval=OP4B();
		else if(opcode==0x4C)		retval=OP4C();
		else if(opcode==0x4D)		retval=OP4D();
		else if(opcode==0x4F)		retval=OP4F();
		else if(opcode==0x50)		retval=OP50();
		else if(opcode==0x51)		retval=OP51();
		else if(opcode==0x54)		retval=OP54();
		else if(opcode==0xB6)		retval=OPB6();
		else if(opcode==0x61)		retval=OP61();
		else if(opcode==0x82)		retval=OP82();
		else if(opcode==0x83)		retval=OP83();
		else if(opcode==0x84)		retval=OP84();
		else if(opcode==0x8B)		retval=OP8B();
		else if(opcode==0xE2)		retval=OPE2();
        ///
        else if(opcode==0x70)		retval=OP70();
		// Trap unknown codes
		else if(opcode==0x29)		retval=OP29();
		else if(opcode==0x30)		retval=OPXX(4);
		else if(opcode==0x4E)		retval=OPXX(4);
		else if(opcode==0x55)		retval=OP55();
		else if(opcode==0x62)		retval=OPXX(1);
		else if(opcode==0x76)		retval=OPXX(9);
		else if(opcode==0x85)		retval=OPXX(2);
		else if(opcode==0x86)		retval=OPXX(2);
		else if(opcode==0x88)		retval=OPXX(3);
		else if(opcode==0x89)		retval=OPXX(1);
		else if(opcode==0x8A)		retval=OPXX(script_v2?2:1);
		else if(opcode==0x8C)		retval=OPXX(3);
		else if(opcode==0x16 && script_v2)	retval=OPXX(4);
		else if(opcode==0x9E && script_v2)	retval=OPXX(4);
		else if((opcode==0x0D||opcode==0x11||opcode==0x12)&&script_v2)
						retval=OPXXName(1);
		else if(opcode==0x8E)		retval=OPXX(1);
		else if(opcode==0xBC)		retval=OPXX(4);
		else if(opcode==0xBD)		retval=OPXX(2);
		else if(opcode==0xBE)		retval=OPXX(1);
		else if(opcode==0xE5)		retval=OPXX(1);
		else{
			LogError("Invalid opcode: 0x%02X (script %s @ 0x%X)",
					opcode,script->name.c_str(),script->index);
		}
	}
	return retval;
}

/*! Conditional if
 */
bool EngineWill::OP01(){
	// Parse input data
	Uint8 operation=GETBYTE(script->buffer+script->index+0);
	Uint16 leftreg=GETWORD(script->buffer+script->index+1);
	Uint16 rightreg=GETWORD(script->buffer+script->index+3);
	Uint32 pos=GETDWORD(script->buffer+script->index+5);
	script->index+=10;

	// Parse values and operator
	Uint8 op=operation&0x0F;
	Sint16 leftval=vars.GetSint16(leftreg);
	Sint16 rightval=rightreg;
	if(operation>>4){
		rightval=vars.GetSint16(rightreg);
	}

	// Jump if test fails
	bool test=false;
	switch(op){
		case 1:		test=!(leftval>=rightval);					break;
		case 2:		test=!(leftval<=rightval);					break;
		case 3:		test=!(leftval==rightval);					break;
		case 4:		test=!(leftval!=rightval);					break;
		case 5:		test=!(leftval>rightval);					break;
		case 6:		test=!(leftval<rightval);					break;
		default:	LogError("Unknown IF operator: %d",op);		break;
	}
	if(test){
		Jump(script->index+pos);
	}
	return false;
}

/*! \brief Show selection
 *
 *  Choice grammar of the Russian releases (byte-verified):
 *   v1 (Critical Point): 02 | u16 n | { text\0 route }*
 *   v2 (Little My Maid): 02 | u16 n | { u16 param text\0 route }*
 *  The route is a flow instruction (07 jump / 09 call with a cstring
 *  scene name, 06 goto with a dword offset, 0A return). It is left in
 *  the stream untouched: when the player picks an item, EventSelect
 *  seeks to the route and the regular opcode handlers execute it.
 */
bool EngineWill::OP02(){
	script->save=script->index-1;
	Uint16 n=GETWORD(script->buffer+script->index);
	script->index+=2;

	// Parse the choice block (bounds checked against broken scripts)
	jumptable.Clear();
	choicecount=0;
	Stringlist items;
	for(int i=0;i<n && script->index<script->length;i++){
		if(choice_params){
			// LMM items carry a leading u16 parameter; the
			// CP grammar goes straight to the caption
			script->index+=2;
		}

		// Extract the caption
		aString text;
		while(script->index<script->length && script->buffer[script->index]){
			text+=script->buffer[script->index++];
		}
		script->index++;

		// Empty-caption stubs pad zeros before the routing instruction
		int pad=0;
		while(script->index<script->length &&
				script->buffer[script->index]==0 && pad<4){
			script->index++;
			pad++;
		}

		// Measure the trailing routing instruction
		if(script->index>=script->length){
			LogError("OP02: truncated choice block");
			break;
		}
		Uint8 op=script->buffer[script->index];
		int opsize=0;
		switch(op){
			case 0x07:		// Jump scene: cstring operand
			case 0x09:		// Call script: cstring operand
				opsize=1;
				while(script->index+opsize<script->length &&
						script->buffer[script->index+opsize]){
					opsize++;
				}
				opsize++;
				break;
			case 0x06:		// Goto offset: dword operand + zero pad
				opsize=6;
				break;
			case 0x0A:		// Return: word operand
				opsize=2;
				break;
			default:
				LogError("OP02: unknown choice route 0x%02X",op);
				break;
		}
		if(!opsize || script->index+opsize>script->length){
			LogError("OP02: truncated choice route");
			break;
		}

		// Register the item and its route; display captions get
		// trimmed since the scripts pad them with alignment spaces
		while(text.length() && text[0]==' '){
			text.erase(0,1);
		}
		while(text.length() && text[text.length()-1]==' '){
			text.erase(text.length()-1,1);
		}
		if(choicecount<WILL_MAX_CHOICES){
			choiceroutes[choicecount++]=script->index;
			items.AddString(text);
		}
		script->index+=opsize;
	}

	// Auto-routing stubs carry empty captions (byte-verified pattern);
	// the original engine falls through their route without showing UI
	bool visible=false;
	for(int i=0;i<choicecount;i++){
		if(items.GetString(i).length()){
			visible=true;
			break;
		}
	}
	if(!visible){
		Jump(choiceroutes[0]);
		return true;
	}

	// Populate the selection widget
	selection->Clear();
	if(choicecount){
		// The prompt text ("Хотите пропустить открытие?") is an OP41
		// record right before the choice block. On the PC the click that
		// leaves the message clears the text layer (frame_fn skips the
		// glyph pass once dword_45FC98 drops) while the dialog window
		// itself stays: opcode_dispatch case 0x02 never touches the
		// window state and the LMM choice rows + SELECT caption are
		// printed straight onto the translucent window (PC reference
		// screenshot, LayoutTextSelection). So only the text goes - the
		// window keeps its chrome, whatever route led into the choice.
		// (Hiding the whole textview here, as an earlier fix did, left
		// story choices floating on the bare scene without the window.)
		textview->ClearText();
		textview->SetVisible(true);
		SDL_Surface *normal=LoadMaskedImage("selwnd0");
		SDL_Surface *hover=LoadMaskedImage("selwnd1");
		if(normal && hover){
			// Graphical buttons (releases that ship selwnd graphics)
			int space=10;
			int w=normal->w;
			int h=normal->h;
			int x=(NativeWidth()-w)/2;
			int y=(NativeHeight()-(h*choicecount+space*choicecount))/2;
			for(int i=0;i<choicecount;i++){
				uString text=items.GetString(i);
				SDL_Rect r={x,y,w,h};
				SDL_Surface *s=EDL_CreateSurface(w,h);
				SDL_Surface *u=EDL_CreateSurface(w,h);
				EDL_BlitSurface(hover,0,s,0);
				EDL_BlitSurface(normal,0,u,0);
				EDL_BlendText(text,0xFFFFFFFF,s,0);
				EDL_BlendText(text,0xFFFFFFFF,u,0);
				selection->SetSurface(s,u,r,i);
				SDL_FreeSurface(s);
				SDL_FreeSurface(u);
				y+=(h+space);
			}
		}
	else{
		// Text menu fallback: the RU CP/LMM releases ship no
		// selwnd graphics; the game module restyles its menu
		// through LayoutTextSelection()
		LayoutTextSelection(&items);
	}
		if(normal){
			SDL_FreeSurface(normal);
		}
		if(hover){
			SDL_FreeSurface(hover);
		}
		selection->SetVisible(true);
		state=WILLSTATE_CHOICE;
		return true;
	}

	// Nothing parsed - keep the engine alive and log loudly
	LogError("OP02: no choices parsed at 0x%X",script->save);
	return false;
}

/*! Default text fallback layout: centered translucent strips
 */
void EngineWill::LayoutTextSelection(Stringlist *items){
	// The dialog widget must own an onscreen rectangle or touches
	// never reach the items: EngineBase::GetWidgetAt() hit-tests the
	// dialog itself (Widget::TestMouse) before the embedded buttons
	int w=NativeWidth()/3;
	int h=NativeHeight()/3;
	selection->Move((NativeWidth()-w)/2,(NativeHeight()-h)/2);
	selection->Resize(w,h);
	selection->SetFontSize(NativeHeight()/24);
	selection->SetAlignment(HA_CENTER,VA_CENTER);
	selection->SetColors(0x303030B0,0xFFFFFFFF,0x00000060,0xFFFFFFFF);
	selection->SetText(items);
}

/*! Choice UI dismissed hook (no-op by default)
 */
void EngineWill::OnSelectClosed(){
}

/*! Calculations
 */
bool EngineWill::OP03(){
	// Parse input data
	Uint8 op=GETBYTE(script->buffer+script->index+0);
	Uint16 leftreg=GETWORD(script->buffer+script->index+1);
	Uint8 flag=GETBYTE(script->buffer+script->index+3);
	Uint16 rightreg=GETWORD(script->buffer+script->index+4);
	script->index+=7;

	// Parse values and operator
	Sint16 leftval=vars.GetSint16(leftreg);
	Sint16 rightval=rightreg;
	if(flag){
		rightval=vars.GetSint16(rightreg);
	}
	if(op){
		// Calculate result
		int result=0;
		switch(op){
			case 1:		result=rightval;							break;
			case 2:		result=leftval+rightval;					break;
			case 3:		result=leftval-rightval;					break;
			case 4:		result=vars.GetSint16(rightval);			break;
			case 5:		result=leftval%rightval;					break;
			case 6:		result=rand()%rightval;						break;
			default:	LogError("Unknown CALC operator: %d",op);	break;
		}
		vars.SetSint16(leftreg,result);
		// Game hook (LMM mirrors the 0x7D0 "opening watched"
		// latch to its engine-side flag + raw file)
		OnPersistentVarWrite(leftreg,result);
	}
	else{
		// Flush temporary flags
		for(int i=0;i<1000;i++){
			vars.SetSint16(i,0);
		}
	}
	return false;
}

/*! \brief Stall until the pending transit completes (OP04)
 *
 *  PC (opcode_dispatch case 4, byte-verified on MAINMENU 0x1a0):
 *  a 1-byte record - the opcode alone. The PC handler never
 *  advances dword_45F94C: it returns "busy" and re-enters the same
 *  opcode every frame until the menu zone click handler rewrites
 *  the pointer (vm_op_table case 3, Block+offset from the zone
 *  table). With no zone table pending, the record posts WM_CLOSE.
 *
 *  MAINMENU's boot IF fail-jump lands at 0x1a1 - the byte right
 *  AFTER the 04 - which is the poll loop's IF opcode; the
 *  byte-walk only stays in sync through MAINMENU (92 records) with
 *  the stall as a single byte. The port's zone routing rides the
 *  OP51 clickvars and never reaches this record, so consume
 *  nothing and continue.
 */
/*! \brief Quit the game once the transition is over (OP04)
 *
 *  PC ground truth (Maid.exe opcode_dispatch case 4, IDA pseudocode):
 *  the record stays pending while a transition is in flight and, once
 *  it is over, posts WM_CLOSE - the game's own quit. It is the exit
 *  branch closer: "47 00 00, 4A 1A 00, 04 01" = detach the background,
 *  fade 1040mS, quit after the fade. The new-game branch carries no
 *  OP04 at all (its own transit runs straight into 89/22/07), and the
 *  records packed after this one are dead code the original never
 *  reaches. The port runs SetTransit synchronously to its end, so the
 *  transit is already over by the time this record executes: go
 *  straight for the shutdown, the same dialog the ikura ED opcode
 *  funnels into (Android: straight quit, hosts: the StdHalt confirm).
 *
 *  The historic stub consumed nothing and quit nowhere, so the exit
 *  button faded the screen and then walked the operand bytes as code
 *  back into the menu setup - the menu re-armed instead of leaving.
 *  The original never runs another record after this one (WM_CLOSE
 *  kills the process), so the script is ended here: the bytes packed
 *  behind the record are dead code the dispatcher must not walk while
 *  the shutdown is in flight. Hosts keep the StdHalt confirm; its
 *  cancel leaves the ended script idle - the desktop stand is a
 *  development tool, the device skips the dialog entirely.
 */
bool EngineWill::OP04(){
	script->index=script->length;
	EventGameDialog(VD_SHUTDOWN);
	return true;
}

/*! \brief Wait for the OP0B timer (OP05)
 *
 *  PC (opcode_dispatch case 5, byte-verified on BRAND 0x18):
 *  a 2-byte TOTAL record "05 [u8 pad]" - 1 operand byte after the
 *  opcode. When a timer is armed (dword_658140/658144, set by OP0B)
 *  the VM blocks on this record until the deadline passes; without
 *  an armed timer it falls straight through (LABEL_345). Scripts
 *  always pair it: "0b [ticks*100ms]" + "05 00".
 *
 *  The first port consumed 2 operand bytes (3 total). In BRAND that
 *  swallowed the NEXT record's opcode: "0b 0a 00" (arm) + "05 00"
 *  (wait) walked as arm(4B)->phantom opcode 00->wait(3B), so the
 *  800ms/500ms pauses never executed and the splash flashed through
 *  in ~2 seconds while its music played to the end (user report:
 *  "the splash ends early but the music keeps going"). The same
 *  collapse hit every S_001 opening beat.
 */
bool EngineWill::OP05(){
	script->index+=1;
	if(ticks_value){
		wait_deadline=ticks_stamp+ticks_value;
		state=WILLSTATE_WAITTIME;
		return true;
	}
	return false;
}

/*! Unconditional jump (Absolute)
 */
bool EngineWill::OP06(){
	Uint32 pos=GETDWORD(script->buffer+script->index+0);
	script->index+=5;
	Jump(pos);
	return false;
}

/*! \brief Arm the OP0C/OP05 timer (OP0B)
 *
 *  PC (opcode_dispatch case 0x0B, byte-verified on BRAND 0x15):
 *  a 3-byte TOTAL record "0b [u8 ticks][u8 pad]" - the dispatcher
 *  already consumed the opcode, so 2 operand bytes remain
 *  (script_v2; the YumeMiru-era grammar carries none).
 *  dword_658140=1, deadline = timeGetTime() + 100*ticks. OP05
 *  then blocks on it and OP0C reads the result into a script
 *  variable. BRAND arms 10 ticks (1000ms) after the ring, 8/5/5
 *  (800/500/500ms) between the splash beats; S_001's opening arms
 *  7/10 ticks per beat; MAINMENU arms nothing (its bare OP05s
 *  fall through harmlessly).
 *
 *  The first port consumed 3 operand bytes (4 total) - one too many,
 *  which ate the FOLLOWING OP05's opcode byte. The wait then never
 *  ran (its pad surfaced as an unknown opcode) and every armed
 *  pause collapsed to zero (user report: "splash ends early").
 */
bool EngineWill::OP0B(){
	// v2 (CP/LMM): [u8 ticks][u8 pad]; YumeMiru-era: [u16 ticks].
	// Both advance exactly 2 operand bytes after the opcode.
	Uint8 ticks=GETBYTE(script->buffer+script->index+0);
	script->index+=2;
	ticks_value=ticks*100;
	ticks_stamp=SDL_GetTicks();
	return false;
}

/*! Check the timer
 */
bool EngineWill::OP0C(){
	Uint16 flag=GETWORD(script->buffer+script->index+0);
	script->index+=3;

	// Check timer ticks
	if(ticks_value){
		Uint32 now=SDL_GetTicks();
		Uint32 ticked=now-ticks_stamp;
		ticks_stamp=now;
		if(ticks_value>ticked){
			ticks_value-=ticked;
		}
		else{
			ticks_value=0;
		}
	}
	vars.SetSint16(flag,ticks_value==0);
LogTest("OP0C:TIMER:%d=%d",flag,ticks_value);
	return false;
}

/*! Load new script
 */
bool EngineWill::OP07(){
	aString text;
	while(script->buffer[script->index]){
		text+=script->buffer[script->index++];
	}
	script->index++;
	Stop();
	LogVerbose("Loading script: %s",text.c_str());
	LoadWillScript(text);
	return false;
}

/*! Set text size (big/small)
 */
bool EngineWill::OP08(){
	Uint16 size=GETWORD(script->buffer+script->index+0);
	script->index+=2;
LogTest("OP08:Size=%d",size);
	return false;
}

/*! Call script
 */
bool EngineWill::OP09(){
	aString text;
	while(script->buffer[script->index]){
		text+=script->buffer[script->index++];
	}
	script->index++;
	LogVerbose("Calling script: %s",text.c_str());
	LoadWillScript(text);
	return false;
}

/*! Return from a called script
 */
bool EngineWill::OP0A(){
	LogVerbose("Returning");
	//Uint8 param=GETBYTE(script->buffer+script->index+0);
	// splash hold: BRAND's scripted beats (8.5s) end before the
	// splash jingle (SE_106, 10.4s) does. The PC original holds the
	// splash until the music runs to the end and only then lets the
	// boot chain proceed into MAINMENU (user-verified reference:
	// the menu never cuts the jingle). Park the VM on the splash
	// channel here - the record re-enters every idle pass until the
	// clip goes quiet, then the pop happens. The splash channel was
	// remembered by the BRAND OP25 that started the clip.
	if(splash_channel!=-1 && script && script->name=="BRAND"){
		if(IsSoundPlaying(splash_channel)){
			// Park the VM on the clip. REWIND the index onto this
			// opcode: the dispatcher already consumed the 0x0A byte,
			// and the record is 2 bytes ("0a 00") - without the rewind
			// the post-wait resume would read the 0x00 OPERAND as an
			// opcode ("Invalid opcode: 0x00"), run off the end of
			// BRAND and idle forever. Re-entry lands here again and
			// the second pass pops the script.
			script->index--;
			soundwait_channel=splash_channel;
			state=WILLSTATE_WAITTIME;
			LogTest("OP0A: splash hold: channel %d still playing",
					splash_channel);
			return true;
		}
		// Jingle over: retire the hold and fall through to the pop
		LogVerbose("Splash jingle finished; leaving BRAND");
		splash_channel=-1;
		soundwait_channel=-1;
	}
	if(script->buffer){
		delete [] script->buffer;
	}
	SCRIPT *tmp=script->nextptr;
	delete script;
	script=tmp;
	return false;
}

/*! \brief Play music (OP21)
 *
 *  PC (opcode_dispatch case 0x21 + the stream ticker
 *  0x41F230): the record is "21 <u8 rep> <name\\0>" (v2; the v1
 *  grammar pads a u16 fadein after the rep byte). The rep byte is
 *  the LOOP flag of the DirectSound streamer - sub_420340 stores it
 *  in dword_73A788 and the fill ticker only rewinds the stream to
 *  its PCM start at EOF when the flag is set; rep=0 plays the clip
 *  ONCE and lets the buffer run into silence. LMM's credits theme
 *  is "21 00 BGM_001" (one-shot, 13.73s inside S_001's 14s TIMER
 *  140 pause), every menu/scene track (MAINMENU/S_002 BGM_002,
 *  S_006 BGM_004, the BGMMODE gallery) carries rep=1. The port
 *  hardwired looping, so the credits theme restarted and the repeat
 *  got cut mid-way by S_002's own OP21 (user report: the music at
 *  the end of the opening repeats, then the repeat breaks off).
 *  The PC also no-ops the whole record while the requested track is
 *  the one already playing (the _stricmp(byte_46050C, name) gate):
 *  a re-request continues seamlessly instead of restarting. OP22
 *  clears musicname, so the bookkeeping matches the PC's
 *  dword_460508 playing flag; a failed play leaves musicname empty
 *  so a retry is possible (PC: 460508=0 after a failed open).
 */
bool EngineWill::OP21(){
	Uint8 repeats=GETBYTE(script->buffer+script->index+0);
	script->index+=script_v2?1:3;
	aString text;
	while(script->buffer[script->index]){
		text+=script->buffer[script->index++];
	}
	script->index++;
	if(musicname==text){
		// Same track already current - the PC keeps it running
		return false;
	}
	// rep!=0 loops forever (the PC rewinds at EOF); rep=0 plays once
	musicloop=(repeats!=0)?-1:0;
	if(PlayMusic(text,musicloop)){
		musicname=text;
	}
	return false;
}

/*! Stop musac
 */
bool EngineWill::OP22(){
	//Uint16 fadeout=GETWORD(script->buffer+script->index+1);
	script->index+=script_v2?1:4;
	musicname="";
	StopMusic();
	return false;
}

/*! Play voice
 *
 *  PC ground truth (verified against the full RU script corpus): the
 *  voice record carries a (layer,slot) track address - always (1,1) in
 *  LMM - and the engine restarts THAT track's clock. Slot 1 is empty
 *  in every LMM .ANM (count=0), so the restarted track returns -1 from
 *  the evaluator on its first tick and dies instantly: the voice-side
 *  restart has NO visual effect on the PC original. The mouth track
 *  (started by OP45 on slot 0) free-runs for the whole scene - its
 *  2700ms closed hold just reads as "not talking" between flutters.
 *  The earlier port-side RestartMouthTrack() call here reset the mouth
 *  phase on every line, which made the cycle look hyperactive and never
 *  settle - removed to match the PC exactly.
 */
/*! Play voice
 *
 *  PC ground truth (dispatcher case 0x23, IDA pseudocode): the voice
 *  record is "23 <flags u8> <layer i16> <slot i16> <name\\0>" (CP-era
 *  layout: 5 bytes of operands before the name). The operands address
 *  the .ANM slot of the char_data sprite on that layer:
 *    (layer,slot)!=(-1,*)  ->  activate the track fresh (active=1,
 *                              kill=0, clock=now) and remember it as
 *                              THE voice track (45F950/45F954/45F95C)
 *  The voice file plays on the dedicated VOICE.ARC channel; when that
 *  channel goes quiet, the dispatcher watchdog kills the remembered
 *  track at its next terminator pass.
 *
 *  Corpus census (dump_voice_ops, 1891 RU scripts): VOICE operands are
 *  always (1,1) x2034, (2,1) x158 (second heroine), (-1,x) x33 (arm
 *  nothing), all with flags=0 (literal). Slot 1 semantics per outfit:
 *  MARI_B/D + AYA_B/D eye-blink programs (frames 4-6), MAYU_A/D the
 *  ONLY mouth program (frames 1-3, slot 0 empty) - the real lip-sync:
 *  Mayu's mouth moves ONLY while her voice clip plays.
 *
 *  The old port funnelled the clip to the channel named by the FIRST
 *  operand byte - the flags byte, always 0 (VA_SYSTEM), so the
 *  voice-stop path never addressed the channel the clip played on.
 */
bool EngineWill::OP23(){
	// CP-era record: [flags u8][layer i16][slot i16] then the name
	Uint8 flags=GETBYTE(script->buffer+script->index+0);
	Sint16 layer=(Sint16)GETWORD(script->buffer+script->index+1);
	Sint16 slot=(Sint16)GETWORD(script->buffer+script->index+3);
	script->index+=script_v2?5:7;
	aString text;
	while(script->buffer[script->index]){
		text+=script->buffer[script->index++];
	}
	script->index++;
	// Play the clip on the dedicated voice channel. PC ground truth:
	// the audio side goes through the VOICE.ARC player (channel 3
	// probe sub_41F1C0); the port funnels every OP23 clip through
	// VA_VOICES so the watchdog can watch exactly this channel
	if(PlayVoice(text,VA_VOICES)){
		// Remember "a voice clip is playing" only when audio really
		// started (PC 45F958=1 after a successful VOICE.ARC open) so
		// silent runs (no Voice.arc mounted) never freeze mid-gesture
		voice_armed=true;
		// Arm the voice-side ANM track unless the record says "none"
		if(layer!=-1){
			StartVoiceAnimation(layer,slot);
		}
	}
	else{
		// No audio: nothing can end, so the watchdog must not fire.
		// PC parity: a failed VOICE.ARC lookup plays through the
		// fallback path and never sets the voice flags
		voice_armed=false;
	}
	return false;
}

/*! Play sound
 */
bool EngineWill::OP25(){
	Uint8 channel=GETBYTE(script->buffer+script->index+0);
	Uint8 gate=GETBYTE(script->buffer+script->index+1);
	Uint8 wait=GETBYTE(script->buffer+script->index+2);
	Uint8 fadedir=GETBYTE(script->buffer+script->index+3);
	script->index+=script_v2?4:8;
	aString text;
	while(script->buffer[script->index]){
		text+=script->buffer[script->index++];
	}
	script->index++;
	// PC ground truth (Critical.exe case 0x25 @0x404bf7): the record
	// hard-stops the channel, stores the clip name and the "loaded"
	// flag, then loads the buffer. During an active skip
	// (dword_45FC8C: the skip key/click message; dword_45FC90: a
	// lip-sync voice track is live) a GATED record (gate=1) never
	// even loads - the whole record is a no-op while skipping, so
	// the VM does not stall on the wait byte either. An ungated
	// record (gate=0) still loads (silently - see below).
	bool skipactive=GetSkipmode() || keyctrl();
	if(skipactive && gate){
		return false;
	}
	// PC ground truth (Critical.exe case 0x25 @0x404d42): a cleared
	// gate byte means LOAD ONLY - the buffer takes the channel but
	// the record never sounds; the clip waits for an OP26 restart
	// (the menu select/click pairs of both games, BRAND's splash
	// jingle). Remember it as the channel's load: OP26 and the
	// menu hover handler restart it by name, OP28 releases it.
	if(!gate){
		StopSound(channel);
		int slot=(channel==0)?0:1;
		armed_sound[slot]=text;
		armed_channel[slot]=channel;
		// splash hold: BRAND's OP25 arms the jingle here and
		// its own "26 00 00 00 00" starts it - remember the channel
		// so the OP0A return can hold the VM until the clip ran out
		if(splash_channel==-1 && script && script->name=="BRAND"){
			splash_channel=channel;
			LogVerbose("Splash SE parked on channel %d",channel);
		}
		LogVerbose("OP25: load only, %s@%d armed",text.c_str(),channel);
		return false;
	}
	// Play the clip. PC ground truth (Critical.exe case 0x25 @
	// 0x404cf8 + the channel worker sub_419270): the 4th operand
	// byte is the LOOP flag, not a fade direction - the worker maps
	// it onto IDirectSoundBuffer::Play(0,0,1) = DSBPLAY_LOOPING
	// when the byte is non-zero (the ramp sign fed to the worker is
	// -1 exactly for looped clips), and plain Play(0,0,0) otherwise.
	// CP S_001 0x72 "25 00 01 00 01 SE_03" is the looping engine/
	// alarm bed under the whole dogfight; the OP27/OP28 records at
	// 0x376/0x379 stop it when the scene ends. The historic port
	// read the byte as "fade-out direction" and muted the channel
	// to zero right after the start - the clip played silent
	// (user report: the SFX on "Сильно задело?" is gone).
	int loops=(gate&&fadedir)?-1:0;
	if(PlaySound(text,channel,loops)){
		// The clip is the channel's load now - a later OP26
		// restarts it (the PC active flag is set for every load,
		// played or not)
		int slot=(channel==0)?0:1;
		armed_sound[slot]=text;
		armed_channel[slot]=channel;
		if(wait){
			// PC stalls the VM on dword_69AEE8[7*ch]: the dispatcher
			// re-enters every idle pass until the clip goes quiet.
			// Park in a wait state and poll the channel from
			// EventGameTick
			soundwait_channel=channel;
			state=WILLSTATE_WAITTIME;
			return true;
		}
	}
	return false;
}

/*! \brief Restart a loaded sound channel (OP26)
 *
 *  PC ground truth (Critical.exe case 0x26 @0x404ded): the record
 *  only acts on a channel carrying a load (the active flag - set
 *  by every OP25, including the load-only gate=0 records); it
 *  stores the wait byte as the channel's wait flag and restarts
 *  the loaded clip through the channel worker (direction byte ?
 *  -1 : +1 -> Play(0,0,0), a restart from position 0). An unloaded
 *  channel skips the record entirely - no flags, no worker call.
 *
 *  This is the menu sound engine of both games: the boot OP25
 *  pairs arm select@ch0/click@ch1 silently, and the zone loop's
 *  own OP26 records sound them - "26 01 01 00 00" restarts
 *  click@ch1 on a button press (the wait byte stalls the VM until
 *  the clip ran out), "26 00 00 00 00" restarts select@ch0 on a
 *  hover. BRAND opens with OP25(SE_106.WAV on ch 0, gate=0)
 *  followed by "26 00 00 00 00" - the splash jingle is started by
 *  exactly this restart. The historic port ran StopSound here and
 *  killed the splash music; the later volume-ramp reading
 *  merely set the volume, which worked only because the
 *  (wrong) OP25 played the clips at load.
 *
 *  Port: the mixer has no "loaded but idle" state, so the load is
 *  the remembered clip name and the restart plays it by name -
 *  PlaySound halts the channel first, which is the restart. The
 *  wait byte parks the VM until the clip goes quiet (the OP25
 *  wait model).
 */
bool EngineWill::OP26(){
	Uint8 channel=GETBYTE(script->buffer+script->index+0);
	Uint8 waitflag=GETBYTE(script->buffer+script->index+1);
	Uint8 direction=GETBYTE(script->buffer+script->index+2);
	script->index+=script_v2?4:2;

	int slot=(channel==0)?0:1;
	if(armed_channel[slot]!=channel || !armed_sound[slot].length()){
		// PC: no load on the channel - the CG-mode loops hit this,
		// their tables come without any OP25 arming
		return false;
	}
	if(!direction){
		// Restart the loaded clip from the top of its channel
		if(PlaySound(armed_sound[slot],channel,0)){
			LogVerbose("OP26: restart %s@%d (wait=%d)",
					armed_sound[slot].c_str(),channel,waitflag);
			if(waitflag){
				soundwait_channel=channel;
				state=WILLSTATE_WAITTIME;
				return true;
			}
		}
	}
	else{
		// No corpus record of either game carries this; kept at the
		// historic fade-down reading
		SetVolumeSound(channel,0);
		StopSound(channel);
		if(waitflag){
			return true;
		}
	}
	return false;
}

/*! \brief Park a sound channel (OP27)
 *
 *  PC ground truth (Critical.exe case 0x27 @0x404ea2, Maid.exe
 *  opcode_dispatch case 0x27): "27 <ch><pad>" feeds the channel
 *  worker (0x419270 / sub_4212E0) with direction 0 - the only
 *  branch without a Play: IDirectSoundBuffer::Stop,
 *  SetCurrentPosition(0), SetVolume. The loop and wait flags are
 *  cleared, the "clip loaded" flag stays set, so a later OP26
 *  restarts the clip from 0. CP S_001 0x376 uses it to silence the
 *  looping SE_03 bed under the opening dogfight; the menu click
 *  passes park ch0 with it at the top of every pass (LMM MAINMENU
 *  0x96, CP MAINMENU 0x8F) - which on a press also cuts a select
 *  clip still sounding from the hover.
 *  Port: the mixer has no "loaded but idle" state - Mix_HaltChannel
 *  plus the chunk release is the equivalent stop; the channel's
 *  remembered load (armed_sound) survives, so a later OP26 can
 *  still restart it, exactly like the PC buffer.
 */
bool EngineWill::OP27(){
	Uint8 channel=GETBYTE(script->buffer+script->index+0);
	script->index+=2;
	bool wasplaying=IsSoundPlaying(channel);
	StopSound(channel);
	LogVerbose("OP27: park channel %d (was playing=%d)",
			channel,wasplaying);
	return false;
}

/*! \brief Hard-stop a sound channel (OP28)
 *
 *  PC ground truth (Critical.exe case 0x28 @0x404ef0 -> sub_419210,
 *  Maid.exe case 0x28 -> sub_41F160): "28 <ch><pad>" is the full
 *  teardown of the channel - IDirectSoundBuffer::Stop + Release,
 *  the buffer pointer and its name wiped, loop/wait/loaded flags
 *  zeroed. CP S_001 0x379 releases the parked SE_03 buffer right
 *  after the OP27; LMM runs "28 00 00" ahead of every voice record
 *  (the same stop-and-release its OP23 does on channel 3).
 *  Port: StopSound already is stop + free; the channel's
 *  remembered load is released here too, so a later OP26 finds
 *  an empty channel like on the PC.
 */
bool EngineWill::OP28(){
	Uint8 channel=GETBYTE(script->buffer+script->index+0);
	script->index+=2;
	bool wasplaying=IsSoundPlaying(channel);
	StopSound(channel);
	int slot=(channel==0)?0:1;
	if(armed_channel[slot]==channel){
		armed_sound[slot]="";
		armed_channel[slot]=-1;
	}
	LogVerbose("OP28: stop channel %d (was playing=%d)",
			channel,wasplaying);
	return false;
}

/*! \brief Fade the BGM out (OP29)
 *
 *  PC (opcode_dispatch case 0x29 + the fade worker 0x40A0B0):
 *  "29 <u8 ticks><u8 pad>" arms a background ramp of the music volume
 *  down to zero over 100*ticks milliseconds; when the ramp completes
 *  the worker itself stops the stream (0x40A19D -> sub_41FBD0), so
 *  the fade is a soft stop. The record never stalls the VM - S_001
 *  pairs it with "0b 0f 00"+"05 00" (a 1.5s timer wait) so the fade
 *  runs out just before the OP22 hard stop, and a fade still in
 *  flight is cancelled by a new one (sub_40A1C0 sets the abort flag
 *  the worker checks between 20ms ramp steps).
 *  Port: Mix_FadeOutMusic ramps the volume inside the audio
 *  callback and halts the track at the end - the same shape without
 *  a thread.
 */
bool EngineWill::OP29(){
	Uint8 ticks=GETBYTE(script->buffer+script->index+0);
	script->index+=script_v2?2:4;
	FadeOutMusic(ticks*100);
	return false;
}

/*! Text without title or caption
 */
bool EngineWill::OP41(){
	script->save=script->index-1;
	script->index+=3;
	uString text;
	while(script->buffer[script->index]){
		if(script->buffer[script->index]=='\\'){
			char escape=script->buffer[++script->index];
			script->index++;
			if(escape=='n' || escape=='N'){
				text+="\n";
			}
			else{
				LogError("Invalid escape character: \\%c",escape);
			}
		}
		else{
			char escape=script->buffer[script->index++];
			text+=escape;
		}
	}

	script->index++;
	textview->SetVisible(true);

	textview->PrintText(text);
	state=WILLSTATE_WAITCLICK;
	return true;
}

/*! Text with title (Usually a name)
 *
 *  CP SAY layout: [u16 name-color id][name cstring][text cstring].
 *  The id indexes the original's name-color table (COLORREF
 *  0x00BBGGRR: 0=white, 1=blue, 2=crimson, 3=green, 4=magenta,
 *  5=cyan, 6=yellow; CP scripts only ever use 1 and 2). The historic +4
 *  skip swallowed the id word AND the first two characters of every name
 *  ("Reiko" -> "iko", "Girl" -> "rl").
 */
bool EngineWill::OP42(){
	// CP grammar: [u16 id][name][text]. LMM-era grammar keeps the
	// historic skip+0x20 path verbatim.
	Uint16 id=0;
	if(say_idword){
		id=GETWORD(script->buffer+script->index+0);
		script->index+=2;
	}
	else{
		script->index+=4;
	}
	aString title;
	while(script->buffer[script->index]){
		title+=script->buffer[script->index++];
	}
	script->index++;
	aString text;
	while(script->buffer[script->index]){
		if(script->buffer[script->index]=='\\'){
			char escape=script->buffer[++script->index];
			script->index++;
			if(escape=='n' || escape=='N'){
				text+="\n";
			}
			else{
				LogError("Invalid escape character: \\%c",escape);
			}
		}
		else{
			char escape=script->buffer[script->index++];
			text+=escape;
		}
	}
	script->index++;
	textview->SetVisible(true);
	textview->ClearText();
	textview->SetNameId(id);
	textview->PrintText(title,text);
	state=WILLSTATE_WAITCLICK;
	return true;
}

/*! Load animation (LMM: sprite layer + ANM track)
 */
bool EngineWill::OP43(){
	// Parse parameters
	script->index+=6;
	aString text;
	while(script->buffer[script->index]){
		text+=script->buffer[script->index++];
	}
	script->index++;

	// Load animation
	LogVerbose("Loading animation file: %s",text.c_str());
	if(anim_data && anim_data->frames){
		for(int i=0;anim_data->frames[i];i++){
			SDL_FreeSurface(anim_data->frames[i]);
		}
		delete anim_data;
		anim_data=0;
	}
//*
	// LMM char_data sprites carry their transparency in a separate
	// .MSK resource (8bpp WIPF whose palette grayscale IS the alpha
	// ramp). Loading the .WIP frames alone yields opaque rectangles:
	// the heroine rendered as a black 368x480 box that flickered over
	// the scene (masked-vs-unmasked alternation across transitions).
	// LoadMaskedAnimation merges WIP+MSK per pixel, exactly like the
	// dialog window (winbase0) already does.
	SDL_Surface **masked=LoadMaskedAnimation(text);
	if(masked){
		if(anim_data && anim_data->frames){
			for(int i=0;anim_data->frames[i];i++){
				SDL_FreeSurface(anim_data->frames[i]);
			}
			delete anim_data;
			anim_data=0;
		}
		anim_data=new WILLANIMATION();
		anim_data->name=text;
		anim_data->frames=masked;
		// char_data (re)arms the layer-visible flag (PC dword_654C64=1)
		anim_data->sprite_visible=true;
		// Masked pair loaded: this is an LMM heroine sprite (char_data)
		anim_data->masked=true;
		for(int i=0;i<100;i++){
			anim_data->visible[i]=false;
		}
		// Decode the 100x804 slot grid of the same-stem .ANM (PC
		// anm_load 0x40BB50): per slot u32 loop flag + 100 interleaved
		// (frame, hold_ms) pairs, frame column ends at 0xFFFFFFFF.
		// Slot 0 = mouth track, slot 1 = idle eye blinks.
		for(int s=0;s<100;s++){
			anim_data->anim_loop[s]=0;
			anim_data->anim_count[s]=0;
		}
		RWops *anmblob=LoadOther(text,"anm");
		if(anmblob && anmblob->Size()){
			int asize=anmblob->Size();
			unsigned char abuffer[asize];
			if(anmblob->Read(abuffer,asize)==asize){
				// BOUNDS: see LoadAnimation - short grids read only
				// the whole slots that physically fit (device crash
				// on 8 KB menu .ANMs walking off the stack buffer)
				int full_slots=(asize-9)/804;
				if(full_slots>100){
					full_slots=100;
				}
				for(int s=0;s<full_slots;s++){
					const unsigned char *slot=abuffer+9+(804*s);
					anim_data->anim_loop[s]=GETDWORD(slot);
					int n=0;
					for(int k=0;k<100;k++){
						Uint32 f=GETDWORD(slot+4+(8*k));
						if(f==0xFFFFFFFF){
							break;
						}
						anim_data->anim_frames[s][k]=f;
						anim_data->anim_times[s][k]=GETDWORD(slot+8+(8*k));
						n++;
					}
					anim_data->anim_count[s]=n;
				}
			}
			delete anmblob;
		}
		anim_data->active_slot=-1;
		anim_data->pc=0;
		anim_data->track_start=0;
		anim_data->next_tick=0;
		anim_data->playing=0;
		anim_data->last_index=0;
		// Voice-side player starts disarmed; OP23 arms it per line
		anim_data->voice_slot=-1;
		anim_data->voice_playing=0;
		anim_data->voice_track_start=0;
		anim_data->voice_next_tick=0;
		anim_data->voice_last_index=0;
	}
	else{
		// No masked pair: keep the historic .ANM-driven load (menu and
		// table animations such as mainan stay on this path)
		if(anim_data && anim_data->frames){
			for(int i=0;anim_data->frames[i];i++){
				SDL_FreeSurface(anim_data->frames[i]);
			}
			delete anim_data;
		}
		// Legacy .ANM-driven load: no .MSK pair exists, so this is a
		// menu/table track (mainan) - not a heroine sprite
		anim_data=LoadAnimation(text);
		if(anim_data){
			anim_data->masked=false;
			// menu/table track: never drives the sprite layer
			anim_data->sprite_visible=false;
		}
	}

	// LMM sprite semantics: char_data names a heroine outfit whose WIP
	// holds the base sprite (frame 0) plus mouth/eye deltas (later
	// frames at their own WIPF rects). The sprite must STAY on screen
	// as a persistent layer; the old one-shot aniSurface copy was
	// freed by the next SetTransit, so characters blinked away during
	// dialogue. Compose the base frame and hand the ANM track to the
	// sprite player (driven by OP45 anim_start / EventGameTick).
	// NB: menu/table tracks (mainan & co, no .MSK pair) stay on the
	// legacy anim_data path - they are not heroine sprites, so the
	// persistent centered layer must NOT engage for them.
	sprite_name=text;
	StopSpriteAnimation();
	SDL_Rect rect;
	if(anim_data && anim_data->frames && anim_data->frames[0] &&
				anim_data->name==text && anim_data->masked){
		ComposeSpriteFrame(0);
	}
	else if(anim_data && anim_data->frames && anim_data->frames[0] &&
				GetImagePosition(anim_data->name,0,&rect)){
		// CP-era display path (restored): unmasked menu/table tracks
		// put their frame 0 into aniSurface by its WIPF rect, and
		// SetTransit carries it over the transition onto the display
		// (MAINMENU's mainan captions, the Critical Point menu art).
		// this block was dropped when the masked sprite layer moved
		// in: the click maps kept working, but the menu graphics
		// never reached the screen again (blank Critical Point menus).
		SDL_Surface *frame=anim_data->frames[0];
		if(!prev_aniSurface){
			prev_aniSurface=EDL_CreateSurface(frame->w,frame->h);
		}
		if(!aniSurface || aniSurface->w<frame->w || aniSurface->h<frame->h){
			if(aniSurface){
				SDL_FreeSurface(aniSurface);
			}
			aniSurface=EDL_CreateSurface(frame->w,frame->h);
		}
		SDL_Surface *displaySurface=display->GetSurface();
		if(displaySurface && prev_aniSurface){
			EDL_BlendSurface(displaySurface,0,prev_aniSurface,0);
		}
		if(aniSurface){
			EDL_BlendSurface(frame,0,aniSurface,&rect);
		}
	}
	else if(!anim_data){
		// Broken or missing WIPF resource: keep running without
		// the animation instead of dereferencing a null pointer
		LogError("Failed to load animation: %s",text.c_str());
	}//*/
	return false;
}

/*! \brief Composites an LMM sprite frame onto the persistent layer
 *
 *  Frame 0 is the full base sprite (e.g. MARI_C 368x480); frames 1+
 *  are small deltas (mouth 92x44 @ 181,137; eyes 16x19 @ 222,181)
 *  positioned by their own WIPF headers. Showing frame N means: start
 *  from the base, then blit every delta up to N at its hint rect.
 *
 *  The composition surface holds the sprite in ITS OWN coordinate
 *  space (base at 0,0); the WIPF frame hints of the base are relative
 *  to the character cell, not the screen. On-screen placement is
 *  applied at the final display blit: the PC original centers the
 *  standing sprite horizontally (MARI_C 368px wide sits at x=136 on
 *  the 640px stage, head flush to the top; measured off the
 *  reference captures: the figure spans ~20%..80% of the width).
 */
void EngineWill::ComposeSpriteFrame(int Frame){
	if(!anim_data || !anim_data->frames || !anim_data->frames[0]){
		return;
	}
	SDL_Surface *base=anim_data->frames[0];

	// Persistent composition surface: sized after the base sprite and
	// kept between frames so deltas overlay (not replace) the base
	if(!aniSurface || aniSurface->w<base->w || aniSurface->h<base->h){
		if(aniSurface){
			SDL_FreeSurface(aniSurface);
		}
		aniSurface=EDL_CreateSurface(base->w,base->h);
	}
	if(!aniSurface){
		return;
	}
	SDL_FillRect(aniSurface,0,0);

	// Base sprite fills the whole cell; deltas carry their own offsets
	SDL_Rect dst={0,0,base->w,base->h};
	EDL_BlitSurface(base,0,aniSurface,&dst);
	for(int i=1;i<=Frame && anim_data->frames[i];i++){
		SDL_Rect r;
		if(GetImagePosition(anim_data->name,i,&r)){
			EDL_BlitSurface(anim_data->frames[i],0,aniSurface,&r);
		}
	}

	// Push the composed sprite to the display as a persistent layer,
	// centered horizontally (PC placement, see the comment above)
	SDL_Rect pos={(display->GetWidth()-base->w)/2,0,base->w,base->h};
	display->Blit(aniSurface,0,&pos);
	sprite_showing=Frame;
}

/*! \brief Two-delta composite: slot-0 frame + voice-track frame
 *
 *  The two ANM players address disjoint delta regions of the same
 *  sprite (slot 0 = mouths, frames 1-3 at the mouth rect; slot 1 =
 *  eye blinks frames 4-6 at the eye rect, or - on MAYU_A/D - the
 *  mouths themselves when slot 0 is empty), so the composite is the
 *  base plus each player's CURRENT frame blitted at its own WIPF
 *  hint. A dead player (-1) contributes nothing: its region falls
 *  back to the base frame exactly like the PC compositor's active-
 *  flag gate.
 */
void EngineWill::ComposeSpriteFrame(int MouthFrame,int VoiceFrame){
	if(!anim_data || !anim_data->frames || !anim_data->frames[0]){
		return;
	}
	SDL_Surface *base=anim_data->frames[0];
	if(!aniSurface || aniSurface->w<base->w || aniSurface->h<base->h){
		if(aniSurface){
			SDL_FreeSurface(aniSurface);
		}
		aniSurface=EDL_CreateSurface(base->w,base->h);
	}
	if(!aniSurface){
		return;
	}
	SDL_FillRect(aniSurface,0,0);
	SDL_Rect dst={0,0,base->w,base->h};
	EDL_BlitSurface(base,0,aniSurface,&dst);
	if(MouthFrame>0 && anim_data->frames[MouthFrame]){
		SDL_Rect r;
		if(GetImagePosition(anim_data->name,MouthFrame,&r)){
			EDL_BlitSurface(anim_data->frames[MouthFrame],0,aniSurface,&r);
		}
	}
	if(VoiceFrame>0 && anim_data->frames[VoiceFrame]){
		SDL_Rect r;
		if(GetImagePosition(anim_data->name,VoiceFrame,&r)){
			EDL_BlitSurface(anim_data->frames[VoiceFrame],0,aniSurface,&r);
		}
	}
	SDL_Rect pos={(display->GetWidth()-base->w)/2,0,base->w,base->h};
	display->Blit(aniSurface,0,&pos);
	// sprite_showing tracks the visible composite id; with two players
	// the pair (mouth,voice) is the id, folded into one int for the
	// legacy users (transit snapshot only checks >= 0)
	sprite_showing=(MouthFrame>0?MouthFrame:0)|(VoiceFrame>0?0x100:0);
}

/*! anim_start - start the sprite ANM track (LMM byte-verified)
 *
 *  LMM packs this opcode as "45 <u8 layer> <u8 frame> <u8 wait> <u8 0>"
 *  (5 bytes total; S_008: 45 01 00 01 00 right after the MARI_C
 *  char_data). The old u16 read consumed the wrong bytes and never
 *  started anything. Layer 0 addresses table/menu tracks (kept on the
 *  legacy visible[] path), layers 1-2 drive the character sprite:
 *  the ANM program's [1 <frame> <hold_ms>] records flip the mouth and
 *  eye deltas over the persistent base sprite.
 */
bool EngineWill::OP45(){
	Uint8 layer=GETBYTE(script->buffer+script->index+0);
	Uint8 slot=GETBYTE(script->buffer+script->index+1);
	Uint8 wait=GETBYTE(script->buffer+script->index+2);
	//Uint8 flags=GETBYTE(script->buffer+script->index+3);
	script->index+=4;
	LogVerbose("ANIM_START:%d:%d:%d",layer,slot,wait);
	if(layer==0){
		// Table/menu animation: keep the legacy visibility semantics
		if(anim_data && slot<100){
			anim_data->visible[slot]=true;
		}
		// menu button blink: PC case 0x45 sets v11 = fire byte,
		// so the dispatcher re-enters this record every idle pass
		// until the addressed ANM slot program finishes (anm_ticker
		// runs it on wall clock; the program flashes the pressed
		// button frame twice). Arm the slot player here and park the
		// VM on it; EventGameTick advances the frames and releases
		// the wait when the program runs out (non-looping slots
		// only - a looping blink would deadlock the VM, and MAINMENU
		// armed tracks are exactly the one-shot button programs).
		if(wait && anim_data && slot<100 && anim_data->anim_count[slot]>0){
			blink_slot=slot;
			blink_pc=0;
			blink_start=SDL_GetTicks();
			blink_next_tick=blink_start+anim_data->anim_times[slot][0];
			blink_last_index=0xFFFFFFFF;
			LogVerbose("Menu blink: slot %d armed, %d steps",
					slot,anim_data->anim_count[slot]);
			return true;
		}
	}
	else{
		StartSpriteAnimation(layer,slot,wait);
	}
	return false;
}

/*! \brief Starts the LMM sprite ANM track (OP45 anim_start)
 *
 *  PC ground truth (opcode 0x45 dispatcher): the record is
 *  "45 <u8 layer> <u8 slot> <u8 v> <u8 0>" and addresses the (layer,slot)
 *  track of the .ANM loaded into that layer by char_data. LMM story
 *  scripts always start (1,0) or (2,0) - slot 0, the mouth program -
 *  which free-runs (file loop flag) for the rest of the scene.
 *
 *  The old port used the LAYER byte as the slot index: for the B/D
 *  outfits (whose slot 1 carries the eye-blink program) that animated
 *  EYES as the main track and never showed the mouth at all. Fixed:
 *  the slot comes from byte 1 of the record.
 */
void EngineWill::StartSpriteAnimation(Uint8 Layer,Uint8 Slot,Uint8 Wait){
	if(!anim_data || !anim_data->frames){
		LogError("ANM start without a track: %s",sprite_name.c_str());
		return;
	}
	// Menu/table tracks (unmasked) are transit passengers, not sprite
	// layers: never start a player on them (see StartVoiceAnimation)
	if(!anim_data->masked){
		LogVerbose("ANM start on unmasked track %s: ignored",
				sprite_name.c_str());
		return;
	}
	int slot=Slot;
	if(slot>=100 || !anim_data->anim_count[slot]){
		// Addressed slot carries no program (MAYU_A/D slot 0 is empty:
		// their ONLY mouth track is the voice-armed slot 1). The PC
		// track dies on its first evaluator pass - arm nothing
		LogVerbose("ANM start on empty slot %d: %s",
				slot,sprite_name.c_str());
		anim_data->playing=0;
		anim_data->active_slot=-1;
		return;
	}
	// Fresh start: arm the track with a new clock; the evaluator's
	// next pass composes step 0 (the PC OP45 never composites itself)
	anim_data->active_slot=slot;
	anim_data->pc=0;
	anim_data->track_start=SDL_GetTicks();
	anim_data->next_tick=0;
	anim_data->last_index=0xFFFFFFFF;
	anim_data->playing=1;
	LogVerbose("ANM track started: %s (layer %d, slot %d)",
			sprite_name.c_str(),Layer,slot);
}

/*! \brief Arms the voice-side ANM track (OP23 play_voice)
 *
 *  PC ground truth (dispatcher case 0x23): the voice record's
 *  (layer,slot) operands activate that track with a fresh clock
 *  (active=1, kill=0, clock=now) and remember it as THE voice track;
 *  when the voice channel goes quiet, the dispatcher watchdog kills
 *  it at the next terminator pass. LMM arms (1,1)x2034 and (2,1)x158:
 *  slot 1 is the eye-blink overlay for the MARI/AYA B/D outfits and
 *  the ONLY mouth program for MAYU_A/D - the real lip-sync. (-1,*)
 *  records (x33) arm nothing.
 */
void EngineWill::StartVoiceAnimation(Sint16 Layer,Sint16 Slot){
	if(!anim_data || !anim_data->frames){
		return;
	}
	// PC ground truth: the voice record arms the track of the
	// char_data SPRITE loaded into the addressed layer. When no
	// char_data is active the layer holds no sprite at all - but the
	// port's single anim_data slot may still hold the leftover menu/
	// table .ANM (e.g. menuan after MAINMENU). Arming the voice track
	// on that unmasked animation made the ticker recompose the menu's
	// full-screen frame over the running scene on every voice line
	// (user-visible in S_004: the title menu flashing over the 18+
	// CG scene on MARI010/MARI011). Menu/table tracks are not sprite
	// layers: never arm on them.
	if(!anim_data->masked){
		LogVerbose("Voice track on unmasked track %s: ignored",
				sprite_name.c_str());
		return;
	}
	// The port keeps one sprite layer (the last char_data); the record
	// layer selects which heroine's ANM to run, and scripts always load
	// the speaker right before their line, so the current sprite is the
	// addressed one in practice
	int slot=Slot;
	if(slot<0 || slot>=100 || !anim_data->anim_count[slot]){
		// Slot carries no program (e.g. MARI_C slot 1): the PC track
		// dies on its first evaluator pass; the port simply never arms
		LogVerbose("Voice track on empty slot %d: %s",
				slot,sprite_name.c_str());
		return;
	}
	anim_data->voice_slot=slot;
	anim_data->voice_track_start=SDL_GetTicks();
	anim_data->voice_next_tick=0;
	anim_data->voice_last_index=0xFFFFFFFF;
	anim_data->voice_playing=1;
	LogVerbose("Voice track armed: %s (layer %d, slot %d)",
			sprite_name.c_str(),Layer,slot);
}

/*! \brief Voice watchdog + voice-track evaluator (EventGameTick)
 *
 *  Mirrors the PC dispatcher head @0x412DB0: while a VOICE.ARC clip
 *  that armed the voice track is playing, nothing happens; the moment
 *  the channel goes quiet (!sub_41F1C0(3) -> !IsSoundPlaying), the
 *  kill-at-terminator is armed on the remembered track - the program
 *  finishes its current cycle, then the track dies and its delta is
 *  DROPPED from the composite (the sprite region returns to the base
 *  frame: Mayu's mouth closes, Mari's eyes rest). That drop is what
 *  the PC compositor's active-flag gate does with dead tracks.
 */
void EngineWill::TickVoiceAnimation(){
	if(!anim_data || !anim_data->frames){
		return;
	}
	// Watchdog: clip ended -> arm the kill (once)
	if(voice_armed && !IsSoundPlaying(VA_VOICES)){
		voice_armed=false;
		if(anim_data->voice_playing==1){
			anim_data->voice_playing=2;
			LogVerbose("Voice ended: kill-at-terminator armed");
		}
	}
}

/*! \brief Advances the sprite ANM tracks (call from EventGameTick)
 *
 *  Mirrors the PC pair anm_ticker (0x40BCC0) + evaluator (0x401AA0):
 *  walk the slot's cumulative duration table against the wall clock
 *  since track_start; the index may only advance by ONE step per tick
 *  (the evaluator clamps catch-up to last_index+1), so a stalled frame
 *  rate never fast-forwards the mouth. On the terminator:
 *    loop flag set -> reset the clock and keep cycling;
 *    no loop       -> finish (stop on the last frame).
 *  The voice-side slot runs the same evaluator semantics as a second,
 *  parallel player (the PC ticker sweeps both slots the same way) and
 *  additionally honors the watchdog kill: when the voice clip has
 *  ended (voice_playing==2), the current cycle plays out and the track
 *  dies - its delta drops from the composite (mouth closes / eyes
 *  rest), instead of flapping forever after the line.
 */
void EngineWill::TickSpriteAnimation(){
	if(!anim_data || !anim_data->frames){
		return;
	}
	// Unmasked menu/table tracks (mainan & co) have no sprite layer:
	// their graphics ride the CP-era transit snapshot only (see OP43 /
	// SetTransit). Running the players on them recomposes the menu's
	// full-screen frame over the scene (the S_004 flash bug).
	if(!anim_data->masked){
		return;
	}
	Uint32 now=SDL_GetTicks();
	// -2 = player did not change this tick (leave as-is in the
	// composite); -1 = player has no delta (drop it); >=0 = WIP frame
	int mouth_frame=-2;
	int voice_frame=-2;

	// ---- Slot-0 player (OP45 anim_start; the mouth program) ----
	if(anim_data->playing){
		int slot=anim_data->active_slot;
		if(slot>=0 && slot<100 && anim_data->anim_count[slot]){
			int count=anim_data->anim_count[slot];
			Uint32 elapsed=now-anim_data->track_start;

			// Cumulative-duration lookup (evaluator 0x401AA0): find the
			// first step whose cumulative time exceeds elapsed
			Uint32 acc=0;
			int index=0;
			while(index<count){
				acc+=anim_data->anim_times[slot][index];
				if(acc>elapsed){
					break;
				}
				index++;
			}
			if(index>=count){
				// Hit the terminator
				if(anim_data->anim_loop[slot] && anim_data->playing==1){
					// Loop: reset the track clock, stay within the program
					anim_data->track_start=now;
					anim_data->pc=0;
					anim_data->last_index=0xFFFFFFFF;
					index=0;
				}
				else{
					// No loop (or finish-after-cycle): hold the last
					// frame and stop the track
					anim_data->pc=count-1;
					mouth_frame=anim_data->anim_frames[slot][count-1];
					anim_data->playing=0;
				}
			}
			else{
				// Catch-up clamp: at most one step forward per tick (the
				// evaluator returns last_index+1 when the walk jumps)
				if(anim_data->last_index!=0xFFFFFFFF &&
						index>(int)anim_data->last_index+1){
					index=anim_data->last_index+1;
				}
				if(!((Uint32)index==anim_data->last_index &&
						anim_data->next_tick && now<anim_data->next_tick)){
					mouth_frame=anim_data->anim_frames[slot][index];
				}
				anim_data->pc=index;
				anim_data->last_index=index;
				// Hold this frame for its own duration
				Uint32 hold=anim_data->anim_times[slot][index];
				anim_data->next_tick=now+(hold?hold:100);
			}
		}
	}

	// ---- Voice-side player (OP23-armed slot; parallel semantics) ----
	if(anim_data->voice_playing){
		int slot=anim_data->voice_slot;
		if(slot>=0 && slot<100 && anim_data->anim_count[slot]){
			int count=anim_data->anim_count[slot];
			Uint32 elapsed=now-anim_data->voice_track_start;

			Uint32 acc=0;
			int index=0;
			while(index<count){
				acc+=anim_data->anim_times[slot][index];
				if(acc>elapsed){
					break;
				}
				index++;
			}
			if(index>=count){
				// Terminator: loop resets the clock; a watchdog kill
				// (voice ended) dies here after finishing the cycle
				if(anim_data->anim_loop[slot] && anim_data->voice_playing==1){
					anim_data->voice_track_start=now;
					anim_data->voice_last_index=0xFFFFFFFF;
					index=0;
				}
				else{
					// Track dead: DROP the delta (the composite returns
					// to the base frame for that region - the PC active-
					// flag gate in the compositor). Explicit -1 forces
					// the recompose so the drop actually shows
					anim_data->voice_playing=0;
					voice_frame=-1;
				}
			}
			else{
				if(anim_data->voice_last_index!=0xFFFFFFFF &&
						index>(int)anim_data->voice_last_index+1){
					index=anim_data->voice_last_index+1;
				}
				if(!((Uint32)index==anim_data->voice_last_index &&
						anim_data->voice_next_tick && now<anim_data->voice_next_tick)){
					voice_frame=anim_data->anim_frames[slot][index];
				}
				anim_data->voice_last_index=index;
				Uint32 hold=anim_data->anim_times[slot][index];
				anim_data->voice_next_tick=now+(hold?hold:100);
			}
		}
	}

	// Recompose when either player changed this tick; the unchanged
	// player contributes its current frame (dead players contribute
	// nothing) so the composite always reflects both tracks.
	// an invisible layer (OP49 handshake) composes nothing - the
	// PC compositor's active-flag gate; a voice track armed on a
	// retired sprite must not stamp it over the running scene
	if((mouth_frame!=-2 || voice_frame!=-2) && anim_data->sprite_visible){
		if(mouth_frame==-2){
			mouth_frame=-1;
			if(anim_data->playing && anim_data->active_slot>=0 &&
					anim_data->active_slot<100 &&
					anim_data->last_index!=0xFFFFFFFF &&
					(int)anim_data->last_index<anim_data->anim_count[anim_data->active_slot]){
				mouth_frame=anim_data->anim_frames[anim_data->active_slot][anim_data->last_index];
			}
		}
		if(voice_frame==-2){
			voice_frame=-1;
			if(anim_data->voice_playing && anim_data->voice_slot>=0 &&
					anim_data->voice_slot<100 &&
					anim_data->voice_last_index!=0xFFFFFFFF &&
					(int)anim_data->voice_last_index<anim_data->anim_count[anim_data->voice_slot]){
				voice_frame=anim_data->anim_frames[anim_data->voice_slot][anim_data->voice_last_index];
			}
		}
		ComposeSpriteFrame(mouth_frame,voice_frame);
	}
}

/*! \brief Frees the sprite ANM player state (OP43 reload, shutdown)
 */
void EngineWill::StopSpriteAnimation(){
	sprite_showing=-1;
	// anim_data itself belongs to OP43's lifecycle; only the playback
	// state lives here. Reset it so a stale slot index can never
	// outlive its buffer. The voice-side player dies with the sprite
	// too (PC: char_data reload zeroes the whole layer track block);
	// a still-playing clip must not re-arm the watchdog afterwards.
	if(anim_data){
		anim_data->playing=0;
		anim_data->pc=0;
		anim_data->active_slot=-1;
		anim_data->voice_playing=0;
		anim_data->voice_slot=-1;
	}
	voice_armed=false;
}

/*! \brief Loads a background, composing layered WIPF graphics
 *
 *  Critical Point stores its event scenes (EV###.WIP) as two-layer
 *  WIPFs: frame 0 is a 640x480 black chroma base and frame 1 carries
 *  the actual scene with its own position hint. CWill::wip() decodes
 *  frame 0 only, which rendered every event scene as a black screen.
 *  With compose_background set, the scene layer is blitted over the
 *  base using the frame hints (pixel-verified against the PC
 *  original). Single-frame resources and games without the flag are
 *  unaffected.
 */
SDL_Surface *EngineWill::LoadComposedBackground(uString Name){
	SDL_Surface *base=LoadImage(Name);
	if(!base || !compose_background){
		return base;
	}

	// Inspect the WIPF index: composition requires a second frame
	// whose rectangle fits entirely inside the base frame
	RWops *blob=LoadOther(Name,"wip");
	if(blob){
		Uint8 hdr[24];
		blob->Seek(0,SEEK_SET);
		if(blob->Read(hdr,8)==8 && hdr[0]=='W' && hdr[1]=='I' &&
				hdr[2]=='P' && hdr[3]=='F'){
			unsigned int count=hdr[4]|(hdr[5]<<8);
			if(count>1 && blob->Seek(32,SEEK_SET)>=0 &&
					blob->Read(hdr,24)==24){
				int w=hdr[0]|(hdr[1]<<8)|(hdr[2]<<16)|(hdr[3]<<24);
				int h=hdr[4]|(hdr[5]<<8)|(hdr[6]<<16)|(hdr[7]<<24);
				int x=hdr[8]|(hdr[9]<<8)|(hdr[10]<<16)|(hdr[11]<<24);
				int y=hdr[12]|(hdr[13]<<8)|(hdr[14]<<16)|(hdr[15]<<24);
				if(w>0 && h>0 && x>=0 && y>=0 &&
							x+w<=base->w && y+h<=base->h){
					SDL_Surface *scene=CWill::wip(blob,1);
					if(scene){
						SDL_Rect r={x,y,scene->w,scene->h};
						EDL_BlitSurface(scene,0,base,&r);
						SDL_FreeSurface(scene);
					}
				}
			}
		}
		delete blob;
	}
	return base;
}

/*! Load background
 *
 *  PC grammar: "46 [u16 x][u16 y][u16 framebit][u16 ?][u8 ?] name".
 *  The framebit word is a BITMASK over the WIPF patch frames (bit 0
 *  = frame 1): S_001's opening loads OPCG nine times with one-hot
 *  values 1..0x100 (each beat swapping the 640x100 subtitle band at
 *  y=189), scene CGs like S_155's EV_23 composite patch subsets
 *  (0x0c/0x0d/0x0e) progressively. Plain loads (BG, EDG, MT, BL)
 *  carry 0 and render the base frame. See LoadFrameBackground.
 */
bool EngineWill::OP46(){
	Uint16 x=GETWORD(script->buffer+script->index+0);
	Uint16 y=GETWORD(script->buffer+script->index+2);
	Uint16 framebit=GETWORD(script->buffer+script->index+4);
	//Uint8 i=GETBYTE(script->buffer+script->index+8);
	script->index+=9;
	aString text;
	while(script->buffer[script->index]){
		text+=script->buffer[script->index++];
	}
	script->index++;
	SDL_Surface *image=LoadFrameBackground(text,framebit);
	LogVerbose("LoadImage%s",text.c_str());
	if(image){
		// PC: every load_bg sets dword_654C08[0]=1 - the
		// background layer re-enters the composition even if an
		// earlier OP47(0) detached it (MAINMENU runs "47 00" right
		// before jumping into the game; the first OP46 of S_001
		// brings the layer back)
		bg_layer_enabled=true;
		SDL_Rect r={x,y,image->w,image->h};
		if (!prev_backgroudSurface)
            prev_backgroudSurface = EDL_CreateSurface(image->w,image->h);
        if (!backgroudSurface)
            backgroudSurface = EDL_CreateSurface(image->w,image->h);

        SDL_Surface *displaySurface = display->GetSurface();

        if (displaySurface)
            EDL_BlendSurface(displaySurface,0,prev_backgroudSurface,0);

        EDL_BlendSurface(image,0,backgroudSurface,0);

		//display->Blit(image,&r);
		SDL_FreeSurface(image);
	}
	else{
		LogError("Failed to load background: %s",text.c_str());
	}
	return false;
}

/*! \brief Background load honoring the OP46 frame bitmask
 *
 *  The OP46 frame word is a BITMASK over the WIPF patch frames
 *  (bit 0 = frame 1): S_001's opening beats walk one-hot values
 *  1,2,4,...,0x80,0x100 for the OPCG subtitle band, while scene
 *  CGs composite several patches at once (S_155 EV_23: 0x0c/0x0d/
 *  0x0e layer frame subsets progressively). Every composition
 *  starts from frame 0 (the full base art) and blits each selected
 *  patch at its header x/y. Bitmask 0 keeps the legacy composed
 *  path (plain frame-0 / CP two-layer loads).
 */
SDL_Surface *EngineWill::LoadFrameBackground(uString Name,Uint16 FrameBit){
	if(!FrameBit){
		return LoadComposedBackground(Name);
	}

	// Decode the base frame plus every selected patch
	RWops *blob=LoadOther(Name,"wip");
	if(!blob){
		return LoadComposedBackground(Name);
	}
	SDL_Surface *base=CWill::wip(blob,0);
	if(!base){
		delete blob;
		return LoadComposedBackground(Name);
	}

	// Walk the WIPF frame headers once: patch N (N>=1) composites
	// over the base at its own header position when bit N-1 is set.
	// NB: the first 24-byte read after the 8-byte file header lands on
	// frame 0 (the base), so its header is consumed BEFORE the loop -
	// the historic loop read header N-1 for patch N and blitted every
	// patch at the BASE's (0,0) hint (S_009's "Ч-что...?" shot
	// showed the EV_05 eyes patch stamped into the top-left corner of
	// the boat scene instead of over Mari's face at its own (375,86);
	// the OPCG opening subtitle band never exposed it because every
	// one of its patches carries the same (0,189) hint as the base)
	Uint8 hdr[24];
	blob->Seek(0,SEEK_SET);
	if(blob->Read(hdr,8)==8 && hdr[0]=='W' && hdr[1]=='I' &&
			hdr[2]=='P' && hdr[3]=='F'){
		unsigned int count=hdr[4]|(hdr[5]<<8);
		// Consume the base frame's header: patches are frames 1..count
		if(count && blob->Read(hdr,24)!=24){
			count=0;
		}
		for(unsigned int i=1;i<=count;i++){
			if(blob->Read(hdr,24)!=24){
				break;
			}
			if(i>16 || !(FrameBit&(1<<(i-1)))){
				continue;
			}
			SDL_Surface *patch=CWill::wip(blob,i);
			if(patch){
				int px=hdr[8]|(hdr[9]<<8)|(hdr[10]<<16)|(hdr[11]<<24);
				int py=hdr[12]|(hdr[13]<<8)|(hdr[14]<<16)|(hdr[15]<<24);
				if(px>=0 && py>=0 &&
						px+patch->w<=base->w && py+patch->h<=base->h){
					SDL_Rect r={(Sint16)px,(Sint16)py,
							(Uint16)patch->w,(Uint16)patch->h};
					EDL_BlitSurface(patch,0,base,&r);
				}
				SDL_FreeSurface(patch);
			}
		}
	}
	delete blob;
	return base;
}

/*! Set background color
 */
bool EngineWill::OP47(){
	Uint8 color=GETBYTE(script->buffer+script->index+0);
	script->index+=2;
	// PC (opcode_dispatch case 0x47): dword_654C08[0] = param!=0 -
	// the background layer drops out of the composition while the
	// flag is down. MAINMENU runs "47 00" before jumping into the
	// game (detach the menu composition); every OP46 load_bg sets
	// the flag back to 1 (verified on the PC pseudocode, both OP46
	// branches write dword_654C08[0]=1). The port's equivalent: the
	// bg_layer_enabled compositor gate plus freeing the stale layer
	// surfaces, so neither a transit nor an OP46 snapshot can feed
	// the dropped layer back in. The early black-blit went further
	// than the PC (it force-cleared the display pixels) and is
	// retired: with the gate in place the layer is dead, and the
	// OP55 fix disarms the ring mask that painted the logo-shaped
	// remnant over the skip transition
	bg_layer_enabled=(color!=0);
	if(!bg_layer_enabled){
		if(backgroudSurface){
			SDL_FreeSurface(backgroudSurface);
			backgroudSurface=0;
		}
		if(prev_backgroudSurface){
			SDL_FreeSurface(prev_backgroudSurface);
			prev_backgroudSurface=0;
		}
		// with the background layer detached the PC compositor
		// renders a black frame - and the MAINMENU teardown sequence
		// ("47 00" -> "4F 00..05" -> "4A 1A" transit) dissolves the
		// menu INTO that black. The port's display widget still holds
		// the last composed menu pixels: without an explicit wipe the
		// post-transit blit leaves the menu visible under the S_001
		// skip prompt (user report: prompt over the menu instead of
		// black). Wipe the display surface here - the transit then
		// fades menu -> black exactly like the PC.
		// the wipe must be OPAQUE black. A zero fill is a fully
		// transparent pixel on the RGBA display surface, and the
		// display widget blends onto the compose target - so the
		// transparent wipe merely uncovered the previous frame and
		// traded "menu under the prompt" for "half menu, half black".
		// The pixel map follows the surface format (alpha = opaque).
		SDL_Surface *displaySurface=display->GetSurface();
		if(displaySurface){
			SDL_Rect all={0,0,(Sint16)displaySurface->w,
					(Sint16)displaySurface->h};
			SDL_FillRect(displaySurface,&all,
					SDL_MapRGB(displaySurface->format,0,0,0));
			display->Refresh();
		}
	}
	LogVerbose("OP47: background layer %s",bg_layer_enabled?"on":"off");
	return false;
}

/*! Load character graphics
 */
bool EngineWill::OP48(){
    LogVerbose("Loadcharacter");
	Uint8 id=GETBYTE(script->buffer+script->index+0);
	Uint16 x=GETWORD(script->buffer+script->index+1);
	Uint16 y=GETWORD(script->buffer+script->index+3);
	//Uint8 index=GETBYTE(script->buffer+script->index+9);
	script->index+=10;
	LogVerbose("Loadcharacter %d at %d,%d",id,x,y);
	aString text;
	while(script->buffer[script->index]){
		text+=script->buffer[script->index++];
	}
	 LogVerbose("Loadcharacter2");
	script->index++;
	SDL_Surface *image=0;
	if(id>2){
		LogError("Invalid character id: %d",id);
	}
	else{
		// Remember script placement (applied at composition time when
		// the game subclass enables sprite_positions)
		sprite_x[id]=x;
		sprite_y[id]=y;
		image=LoadMaskedImage(text);
	}
	if(image){
             LogVerbose("Loadcharacter3");
       // if (!overlaySurfaces[id])
        SDL_FreeSurface(overlaySurfaces[id]);
        overlaySurfaces[id]=0;
        if (!overlaySurfaces[id])
            overlaySurfaces[id] = EDL_CreateSurface(image->w,image->h);
        EDL_BlendSurface(image,0,overlaySurfaces[id],0);

        LogVerbose("Loadcharacter4");
		//overlay[id]->Blit(image);
		SDL_FreeSurface(image);
	}
	else{
		LogError("Failed to load foreground: %s",text.c_str());
	}
	return false;
}

/*! Add overlay
 */
bool EngineWill::OP73(){
	Uint16 x=GETWORD(script->buffer+script->index+0);
	Uint16 y=GETWORD(script->buffer+script->index+2);
	script->index+=9;
	aString text;
	while(script->buffer[script->index]){
		text+=script->buffer[script->index++];
	}
	script->index++;
	LogTest("ADD OVERLAY:%d:%d:%s",x,y,text.c_str());
	return false;
}

/*! Clear center overlay
 *
 *  Every LMM scene script opens with "49 00 00" (clear sprite slot 0)
 *  before its own char_data/background - the scene-change handshake
 *  that retires the previous heroine. The persistent sprite layer
 *  must go with it, or the old character stays floating over the new
 *  scene.
 */
bool EngineWill::OP49(){
	Uint16 id=GETWORD(script->buffer+script->index+0);
	script->index+=3;
	if(id>2){
		LogError("Invalid overlay id: %d",id);
	}
	else{
		LogVerbose("Clear left overlay id: %d",id);
		clearOverlays=true;
		// PC case 0x49 writes the layer-visible flag
		// (dword_654C64[92*id]=0) - the compositor then skips the
		// layer even if a voice-side ANM arm targets it later (the
		// sprite data itself is NOT freed on the PC). Mirror the
		// flag so a retired sprite cannot be recomposed over the
		// new scene by StartVoiceAnimation/ComposeSpriteFrame.
		if(anim_data){
			anim_data->sprite_visible=false;
		}
		// The scene-change handshake: this opcode retires whatever
		// aniSurface currently holds - the masked LMM heroine layer
		// AND the CP-era menu/table tracks alike (every scene script
		// opens with "49 00 00" before loading its own art; the menu
		// leaves the screen exactly here when START is pressed).
		// gating this on anim_data->masked kept the menu stuck
		// on screen over the running game's textbox (both LMM and CP).
		StopSpriteAnimation();
		if(aniSurface){
			SDL_FreeSurface(aniSurface);
			aniSurface=0;
			sprite_showing=-1;
		}
		//overlay[id]->Free();
	}
	return false;
}

/*! Clear right overlay
 */
bool EngineWill::OPB8(){
	Uint16 id=GETWORD(script->buffer+script->index+0);
	script->index+=3;
	if(id>2){
		LogError("Invalid overlay id: %d",id);
	}
	else{
		LogVerbose("Clear right overlay id: %d",id);
		clearOverlays=true;
		// Same scene-change semantics as OP49 (see there)
		StopSpriteAnimation();
		if(aniSurface){
			SDL_FreeSurface(aniSurface);
			aniSurface=0;
			sprite_showing=-1;
		}
		//overlay[id]->Free();
	}
	return false;
}


/*! Clear overlay
 */
bool EngineWill::OP74(){
	Uint16 index=GETWORD(script->buffer+script->index+0);
	script->index+=2;
	LogTest("CLEAR OVERLAY:%d",index);
	return false;
}

/*! Set transition
 *
 *  PC: the v2 operand is a duration in FRAMES at the original
 *  25 fps tick (BRAND's splash fades carry 42, MAINMENU's menu
 *  fades 27, S_001's opening beats 25-27). The historic port fed
 *  the raw value to SDL_GetTicks() as milliseconds, so every
 *  crossfade ran in 25-42ms - an imperceptible flash instead of
 *  the PC's ~1.1-1.7s dissolve. Scale frames to wall-clock here;
 *  the renderer itself (SetTransit) is unchanged.
 */
bool EngineWill::OP4A(){
	//Uint8 type=GETBYTE(script->buffer+script->index+0);
	Uint16 time;
	if(script_v2){
		// CP/LMM scripts pack the transition as "4A <u16 time>"
		// (3 bytes total); verified on MAINMENU.SCR of both games:
		// the byte that used to be skipped here was OP50's opcode,
		// which silently disabled table (GUI zone) loading
		time=GETWORD(script->buffer+script->index+0);
		script->index+=2;
	}
	else{
		// YumeMiru-era scripts carry one extra byte
		time=GETWORD(script->buffer+script->index+1);
		script->index+=4;
	}
	// 25 fps script ticks -> milliseconds for the SDL-clock renderer
	// (u32 arithmetic: 65535 frames would overflow a u16 product)
	Uint32 ms=(((Uint32)time*1000)/25);
	LogVerbose("Transition time: %dmS",ms);
	SetTransit(ms);
	return true;
}

void EngineWill::SetTransit(Uint32 Duration){
   first = false;
    if (first){
        first = false;
    }
    else
    {
        bool quit = false;
        Uint32 start=SDL_GetTicks();
       // Duration+=1500;

        // PC: an armed skip (dword_45FC8C skip key / 45FC90
        // voice playing) doubles the fade progress rate in the
        // render reader (8*a1 instead of 4*a1*(mode-24)); halve
        // the duration to match. The dispatcher-side instant
        // collapse to mode 27 only fires on the dword_6ACF30
        // end-of-credits gate, which the port does not arm.
        if(GetSkipmode() || keyctrl()){
            Duration/=2;
            LogVerbose("Skip transit: halved to %dmS",Duration);
        }

        SDL_Surface *AllSurface = EDL_CreateSurface(800,600);
        SDL_Surface *prev_AllSurface = EDL_CreateSurface(800,600);


        if (backgroudSurface && bg_layer_enabled)
            EDL_BlendSurface(backgroudSurface,0,AllSurface,0);
        if (prev_backgroudSurface)
            EDL_BlendSurface(prev_backgroudSurface,0,prev_AllSurface,0);

        if (aniSurface){
                // Masked heroine sprite: same centered placement as
                // ComposeSpriteFrame, so the transit composite matches
                // the steady-state layer. Unmasked menu/table tracks
                // keep the 2.6.2 placement: full-surface at origin -
                // mainan is a 640x480 overlay whose WIPF rect is the
                // whole screen anyway
                if(anim_data && anim_data->masked){
                        SDL_Rect apos={(display->GetWidth()-aniSurface->w)/2,0,
                                        aniSurface->w,aniSurface->h};
                        EDL_BlendSurface(aniSurface,0,AllSurface,&apos);
                }
                else{
                        EDL_BlendSurface(aniSurface,0,AllSurface,0);
                }
        }
        // NB: prev_aniSurface is only allocated by the legacy CP-era
        // transition snapshot in OP43; the LMM persistent sprite layer
        // never creates it, so guard it like every other surface here
        // (this used to segfault MAINMENU's 27ms transitions)
        if (prev_aniSurface)
                EDL_BlendSurface(prev_aniSurface,0,prev_AllSurface,0);

        for(int id=0;id<3;id++)
        {
            if (clearOverlays)
                overlay[id]->Free();

            if (overlaySurfaces[id])
            {
                SDL_Rect wpos = overlay[id]->GetPosition();
                // Sprite placement: script-supplied x/y (CP) or the
                // legacy slot geometry of the widget itself
                SDL_Rect spos;
                if (sprite_positions){
                    spos.x=sprite_x[id];
                    spos.y=sprite_y[id];
                }
                else{
                    spos.x=wpos.x;
                    spos.y=wpos.y;
                }
                spos.w=overlaySurfaces[id]->w;
                spos.h=overlaySurfaces[id]->h;
                EDL_BlendSurface(overlaySurfaces[id],0,AllSurface,&spos);
                // Blit the sprite into the widget surface at the same
                // offset so the steady-state widget render matches the
                // transit composition pixel for pixel
                SDL_Rect wofs;
                wofs.x=spos.x-wpos.x;
                wofs.y=spos.y-wpos.y;
                wofs.w=spos.w;
                wofs.h=spos.h;
                overlay[id]->Blit(overlaySurfaces[id],0,&wofs);
                if (prev_overlaySurfaces[id])
                    EDL_BlendSurface(prev_overlaySurfaces[id],0,prev_AllSurface,&spos);
            }
        }


		EDLTexture *gTexture1=EDL_CreateTexture(prev_AllSurface->w,prev_AllSurface->h);
        EDLTexture *gTexture2=EDL_CreateTexture(AllSurface->w,AllSurface->h);

        gTexture1->lockTexture();
        gTexture1->copyPixels( prev_AllSurface->pixels, prev_AllSurface->pitch, prev_AllSurface->h );
        gTexture1->unlockTexture();

        if (!effect)
        {
             gTexture2->lockTexture();
             gTexture2->copyPixels( AllSurface->pixels, AllSurface->pitch, AllSurface->h );
             gTexture2->unlockTexture();
        }

        if(!start && Duration){
		// Start effect
            LogVerbose("SDL_GetTicks();%dmS",Duration);
            start=SDL_GetTicks();
        }
        else
            while(!quit){
            SDL_SetRenderDrawColor(EDLRenderer,0,0,0,255);
            SDL_RenderClear(EDLRenderer);
            Uint32 now=SDL_GetTicks();

			// Move one step
			double progress=(now-start)/(double)Duration;
            progress=255-(EDL_HANNING(progress,2)*255);

            if (transit_mask && transit_maskcount){
                // PC wipe: reveal through the mask's stage frames.
                // progress counts down from 255 (start) to 0 (end);
                // map it onto the stage array
                int stage=transit_maskcount-1-
                    (int)((progress/255.0)*(transit_maskcount-1)+0.5);
                if(stage<0) stage=0;
                if(stage>=transit_maskcount) stage=transit_maskcount-1;
                EDL_setupImageAlpha(AllSurface,transit_mask[stage],
                        (Uint8)EDL_LIMIT(progress,0x00,0xFF));
                gTexture2->lockTexture();
                gTexture2->copyPixels( AllSurface->pixels, AllSurface->pitch, AllSurface->h );
                gTexture2->unlockTexture();
            }
            else if (!effect)
            {
                gTexture2->setAlpha((Uint8)EDL_LIMIT(progress,0x00,0xFF));
            }
            else
            {
                EDL_setupImageAlpha(AllSurface,effect,(Uint8)EDL_LIMIT(progress,0x00,0xFF));
                gTexture2->lockTexture();
                gTexture2->copyPixels( AllSurface->pixels, AllSurface->pitch, AllSurface->h );
                gTexture2->unlockTexture();
            }

            gTexture1->render(0,0);
            gTexture2->render(0,0);
            textview->Render();
            SDL_RenderPresent(EDLRenderer);

            if(now>=start+Duration){
                gTexture1->free();
                gTexture2->free();
                gTexture1 = 0;
                gTexture2 = 0;
                if(backgroudSurface && bg_layer_enabled)
                    display->Blit(backgroudSurface,0);


                if (aniSurface)
                {
                        // Persistent layer: ONLY the masked LMM heroine
                        // sprite survives the transition (the next
                        // char_data/ANM tick recomposes it in place).
                        // Unmasked tracks (mainan menu art, CP table
                        // graphics) are one-shot CP-era passengers:
                        // they ride THIS transition onto the display
                        // and are freed right here. Keeping them
                        // around made the menu outlive MAINMENU -
                        // S_001 has no OP49, so every load_bg transit
                        // re-blitted the menu over the new scene
                        // (user-visible: title menu stuck over the
                        // running game's textbox in LMM and CP).
                        // Keeping them around made the menu outlive
                        // MAINMENU - S_001 has no OP49, so every
                        // load_bg transit re-blitted the menu over the
                        // new scene (user-visible: title menu stuck
                        // over the running game's textbox in LMM and
                        // CP).
                        // the masked heroine re-blit is CENTERED,
                        // matching ComposeSpriteFrame - the former
                        // rectless Blit(aniSurface,0) stamped a second
                        // copy at (0,0), so two Mari sprites were on
                        // screen (left stale + right animating).
                        if(anim_data && anim_data->masked){
                                SDL_Rect apos={(display->GetWidth()-aniSurface->w)/2,0,
                                                aniSurface->w,aniSurface->h};
                                display->Blit(aniSurface,0,&apos);
                        }
                        else{
                                display->Blit(aniSurface,0);
                                SDL_FreeSurface(aniSurface);
                                aniSurface=0;
                        }
                }

                if (prev_aniSurface)
                {
                        SDL_FreeSurface(prev_aniSurface);
                        prev_aniSurface=0;
                }

                for(int id=0;id<3;id++)
                {
                    if (prev_overlaySurfaces[id])
                    {
                        SDL_FreeSurface(prev_overlaySurfaces[id]);
                        prev_overlaySurfaces[id]=0;
                    }
                    if (overlaySurfaces[id]){
                        prev_overlaySurfaces[id] = EDL_CreateSurface(overlaySurfaces[id]->w,overlaySurfaces[id]->h);
                        EDL_BlendSurface(overlaySurfaces[id],0,prev_overlaySurfaces[id],0);
                        SDL_FreeSurface(overlaySurfaces[id]);
                        overlaySurfaces[id]=0;
                    }
                }

                SDL_FreeSurface(AllSurface);
                SDL_FreeSurface(prev_AllSurface);
                SDL_FreeSurface(effect);
                effect=0;
                clearOverlays = false;
                quit =true;
            }
        }
    }
    LogVerbose("SetTransitEnd");
}

/*! Add animation
 */
bool EngineWill::OP4B(){
	Uint8 id=GETBYTE(script->buffer+script->index+0);
	Uint16 x=GETWORD(script->buffer+script->index+1);
	Uint16 y=GETWORD(script->buffer+script->index+3);
	Uint16 time=GETWORD(script->buffer+script->index+5);
	Uint16 alpha=GETWORD(script->buffer+script->index+9);
	script->index+=12;
	LogVerbose("ADD ANIMATION:%d:%d:%d:%d:%d",id,x,y,time,alpha);
	return false;
}

/*! Play animation
 */
bool EngineWill::OP4C(){
	//Uint8 skippable=GETBYTE(script->buffer+script->index+0);
	script->index++;
	LogVerbose("PLAY ANIMATION");
	return true;
}

/*! Load effect
 */
bool EngineWill::OP4D(){
	Uint8 kind=GETBYTE(script->buffer+script->index+0);
	Uint8 duration=GETBYTE(script->buffer+script->index+1);
	Uint16 factor=GETWORD(script->buffer+script->index+2);
	script->index+=5;
	if(kind==1){
		LogTest("EFFECT:QUAKE:%dx%d",duration,factor);
	}
	else if(kind==2){
		LogTest("EFFECT:HEAT:%dx%d",duration,factor);
	}
	else{
		LogError("Unknown effect: %d",kind);
	}
	return true;
}

/*! Disable animation in table
 */
bool EngineWill::OP4F(){
	// PC case 0x4F: "4F <u8 layer> <u8 slot> <u8 v> <u8 0>" - stops the
	// (layer,slot) track: active=0, the "shifted" render flag cleared,
	// and the layer-dirty flag armed so the sprite recomposes once.
	// Story scripts never address the sprite layers with it (BGMRST and
	// friends use it on layer-0 menu tracks), but implement it properly
	// so the semantics hold if they ever do.
	Uint8 layer=GETBYTE(script->buffer+script->index+0);
	Uint8 slot=GETBYTE(script->buffer+script->index+1);
	//Uint8 v=GETBYTE(script->buffer+script->index+2);
	script->index+=4;
	if(anim_data && anim_data->masked && (layer==1 || layer==2)){
		// Sprite-layer stop: freeze the composed frame in place (the PC
		// keeps drawing the last frame after the track dies) and retire
		// the player if the running track is the one addressed
		if(anim_data->active_slot==slot){
			anim_data->playing=0;
		}
		// A stop record addressing the voice-armed slot kills that
		// player too (PC: same active/kill flag block, one per track)
		if(anim_data->voice_slot==slot){
			anim_data->voice_playing=0;
		}
	}
	else if(anim_data && layer==0){
		// Menu/table track: historic visibility semantics
		if(slot<100){
			anim_data->visible[slot]=false;
		}
		// the MAINMENU new-game branch fires "4F 00 00..05"
		// (stop every menu track) between OP47(0) and the OP4A
		// transit - the PC compositor drops the menu art from the
		// transition right there, so the transit dissolves the menu
		// INTO BLACK (the background layer is already detached).
		// The port's SetTransit still composed the stale aniSurface
		// menu snapshot into BOTH transit frames, leaving the menu
		// visible under the S_001 skip prompt (user report: "Хотите
		// пропустить открытие?" over the menu instead of black).
		// Retire the menu composition with the track stop.
		if(aniSurface){
			SDL_FreeSurface(aniSurface);
			aniSurface=0;
		}
		if(prev_aniSurface){
			SDL_FreeSurface(prev_aniSurface);
			prev_aniSurface=0;
		}
		LogVerbose("OP4F: menu composition retired (layer 0, slot %d)",slot);
	}
	return false;
}

/*! Load table
 *
 *  Loads table_data which contains graphics for GUI and menues
 */
bool EngineWill::OP50(){
	aString text;
	while(script->buffer[script->index]){
		text+=script->buffer[script->index++];
	}
	script->index++;
	LogVerbose("Loading Will table: %s",text.c_str());
	if(table_data){
		if(table_data->surface){
			SDL_FreeSurface(table_data->surface);
		}
		delete table_data;
	}
	table_data=LoadTable(text);
	if(!table_data){
		LogError("Will table not found: %s",text.c_str());
	}
	return false;
}

/*! Select table item (From table_data)
 */
bool EngineWill::OP51(){
	Uint16 flag_click=GETWORD(script->buffer+script->index+0);
	Uint16 flag_kind=GETWORD(script->buffer+script->index+2);
	selection->SetVisible(false);
	textview->SetVisible(false);
	table_varclick=flag_click;
	table_varkind=flag_kind;
	state=WILLSTATE_GUI;
	LogTest("Will GUI: waiting clicks (click=var%d, kind=var%d)",
				flag_click,flag_kind);
#ifdef IKURADROID_AUTODRIVE
	// TEMPORARY test hook: print the click-zone map of the armed table
	// so headless runs can aim the synthetic clicks (the table is an
	// image whose byte at a point is the zone id a click there reports).
	// One pass, one line per zone. The armed script's buffer is dumped
	// alongside, so the runtime bytes can be decoded offline.
	if(getenv("IKURADROID_AUTODRIVE") && table_data && table_data->surface){
		{
			char fn[256];
			snprintf(fn,sizeof(fn),"scriptdump_%s.bin",script->name.c_str());
			FILE *f=fopen(fn,"wb");
			if(f){
				fwrite(script->buffer,1,script->length,f);
				fclose(f);
			}
		}
		SDL_Surface *s=table_data->surface;
		int minx[256],miny[256],maxx[256],maxy[256];
		long cnt[256];
		for(int i=0;i<256;i++){
			minx[i]=miny[i]=maxx[i]=maxy[i]=-1;
			cnt[i]=0;
		}
		if(SDL_MUSTLOCK(s)){
			SDL_LockSurface(s);
		}
		for(int y=0;y<s->h;y++){
			Uint8 *row=static_cast<Uint8*>(s->pixels)+y*s->pitch;
			for(int x=0;x<s->w;x++){
				int zone=row[x*s->format->BytesPerPixel];
				if(zone){
					if(cnt[zone]==0){
						minx[zone]=maxx[zone]=x;
						miny[zone]=maxy[zone]=y;
					}
					else{
						if(x<minx[zone])minx[zone]=x;
						if(x>maxx[zone])maxx[zone]=x;
						if(y<miny[zone])miny[zone]=y;
						if(y>maxy[zone])maxy[zone]=y;
					}
					cnt[zone]++;
				}
			}
		}
		if(SDL_MUSTLOCK(s)){
			SDL_UnlockSurface(s);
		}
		for(int i=1;i<256;i++){
			if(cnt[i]){
				LogTest("Will GUI zone map: id=%d rect=(%d,%d)-(%d,%d) px=%ld center=(%d,%d)",
					i,minx[i],miny[i],maxx[i],maxy[i],cnt[i],
					(minx[i]+maxx[i])/2,(miny[i]+maxy[i])/2);
			}
		}
	}
#endif
	script->index+=5;
	return true;
}

/*! Delay sound (Ignored)
 */
bool EngineWill::OP52(){
	//Uint16 delay=GETWORD(script->buffer+script->index+0);
	//LogTest("Delay sound:%d",delay);
	script->index+=2;
	return false;
}

/*! \brief Load the transition wipe mask (OP54)
 *
 *  PC (vm_op_table case 0x54): "54 [name]" loads name+".msk"
 *  from CHIP.ARC into the transition engine (dword_45F408) - the
 *  per-pixel wipe pattern the next OP4A transition reveals
 *  through. LMM's splash uses BR_MASK plus the R1/R2 ring wipes;
 *  heroine-specific scene wipes (AYA_A, MARI_A...) live in the
 *  same MSK group. The blobs are WIPF files whose frames are the
 *  wipe's progressive stages (BR_MASK: 8 frames).
 *
 *  The historic handler loaded only frame 0 through
 *  LoadMaskedImage and fed it to SetTransit as a static alpha
 *  ramp - a hard cut for most patterns. The port now decodes the
 *  whole stage array; SetTransit walks it by progress.
 */
bool EngineWill::OP54(){
	aString text;
	while(script->buffer[script->index]){
		text+=script->buffer[script->index++];
	}
	script->index++;

	// Drop any previously armed wipe
	if(transit_mask){
		for(int i=0;transit_mask[i];i++){
			SDL_FreeSurface(transit_mask[i]);
		}
		delete [] transit_mask;
		transit_mask=0;
		transit_maskcount=0;
	}
	RWops *blob=LoadOther(text,"msk");
	if(blob){
		SDL_Surface **frames=CWill::wipa(blob);
		delete blob;
		if(frames && frames[0]){
			int count=0;
			while(frames[count]){
				count++;
			}
			transit_mask=frames;
			transit_maskcount=count;
			LogVerbose("Wipe mask %s: %d stages",text.c_str(),count);
		}
		else if(frames){
			delete [] frames;
		}
	}

	// Keep the legacy static effect fallback for single-frame masks
	if(effect){
		SDL_FreeSurface(effect);
		effect=0;
	}
	if(!transit_mask){
		if((effect=LoadMaskedImage(text))){
			LogVerbose("Loaded effect image:%s",text.c_str());
		}
		else{
			LogError("Failed to load effect:%s",text.c_str());
		}
	}
	return false;
}

/*! \brief Disarm the transition wipe mask (OP55)
 *
 *  PC (opcode_dispatch case 0x55, IDA pseudocode): free the
 *  armed mask (dword_45F408) and zero its 0x18-byte descriptor
 *  block (dword_45F404) - the next transition falls back to the
 *  plain alpha crossfade. BRAND arms BR_MASK for its ring splash
 *  wipe and clears it right after with "55"; the historic port had
 *  no handler, so the mask stayed armed for EVERY later transition
 *  of the session - user-visible: the ring-shaped splash pattern
 *  stamped over the skip transition and every scene change after
 *  the game start.
 */
bool EngineWill::OP55(){
	script->index+=1;
	if(transit_mask){
		for(int i=0;transit_mask[i];i++){
			SDL_FreeSurface(transit_mask[i]);
		}
		delete [] transit_mask;
		transit_mask=0;
		transit_maskcount=0;
		LogVerbose("Wipe mask cleared");
	}
	if(effect){
		SDL_FreeSurface(effect);
		effect=0;
	}
	return false;
}

/*! Play video
 */
bool EngineWill::OP61(){
	//Uint8 stoppable=GETBYTE(script->buffer+script->index+0);
	script->index++;
	aString text;
	while(script->buffer[script->index]){
		text+=script->buffer[script->index++];
	}
	script->index++;
	LogVerbose("Loading video: %s",text.c_str());
    PlayVideo(text);
	//QueueVideo(text);
	return true;
}

//!/////////////////////////////////////////////////////////////////////////////
bool EngineWill::OP70()
{
    script->index-=1;
	aString text;
	while(script->buffer[script->index]){
		text+=script->buffer[script->index++];
	}
	script->index++;
	LogTest("play se= %s",text.c_str() );

	Uint8 channel=1;//GETBYTE(script->buffer+script->index+0);
	Uint8 repeat=0;//GETBYTE(script->buffer+script->index+1);
	PlaySound(text,channel,repeat);
	//PlayMusic(text);
	return true;
}

//!//////////////////////////////////////////////////////////////////////////////

/*! Show character info (Not supported)
 */
bool EngineWill::OP64(){
	//Uint8 index=GETBYTE(script->buffer+script->index+0);
	//Uint8 size=GETBYTE(script->buffer+script->index+1);
	//Uint8 rotation=GETBYTE(script->buffer+script->index+2);
	script->index+=4;
	LogTest("Show character info");
	return false;
}

/*! Set background size and position
 */
bool EngineWill::OP68(){
	//Sint16 size=GETBYTE(script->buffer+script->index+0);
	//Sint16 xbase=GETBYTE(script->buffer+script->index+2);
	//Sint16 ybase=GETBYTE(script->buffer+script->index+4);
	script->index+=7;
	return false;
}


/*! Delay execution
 */
bool EngineWill::OP82(){
	Uint16 delay=GETWORD(script->buffer+script->index+0);
	script->index+=3;
	LogTest("OP82:DELAY:%d",delay);
	SDL_Delay(delay);
	return true;
}

/*! Load game
 */
bool EngineWill::OP83(){
	script->index++;
	EventGameDialog(VD_LOAD);
	return true;
}

/*! New game
 */
bool EngineWill::OP84(){
	script->index++;
LogTest("OP84:NEW:SAVE");
	return true;
}

/*! Configuration screen
 */
bool EngineWill::OP8B(){
	script->index++;
	EventGameDialog(VD_OPTIONS);
	return true;
}

/*! Quick load (Autoload save 998)
 */
bool EngineWill::OPE2(){
	script->index++;
	EventLoad(998);
	return false;
}

/*! Text ...
 */
bool EngineWill::OPB6(){
	Uint16 id=GETWORD(script->buffer+script->index+0);
	script->index+=2;
	aString text;
	while(script->buffer[script->index]){
		text+=script->buffer[script->index++];
	}
	script->index++;
	LogTest("OPB6:%d:%s",id,text.c_str());
	return false;
}


/*! End of file
 */
bool EngineWill::OPFF(){
	LogTest("END OF FILE");
	return true;
}

/*! Unknown OP
 */
bool EngineWill::OPXX(int Length){
	script->index+=Length;
	return false;
}

/*! Skip unknown opcode with a trailing name string; used for the
 *  LMM speaker-label family (0x0D/0x11/0x12: <u8> <name\0>)
 */
bool EngineWill::OPXXName(int Length){
	script->index+=Length;
	while(script->index<script->length && script->buffer[script->index]){
		script->index++;
	}
	if(script->index<script->length){
		script->index++;
	}
	return false;
}


