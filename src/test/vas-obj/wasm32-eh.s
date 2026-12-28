# vas-obj-flags: -Wa,--no-type-check -mexception-handling
	.tagtype	my_tag i32
	.globl	my_tag
my_tag:
	.functype	thrower (i32) -> ()
	.section	.text.thrower,"",@
	.globl	thrower
	.type	thrower,@function
thrower:
	.functype	thrower (i32) -> ()
	local.get	0
	throw	my_tag
	end_function
	.section	.text.catcher,"",@
	.globl	catcher
	.type	catcher,@function
catcher:
	.functype	catcher (i32) -> (i32)
	try	i32
	local.get	0
	call	thrower
	i32.const	-1
	catch	my_tag
	i32.const	1000
	i32.add
	end_try
	end_function
	.export_name	catcher, catcher
	.section	.text.catcher2,"",@
	.globl	catcher2
	.type	catcher2,@function
catcher2:
	.functype	catcher2 (i32) -> (i32)
	block	i32
	try_table	(catch my_tag 0)
	local.get	0
	call	thrower
	end_try_table
	i32.const	-1
	end_block
	i32.const	2000
	i32.add
	end_function
	.export_name	catcher2, catcher2
