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

#include "idisplay.h"

IkuraDisplay::IkuraDisplay(int Width,int Height) : Hotspot(){
	// Configure size
	Resize(Width,Height);

	// Preset hotspot data
	spots=new Group(0);
	hitmap=0;
	defkey=-1;
	selected=-1;
	result=-1;
	target=0;

	// Unset graphics
	isurface[0]=EDL_CreateSurface(Width,Height);
	for(int i=1;i<GBSIZE;i++){
		isurface[i]=0;
	}
}

IkuraDisplay::IkuraDisplay(SDL_Rect Pos) : Hotspot(Pos){
	// Preset hotspot data
	spots=new Group(0);
	hitmap=0;
	defkey=-1;
	selected=-1;
	result=-1;
	target=0;

	// Unset graphics
	isurface[0]=EDL_CreateSurface(Pos.w,Pos.h);
	for(int i=1;i<GBSIZE;i++){
		isurface[i]=0;
	}
}

IkuraDisplay::~IkuraDisplay(){
	// Remove hotspot data
	delete spots;
	if(hitmap){
		SDL_FreeSurface(hitmap);
	}

	// Free graphics
	for(int i=0;i<GBSIZE;i++){
		if(isurface[i]){
			SDL_FreeSurface(isurface[i]);
		}
	}
}

void IkuraDisplay::SetTarget(int Index){
	target=Index;
}

bool IkuraDisplay::Save(Savegame *File){
	Uint32 count=0;
	for(int i=0;i<GBSIZE;i++){
		if(isurface[i]){
			uString name=EDL_Format("display-%d",i);
			File->SaveSurface(name,isurface[i]);
			count++;
		}
	}
	File->SaveUint32("display-size",count);
	return true;
}

bool IkuraDisplay::Load(Savegame *File){
	for(int i=0;i<GBSIZE;i++){
		if(isurface[i]){
			SDL_FreeSurface(isurface[i]);
			isurface[i]=0;
		}
		SDL_Surface *tmpsurface=0;
		uString name=EDL_Format("display-%d",i);
		if(File->LoadSurface(name,&tmpsurface)){
			isurface[i]=tmpsurface;
		}
	}
	if(isurface[target]){
		Blit(isurface[target]);
	}
	return isurface[target];
}

bool IkuraDisplay::FocusEnter(){
	Refresh();
	return true;
}

bool IkuraDisplay::FocusLeave(){
	// A cancelled live touch drops the widget focus: the hovered
	// spot must not survive the gesture (menu/cancel swipes,
	// second finger and system cancels all land here).
	selected=-1;
	Refresh();
	return true;
}

/*! \brief Handles input test for hitmap
 *  \param X coordinate relative to native resolution
 *  \param Y coordinate relative to native resolution
 *  \return True if hitmap gobbled the input
 */
bool IkuraDisplay::TestMouse(int X,int Y){
	bool retval=false;
	if(hitmap){
		 // Find hotspots in preloaded hitmap
		Uint8 *pixel = static_cast<Uint8*>(hitmap->pixels)+
		(Y*hitmap->pitch)+(X*hitmap->format->BytesPerPixel);
		if(pixel[1]!=0xFF){
			retval=true;
		}
	}
	else{
		// Find hotspot represented by widgets
		retval=spots->GetWidget(X,Y);
	}
	return retval;
}

/*! \brief Retrieves the hotspot id under the given position
 *  \param X coordinate relative to native resolution
 *  \param Y coordinate relative to native resolution
 *  \return Hotspot id or -1 when the position is outside every hotspot
 */
int IkuraDisplay::SpotAt(int X,int Y){
	if(hitmap){
		 // Find hotspots in preloaded hitmap
		if(X>=0 && Y>=0 && X<hitmap->w && Y<hitmap->h){
			Uint8 *pixel = static_cast<Uint8*>(hitmap->pixels)+
			(Y*hitmap->pitch)+(X*hitmap->format->BytesPerPixel);
			if(pixel[1]!=0xFF){
				return pixel[1];
			}
		}
	}
	else{
		// Find hotspot represented by widgets
		Widget *wptr=spots->GetWidget(X,Y);
		if(wptr){
			return wptr->GetTag();
		}
	}
	return -1;
}

/*! \brief Tracks the pointer across the hotspots
 *
 *  IG reports this state as the hovered item while the scripts keep
 *  polling, which is what paints the alternate menu graphics on the
 *  PC originals. Moving off every hotspot clears the selection so a
 *  stale id can not keep a highlight alive.
 */
bool IkuraDisplay::MouseMove(int X,int Y){
	selected=SpotAt(X,Y);
	return selected!=-1;
}

/*! \brief Presses a hotspot (hover only)
 *
 *  Touch presses emulate the leading mouse motion of a PC click: the
 *  pressed hotspot becomes the hovered selection while the actual
 *  activation is deferred to MouseLeftUp, so scripts get one or more
 *  IG polls showing the hover state before the click flag arrives.
 */
bool IkuraDisplay::MouseLeftDown(int X,int Y){
	selected=SpotAt(X,Y);
	return selected!=-1;
}

/*! \brief Releases a hotspot
 *
 *  The click is committed only when the finger is released over a
 *  hotspot, mirroring how a PC click ends inside the pressed item.
 *  Releasing elsewhere just drops the hover state.
 */
bool IkuraDisplay::MouseLeftUp(int X,int Y){
	selected=SpotAt(X,Y);
	if(selected!=-1){
		result=selected;
		return true;
	}
	return false;
}

bool IkuraDisplay::KeyDown(SDL_Keycode Key){
LogError("KeyDown");

	bool retval=false;
	if(KEY_DIRECTION(Key)){
		retval=true;
		if(selected<0){
			// Set default key selection
			selected=defkey;
			Refresh();
		}
		else{
			// Map next selection
			//keymap.SetUint8(Index,Key,Next);
			int s=selected;
			switch(Key){
				case SDLK_LEFT:		s=keymap.GetUint8(s,2); 	break;
				case SDLK_UP:		s=keymap.GetUint8(s,0); 	break;
				case SDLK_RIGHT:	s=keymap.GetUint8(s,3); 	break;
				case SDLK_DOWN:		s=keymap.GetUint8(s,1); 	break;
				default:										break;
			}
			LogTest("Mapped keyboard %d -> %d",selected,s);
			if(s!=selected){
				selected=s;
				Refresh();
			}
		}
	}
	else if(KEY_ACTION_OK(Key)){
		if(selected>=0){
			result=selected;
			retval=true;
		}
	}
	return retval;
}

/*! \brief Gets pointer to internal surface
 *  \param Index Index of internal surface
 *  \return Pointer to internal surface
 *
 *  Do NOT free the returned surface as it is managed my the display class!
 */
SDL_Surface *IkuraDisplay::GetSurface(int Index){
	SDL_Surface *retval=0;
	if(Index>=0 && Index<GBSIZE && isurface[Index]){
		retval=isurface[Index];
	}
	return retval;
}

int IkuraDisplay::GetSelected(bool Unset){
	int retval=selected;
	if(Unset){
		selected=-1;
		result=-1;
	}
	return retval;
}

int IkuraDisplay::GetResult(bool Unset){
	int retval=result;
	if(Unset){
		// Consume the click only. The hovered spot is the pointer
		// state and must survive the click: menu scripts (Snow
		// Sakura's title) poll IG once for the click flag, then
		// poll again before dispatching the button, and the second
		// poll reads the hover to pick the handler. Erasing the
		// hover here dropped the spot id between the two polls and
		// every menu tap fell through as if nothing was touched.
		result=-1;
	}
	return retval;
}

void IkuraDisplay::SetKeyDefault(int Index){
	defkey=Index;
}

void IkuraDisplay::SetKeyMap(int Index,int Key,int Next){
	keymap.SetUint8(Index,Key,Next);
}

void IkuraDisplay::SetMap(SDL_Surface *Hitmap){
	if(hitmap){
		SDL_FreeSurface(hitmap);
	}
	hitmap=EDL_CopySurface(Hitmap,0);
}

void IkuraDisplay::SetSpot(int Index,SDL_Rect Area){
	SetSpot(Index,Area.x,Area.y,Area.w,Area.h);
}

void IkuraDisplay::SetSpot(int Index,int X,int Y,int W,int H){
	if(Index>=0){
		DropSpot(Index);
		Hotspot *wptr=new Hotspot();
		wptr->Move(X,Y);
		wptr->Resize(W,H);
		wptr->SetTag(Index);
		// Group::GetWidget scans from the top of the list and
		// AddWidget's default inserts at the top, so the last
		// defined hotspot would win every overlap. Scripts define
		// their catch-all regions (a full-screen "hover nothing"
		// spot) after the real buttons, so the lookup must follow
		// the definition order: append to the bottom and let the
		// first defined hotspot claim the pointer.
		spots->AddWidget(wptr,-1);
	}
}

void IkuraDisplay::DropSpot(int Index){
	if(Index>=0){
		int cnt=0;
		Widget *wptr=spots->GetWidget(cnt++);
		while(wptr){
			if(wptr->GetTag()==(unsigned int)Index){
				spots->DestroyWidget(wptr);
				break;
			}
			wptr=spots->GetWidget(cnt++);
		}
	}
}

void IkuraDisplay::DropMap(){
	SetMap(NULL);
}

void IkuraDisplay::Clear(){
	int cnt=0;
	Widget *wptr=spots->GetWidget(cnt++);
	while(wptr){
		spots->DestroyWidget(wptr);
		wptr=spots->GetWidget(cnt++);
	}
	// A stale hover/click pair would feed the next IG poll a phantom
	// selection, so a full clear resets the tracked input state too
	selected=-1;
	result=-1;
}

/*! \brief Loads a named resource into specified buffer
 *  \param Index Destination buffer index
 *  \param Resource Graphic resource to load
 */
void IkuraDisplay::SetSurface(int Index,SDL_Surface *Surface){
	if(Index>=0 && Index<GBSIZE && Surface){
		// Load to one of the background buffers
		if(isurface[Index]){
			SDL_FreeSurface(isurface[Index]);
		}
		isurface[Index]=EDL_CopySurface(Surface,0);

		// Copy to display
		if(Index==target){
			Blit(isurface[Index]);
		}
	}
}

/*! \brief Configures the specified buffer surface
 *  \param Index Destination buffer index
 *  \param Width Width of the destination buffer
 *  \param Height Height of the destination buffer
 */
void IkuraDisplay::SetSurface(int Index,int Width,int Height){

	if(Index>0 && Index<GBSIZE){
		if(isurface[Index]){
			SDL_FreeSurface(isurface[Index]);
		}
		isurface[Index]=EDL_CreateSurface(Width,Height);
	}

}

/*! \brief Blits a vram surface to another
 *  \param SIndex Source vram index
 *  \param SRect Rectangle to copy from source
 *  \param DIndex Destination vram index
 *  \param DRect Destination rectangle
 */
void IkuraDisplay::BlitSurface(int SIndex,
		SDL_Rect *SRect,int DIndex,SDL_Rect *DRect){
	if(SIndex<GBSIZE && DIndex<GBSIZE && isurface[SIndex]){
		// Assert surfaces
		if(!isurface[DIndex]){
			isurface[DIndex]=EDL_CreateSurface(pos.w,pos.h);
		}

		// Assert minimum size for destination
		SDL_Rect trect={0,0,isurface[DIndex]->w,isurface[DIndex]->h};
		if(DRect){
			trect.x=DRect->x;
			trect.y=DRect->y;
			trect.w=DRect->w;
			trect.h=DRect->h;
		}
		if(isurface[DIndex]->w<trect.w || isurface[DIndex]->h<trect.h){
			SDL_Surface *ts=EDL_CreateSurface(trect.x+trect.w,trect.y+trect.h);
			EDL_BlitSurface(isurface[DIndex],0,ts,0);
			SDL_FreeSurface(isurface[DIndex]);
			isurface[DIndex]=ts;
		}

		// Perform blit
		EDL_BlitSurface(isurface[SIndex],SRect,isurface[DIndex],&trect);

		// Blend to display
		if(DIndex==target){
			Blit(isurface[DIndex]);
		}
	}
	else{
		LogError("Invalid blit: %d -> %d",SIndex,DIndex);
	}
}

void IkuraDisplay::BlendSurface(int SIndex,
		SDL_Rect *SRect,int DIndex,SDL_Rect *DRect){
	if(SIndex<GBSIZE && DIndex<GBSIZE && isurface[SIndex]){
		// Assert surfaces
		if(!isurface[DIndex]){
			isurface[DIndex]=EDL_CreateSurface(pos.w,pos.h);
		}

		// Assert minimum size for destination
		SDL_Rect trect={0,0,isurface[DIndex]->w,isurface[DIndex]->h};
		if(DRect){
			trect.x=DRect->x;
			trect.y=DRect->y;
			trect.w=DRect->w;
			trect.h=DRect->h;
		}
		if(isurface[DIndex]->w<trect.w || isurface[DIndex]->h<trect.h){
			SDL_Surface *ns=EDL_CreateSurface(trect.x+trect.w,trect.y+trect.h);
			EDL_BlitSurface(isurface[DIndex],0,ns,0);
			SDL_FreeSurface(isurface[DIndex]);
			isurface[DIndex]=ns;
		}

		// Perform blit
		EDL_BlendSurface(isurface[SIndex],SRect,isurface[DIndex],DRect);

		// Copy to diplay
		if(DIndex==target){
			Blit(isurface[DIndex]);
		}
	}
	else{
		LogError("Invalid blit: %d -> %d",SIndex,DIndex);
	}
}

/*! \brief Blends a vram surface onto another treating black as transparent
 *  \param SIndex Source vram index
 *  \param SRect Rectangle to copy from source
 *  \param DIndex Destination vram index
 *  \param DRect Destination rectangle
 *
 *  Identical to BlendSurface, but the source is mapped through a black
 *  colorkey first. This mirrors the original engine's transparent blit
 *  (GP cmd=1/21) for sources that carry no alpha channel (GGD 24bit):
 *  black pixels leave the destination intact, everything else is
 *  copied opaque. Sources with real per-pixel alpha (GGA 32bit) should
 *  use BlendSurface instead.
 */
void IkuraDisplay::BlendColorkeySurface(int SIndex,
		SDL_Rect *SRect,int DIndex,SDL_Rect *DRect){
	if(SIndex<GBSIZE && DIndex<GBSIZE && isurface[SIndex]){
		// Assert surfaces
		if(!isurface[DIndex]){
			isurface[DIndex]=EDL_CreateSurface(pos.w,pos.h);
		}

		// Assert minimum size for destination
		SDL_Rect trect={0,0,isurface[DIndex]->w,isurface[DIndex]->h};
		if(DRect){
			trect.x=DRect->x;
			trect.y=DRect->y;
			trect.w=DRect->w;
			trect.h=DRect->h;
		}
		if(isurface[DIndex]->w<trect.w || isurface[DIndex]->h<trect.h){
			SDL_Surface *ns=EDL_CreateSurface(trect.x+trect.w,trect.y+trect.h);
			EDL_BlitSurface(isurface[DIndex],0,ns,0);
			SDL_FreeSurface(isurface[DIndex]);
			isurface[DIndex]=ns;
		}

		// Map black to transparency and blend the mapped copy
		SDL_Surface *keyed=EDL_ColorkeySurface(isurface[SIndex],0,SRect);
		if(keyed){
			SDL_Rect srect={0,0,keyed->w,keyed->h};
			EDL_BlendSurface(keyed,&srect,isurface[DIndex],&trect);
			SDL_FreeSurface(keyed);
		}

		// Copy to display
		if(DIndex==target){
			Blit(isurface[DIndex]);
		}
	}
	else{
		LogError("Invalid keyed blend: %d -> %d",SIndex,DIndex);
	}
}


/*! \brief Fills a vram surface
 *  \param Index Destination vram buffer
 *  \param R Red color value (0-255)
 *  \param G Green color value (0-255)
 *  \param B Blue color value (0-255)
 */
void IkuraDisplay::FillSurface(int Index,Uint8 R,Uint8 G,Uint8 B){
	if(Index<GBSIZE){
		// Fill target
		if(!isurface[Index]){
			isurface[Index]=EDL_CreateSurface(pos.w,pos.h);
		}
		EDL_SetBox(isurface[Index],0,0,isurface[Index]->w,
				isurface[Index]->h,R,G,B,0xFF);

		// Fill display accordingly
		if(Index==target){
			Fill(R,G,B,0xFF);
		}
	}
}

/*
void IkuraDisplay::ShakeSurface(int Count,int X,int Y,int Duration){
	SDL_Rect srect={0,0,GetWidth(),GetHeight()};
	SDL_Rect erect={X,Y,srect.w,srect.h};
	for(int i=0;i<Count;i++){
		//AnimateWidget(new Slide(pos,display,srect,erect,Duration/2));
		//AnimateWidget(new Slide(pos,display,erect,srect,Duration/2));
	}
}

void IkuraDisplay::FadeSurface(int Source,
		SDL_Rect *Src,SDL_Rect *Dst,int Duration){
	if(Source>0 && Source<GBSIZE && isurface[Source]){
		// Get rects
		SDL_Rect src={0,0,isurface[Source]->w,isurface[Source]->h};
		SDL_Rect dst={0,0,isurface[0]->w,isurface[0]->h};
		if(Src){
			src=*Src;
		}
		if(Dst){
			dst=*Dst;
		}

		// Blit and fade
		if(isurface[0]){
			EDL_BlitSurface(isurface[Source],&src,isurface[0],&dst);
		}
		AnimateWidget(new Fade(dst,isurface[Source],src,Duration));
	}
}

void IkuraDisplay::FadeExternal(SDL_Surface *Source,
		SDL_Rect Src,SDL_Rect Dst,int Duration){
	if(isurface[0]){
		EDL_BlitSurface(Source,&Src,isurface[0],&Dst);
	}
	AnimateWidget(new Fade(Dst,Source,Src,Duration));
}
 */


