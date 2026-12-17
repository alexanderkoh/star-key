; plat_wram_call(bank, fn): runs fn with work RAM bank `bank` in the window
; 0xD000-0xDFFF, on a stack at the top of that bank. See wram.h for the
; layout and the rules for fn.
;
; sdcccall(1): A = bank, DE = fn. Every register may be clobbered.

	.module wram_call
	.globl	_plat_wram_call
	.globl	_plat_wram_get
	.globl	_plat_wram_put
	.globl	_mul_r

SVBK = 0x70			; FF70, work RAM bank select

	.area	_CODE

_plat_wram_call::
	ld	c, a
	ldh	a, (SVBK)
	and	#7
	jr	nz, 1$
	inc	a			; 0 selects bank 1
1$:	cp	c
	jr	nz, 2$
	ld	h, d			; already in that bank: a plain call,
	ld	l, e			; fn returns straight to the caller
	jp	(hl)
2$:	ld	b, a			; B: the bank to go back to
	ldhl	sp, #0			; HL: the caller's stack
	ld	a, c
	ldh	(SVBK), a		; first the bank, then the stack (wram.h)
	ld	sp, #0xE000
	push	hl
	push	bc
	ld	hl, #3$
	push	hl
	ld	h, d
	ld	l, e
	jp	(hl)
3$:	pop	bc
	pop	hl
	ld	sp, hl			; first the stack, then the bank
	ld	a, b
	ldh	(SVBK), a
	ret

; plat_wram_get(bank, p): _mul_r[0..63] = 64 bytes at p in work RAM bank
; `bank`. plat_wram_put(bank, p): the other way. A = bank, DE = p. Nothing
; touches the stack while the other bank is in the window, and interrupts
; are off for that time.
_plat_wram_get::
	ld	b, a
	ldh	a, (SVBK)
	ld	c, a			; C: the bank to go back to
	ld	hl, #_mul_r
	di
	ld	a, b
	ldh	(SVBK), a
	ld	b, #64
1$:	ld	a, (de)
	inc	de
	ld	(hl+), a
	dec	b
	jr	nz, 1$
	ld	a, c
	ldh	(SVBK), a
	ei
	ret

_plat_wram_put::
	ld	b, a
	ldh	a, (SVBK)
	ld	c, a
	ld	hl, #_mul_r
	di
	ld	a, b
	ldh	(SVBK), a
	ld	b, #64
1$:	ld	a, (hl+)
	ld	(de), a
	inc	de
	dec	b
	jr	nz, 1$
	ld	a, c
	ldh	(SVBK), a
	ei
	ret
