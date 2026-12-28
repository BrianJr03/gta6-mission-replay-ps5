/* The only code of ours inside the game: called in place of the function that runs one script for a frame, it runs at
 * most one waiting request (core/stub_link.h) and goes on to that function. Everything it needs is in the mailbox.
 * Linked at its offset in the eboot (core/addresses.h), so all distances are right wherever the game is loaded. */
#define MB(field) mailbox + (field)
#define ORIGINAL 0x08
#define STATE 0x10
#define KIND 0x14
#define FUNCTION 0x18
#define BEAT 0x20
#define ARGS 0x28
#define CONTEXT 0x40

	.text
	.globl script_hook
script_hook:
	push %rdi
	push %rsi
	push %rdx
	push %rcx
	sub $8, %rsp                      /* 16-byte aligned for the calls */
	incl MB(BEAT)(%rip)
	mov $1, %eax                      /* waiting */
	cmp %eax, MB(STATE)(%rip)
	jne 9f
	mov $2, %ecx                      /* running: no other thread takes it too */
	lock cmpxchg %ecx, MB(STATE)(%rip)
	jne 9f
	cmpl $0, MB(KIND)(%rip)
	jne 1f
	lea MB(CONTEXT)(%rip), %rdi       /* 0: a script native, it takes a context */
	call *MB(FUNCTION)(%rip)
	jmp 8f
1:	lea script_lock(%rip), %rdi       /* 1: a plain function of two numbers, under the script lock */
	call lock_enter
	mov MB(ARGS)(%rip), %rdi
	mov MB(ARGS + 8)(%rip), %rsi
	call *MB(FUNCTION)(%rip)
	lea script_lock(%rip), %rdi
	call lock_leave
8:	movl $3, MB(STATE)(%rip)          /* done */
9:	add $8, %rsp
	pop %rcx
	pop %rdx
	pop %rsi
	pop %rdi
	jmp *MB(ORIGINAL)(%rip)
	.section .note.GNU-stack,"",@progbits
