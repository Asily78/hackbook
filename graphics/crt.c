/* The start of a library for Android */
__attribute__((visibility("hidden"))) void *__dso_handle = &__dso_handle;
extern int __cxa_atexit(void (*)(void *), void *, void *);
__attribute__((visibility("hidden"))) int atexit(void (*f)(void)) { return __cxa_atexit((void (*)(void *))f, 0, __dso_handle); }
/* Division of 128 bit numbers, one bit at a time */
__attribute__((visibility("hidden"))) unsigned __int128 __udivti3(unsigned __int128 a, unsigned __int128 b)
{
	unsigned __int128 q = 0, r = 0;

	if (!(a >> 64) && !(b >> 64))
		return (unsigned long)a / (unsigned long)b;
	for (int i = 127; i >= 0; i--) {
		r = r << 1 | (a >> i & 1);
		q <<= 1;
		if (r >= b)
			r -= b, q |= 1;
	}
	return q;
}
