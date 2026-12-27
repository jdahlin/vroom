// Where #[eii] and its attributes may be.
/* rust-fail-flags: --edition=2021 */
#![feature(extern_item_impls)]

#[eii]
struct Wrong;

#[eii(twice)]
fn twice() {}

#[eii]
static NAMELESS: u64;

#[twice]
const NO: u8 = 1;

struct S;
impl S {
    #[eii]
    fn method() {}
}

#[some::path]
fn main() {
    #[eii]
    fn inner() {}
}
