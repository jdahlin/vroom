/* rust-run-needs: std */
/* rust-run-edition: 2021 */
/* what the library has in versions after the one whose files are read */
use std::panic::{RefUnwindSafe, UnwindSafe};
use std::ptr::{addr_of, addr_of_mut};

fn safe<T: UnwindSafe + RefUnwindSafe>(_: &T) {}
fn main() {
    let mut a = 5u32;
    unsafe { *addr_of_mut!(a) += 1 };
    println!("{}", unsafe { *addr_of!(a) });
    for c in ['a', 'ÿ', 'Ā', '😀'] {
        match u8::try_from(c) {
            Ok(b) => println!("{} {}", b, c),
            Err(e) => println!("{} {:?}", e, e),
        }
    }
    let mut words: Vec<String> = ["one", "two", "three", "four", "five"].iter().map(|s| s.to_string()).collect();
    words.retain_mut(|w| {
        w.push('!');
        w.len() > 4
    });
    println!("{}", words.join(" "));
    words.retain_mut(|_| false);
    println!("{}", words.len());
    safe(&words);
}
