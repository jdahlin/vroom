/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
#include <stdio.h>

#define UNIT 10
#include "shared.h"

template const Text &named(Adder);

void takes_closure(decltype(partial_closure<int *>) *) {}
bool equal(Iterator<OfUnit>, Iterator<OfUnit>) { return true; }

static int calls;
int next() { return ++calls; }

static void result(const char *what, int here, int there)
{
    printf("%s: %d %d\n", what, here, there);
}

int main()
{
    int member = Holder::member<Local>.value;
    int object = variable<Local>.value;
    printf("initialized before main: %d\n", calls);
    printf("member the same: %d\n", member == member_in_callee());
    printf("variable the same: %d\n", object == variable_in_callee());
    int here = guarded();
    printf("guarded the same: %d\n", here == guarded_in_callee());
    printf("initialized: %d\n", calls);
    here = count<&run<Adder>>();
    result("counted", here, count_in_callee());
    result("own variable", own<int>, own_in_callee());
    result("own closure", own_closure<int>(0), own_closure_in_callee());
    result("own function", own_function<int>(0), own_function_in_callee());
    result("own partial specialization", partial<int *>, partial_in_callee());
    int there = named_in_callee();
    result("explicitly instantiated", named(adder()).value, there);
    result("closure of a partial specialization", partial_closure<int *>(0),
           partial_closure_in_callee());
    result("friend", read(Iterator<OfUnit>()), read_in_callee());
    here = counted(Iterator<OfUnit>());
    result("static of a friend", here, counted_in_callee());
    here = closures();
    result("closures in an unnamed namespace", here, closures_in_callee());
    here = applied(SharedClosure::shared);
    result("closure of a shared static member", here, shared_closure_in_callee());
    here = argument_closure();
    result("closure of a default argument", here, argument_closure_in_callee());
    printf("type information the same: %d\n",
           address_of(typeid(decltype(kind()) *)) == kind_in_callee());
    return 0;
}
