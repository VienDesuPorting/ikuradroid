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

/*! \class LittleMyMaid
 *	\brief Little My Maid implementation (Sweet Basil, 1999)
 *
 *  Will-engine game running on the CP-era script grammar (script_v2).
 *  Archives are ARC-8 like Critical Point: scripts in Rio.arc, graphics
 *  (WIP/MSK/ANM/TBL) in Chip.arc, audio in Bgm/Se/Voice.arc. The GUI
 *  click zones live in *.TBL tables referencing *.MSK zone masks, and
 *  menu/sprite animations are driven by fixed-size .ANM frame tables.
 */

#ifndef _LITTLEMAID_H_
#define _LITTLEMAID_H_

#include "../will.h"

class LittleMyMaid : public EngineWill {
	private:
		void LayoutTextSelection(Stringlist *items);
		void OnSelectClosed();

		//! PC word_698770[2000] (var 0x7D0) survives New Game in
		//! the PC process .data and LMM uses it as the "opening
		//! already watched" latch - S_001 shows the skip prompt only
		//! when it is non-zero. Android has no persistent .data, so
		//! the engine emulates it: the flag lives in RAM for the
		//! session and is mirrored to a tiny raw file next to the
		//! savegames (Cfg::Path::save) so it survives process death.
		bool opening_watched;

		//! Raw latch file IO. Plain 2-byte "1\n" payload, NOT a
		//! Savegame TLV container - nothing but this flag ever touches
		//! it, so there is no header to corrupt. Returns true when the
		//! latch file exists and says "watched".
		bool ReadOpeningLatch();
		//! Persists the latch; logs (LogError) when the write fails -
		//! a silent failure here was invisible on device
		//! tests and the prompt regressed to autoplay every time
		void WriteOpeningLatch();
	public:
		LittleMyMaid(uString Path);

		// Overrides
		virtual const uString NativeID();
		virtual const uString NativeName();

		//! entering S_002 means the opening ended (watched fully
		//! OR skipped through its tail - every S_001 route jumps there,
		//! and quickloads into the game land past it too)
		virtual void OnScriptLoaded(uString Script);
		//! S_002@0x3b writes var[0x7D0]=1 - mirror it
		virtual void OnPersistentVarWrite(Uint16 Reg,Uint16 Value);
		//! before the title chain (START -> BRAND -> MAINMENU ->
		//! S_001) runs, force var[0x7D0] from the engine-side latch so
		//! the skip-prompt decision never depends on script state
		virtual void OnTitleRestore();
};

#endif

