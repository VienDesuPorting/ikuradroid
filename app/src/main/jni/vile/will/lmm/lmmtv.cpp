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
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "littlemaid.h"
#include "lmmtv.h"

LMMTextview::LMMTextview(LittleMyMaid *Engine) : Textview(Engine) {
        SDL_Rect rect;
        bar=0;
        bar_fill=0;
        bar_maxw=0;
        last_fill=-1;

        // "SELECT" caption: the PC original prints it in plain white
        // at (111,7), directly onto the translucent window and without
        // any plate graphic (measured off a reference screenshot). It
        // is shown through PrintSelectTitle() while choices are shown
        select=new Printer(111,7,260,22);
        select->SetVisible(false);
        AddWidget(select);

        // winbase0.wip frame 0 carries the whole dialog chrome (points bar,
        // translucent body, RECORD/OPEN/STATUS buttons) and winbase0.msk is
        // its 8bpp transparency mask (body=128, chrome=255). LoadMaskedAnimation
        // merges the two exactly like Critical Point does.
        //
        // NB: winip0.msk looks similar but is NOT an alpha mask - it is the
        // mouse clickmap of the dialog window (pixel values are button zone
        // ids 0/1/2/7). Merging it into the alpha channel used to make the
        // whole dialog ~99% transparent, i.e. invisible while the text printer
        // kept drawing straight onto the background.
        SDL_Surface **winbase=Engine->LoadMaskedAnimation("winbase0");

        // The WIPF header stores the on-screen position of every frame; for
        // the LMM build the background frame sits at (0,0) covering the top
        // 145 pixels of the screen - matching the PC original where the
        // dialog window is docked under the top screen edge
        if(winbase){
                for(int i=0;winbase[i];i++){
                        if(Engine->GetImagePosition("winbase0",i,&rect)){
                                if(i==LMMTV_BACKGROUND){
                                        SetTextPosition(18,28,505,100);
                                        MoveDialog(rect.x,rect.y);
                                        Resize(rect.w,rect.h);
                                        Set(winbase[i]);
                                }
                                if(i==LMMTV_POINTS_BAR){
                                        // POINTS gauge fill: winbase0 frame 15 is a
                                        // 252x14 vertical gradient (no segments, no
                                        // digits - pixel-audited against Chip.arc).
                                        // The PC engine composites it clipped to the
                                        // current score/cap ratio; the gauge itself is
                                        // part of the frame 0 chrome (a recessed track)
                                        // so only the moving fill edge is dynamic.
                                        // Digits are NOT drawn here: the PC original
                                        // prints numbers only on the status panel
                                        // (STATUS.WIP rows with the stsnum glyph tiles),
                                        // never inside the dialog bar.
                                        bar=new Widget(rect.x,rect.y,rect.w,rect.h);
                                        bar->Blit(winbase[i]);
                                        AddWidget(bar);
                                        bar_maxw=rect.w;
                                        // Keep the full-resolution fill sprite aside:
                                        // Widget::Blit would clamp it to the live rect
                                        // every refresh, and the rect shrinks as the
                                        // score drops
                                        bar_fill=SDL_ConvertSurfaceFormat(
                                                        winbase[i],
                                                        SDL_PIXELFORMAT_ARGB8888,0);
                                }
                        }
                        SDL_FreeSurface(winbase[i]);
                }
                delete [] winbase;
        }
}

LMMTextview::~LMMTextview(){
        if(bar_fill){
                SDL_FreeSurface(bar_fill);
        }
}

/*! \brief Clips the gauge fill to the live score ratio
 *
 *  RE of Maid.exe (bar renderer 0x408db0): the dialog POINTS bar
 *  reads the global points pool var[0x7CF] (WORD 0x69970e in the
 *  register file), clamps it to 0..100 and fills value*(width-2)/100
 *  pixels of the winbase0 frame-15 gradient. The scripts drive this
 *  var everywhere (S_001 =100, S_006 -=5 after the punks flee, 675
 *  CALC records across 434 scripts); RefreshPoints() re-clips on
 *  every printed line so mid-scene drops show up immediately. The
 *  PC also animates the fill edge toward the new value and plays
 *  SE p_up/p_down on changes; the port sets the fill directly (the
 *  armed-pixel lerp of the original converges within a frame).
 */
void LMMTextview::RefreshPoints(){
        if(!bar || !bar_fill || !bar_maxw){
                return;
        }
        LittleMyMaid *engine=(LittleMyMaid*)this->engine;
        int v=engine->GetVar(LMMVAR_POINTS_TRACKED);
        if(v<0){
                v=0;
        }
        if(v>100){
                v=100;
        }
        if(v==last_fill){
                return;
        }
        last_fill=v;

        // Redraw the widget from the pristine fill sprite, clipped
        int w=(bar_maxw*v)/100;
        SDL_Rect src={0,0,w,bar_fill->h};
        bar->Free();
        if(w>0){
                bar->Blit(bar_fill,&src,0);
        }
        // The remaining track stays as the chrome of frame 0 which the
        // textview background already shows through the widget
}

void LMMTextview::PrintText(uString Title,uString Text){
        // LMM has no dedicated nameplate: the PC original prints the
        // speaker caption as the first line of the message body (the
        // "[" "]" brackets are part of the script string itself - see
        // the say records in the decompiled S_004/S_008). The historic
        // header printer targeted winbase0 frame 25, which does not
        // exist in the LMM build (16 frames), so the caption silently
        // vanished; fold it into the text flow instead.
        uString newstring=Title;
        newstring+="\n";
        newstring+=Text;
        RefreshPoints();
        Textview::PrintText(newstring);
}

void LMMTextview::PrintText(uString Text){
        // No speaker caption on plain narration lines: keep the window
        // body clean (the say path folds its caption in PrintText above)
        RefreshPoints();
        Textview::PrintText(Text);
}

void LMMTextview::PrintSelectTitle(){
        if(select){
                select->Clear();
                select->Print("SELECT",0);
                select->SetVisible(true);
        }
}

void LMMTextview::HideSelectTitle(){
        if(select){
                select->SetVisible(false);
        }
}

