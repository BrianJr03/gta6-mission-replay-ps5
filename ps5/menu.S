/* The menu in the game, a program of its own: see start_menu in main.c. */
	.section .rodata
	.globl g_menu_elf, g_menu_elf_end
	.balign 16
g_menu_elf:
	.incbin MENU_ELF
g_menu_elf_end:
	.section .note.GNU-stack,"",@progbits
