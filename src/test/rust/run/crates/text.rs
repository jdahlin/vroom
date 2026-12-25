/* of the 2015 edition, where a path may begin at the crate's root */
#![no_std]
#![no_main]

extern crate core as c;

mod inside {
    pub fn twice(n: u32) -> u32 {
        n * 2
    }
}

pub mod counts {
    use inside::twice;
    pub fn four(n: u32) -> u32 {
        twice(::inside::twice(n))
    }
}

pub trait Length {
    fn length(&self) -> usize;
    fn is_long(&self) -> bool {
        self.length() > LONG
    }
}

pub const LONG: usize = 5;

impl Length for str {
    fn length(&self) -> usize {
        c::cmp::max(self.len(), 1)
    }
}

#[macro_export]
macro_rules! length {
    ($text:expr) => {
        $crate::Length::length($text)
    };
}

#[macro_export]
macro_rules! both {
    ($a:expr, $b:expr) => {
        length!($a) + length!($b)
    };
}

#[cfg(feature = "loud")]
pub fn voice() -> &'static str {
    "loud"
}
#[cfg(not(feature = "loud"))]
pub fn voice() -> &'static str {
    "quiet"
}

#[cfg(quick)]
pub const QUICK: bool = true;
#[cfg(not(quick))]
pub const QUICK: bool = false;
