// arrays, slices, str and their methods; references into them

const PRIMES: [u32; 5] = [2, 3, 5, 7, 11];
static NAMES: [&str; 3] = ["one", "two", "three"];
static mut COUNTER: u32 = 10;
const LIMIT: usize = PRIMES.len() * 2;

fn double(items: &mut [i32]) {
    for x in items.iter_mut() {
        *x *= 2;
    }
}
fn sum(items: &[i32]) -> i32 {
    let mut made = 0;
    for i in 0..items.len() {
        made += items[i];
    }
    made
}
fn quicksort<T: PartialOrd>(items: &mut [T]) {
    if items.len() < 2 {
        return;
    }
    let last = items.len() - 1;
    let mut store = 0;
    for i in 0..last {
        if items[i] < items[last] {
            items.swap(i, store);
            store += 1;
        }
    }
    items.swap(store, last);
    quicksort(&mut items[..store]);
    quicksort(&mut items[store + 1..]);
}
fn longest<'a>(a: &'a str, b: &'a str) -> &'a str {
    if a.len() >= b.len() { a } else { b }
}
fn swap_ends(items: &mut [u8; 4]) {
    let first = items[0];
    items[0] = items[3];
    items[3] = first;
}

struct Grid {
    cells: [[u8; 4]; 3],
}

fn main() {
    let mut a = [5, 3, 8, 1];
    double(&mut a);
    double(&mut a[1..3]);
    println!("{:?} {} {}", a, sum(&a), sum(&a[2..]));
    quicksort(&mut a);
    println!("{:?}", a);
    let mut words = ["pear", "apple", "fig"];
    quicksort(&mut words);
    println!("{:?} {}", words, longest(words[0], words[1]));
    let mut grid = Grid { cells: [[0; 4]; 3] };
    grid.cells[1][2] = 7;
    for (r, row) in grid.cells.iter_mut().enumerate() {
        row[r] += 1;
    }
    for row in &grid.cells {
        println!("{:?}", row);
    }
    println!("{} {} {}", PRIMES[2], NAMES[2], LIMIT);
    unsafe {
        COUNTER += 5;
        let now = COUNTER;
        println!("{}", now);
    }
    let mut bytes = *b"abcd";
    swap_ends(&mut bytes);
    println!("{:?}", bytes);
    // the array is copied: the loop does not see the change
    let mut copied = [1, 2, 3];
    for x in copied {
        copied[2] = 9;
        print!("{x} ");
    }
    println!("{:?}", copied);
    println!("{:?} {:?}", copied.first(), copied.get(7));
    println!("{} {}", copied.contains(&9), copied == [1, 2, 9]);
    for w in copied.windows(2) {
        print!("{:?}", w);
    }
    for c in [1, 2, 3, 4, 5].chunks(2) {
        print!("{:?}", c);
    }
    println!();
    let mut sorted = [9, 4, 7, 1, 8];
    sorted.sort();
    println!("{:?} {:?} {:?}", sorted, sorted.binary_search(&7), sorted.binary_search(&5));
    sorted.reverse();
    sorted.sort_unstable();
    println!("{:?} {:?}", sorted, sorted.split_at(2));
    println!("{} {}", "häst".len(), "häst".chars().count());
    for (i, c) in "aé→😀".char_indices() {
        print!("{i}{c} ");
    }
    for c in "abc".chars().rev() {
        print!("{c}");
    }
    println!();
    println!("{} {} {}", "abc" < "abd", "abc" == "abc", "prefix".starts_with("pre"));
    let digits = "2024".bytes();
    let mut n = 0;
    for d in digits {
        n = n * 10 + (d - b'0') as i32;
    }
    println!("{n}");
    let empty: [i32; 0] = [];
    println!("{:?} {}", empty, sum(&empty));
    let r = &mut a;
    r[0] = 100;
    let s: &[i32] = r;
    println!("{}", s[0]);
    for (x, y) in [1, 2].iter().zip([3, 4].iter()) {
        print!("{} ", x * y);
    }
    println!();
}
