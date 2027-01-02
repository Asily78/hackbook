# SPDX-License-Identifier: GPL-3.0-or-later
"""The list of the drivers for init.c, and the files Android's own loader reads."""
import os, re, subprocess, sys
from pathlib import Path
out, to = Path(sys.argv[1]), Path(sys.argv[2])
to.mkdir(parents=True, exist_ok=True)
# TRY: the drivers that are tried one group after the other, see trial() in init.c.
# NEVER: the memory with the start firmware, the secure parts and chips that nothing here needs. A driver that needs one of these stays out as well.
TRY = {"temperature": ["macsmc_hwmon"], "wifi": ["apple_centauri", "apple_centauri_t6050", "brcmfmac", "brcmfmac_wcc"], "bluetooth": ["btcentauri", "btcentauri_t6050", "hci_bcm4377"], "sensors": ["aop", "aop_als", "aop_las"],
	"sound": ["apple_admac", "aop", "snd_soc_apple_mca", "snd_soc_cs42l42", "snd_soc_cs42l83_i2c", "snd_soc_cs42l84", "snd_soc_t8152_aop_audio", "snd_soc_aop", "snd_soc_macaudio"],	# The microphones have one driver for M5 and M6, and one for the others
	"speakers": ["snd_soc_tas2770", "snd_soc_tas2764"],	# The amplifiers. The kernel keeps them at their floor until own-speaker asks
	"camera": ["apple_isp"],
	"video": ["apple_avd"],	# H.264, HEVC, VP9 and AV1
	"neural": ["ane_t6021"],	# The Neural Engine. It starts when a program comes, and rests otherwise
	"fingerprint": ["apple_sep"],	# The Secure Enclave, only when Touch ID is on or a deep sleep needs it, see wanted() in init.c
	"monitors": ["mux_apple_display_crossbar"],	# Monitors on the USB-C ports. The display driver does the rest, see ports() in init.c
	"graphics": ["drm_aurora"],	# Right after the display, before Android draws
	"display": ["appledrm"]}	# Brightness, and a dark panel when the Mac sleeps. init.c has its own rules for it
if os.environ.get("QEMU"): TRY["wifi"], TRY["bluetooth"] = ["mac80211_hwsim"], ["hci_vhci"]; TRY["sound"], TRY["speakers"] = [], []; TRY["monitors"] = []; TRY["display"], TRY["fingerprint"], TRY["temperature"], TRY["camera"], TRY["video"], TRY["neural"] = ["blowfish_generic"], ["md4"], ["libdes"], ["vivid", "des_generic"], ["visl"], []	# Radios that are not there, to test Android's side, and a stand-in for the rules of the display driver
WAIT = {n for g in TRY.values() for n in g} | {"snd_aloop", "dcp_fabric_core", "ane_fw_pages", "ane_h16_hwx", "ane_h16_load", "ane_h16_preload", "ane_h16_program"}
NEVER = re.compile("ane|adpdrm|anubis|aop|apple_(admac|aes|centauri|dbgview|regview|dptx|dwi|mfi|piodma|pmp|sep|sio|soc_edac|stockholm|z2|aon)|appledrm|apple_display|mux_apple_display|aurora|drm_aurora|dcp|btcentauri|snd_soc|spi_nor|spi_apple_qspi|spidev|i2c_dev|phram|nvmem_apple|pmp_|thunderbolt|vl122|phy_ti")
mods = {}
names = lambda n: n.replace("-", "_")
for line in (out / "modules.order").read_text().split():
    ko = out / (line[:-2] + ".ko")
    if ko.is_file():
        mods[names(ko.stem)] = ko
for n in ("keylight", "camera", "monitors"): mods["own_" + n] = Path(__file__).resolve().parents[1] / f"kernel/{n}/own_{n}.ko"
if not os.environ.get("QEMU"):
    for n in ("mac80211_hwsim", "hci_vhci", "vivid", "visl"): mods.pop(n, None)	# For tests only
else: mods["padtest"] = Path(__file__).resolve().parents[1] / "tests/padtest" / "padtest.ko"
def info(ko):
    d = ko.read_bytes(); r = {}
    for k in (b"alias", b"depends", b"softdep"):
        r[k.decode()] = [m.decode() for m in re.findall(rb"\0" + k + rb"=([^\0]*)\0", d.replace(b"\0", b"\0\0"))]
    return r
facts = {n: info(k) for n, k in mods.items()}
def bad(n, way=()):
    return n in mods and n not in way and ((bool(NEVER.match(n)) and n not in WAIT and n != 'apple_pmp') or any(bad(names(x), (*way, n)) for x in ",".join(facts[n]["depends"]).split(",") if x))
left = sorted(n for n in mods if bad(n))
for n in left: del mods[n]
print("left out:", *left)
done, order = {}, []
def add(n, way=()):
    if n in done or n in way or n not in mods: return
    need = [names(x) for x in ",".join(facts[n]["depends"]).split(",") if x]
    pre = [names(x) for s in facts[n]["softdep"] if "pre:" in s for x in s.split("pre:")[1].split("post:")[0].split()]
    for x in need + pre: add(x, (*way, n))
    done[n] = len(order)
    order.append((n, [done[x] for x in need + pre if x in done]))
for n in sorted(mods): add(n)
with open(to / "order", "w", newline="\n") as f:
    for n, need in order:
        f.write(f"{n}\t{' '.join(map(str, need))}\t{' '.join(a for a in facts[n]['alias'] if ' ' not in a)}\n")
(to / "try").write_text("".join(f"{g} {' '.join(n for n in l if n in done)}\n" for g, l in TRY.items() if any(n in done for n in l)))
for p in to.glob("*.ko"): p.unlink()
for n, _ in order:
    subprocess.run(["/opt/homebrew/opt/llvm/bin/llvm-strip", "--strip-debug", "-o", str(to / (n + ".ko")), str(mods[n])], check=True)
print(len(order), "drivers", sum(p.stat().st_size for p in to.glob("*.ko")) >> 20, "MB")
