/* rust-run-needs: newer std */
#![feature(transmutability, adt_const_params)]
#![allow(dead_code)]

/* core::mem::TransmuteFrom: which types' bytes are those of others */

use core::cell::UnsafeCell;
use core::marker::PhantomData;
use core::mem::{Assume, MaybeUninit, TransmuteFrom};

struct Question<Src, Dst, const A: Assume>(PhantomData<(Src, Dst)>);
impl<Src, Dst: TransmuteFrom<Src, A>, const A: Assume> Question<Src, Dst, A> {
    fn answer(&self) -> bool {
        true
    }
}
trait Otherwise {
    fn answer(&self) -> bool {
        false
    }
}
impl<Src, Dst, const A: Assume> Otherwise for Question<Src, Dst, A> {}

const VALID: Assume = Assume { alignment: false, lifetimes: false, safety: true, validity: true };
const MOVED: Assume = Assume { alignment: true, lifetimes: false, safety: true, validity: false };

macro_rules! ask {
    ($($assume:ident $src:ty => $dst:ty;)*) => { $(
        println!(
            "{} {} => {}: {}",
            stringify!($assume), stringify!($src), stringify!($dst),
            Question::<$src, $dst, { $assume }>(PhantomData).answer()
        );
    )* };
}
const NOTHING: Assume = Assume::NOTHING;
const SAFETY: Assume = Assume::SAFETY;

#[derive(Clone, Copy)]
#[repr(u8)]
enum Digit { Zero, One, Two }
#[repr(C)]
struct Padded { small: u8, large: u16 }
#[repr(C)]
union Either { digit: Digit, flag: bool }
#[repr(C)]
struct Node { next: &'static Other }
#[repr(C)]
struct Other { next: &'static Node }
enum Void {}

fn main() {
    ask! {
        NOTHING u8 => u8;
        NOTHING u32 => [u8; 4];
        NOTHING [u8; 4] => u32;
        NOTHING u32 => f32;
        NOTHING u32 => u16;
        NOTHING u16 => u32;
        NOTHING bool => u8;
        NOTHING u8 => bool;
        NOTHING char => u32;
        NOTHING u32 => char;
        NOTHING [u8; 1] => Digit;
        NOTHING Digit => u8;
        SAFETY bool => Digit;
        SAFETY Digit => bool;
        SAFETY Digit => Option<bool>;
        SAFETY Option<bool> => Digit;
        SAFETY bool => Either;
        SAFETY Either => Digit;
        SAFETY Either => u8;
        VALID Either => bool;
        VALID u8 => bool;
        VALID u8 => u16;
        SAFETY u32 => Padded;
        SAFETY Padded => u32;
        VALID Padded => u32;
        SAFETY Padded => MaybeUninit<u32>;
        SAFETY MaybeUninit<u8> => u8;
        SAFETY &'static u32 => &'static [u8; 4];
        SAFETY &'static [u8; 4] => &'static u32;
        MOVED &'static [u8; 4] => &'static u32;
        SAFETY &'static u8 => &'static mut u8;
        SAFETY &'static mut u8 => &'static u8;
        SAFETY &'static mut bool => &'static mut u8;
        SAFETY &'static bool => &'static u8;
        SAFETY &'static u8 => &'static UnsafeCell<u8>;
        SAFETY &'static mut u8 => &'static mut UnsafeCell<u8>;
        MOVED &'static Node => &'static Other;
        SAFETY Void => u128;
        SAFETY () => Void;
        SAFETY [u8; 0] => ();
        VALID u32 => char;
    }
    let bytes: [u8; 4] = unsafe { TransmuteFrom::<u32, { NOTHING }>::transmute(0x01020304) };
    println!("{:?}", bytes);
}
