/*! \class EngineWill
 *	\brief Will game engine
 *
 *  This implementation was ported from VNVM (http://code.google.com/p/vnvm/)
 *  with the concent of its author, soywiz. Thank you!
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
#ifndef _WILL_H_
#define _WILL_H_

#include "../engine/evn.h"

#define GETBYTE(B)				((B)[0])
#define GETWORD(B)				((B)[0]|((B)[1]<<8))
#define GETDWORD(B)				((B)[0]|((B)[1]<<8)|((B)[2]<<16)|((B)[3]<<24))

struct WILLTABLE {
	SDL_Surface *surface;			//!< Decoded graphics
	Uint32 flags[0xFF];				//!< Unknown binary blobs
	Uint8 keymap[0x12][0x10];		//!< Maps keyboard input
	Uint32 count;					//!< Have no idea
};

struct WILLANIMATION {
	uString name;				//!< Name of WIP graphic file
	SDL_Surface **frames;			//!< Animation frames
	bool visible[100];				//!< Visibility for each frame
	Uint16 entries[100][402];		//!< Unknown binary blobs

	// The loaders only parse the slots that physically fit the
	// .ANM file (CP's RU release ships 8329-byte menu .ANMs = 10 slots
	// of the 100 the arrays hold), and the legacy loader (LoadAnimation,
	// the menuan/charan path) initialized NOTHING - the slot tail was
	// raw heap garbage. Readers guard on anim_count[slot] > 0, which
	// garbage happily passes: CP's CHARSEL/CGMODE/BGMMODE scripts arm
	// blinks on slots 10..22 (beyond the file!), so a garbage-positive
	// count armed a phantom program that walked garbage frame/hold
	// tables - wrong button art, blinks that never finish (a 0x9A9A9A9A
	// hold is 26 years) and, observed once, a MAINMENU that released
	// its GUI wait and walked into the exit branch with no click. The
	// PC original zeroes its slot tables, so an unparsed slot reads as
	// empty everywhere: the arm guard fails and the button works
	// without the flash, exactly like the original.
	WILLANIMATION(){
		frames=0;
		SDL_zero(visible);
		SDL_zero(entries);
		SDL_zero(anim_loop);
		SDL_zero(anim_frames);
		SDL_zero(anim_times);
		SDL_zero(anim_count);
		active_slot=-1;
		pc=0;
		track_start=0;
		next_tick=0;
		playing=0;
		last_index=0;
		voice_slot=-1;
		voice_playing=0;
		voice_track_start=0;
		voice_next_tick=0;
		voice_last_index=0;
		masked=false;
		sprite_visible=false;
	}

	// ANM playback state (LMM). PC ground truth (Hex-Rays anm_load
	// 0x40BB50 + evaluator 0x401AA0): the .ANM body after the 9-byte
	// name is 100 slots of 804 bytes; each slot is
	//   u32 loop_flag + 100 x (u32 frame, u32 hold_ms)
	// where "frame" is the WIP frame index shown and the A table ends
	// at 0xFFFFFFFF. Slot 0 = mouth track (e.g. MARI_C 1/2700, 3/100,
	// 2/100, looping), slot 1 = idle eye blinks (frames 5/6/4 at 100ms).
	// The old flat-opcode reading was wrong; playback is a cumulative
	// duration table walk, like the PC evaluator.
	Uint32 anim_loop[100];			//!< Loop flag per slot (X u32)
	Uint32 anim_frames[100][100];		//!< A table: WIP frame per step
	Uint32 anim_times[100][100];		//!< B table: hold ms per step
	int anim_count[100];			//!< Steps before 0xFFFFFFFF per slot

	int active_slot;				//!< Slot the sprite player runs (-1=off)
	int pc;						//!< Current step index within the slot
	Uint32 track_start;				//!< Ticks when the track (re)started
	Uint32 next_tick;				//!< Timestamp when the current frame expires
	int playing;					//!< 0=stopped, 1=running, 2=finish cycle then stop
	Uint32 last_index;				//!< Frame index shown at the previous tick

	// Voice-side track (PC: second ANM player on the same sprite). OP23
	// play_voice arms slot 1 alongside the OP45 slot-0 track: for the
	// B/D outfits that is the idle eye-blink program, and for MAYU_A/D
	// (whose slot 0 is empty) it is the ONLY mouth track - the real
	// lip-sync. The dispatcher's watchdog kills it (playing=2) when the
	// voice channel goes quiet, so the deltas play ONLY while the voice
	// clip runs and freeze on the last step afterwards (PC 0x66DFA0
	// kill-at-terminator semantics, dispatcher @0x412DB0 head).
	int voice_slot;					//!< Slot armed by the last play_voice (-1=off)
	int voice_playing;				//!< 0=stopped, 1=running, 2=kill-at-terminator armed
	Uint32 voice_track_start;			//!< Ticks when the voice track (re)started
	Uint32 voice_next_tick;				//!< Timestamp when the voice frame expires
	Uint32 voice_last_index;			//!< Step index shown at the previous voice tick

	// LMM heroine sprites (char_data) load as masked WIP+MSK pairs and
	// own the persistent centered sprite layer; menu/table tracks
	// (mainan) come through the legacy .ANM loader and must NOT drive
	// it - flag which kind this animation is.
	bool masked;					//!< true = heroine sprite (WIP+MSK pair)
	/*! PC layer-visible flag (dword_654C64). OP49 ("49 00 00",
	 *  every scene script's opening handshake) clears it, OP43 char_data
	 *  sets it; the compositor skips invisible layers so a voice-side
	 *  ANM arm on a retired sprite cannot resurrect it over the new
	 *  scene (S_009: MARI_A standing sprite over the boat CG when the
	 *  device ships the MARI035 voice clip). NB: distinct from the
	 *  per-slot visible[] menu-track flags below. */
	bool sprite_visible;
};

enum WILLSTATES {
	WILLSTATE_NORMAL,				//!< Process input script
	WILLSTATE_GUI,					//!< Will gui subsystem
	WILLSTATE_CHOICE,				//!< Wait for user to click a selection
	WILLSTATE_WAITCLICK,			//!< Wait for user to click
	WILLSTATE_WAITTIME				//!< OP05 timed wait (click-skippable)
};

class EngineWill : public EngineVN {
	private:
		// Script data
        bool clearOverlays;
        bool first;
		DVector vars;				//!< Holds values
		WILLSTATES state;			//!< Current state
		unsigned int ticks_stamp;	//!< Time of last tick update
		unsigned int ticks_value;	//!< Ticks left in timer

		//! OP0B/OP05 timer wait (PC): OP0B arms a 100ms-tick
		//! deadline, OP05 blocks the VM on it and OP0C polls the
		//! result. BRAND and the S_001 opening beat their pacing
		//! through this pair (700-1500ms per splash beat)
		Uint32 wait_deadline;	//!< OP05 absolute deadline (SDL ticks)

		//! OP25 wait (PC): "25 <ch> <gate> <wait> <dir> <name>"
		//! carries a wait byte; when set the PC dispatcher stalls the
		//! VM on dword_69AEE8[7*ch] until the clip goes quiet. The
		//! channel is parked here and polled from EventGameTick;
		//! -1 = no pending sound wait (channel 0 is a legal one)
		int soundwait_channel;

		//! channel loads (PC case 0x25 @0x404d42): a gate-0 OP25
		//! record is LOAD ONLY - the clip takes the channel and stays
		//! silent until an OP26 restarts it. Both games arm their menu
		//! sound pairs this way (select@ch0, click@ch1 - MAINMENU and
		//! CHARSEL of Critical Point, MAINMENU/OPTION/BGMMODE/ENDINGS
		//! of Little My Maid), and BRAND arms the splash jingle that
		//! its own "26 00 00 00 00" then starts. The loop's own OP26
		//! records sound them again - click on press (wait=1), select
		//! on hover - so the handlers restart the remembered clip
		//! per channel; OP28 releases the load, OP27 keeps it.
		uString armed_sound[2];		//!< Clip loaded on the channel ("" = none)
		int armed_channel[2];		//!< Channel each load sits on (-1 = none)

		//! splash hold: BRAND's exit (OP0A return to START ->
		//! "07 MAINMENU") must not cut the splash music - the SE_106
		//! track (10.4s) outlives the scripted splash beats (8.5s).
		//! The channel the splash OP25 started is parked here and
		//! OP0A stalls the VM until it goes quiet, so the menu takes
		//! over only after the jingle has fully played (PC-observed
		//! behavior: the splash music always runs to the end).
		int splash_channel;

		//! menu button blink: OP45 on a layer-0 menu track with
		//! the fire byte set starts the button's ANM slot and stalls
		//! the VM until the slot program finishes (PC case 0x45:
		//! v11 = fire byte, the dispatcher re-enters while the track
		//! runs; the program shows the pressed frame twice before
		//! the zone branch's OP4A/OP47 tear the menu down). The
		//! slot player state lives here; -1 = idle.
		int blink_slot;
		Uint32 blink_start;			//!< Ticks when the blink track started
		Uint32 blink_next_tick;			//!< Expiry of the current blink step
		int blink_pc;					//!< Step index within the blink slot
		int blink_last_index;				//!< Frame index shown last tick

		//! OP47 background-layer gate (PC): the PC handler sets
		//! dword_654C08[0] = (param != 0) and the compositor drops
		//! the background layer while the flag is down. MAINMENU
		//! runs "47 00" before jumping into the game; every OP46
		//! load_bg re-enables it (PC sets the same flag there)
		bool bg_layer_enabled;

		// Will stuff
		Stringlist jumptable;		//!< Jumptable for selections
		static const int WILL_MAX_CHOICES=16;//!< Route table capacity
		Uint32 choiceroutes[WILL_MAX_CHOICES];//!< In-script route offset per choice
		int choicecount;			//!< Valid entries in choiceroutes
		SDL_Surface *prev_backgroudSurface;		//!<
		SDL_Surface *backgroudSurface;
		SDL_Surface *overlaySurfaces[3];
		SDL_Surface *prev_overlaySurfaces[3];

		SDL_Surface *prev_aniSurface;		//!<
		SDL_Surface *aniSurface;

		//! Script-supplied sprite placement (OP48), per overlay slot.
		//! CP scripts position every character at explicit x/y;
		//! ignored unless the game subclass enables sprite_positions
		int sprite_x[3];				//!< OP48 x per slot
		int sprite_y[3];				//!< OP48 y per slot

		SDL_Surface *effect;		//!< Effectsurface

		//! OP54 mask wipe (PC): the .msk resource is a WIPF whose
		//! frames are the wipe's progressive stages (BR_MASK: 8). The
		//! transit walks them by progress instead of a flat alpha
		//! crossfade; freed by the next OP54 or the destructor
		SDL_Surface **transit_mask;	//!< Wipe stage frames (0-terminated)
		int transit_maskcount;		//!< Number of stages

		//! LMM sprite animation: the active character resource set by
		//! OP43 char_data (e.g. MARI_C) whose ANM track animates the
		//! mouth/eye deltas over the base sprite. NULL for table/menu
		//! animations (those keep the legacy anim_data semantics)
		uString sprite_name;
		WILLANIMATION *sprite_anim;	//!< ANM player state for sprite_name
		int sprite_showing;			//!< Frame currently composited (-1 = none)

		//! LMM lip-sync: true between OP23 play_voice starting a clip
		//! and the voice channel going quiet (PC dword_45F958/45F95C).
		//! Set when a VOICE.ARC resource actually played; the EventGameTick
		//! watchdog arms the kill-at-terminator on the voice track when
		//! the channel stops playing.
		bool voice_armed;

		WILLANIMATION *anim_data;	//!< Holds animation data
		WILLTABLE *table_data;		//!< Holds table data
		int table_mouseindex;		//!< Index for mouse hovering
		int table_varclick;			//!< Variable to register index in
		int table_varkind;			//!< Variable to register kind in
		uString bgname;			//!< Name of current bg resource
		uString musicname;		//!< Name of current bgm request (OP21/OP22)
		int musicloop;			//!< Loop flag of the current bgm (OP21 rep; -1 forever, 0 once)

	protected:
		//! CP/LMM-era scripts use shorter argument blocks
		//! (OP4A=3B, OP21=2B, OP25=5B, OP8A=3B); set by the game subclass
		bool script_v2;
		bool say_idword;	//!< OP42 SAY: CP-era [u16 id][name][text] layout

		//! OP02 choice items carry a leading u16 parameter.
		//! Byte-verified LMM-only trap (CP items go straight to
		//! the caption); set by the game subclass
		bool choice_params;

		//! Multi-frame WIPF backgrounds are composed from their
		//! layer frames (frame 0 chroma base + frame 1 scene).
		//! Critical Point stores its event graphics this way;
		//! set by the game subclass
		bool compose_background;

		//! Honor the OP48 x/y sprite placement (see sprite_x/sprite_y).
		//! CP-only: the shared Will widgets keep their legacy slot
		//! geometry for the other games
		bool sprite_positions;

	private:

		// Opcode handlers
		bool OP01();				//!< Conditional jump
		bool OP02();				//!< Decision box
		bool OP03();				//!< Calculus
		bool OP04();				//!< Halt execution
		bool OP05();				//!< Wait for timer
		bool OP06();				//!< Absolute jump
		bool OP07();				//!< Load script
		bool OP08();				//!< Set text size
		bool OP09();				//!< Call script
		bool OP0A();				//!< Return from called script
		bool OP0B();				//!< Set timer
		bool OP0C();				//!< Decrement timer

		bool OP22();				//!< Stop music
		bool OP23();				//!< Play voice
		bool OP25();				//!< Play sound
		bool OP26();				//!< Stop sound
		bool OP27();				//!< Park a sound channel (rewind, clip stays loaded on the PC)
		bool OP28();				//!< Hard-stop a sound channel (stop + release)
		bool OP29();				//!< Fade the BGM out
		bool OP41();				//!< Text ..
		bool OP42();				//!< Text ..
		bool OP43();				//!< Load table file
		bool OP45();				//!< Set table item
		bool OP4A();				//!< Set transition
		bool OP4B();				//!< Add animation
		bool OP4C();				//!< Play animation
		bool OP4D();				//!< Add effect
		bool OP4F();				//!< Unset table item
		bool OP50();				//!< Load table item
		bool OP51();				//!< Pick table item
		bool OP52();				//!< Delay sound
		bool OP54();				//!< Load transparent image
		bool OP55();				//!< Clear the transition wipe mask
		bool OP61();				//!< Play video
		bool OPB6();				//!< Text ..
		bool OPFF();				//!< EOF
		SDL_Surface *LoadComposedBackground(uString Name);//!< Background load, layered WIPF frames composed
		//! Game hook fired by LoadWillScript once the script is pushed
		//! (LMM latches "opening watched" when S_002 loads); default no-op
		virtual void OnScriptLoaded(uString Script);
		//! Game hook: a script wrote a persistent variable (LMM
		//! mirrors var 0x7D0); default no-op
		virtual void OnPersistentVarWrite(Uint16 Reg,Uint16 Value);
		//! Game hook before the title boot script loads (LMM forces
		//! var 0x7D0 from its engine-side latch); default no-op
		virtual void OnTitleRestore();
		SDL_Surface *LoadFrameBackground(uString Name,Uint16 FrameBit);//!< Background load honoring the OP46 one-hot frame selector
		bool OP46();				//!< Set background image
		bool OP47();				//!< Set background color
		bool OP48();				//!< Display character image
		bool OP49();				//!< Clear overlay
		bool OP64();				//!< Show character info
		bool OP68();				//!< Background position

		//!princess
		bool OP70();
		//!waltz

		bool OP73();				//!< Add overlay
		bool OP74();				//!< Clear layer
		bool OP82();				//!< Fixed delay
		bool OP83();				//!< New game load
		bool OP84();				//!< Name game save
		bool OP8B();				//!< Show config
		bool OPB8();				//!< Clear layer
		bool OPE2();				//!< Quickload
		bool OPXX(int Size);		//!< Skip unknown/irrelevant opcode
		bool OPXXName(int Size);//!< Skip opcode with name (LMM 0x0D family)
	protected:
		// Widgets
		Widget *display;			//!< Widget for showing base graphics
		Widget *overlay[3];			//!< Widget for showing characters
		Textview *textview;			//!< Textview display
		Selection *selection;		//!< Simple text choices

		// Choice presentation hooks
		//! Populates the text fallback menu (centered strips by default)
		virtual void LayoutTextSelection(Stringlist *items);
		//! Called whenever the choice UI is dismissed
		virtual void OnSelectClosed();
	public:
		EngineWill(int Width,int Height);
		~EngineWill();

		struct SCRIPT {
			uString name;		//!< Name of current script
			Uint8 *buffer;			//!< Script data
			unsigned int length;	//!< Length of script data
			unsigned int index;		//!< Index of binary script buffer
			unsigned int save;		//!< Position for savegame
			SCRIPT *nextptr;		//!< Pointer to stacked parent
		}*script;

		// Game interface
		WILLTABLE *LoadTable(uString Name);
		WILLANIMATION *LoadAnimation(uString Name);
		SDL_Surface *LoadMaskedImage(uString Name);
		SDL_Surface **LoadMaskedAnimation(uString Name);
		bool GetImagePosition(uString Name,Uint8 Index,SDL_Rect *Rect);
		bool LoadWillScript(uString Script);
		bool Jump(unsigned int Position);
		bool Running();
		void Stop();
		void SetTransit(Uint32 Duration);
		//!< Reads a script variable (word_698770 in the PC original);
		//!< LMM reads the affection scores (0x7C6..0x7CF) for its gauge
		Sint16 GetVar(Uint16 Address);
		//!< Writes a script variable (the LMM opening latch
		//!< emulation forces var 0x7D0 before the title chain runs);
		//!< grows the block like any script write would
		void SetVar(Uint16 Address,Sint16 Value);

		//! LMM ANM playback: starts the sprite track (OP45 anim_start);
		//! the record addresses (layer,slot) - LMM scripts always use
		//! slot 0 (the mouth track); slot 1 stays script-unaddressed
		void StartSpriteAnimation(Uint8 Layer,Uint8 Frame,Uint8 Wait);
		//! LMM ANM playback: PC evaluator semantics - cumulative-duration
		//! walk over the slot table, max +1 step per tick, loop per the
		//! slot flag; called from EventGameTick (wall-clock holds)
		void TickSpriteAnimation();
		//! LMM lip-sync: arms the voice-side track (OP23 play_voice).
		//! PC ground truth: the voice record's operands activate the
		//! (layer,slot) ANM track with a fresh clock, then the track is
		//! remembered as voice-driven; when the voice channel goes
		//! quiet the dispatcher kills it at the next terminator pass.
		//! (-1,*) records arm nothing (PC: both operands -1).
		void StartVoiceAnimation(Sint16 Layer,Sint16 Slot);
		//! LMM lip-sync: watches the voice channel; once a clip that
		//! armed the voice track has ended, arms the kill-at-terminator
		//! (PC watchdog @0x412DB0: 45F958 && 45F95C && !sub_41F1C0(3))
		void TickVoiceAnimation();
		//! LMM ANM playback: frees the player state (OP43 reload etc)
		void StopSpriteAnimation();
		//! LMM sprites: composes base+deltas onto the persistent layer
		void ComposeSpriteFrame(int Frame);
		//! LMM sprites: composes base + slot-0 delta + voice-track delta
		//! (the two players address disjoint frame ranges: slot 0 mouths
		//! 1-3, slot 1 eyes 4-6 / MAYU mouths) in one pass
		void ComposeSpriteFrame(int MouthFrame,int VoiceFrame);
        //
        virtual bool OP21();				//!< Play music
		// Eventhandlers
		virtual bool EventGameTick();
		virtual bool EventGameProcess();
		virtual bool EventLoad(int Index);
		virtual bool EventSave(int Index);
		virtual void EventSelect(int Selection);
		virtual void EventGameDialog(VN_DIALOGS Dialog);
		virtual bool EventBackgroundMouseMove(int X,int Y);
		virtual bool EventBackgroundMouseLeftDown(int X,int Y);
		virtual bool EventBackgroundMouseRightDown(int X,int Y);

};

#endif

