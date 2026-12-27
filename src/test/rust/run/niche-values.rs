/* rust-run-needs: core */
#![allow(dead_code, unused_imports)]
use std::mem::size_of;

/* which values of a scalar an enum around it takes for its variants without
   data: rustc's choice, which a program may see in the bytes */

unsafe fn read<T, U: Copy>(t: &T) -> U {
    unsafe { *(t as *const T as *const U) }
}

macro_rules! show {
    ($t:ty, $u:ty) => {
        println!(
            "{} {} {} {:?}",
            stringify!($t),
            size_of::<$t>(),
            size_of::<Option<$t>>(),
            unsafe { read::<_, $u>(&None::<$t>) }
        )
    };
}

fn whole() {
    #[repr(u8)] enum A { S=0, T=255 }
    enum A2 { S=0, T=255 }
    #[repr(u8)] enum A3 { S=0, U=100, T=255 }
    #[repr(u8)] enum A4 { S=0, U=1, T=255 }
    #[repr(u8)] enum A5 { S=0, U=254, T=255 }
    #[repr(u8)] enum A6 { S=1,  T=255 }
    #[repr(i8)] enum A7 { S=-128,  T=127 }
    #[repr(i8)] enum A8 { S=-128, U=0, T=127 }
    #[repr(u8)] enum A9 { S=3, U=127, T=128 }
    #[repr(u16)] enum B1 { S=0, T=65535 }
    #[repr(u16)] enum B2 { S=0, T=65534 }
    enum B3 { S=0, T=65534 }
    enum B4 { S=0, T=254 }
    enum B5 { S=0, T=255 }
    enum B6 { S=0, T=254, U=255 }
    show!(A, u8);
    show!(A2, u8);
    show!(A3, u8);
    show!(A4, u8);
    show!(A5, u8);
    show!(A6, u8);
    show!(A7, u8);
    show!(A8, u8);
    show!(A9, u8);
    show!(B1, u16);
    show!(B2, u16);
    show!(B3, u16);
    show!(B4, u8);
    show!(B5, u8);
    show!(B6, u8);
}

fn few() {
    #[repr(u8)] enum A { S=0, T=1 }
    enum A2 { S, T }
    #[repr(u8)] enum B { S=1, T=2 }
    #[repr(u8)] enum B1 { S=0, T=2 }
    #[repr(u8)] enum B2 { S=0 , T}
    #[repr(u8)] enum G { S=60, T=120, U=180, V=240 }
    #[repr(u16)] enum G16 { S=0, T=0x5555, U=0xAAAA }
    #[repr(u8)] enum O { S=5 }
    show!(A, u8);
    show!(A2, u8);
    show!(B, u8);
    show!(B1, u8);
    show!(Option<A>, u8);
    show!(G, u8);
    show!(G16, u16);
    show!(O, u8);
    show!(Option<B2>, u8);
}

enum Two<T> { Value(T), A, B }
enum Three<T> { Value(T), A, B, C }
fn several<T, U: Copy + core::fmt::Debug>(name: &str) {
    unsafe {
        println!(
            "{} {:?} {:?} {:?} {:?} {:?}",
            name,
            read::<_, U>(&Two::<T>::A),
            read::<_, U>(&Two::<T>::B),
            read::<_, U>(&Three::<T>::A),
            read::<_, U>(&Three::<T>::B),
            read::<_, U>(&Three::<T>::C)
        );
    }
}
#[repr(u8)] enum Low { S = 2, E = 100 }
#[repr(u8)] enum Around { S = 250, T = 0, E = 1 }

fn main() {
    whole();
    few();
    show!(char, u32);
    show!(&u8, usize);
    show!(core::cmp::Ordering, u8);
    several::<bool, u8>("bool");
    several::<char, u32>("char");
    several::<Low, u8>("Low");
    several::<Around, u8>("Around");
    several::<core::cmp::Ordering, u8>("Ordering");
    several::<Option<Low>, u8>("Option<Low>");
}
