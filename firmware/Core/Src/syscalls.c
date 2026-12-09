/**
 * @file    syscalls.c
 * @brief   Minimal C library hooks.
 *
 * NFR-02: no dynamic memory. _sbrk always fails, so any accidental malloc() returns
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
