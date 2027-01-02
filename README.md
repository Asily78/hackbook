# Hackbook

GooglebookOS on Macs with Apple silicon, started directly from the disk. macOS stays next to it.

![Photo of a MacBook Air that runs GooglebookOS, with My Mac open](docs/pictures/real-my-mac.webp)

I have it running on one Mac, a 13-inch MacBook Air with macOS 27.3 beta (26C5035r). More pictures are on the [website](https://asily78.github.io/hackbook/).

> [!WARNING]
> Setup changes the partitions of your disk. It is an early version. Have a backup, and a second Mac that could restore yours.

**Testers wanted:** do you have another Mac with Apple silicon? Try it and [tell how it went](https://github.com/Asily78/hackbook/issues/new?template=macbook.yml), also when it did not start. Setup can send a report too, only when you tick it.

## State

| | |
| --- | --- |
| Works | desktop and apps, keyboard, trackpad, graphics, Wi-Fi, speakers, headphones, microphones, camera, Bluetooth, brightness, keyboard light, USB-C devices and monitors, battery, video decoder, sleep |
| Macs | MacBook Air 13-inch and 15-inch with M5 |
| Experimental Macs | Every other Mac from M1 to M6: MacBook Air, Pro and Neo, iMac, Mac mini, Mac Studio and Mac Pro. Nobody has started Hackbook on one yet. [Models](docs/models.md) says what each of them lacks, and their speakers stay off |
| Experimental | Touch ID, off until you turn it on. The Neural Engine for apps, whose own test has passed on the 13-inch |
| Missing | Thunderbolt, deep sleep |

The driver for USB-C monitors is off until you turn it on in My Mac. A driver that stops the Mac twice is tried alone, once Android is up, and only comes back if that works.

Touch ID is new and has been tried on one Mac so far, where it also kept working in macOS. The Secure Enclave keeps the fingers of every system on the Mac in one store. If you turn it on, Hackbook writes to that store, and this cannot be taken back. While it is off, nothing is written.

Android's rules for apps (SELinux) are off until you turn them on in My Mac, and then they count for apps only. The keys for your files are kept in software. Don't use it for anything that needs strong protection.

## Installing

You need a Mac with Apple silicon, macOS 27, about 50 GB of free space, and the power adapter. On the 15-inch MacBook Air the speakers start very quiet and stay below half of full volume.

1. Get `Hackbook-Setup.zip` from the [releases](https://github.com/Asily78/hackbook/releases). You can also [build it](docs/building.md) yourself.
2. Open Hackbook Setup. macOS blocks it the first time, because I don't have a paid Apple developer account. Go to System Settings, Privacy & Security, and click Open Anyway.
3. Choose the size and let it work. It downloads 7.7 GB from Google, and on a Mac older than M5 often 1.3 GB from Apple. Changing the disk needs the password of your Mac: Setup hands it straight to macOS's own `sudo`, through its input and not on a command line, and neither stores nor sends it. [`Job.swift`](setup/Job.swift) has the lines.
4. Shut down the Mac, hold the power button, choose Hackbook and enter your password. Setup shows this step as an animation before you close it.

This also works on a Mac that never had another system. Apple only starts other systems with the security setting “Permissive”, so step 4 turns it on for the Hackbook volume. macOS keeps its own setting.

Updates come through My Mac, the settings app inside GooglebookOS. To remove everything, open Setup on macOS again.

## Good to know

There are no files from Google or Apple in this repository. Setup gets GooglebookOS (the recovery image of the HP Googlebook 14) from Google's server and copies Apple's firmware from your own macOS. Please don't post either of them in issues.

GooglebookOS is not open source, and Google's terms do not allow it on other computers. Hackbook is not made or supported by Google, Apple or HP.

## The code

[How it works](docs/how-it-works.md) explains the disk, the start and the drivers, and [Models](docs/models.md) has the list of Macs. [Building](docs/building.md) has the tools and the tests. The installer is in `setup`, My Mac in `mymac`, the start and the services in `system`, and the patches for Linux and Mesa in `kernel` and `graphics`.

Did you try it on another Mac than the 13-inch MacBook Air? [This form](https://github.com/Asily78/hackbook/issues/new?template=macbook.yml) has a short list to go through.

If something breaks, open Last start report in Setup and add it to an [issue](https://github.com/Asily78/hackbook/issues). Setup takes out the network names, addresses and serial numbers it recognises. Read it once more before you post it. Or click Send, there or in My Mac. That takes a tick of yours each time, and what arrives is not public. It is kept for 90 days. No report is sent by itself.

## Credits

This would not exist without [Asahi Linux](https://asahilinux.org) and [Aurora Silicon](https://github.com/aurora-silicon), who made Linux, the loader and the graphics driver work on Apple's chips, and [gbos-vm](https://github.com/skylartaylor/gbos-vm) by Skylar Taylor-Barrick, which showed how to start GooglebookOS outside a Googlebook. Android, Mesa and erofs-utils do the rest.

AI was used in this project and made its final edits.

[GPL-3.0-or-later](LICENSE), with the parts for Linux and the loader under GPL-2.0. If you pass on a changed version, publish its source, name this project and give yours another name. [NOTICE](NOTICE) lists the work of others.
