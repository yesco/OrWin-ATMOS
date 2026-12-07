// lisp.h (used when compiling with clang; intercepted by IVM C frontend)
#ifndef IVM_LISP_H
#define IVM_LISP_H

#include <stdint.h>

typedef uintptr_t ivmvar;
typedef ivmvar Cons;

typedef struct {
    ivmvar car;
    ivmvar cdr;
} ConsCell;

extern ConsCell *ivm_arena_ptr; // bump pointer

static inline Cons cons(ivmvar a, ivmvar d) {
    ConsCell *cell = ivm_arena_ptr++;
    cell->car = a;
    cell->cdr = d;
    return (Cons)cell;
}

static inline ivmvar car(Cons c) { return ((ConsCell *)c)->car; }
static inline ivmvar cdr(Cons c) { return ((ConsCell *)c)->cdr; }

#define push(val, place) ((place) = cons((val), (place)))
#define pop(place)       ({ Cons _t = (place); (place) = cdr(_t); car(_t); })

#endif
