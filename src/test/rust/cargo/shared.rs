// a crate whose object two others are linked with: its static is one, and the
// closure that `adder` gives is made by who calls it
#![crate_name = "shared"]

static mut COUNT: u32 = 0;

pub fn count() -> u32 {
    unsafe {
        COUNT += 1;
        COUNT
    }
}

pub fn adder(by: u32) -> impl Fn(u32) -> u32 {
    move |to| to + by
}

#[inline]
pub fn twice() -> u32 {
    count() + count()
}

pub trait Named {
    fn name(&self) -> &'static str;
}

pub struct Thing;

impl Named for Thing {
    fn name(&self) -> &'static str {
        "thing"
    }
}
