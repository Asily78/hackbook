// What Android's own C library has and the headers used here have not
#pragma once
#define __unused __attribute__((__unused__))
#ifdef __cplusplus
extern "C"
#endif
void __assert(const char *file, int line, const char *why) __attribute__((__noreturn__));
