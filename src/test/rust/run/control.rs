// control flow: if, loops and their labels, match, let else, ?

fn collatz(mut n: u64) -> u32 {
    let mut steps = 0;
    while n != 1 {
        n = if n % 2 == 0 { n / 2 } else { 3 * n + 1 };
        steps += 1;
    }
    steps
}

fn first_pair(target: i32) -> (i32, i32) {
    let mut found = (0, 0);
    'outer: for a in 1.. {
        if a > target {
            break;
        }
        for b in 1..=a {
            if a * b > target {
                continue 'outer;
            }
            if a * b == target && b > 1 {
                found = (a, b);
                break 'outer;
            }
        }
    }
    found
}

fn classify(n: i32) -> &'static str {
    match n {
        i32::MIN..=-1 => "negative",
        0 => "zero",
        1 | 3 | 5 | 7 | 9 => "small odd",
        x if x % 2 == 0 && x < 10 => "small even",
        10..100 => "medium",
        _ => "large",
    }
}

fn half(n: i32) -> Option<i32> {
    if n % 2 == 0 { Some(n / 2) } else { None }
}
fn quarter(n: i32) -> Option<i32> {
    let h = half(n)?;
    half(h)
}
fn parse_digit(c: u8) -> Result<u32, &'static str> {
    match c {
        b'0'..=b'9' => Ok((c - b'0') as u32),
        _ => Err("not a digit"),
    }
}
fn parse(text: &str) -> Result<u32, &'static str> {
    if text.is_empty() {
        return Err("empty");
    }
    let mut value = 0;
    for c in text.bytes() {
        value = value * 10 + parse_digit(c)?;
    }
    Ok(value)
}
fn describe(o: Option<i32>) -> i32 {
    let Some(x) = o else {
        return -1;
    };
    x * 2
}

fn never(flag: bool) -> i32 {
    let x: i32 = if flag { 1 } else { return 5 };
    x + 1
}

fn flipped(x: i32) -> i32 {
    if x > 1 {
        !return 1
    }
    !x
}

fn main() {
    println!("{} {}", collatz(27), collatz(1));
    println!("{:?} {:?}", first_pair(35), first_pair(7));
    for n in [-4, 0, 7, 8, 55, 1000] {
        print!("{} ", classify(n));
    }
    println!();
    println!("{:?} {:?} {:?}", quarter(12), quarter(6), quarter(5));
    println!("{:?} {:?} {:?}", parse("1234"), parse("12x"), parse(""));
    println!("{} {}", describe(Some(4)), describe(None));
    println!("{} {}", never(true), never(false));
    let mut n = 0;
    let found = loop {
        n += 7;
        if n % 5 == 0 {
            break n;
        }
    };
    println!("{found}");
    // the last value of an inclusive range may be the type's last
    let mut count = 0;
    for _ in 250u8..=255 {
        count += 1;
    }
    for i in (0..10).rev().step_by(3) {
        print!("{i} ");
    }
    println!("{count}");
    for _ in 5..5 {
        println!("never");
    }
    let mut stack = [1, 2, 3];
    let mut top = 3;
    while let Some(i) = if top > 0 { Some(top - 1) } else { None } {
        stack[i] *= 10;
        top = i;
    }
    println!("{:?}", stack);
    if let Some(x) = half(8)
        && x > 3
    {
        println!("chain {x}");
    }
    let text = {
        let a = 1;
        let a = a + 1;
        if a == 2 { "shadowed" } else { "not" }
    };
    println!("{text}");
    println!("{} {}", flipped(2), flipped(1));
}
