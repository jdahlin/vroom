/* What implementable-items.rs, another crate, is the body of. */
#![feature(extern_item_impls, decl_macro)]

#[eii(weight)]
fn weigh(of: u32) -> u32;

pub fn weighed(of: u32) -> u32 {
    weigh(of) + 1
}

mod inner {
    #[eii(label)]
    pub static LABEL: &'static str;

    #[eii]
    pub fn doubled(a: u32) -> u32 {
        a * 2
    }

    pub macro seven() { 7 }
}
pub use inner::{doubled, label as text_of, seven as lucky, LABEL as TEXT};
