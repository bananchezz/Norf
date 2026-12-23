#ifndef NORF_PRELUDE_H
#define NORF_PRELUDE_H

// A small part of the standard library is written in Norf. Callbacks then
// use the ordinary VM stack, closures, error reporting and GC roots.
static const char prelude[] =
    "func map(f, source) {\n"
    "    assert(type(f) == 'func', 'map expects a function')\n"
    "    assert(len(source) <= 16777216, 'map result too large')\n"
    "    result := []\n"
    "    for x in source { append(result, f(x)) }\n"
    "    return result\n"
    "}\n"
    "func filter(f, source) {\n"
    "    assert(type(f) == 'func', 'filter expects a function')\n"
    "    result := []\n"
    "    for x in source { if f(x) { append(result, x) } }\n"
    "    return result\n"
    "}\n"
    "func reduce(f, source, initial) {\n"
    "    assert(type(f) == 'func', 'reduce expects a function')\n"
    "    for x in source { initial = f(initial, x) }\n"
    "    return initial\n"
    "}\n";
#endif
