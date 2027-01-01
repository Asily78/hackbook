# Models

The list is in [`Kinds.swift`](../setup/Kinds.swift). Setup only accepts the models in `BOARDS` in [`pack.py`](../setup/pack.py).

| | Model | State |
| --- | --- | --- |
| J813 | MacBook Air 13-inch, M5 | Works |
| J815 | MacBook Air 15-inch, M5 | Works, speakers at most 12 dB below full |
| J704 | MacBook Pro 14-inch, M5 | Experimental, speakers off |
| J714S, J714C | MacBook Pro 14-inch, M5 Pro and M5 Max | Experimental, speakers off |
| J716S, J716C | MacBook Pro 16-inch, M5 Pro and M5 Max | Experimental, speakers off |
| J413, J415 | MacBook Air 13-inch and 15-inch, M2 | Not accepted yet |
| J713, J715, J604 | MacBook Air 13-inch and 15-inch, MacBook Pro 14-inch, M4 | Not accepted yet |

Nobody has started Hackbook on an experimental model. All of it is prepared from the device trees, the drivers and the files in macOS.

## What differs

* The device tree. `system/build.sh` puts one for each accepted model into Setup.
* The radio. The MacBook Airs with M5 and the models with M5 Pro and M5 Max have Apple's N1. The MacBook Pro with M5 and everything older have one from Broadcom, and [`Broadcom.swift`](../setup/Broadcom.swift) takes its programs out of macOS. `init.c` only loads the drivers of the radio that is there.
* The speakers. `own-speaker` knows the two MacBook Airs with M5 and leaves the speakers of every other model off.

## M2 and M4

The kernel has drivers for their start, disk, screen, graphics, keyboard, trackpad and USB-C, and Setup finds the programs of their radios. This is left:

* M2 needs the `-fw27` device trees, for the firmware that macOS 27 installs. They are for the firmware of 27.2. Nobody has checked newer ones.
* M2 sends sound through `snd_soc_apple_mca` and `apple_sio`. `system/order.py` keeps both out, so headphones stay silent too.
* M4 has its own way to hand the screen and the camera over from the first loader to Linux. It is in the loader, but Hackbook's start has never used it.
* Setup has to check the files from macOS on a Mac with such a chip: trackpad, camera and start files have other names or forms there.
* Somebody has to start it. Setup will accept a model once it has come up to the desktop on one.
