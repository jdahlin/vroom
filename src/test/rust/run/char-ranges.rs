// `for` over a range of char: it steps over the surrogates
fn count(from: char, to: char) -> (u32, u32, u32) {
    let (mut inclusive, mut exclusive, mut last) = (0, 0, 0);
    for c in from..=to {
        inclusive += 1;
        last = c as u32;
    }
    for _ in from..to {
        exclusive += 1;
    }
    (inclusive, exclusive, last)
}

fn main() {
    for c in 'a'..'e' {
        print!("{c}");
    }
    for c in 'x'..='z' {
        print!("{c}");
    }
    println!();
    println!("{:?}", count('\u{D7FE}', '\u{D7FF}'));
    println!("{:?}", count('\u{D7FF}', '\u{E000}'));
    println!("{:?}", count('\u{D7FE}', '\u{E001}'));
    println!("{:?}", count('\u{10FFFE}', '\u{10FFFF}'));
    println!("{:?}", count('b', 'a'));
}
