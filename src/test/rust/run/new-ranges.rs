/* rust-run-needs: newer std */
/* `a..b` is of core::range's types with the feature new_range: they are Copy
   and are iterated by `into_iter` alone. */
#![feature(new_range)]
use std::range::{Range, RangeFrom, RangeInclusive, RangeToInclusive};

fn length(r: Range<usize>) -> usize { r.end - r.start }

fn main() {
    let r = 2..5;
    println!("{} {} {:?}", length(r), length(r), r);
    let from: RangeFrom<u8> = 1..;
    println!("{:?} {:?}", from, from.into_iter().take(3).collect::<Vec<_>>());
    let whole: RangeInclusive<i64> = 4..=6;
    println!("{:?} {} {}", whole, whole.last, whole.contains(&6));
    let to: RangeToInclusive<u8> = ..=3;
    println!("{:?} {} {:?}", to, to.last, ..7u8);
    let mut sum = 0;
    for n in r { sum += n }
    for n in whole { sum += n as usize }
    for n in 1..=3 { sum += n }
    println!("{sum}");
    let text = "abcdefg";
    println!("{} {} {}", &text[r], &text[1..=2], &text[5..]);
    println!("{:?}", &[1, 2, 3, 4][..=1]);
}
