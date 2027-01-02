# SPDX-License-Identifier: GPL-3.0-or-later
"""Our parts over the vendor files. The files of the image from Google stay as they are.
Everything that may be passed on goes into own.tar. What comes from Google's image or from the Mac itself is only listed
in make.json, and Setup adds it on the Mac of the user."""
import io, json, os, re, stat, struct, subprocess, sys, tarfile
from pathlib import Path
HERE = Path(__file__).resolve().parent; R = HERE.parent / "work"; V = R / "img/vendor.img"; A = R / "cf/apex"; O = R / "own"
BIN = "/opt/homebrew/opt/erofs-utils/bin/"
sys.path.insert(0, str(R / "gbos-vm/image"))
import erofs_metadata
erofs_metadata.D = BIN + "dump.erofs"
meta = lambda p: erofs_metadata.metadata(V, "/" + p)
old = lambda p: (R / "google/vendor" / p).read_bytes()
files, gone, later = {}, set(), {}
def add(p, b, label="vendor_configs_file", mode=0o644): files[p] = (b if isinstance(b, bytes) else b.encode(), label, mode)
def there(p, how, label="vendor_configs_file", mode=0o644): later[p] = {"how": how, "label": f"u:object_r:{label}:s0", "mode": mode}	# Made by Setup
def hide(*ps):
    for p in ps:
        if (R / "google/vendor" / p).exists(): gone.add(p)
        else: print("not there:", p)
def names(folder, pattern): return [f"{folder}/{p.name}" for p in sorted((R / "google/vendor" / folder).iterdir()) if re.search(pattern, p.name)]

# Services for chips that this Mac does not have
hide(*names("etc/init", r"qti|qcom|qlm-service|qt-service|qseecomd|qttest|hlosmink|hdcp|ipacm|insmod|time_daemon|get_variant|vendor\.sensors|trusty|weaver|vboot|vpd\.rc|flashrom|futility|fwtool|i2c-executor|suspend_diagnostics|fwupd|oemlock|desktop_kernel_max|init\.bluey|init\.quartz|touchpad-inhibitor|power_attr|powertool|sys_tuner|qdcmss|storage_metrics|snapshot_collector|ota_recovery|bluetooth|camera-tool|mdtool|adb-usb-bridge|charge_control|init\.adbd|memtrack|sensors-service|keyboard_proxy|timberslide|ec_battery"))
hide(*[p for p in names("etc/init/hw", r"qcom|qti|target")])
hide(*names("etc/vintf/manifest", r"^(?!android\.hardware\.camera\.provider).*(qti|qcom|qspa|qasr|IAGM|IListenSound|IPAL|trusty|weaver|bluetooth|bt_lmp|bttpi|c2_manifest|futility|i2c|camera-tool|oemlock|boot-service|mdtool|snapshot|usb|sensors-multihal|charge_control|memtrack|keyboard_proxy)"))
hide(*names("etc/permissions", r"bluetooth|vulkan|sensor|nfc|qti|qcom|aicore_qc|fingerprint|strongbox"))
hide(*names("lib64", r"Qnn|LiteRt.*Qualcomm|^libOpenCL\.so$"))	# For the AI chip and the graphics of that laptop. Without them Google's apps go straight to the graphics or the processor
hide("etc/init/android.hardware.thermal-service.desktop.rc")	# See own.rc
hide("overlay/framework-res__quartz__auto_generated_rro_vendor.apk", "overlay/SettingsGoogleFutureFaceEnroll__quartz__auto_generated_rro_vendor.apk")	# names the face and finger readers of that laptop
hide("apex/com.android.hardware.audio.desktop-arpal.apex", "apex/com.android.hardware.fingerprint.crosfp.apex", "apex/com.android.hardware.keymint.strongbox.desktop.apex", "apex/com.google.android.hardware.biometrics.face.apex")

without = lambda *l: "<permissions>" + "".join(f"<unavailable-feature name='android.hardware.{n}' />" for n in l) + "</permissions>\n"
add("etc/permissions/own.xml", without("bluetooth", "bluetooth_le", "microphone"))	# system/etc/permissions/features.xml promises them
add("etc/own/bluetooth.xml", without("microphone"))	# Takes its place when the controller was found, see init.c
there("etc/vintf/manifest/bluetooth_own.xml", "copy etc/vintf/manifest/bluetooth_hci.xml")
add("bin/own-bt", (O / "bt").read_bytes(), "vendor_shell_exec", 0o755)
add("bin/hw/android.hardware.bluetooth-service.cuttlefish", (R / "aosp/bluetooth/android.hardware.bluetooth-service.cuttlefish").read_bytes(), "hal_bluetooth_default_exec", 0o755)

there("firmware/apple/centauri/j813-ftab.bin", "wireless", "vendor_firmware_file")	# The program of the Wi-Fi chip
there("firmware/apple/tpmtfw-j813.bin", "trackpad", "vendor_firmware_file")
there("firmware/apple/isp_2224_01XX.dat", "camera", "vendor_firmware_file")
there("firmware/apple/ispane-j813.afpp", "noise", "vendor_firmware_file")	# With it the sensor gives all of its points, and the Neural Engine cleans the picture
add("firmware/apple/avd-fw-v5-t2.bin", (HERE.parent / "kernel/firmware/avd-fw-v5-t2.bin").read_bytes(), "vendor_firmware_file")	# Runs inside the video decoder
add("bin/own-chips", (O / "chips").read_bytes(), "vendor_shell_exec", 0o755)
add("bin/own-chips.sh", (HERE / "own-chips.sh").read_bytes(), "vendor_shell_exec", 0o755)
add("etc/own/clip.bin", (HERE / "clip.bin").read_bytes())
there("etc/own/mac", "mac")	# Which Mac it is and its macOS, for reports
there("etc/own/neural.bin", "neural")	# Only where tests/neural made it
# Google's camera service asks this list which USB camera is the built-in one. The lens is a guess, macOS does not tell it
add("bin/own-camera", (O / "camera").read_bytes(), "vendor_shell_exec", 0o755)
add("etc/camera/internal_usb_camera_info.txtpb", """camera_modules {
  key: "1d6b:0102"
  value {
    lens_info { available_focal_lengths: 2.7 available_apertures: 2.0 minimum_focus_distance: 0.3 optimal_focus_distance: 0.5 }
    sensor_info {
      physical_size { width: 3.84 height: 2.16 }
      pixel_array_size { width: 1920 height: 1080 }
      active_array { left: 0 top: 0 right: 1920 bottom: 1080 }
    }
    enable_face_detection: true
    facing: FACING_FRONT
  }
}
""")
# The effects for video calls, like the blur behind a person. They are drawn by the GPU, with OpenGL because there is no OpenCL here.
# Until own-effects.sh finds that they work, the camera goes without them
add("etc/camera/effect_config_usb.json", '{ "stream_manipulators": [] }\n')
add("etc/own/effects.json", json.dumps({"stream_manipulators": [
    {"name": "Include", "config": "/vendor/etc/camera/common_post_process.json"},
    {"name": "VcEffects", "config": {"segmentation_gpu_api": "OpenGl", "relighting_gpu_api": "OpenGl", "segmentation_delegate": "Gpu", "relighting_delegate": "Gpu",
        "retouch_delegate": "Gpu", "enable_latency_logs": False}},
    {"name": "AutoFraming", "config": {"process_frame_rate": 0, "enable_logs": False}}]}, indent=1) + "\n")
add("bin/own-effects.sh", (HERE / "own-effects.sh").read_bytes(), "vendor_shell_exec", 0o755)

# Open replacements, from Google's public test image of AOSP
K = A / "com.android.hardware.keymint.rust_nonsecure"
add("bin/hw/android.hardware.security.keymint-service", (K / "bin/hw/android.hardware.security.keymint-service.nonsecure").read_bytes(), "hal_keymint_default_exec", 0o755)
add("lib64/own/libcrypto.so", (K / "lib64/libcrypto.so").read_bytes(), "vendor_file")
for n in ("keymint", "secureclock", "sharedsecret"):
    add(f"etc/vintf/manifest/own-{n}.xml", (K / f"etc/vintf/android.hardware.security.{n}-service.xml").read_bytes())
for n in ("gatekeeper.nonsecure", "security.secretkeeper", "usb", "memtrack"):
    n = "com.android.hardware." + n + ".apex"
    add("apex/" + n, (A / n).read_bytes(), "vendor_apex_file")
add("apex/com.android.hardware.audio.apex", (R / "aosp/security/com.android.hardware.audio.apex").read_bytes(), "vendor_apex_file")
for p in (R / "aosp/audio-config").glob("*.xml"): add("etc/" + p.name, p.read_bytes())
# Sound: card 0 is the microphones (Android always looks for them there), card 1 the Mac's sound card and card 2 the loop to own-speaker, which plays on the speakers or the headphones. Each takes exactly one format, and sound over USB has its own part
x = (R / "aosp/audio-config/audio_policy_configuration.xml").read_text(); usb = '<xi:include href="usb_audio_policy_configuration.xml"/>'
if usb not in x: x = x.replace('<xi:include href="r_submix_audio_policy_configuration.xml"/>', '<xi:include href="r_submix_audio_policy_configuration.xml"/>\n        ' + usb)
assert usb in x; add("etc/audio_policy_configuration.xml", x)
add("etc/vintf/manifest/audio_usb.xml", '<manifest version="1.0" type="device">\n    <hal format="aidl">\n        <name>android.hardware.audio.core</name>\n        <version>4</version>\n        <fqname>IModule/usb</fqname>\n    </hal>\n</manifest>\n')
add("etc/primary_audio_policy_configuration.xml", (HERE / "sound.xml").read_text())
B = A / "com.android.hardware.boot"
add("bin/hw/android.hardware.boot-service.android-desktop", (B / "bin/hw/android.hardware.boot-service.default").read_bytes(), "hal_bootctl_default_exec", 0o755)
add("etc/vintf/manifest/own-boot.xml", (B / "etc/vintf/android.hardware.boot-service.default.xml").read_bytes())
G = A / "com.google.cf.gralloc"
# It looks for the driver of a screen by name. Ours are not in its list, so they take the places of two chips that no Mac has
x = (G / "lib64/libminigbm_gralloc.so").read_bytes()
for a, b in ((b"meson", b"apple"), (b"synaptics", b"simpledrm")):
    assert len(a) == len(b) and x.count(b"\0" + a + b"\0") == 1, a
    x = x.replace(b"\0" + a + b"\0", b"\0" + b + b"\0")
add("lib64/libminigbm_gralloc.so", x, "same_process_hal_file")
for n in ("libminigbm_gralloc4_utils.so", "android.hardware.graphics.allocator-V3-ndk.so", "android.hardware.graphics.common-V7-ndk.so"):
    add("lib64/" + n, (G / "lib64" / n).read_bytes(), "same_process_hal_file")
for n in ("mapper.minigbm.so", "gralloc.default.so"):
    add("lib64/hw/" + n, (R / "aosp/graphics/extracted" / n).read_bytes(), "same_process_hal_file")
add("bin/hw/android.hardware.graphics.allocator-service.minigbm", (G / "bin/hw/android.hardware.graphics.allocator-service.minigbm").read_bytes(), "hal_graphics_allocator_default_exec", 0o755)
add("etc/vintf/manifest/own-allocator.xml", '<manifest version="9.0" type="device"><hal format="aidl"><name>android.hardware.graphics.allocator</name><version>2</version><fqname>IAllocator/default</fqname></hal></manifest>\n')
x = old("etc/init/hwc3-drm.rc").decode(); assert x.count("capabilities SYS_NICE\n") == 1
add("etc/init/hwc3-drm.rc", x.replace("capabilities SYS_NICE\n", "capabilities SYS_NICE SYS_TTY_CONFIG\n"))	# Only who has this can own the screen, see kernel/patches/0015
add("etc/vintf/manifest/own-mapper.xml", '<manifest version="9.0" type="device"><hal format="native"><name>mapper</name><fqname>@5.0/minigbm</fqname></hal></manifest>\n')
H = A / "com.android.hardware.graphics.composer.drm_hwcomposer"
add("bin/hw/android.hardware.composer.hwc3-service.drm", (H / "bin/hw/android.hardware.composer.hwc3-service.drm").read_bytes(), "hal_graphics_composer_default_exec", 0o755)
add("lib64/drm_hwcomposer_atom_reporter.so", (H / "lib64/drm_hwcomposer_atom_reporter.so").read_bytes(), "same_process_hal_file")
P = A / "com.google.cf.vulkan"
add("lib64/hw/vulkan.pastel.so", (P / "lib64/hw/vulkan.pastel.so").read_bytes(), "same_process_hal_file")
# The speakers behind their protection, with what macOS knows about the speakers of this Mac
add("bin/own-speaker", (O / "speaker/own-speaker").read_bytes(), "vendor_shell_exec", 0o755); there("etc/own/speaker.sgv", "speakers")
add("bin/own-sleep.sh", (HERE / "own-sleep.sh").read_bytes(), "vendor_shell_exec", 0o755)
add("bin/own-protect.sh", (HERE / "own-protect.sh").read_bytes(), "vendor_shell_exec", 0o755)
import hashlib
g = (O / "gpu/vulkan.aurora.so").read_bytes(); add("lib64/hw/vulkan.aurora.so", g, "same_process_hal_file")	# The GPU of this Mac, see own-gpu.sh
add("bin/own-gpu-test", (O / "gpu/test").read_bytes(), "vendor_shell_exec", 0o755); gpu = (HERE / "own-gpu.sh").read_text()
if os.environ.get("QEMU"): gpu = gpu.replace("vulkan.aurora.so", "vulkan.pastel.so 0x333").replace("*aurora*|*agx*", "*").replace("v=aurora", "v=pastel; say passed").replace("= aurora ]", "= pastel ]")	# No such GPU there. The way is the same
add("bin/own-gpu.sh", gpu.encode(), "vendor_shell_exec", 0o755); add("bin/own-end.sh", (HERE / "own-end.sh").read_bytes(), "vendor_shell_exec", 0o755)
add("etc/own/gpu-id", hashlib.sha256(g + (R / "out/drivers/gpu/drm/aurora/drm_aurora.ko").read_bytes()).hexdigest()[:16] + "\n")
for n in ("compute-0", "level-1", "version-1_3"):
    add(f"etc/permissions/android.hardware.vulkan.{n}.xml", (P / f"etc/permissions/android.hardware.vulkan.{n}.prebuilt.xml").read_bytes())

add("etc/fstab.android-desktop", """/dev/block/mapper/userdata /data ext4 rw,nodev,noatime,nosuid wait,check,formattable,latemount,fileencryption=aes-256-xts:aes-256-cts:v2
/dev/block/mapper/metadata /metadata ext4 noatime,nosuid,nodev,commit=1 wait,formattable,check
/dev/block/mapper/misc /misc emmc defaults defaults
/devices/*/usb* auto auto defaults voldmanaged=usb:auto
""")
# The video decoder for every app
add("bin/own-video", (O / "video").read_bytes(), "vendor_shell_exec", 0o755); add("etc/media_codecs.xml", (HERE / "media_codecs.xml").read_bytes())
add("etc/vintf/manifest/own-video.xml", '<manifest version="1.0" type="device"><hal format="aidl"><name>android.hardware.media.c2</name><version>1</version><fqname>IComponentStore/default</fqname></hal></manifest>\n')
# Touch ID. init.c puts these two in place of the empty one and of the video decoder's when it is switched on
add("bin/own-finger", (O / "finger").read_bytes(), "vendor_shell_exec", 0o755); add("etc/permissions/own-finger.xml", "<permissions/>\n")
add("etc/own/finger.xml", '<permissions><feature name="android.hardware.fingerprint"/></permissions>\n')
add("etc/own/finger-manifest.xml", '<manifest version="1.0" type="device"><hal format="aidl"><name>android.hardware.media.c2</name><version>1</version><fqname>IComponentStore/default</fqname></hal>'
    '<hal format="aidl"><name>android.hardware.biometrics.fingerprint</name><version>5</version><fqname>IFingerprint/default</fqname></hal></manifest>\n')
# The Neural Engine for apps
add("bin/own-neural", (O / "neural").read_bytes(), "vendor_shell_exec", 0o755)
add("etc/vintf/manifest/own-neural.xml", '<manifest version="1.0" type="device"><hal format="aidl"><name>android.hardware.neuralnetworks</name><version>1</version><fqname>IDevice/neural-engine</fqname></hal></manifest>\n')
if os.environ.get("QEMU"): add("bin/own-apps", (O / "apps").read_bytes(), "vendor_shell_exec", 0o755)
add("lib64/own-mic/libown-mic.so", (O / "mic.so").read_bytes(), "vendor_file")
add("etc/init/own.rc", (HERE / "own.rc").read_bytes())
there("lib64/libwifi-hal.so", "wifi lib64/libwifi-hal.so", "vendor_file")
add("bin/own-mac", (O / "mac").read_bytes(), "vendor_shell_exec", 0o755); add("app/MyMac/MyMac.apk", (O / "MyMac.apk").read_bytes(), "vendor_app_file")	# The app and what it may not do by itself
add("etc/own/version", (HERE.parent / "VERSION").read_bytes()); add("bin/own-lines", (O / "lines").read_bytes(), "vendor_shell_exec", 0o755)
add("bin/own-log.sh", (HERE / "own-log.sh").read_bytes(), "vendor_shell_exec", 0o755)
if os.environ.get("QEMU"): add("etc/own/test.sh", (HERE.parent / "tests/test.sh").read_bytes()); add("bin/own-padplay", (O / "padplay").read_bytes(), "vendor_shell_exec", 0o755); add("bin/own-play", (O / "play/play").read_bytes(), "vendor_shell_exec", 0o755); [add(f"etc/own/play/{p.name}", p.read_bytes()) for p in (O / "play").glob("*.bin")]
for n in ("Apple_MTP_multi-touch", "Apple_SPI_Trackpad"): add(f"usr/idc/{n}.idc", (HERE / "trackpad.idc").read_bytes())	# The second is the one of the M1, M1 Pro and M1 Max
add("bin/own-setup.sh", (HERE / "own-setup.sh").read_bytes(), "vendor_shell_exec", 0o755)
ours = ("ro.hardware.vulkan",)	# set at each start
props = dict(l.split("=", 1) for l in (HERE / "own.prop").read_text().splitlines() if "=" in l and l[0] != "#")
m = meta("build.prop")
later["build.prop"] = {"how": "settings build.prop", "label": m["xattrs"]["security.selinux"].decode().rstrip("\0"), "mode": m["mode"] & 0o7777}

S = R / "google/system/system/etc/init"
quiet = ["gscutil.rc", "gscd.rc", "gscutil-executor.rc", "pinweaver_storaged.rc", "check_tpm_clear.rc", "timberslide.rc", "udsattestation.rc"]	# the security chip of a Googlebook
assert all((S / n).exists() for n in quiet)
need = {"."}
for p in [*files, *gone, *later]:
    while "/" in p: p = p.rsplit("/", 1)[0]; need.add(p)
need.add("firmware/brcm")	# Setup fills it on a Mac with a radio from Broadcom
to = R / "parts"; to.mkdir(exist_ok=True); tar = to / "own.tar"
with tarfile.open(tar, "w", format=tarfile.PAX_FORMAT) as t:
    def put(name, kind, mode, uid, gid, label, data=b""):
        i = tarfile.TarInfo(name); i.type, i.mode, i.uid, i.gid, i.size, i.mtime = kind, mode, uid, gid, len(data), 1230768000
        if label: i.pax_headers = {"SCHILY.xattr.security.selinux": label}
        t.addfile(i, io.BytesIO(data))
    for p in sorted(need):
        try: m = meta(p if p != "." else "")
        except (subprocess.CalledProcessError, TypeError): m = {"mode": 0o755, "uid": 0, "gid": 2000, "xattrs": {"security.selinux": b"u:object_r:vendor_file:s0"}}
        put("vendor" if p == "." else "vendor/" + p, tarfile.DIRTYPE, m["mode"] & 0o7777, m["uid"], m["gid"], m["xattrs"]["security.selinux"].decode().rstrip("\0"))
    for p in sorted(gone - files.keys()): put("vendor/" + p, tarfile.CHRTYPE, 0, 0, 0, None)
    for p, (b, label, mode) in files.items(): put("vendor/" + p, tarfile.REGTYPE, mode, 0, 2000 if "bin/" in p else 0, f"u:object_r:{label}:s0", b)
    for image, folder, hidden in (("system.img", "system/etc/init", quiet), ("product.img", "etc/permissions", ["android.hardware.biometrics.face.xml", "android.hardware.fingerprint.xml"]),
            ("system_ext.img", "etc/init", ["desktop-trusty_security_vm_launcher.rc"])):  # Starts again each second without a security chip, for ever
        top = "" if image == "system.img" else image[:-4] + "/"
        parts = folder.split("/")
        for p in ([""] if top else []) + ["/".join(parts[:i + 1]) for i in range(len(parts))]:
            m = erofs_metadata.metadata(R / "img" / image, "/" + p)
            put((top + p).rstrip("/"), tarfile.DIRTYPE, m["mode"] & 0o7777, m["uid"], m["gid"], m["xattrs"]["security.selinux"].decode().rstrip("\0"))
        for n in hidden: put(f"{top}{folder}/{n}", tarfile.CHRTYPE, 0, 0, 0, None)
(to / "make.json").write_text(json.dumps({"files": later, "without": [*props, *ours], "settings": [f"{k}={v}" for k, v in props.items()]}, indent=1) + "\n")
print(len(files), "files,", len(later), "made by Setup,", len(gone), "hidden,", tar.stat().st_size >> 20, "MB")
