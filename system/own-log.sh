#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Messages of the system go to the kernel's list, from where the first program keeps them on the disk. What apps write stays out: that
# place is not encrypted. own-lines knows them by their number. Which app was opened when is nobody's business either.
from=
while true; do
	/system/bin/logcat -b main,system,crash -v brief -v uid $from FlagStore:F MediaProvider:F AiAiFed:F SystemServiceRegistry:F ContextImpl:F PhBaseOp:F AsyncOperation:F AppOpService:F UserManager:E AppIdPermissionPolicy:F ModernMediaScanner:F idmap2d:F libprocessgroup:F SurfaceFlinger:E HWComposer:E dex2oat64:F servicemanager:F hiddenapi:F PackageSettings:F DefaultPermGrantPolicy:F \
		AndroidRuntime:I '*:W' | /vendor/bin/own-lines
	from="-T 1"
	sleep 1
done
