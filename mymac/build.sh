#!/bin/zsh
# SPDX-License-Identifier: GPL-3.0-or-later
# The app My Mac, without the Android SDK. mymac/build.sh  (javac, and aapt2, R8 and apksig from maven.google.com in work/apk/tools)
set -e
cd "$(dirname "$0")"; here=$PWD; work=${here:h}/work; t=$work/apk; b=$t/build; java=/opt/homebrew/opt/openjdk/bin
rm -rf $b; mkdir -p $b/{stubs,classes,gen,dex,stubclasses} $work/own
res=$work/google/system/system/framework/framework-res.apk	# Names and numbers of Android's own resources
$t/tools/aapt2 compile --dir res -o $b/res.zip
$t/tools/aapt2 link -I $res --manifest AndroidManifest.xml --java $b/gen --auto-add-overlay -o $b/app.apk $b/res.zip
python3 make-stubs.py $b/stubs
colors=$($t/tools/aapt2 dump resources $res 2>/dev/null | sed -nE 's/^ *resource (0x[0-9a-f]+) color\/(system_[a-z_]+_(light|dark)) PUBLIC.*/public static final int \2 = \1;/p' | sort -u)
mkdir -p $b/stubs/android; print "package android;\npublic final class R { public static final class color {\n$colors\n} }" > $b/stubs/android/R.java
$java/javac -nowarn -d $b/stubclasses $(find $b/stubs -name "*.java")
$java/javac -Xlint:all -cp $b/stubclasses -d $b/classes --release 21 src/*.java $(find $b/gen -name "*.java")
$java/java -cp $t/tools/r8-9.6.3.jar com.android.tools.r8.D8 --release --min-api 35 --lib ${java:h}/libexec/openjdk.jdk/Contents/Home --lib $b/stubclasses --output $b/dex $(find $b/classes -name "*.class")
(cd $b/dex && zip -q -X ../app.apk classes.dex)
k=$t/key.p12	# Made once on the computer that builds it. Never part of the project
[ -f $k ] || $java/keytool -genkeypair -keystore $k -storetype PKCS12 -storepass hackbook -alias app -keyalg EC -groupname secp256r1 -validity 20000 -dname "CN=hackbook" 2>/dev/null
$java/java --class-path $t/tools/apksig-9.5.3.jar Sign.java $b/app.apk $work/own/MyMac.apk $k
ls -la $work/own/MyMac.apk
