`system/clip.bin` is one 1080p picture that `clip.swift` draws itself and macOS packs as H.264. Next to it is the sum of what macOS unpacks from it. To make it again:

    swiftc -O tests/clip/clip.swift -o work/t/clip/clip && work/t/clip/clip work/t/clip && python3 tests/clip/pack.py work/t/clip
