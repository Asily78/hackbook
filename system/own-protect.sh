#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Android's rules for programs (SELinux). This system starts with rules that only warn, because Google made them for another computer.
# My Mac can switch them on: for apps they count then. What drives this Mac, and what still got a warning on it, may go on and only
# warns. Nothing here changes the start: the rules are put together and loaded afterwards, and a restart is always the way back.
# own-protect.sh on | off | start   (start: at a start, when they were on and that went well)
D=/data/vendor/own-mac; P=$D/rules; T=$D/rules.try; F=/sys/fs/selinux; E=/system/etc/selinux; V=/vendor/etc/selinux
say() { echo "<4>hackbook: protection: $*" > /dev/kmsg; }
free="
aconfigd aconfigd_mainline apexd art_boot audio_vendor_parameter_parser audioserver auditctl bootanim bootstat boringssl_self_test bpfloader
cameraserver casefolding_remover credstore derive_classpath derive_sdk dmctl drmserver dump_trigger ec_crash_collector ec_executor extra_free_kbytes
firmware_tool flags_health_check fsck gatekeeperd gpuservice gsid hal_audio_default hal_bluetooth_default hal_bootctl_default hal_camera_default
hal_cas_default hal_drm_clearkey_aidl hal_drm_widevine hal_dumpstate_default hal_gatekeeper_default hal_graphics_allocator_default
hal_graphics_composer_default hal_health_default hal_health_ec_battery_limits hal_keymint_default hal_light_default hal_memtrack_default
hal_power_default hal_power_stats_default hal_secretkeeper_default hal_thermal_default hal_usb_default hal_wifi_default idmap incidentd init
init-thermal-symlinks-sh init_provisioned_config installd kcmdlinectrl kernel keystore lmkd logd lpmodify mediacodeclist_generator mediaextractor
mediametrics mediaserver mediaswcodec misctrl mmd netd odrefresh odsign perfetto pmgd prefetch recovery_persist recovery_refresh secure_element
serviceability servicemanager set_pnp_config set_power_symlinks shell snapshotservice statsd storaged super_partition_utils surfaceflinger
suspend_notification_service system_server system_suspend thermal_profile_setter toolbox traced traced_probes ueventd ueventmond update_engine usbd
vdc vendor_init vendor_shell vendor_systemhelper_app vendor_sys_qti_display vold vold_prepare_subdirs vpd_executor zygote zygote_next
"
own() {
	for d in $free; do grep -q "^(type $d)" $E/plat_sepolicy.cil $V/vendor_sepolicy.cil && echo "(typepermissive $d)"; done
	echo "(allow appdomain shell (unix_stream_socket (connectto)))"	# My Mac and its helper, which looks who asks
	echo "(allow appdomain vendor_default_prop (file (read open getattr map)))"	# Which graphics driver this Mac has
	echo "(allow appdomain sysfs (file (read open getattr)))"	# The graphics driver looks up its chip
	echo "(allow appdomain default_android_service (service_manager (find)))"	# The Neural Engine is a service Google's rules don't name
	echo "(allow appdomain shell (binder (call transfer)))"
	echo "(allow appdomain shell (fd (use)))"
	echo "(allow platform_app bluetooth_finder_prop (file (read open getattr map)))"
	echo "(allow domain kernel (fd (use)))"	# Everything here is started by a program that came with the kernel
}
make() {	# Like Android's own init does it, and ours on top
	id=$(cat $0 $V/precompiled_sepolicy | md5sum | cut -c1-12)
	[ -s $P ] && [ "$(cat $P.id 2>/dev/null)" = "$id" ] && return
	rm -f $P $P.id; v=$(cat $V/plat_sepolicy_vers.txt); g=$(cat $V/genfs_labels_version.txt); own > $D/own.cil; set --
	for f in $E/plat_sepolicy_genfs_$g.cil $E/mapping/$v.cil $E/mapping/$v.compat.cil /system_ext/etc/selinux/system_ext_sepolicy.cil /system_ext/etc/selinux/mapping/$v.cil \
		/system_ext/etc/selinux/mapping/$v.compat.cil /product/etc/selinux/product_sepolicy.cil /product/etc/selinux/mapping/$v.cil $V/plat_pub_versioned.cil \
		$V/vendor_sepolicy.cil /odm/etc/selinux/odm_sepolicy.cil $D/own.cil; do [ -s $f ] && set -- "$@" $f; done
	/system/bin/secilc $E/plat_sepolicy.cil -m -M true -G -N -c $(cat $F/policyvers) "$@" -o $P.new -f $F/null 2>&1 | tail -3 | while read -r l; do say "$l"; done
	[ -s $P.new ] && mv $P.new $P && echo $id > $P.id
}
off() { echo 0 > $F/enforce; rm -f $T; }
case $1 in
off) off; say off; exit;;
start) [ -e $T ] && { rm -f $T; echo off > $D/protect; say "the last start with it did not last, off"; exit 1; }
	until [ "$(getprop sys.boot_completed)" = 1 ]; do sleep 2; done; sleep 30;;
esac
make && load_policy $P 2>/dev/null || { say "the rules did not load"; exit 1; }
: > $T; sync; echo 2 > $F/enforce; [ "$(cat $F/enforce)" = 1 ] || { off; say "the kernel said no"; exit 1; }
say "on, for apps"
# A desktop that ends twice in the first two minutes means no. Then it is off again
s=$(pidof system_server) n=0
(for i in $(seq 1 24); do
	sleep 5; now=$(pidof system_server); [ "$now" = "$s" ] || { s=$now; n=$((n + 1)); }
	[ $n -ge 2 ] && { off; echo off > $D/protect; say "the desktop ended twice, off"; exit; }
	[ "$(cat $F/enforce)" = 1 ] || exit
done; rm -f $T; sync; say "it lasts") > /dev/null 2>&1 < /dev/null &
