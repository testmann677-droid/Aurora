#!/usr/bin/env bash
# Round 31 pipeline: build, self-test, updater proof, perf probe, screenshots,
# standalone proof, commit screenshots, package and upload release assets.
set -euo pipefail

ROOT="$(pwd)"
ROOT_WIN="$(pwd -W 2>/dev/null || echo "$ROOT")"

echo "== Build =="
(cd menufn/source/examples/example_win32_directx11 && cmd.exe //c "call build_aurora.bat")

echo "== Self-test =="
(cd menufn && ./aurora.exe --self-test | tee ../aurora-selftest.txt)
if ! grep -q "selftest done: 0 failure" aurora-selftest.txt; then echo "self-test failed"; exit 1; fi
SELFTEST_CHECKS="$(grep -c "^PASS " aurora-selftest.txt)"
echo "selftest checks: $SELFTEST_CHECKS"
if [ "$SELFTEST_CHECKS" -lt 166 ]; then echo "self-test check count dropped below 166"; exit 1; fi

echo "== Updater E2E =="
python tools/aurora-update-e2e.py menufn/aurora.exe | tee aurora-update-e2e.txt

echo "== Provenance =="
mkdir -p menufn/screenshots/round31
powershell -NoProfile -ExecutionPolicy Bypass -File tools/aurora-provenance.ps1 -Root "$ROOT_WIN" -OutFile "$ROOT_WIN/menufn/screenshots/round31/provenance.txt"

echo "== Resources =="
(cd menufn && ./aurora.exe --list-resources | tee ../aurora-resources.txt)

echo "== Perf probe =="
powershell -NoProfile -ExecutionPolicy Bypass -File tools/aurora-perf-probe.ps1 -Root "$ROOT_WIN" -Seconds 5
if [ ! -f perf/idle_hidden.txt ]; then echo "idle_hidden probe report missing"; exit 1; fi
cp perf/idle_hidden.txt aurora-idle.txt
cat aurora-perf.txt
echo "== Perf gate: hidden states must be 0 frames and 0.000% CPU =="
python - <<'PY'
import os, sys
states = ["idle_hidden", "idle_menu_open", "armed_drag_edit", "armed_rapid_edit", "armed_rapid_reset",
          "armed_pickup", "armed_auto_build", "armed_wall_retake", "armed_prefire", "armed_crosshair"]
bad = []
menu_cpu = None
menu_ram = None
for name in states:
    p = os.path.join("perf", name + ".txt")
    if not os.path.isfile(p):
        bad.append((name, "missing report", "", ""))
        continue
    vals = {}
    for line in open(p).read().splitlines():
        parts = line.split()
        if len(parts) == 2:
            vals[parts[0]] = parts[1]
    cpu = vals.get("cpu_percent", "?")
    frames = vals.get("frames_rendered", "?")
    hidden_presents = vals.get("presents_while_hidden", "?")
    print("%-18s cpu_percent=%s frames=%s hidden_presents=%s wakeups=%s" % (
        name, cpu, frames, hidden_presents, vals.get("hidden_loop_wakeups", "?")))
    if name == "idle_menu_open":
        try:
            menu_cpu = float(cpu)
        except Exception:
            menu_cpu = None
        try:
            menu_ram = float(vals.get("ram_mb", "nan"))
        except Exception:
            menu_ram = None
        try:
            menu_frames = int(frames)
        except Exception:
            menu_frames = None
        continue
    if cpu != "0.000" or frames != "0" or hidden_presents != "0":
        bad.append((name, cpu, frames, hidden_presents))
if menu_cpu is None or menu_cpu > 62.8:
    bad.append(("idle_menu_open", str(menu_cpu), "ceiling_round30", "62.8"))
if menu_ram is None or not (menu_ram <= 21.19):
    bad.append(("idle_menu_open", str(menu_ram), "ram_ceiling_round30", "21.19"))
menu_private = None
p = os.path.join("perf", "idle_menu_open.txt")
if os.path.isfile(p):
    for line in open(p).read().splitlines():
        parts = line.split()
        if len(parts) == 2 and parts[0] == "private_mb":
            try:
                menu_private = float(parts[1])
            except Exception:
                menu_private = None
if menu_private is None or not (menu_private <= 72.54):
    bad.append(("idle_menu_open", str(menu_private), "private_ceiling_round30", "72.54"))
print("private_mb=%s frames=%s" % (menu_private, menu_frames))
if menu_frames is None or menu_frames < 95 or menu_frames > 135:
    bad.append(("idle_menu_open", str(menu_frames), "frames_about_round30", "112"))
print("perf gate:", "PASS" if not bad else "FAIL " + str(bad))
if bad:
    sys.exit(1)
PY

echo "== Capture all pages =="
cd menufn
rm -rf screenshots/round31/full screenshots/round31/mid screenshots/round31/narrow screenshots/round31/standalone
mkdir -p screenshots/round31/full screenshots/round31/mid screenshots/round31/narrow screenshots/round31/standalone
./aurora.exe --capture screenshots/round31/full --width 1280 --height 760
./aurora.exe --capture screenshots/round31/mid --width 1024 --height 720
./aurora.exe --capture screenshots/round31/narrow --width 900 --height 680
ls -la screenshots/round31/full screenshots/round31/narrow
cd "$ROOT"

echo "== Standalone exe in an empty folder =="
rm -rf standalone-test
mkdir standalone-test
cp menufn/aurora.exe standalone-test/aurora-round31.exe
cd standalone-test
./aurora-round31.exe --list-resources > ../aurora-standalone-resources.txt 2>&1
cat ../aurora-standalone-resources.txt
./aurora-round31.exe --self-test > ../aurora-standalone-selftest.txt 2>&1 || true
tail -3 ../aurora-standalone-selftest.txt
./aurora-round31.exe --capture ../menufn/screenshots/round31/standalone --width 1280 --height 760
cd "$ROOT"
rm -rf standalone-test
ls -la menufn/screenshots/round31/standalone

echo "== Real standalone proof screenshots from an empty folder =="
rm -rf standalone-proof proof-out
mkdir -p standalone-proof proof-out
cp menufn/aurora.exe standalone-proof/aurora-round31.exe
count="$(ls -A standalone-proof | wc -l | tr -d ' ')"
if [ "$count" != "1" ]; then echo "empty folder must hold only the new exe"; exit 1; fi
powershell -NoProfile -ExecutionPolicy Bypass -File menufn/tools/capture-standalone-proof.ps1 -ExePath "$ROOT_WIN/standalone-proof/aurora-round31.exe" -OutDir "$ROOT_WIN/proof-out"
ls -la proof-out
if [ ! -f proof-out/standalone-proof-3.png ]; then echo "standalone proof produced no screenshots"; exit 1; fi
cp proof-out/standalone-proof-*.png menufn/screenshots/round31/standalone/
ls -la menufn/screenshots/round31/standalone

if [ "${GITHUB_REF:-}" = "refs/heads/main" ]; then
  echo "== Commit fresh screenshots =="
  if [ -f menufn/screenshots/round31/round31.md ]; then
    EXE_HASH="$(sha256sum menufn/aurora.exe | awk '{print $1}')"
    sed -i "s/@EXE_SHA256@/$EXE_HASH/g" menufn/screenshots/round31/round31.md
    echo "round31.md final exe hash: $EXE_HASH"
  fi
  git config user.name "Aurora Builder"
  git config user.email "aurora-builder@users.noreply.github.com"
  git add -A menufn/screenshots
  if git diff --cached --quiet; then echo "screenshots unchanged"; else git commit -m "Round 31: fresh screenshots, self-test, perf and updater proof" && git push; fi

  echo "== Package and upload release assets (old assets kept) =="
  python - <<'PY'
import os, zipfile
root = "menufn/screenshots/round31"
out = "aurora-round31-screenshots.zip"
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for folder in ("full", "mid", "narrow", "standalone"):
        d = os.path.join(root, folder)
        for name in sorted(os.listdir(d)):
            if name.lower().endswith(".png"):
                z.write(os.path.join(d, name), arcname="round31/%s/%s" % (folder, name))
    for name in ("ratings.txt", "round31.md", "provenance.txt"):
        p = os.path.join(root, name)
        if os.path.isfile(p):
            z.write(p, arcname="round31/" + name)
        else:
            print("WARNING missing report:", p)
    rp = "aurora-resources.txt"
    if os.path.isfile(rp):
        z.write(rp, arcname="round31/aurora-resources.txt")
    for n in (1, 2, 3):
        p = os.path.join("proof-out", "standalone-proof-%d.png" % n)
        if not os.path.isfile(p):
            raise SystemExit("missing proof screenshot: " + p)
        z.write(p, arcname="standalone-proof-%d.png" % n)
with zipfile.ZipFile(out) as z:
    names = z.namelist()
    print("zip entries:", len(names))
    for n in (1, 2, 3):
        if "standalone-proof-%d.png" % n not in names:
            raise SystemExit("proof missing from zip")
    print("has ratings:", any(n.endswith("ratings.txt") for n in names))
    print("has round31:", any(n.endswith("round31.md") for n in names))
print("zip size:", os.path.getsize(out))
PY
  cp menufn/aurora.exe aurora-round31.exe
  sha256sum aurora-round31.exe | awk '{print $1 "  aurora-round31.exe"}' > aurora-round31.exe.sha256
  cat aurora-round31.exe.sha256
  gh release view aurora-latest --repo "$GITHUB_REPOSITORY" >/dev/null 2>&1 || gh release create aurora-latest --title "Aurora latest" --notes "Aurora latest build" --repo "$GITHUB_REPOSITORY"
  gh release upload aurora-latest aurora-round31.exe aurora-round31-screenshots.zip aurora-round31.exe.sha256 --clobber --repo "$GITHUB_REPOSITORY"
  gh release view aurora-latest --json assets --repo "$GITHUB_REPOSITORY"
fi
echo "pipeline done"
