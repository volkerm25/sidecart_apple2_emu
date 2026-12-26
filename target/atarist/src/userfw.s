; User firmware module: Apple II picture viewer
; (C) 2026, based on the md-microfirmware-template user firmware stub and
; the viewer of the Amstrad CPC emulator (sidecart_cpc_emu)
; License: GPL v3
;
; main.s hands control to this module once the RP signals CMD_START via the
; cartridge sentinel (USERFW = $FA0800, reached through `rom_function: jmp
; USERFW`). It runs from the cartridge in supervisor mode after GEMDOS init,
; and is linked at offset $0800 rather than at $FA0800, so everything in it
; must be PC-relative (`lea label(pc), a0`).
;
; The RP emulates the Apple and keeps its picture in the cartridge window
; as ST lines, with a frame number, the frame's resolution (low, or medium
; when the //e shows 80 columns), the palette and, per line, the number of
; the frame that last changed it (rp/src/apple2/a2window.h, a2screen.h).
; The ST never writes back: it draws into one of two screens while the
; other is shown, copying only the lines whose stamp is newer than the
; frame that screen holds ((int16)(stamp - held) > 0), then shows it from
; the next VBL on and sets the resolution and the palette. A line the RP
; changes while it is being copied carries a stamp newer than the frame
; number read before the pass, so it is copied again on that screen's next
; pass.
;
; The Apple's 192 lines go to ST lines 4 to 195; the lines above and below
; stay black. The Shifter runs at 60 Hz, the Apple's rate, while the viewer
; runs, and goes back to the desktop's rate when it leaves.
;
; A frame with the //e's 80 columns below a picture (the mixed mode)
; starts in low resolution and goes on in medium from the line the RP
; names, as in the CPC viewer: a routine in the VBL queue sets each frame's
; resolution and arms MFP Timer B, whose input counts the lines the Shifter
; displays, for a line before the change; its handler waits for the border
; to the right of that line and changes the resolution there. So that
; nothing holds the interrupt up for a line, TOS's ACIA handler and Timer C
; run at interrupt level 5, where Timer B can interrupt them. Without a
; free VBL queue slot such a frame stays in low resolution.
;
; Keyboard: TOS keeps it, so its keyboard layout, Shift, Control, Caps
; Lock and key repeat apply; the key click is off while the viewer runs.
; Once a frame the viewer takes up to six keys from TOS's buffer; F10 goes
; to the RP like the others and opens its disk menu over the picture.
; Joystick: TOS's joystick vector (Kbdvbase) gives the directions of the
; joystick port; its fire button arrives in TOS's mouse mode as a mouse
; button, so the mouse vector notes the buttons, then both pass on to TOS's
; handlers. When there are keys, or the joystick changed, the viewer sends
; them as A2INPUT_CMD (rp/src/apple2/a2input.h has the layout and what the
; RP makes of them) with a new sequence number, so that the RP types the
; keys of a retried command only once.
;
; Sound: the RP puts the Apple's speaker into the cartridge window as
; samples, YM2149 volumes, 128 per frame in a ring of four blocks
; (rp/src/apple2/a2sound.h). MFP Timer A interrupts at 7680 Hz (2.4576 MHz
; / 4 / 80), and its handler writes the next sample into channel A's volume
; with tone and noise off. It plays two blocks behind the RP; when no new
; block has come (the Apple paused, or the clocks drifted) it holds the last
; volume, which is silent, and starts again once two blocks are there.

; SELECT restarts the RP, which takes the cartridge away for a moment and
; then holds the setup menu. So the viewer copies itself into its RAM block
; at the start and runs there, and notes the boot number the RP puts into
; the window at each boot. When it changes, the viewer waits until the
; cartridge is back, and resets the ST, which boots into the setup menu.

	include inc/sidecart_layout.s
	include inc/sidecart_macros.s
	include inc/tos.s

; Cartridge window layout, must match rp/src/apple2/a2window.h.
VIDEO_LINES		equ 192
VIDEO_LINE_BYTES	equ 160
VIDEO_SCREEN_SIZE	equ VIDEO_LINES*VIDEO_LINE_BYTES
VIDEO_SCREEN_ADDR	equ APP_FREE_ADDR
VIDEO_FRAME_ADDR	equ VIDEO_SCREEN_ADDR+VIDEO_SCREEN_SIZE
; Word: the frame's ST resolution, 0 low, 1 medium; or low from the
; frame's start and medium from the Apple's line in the high byte.
VIDEO_REZ_ADDR		equ VIDEO_FRAME_ADDR+2
VIDEO_PALETTE_ADDR	equ VIDEO_REZ_ADDR+2
VIDEO_STAMPS_ADDR	equ VIDEO_PALETTE_ADDR+32
; Word: the RP's boot number, never 0.
BOOT_ID_ADDR		equ VIDEO_STAMPS_ADDR+VIDEO_LINES*2
; Word: the requests to leave the viewer (Q in the disk menu).
QUIT_ADDR		equ BOOT_ID_ADDR+2
; Word: the sample blocks the RP has written; then the ring of blocks.
SAMPLE_COUNT_ADDR	equ QUIT_ADDR+2
SAMPLES_ADDR		equ SAMPLE_COUNT_ADDR+2
SAMPLE_BLOCKS		equ 4
SAMPLE_BLOCK		equ 128
BLOCKS_BEHIND		equ 2			; the player's distance to the RP
CA_MAGIC_VALUE		equ $abcdef42		; the cartridge header's first long
BACK_VBLS		equ 10			; cartridge seen back this long: reset

ST_SCREEN_BYTES		equ 32000		; a whole ST screen, 200 lines
ST_TOP_LINES		equ 4			; black lines above the Apple's

; RAM block (Malloc): the viewer's state first, then the two screens,
; 256-byte aligned inside their span, then the copy of this module that
; runs.
ST_PALETTE_SAVE		equ 0				; 16 words, the desktop's palette
ST_SCREENS		equ ST_PALETTE_SAVE+32		; 2 longs: screen 0, screen 1
ST_HELD			equ ST_SCREENS+8		; 2 words: frame number each screen holds
ST_FULL			equ ST_HELD+4			; 2 words: not 0 = copy every line
ST_BACK			equ ST_FULL+4			; word: 0 or 2, the screen being drawn
ST_PENDING		equ ST_BACK+2			; word: frame number read before the pass
ST_BOOT_ID		equ ST_PENDING+2		; word: BOOT_ID_ADDR at the start
ST_TOS_SCREEN		equ ST_BOOT_ID+2		; long: TOS's screen
ST_SYNC			equ ST_TOS_SCREEN+4		; byte: TOS's sync mode (50/60 Hz)
ST_CONTERM		equ ST_SYNC+1			; byte: TOS's conterm
ST_KBDV			equ ST_CONTERM+1		; long: TOS's Kbdvbase table
ST_SEQ			equ ST_KBDV+4			; word: the last command's number
ST_JOY_SENT		equ ST_SEQ+2			; word: the joystick last sent
ST_KEYS			equ ST_JOY_SENT+2		; MAX_KEYS words
ST_CACHE		equ ST_KEYS+2*MAX_KEYS			; byte: the Mega STE's cache setting
ST_QUIT			equ ST_CACHE+2			; word: QUIT_ADDR at the start
ST_OLD_TIMER_A		equ ST_QUIT+2			; long: TOS's Timer A vector
ST_VBL_SLOT		equ ST_OLD_TIMER_A+4		; long: our VBL queue slot, or 0
ST_OLD_TIMERB		equ ST_VBL_SLOT+4		; long: TOS's Timer B vector
ST_OLD_IERA		equ ST_OLD_TIMERB+4		; byte: MFP IERA at the start
ST_OLD_IMRA		equ ST_OLD_IERA+1		; byte: MFP IMRA at the start
ST_SCREEN_SPAN		equ ST_OLD_IMRA+1
ST_CODE			equ ST_SCREEN_SPAN+2*ST_SCREEN_BYTES+512
RAM_BUFFER_SIZE		equ ST_CODE+(userfw_end-userfw)

MAX_KEYS		equ 6
A2INPUT_CMD		equ $6401			; must match rp/src/apple2/a2input.h
KBDV_MOUSEVEC		equ 16				; offsets in the Kbdvbase table
KBDV_JOYVEC		equ 24
CONTERM			equ $484			; bit 0: key click

XB_Physbase		equ 2
XB_Getrez		equ 4
XB_Setpalette		equ 6
XB_Kbdvbase		equ 34
Bconstat		equ 1
CON			equ 2
FRCLOCK			equ $466		; VBL counter
VIDEO_BASE_HI		equ $ffff8201
VIDEO_BASE_MID		equ $ffff8203
SYNC_MODE		equ $ffff820a		; bit 1: 0 = 60 Hz, 1 = 50 Hz
SHIFTER_REZ		equ $ffff8260		; 0 low, 1 medium
PALETTE_REGS		equ $ffff8240
YM_SELECT		equ $ffff8800		; register select / read; data at +2
TIMER_A_VECTOR		equ $134
TIMER_A_IRQ		equ 13			; its MFP interrupt number
TIMER_A_CONTROL		equ 1			; prescaler 4
TIMER_A_DATA		equ 80			; 2457600 / 4 / 80 = 7680 Hz
MFP_TACR		equ $fffffa19
MFP_ISRA		equ $fffffa0f
MFP_IERA		equ $fffffa07
MFP_IPRA		equ $fffffa0b
MFP_IMRA		equ $fffffa13
MFP_TBCR		equ $fffffa1b
MFP_TBDR		equ $fffffa21
TIMERB_VECTOR		equ $120
TIMERC_VECTOR		equ $114
ACIA_VECTOR		equ $118
VIDEO_COUNT_LOW		equ $ffff8209		; video counter, low byte
NVBLS			equ $454		; number of VBL queue slots
VBLQUEUE		equ $456		; pointer to the VBL queue
SPLIT_WAIT_LOOPS	equ 30			; about a line, then give up
SPLIT_HOLD_NOPS		equ 8
XB_Jdisint		equ 26
XB_Jenabint		equ 27
XB_Xbtimer		equ 31

	section text

userfw:
	; Low resolution only: the Apple's picture is drawn for it.
	move.w	#XB_Getrez, -(sp)
	trap	#14
	addq.l	#2, sp
	tst.w	d0
	beq.s	.rez_ok
	print	msg_wrong_rez(pc)
	bsr	wait_key
	rts
.rez_ok:
	move.w	#XB_Physbase, -(sp)
	trap	#14
	addq.l	#2, sp
	move.l	d0, d6			; TOS's screen

	move.l	#RAM_BUFFER_SIZE, -(sp)
	move.w	#Malloc, -(sp)
	trap	#1
	addq.l	#6, sp
	tst.l	d0
	bne.s	.mem_ok
	print	msg_no_mem(pc)
	bsr	wait_key
	rts
.mem_ok:
	move.l	d0, a4			; a4 = RAM block (kept, except in the copy loop)

	; Run from RAM from here on (see the top).
	lea	userfw(pc), a0
	move.l	a4, a1
	add.l	#ST_CODE, a1
	move.w	#(userfw_end-userfw)/2-1, d0
.copy_code:
	move.w	(a0)+, (a1)+
	dbra	d0, .copy_code
	move.l	a4, a0
	add.l	#ST_CODE+(.in_ram-userfw), a0
	jmp	(a0)
.in_ram:
	move.w	BOOT_ID_ADDR, ST_BOOT_ID(a4)
	move.w	QUIT_ADDR, ST_QUIT(a4)
	move.l	d6, ST_TOS_SCREEN(a4)
	move.l	a4, d0
	add.l	#ST_SCREEN_SPAN+255, d0
	clr.b	d0
	move.l	d0, ST_SCREENS(a4)
	move.l	d0, a0
	add.l	#ST_SCREEN_BYTES+255, d0
	clr.b	d0
	move.l	d0, ST_SCREENS+4(a4)
	move.l	d0, a1
	; Both screens black: the lines around the Apple's are never copied.
	move.w	#ST_SCREEN_BYTES/4-1, d0
.clear:
	clr.l	(a0)+
	clr.l	(a1)+
	dbra	d0, .clear
	move.w	#1, ST_FULL(a4)
	move.w	#1, ST_FULL+2(a4)
	move.w	#2, ST_BACK(a4)		; draw into screen 1 while TOS's is shown

	; Save the desktop's palette (Setcolor with -1 reads an entry).
	lea	ST_PALETTE_SAVE(a4), a3
	moveq	#0, d7
.save_pal:
	move.w	#-1, -(sp)
	move.w	d7, -(sp)
	move.w	#Setcolor, -(sp)
	trap	#14
	addq.l	#6, sp
	move.w	d0, (a3)+
	addq.w	#1, d7
	cmp.w	#16, d7
	bne.s	.save_pal

	; Keys and joystick (see the top). Keys typed before the start, the
	; Return that started the viewer among them, are dropped.
.flush:
	move.w	#CON, -(sp)
	move.w	#Bconstat, -(sp)
	trap	#13
	addq.l	#4, sp
	tst.w	d0
	beq.s	.flushed
	bsr	wait_key
	bra.s	.flush
.flushed:
	move.w	FRCLOCK+2.w, ST_SEQ(a4)	; unlikely to be the RP's last number
	move.w	#-1, ST_JOY_SENT(a4)	; send the joystick at the first frame
	move.w	#XB_Kbdvbase, -(sp)
	trap	#14
	addq.l	#2, sp
	move.l	d0, a0
	move.l	a0, ST_KBDV(a4)
	lea	joy_state(pc), a1
	clr.w	(a1)			; joy_state, mouse_buttons
	move.w	sr, -(sp)
	move.w	#$2700, sr
	move.b	CONTERM.w, ST_CONTERM(a4)
	bclr	#0, CONTERM.w
	lea	old_joyvec(pc), a1
	move.l	KBDV_JOYVEC(a0), (a1)
	lea	old_mousevec(pc), a1
	move.l	KBDV_MOUSEVEC(a0), (a1)
	lea	joy_handler(pc), a1
	move.l	a1, KBDV_JOYVEC(a0)
	lea	mouse_handler(pc), a1
	move.l	a1, KBDV_MOUSEVEC(a0)
	move.w	(sp)+, sr

	; 60 Hz from the next frame on.
	move.b	SYNC_MODE.w, ST_SYNC(a4)
	bsr	wait_vbl
	bclr	#1, SYNC_MODE.w

	; The sample player (see the top): the YM2149's mixer all off, so
	; that channel A's volume alone makes the sound, then Timer A.
	lea	YM_SELECT.w, a1
	move.w	sr, d2
	or.w	#$0700, sr
	move.b	#7, (a1)
	move.b	(a1), d1
	or.b	#$3f, d1		; tones and noise off, port bits kept
	move.b	d1, 2(a1)
	moveq	#8, d0
.volumes:
	move.b	d0, (a1)
	move.b	#0, 2(a1)
	addq.b	#1, d0
	cmp.b	#11, d0
	bne.s	.volumes
	move.w	d2, sr
	lea	snd_vars(pc), a0
	move.w	SAMPLE_COUNT_ADDR, SV_BLOCK(a0)
	clr.w	SV_LEFT(a0)
	st	SV_HOLD(a0)
	move.l	TIMER_A_VECTOR.w, ST_OLD_TIMER_A(a4)
	pea	timer_a(pc)
	move.w	#TIMER_A_DATA, -(sp)
	move.w	#TIMER_A_CONTROL, -(sp)
	clr.w	-(sp)			; Timer A
	move.w	#XB_Xbtimer, -(sp)
	trap	#14
	lea	12(sp), sp
	move.w	#TIMER_A_IRQ, -(sp)
	move.w	#XB_Jenabint, -(sp)
	trap	#14
	addq.l	#4, sp

	; The resolution routine goes into the first free VBL queue slot, and
	; Timer B becomes ours (see the top).
	lea	video_rez(pc), a0
	clr.w	(a0)
	clr.l	ST_VBL_SLOT(a4)
	move.w	NVBLS.w, d0
	subq.w	#1, d0
	bmi.s	.no_vbl
	move.l	VBLQUEUE.w, a0
.find_vbl:
	tst.l	(a0)
	beq.s	.got_vbl
	addq.l	#4, a0
	dbra	d0, .find_vbl
	bra.s	.no_vbl
.got_vbl:
	move.l	a0, ST_VBL_SLOT(a4)
	bsr	split_start
	lea	rez_vbl(pc), a1
	move.l	a1, (a0)
.no_vbl:

.frame:
	move.w	ST_BACK(a4), d0
	move.w	VIDEO_FRAME_ADDR, ST_PENDING(a4)
	move.w	ST_HELD(a4,d0.w), d5
	move.w	ST_FULL(a4,d0.w), d4
	clr.w	ST_FULL(a4,d0.w)
	add.w	d0, d0
	move.l	ST_SCREENS(a4,d0.w), a1
	lea	ST_TOP_LINES*VIDEO_LINE_BYTES(a1), a1
	lea	VIDEO_SCREEN_ADDR, a0
	lea	VIDEO_STAMPS_ADDR, a2
	move.w	#VIDEO_LINES-1, d3
	move.l	a4, -(sp)		; copy_line uses a4
	tst.w	d4
	bne.s	.full
.line:
	move.w	(a2)+, d2
	sub.w	d5, d2
	ble.s	.skip
	bsr	copy_line
	dbra	d3, .line
	bra.s	.copied
.skip:
	lea	VIDEO_LINE_BYTES(a0), a0
	lea	VIDEO_LINE_BYTES(a1), a1
	dbra	d3, .line
	bra.s	.copied
.full:
	bsr	copy_line
	dbra	d3, .full
.copied:
	move.l	(sp)+, a4
	move.w	ST_BACK(a4), d0
	move.w	ST_PENDING(a4), ST_HELD(a4,d0.w)

	; Show the screen just drawn from the next VBL on, then set the
	; resolution and the palette.
	add.w	d0, d0
	move.l	ST_SCREENS(a4,d0.w), d0
	bsr	set_screen
	bsr	wait_vbl
	lea	video_rez(pc), a0
	move.w	VIDEO_REZ_ADDR, (a0)
	bsr	rez_vbl
	lea	VIDEO_PALETTE_ADDR, a0
	movem.l	(a0), d0-d7
	movem.l	d0-d7, PALETTE_REGS.w
	eori.w	#2, ST_BACK(a4)

	; The RP restarted (SELECT): back to the setup menu.
	move.w	BOOT_ID_ADDR, d0
	cmp.w	ST_BOOT_ID(a4), d0
	bne	rp_restarted

	; Q in the RP's disk menu: back to the desktop.
	move.w	QUIT_ADDR, d0
	cmp.w	ST_QUIT(a4), d0
	bne	.leave

	; Up to MAX_KEYS keys from TOS's buffer, as words of
	; scancode and ASCII code in ST_KEYS; d3 counts them (the traps keep
	; d3-d7).
	moveq	#0, d3
.keys:
	cmp.w	#MAX_KEYS, d3
	beq.s	.keys_done
	move.w	#CON, -(sp)
	move.w	#Bconstat, -(sp)
	trap	#13
	addq.l	#4, sp
	tst.w	d0
	beq.s	.keys_done
	bsr	wait_key
	move.l	d0, d7
	swap	d7			; the scancode
	lsl.w	#8, d7
	move.b	d0, d7
	move.w	d3, d0
	add.w	d0, d0
	move.w	d7, ST_KEYS(a4,d0.w)
	addq.w	#1, d3
	bra.s	.keys
.keys_done:
	; The joystick: directions, and fire from either source.
	moveq	#0, d7
	move.b	joy_state(pc), d7
	and.b	#$8f, d7
	move.b	mouse_buttons(pc), d0
	beq.s	.no_fire
	or.b	#$80, d7
.no_fire:
	tst.w	d3
	bne.s	.send
	cmp.w	ST_JOY_SENT(a4), d7
	beq	.frame
.send:
	; d3: number, keys and joystick; d4-d6: the keys (unused ones are
	; sent too and ignored).
	addq.w	#1, ST_SEQ(a4)
	lsl.w	#8, d3
	or.w	d7, d3
	swap	d3
	move.w	ST_SEQ(a4), d3
	swap	d3
	movem.l	ST_KEYS(a4), d4-d6
	megaste_cache_off ST_CACHE(a4)
	send_sync A2INPUT_CMD,16
	megaste_cache_back ST_CACHE(a4)
	move.w	#-1, ST_JOY_SENT(a4)	; failed: the joystick again next frame
	tst.w	d0
	bne	.frame
	moveq	#0, d7
	move.b	d3, d7
	move.w	d7, ST_JOY_SENT(a4)
	bra	.frame

.leave:
	; Back to the desktop: no more sound, TOS's keyboard vectors and key
	; click, rate, screen and palette, free the block.
	bsr	split_stop
	bsr	ym_stop
	move.l	ST_KBDV(a4), a0
	move.w	sr, -(sp)
	move.w	#$2700, sr
	move.l	old_joyvec(pc), KBDV_JOYVEC(a0)
	move.l	old_mousevec(pc), KBDV_MOUSEVEC(a0)
	move.b	ST_CONTERM(a4), CONTERM.w
	move.w	(sp)+, sr
	bsr	wait_vbl
	move.b	ST_SYNC(a4), SYNC_MODE.w
	move.l	ST_TOS_SCREEN(a4), d0
	bsr	set_screen
	bsr	wait_vbl
	clr.b	SHIFTER_REZ.w
	pea	ST_PALETTE_SAVE(a4)
	move.w	#XB_Setpalette, -(sp)
	trap	#14
	addq.l	#6, sp
	bsr	wait_vbl
	print	msg_cls(pc)
	; The block holds this code: free it last. TOS does not touch freed
	; memory before the next allocation.
	move.l	a4, -(sp)
	move.w	#Mfree, -(sp)
	trap	#1
	addq.l	#6, sp
	rts

; The RP has restarted: the Apple is gone and the cartridge will hold the
; setup menu. Wait until the cartridge has been back for BACK_VBLS, then
; reset the ST through the reset vector; it boots into the menu at the
; desktop's rate. The block is not freed, the reset takes everything.
rp_restarted:
	bsr	split_stop
	bsr	ym_stop			; the window holds no samples meanwhile
	moveq	#0, d7			; VBLs the cartridge has been back
.wait_back:
	bsr	wait_vbl
	cmp.l	#CA_MAGIC_VALUE, ROM4_ADDR
	bne.s	.not_back
	move.w	BOOT_ID_ADDR, d0
	beq.s	.not_back
	cmp.w	ST_BOOT_ID(a4), d0
	beq.s	.not_back
	addq.w	#1, d7
	cmp.w	#BACK_VBLS, d7
	blo.s	.wait_back
	move.w	#$2700, sr
	move.l	$4.w, a0
	jmp	(a0)
.not_back:
	moveq	#0, d7
	bra.s	.wait_back

; Take Timer B, and lower TOS's ACIA handler and Timer C to interrupt
; level 5 (see the top). Keeps a0. Destroys d0, a1.
split_start:
	move.w	sr, -(sp)
	move.w	#$2700, sr
	clr.b	MFP_TBCR.w
	move.l	TIMERB_VECTOR.w, ST_OLD_TIMERB(a4)
	move.b	MFP_IERA.w, ST_OLD_IERA(a4)
	move.b	MFP_IMRA.w, ST_OLD_IMRA(a4)
	lea	split_timerb(pc), a1
	move.l	a1, TIMERB_VECTOR.w
	lea	old_timerc(pc), a1
	move.l	TIMERC_VECTOR.w, (a1)
	lea	timerc_level5(pc), a1
	move.l	a1, TIMERC_VECTOR.w
	lea	old_acia(pc), a1
	move.l	ACIA_VECTOR.w, (a1)
	lea	acia_level5(pc), a1
	move.l	a1, ACIA_VECTOR.w
	bset	#0, MFP_IERA.w
	bset	#0, MFP_IMRA.w
	lea	split_on(pc), a1
	st	(a1)
	move.w	(sp)+, sr
	rts

; Take the routine out of the VBL queue and give Timer B, Timer C and the
; ACIA back to TOS. Destroys d0, a0.
split_stop:
	move.l	ST_VBL_SLOT(a4), d0
	beq.s	.done
	clr.l	ST_VBL_SLOT(a4)
	move.l	d0, a0
	clr.l	(a0)
	move.w	sr, -(sp)
	move.w	#$2700, sr
	lea	split_on(pc), a0
	sf	(a0)
	clr.b	MFP_TBCR.w
	bclr	#0, MFP_IERA.w
	bclr	#0, MFP_IMRA.w
	move.b	#$fe, MFP_IPRA.w
	move.b	ST_OLD_IERA(a4), d0
	and.b	#1, d0
	or.b	d0, MFP_IERA.w
	move.b	ST_OLD_IMRA(a4), d0
	and.b	#1, d0
	or.b	d0, MFP_IMRA.w
	move.l	ST_OLD_TIMERB(a4), TIMERB_VECTOR.w
	move.l	old_timerc(pc), TIMERC_VECTOR.w
	move.l	old_acia(pc), ACIA_VECTOR.w
	move.w	(sp)+, sr
.done:
	rts

; From the VBL queue, and from the main loop right after a VBL when it has
; read the frame's resolution: the resolution the frame starts with, and
; Timer B armed for a line before the change to medium. Destroys d0, a0.
rez_vbl:
	move.w	video_rez(pc), d0
	move.b	d0, SHIFTER_REZ.w
	lea	split_on(pc), a0
	tst.b	(a0)
	beq.s	.done
	clr.b	MFP_TBCR.w
	lsr.w	#8, d0
	beq.s	.done
	add.w	#ST_TOP_LINES-1, d0
	move.b	d0, MFP_TBDR.w
	move.b	#8, MFP_TBCR.w		; event count mode
.done:
	rts

; Timer B, a line before the change to medium. Wait for the end of the
; last line in low resolution, where the video counter stands still at the
; next line's address, and change in the border to the right. (A change
; after the next line has started leaves the Shifter one word off, and the
; text in another colour.) The screens start on 256-byte boundaries, so the
; counter's low byte is enough. If the counter never gets there, the frame
; stays in low resolution.
split_timerb:
	movem.l	d0-d1/a0, -(sp)
	clr.b	MFP_TBCR.w
	moveq	#0, d1
	move.b	video_rez(pc), d1	; its high byte: the first medium line
	addq.w	#ST_TOP_LINES, d1
	mulu	#VIDEO_LINE_BYTES, d1
	lea	VIDEO_COUNT_LOW.w, a0
	moveq	#SPLIT_WAIT_LOOPS, d0
.wait:
	cmp.b	(a0), d1
	dbeq	d0, .wait
	bne.s	.missed
	rept SPLIT_HOLD_NOPS		; the line's last pixels are still to come
	nop
	endr
	move.b	#1, SHIFTER_REZ.w
.missed:
	movem.l	(sp)+, d0-d1/a0
	move.b	#$fe, MFP_ISRA.w	; Timer B's in-service bit off
	rte

; TOS's Timer C (200 Hz) and ACIA handlers run at interrupt level 6
; throughout, the clock's every fourth tick for long; at level 5 Timer B,
; above both in the MFP's order, interrupts them, while their in-service
; bits keep them from being entered again.
timerc_level5:
	move.w	#$2500, sr
	move.l	old_timerc(pc), -(sp)
	rts
acia_level5:
	move.w	#$2500, sr
	move.l	old_acia(pc), -(sp)
	rts
old_timerc:
	dc.l	0
old_acia:
	dc.l	0
video_rez:
	dc.w	0			; VIDEO_REZ_ADDR of the frame shown
split_on:
	dc.b	0			; not 0 = Timer B is ours
	even

; Stop the sample player, give TOS its Timer A vector back and silence
; the YM2149. Destroys d0-d2, a0-a2.
ym_stop:
	move.w	#TIMER_A_IRQ, -(sp)
	move.w	#XB_Jdisint, -(sp)
	trap	#14
	addq.l	#4, sp
	clr.b	MFP_TACR.w		; the timer stopped
	move.l	ST_OLD_TIMER_A(a4), TIMER_A_VECTOR.w
	lea	YM_SELECT.w, a1
	move.w	sr, d2
	or.w	#$0700, sr
	move.b	#8, (a1)
	move.b	#0, 2(a1)		; channel A's volume
	move.b	#7, (a1)
	move.b	(a1), d1
	or.b	#$3f, d1		; tones and noise off, port bits kept
	move.b	d1, 2(a1)
	move.w	d2, sr
	rts

; Timer A: the next sample into channel A's volume (see the top). At a
; block's end it takes the next block if the RP has written it; after a gap
; it waits until BLOCKS_BEHIND blocks are there, and when it has fallen
; further behind than the ring holds it skips ahead. TOS runs the MFP in
; software end-of-interrupt mode. TOS's own YM2149 accesses happen with
; interrupts off, so this one cannot come between a select and its write.
; Runs from the RAM copy, which holds its variables.
SV_PTR			equ 0				; long: the next sample
SV_LEFT			equ 4				; word: samples left in the block
SV_BLOCK		equ 6				; word: the next block to play
SV_HOLD			equ 8				; byte: not 0 after a gap
timer_a:
	movem.l	d0/a0-a1, -(sp)
	lea	snd_vars(pc), a1
	tst.w	SV_LEFT(a1)
	bne.s	.play
	move.w	SAMPLE_COUNT_ADDR, d0
	sub.w	SV_BLOCK(a1), d0	; blocks ready
	ble.s	.gap
	tst.b	SV_HOLD(a1)
	beq.s	.ready
	cmp.w	#BLOCKS_BEHIND, d0
	blt.s	.done
	sf	SV_HOLD(a1)
.ready:
	cmp.w	#SAMPLE_BLOCKS-1, d0
	ble.s	.take
	move.w	SAMPLE_COUNT_ADDR, d0	; overrun: back to BLOCKS_BEHIND
	subq.w	#BLOCKS_BEHIND, d0
	move.w	d0, SV_BLOCK(a1)
.take:
	move.w	SV_BLOCK(a1), d0
	addq.w	#1, SV_BLOCK(a1)
	and.w	#SAMPLE_BLOCKS-1, d0
	lsl.w	#7, d0			; * SAMPLE_BLOCK
	lea	SAMPLES_ADDR, a0
	add.w	d0, a0
	move.l	a0, SV_PTR(a1)
	move.w	#SAMPLE_BLOCK, SV_LEFT(a1)
.play:
	move.l	SV_PTR(a1), a0
	move.b	(a0)+, d0
	move.l	a0, SV_PTR(a1)
	subq.w	#1, SV_LEFT(a1)
	move.b	#8, YM_SELECT.w
	move.b	d0, YM_SELECT+2.w
	bra.s	.done
.gap:
	st	SV_HOLD(a1)
.done:
	movem.l	(sp)+, d0/a0-a1
	move.b	#$df, MFP_ISRA.w	; Timer A's in-service bit off
	rte
snd_vars:
	dc.l	0
	dc.w	0, 0
	dc.b	0
	even

; TOS's joystick vector, called from its IKBD interrupt with a0 at the
; joystick packet: the joystick port is its third byte (bit 0 up, 1 down,
; 2 left, 3 right, 7 fire). The mouse vector, called the same way: the
; header's bits 0-1 are the mouse buttons, where TOS's mouse mode puts the
; joystick port's fire button. Both run as part of the RAM copy and go on
; to TOS's handlers.
joy_handler:
	move.l	a1, -(sp)
	lea	joy_state(pc), a1
	move.b	2(a0), (a1)
	move.l	(sp)+, a1
	move.l	old_joyvec(pc), -(sp)
	rts
mouse_handler:
	move.l	a1, -(sp)
	lea	mouse_buttons(pc), a1
	move.b	(a0), (a1)
	and.b	#$03, (a1)
	move.l	(sp)+, a1
	move.l	old_mousevec(pc), -(sp)
	rts
old_joyvec:
	dc.l	0
old_mousevec:
	dc.l	0
joy_state:
	dc.b	0
mouse_buttons:
	dc.b	0

; Copy one 160-byte line from a0 to a1 and advance both. Destroys d0-d2,
; d4, d6-d7, a3-a6.
copy_line:
	movem.l	(a0)+, d0-d2/d4/d6-d7/a3-a6
	movem.l	d0-d2/d4/d6-d7/a3-a6, (a1)
	movem.l	(a0)+, d0-d2/d4/d6-d7/a3-a6
	movem.l	d0-d2/d4/d6-d7/a3-a6, 40(a1)
	movem.l	(a0)+, d0-d2/d4/d6-d7/a3-a6
	movem.l	d0-d2/d4/d6-d7/a3-a6, 80(a1)
	movem.l	(a0)+, d0-d2/d4/d6-d7/a3-a6
	movem.l	d0-d2/d4/d6-d7/a3-a6, 120(a1)
	lea	VIDEO_LINE_BYTES(a1), a1
	rts

; Point the video base at the screen at d0 (256-byte aligned); the Shifter
; takes it at the next VBL.
set_screen:
	lsr.l	#8, d0
	move.b	d0, VIDEO_BASE_MID.w
	lsr.w	#8, d0
	move.b	d0, VIDEO_BASE_HI.w
	rts

; Wait for the next VBL.
wait_vbl:
	move.l	FRCLOCK.w, d0
.wait:
	cmp.l	FRCLOCK.w, d0
	beq.s	.wait
	rts

; Wait for a key; ASCII code in d0.b, scancode in bits 16-23.
wait_key:
	move.w	#CON, -(sp)
	move.w	#Bconin, -(sp)
	trap	#13
	addq.l	#4, sp
	rts

msg_wrong_rez:
	dc.b	27,"E","Apple II: bitte in niedriger Aufloesung",13,10
	dc.b	"(320x200) starten. Taste druecken.",13,10,0
msg_no_mem:
	dc.b	27,"E","Apple II: kein Speicher (66 KB).",13,10
	dc.b	"Taste druecken.",13,10,0
msg_cls:
	dc.b	27,"E",0
	even

	include "inc/sidecart_functions.s"

; The NOP tail: this module is the last in the cartridge image, and the
; senders' wait loop must not be the image's last code (see main.s).
	even
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
userfw_end:
