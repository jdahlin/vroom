/* rust-run-needs: std */
// what `get` finds is an associated type: it is known before it is coerced
use std::borrow::Cow;

fn length(s: &str) -> usize {
    s.len()
}

fn total(list: &[u8]) -> u32 {
    let mut n = 0;
    for x in list {
        n += *x as u32;
    }
    n
}

fn main() {
    let names = vec![String::from("one"), String::from("three")];
    match names.get(1) {
        Some(name) => println!("{}", length(name)),
        None => {}
    }
    if let Some(name) = names.get(0usize) {
        println!("{}", length(name));
    }
    println!("{}", length(names.get(0).unwrap()));
    let lines: Vec<Cow<str>> = vec![Cow::Borrowed("ab"), Cow::Owned(names[1].clone())];
    let mut text = String::new();
    for n in 0..lines.len() {
        match lines.get(n) {
            Some(line) => text.push_str(line),
            None => {}
        }
    }
    println!("{text}");
    let rows = vec![vec![1u8, 2], vec![3]];
    println!("{} {}", total(rows.get(0).unwrap()), total(rows.last().unwrap()));
}
