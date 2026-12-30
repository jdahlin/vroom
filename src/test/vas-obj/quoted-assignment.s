# a quoted name that is given a value, as an unquoted one is
	.text
	.globl	"a name"
"a name":
	ret
	.globl	"?b@@YAXXZ"
"?b@@YAXXZ" = "a name"
"five" = 5
	movl	$"five", %eax
	call	"?b@@YAXXZ"
