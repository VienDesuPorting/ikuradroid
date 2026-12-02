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

#ifndef _LMMTV_H_
#define _LMMTV_H_

#include "../../dialogs/textview.h"

#define LMMTV_BACKGROUND			0
#define LMMTV_POINTS_BAR					15	//!< POINTS gauge fill (252x14 @ 381,4)
// NB: LMM winbase0 carries 16 frames (640x145 body, buttons, gauge fill);
// there is NO frame-25 header plate - the PC original prints the speaker
// caption inside the text flow, so the nameplate printer was dropped

// Affection score variables (word_698770 indices; RE of the RU scripts):
// each heroine has a max cap and two score words; the caps are initialised
// to 100 in S_001 and decremented by scene logic, the scores are += / -=
// by the choice branch scripts (S_029AA: mayu_score += 10 etc)
#define LMMVAR_MAYU_MAX				0x07C6
#define LMMVAR_MAYU_SCORE			0x07C7
#define LMMVAR_MARI_MAX				0x07C9
#define LMMVAR_MARI_SCORE			0x07CA
#define LMMVAR_HINA_MAX				0x07CC
#define LMMVAR_HINA_SCORE			0x07CD
#define LMMVAR_HIME_MAX				0x07CF

//! The dialog POINTS bar tracks this variable (RE of Maid.exe):
//! the bar renderer 0x408db0 reads WORD 0x69970e = word_698770[0x7CF]
//! (the global points pool "hime_cap"), clamps it to 0..100 and fills
//! value*(width-2)/100 pixels. The scripts drive it everywhere: S_001
//! inits it to 100, S_006 subtracts 5 right after the punks flee the
//! "help" choice (the PC reference drop), 675 CALC records in 434
//! scripts. The earlier 0x7C9 (mari_max) binding was a misread of the
//! that var belongs to the per-heroine status panel.
#define LMMVAR_POINTS_TRACKED			0x07CF

class LittleMyMaid;

class LMMTextview : public Textview {
	private:
		Printer *select; //!< "SELECT" caption shown above choices
		Widget *bar; //!< POINTS gauge fill sprite (winbase0 frame 15)
		SDL_Surface *bar_fill; //!< Pristine full-width fill (winbase0 f15)
		int bar_maxw; //!< Unclipped fill width from the WIPF header
		int last_fill; //!< Last drawn fill percentage (-1 = never)
		void RefreshPoints(); //!< Re-clips the fill to the live score ratio
	public:
		LMMTextview(LittleMyMaid *Engine);
		~LMMTextview();

		void PrintText(uString Title,uString Text);
		void PrintText(uString Text);
		void PrintSelectTitle();
		void HideSelectTitle();
};

#endif

