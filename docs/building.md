# Building

This needs a Mac with Apple silicon, macOS 26 or newer, about 60 GB of free space and [Homebrew](https://brew.sh). A full build takes about ten minutes on an M5, without the downloads.

## Tools

```sh
brew install llvm lld make bindgen rust gnu-sed findutils coreutils gawk openssl@3 \
  erofs-utils e2fsprogs lz4 xz bison flex pkgconf zig openjdk qemu
/usr/bin/python3 -m pip install --user pillow
```

The kernel has files whose names differ only in upper and lower case, and the disk of a Mac does not tell them apart. Make a disk image that does, and link it as `work`:

```sh
hdiutil create -size 60g -type SPARSE -fs "Case-sensitive APFS" -volname hackbook ~/hackbook-work
hdiutil attach -nobrowse -mountpoint ~/hackbook-mnt ~/hackbook-work.sparseimage
ln -s ~/hackbook-mnt work
```

## Sources

```sh
zsh sources.sh
```

It downloads the sources of Linux, Aura and Mesa at fixed commits, the open parts of Android and Google's image, and applies our patches. It can be stopped and started again.

Two things it does not do:

- **The compilers of Mesa.** `work/gpu/tools` needs `mesa_clc`, `vtn_bindgen2` and `asahi_clc`. Build them for macOS from the same Mesa, with `-Dmesa-clc=enabled -Dinstall-mesa-clc=true -Dprecomp-compiler=enabled -Dinstall-precomp-compiler=true`. `work/gpu/venv` is a Python environment with `meson`, `mako`, `packaging` and `pyyaml`, and with `glslangValidator` in its `bin`.
- **The tools for Android apps.** `work/apk/tools` needs `aapt2` 9.5.3, `r8-9.6.3.jar` and `apksig-9.5.3.jar` from maven.google.com. Google's licence applies to them.

## Everything in order

```sh
bash kernel/build.sh
zsh graphics/build.sh new
sh speakers/build.sh
zsh mymac/build.sh
zsh loader/build.sh
zsh system/build.sh
sh setup/build.sh "$PWD/out"
```

`out/Hackbook Setup.app` is the result. After a change you only repeat the step of its folder and the last two.

## Tests

Nothing here touches a real disk. The installer works on disk images.

```sh
(cd video/core && OWN_VIDEO_STREAMS="$PWD/../../work/codec/src/cros-codecs-0.0.6/src/codec" cargo test)
sh tests/setup/run.sh "$PWD/work/t/setup" "$PWD/out/Hackbook Setup.app/Contents/Resources/Parts"
python3 tests/setup/finish.py work/t/finish
python3 tests/startcheck.py
sh tests/sleep.sh
sh tests/camera/colors.sh
sh tests/neural/check/run.sh work/t/neural.bin
python3 tests/neural/compare.py work/t/compare
sh tests/neural/network.sh
mkdir -p work/t/inc/linux; touch work/t/inc/linux/types.h work/t/inc/linux/string.h
cc -w -Iwork/t/inc -Iwork/linux/drivers/hid tests/palm.c -o work/t/palm && work/t/palm
```

The first one runs the installer: partitions, refusals, a whole installation, update and removal. The second does the same for the app in Recovery, with tools that only pretend. The third gives our start files to the loader's own code.

For the virtual machine the parts are built with stand-ins for the hardware:

```sh
(cd system && QEMU=1 zsh build.sh)
sh tests/vm.sh work/dl/quartz-recovery.zip
tests/mac 900 try
```

Run `system/build.sh` again without `QEMU` afterwards. Setup refuses the parts for the virtual machine.

The Neural Engine is tested with two small networks that macOS compiles for the Mac they run on. `python3 tests/neural/make.py work/t/neural "…/Hackbook Setup/neural.bin"` puts them next to the work folder of Setup before it makes the system. They are not part of a release.

`compare.py` makes small networks with our own code and with macOS and compares the programs. `network.sh` hands thousands of damaged networks to the service's code. In the virtual machine, `own-apps 10150` uses the engine as an app does and compares every answer with Android's own.

The recording has a test of its own. `tests/mic/feed.c` plays a counter where the microphones would be, and `tests/mic/Mic.java` records it as an app and counts what is missing.

The Mac's own hardware can only be tested on the Mac. "Last start report" in Setup shows what the last start wrote down.

## An update for My Mac

```sh
python3 setup/update.py work/update notes.txt
```

It packs the parts that `system/build.sh` made last. The three files in the folder go to a release on GitHub, and My Mac finds them there. `notes.txt` is what it shows, one line for each point. Raise the number in `VERSION` before the build. The app only accepts files that are signed with the key it was built with, so a copy of this project with its own key needs its own address in `mymac/src/Update.java`.

`python3 tests/update.py work/t/up 27.1` makes one for the virtual machine. There the property `debug.hackbook.update` tells the app which folder to look in.

## The website

`docs/index.html` is the website, without a build step. `zsh docs/render/all.sh WORK` draws its laptop again. WORK needs four pictures of the running system, named at the top of the script. They are not in the repository.
