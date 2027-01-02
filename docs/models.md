# Models

The list is in [`Kinds.swift`](../setup/Kinds.swift), 60 Macs. Only the two MacBook Airs with M5 have started Hackbook so far.

Experimental means that everything is prepared from the device trees, the drivers and Apple's own files, and that the tests pass, but nobody has started it there yet. It can stay black. macOS is not touched by that: hold the power button and choose it again.

## What an experimental Mac lacks

| | |
| --- | --- |
| Speakers | Off on all of them, so that nothing breaks. Loud sound can damage a speaker, and `own-speaker` only knows the limits of the two MacBook Airs with M5. Bluetooth and USB work. Headphones use a chip of their own, except on the MacBook Neo, which has no sound yet |
| Graphics | Prepared for every macOS 27. On the MacBook Pro with M3 Max (14-core) and the Mac Studio with M3 Ultra the processor draws everything, which is slower |
| Camera | Prepared for the MacBooks and iMacs from M1 to M3, the MacBook Pro with M4 Pro and M4 Max (not the 14-inch one with M4 Pro), and the MacBook Neo. Older ones than M5 give a plainer picture. Missing on the other Macs with M4, and with M5 Pro, M5 Max and M6 |
| Built-in microphones | Prepared for every MacBook and iMac except the iMac with M1, the MacBook Neo and the MacBook Pro with M6 |
| Touch Bar | Dark on the 13-inch MacBook Pro |
| Touch ID | Only tried on the 13-inch MacBook Air with M5 |
| Desktops | Plug in a keyboard and a mouse by USB. The sound of the monitor does not work |

## What differs

* The device tree. `system/build.sh` puts one for each model into Setup. M2 uses those for the firmware of macOS 27.
* The radio. The MacBook Airs and the Macs with M5 Pro, M5 Max, M5 Ultra and M6 have Apple's N1. Almost every older one, and the MacBook Pro with M5, has one from Broadcom, and [`Broadcom.swift`](../setup/Broadcom.swift) takes its programs out of macOS. `init.c` only loads the drivers of the radio that is there.
* The firmware of macOS. Its version decides how the system talks to the screen and the graphics. The drivers know that of M5 in every macOS 27, and that of the older Macs only in 27.2. On an older Mac with another macOS, [`Apple.swift`](../setup/Apple.swift) gives the small startup volume of Hackbook the startup files of 27.2.1, straight from Apple's server (1.3 GB). The macOS of the Mac stays as it is. An unknown firmware starts with a fixed picture, drawn by the processor.

`python3 tests/models.py` compares the device tree of every model with the drivers that come with the system.

## The list

| | Model | State |
| --- | --- | --- |
| J804 | MacBook Pro 14-inch, M6 | Experimental |
| J873G | Mac mini, M6 | Experimental |
| J813 | MacBook Air 13-inch, M5 | Works |
| J815 | MacBook Air 15-inch, M5 | Works, speakers at most 12 dB below full |
| J704 | MacBook Pro 14-inch, M5 | Experimental |
| J714C | MacBook Pro 14-inch, M5 Max | Experimental |
| J714S | MacBook Pro 14-inch, M5 Pro | Experimental |
| J716C | MacBook Pro 16-inch, M5 Max | Experimental |
| J716S | MacBook Pro 16-inch, M5 Pro | Experimental |
| J775C | Mac Studio, M5 Max | Experimental |
| J775D | Mac Studio, M5 Ultra | Experimental |
| J873S | Mac mini, M5 Pro | Experimental |
| J713 | MacBook Air 13-inch, M4 | Experimental |
| J715 | MacBook Air 15-inch, M4 | Experimental |
| J604 | MacBook Pro 14-inch, M4 | Experimental |
| J614C | MacBook Pro 14-inch, M4 Max | Experimental |
| J614S | MacBook Pro 14-inch, M4 Pro | Experimental |
| J616C | MacBook Pro 16-inch, M4 Max | Experimental |
| J616S | MacBook Pro 16-inch, M4 Pro | Experimental |
| J575C | Mac Studio, M4 Max | Experimental |
| J773G | Mac mini, M4 | Experimental |
| J773S | Mac mini, M4 Pro | Experimental |
| J623 | iMac 24-inch, M4, 2 ports | Experimental |
| J624 | iMac 24-inch, M4, 4 ports | Experimental |
| J613 | MacBook Air 13-inch, M3 | Experimental |
| J615 | MacBook Air 15-inch, M3 | Experimental |
| J504 | MacBook Pro 14-inch, M3 | Experimental |
| J514M | MacBook Pro 14-inch, M3 Max (14-core) | Experimental |
| J514C | MacBook Pro 14-inch, M3 Max (16-core) | Experimental |
| J514S | MacBook Pro 14-inch, M3 Pro | Experimental |
| J516M | MacBook Pro 16-inch, M3 Max (14-core) | Experimental |
| J516C | MacBook Pro 16-inch, M3 Max (16-core) | Experimental |
| J516S | MacBook Pro 16-inch, M3 Pro | Experimental |
| J575D | Mac Studio, M3 Ultra | Experimental |
| J433 | iMac 24-inch, M3, 2 ports | Experimental |
| J434 | iMac 24-inch, M3, 4 ports | Experimental |
| J413 | MacBook Air 13-inch, M2 | Experimental |
| J415 | MacBook Air 15-inch, M2 | Experimental |
| J493 | MacBook Pro 13-inch, M2 | Experimental |
| J414C | MacBook Pro 14-inch, M2 Max | Experimental |
| J414S | MacBook Pro 14-inch, M2 Pro | Experimental |
| J416C | MacBook Pro 16-inch, M2 Max | Experimental |
| J416S | MacBook Pro 16-inch, M2 Pro | Experimental |
| J180D | Mac Pro, M2 Ultra | Experimental |
| J475C | Mac Studio, M2 Max | Experimental |
| J475D | Mac Studio, M2 Ultra | Experimental |
| J473 | Mac mini, M2 | Experimental |
| J474S | Mac mini, M2 Pro | Experimental |
| J313 | MacBook Air 13-inch, M1 | Experimental |
| J293 | MacBook Pro 13-inch, M1 | Experimental |
| J314C | MacBook Pro 14-inch, M1 Max | Experimental |
| J314S | MacBook Pro 14-inch, M1 Pro | Experimental |
| J316C | MacBook Pro 16-inch, M1 Max | Experimental |
| J316S | MacBook Pro 16-inch, M1 Pro | Experimental |
| J375C | Mac Studio, M1 Max | Experimental |
| J375D | Mac Studio, M1 Ultra | Experimental |
| J274 | Mac mini, M1 | Experimental |
| J457 | iMac 24-inch, M1, 2 ports | Experimental |
| J456 | iMac 24-inch, M1, 4 ports | Experimental |
| J700 | MacBook Neo 13-inch, A18 Pro | Experimental |
