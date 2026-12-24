/* C++ memory for ported plugins: large objects go to the external RAM (4 MB). */
#include <new>
#include <stddef.h>
extern "C" {
#include "om_engine.h"
}
static void *get(size_t n) { return om_port_alloc(n ? n : 1, n > 8192 ? OM_MEM_BIG : OM_MEM_FAST); }
void *operator new(size_t n) { return get(n); }
void *operator new[](size_t n) { return get(n); }
void operator delete(void *p) noexcept { om_port_free(p); }
void operator delete[](void *p) noexcept { om_port_free(p); }
void operator delete(void *p, size_t) noexcept { om_port_free(p); }
void operator delete[](void *p, size_t) noexcept { om_port_free(p); }

/* Global constructors. The OS only runs them with RT_USING_CPLUSPLUS, whose
 * runtime would bring its own operator new. Runs before any OM_REGISTER. */
#include <rtthread.h>
extern "C" { typedef void (*ctor_t)(void); extern ctor_t __ctors_start__[], __ctors_end__[]; }
static int ctors(void) { for (ctor_t *f = __ctors_start__; f < __ctors_end__; f++) (*f)(); return 0; }
INIT_COMPONENT_EXPORT(ctors);

/* Library code compiled for exceptions refers to these; there are none here,
 * so an out-of-range access in a ported plugin stops with a message. */
extern "C" { __attribute__((visibility("hidden"))) void *__dso_handle = nullptr; }
namespace std {
static void die(const char *w) { rt_kprintf("[openmosaic] C++ error: %s\n", w); for (;;) {} }
void __throw_length_error(const char *w) { die(w); __builtin_unreachable(); }
void __throw_logic_error(const char *w) { die(w); __builtin_unreachable(); }
void __throw_out_of_range(const char *w) { die(w); __builtin_unreachable(); }
void __throw_out_of_range_fmt(const char *w, ...) { die(w); __builtin_unreachable(); }
void __throw_bad_alloc() { die("memory"); __builtin_unreachable(); }
void __throw_bad_array_new_length() { die("array size"); __builtin_unreachable(); }
void __throw_bad_function_call() { die("empty function"); __builtin_unreachable(); }
}
