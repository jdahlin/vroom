// patterns: every form, binding by copy and by reference

#[derive(Debug, Clone, Copy, PartialEq)]
enum Token {
    Number(i64),
    Operator(char),
    Range { from: u8, to: u8 },
    End,
}
use Token::*;

fn show(t: &Token) -> i64 {
    match t {
        Number(n @ 0..=9) => *n,
        Number(n) => n * 10,
        Operator('+' | '-') => 1,
        Operator(_) => 2,
        Range { from, to: 9 } => *from as i64 + 1000,
        Range { from: a, .. } => *a as i64,
        End => -1,
    }
}

fn tuple(t: (i32, bool, &str)) -> i32 {
    match t {
        (0, ..) => 0,
        (_, true, "yes") => 1,
        (n, _, "no") if n > 5 => 2,
        (.., "no") => 3,
        (n, false, _) => n,
        _ => 100,
    }
}

struct Pair {
    left: Option<i32>,
    right: Option<i32>,
}

fn sum(p: &Pair) -> i32 {
    match *p {
        Pair { left: Some(a), right: Some(b) } => a + b,
        Pair { left: Some(x), right: None } | Pair { left: None, right: Some(x) } => x,
        Pair { left: None, right: None } => 0,
    }
}

fn bump(o: &mut Option<i32>) {
    if let Some(x) = o {
        *x += 1;
    }
    match o {
        Some(x) if *x > 10 => *o = None,
        Some(x) => *x *= 2,
        None => *o = Some(0),
    }
}

fn main() {
    let all = [Number(5), Number(50), Operator('+'), Operator('/')];
    for t in &all {
        print!("{} ", show(t));
    }
    println!("{} {} {}", show(&Range { from: 1, to: 9 }), show(&Range { from: 1, to: 8 }), show(&End));
    println!(
        "{} {} {} {} {} {}",
        tuple((0, true, "yes")),
        tuple((1, true, "yes")),
        tuple((6, true, "no")),
        tuple((5, true, "no")),
        tuple((42, false, "")),
        tuple((42, true, ""))
    );
    let p = Pair { left: Some(3), right: Some(4) };
    let q = Pair { left: None, right: Some(9) };
    println!("{} {} {}", sum(&p), sum(&q), sum(&Pair { left: None, ..p }));
    let mut o = Some(3);
    bump(&mut o);
    print!("{:?} ", o);
    bump(&mut o);
    print!("{:?} ", o);
    bump(&mut o);
    println!("{:?}", o);
    let (a, (mut b, c)) = (1, (2, 3));
    b += a;
    let ref r = b;
    let &s = r;
    println!("{} {}", s, c);
    let Pair { left, right: ref whole } = p;
    println!("{:?} {:?}", left, whole);
    let pairs = [(1, 'a'), (2, 'b')];
    for &(n, c) in pairs.iter() {
        print!("{n}{c}");
    }
    for (i, (n, _)) in pairs.iter().enumerate() {
        print!(" {}", i as i32 * n);
    }
    println!();
    println!("{}", matches!(all[0], Number(1..=5)));
    let whole @ (first, _) = (7, 8);
    println!("{:?} {}", whole, first);
}
