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

/* who calls it makes it: what is in the body is still one */
pub fn times<T: Fn(u32) -> u32>(change: T) -> u32 {
    static mut TIMES: u32 = 0;
    struct Step(u32);
    impl Step {
        fn next(&self) -> u32 {
            unsafe {
                TIMES += self.0;
                TIMES
            }
        }
    }
    change(Step(1).next())
}

/* the bodies of a call are of one place: `between` makes one of the two, and the
   program both, in its own order */
macro_rules! counters {
    ($($name:ident)*) => {
        $(pub fn $name<T: Named>(_: &T) -> u32 {
            static mut CALLS: u32 = 0;
            unsafe {
                CALLS += 1;
                CALLS
            }
        })*
    };
}

counters! { first second }
counters! { third fourth }

/* (two values of one place, as well) */
macro_rules! tables {
    ($($name:ident: $step:expr,)*) => {
        $(pub const $name: fn() -> u32 = {
            static mut USES: u32 = 0;
            fn next() -> u32 {
                unsafe {
                    USES += $step;
                    USES
                }
            }
            next
        };)*
    };
}

tables! { BY_ONE: 1, BY_TEN: 10, }
tables! { BY_TWO: 2, BY_FIVE: 5, }

pub trait Named {
    fn name(&self) -> &'static str;
}

pub struct Thing;

impl Named for Thing {
    fn name(&self) -> &'static str {
        "thing"
    }
}
