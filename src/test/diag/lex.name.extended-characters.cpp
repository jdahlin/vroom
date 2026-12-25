/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [lex.name]/1: which characters an identifier has, written in UTF-8 or as
   universal-character-names, the named and the delimited ones too */
#define take(a, b) 0
#define opened take(0,
int undeclared = opened\N{LOTUS});
int in_utf8 = b🪷;
int by_number = b\U0001FAB7;
int \N{LOTUS} = 1;
int currency\u20AC = 2;
int \u{e9}t = 3, \N{LATIN SMALL LETTER E WITH ACUTE}ta = 4;
int same = ét + éta + \u00e9t;
#define paste(a, b) a##b
int paste(p, \u00e9) = 5;
int pasted = pé;
int no_name = same\N{NO SUCH NAME};
int αβγ = 6, 日本 = 7, x́ = 8;
int ∂x₂ = 9;
int digit\N{DIGIT ONE} = 10, control\N{NEXT LINE} = 11;
