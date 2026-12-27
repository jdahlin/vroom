/* parentheses that say nothing (the lint unused_parens) */
#![deny(unused_parens)]

type Number = (u8);

struct Pair {
    first: (u8),
    second: Option<(u8)>,
}

fn twice(n: (u8)) -> (u8) {
    let m = (n + n);
    return (m);
}

fn all(p: Pair, mut n: Number) -> Number {
    if (n > 1) {
        n = (3);
    }
    while (n < 9) {
        n += (1);
    }
    match (p.second) {
        (Some(m)) => twice((m)),
        None => (n),
    };
    for (i) in (0..3) {
        n += i;
    }
    if let (Some(_)) = (p.second) {
        n += 1;
    }
    let (f) = |(m): u8| (m);
    f(n) + p.first
}

/* what they are needed for */
fn silent(n: u8, p: Pair) -> u8 {
    if (Pair { first: 1, second: None }).first == n {
        return (n + 1) * 2;
    }
    let f: &(dyn Fn(u8) -> u8 + Send) = &|m| m;
    (match n {
        (1 | 2) => f(n),
        _ => p.first,
    })
}

fn main() {
    all(Pair { first: 1, second: None }, 1);
    silent(1, Pair { first: 1, second: None });
}
