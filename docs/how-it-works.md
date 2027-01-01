# How it works

## The disk

Setup makes three partitions and touches nothing else:

| Partition | Size | What is on it |
| --- | --- | --- |
| HACKBOOT | 5 GB | A very small macOS without programs. Apple's startup only starts systems that look like macOS and that the owner has allowed in Recovery. |
| HACKBOOK | 7 GB | FAT. The kernel, the unchanged images from Google and one image with our changes. |
| Data | what you chose | The apps and files of GooglebookOS. |

macOS gets smaller by the same amount. Its security settings stay as they are: the lower setting belongs to HACKBOOT alone.

## The start

1. The Mac loads our start file from HACKBOOT. It is the first stage of Aura, with our name in place of the logo.
2. That one reads the second stage, the kernel, the device tree and the first files from HACKBOOK. The second stage prepares Apple's chips the way Linux expects them.
3. [`system/init.c`](../system/init.c) is the first program. It loads the drivers, connects Google's images and lays our changes over them. Google's files are never written to.
4. Android starts as usual.

## The drivers

A driver that has never run on a Mac can stop it. So the riskier ones are tried in groups after Android has started, one group after the other. Before each attempt a note is written to the disk, and it only goes away once Android is up and the driver still runs. A group that worked is loaded early at the next start. If two starts in a row end badly, the group is tried alone and late. If that goes well it gets one more early chance, and after another bad start it always comes late. A group that stops the Mac there too is left out.

The display driver has stricter rules, because a black screen cannot show a question. It runs from the first start. Getting through Google's setup counts as proof that somebody sees the picture; on a system that was set up before, My Mac asks. Without either, the driver is left out after two starts, and My Mac offers to try again.

Monitors on USB-C stay off until you turn them on in My Mac, and need the display driver first. After one start without an answer they are off again. While they are off, `own_monitors` takes their display processors out of the device tree, so the ports still work for data and power.

## The graphics

At the first start our driver draws a few small test pictures before Android draws anything. If every pixel is right, the GPU draws the desktop from then on. If not, SwiftShader does it on the processor. When the driver or the kernel module changes, the test runs again. After two starts that ended with a frozen Mac, one start goes without the GPU. A normal restart never counts.

## The models

Every MacBook has a device tree of its own. Setup looks at the model and installs the right one. [Models](models.md) has the list. The 15-inch MacBook Air has six speakers instead of four. Setup takes their limits from the macOS on that Mac. Those limits are about heat, and a second guard of its own watches the heat too. They stay at least 12 dB below full. On a MacBook Pro the speakers are off, headphones work.

## The speakers

The speakers of a MacBook can be damaged by software. Sound goes from Android to `own-speaker`, which knows the limits of the speakers of your Mac from macOS and turns them down when they get warm. The amplifiers only stay open for 30 ms at a time and need a new permission after that. If the program stops, the speakers go quiet. They start very low and get louder over time.

Android's audio service waits a little too long after every block from the microphones and loses about an eighth of a recording. `system/mic.c` is loaded into the service and takes that waiting away.

If Setup cannot read the values of your speakers, they stay off. Headphones do not need any of this.

## Touch ID

The Secure Enclave takes the picture of a finger, compares it and keeps it. [`own-finger`](../finger) only hears whether it was one of yours, and tells Android. It unlocks the screen, but not the keys of apps.

The enclave has one store for every system on the Mac. Adding a finger writes to it, also to a record that macOS made, and that cannot be taken back. So Touch ID is experimental and off, and the kernel refuses every write, until you turn it on in My Mac. That choice is made at the start and cannot be changed by a program later. While it is off, the enclave's driver is not even loaded, except where deep sleep is on, which has to put the enclave to sleep too. It has been tried on one Mac so far, and Touch ID in macOS went on working there.

## The camera

GooglebookOS knows USB cameras but not Apple's. [`system/camera.c`](../system/camera.c) reads the picture of the sensor and offers it as a USB camera that exists only inside the kernel. The sensor and its light are on only while an app uses the camera. My Mac can cut the middle out of the wide picture, from 1.25x to 3x, and every app then gets that part.

The sensor makes video, with other rules for light and colour than Android expects from a USB camera, so the program converts every point. For its best pictures the sensor needs networks that clean the noise on the Neural Engine. Setup copies them from macOS. Without them the driver reads the sensor with a quarter of its points.

The effects for video calls, like the blur behind a person, are Google's and run on the GPU inside the camera service. If they stop that service or do not start, [`system/own-effects.sh`](../system/own-effects.sh) switches them off, and the camera goes on without them.

## Video

The decoder of the Mac first decodes a short video of ours. If the pictures are right, [`own-video`](../video) offers H.264, VP9 and AV1 to every app, up to 4096 pixels wide. If not, its list stays empty and Android uses the processor. The service starts as root to look at the decoder and then gives up those rights, because it reads videos from strangers.

## The Neural Engine

Android has an interface through which apps hand over a neural network. [`own-neural`](../neural) turns such a network into a program for the Neural Engine: convolutions, sums, pools, curves and whatever else the engine is good at. Layers it does not know stay with the processor, and so do small networks, which would be done there before the engine is awake.

No app gets a result that was not checked. Each new network first runs once on the engine and once on the processor with the same numbers, and is only used if both agree. A network with other numbers is only refused itself. If the engine stops the Mac twice, no app gets it any more, and an app whose networks fail five times in a row goes without it until the next start. The service reads networks from strangers, so it runs without any rights.

This is experimental. On a 13-inch MacBook Air the engine gave the right numbers for the service's own two test networks. Networks from apps have only been tried in the virtual machine so far, where the processor takes the place of the engine.

## My Mac and updates

My Mac is an ordinary app without root. `own-mac` writes its settings to the kernel, and accepts only a fixed list of them.

It also looks for a newer version once a day, on the release page of this project. An update is one image with our own layer over Android's files, and a text that describes it. The text is signed with the key of the app, and an update with another signature is refused.

The partition has two places for updates. A new one goes to the place that is not in use, is read back and compared, and starts with the next restart. It counts as good once the desktop has run for 90 seconds without a break. If that does not happen twice, the start goes back to the version before, and My Mac says so. "Go back" does the same by hand. An update says which kernels it goes with. A new kernel comes with Setup.

## Security

Compared with a real Googlebook, some protection is missing. SELinux only reports at first, because Google's rules were made for another computer. A switch in My Mac puts the rules together again with [our additions](../system/own-protect.sh) and loads them. They count for apps then, while the system's own programs still only report. A restart always begins without them, and they are switched off again if the desktop does not last. The keys that protect your files are kept in software, not in a security chip. Google's check of the system at startup does not cover our changes. Do not use this for anything that needs strong protection.

## Reports

Setup and My Mac can send a report when somebody ticks the box and clicks Send. Nothing is sent otherwise. [`report/worker.js`](../report/worker.js) keeps it for 90 days at Cloudflare, without anything about the sender, and gives it out only to whoever has the key.

My Mac looks for updates on GitHub once a day. GitHub counts how often a file was fetched, and [`report/users.sh`](../report/users.sh) reads that number. It says nothing about who it was.
