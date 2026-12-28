// What the headers of Codec 2 use of it
#pragma once
#include <unistd.h>
namespace android::base {
class unique_fd {
	int fd = -1;
public:
	unique_fd() = default;
	explicit unique_fd(int f) : fd(f) {}
	unique_fd(unique_fd &&o) noexcept : fd(o.release()) {}
	unique_fd &operator=(unique_fd &&o) noexcept { reset(o.release()); return *this; }
	~unique_fd() { reset(); }
	int get() const { return fd; }
	operator int() const { return fd; }
	int release() { int f = fd; fd = -1; return f; }
	void reset(int f = -1) { if (fd >= 0) close(fd); fd = f; }
};
}
