/* rust-run-needs: core */
fn main() {
    let s = "  Hello, wörld! one two  three ";
    println!("[{}] [{}] [{}]", s.trim(), s.trim_start(), s.trim_end());
    println!("{} {} {}", s.len(), s.chars().count(), s.is_empty());
    println!("{:?} {:?} {:?}", s.find('w'), s.find("one"), s.find("zzz"));
    println!("{:?} {:?}", s.rfind('o'), s.rfind("t"));
    println!("{:?}", s.find(|c: char| c == '!' || c == ','));
    println!("{} {} {}", s.contains("two"), s.starts_with("  He"), s.ends_with(' '));
    for w in s.split_whitespace() { print!("<{}>", w); }
    println!("");
    for w in "a,b,,c".split(',') { print!("<{}>", w); }
    for w in "a--b--c".split("--") { print!("<{}>", w); }
    for w in "a,b,,c".splitn(2, ',') { print!("<{}>", w); }
    for w in "a,b,,c".rsplit(',') { print!("<{}>", w); }
    for w in "a,b,c,".split_terminator(',') { print!("<{}>", w); }
    println!("");
    for l in "one\ntwo\r\nthree".lines() { print!("<{}>", l); }
    println!("");
    for (i, c) in "aéb".char_indices() { print!("{}{} ", i, c); }
    for c in "aéb".chars().rev() { print!("{}", c); }
    for b in "aéb".bytes() { print!(" {}", b); }
    println!("");
    println!("{:?} {:?}", "key=val".strip_prefix("key="), "x.rs".strip_suffix(".rs"));
    println!("{}", "xxabxx".trim_matches('x'));
    println!("{} {}", "abc" < "abd", "abc" == "abc");
    println!("{:?}", "abc".cmp("ab"));
    println!("{:?} {:?}", std::str::from_utf8(b"ok"), std::str::from_utf8(&[0xff, 0x41]).is_err());
    println!("{} {}", "aé".is_char_boundary(2), "aé".is_char_boundary(1));
    println!("{}", "Hello".eq_ignore_ascii_case("hELLO"));
    println!("{}", "a-b-c".matches('-').count());
    for (i, m) in "abcabc".match_indices("bc") { print!("{}{} ", i, m); }
    println!("");
    println!("{:?}", "héllo".chars().nth(1));
    println!("{:?} {:?}", "abc".get(1..), "é".get(1..));
    println!("{}", "tab\t\"q\"".escape_default());
    println!("{:?} {:?}", "a b".split(' ').last(), "x=1".split_once('='));
    println!("{:?}", "1 2 3 x".split(' ').filter_map(|w| w.parse::<i32>().ok()).sum::<i32>());
    println!("{}", "the needle in the haystack needle".rfind("needle").unwrap());
    let up = "Grüße".chars().flat_map(|c| c.to_uppercase());
    for c in up { print!("{}", c); }
    println!("");
}
