#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""What a compiler needs to build for Android: musl's headers with the places where Android's C library differs, and the libraries of
the image to link against. sysroot.py OUT"""
import glob, os, re, shutil, sys
from pathlib import Path
H = Path.home(); W = Path(__file__).resolve().parent.parent / "work"; S = Path(sys.argv[1]); I = S / "usr/include"; L = S / "usr/lib/aarch64-linux-android"; X = W / "google"
Z = W / "gpu/musl"	# The folders generic-musl and aarch64-linux-musl of Zig's lib/libc/include
shutil.rmtree(S, ignore_errors=True); I.mkdir(parents=True); L.mkdir(parents=True)
shutil.copytree(W / "hdr/usr/include", I, dirs_exist_ok=True)	# The kernel first
shutil.copytree(Z / "generic-musl", I, dirs_exist_ok=True); shutil.copytree(Z / "aarch64-linux-musl", I, dirs_exist_ok=True)
crate = Path(glob.glob(str(H / ".cargo/registry/src/*/libc-0.2.191/src/unix/linux_like/android/mod.rs"))[0]).read_text()
def put(name, text):
    p = I / name; p.parent.mkdir(parents=True, exist_ok=True); p.write_text(text)
C, D = '#ifdef __cplusplus\nextern "C" {\n#endif\n', '\n#ifdef __cplusplus\n}\n#endif\n'
decl = lambda name, before, text: put(name, "#pragma once\n" + before + "\n" + C + text + D)
decl("errno.h", "#include <features.h>\n#include <asm/errno.h>\n#ifndef ENOTSUP\n#define ENOTSUP EOPNOTSUPP\n#endif", "int *__errno(void);\n#define errno (*__errno())")
decl("libgen.h", "", "char *dirname(char *);\nchar *basename(char *);")
decl("sys/sendfile.h", "#include <sys/types.h>", "ssize_t sendfile(int, int, off_t *, size_t);")
decl("sys/random.h", "#include <sys/types.h>\n#define GRND_NONBLOCK 1\n#define GRND_RANDOM 2", "ssize_t getrandom(void *, size_t, unsigned);")
decl("sys/file.h", "#include <fcntl.h>\n#define LOCK_SH 1\n#define LOCK_EX 2\n#define LOCK_NB 4\n#define LOCK_UN 8", "int flock(int, int);")
decl("sys/utsname.h", "", "struct utsname { char sysname[65], nodename[65], release[65], version[65], machine[65], domainname[65]; };\nint uname(struct utsname *);")
decl("sys/times.h", "#include <sys/types.h>\n#include <time.h>", "struct tms { clock_t tms_utime, tms_stime, tms_cutime, tms_cstime; };\nclock_t times(struct tms *);")
decl("sys/vfs.h", "#include <sys/statfs.h>", "")
for n, t in (("poll", "poll"), ("errno", "errno"), ("fcntl", "fcntl"), ("signal", "signal"), ("termios", "termios"), ("syslog", "syslog"), ("ucontext", "ucontext"), ("dir", "dirent")): put(f"sys/{n}.h", f"#include <{t}.h>\n")
put("sys/syscall.h", "#pragma once\n#include <bits/syscall.h>\n"); put("syscall.h", "#include <sys/syscall.h>\n"); put("memory.h", "#include <string.h>\n"); put("stdc-predef.h", "")
put("bits/posix.h", "#define _POSIX_V6_LP64_OFF64 1\n#define _POSIX_V7_LP64_OFF64 1\n"); put("bits/mman.h", "#define PROT_BTI 0x10\n#define PROT_MTE 0x20\n")
put("bits/setjmp.h", "typedef unsigned long __jmp_buf[32];\n"); put("bits/link.h", "typedef uint32_t Elf_Symndx;\n"); put("bits/reg.h", "#define __WORDSIZE 64\n")
put("bits/stat.h", """struct stat {
	dev_t st_dev; ino_t st_ino; mode_t st_mode; nlink_t st_nlink; uid_t st_uid; gid_t st_gid; dev_t st_rdev; unsigned long __pad;
	off_t st_size; blksize_t st_blksize; int __pad2; blkcnt_t st_blocks;
	struct timespec st_atim, st_mtim, st_ctim; unsigned __unused4, __unused5;
};
""")
def edit(name, *pairs):
    p = I / name; s = p.read_text()
    for a, b in pairs:
        assert re.search(a, s, re.S | re.M), (name, a)
        s = re.sub(a, lambda m: m.expand(b), s, flags=re.S | re.M)
    p.write_text(s)
# Sizes: Android's attributes are longs, its set of signals is one long
edit("bits/alltypes.h", *((rf"typedef struct {{ unsigned __attr(\[2\])?; }} pthread_{n}_t;", f"typedef long pthread_{n}_t;") for n in ("mutexattr", "condattr", "rwlockattr")),
    (r"typedef struct \{ unsigned __attr; \} pthread_barrierattr_t;", "typedef int pthread_barrierattr_t;"),
    (r"typedef unsigned pthread_key_t;", "typedef int pthread_key_t;"),
    (r"typedef int pthread_spinlock_t;", "typedef struct { long __private; } pthread_spinlock_t;"),
    (r"unsigned long __bits\[128/sizeof\(long\)\]; \} sigset_t;", "unsigned long __bits[1]; } sigset_t;"))
s = (I / "bits/alltypes.h").read_text()
for a, b in (("mtx_t", "pthread_mutex_t"), ("cnd_t", "pthread_cond_t")):
    s = re.sub(r"typedef struct [^\n]* " + a + ";", f"typedef {b} {a};", s)
    s = s.replace(f"#if defined(__NEED_{b}) &&", f"#if (defined(__NEED_{b}) || defined(__NEED_{a})) &&")
# The types of the C threads come after the ones they stand for
for a in ("mtx_t", "cnd_t"):
    m = re.search(rf"#if defined\(__NEED_{a}\).*?#endif\n", s, re.S); s = s.replace(m.group(0), "").rstrip("\n") + "\n" + m.group(0)
(I / "bits/alltypes.h").write_text(s)
edit("signal.h", (r"struct sigaction \{.*?\n\};", """struct sigaction {
	int sa_flags;
	union { void (*sa_handler)(int); void (*sa_sigaction)(int, siginfo_t *, void *); } __sa_handler;
	sigset_t sa_mask;
	void (*sa_restorer)(void);
};"""))
edit("assert.h", (r"__assert_fail\(#x, __FILE__, __LINE__, __func__\)", "__assert2(__FILE__, __LINE__, __func__, #x)"),
    (r"(_Noreturn )?void __assert_fail ?\([^;]*;", "__attribute__((noreturn)) void __assert2(const char *, int, const char *, const char *);"))
sc = dict(re.findall(r"pub const (_SC_\w+): c_int = (0x[0-9a-f]+|\d+);", crate)); assert len(sc) > 100
s = (I / "unistd.h").read_text(); s = re.sub(r"^#define\s+_SC_.*\n", "", s, flags=re.M)
i = s.index("#define _CS_PATH"); (I / "unistd.h").write_text(s[:i] + "".join(f"#define {k} {v}\n" for k, v in sc.items()) + s[i:])
edit("threads.h", (r"mtx_plain\s*=\s*0", "mtx_plain = 1"), (r"mtx_recursive\s*=\s*1", "mtx_recursive = 2"), (r"mtx_timed\s*=\s*2", "mtx_timed = 4"))
put("sys/cdefs.h", """#pragma once
#ifdef __cplusplus
#define __BEGIN_DECLS extern "C" {
#define __END_DECLS }
#else
#define __BEGIN_DECLS
#define __END_DECLS
#endif
#define __BIONIC__ 1
#define __INTRODUCED_IN(x)
#define __RENAME(x) __asm__(#x)
#define __unused __attribute__((__unused__))
#define __printflike(a, b) __attribute__((__format__(__printf__, a, b)))
""")
put("sys/system_properties.h", """#pragma once
#include <sys/cdefs.h>
#include <stdint.h>
#include <stddef.h>
#define PROP_VALUE_MAX 92
#define PROP_NAME_MAX 32
__BEGIN_DECLS
typedef struct prop_info prop_info;
int __system_property_set(const char *, const char *);
int __system_property_get(const char *, char *);
const prop_info *__system_property_find(const char *);
void __system_property_read_callback(const prop_info *, void (*)(void *, const char *, const char *, uint32_t), void *);
__END_DECLS
""")
put("cutils/properties.h", """#pragma once
#include <sys/system_properties.h>
#include <string.h>
#define PROPERTY_KEY_MAX PROP_NAME_MAX
#define PROPERTY_VALUE_MAX PROP_VALUE_MAX
static inline int property_get(const char *k, char *v, const char *d) {
	int n = __system_property_get(k, v);
	if (n <= 0 && d) { strncpy(v, d, PROP_VALUE_MAX - 1); v[PROP_VALUE_MAX - 1] = 0; n = (int)strlen(v); }
	return n;
}
""")
put("nl_types.h", "#pragma once\ntypedef void *nl_catd;\ntypedef int nl_item;\n#define NL_SETD 1\n#define NL_CAT_LOCALE 1\n")
p = (I / "pthread.h").read_text(); i = p.rindex("#ifdef __cplusplus")
(I / "pthread.h").write_text(p[:i] + "int pthread_cond_clockwait(pthread_cond_t *, pthread_mutex_t *, clockid_t, const struct timespec *);\nint pthread_mutex_clocklock(pthread_mutex_t *, clockid_t, const struct timespec *);\n" + p[i:])
decl("utime.h", "#include <time.h>", "struct utimbuf { time_t actime, modtime; };\nint utime(const char *, const struct utimbuf *);")
s = (I / "stdlib.h").read_text(); (I / "stdlib.h").write_text(s + '\n#ifdef __cplusplus\nextern "C"\n#endif\nconst char *getprogname(void);\n')
put("linux/fcntl.h", "#include <fcntl.h>\n")
shutil.copytree("/opt/homebrew/opt/llvm/include/c++/v1", S / "cxx")
c = S / "cxx/__config_site"; c.write_text(re.sub(r"(_LIBCPP_HAS_VENDOR_AVAILABILITY_ANNOTATIONS) 1", r"\1 0", c.read_text()))
put("android/api-level.h", "#pragma once\n#include <sys/cdefs.h>\n#define __ANDROID_API_FUTURE__ 10000\n__BEGIN_DECLS\nint android_get_device_api_level(void);\n__END_DECLS\n")
put("xlocale.h", "#pragma once\n#include <locale.h>\n#include <stdlib.h>\n")
sdk = Path(os.popen("xcrun --show-sdk-path").read().strip()) / "usr/include"
for n in ("zlib.h", "zconf.h"): shutil.copy(sdk / n, I / n)
# libdrm: the few parts Mesa uses, written from its published interface
put("xf86drm.h", Path(__file__).with_name("xf86drm.h").read_text())
b = X / "system/system/lib64"
for n in ("libc", "libm", "libdl"): shutil.copy(b / f"bootstrap/{n}.so", L / f"{n}.so")
for n in ("liblog", "libsync", "libnativewindow"): shutil.copy(b / f"{n}.so", L / f"{n}.so")
for n in ("libdrm", "libz", "libc++", "libcutils", "libhardware"): shutil.copy(X / f"vendor/lib64/{n}.so", L / f"{n}.so")
pc = S / "pc"; pc.mkdir()
for n, v in (("libdrm", "2.4.125"), ("zlib", "1.3.1")):
    (pc / f"{n}.pc").write_text(f"Name: {n}\nDescription: {n}\nVersion: {v}\nLibs: -l{'z' if n == 'zlib' else 'drm'}\nCflags:\n")
open(L / "libgcc_s.a", "wb").write(b"!<arch>\n")
