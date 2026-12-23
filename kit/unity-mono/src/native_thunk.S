/* native_thunk.S - x86-64 SysV -> ARM64 AAPCS64 adapter with lifted-code lock + SDL/GL thunk trampolines. */
	.text
	.macro LDG dst, sym
	adrp	x9, \sym
	ldr	\dst, [x9, :lo12:\sym]
	.endm
	.macro STG src, sym
	adrp	x9, \sym
	str	\src, [x9, :lo12:\sym]
	.endm

	/* x86 callee-saved registers are kept in OUR native frame across an unlocked native call: a managed exception
	   (mono_raise_exception) may discard nested lifted frames, after which the per-thread copy in gil.c is stale. */
	.macro SAVE_CS off
	LDG	x10, rsp
	LDG	x11, rbx
	LDG	x12, rbp
	LDG	x13, r12
	stp	x10, x11, [sp, #\off]
	stp	x12, x13, [sp, #(\off + 16)]
	LDG	x10, r13
	LDG	x11, r14
	LDG	x12, r15
	stp	x10, x11, [sp, #(\off + 32)]
	str	x12, [sp, #(\off + 48)]
	.endm
	.macro REST_CS off
	ldp	x10, x11, [sp, #\off]
	ldp	x12, x13, [sp, #(\off + 16)]
	STG	x10, rsp
	STG	x11, rbx
	STG	x12, rbp
	STG	x13, r12
	ldp	x10, x11, [sp, #(\off + 32)]
	ldr	x12, [sp, #(\off + 48)]
	STG	x10, r13
	STG	x11, r14
	STG	x12, r15
	.endm

	.section cd_x86entry,"ax",%progbits
	.globl	__cd_x86_call_native
	.hidden	__cd_x86_call_native
	.type	__cd_x86_call_native, %function
	.p2align 4
__cd_x86_call_native:
	cbz	x14, .Lmissing
	stp	x29, x30, [sp, #-32]!
	mov	x29, sp
	stp	x19, x20, [sp, #16]
	sub	sp, sp, #320
	mov	x19, x14
	mov	w20, w15
	/* 1. read every argument while holding the lifted-code lock (gil.c) */
	LDG	x0, rdi
	LDG	x1, rsi
	LDG	x2, rdx
	LDG	x3, rcx
	LDG	x4, r8
	LDG	x5, r9
	LDG	x16, rsp
	ldr	x6, [x16, #8]
	ldr	x7, [x16, #16]
	stp	x0, x1, [sp, #128]
	stp	x2, x3, [sp, #144]
	stp	x4, x5, [sp, #160]
	stp	x6, x7, [sp, #176]
	LDG	d0, xmm0
	LDG	d1, xmm1
	LDG	d2, xmm2
	LDG	d3, xmm3
	LDG	d4, xmm4
	LDG	d5, xmm5
	LDG	d6, xmm6
	LDG	d7, xmm7
	stp	d0, d1, [sp, #192]
	stp	d2, d3, [sp, #208]
	stp	d4, d5, [sp, #224]
	stp	d6, d7, [sp, #240]
	.irp k, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
	ldr	x10, [x16, #(24 + 8 * \k)]
	str	x10, [sp, #(8 * \k)]
	.endr
	/* 1b. w20 == -2 forces keeplock; bit 31 set forces unlock; else consult __cd_import_keeplock[w20] */
	cmn	w20, #2
	b.eq	.Lkeeplock
	tbnz	w20, #31, 4f
	adrp	x9, __cd_import_keeplock
	add	x9, x9, :lo12:__cd_import_keeplock
	ldrb	w9, [x9, w20, uxtw]
	cbz	w9, 4f
.Lkeeplock:
	ldp	x0, x1, [sp, #128]
	ldp	x2, x3, [sp, #144]
	ldp	x4, x5, [sp, #160]
	ldp	x6, x7, [sp, #176]
	ldp	d0, d1, [sp, #192]
	ldp	d2, d3, [sp, #208]
	ldp	d4, d5, [sp, #224]
	ldp	d6, d7, [sp, #240]
	blr	x19
	stp	x0, x1, [sp, #128]
	stp	d0, d1, [sp, #192]
	bl	cd_gil_yield_native
	b	5f
4:
	SAVE_CS 256
	bl	cd_gil_leave
	ldp	x0, x1, [sp, #128]
	ldp	x2, x3, [sp, #144]
	ldp	x4, x5, [sp, #160]
	ldp	x6, x7, [sp, #176]
	ldp	d0, d1, [sp, #192]
	ldp	d2, d3, [sp, #208]
	ldp	d4, d5, [sp, #224]
	ldp	d6, d7, [sp, #240]
	adrp	x9, cd_calltrace_on
	ldr	w9, [x9, :lo12:cd_calltrace_on]
	cbz	w9, 1f
	mov	w0, w20
	add	x1, sp, #128
	bl	cd_calltrace_enter
	ldp	x0, x1, [sp, #128]
	ldp	x2, x3, [sp, #144]
	ldp	x4, x5, [sp, #160]
	ldp	x6, x7, [sp, #176]
	ldp	d0, d1, [sp, #192]
	ldp	d2, d3, [sp, #208]
	ldp	d4, d5, [sp, #224]
	ldp	d6, d7, [sp, #240]
	blr	x19
	stp	x0, x1, [sp, #128]
	stp	d0, d1, [sp, #192]
	mov	w0, w20
	ldr	x1, [sp, #128]
	bl	cd_calltrace_leave
	b	2f
1:	blr	x19
	stp	x0, x1, [sp, #128]
	stp	d0, d1, [sp, #192]
2:
	bl	cd_gil_enter
	REST_CS 256
5:
	ldp	x0, x1, [sp, #128]
	ldp	d0, d1, [sp, #192]
	adrp	x9, rsp
	ldr	x10, [x9, :lo12:rsp]
	add	x10, x10, #8
	str	x10, [x9, :lo12:rsp]
	STG	x0, rax
	STG	x1, rdx
	STG	d0, xmm0
	STG	d1, xmm1
	add	sp, sp, #320
	ldp	x19, x20, [sp, #16]
	ldp	x29, x30, [sp], #32
	ret
.Lmissing:
	mov	w0, w15
	b	__cd_import_missing
	.size	__cd_x86_call_native, .-__cd_x86_call_native

	.globl	x86_native_thunk
	.hidden	x86_native_thunk
	.type	x86_native_thunk, %function
	.p2align 4
x86_native_thunk:
	adrp	x14, g_native_tgt
	ldr	x14, [x14, :lo12:g_native_tgt]
	adrp	x15, g_native_k
	ldr	w15, [x15, :lo12:g_native_k]
	b	__cd_x86_call_native
	.size	x86_native_thunk, .-x86_native_thunk

	/* native -> x86 callback thunk body (col_cb.c). x16 = struct col_cb * */
	.text
	.globl	col_cb_common
	.hidden	col_cb_common
	.type	col_cb_common, %function
	.p2align 4
col_cb_common:
	stp	x29, x30, [sp, #-160]!
	mov	x29, sp
	stp	x0, x1, [sp, #16]
	stp	x2, x3, [sp, #32]
	stp	x4, x5, [sp, #48]
	stp	x6, x7, [sp, #64]
	stp	d0, d1, [sp, #80]
	stp	d2, d3, [sp, #96]
	stp	d4, d5, [sp, #112]
	stp	d6, d7, [sp, #128]
	add	x0, sp, #16
	add	x1, sp, #160
	mov	x2, x16
	bl	col_cb_dispatch
	ldp	x0, x1, [sp, #16]
	ldp	d0, d1, [sp, #80]
	ldp	x29, x30, [sp], #160
	ret
	.size	col_cb_common, .-col_cb_common

	.section .note.GNU-stack,"",%progbits
