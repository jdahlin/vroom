# vas-obj-flags: -Wa,--no-type-check -mexception-handling
	.tagtype	my_tag i32
	.tagtype	ext_tag i64
	.import_module	ext_tag, env
	.import_name	ext_tag, ext_tag
	.functype	thrower (i32) -> ()
	.section	.text.rethrow,"",@
	.globl	throw_ext
	.type	throw_ext,@function
throw_ext:
	.functype	throw_ext (i64) -> ()
	local.get	0
	throw	ext_tag
	end_function
	.export_name	throw_ext, throw_ext
	.section	.text.throw2,"",@
	.globl	throw2
	.type	throw2,@function
throw2:
	.functype	throw2 () -> ()
	i32.const	5
	throw	my_tag
	end_function
	.export_name	throw2, throw2
