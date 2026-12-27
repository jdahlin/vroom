/* rust-run-flags: --test */
/* --test: tests that fail.  The harness gives each a process, so that one that
   ends its own is a failure, not (as with rustc) the end of all: what it prints
   has no path in it, as a panic's has */
unsafe extern "C" { safe fn exit(code: i32) -> !; safe fn raise(signal: i32) -> i32; }

#[test]
fn a_passes() { println!("not shown"); }
#[test]
fn b_ends() { println!("one"); println!("two"); exit(3) }
#[test]
#[should_panic]
fn c_ends_without_a_panic() { println!("three"); exit(4) }
#[test]
fn d_is_killed() { println!("before"); raise(9); }
#[test]
fn e_says_nothing() { exit(1) }
#[test]
fn f_passes() {}
