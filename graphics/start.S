	.globl _start
_start:
	mov x0, sp
	mov x1, #0
	adrp x2, main
	add x2, x2, :lo12:main
	adrp x3, none
	add x3, x3, :lo12:none
	and sp, x0, #-16
	b __libc_init
	.section .rodata
	.balign 8
none:	.quad -1, 0, 0, 0
