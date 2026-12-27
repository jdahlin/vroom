/* rust-run-needs: std */
// a function that calls itself and returns an `impl Trait`: its own result says nothing of what
// the type is, wherever it comes first.  A lifetime may be called 'r#static

fn count(mut from: impl Iterator<Item = u32>, skip: u32) -> Option<impl Iterator<Item = u32>> {
    match skip {
        0 => Some(from),
        1 => {
            from.next()?;
            count(from, 0)
        }
        _ => None,
    }
}

fn first(n: u32) -> Option<impl Fn() -> u32> {
    if n > 5 {
        first(n - 5)
    } else if n == 0 {
        None
    } else {
        Some(move || n * 2)
    }
}

const NAME: &'r#static str = "raw";

fn main() {
    if let Some(f) = first(13) {
        if f() != 6 {
            std::process::exit(1);
        }
    } else {
        std::process::exit(2);
    }
    if count(1..4, 1).map(|rest| rest.sum::<u32>()) != Some(5) {
        std::process::exit(5);
    }
    if first(10).is_some() && NAME.len() != 3 {
        std::process::exit(3);
    }
}
