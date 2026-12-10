/*
 * syscalls.c - C library hooks.
 *
 * The firmware uses no heap. _sbrk always fails, so any accidental malloc() returns
 * NULL instead of silently growing a heap into the stack. The other system calls come
 * from newlib's nosys stubs (--specs=nosys.specs); the firmware performs no file I/O.
 */
#include <errno.h>
#include <stddef.h>

void *_sbrk(ptrdiff_t increment);

void *_sbrk(ptrdiff_t increment)
{
    (void)increment;
    errno = ENOMEM;
    return (void *)-1;
}
