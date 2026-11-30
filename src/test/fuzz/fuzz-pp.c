/*
 * fuzz-pp: the preprocessor on one in-memory translation unit.
 *
 * The input is split at \x01 bytes into the main file and up to three
 * headers:
 *
 *   /fuzz/main.c \x01 /fuzz/a.h \x01 /fuzz/b.h \x01 /fuzz/sys/c.h
 *
 * /fuzz/sys is the only search directory (a system one), so "a.h", "b.h"
 * resolve next to the includer and <c.h>, "sys/c.h" through the path.  A
 * leading \x02 byte selects assembler-with-cpp mode.  Nothing touches the
 * file system: lex::file_get_hook serves the files, the header cache is off.
 *
 * Oracles: ASan/UBSan, the fuzzer's timeout (hangs), and a few invariants
 * on every delivered token (spelling, location).  Output is cut off after
 * MAXOUT tokens: exponential macros are legal and clang explodes on them too.
 */
#include <fcntl.h>
#include <setjmp.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>

#include "common/intern.h"
#include "frontend/lex/lex.h"
#include "frontend/pp/pp.h"
#include "fuzz.h"

#define MAXIN (256u << 10)
#define MAXOUT 200000
#define INTERN_MAX 900000

enum { NFILE = 4 };
static const char *const names[NFILE] = { "/fuzz/main.c", "/fuzz/a.h", "/fuzz/b.h", "/fuzz/sys/c.h" };
static lex::File files[NFILE];
static bool present[NFILE];
static int devnull, print;	/* FUZZ_PP_PRINT=1: tokens and diagnostics to stderr */

/* a few predefines in the style of ppdata-predef.inc (small: <built-in> is immortal) */
static const char predef[] =
	"#define __STDC__ 1\n"
	"#define __STDC_VERSION__ 201112L\n"
	"#define __GNUC__ 4\n"
	"#define __aarch64__ 1\n"
	"#define __CHAR_BIT__ 8\n"
	"#define __INT_MAX__ 2147483647\n"
	"#define __SIZE_TYPE__ long unsigned int\n"
	"#define __ARM_ACLE_VERSION(year,quarter,patch) (100 * (year) + 10 * (quarter) + (patch))\n"
	"#define __has_include_fuzz(x) __has_include(x)\n";

static const lex::File *hook(const char *path, size_t len)
{
	for (int i = 0; i < NFILE; i++)
		if (present[i] && strlen(names[i]) == len && !memcmp(names[i], path, len))
			return &files[i];
	return NULL;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	(void)argc, (void)argv;
	setenv("VPP_NOHC", "1", 1);		/* the header cache keys on files: they are new every time */
	setenv("VPP_NODIRCACHE", "1", 1);	/* /fuzz does not exist */
	print = getenv("FUZZ_PP_PRINT") != NULL;
	devnull = print ? 2 : open("/dev/null", O_WRONLY);
	common::intern_init();
	lex::file_get_hook = hook;
	return 0;
}

/* lex [d, d + n) as file i (interning: the source must then stay) */
static char *load(int i, const uint8_t *d, size_t n, void *scr)
{
	char *s = static_cast<char *>(malloc(n + 128));
	lex::Token *t = static_cast<lex::Token *>(malloc((n + 2) * sizeof(lex::Token)));

	memcpy(s, d, n);
	memset(s + n, 0, 128);
	files[i] = (lex::File){ .path = names[i], .src = s, .size = (uint32_t)n };
	files[i].ntok = lex::tokenize(s, n, t, scr);
	files[i].tok = t;
	present[i] = true;
	return s;
}

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
	pp::Opts o = { 0 };
	const char *dirs[] = { "/fuzz/sys" };
	char *src[NFILE] = { 0 };
	uint32_t before = common::intern_count();
	jmp_buf jb;
	pp::Context *p;
	void *scr;
	char *sp;

	if (n > MAXIN || before > INTERN_MAX)
		return 0;
	if (n && d[0] == 2) {
		o.asm_mode = 1;
		d++, n--;
	}
	scr = malloc(lex::scratch_size(n));
	for (int i = 0; i < NFILE; i++) {
		const uint8_t *e = static_cast<const uint8_t *>(i < NFILE - 1 ? memchr(d, 1, n) : NULL);
		size_t l = e ? (size_t)(e - d) : n;

		src[i] = load(i, d, l, scr);
		if (!e)
			break;
		d += l + 1;
		n -= l + 1;
	}
	free(scr);

	o.main = names[0];
	o.dirs = dirs;
	o.ndirs = 1;
	o.nquote = 0;
	o.nsys1 = 0;	/* no system directories */
	o.predef = predef;
	o.unsigned_char = 1;
	o.errfd = devnull;
	o.target = pp::PP_LINUX_AARCH64;
	p = pp::pp_open(&o);
	if (!p)
		goto out;	/* a fatal error in the main file */
	sp = static_cast<char *>(malloc(MAXIN + 64));
	pp::fatal_jump_set(p, &jb);
	if (!setjmp(jb)) {
		pp::ptok t;

		for (unsigned k = 0; k < MAXOUT; k++) {
			const char *name;
			uint32_t nl, line, col;
			size_t l;

			pp::token_next(p, &t);
			if (t.kind == lex::LEX_TOKEN_EOF)
				break;
			FUZZ_CHECK(t.kind <= pp::PP_TOKEN_KIND_DIRECTIVE_LINE, "kind %u", t.kind);
			FUZZ_CHECK(t.kind == lex::LEX_TOKEN_IDENTIFIER ? t.id != 0 : 1, "identifier without id");
			if (t.len <= MAXIN) {
				const char *s = pp::token_spell(&t, sp, &l);

				FUZZ_CHECK(l <= t.len, "spelling %zu > %u", l, t.len);
				if (print)
					fprintf(stderr, "%s%.*s", t.flags & lex::LEX_TOKEN_FLAG_LINE_START ? "\n" : t.flags & lex::LEX_TOKEN_FLAG_SPACE_BEFORE ? " " : "", (int)l, s);
				if (t.kind == lex::LEX_TOKEN_IDENTIFIER)
					FUZZ_CHECK(common::intern_ents[t.id].len == l && !memcmp(common::intern_ents[t.id].s, s, l),
						   "identifier spelling vs id %u", t.id);
			}
			(void)pp::location_describe(p, t.loc, &name, &nl, &line, &col);	/* line may be 0: #line 0 */
		}
	}
	if (print)
		fprintf(stderr, "\n[%d errors]\n", pp::error_count(p));
	pp::pp_close(p);
	free(sp);
out:
	for (int i = 0; i < NFILE; i++) {
		if (present[i]) {
			free((void *)files[i].tok);
			if (common::intern_count() == before)
				free(src[i]);
		}
		present[i] = false;
	}
	return 0;
}
