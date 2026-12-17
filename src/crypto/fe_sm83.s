; SM83 multiplication for GF(2^255 - 19) in radix 2^8.
;
; Products come from a 128 KiB table of a*b (tools/gen/multab.py) in ROM
; banks 2..9: row a sits in bank 2 + (a >> 5) at 0x4000 + (a & 31) * 0x200,
; 256 low bytes then 256 high bytes, indexed by b. Schoolbook operand
; scanning: one table row (one bank switch) per byte of the first operand,
; 32 unrolled multiply-accumulates per row at 23 M-cycles each.
;
; While a table bank is mapped the code at 0x4000-0x7FFF is gone, so:
;  - this file must link below 0x4000 (the Makefile links it first and
;    tools/romsize.py checks the map);
;  - operands are copied to RAM first (they may be ROM constants);
;  - interrupts are off for one row at a time (about 800 M-cycles, below
;    the 1024 M-cycles between timer overflows, so none is lost) and the
;    caller's bank (__current_bank) is restored before they come back on.
; Assumes interrupts are enabled on entry.
;
; Calling convention (SDCC 4.6 sdcccall(1), SM83): first pointer in DE,
; second in BC, third on the stack (popped by the callee). All registers
; may be clobbered.

	.module fe_sm83
	.globl	_fe25519_mul
	.globl	_fe25519_square
	.globl	_bigint_mul256
	.globl	_fe25519_mul_count
	.globl	__current_bank
	.globl	_fe25519_add
	.globl	_fe25519_sub
	.globl	_fe25519_cmov
	.globl	_banked_copy96
	.globl	_fe_sm83_end

MULTAB_BANK0 = 2
SQ_BANK = 42
MBC_ROMB0 = 0x2000

	.area	_HRAM
_mul_b::	.ds	32		; second operand (ldh-addressable)
_mul_r::	.ds	64		; product; one HRAM page, so inc e never wraps

	.area	_DATA
_mul_a::	.ds	32		; first operand
mul_out:	.ds	2		; result pointer
sq_i:		.ds	1
sq_entry:	.ds	2

	.area	_CODE

; r = x * y mod 2^256 - 38   (DE = r, BC = x, stack = y)
_fe25519_mul::
	call	save_out_copy_a
	ldhl	sp, #2
	ld	a, (hl+)
	ld	h, (hl)
	ld	l, a
	call	copy_hl_to_b
	call	mul256_core
	call	reduce_core
	call	store_r32
	pop	hl
	pop	af
	jp	(hl)

; r = x^2 mod 2^256 - 38   (DE = r, BC = x)
_fe25519_square::
	call	save_out_copy_a
	ld	hl, #_mul_a
	call	copy_hl_to_b
	call	sqr256_core
	call	reduce_core
	jp	store_r32

; r[64] = a[32] * b[32]   (DE = r, BC = a, stack = b)
_bigint_mul256::
	call	save_out_copy_a
	ldhl	sp, #2
	ld	a, (hl+)
	ld	h, (hl)
	ld	l, a
	call	copy_hl_to_b
	call	mul256_core
	ld	hl, #mul_out
	ld	a, (hl+)
	ld	h, (hl)
	ld	l, a
	ld	c, #<_mul_r
	ld	e, #64
1$:	ldh	a, (c)
	inc	c
	ld	(hl+), a
	dec	e
	jr	nz, 1$
	pop	hl
	pop	af
	jp	(hl)

; mul_out = DE; _mul_a = 32 bytes at BC
save_out_copy_a:
	ld	hl, #mul_out
	ld	(hl), e
	inc	hl
	ld	(hl), d
	ld	hl, #_mul_a
	ld	e, #32
1$:	ld	a, (bc)
	inc	bc
	ld	(hl+), a
	dec	e
	jr	nz, 1$
	ret

; _mul_b = 32 bytes at HL
copy_hl_to_b:
	ld	c, #<_mul_b
	ld	e, #32
1$:	ld	a, (hl+)
	ldh	(c), a
	inc	c
	dec	e
	jr	nz, 1$
	ret

; *mul_out = _mul_r[0..31]; count one field multiplication
store_r32:
	ld	hl, #mul_out
	ld	a, (hl+)
	ld	h, (hl)
	ld	l, a
	ld	c, #<_mul_r
	ld	e, #32
1$:	ldh	a, (c)
	inc	c
	ld	(hl+), a
	dec	e
	jr	nz, 1$
	ld	hl, #_fe25519_mul_count
	inc	(hl)
	ret	nz
	inc	hl
	inc	(hl)
	ret

; _mul_r[0..63] = _mul_a * _mul_b
mul256_core:
	xor	a
	ld	c, #<_mul_r
	ld	e, #64
1$:	ldh	(c), a
	inc	c
	dec	e
	jr	nz, 1$
	ld	d, #0xFF
	ld	e, #<_mul_r		; E = low byte of &R[i]
2$:	ld	a, e
	sub	a, #<_mul_r		; i
	ld	c, a
	ld	b, #0
	ld	hl, #_mul_a
	add	hl, bc
	ld	a, (hl)			; a_i
	call	row_with_a		; R[i..i+31] += a_i * B, R[i+32] = carry; E += 32
	ld	a, e
	sub	a, #31
	ld	e, a
	cp	a, #<(_mul_r + 32)
	jr	nz, 2$
	ret

; R[i..i+31] += A * _mul_b[0..31]; R[i+32] = final carry.
; In: A = multiplier byte, D = 0xFF, E = low byte of &R[i]. Out: E += 32.
row_with_a:
	call	row_setup
mac_block:				; 32 blocks of MAC_SIZE bytes; block J uses b_J
	J = 0
	.rept	32
	ldh	a, (#_mul_b + J)	; b_j                        3
	ld	l, a			;                             1
	ld	a, (de)			; r                          2
	add	a, (hl)			; + lo(A*b_j)                 2
	inc	h			; (inc/dec keep CY)           1
	ld	b, (hl)			; hi(A*b_j)                   2
	dec	h			;                             1
	jr	nc, .+3			; same time either way        3
	inc	b
	add	a, c			; + carry                     1
	ld	(de), a			;                             2
	inc	e			;                             1
	ld	a, b			;                             1
	adc	a, #0			; hi + CY: never overflows    2
	ld	c, a			; carry out                   1
	J = J + 1
	.endm
	ld	a, c
	ld	(de), a
	ldh	a, (__current_bank)
	ld	(#MBC_ROMB0), a
	ei
	ret
MAC_SIZE = 18

; Map the table row of multiplier A: bank switch (interrupts off), H = row
; page, C = 0. Clobbers A, B.
row_setup:
	ld	b, a
	swap	a
	rrca
	and	a, #0x07		; A >> 5
	add	a, #MULTAB_BANK0
	di
	ld	(#MBC_ROMB0), a
	ld	a, b
	and	a, #0x1F
	add	a, a
	add	a, #0x40
	ld	h, a
	ld	c, #0
	ret

; _mul_r[0..63] = _mul_a^2 (needs _mul_b = _mul_a).
; Off-diagonal products a_i * a_j (i < j) by entering the MAC block at
; column i + 1, then doubling, then adding the squares a_i^2.
sqr256_core:
	xor	a
	ld	c, #<_mul_r
	ld	e, #64
1$:	ldh	(c), a
	inc	c
	dec	e
	jr	nz, 1$
	xor	a
	ld	(#sq_i), a
	ld	hl, #(mac_block + MAC_SIZE)
	ld	a, l
	ld	(#sq_entry), a
	ld	a, h
	ld	(#sq_entry + 1), a
2$:	ld	a, (#sq_i)		; row i = 0..30
	ld	c, a
	add	a, a
	add	a, #<(_mul_r + 1)
	ld	e, a			; E = low byte of &R[2i + 1]
	ld	d, #0xFF
	ld	b, #0
	ld	hl, #_mul_a
	add	hl, bc
	ld	a, (hl)			; a_i
	call	sqr_row			; R[2i+1 .. i+31] += a_i * a_(i+1..31), R[i+32] = carry
	ld	hl, #sq_entry
	ld	a, (hl)
	add	a, #MAC_SIZE
	ld	(hl+), a
	ld	a, (hl)
	adc	a, #0
	ld	(hl), a
	ld	hl, #sq_i
	inc	(hl)
	ld	a, (hl)
	cp	a, #31
	jr	nz, 2$
	ld	hl, #_mul_r		; double: no carry out (2 * sum < 2^512)
	and	a, a
	.rept	64
	rl	(hl)
	inc	l
	.endm
	ld	a, #SQ_BANK		; add a_i^2 at R[2i], R[2i+1], one carry chain
	di
	ld	(#MBC_ROMB0), a
	ld	bc, #_mul_a
	ld	de, #_mul_r
	ld	h, #0x40
	and	a, a
	.rept	32
	ld	a, (bc)
	inc	bc
	ld	l, a
	ld	a, (de)
	adc	a, (hl)
	ld	(de), a
	inc	e
	inc	h
	ld	a, (de)
	adc	a, (hl)
	ld	(de), a
	inc	e
	dec	h
	.endm
	ldh	a, (__current_bank)
	ld	(#MBC_ROMB0), a
	ei
	ret

; Enter the MAC block at the address in sq_entry with row A mapped; the
; block's own ret comes back to sqr_row's caller.
sqr_row:
	ld	b, a
	ld	a, (#sq_entry)
	ld	l, a
	ld	a, (#sq_entry + 1)
	ld	h, a
	push	hl
	ld	a, b
	jp	row_setup		; its ret pops the entry address

; _mul_r[0..31] = _mul_r[0..31] + 38 * _mul_r[32..63] mod 2^256 - 38
reduce_core:
	ld	hl, #(_mul_r + 32)
	ld	de, #_mul_b
	ld	b, #32
1$:	ld	a, (hl+)
	ld	(de), a
	inc	e
	dec	b
	jr	nz, 1$
	ld	d, #0xFF
	ld	e, #<_mul_r
	ld	a, #38
	call	row_with_a		; R[0..31] += 38 * hi, carry c <= 38 in R[32]
	ldh	a, (#_mul_r + 32)
	ld	l, a
	ld	h, #0
	add	hl, hl			; 2c
	ld	b, h
	ld	c, l
	add	hl, hl
	add	hl, hl
	add	hl, hl
	add	hl, hl			; 32c
	add	hl, bc
	add	hl, bc
	add	hl, bc			; 38c <= 1444
	ld	de, #_mul_r
	ld	a, (de)
	add	a, l
	ld	(de), a
	inc	e
	ld	a, (de)
	adc	a, h
	ld	(de), a
	inc	e
	ld	b, #30
2$:	ld	a, (de)
	adc	a, #0
	ld	(de), a
	inc	e
	dec	b			; keeps CY
	jr	nz, 2$
	ld	a, #0
	adc	a, #0			; final carry 0/1: then R < 1444
	cpl
	inc	a			; 0x00 or 0xFF
	and	a, #38
	ld	b, a
	ld	de, #_mul_r
	ld	a, (de)
	add	a, b
	ld	(de), a
	inc	e
	ld	a, (de)
	adc	a, #0
	ld	(de), a
	ret

; r = x + y mod 2^256 - 38   (DE = r, BC = x, stack = y). r may alias x or y.
_fe25519_add::
	ldhl	sp, #2
	ld	a, (hl+)
	ld	h, (hl)
	ld	l, a			; HL = y
	push	de
	ld	a, (bc)
	inc	bc
	add	a, (hl)
	inc	hl
	ld	(de), a
	inc	de
	.rept	31
	ld	a, (bc)
	inc	bc			; 16-bit inc keeps CY
	adc	a, (hl)
	inc	hl
	ld	(de), a
	inc	de
	.endm
	sbc	a, a			; -CY
	and	a, #38
	pop	hl
	push	hl
	add	a, (hl)
	ld	(hl+), a
	.rept	31
	ld	a, (hl)
	adc	a, #0
	ld	(hl+), a
	.endm
	sbc	a, a			; second carry leaves r < 38: r0 + 38 fits
	and	a, #38
	pop	hl
	add	a, (hl)
	ld	(hl), a
	pop	hl
	pop	af
	jp	(hl)

; r = x - y mod 2^256 - 38   (DE = r, BC = x, stack = y). r may alias x or y.
_fe25519_sub::
	ldhl	sp, #2
	ld	a, (hl+)
	ld	h, (hl)
	ld	l, a			; HL = y
	push	de
	ld	a, (bc)
	inc	bc
	sub	a, (hl)
	inc	hl
	ld	(de), a
	inc	de
	.rept	31
	ld	a, (bc)
	inc	bc
	sbc	a, (hl)
	inc	hl
	ld	(de), a
	inc	de
	.endm
	sbc	a, a			; -borrow
	and	a, #38
	ld	b, a
	pop	hl
	push	hl
	ld	a, (hl)
	sub	a, b
	ld	(hl+), a
	.rept	31
	ld	a, (hl)
	sbc	a, #0
	ld	(hl+), a
	.endm
	sbc	a, a			; second borrow leaves r >= 2^256 - 38: r0 >= 218
	and	a, #38
	ld	b, a
	pop	hl
	ld	a, (hl)
	sub	a, b
	ld	(hl), a
	pop	hl
	pop	af
	jp	(hl)

; r = b ? x : r, constant time   (DE = r, BC = x, stack = b in {0,1})
_fe25519_cmov::
	ldhl	sp, #2
	ld	a, (hl)
	cpl
	inc	a			; 0x00 or 0xFF
	ld	h, d
	ld	l, e
	ld	d, a
	ld	e, #32
1$:	ld	a, (bc)
	inc	bc
	xor	a, (hl)
	and	a, d
	xor	a, (hl)
	ld	(hl+), a
	dec	e
	jr	nz, 1$
	pop	hl
	inc	sp
	jp	(hl)

; Copy 96 bytes from a switchable ROM bank: (DE = dst, BC = src in
; 0x4000-0x7FFF, stack = bank). About 700 M-cycles with interrupts off.
_banked_copy96::
	ldhl	sp, #2
	ld	a, (hl)
	ld	h, b
	ld	l, c
	di
	ld	(#MBC_ROMB0), a
	ld	c, #96
1$:	ld	a, (hl+)
	ld	(de), a
	inc	de
	dec	c
	jr	nz, 1$
	ldh	a, (__current_bank)
	ld	(#MBC_ROMB0), a
	ei
	pop	hl
	inc	sp
	jp	(hl)

_fe_sm83_end::
