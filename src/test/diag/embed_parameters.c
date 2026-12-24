/* diag-flags: -std=c23 */
/* #embed's parameters: malformed ones (they dropped the directive without a word) */
static const int a[] = {
#embed "embed_parameters.c" limit(
    1,
#embed "embed_parameters.c" limit()
    2,
#embed "embed_parameters.c" limit(-1)
    3,
#embed "embed_parameters.c" limit(1
    4,
#embed "embed_parameters.c" prefix(1,
    5,
#embed "embed_parameters.c" limit
    6,
#embed "embed_parameters.c" limit(1) limit(2)
    7,
#embed "embed_parameters.c" nothing(1)
    8,
#embed "embed_parameters.c" limit(1 2)
    9,
#embed "embed_parameters.c" prefix([1})
    10,
#embed "embed_parameters.c" limit(defined X)
    11,
#embed "embed_parameters.c" clang::
    12,
#embed "embed_parameters.c" limit(1,2)
    13,
#embed "embed_parameters.c" \
limit((1, 2))
    14,
};
/* a parameter __has_embed does not know: the answer is 0, whatever follows */
#if __has_embed("embed_parameters.c" unknown limit(1)) || \
    __has_embed("embed_parameters.c" limit(1) unknown) || \
    __has_embed("embed_parameters.c" unknown vendor::unknown(1) limit(1))
#error unknown parameters
#endif
#if __has_embed("embed_parameters.c" limit(1, 2))
#endif
