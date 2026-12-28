# SPDX-License-Identifier: GPL-3.0-or-later
"""The last step with tools that only pretend: wrong passwords, another Recovery, damaged files, and a stop after every single command.
python3 finish.py WORKDIR   (a folder that does not exist)"""
import json, os, plistlib, subprocess as sp, sys, hashlib
from pathlib import Path

here, w = Path(__file__).resolve().parent, Path(sys.argv[1]).resolve()
w.mkdir(parents=True)
exe, tools, root, state = w / "finish", w / "tools", w / "hackbook", w / "state.json"
sp.run(["/usr/bin/clang", "-fobjc-arc", "-O2", "-Wall", "-Wextra", "-Werror", "-mmacosx-version-min=13.0", "-DTEST", here.parents[1] / "setup/finish/Finish.m", "-framework", "Cocoa", "-framework", "CoreText", "-lutil", "-o", exe], check=True)
G, S, M, F = ("%08d-0000-4000-8000-000000000000" % i for i in range(1, 5))
FAKE = '''#!/usr/bin/python3 -I
import json, os, plistlib, sys, termios, time, signal
p, name, a = %r, os.path.basename(sys.argv[0]), sys.argv[1:]
s = json.load(open(p))
s["calls"].append([name] + a)
def save(): json.dump(s, open(p, "w"))
save()
def say(t, slow=False):
    for part in ([t] if not slow else list(t)): sys.stdout.write(part); sys.stdout.flush(); slow and time.sleep(0.005)
def secret(question):
    say(question, True)
    time.sleep(0.05)
    t = termios.tcgetattr(0); old = t[3]; t[3] &= ~termios.ECHO
    termios.tcsetattr(0, termios.TCSAFLUSH, t)  # Throws away what came too early
    x = sys.stdin.readline().rstrip("\\n"); t[3] = old; termios.tcsetattr(0, termios.TCSANOW, t); say("\\n")
    return x
def stop(when):
    if s.get("stop") == name + when: os.kill(os.getppid(), signal.SIGKILL); time.sleep(0.05); sys.exit(1)
if name == "diskutil":
    d = {s["root"]: {"VolumeUUID": s["S"], "APFSVolumeGroupID": s["G"], "MountPoint": s["root"]}, "/": {"VolumeUUID": "x", "APFSVolumeGroupID": s["M"], "MountPoint": "/"}, s["F"]: {}}.get(a[-1])
    if d is None: sys.exit(1)
    sys.stdout.buffer.write(plistlib.dumps(d))
elif name == "mount": pass
elif name == "bputil" and a[0] == "-d":
    say("Current local policy:\\nOS environment:\\nOS Type                                       : %%s\\nOS Pairing Status                             : %%s\\n" %% (s["type"], s["pair"]))
    say("Security Mode:               " + ("Permissive (smb0 && smb1): 1" if s["open"] else "Full       (smb0): absent") + "\\nKernel CTRR Status:          " + ("Disabled   (sip2): 1" if s["open"] else "Enabled    (sip2): absent") + "\\nCustomKC or fuOS Image4 Hash            (coih): " + ("AB" * 48 if s["object"] else "absent") + "\\n")
elif name == "bputil":
    stop(" before")
    say("It is possible to render your system unbootable with this tool.\\nUse at your own risk!\\n\\n")
    say("Authorized user: ", True); u = sys.stdin.readline().strip()
    for i in range(3):
        if secret("Please enter password for user %%s: " %% u) == s["password"] and u == "jane": break
        say("Failed to create ACM context with provided username and password\\n")
    else: sys.exit(1)
    if s.get("fail") == name: say("Error: 5\\n"); sys.exit(5)
    s["open"], s["object"] = True, False; save(); stop(" after")
elif name == "kmutil" and a[0] == "inspect":
    say("Mach-O boot properties derived for boot kernel collection:\\n{\\n    kcbz : %%s\\n    kcwf : 1\\n}\\n" %% s.get("kcbz", "0"))
elif name == "kmutil":
    stop(" before")
    if not s["open"]: say("not permissive\\n"); sys.exit(3)
    say("By setting a custom boot object, you will be putting your system into Permissive Security.\\n" + s.get("ask", "Are you sure you want to do this? (enter y or n)") + "\\n")  # The words of macOS 27
    if sys.stdin.readline().strip() != s.get("yes", "y"): say("aborting custom boot object installation.\\n"); sys.exit(1)
    say("Username:\\n"); u = sys.stdin.readline().strip()
    if not s.get("mute"): say("Password:\\n")
    if secret("") != s["password"] or u != "jane": say("Unable to set credentials, possibly wrong name or password\\n"); sys.exit(1)
    if s.get("fail") == name: say("no\\n"); sys.exit(7)
    s["object"] = True; save(); stop(" after")
elif name == "bless":
    if secret("Password: ") != s["password"]: sys.exit(1)
    s["boot"] = a[a.index("--mount") + 1]; save()
''' % str(state)
tools.mkdir()
for n in ("diskutil", "mount", "bputil", "kmutil", "bless"):
    (tools / n).write_text(FAKE)
    (tools / n).chmod(0o755)
core = root / "System/Library/CoreServices"
PASS = "Şifre 1: y/n \"$x"
checks = 0


def fresh(**more):
    sp.run(["rm", "-rf", root], check=True)
    core.mkdir(parents=True)
    (root / "hackbook").mkdir()
    (root / "hackbook/start.macho").write_bytes(b"object")
    (root / ".IAPhysicalMedia").write_text("x")
    (core / "SystemVersion-disabled.plist").write_text("v")
    plan = {"group": G, "system": S, "macos": M, "files": F, "user": "jane", "name": "Jane", "sum": hashlib.sha256(b"object").hexdigest()}
    plan.update(more.pop("plan", {}))
    (root / "hackbook/plan.plist").write_bytes(plistlib.dumps(plan))
    state.write_text(json.dumps({"calls": [], "root": str(root), "G": G, "S": S, "M": M, "F": F, "type": "one true recoveryOS", "pair": "Paired", "open": False, "object": False, "password": PASS, "boot": str(root), **more}))


def go(what="go", password=PASS):
    r = sp.run([exe, root, what], env={**os.environ, "HKTOOLS": str(tools), "HKPASS": password}, capture_output=True, text=True, timeout=60)
    return r.stdout.strip() if r.returncode == 0 else r.returncode


def now(): return json.loads(state.read_text())
def opens(): return (root / ".IAPhysicalMedia").exists() and (core / "SystemVersion-disabled.plist").exists()
def ready(): s = now(); return s["open"] and s["object"] and not (root / ".IAPhysicalMedia").exists() and (core / "SystemVersion.plist").exists()


def check(ok, what):
    global checks
    checks += 1
    if not ok:
        print("FAIL", what, now(), (root / "hackbook/finish.log").read_text() if (root / "hackbook/finish.log").exists() else "")
        sys.exit(1)


fresh(); check(go("look") == "0", "look"); check(not any(c[0] in ("kmutil", "bless") or "-nc" in c for c in now()["calls"]), "looking changes nothing")
check(go() == "done" and ready(), "the whole step"); check(go("look") == "1", "finished")
log = (root / "hackbook/finish.log").read_text()
check(PASS not in log and PASS not in json.dumps(now()["calls"], ensure_ascii=False) and "***" not in log, "the password is nowhere")
check([c for c in now()["calls"] if "configure-boot" in c][0][1:] == ["configure-boot", "-c", str(root / "hackbook/start.macho"), "-v", str(root), "--compress"], "arguments")
fresh(open=True); check(go() == "done" and ready() and not any("-nc" in c for c in now()["calls"]), "already allowed")
for p in ("wrong", " "):
    fresh(); check(go(password=p) == "The password is not right." and not now()["open"] and opens(), "wrong password")
    check(go() == "done" and ready(), "right the second time")
fresh(open=True); check(go(password="x").startswith("That did not work") and opens(), "wrong password for the second tool")
for ask, yes in (("Continue? [y/n]", "y"), ("Continue? (Y/N)", "y"), ("Are you sure (yes/no)?", "yes"), ("Type yes or no", "yes")): fresh(ask=ask, yes=yes); check(go() == "done" and ready(), ask)
fresh(mute=True); check(go() == "done" and ready(), "a password question that does not arrive")
for t in ("recoveryOS", "macOS"): fresh(type=t); check(go("look") == "2" and go() == "not ready" and opens(), t)
fresh(pair="Not Paired"); check(go("look") == "3", "another Recovery")
for k, v in (("system", G), ("group", S), ("files", M), ("macos", "x"), ("sum", "0" * 64), ("user", "")): fresh(plan={k: v}); check(go("look") == "4", "damaged " + k)
fresh(); (root / "hackbook/plan.plist").unlink(); check(go("look") == "4", "no plan")
for k in ("16384", ""): fresh(kcbz=k); check(go().startswith("The startup file is damaged") and not now()["open"], "protected mode")
for t in ("bputil", "kmutil"): fresh(fail=t); check(go().startswith("That did not work") and opens(), t + " fails")
for t in ("bputil", "kmutil"):
    for when in (" before", " after"):
        fresh(stop=t + when); check(go() == -9 and opens(), "power off " + t + when)
        s = now(); del s["stop"]; state.write_text(json.dumps(s))
        check(go("look") == "0" and go() == "done" and ready(), "goes on " + t + when)
fresh(); check(go("back") == "done" and now()["boot"] == "/" and not now()["open"], "macOS starts again")
fresh(); check(go("back", "x") != "done" and now()["boot"] == str(root), "wrong password")
print("PASS", checks, "checks")
