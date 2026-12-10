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
	sub	sp, sp, #256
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
	b	5f
4:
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
	add	sp, sp, #256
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
	mov	w15, #-1
	b	__cd_x86_call_native
	.size	x86_native_thunk, .-x86_native_thunk

	.globl	x86_thunk_unlock
	.hidden	x86_thunk_unlock
	.type	x86_thunk_unlock, %function
	.p2align 4
x86_thunk_unlock:
	adrp	x14, g_thunk_fn
	ldr	x14, [x14, :lo12:g_thunk_fn]
	mov	w15, #-1
	b	__cd_x86_call_native
	.size	x86_thunk_unlock, .-x86_thunk_unlock

	.globl	x86_thunk_keeplock
	.hidden	x86_thunk_keeplock
	.type	x86_thunk_keeplock, %function
	.p2align 4
x86_thunk_keeplock:
	adrp	x14, g_thunk_fn
	ldr	x14, [x14, :lo12:g_thunk_fn]
	mov	w15, #-2
	b	__cd_x86_call_native
	.size	x86_thunk_keeplock, .-x86_thunk_keeplock

/* Raw GL/EGL stack-mix trampoline: snapshots {gp[6], fp[8], x86_rsp} (120B) + out_d0 (8B) on stack,
   releases GIL, calls g_thunk_mix(g_thunk_fn, &args, &out_d0), re-takes GIL, writes rax/xmm0, pops rsp+=8. */
	.globl	x86_thunk_raw_gl_mix
	.hidden	x86_thunk_raw_gl_mix
	.type	x86_thunk_raw_gl_mix, %function
	.p2align 4
x86_thunk_raw_gl_mix:
	stp	x29, x30, [sp, #-32]!
	mov	x29, sp
	stp	x19, x20, [sp, #16]
	sub	sp, sp, #144
	adrp	x9, g_thunk_fn
	ldr	x19, [x9, :lo12:g_thunk_fn]
	adrp	x9, g_thunk_mix
	ldr	x20, [x9, :lo12:g_thunk_mix]
	LDG	x0, rdi
	LDG	x1, rsi
	LDG	x2, rdx
	LDG	x3, rcx
	LDG	x4, r8
	LDG	x5, r9
	stp	x0, x1, [sp, #0]
	stp	x2, x3, [sp, #16]
	stp	x4, x5, [sp, #32]
	LDG	d0, xmm0
	LDG	d1, xmm1
	LDG	d2, xmm2
	LDG	d3, xmm3
	LDG	d4, xmm4
	LDG	d5, xmm5
	LDG	d6, xmm6
	LDG	d7, xmm7
	stp	d0, d1, [sp, #48]
	stp	d2, d3, [sp, #64]
	stp	d4, d5, [sp, #80]
	stp	d6, d7, [sp, #96]
	LDG	x10, rsp
	str	x10, [sp, #112]
	str	xzr, [sp, #120]
	bl	cd_gil_leave
	mov	x0, x19
	mov	x1, sp
	add	x2, sp, #120
	blr	x20
	mov	x19, x0
	bl	cd_gil_enter
	ldr	d0, [sp, #120]
	adrp	x9, rsp
	ldr	x10, [x9, :lo12:rsp]
	add	x10, x10, #8
	str	x10, [x9, :lo12:rsp]
	STG	x19, rax
	STG	d0, xmm0
	mov	x0, x19
	add	sp, sp, #144
	ldp	x19, x20, [sp, #16]
	ldp	x29, x30, [sp], #32
	ret
	.size	x86_thunk_raw_gl_mix, .-x86_thunk_raw_gl_mix

	.section .note.GNU-stack,"",%progbits
