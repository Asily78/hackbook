# SPDX-License-Identifier: GPL-3.0-or-later
"""Runs the loader's own reading of the start file: what it finds, then the files it names."""
import json, pathlib, re, subprocess, sys
work = pathlib.Path(__file__).resolve().parent.parent / "work"
run, system = work / "t/run/vm", work / "t/run/w/system"  # Of setup/install.swift and setup/make.swift
src, t = work / "aura/src", work / "t/st"
t.mkdir(exist_ok=True)
disk = json.loads((run / "made.json").read_text())["files"]
base, new = (work / "parts/stage2.bin").read_bytes(), (run / "start.bin").read_bytes()
assert new.startswith(base)
# What the installed first stage adds, as seen on the photo
tail = b"chosen.asahi,m1n1-stage1-version=x\nchosen.asahi,efi-system-partition=" + disk.encode() + b"\nnvme.sart=0\nchosen.aurora,stage1-log=1\nchosen.aurora,measure-0=x\nchosen.aurora,stage1-flavour=x\n\0\0\0\0"
(t / "lines.bin").write_bytes(new[len(base):] + tail)
p = (src / "payload.c").read_text()
scan = p[p.index("static bool config_line(const char *s, size_t max_len)"):p.index("static void *load_sized_payload")].rsplit("#ifndef STAGE1", 1)[0]
names = p[p.index("static const char *const config_names"):p.index("/* The start of a line of a variable")]
(t / "scan.c").write_text('''#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include "boot_spec.h"
#include "libfdt.h"
typedef uint8_t u8; typedef uint32_t u32; typedef uint64_t u64;
#define ARRAY_SIZE(a) (sizeof(a)/sizeof*(a))
#define UNUSED(x) (void)(x)
#define MAX_VAR_NAME 64
#define MAX_VAR_SIZE 1024
#define MAX_CHOSEN_VARS 16
#define IS_VAR(x) !strncmp((char *)*p, x, strlen(x))
static bool config_lost, config_seen; static char *boot_spec, *chainload_spec; static size_t chosen_cnt; static char *chosen[18];
static bool enable_tso;
#define secboot_note_chosen(x) (void)(x)
#define nvme_set_sart_var(x) ((void)(x), 0)
#define display_set_afk_live(x) ((void)(x), 0)
#define display_configure(x) (void)(x)
#define display_configure_second(x) (void)(x)
#define mitigations_configure(x) (void)(x)
#define kboot_request_hibernate_layout(x) (void)(x)
#define kboot_request_hibernate_resume_boot(x) (void)(x)
static bool stage1_chained;
#if 1	// The part taken begins inside an #if
''' + names + scan + '''
static void *get(const char *n, size_t *len) { FILE *f = fopen(n, "rb"); if (!f) { perror(n); exit(1); } fseek(f,0,2); *len = ftell(f); rewind(f); void *b = calloc(1,*len+8); fread(b,1,*len,f); return b; }
int main(int c, char **v) {
  size_t n; u8 *b = get(v[1], &n), *p = b;
  while (*p && check_var(&p, 0)) ;
  printf("== stopped at %ld of %ld, lost %d, chosen %zu\\n", (long)(p-b), (long)n, config_lost, chosen_cnt);
  if (!boot_spec) { puts("== NO boot"); return 1; }
  struct boot_spec s; char why[BOOT_SPEC_WHY_MAX]; char *f = strdup(boot_spec);
  if (strlen(f) > BOOT_SPEC_MAX || boot_spec_split(f, true, &s, why, sizeof why)) { printf("== refused %s\\n", why); return 1; }
  const char *names[] = {s.kernel, s.dtb, s.initrd[0]}; void *d[3]; size_t z[3];
  for (int i = 0; i < 3; i++) { char q[999]; snprintf(q, sizeof q, "%s/%s", v[2], strrchr(names[i],'/')+1); d[i] = get(q, z+i); printf("== %s %zu\\n", names[i], z[i]); }
  u64 *h = d[0]; printf("== kernel magic %x offset %llx size %llx (file %zx) flags %llx\\n", ((u32*)d[0])[14], h[1], h[2], z[0], h[3]);
  if (((u32*)d[0])[14] != 0x644d5241 || (h[3]&1) || h[1] >= 0x200000 || (h[1]&4095) || h[2] < z[0] || h[2] > 512ull<<20) return 1;
  int r = fdt_check_full(d[1], z[1]); printf("== dtb check %d total %u of %zu compatible %d\\n", r, fdt_totalsize(d[1]), z[1], fdt_node_check_compatible(d[1],0,"apple,j813"));
  if (r || fdt_totalsize(d[1]) != z[1] || fdt_node_check_compatible(d[1],0,"apple,j813")) return 1;
  const char *bad = boot_initrd_check(d[2], z[2]); printf("== first files: %s\\n", bad ? bad : "good"); return bad != NULL; }
''')
f = src / "libfdt"
subprocess.run(["clang", "-w", "-O1", "-fsanitize=address,undefined", "-include", "stdlib.h", "-I", src, "-I", f, t / "scan.c", src / "boot_spec.c", *sorted(f.glob("*.c")), "-o", t / "scan"], check=True)
out = work / "out"  # The device trees of every model have the parts that the loader and our programs look for
for b in ("j813", "j815", "j704", "j714s", "j714c", "j716s", "j716c"):
    d = subprocess.run([out / "scripts/dtc/dtc", "-q", "-I", "dtb", "-O", "dts", work / f"parts/{b}.dtb"], capture_output=True, text=True, check=True).stdout
    assert f'"apple,{b}"' in d and f"apple/tpmtfw-{b}.bin" in d and '"apple,dcpext"' in d, b
    acio = re.findall(r"acio@[0-9a-f]+ \{(.*?)\n\t\t\t?\w[^\n]*\{", d, re.S)
    assert acio and all('status = "disabled"' in a for a in acio), (b, "USB4")
    assert ("linosa" in d) == (b == "j704") and ("centauri/" in d or "centauri" in d) == (b != "j704"), (b, "radio")
print("== device trees: good")
sys.exit(subprocess.run([t / "scan", t / "lines.bin", system]).returncode)
