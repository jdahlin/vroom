/* Crates compiled with this one: each has its own edition, conditions, names
   and macros. */
/* rust-run-flags: --cfg quick --extern text=crates/text.rs --extern-edition text=2015 --extern-cfg text=feature="loud" --extern shapes=crates/shapes/lib.rs --extern-edition=shapes=2021 */
#[macro_use]
extern crate text;

use shapes::{largest, Area, Measured, Square};

mod deeper {
    pub fn four(n: u32) -> u32 {
        ::text::counts::four(n) + text::counts::four(1)
    }
}

/* the name of a function of another crate, and of one here */
fn voice() -> &'static str {
    "own"
}

struct Name(&'static str);

impl text::Length for Name {
    fn length(&self) -> usize {
        self.0.length() + 1
    }
}

fn main() {
    println!("{} {} {}", text::voice(), shapes::voice(), voice());
    println!("{} {}", text::QUICK, cfg!(quick));
    println!("{}", deeper::four(3));
    let a = Square::new(3);
    let b = Square::new(7);
    println!("{:?} {} {} {}", a, a.number(), b.number(), a == a.clone());
    println!("{} {}", b.area(), b.is_long());
    println!("{} {}", length!("four"), both!("four", &Name("x")));
    println!("{}", text::length!(&b));
    println!("{:?} {:?}", largest(&[3u32, 9, 4]), largest::<u32>(&[]));
    let all: [&dyn text::Length; 3] = [&a, &Name("name"), &b];
    let mut sum = 0;
    for one in all {
        sum += one.length();
    }
    println!("{}", sum + text::LONG);
}
