//% flags -std=c17
/* a universal-character-name that names no character, or one an identifier does not have, is of no identifier */
#define a 1
#define paste(x, y) x##y
int no_name = a\N{NOT A NAME};
int too_large = a\u{110000000};
/* (C23's and C++'s only) */
int mathematical = a∂b;
int basic = \u{20}a;
int paste(x, \N{no});
int paste(x, \u{20});
int paste(x, \u{e9});
int same = xé;
