# AT&T movzx/movsx with register operands (glib's gbitlock.c), widths from the registers = MC's
	.text
movzx %al, %ecx
movzx %al, %cx
movzx %al, %rcx
movzx %ax, %ecx
movzx %ax, %rcx
movsx %al, %ecx
movsx %ax, %rcx
movsx %eax, %rcx
movzx %cl, %edx
