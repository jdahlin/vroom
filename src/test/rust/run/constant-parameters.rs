/* rust-run-needs: newer std */
#![feature(
    adt_const_params,
    unsized_const_params,
    generic_const_exprs,
    generic_const_items,
    derive_from,
    derive_coerce_pointee
)]
#![allow(incomplete_features, dead_code)]

/* const parameters that are of structs, enums, tuples, arrays, strings and
   128-bit integers, constants with generic parameters, and what a type's
   constant may be of */

use std::fmt::Debug;
use std::from::From;
use std::marker::{CoercePointee, ConstParamTy, PhantomData};

#[derive(PartialEq, Eq, ConstParamTy, Debug, Clone, Copy)]
enum Shape {
    Empty,
    Circle(u8),
    Box { wide: u16, high: u16 },
}

#[derive(PartialEq, Eq, ConstParamTy, Debug)]
struct Options {
    name: &'static str,
    levels: [u8; 3],
    shape: Shape,
    is_on: bool,
}

struct Tool<const O: Options>;

impl<const O: Options> Tool<O> {
    const NAME: &'static str = O.name;
    fn total(&self) -> u32 {
        O.levels.iter().map(|n| *n as u32).sum()
    }
    fn area(&self) -> u32 {
        match O.shape {
            Shape::Empty => 0,
            Shape::Circle(r) => 3 * r as u32 * r as u32,
            Shape::Box { wide, high } => wide as u32 * high as u32,
        }
    }
}

const SMALL: Options =
    Options { name: "small", levels: [1, 2, 3], shape: Shape::Circle(4), is_on: true };

trait Which {
    const NUMBER: u32;
}
struct Of<const S: Shape>;
impl Which for Of<{ Shape::Empty }> {
    const NUMBER: u32 = 1;
}
impl Which for Of<{ Shape::Circle(2) }> {
    const NUMBER: u32 = 2;
}
impl Which for Of<{ Shape::Box { wide: 1, high: 2 } }> {
    const NUMBER: u32 = 3;
}

fn text<const S: &'static str>() -> usize {
    S.len()
}
fn pair<const P: (i8, char)>() -> (i8, char) {
    P
}
fn wide<const N: u128>() -> u128 {
    N
}
fn negative<const N: i128>() -> i128 {
    N
}

/* { N + 1 } */
#[derive(Debug, PartialEq)]
struct Row<const N: usize>([u8; N]);
impl<const N: usize> Row<N> {
    fn longer(&self, last: u8) -> Row<{ N + 1 }>
    where
        [(); N + 1]:,
    {
        let mut made = [last; N + 1];
        made[..N].copy_from_slice(&self.0);
        Row(made)
    }
}
fn bytes_of<T: Copy>(_: T) -> [u8; size_of::<T>()] {
    [7; size_of::<T>()]
}

/* const items with generic parameters */
const TWICE<const N: usize>: usize = N * 2;
const NOTHING<T>: Option<T> = None;
trait Named {
    const LIST<const N: usize>: [u8; N];
}
impl Named for u8 {
    const LIST<const N: usize>: [u8; N] = [9; N];
}

#[derive(Clone, PartialEq, Debug)]
struct Filled<T, const N: usize = 2>([T; N]);

#[derive(From, Debug)]
struct Meters(u32);

#[derive(CoercePointee)]
#[repr(transparent)]
struct Pointer<'a, #[pointee] T: ?Sized> {
    to: &'a T,
}
impl<'a, T: ?Sized> std::ops::Deref for Pointer<'a, T> {
    type Target = T;
    fn deref(&self) -> &T {
        self.to
    }
}

struct Tagged<T, const TAG: Shape>(PhantomData<T>);

fn main() {
    let tool = Tool::<SMALL>;
    println!("{} {} {}", Tool::<SMALL>::NAME, tool.total(), tool.area());
    let other = Tool::<
        {
            Options {
                name: "box",
                levels: [250; 3],
                shape: Shape::Box { wide: 30, high: 40 },
                is_on: false,
            }
        },
    >;
    println!("{} {}", other.total(), other.area());
    println!(
        "{} {} {}",
        Of::<{ Shape::Empty }>::NUMBER,
        Of::<{ Shape::Circle(1 + 1) }>::NUMBER,
        Of::<{ Shape::Box { high: 2, wide: 1 } }>::NUMBER
    );
    println!("{} {}", text::<"four">(), text::<"">());
    println!("{:?}", pair::<{ (-3, 'x') }>());
    println!("{:x}", wide::<0x0123456789abcdef_fedcba9876543210>());
    println!("{} {}", negative::<-1>(), negative::<{ i128::MIN }>());

    println!("{:?}", Row([1, 2]).longer(3).longer(4));
    println!("{:?} {:?}", bytes_of(1u32), bytes_of('a').len());

    let sized = [0u8; TWICE::<3>];
    println!("{} {:?}", sized.len(), NOTHING::<String>);
    println!("{:?}", <u8 as Named>::LIST::<3>);
    match 8 {
        TWICE::<3> => println!("six"),
        TWICE::<4> => println!("eight"),
        _ => println!("neither"),
    }

    let filled = Filled([(); 2]);
    println!("{:?} {}", filled, filled.clone() == filled);
    println!("{:?}", Meters::from(12));
    let number = 5;
    let shown: Pointer<dyn Debug> = Pointer { to: &number };
    println!("{:?}", &*shown);
    println!("{}", size_of::<Tagged<u8, { Shape::Empty }>>());
}
