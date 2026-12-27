#!/usr/bin/env bash
# Static gate for the Android project. Runs on Linux; needs python3 and make, not the Android SDK.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.."

bash -n android/build-deps.sh
python3 - <(make -pn android-host 2>/dev/null | sed -n 's/^SRC := //p') <<'PY'
import glob, re, sys, xml.etree.ElementTree as ET
def need(c, m):
    if not c: sys.exit("FAIL: " + m)
A = "{http://schemas.android.com/apk/res/android}"
main = "android/app/src/main/"

m = ET.parse(main + "AndroidManifest.xml").getroot()
act = m.find("application/activity")
need(act.get(A + "name") == ".OpenUG2Activity" and act.get(A + "exported") == "true", "activity")
need(act.get(A + "screenOrientation") == "sensorLandscape", "landscape")
need([p.get(A + "name") for p in m.findall("uses-permission")] == ["android.permission.INTERNET"], "only the INTERNET permission")
for f in ("res/values/strings.xml", "res/drawable/ic_launcher.xml"): ET.parse(main + f)

gradle = open("android/app/build.gradle").read()
pkg = re.search(r"namespace '([\w.]+)'", gradle).group(1)
java = main + "java/" + pkg.replace(".", "/") + "/OpenUG2Activity.java"
need("package " + pkg + ";" in open(java).read(), "the activity's package is the namespace")

cmake = open("android/app/CMakeLists.txt").read()
globs = re.search(r"file\(GLOB GAME_SRC CONFIGURE_DEPENDS ([^)]*)\)", cmake).group(1).split()
out = re.search(r'EXCLUDE REGEX "([^"]*)"', cmake).group(1).replace("\\\\", "\\")
files = {f for g in globs for f in glob.glob(g.replace("${ROOT}/", "")) if not re.search(out, f)}
want = set(open(sys.argv[1]).read().split())
need(files == want, "CMakeLists.txt and the Makefile's SRC differ: only-cmake=%s only-make=%s" % (sorted(files - want), sorted(want - files)))

pins = lambda p: re.findall(r"^(?:SDL|PNG)_(?:TAG|SHA)=(\S+)", open(p).read(), re.M)
need(len(pins("android/build-deps.sh")) == 4 and pins("android/build-deps.sh") == pins("ios/build-deps.sh"), "dependency pins match the iOS build")
print("check_android: PASS")
PY
