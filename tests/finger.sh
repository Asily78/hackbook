# Test only: adds a finger with the pretend reader of finger/fake.cpp. Send it with sh1

am force-stop --user 10 com.android.settings; am start --user 10 -a android.settings.FINGERPRINT_ENROLL >/dev/null; sleep 4; input text 1234; sleep 1; input keyevent 66; sleep 4
for i in 1 2 3; do input tap 1760 1360; sleep 1; done; input tap 2098 1360; sleep 4
dumpsys fingerprint | grep "Current op" | cut -c1-120
for i in 1 2 3 4 5; do echo ${1:-1} > /data/local/tmp/finger; sleep 1.5; done; sleep 2
dumpsys fingerprint | grep -o '"id":10,"count":[0-9]*'
(timeout 2 cat /dev/kmsg) | grep "hackbook: finger" | tail -${2:-8} | cut -d';' -f2
