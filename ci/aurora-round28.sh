#!/usr/bin/env bash
# Round 28 pipeline: build, self-test, updater proof, perf probe, screenshots,
# standalone proof, commit screenshots, package and upload release assets.
set -euo pipefail

ROOT="$(pwd)"
ROOT_WIN="$(pwd -W 2>/dev/null || echo "$ROOT")"

echo "== Build =="
(cd menufn/source/examples/example_win32_directx11 && cmd.exe //c "call build_aurora.bat")

echo "== Self-test =="
(cd menufn && ./aurora.exe --self-test | tee ../aurora-selftest.txt)

echo "== Updater E2E =="
python tools/aurora-update-e2e.py menufn/aurora.exe | tee aurora-update-e2e.txt

echo "== Provenance =="
mkdir -p menufn/screenshots/round28
powershell -NoProfile -ExecutionPolicy Bypass -File tools/aurora-provenance.ps1 -Root "$ROOT_WIN" -OutFile "$ROOT_WIN/menufn/screenshots/round28/provenance.txt"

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
        continue
    if cpu != "0.000" or frames != "0" or hidden_presents != "0":
        bad.append((name, cpu, frames, hidden_presents))
if menu_cpu is None or menu_cpu > 164.7:
    bad.append(("idle_menu_open", str(menu_cpu), "ceiling", "164.7"))
print("perf gate:", "PASS" if not bad else "FAIL " + str(bad))
if bad:
    sys.exit(1)
PY

echo "== Capture all pages =="
cd menufn
rm -rf screenshots/round28/full screenshots/round28/mid screenshots/round28/narrow screenshots/round28/standalone
mkdir -p screenshots/round28/full screenshots/round28/mid screenshots/round28/narrow screenshots/round28/standalone
./aurora.exe --capture screenshots/round28/full --width 1280 --height 760
./aurora.exe --capture screenshots/round28/mid --width 1024 --height 720
./aurora.exe --capture screenshots/round28/narrow --width 900 --height 680
ls -la screenshots/round28/full screenshots/round28/narrow
cd "$ROOT"

echo "== Standalone exe in an empty folder =="
rm -rf standalone-test
mkdir standalone-test
cp menufn/aurora.exe standalone-test/aurora-round28.exe
cd standalone-test
./aurora-round28.exe --list-resources > ../aurora-standalone-resources.txt 2>&1
cat ../aurora-standalone-resources.txt
./aurora-round28.exe --self-test > ../aurora-standalone-selftest.txt 2>&1 || true
tail -3 ../aurora-standalone-selftest.txt
./aurora-round28.exe --capture ../menufn/screenshots/round28/standalone --width 1280 --height 760
cd "$ROOT"
rm -rf standalone-test
ls -la menufn/screenshots/round28/standalone

echo "== Real standalone proof screenshots from an empty folder =="
rm -rf standalone-proof proof-out
mkdir -p standalone-proof proof-out
cp menufn/aurora.exe standalone-proof/aurora-round28.exe
count="$(ls -A standalone-proof | wc -l | tr -d ' ')"
if [ "$count" != "1" ]; then echo "empty folder must hold only the new exe"; exit 1; fi
powershell -NoProfile -ExecutionPolicy Bypass -File menufn/tools/capture-standalone-proof.ps1 -ExePath "$ROOT_WIN/standalone-proof/aurora-round28.exe" -OutDir "$ROOT_WIN/proof-out"
ls -la proof-out
if [ ! -f proof-out/standalone-proof-3.png ]; then echo "standalone proof produced no screenshots"; exit 1; fi
cp proof-out/standalone-proof-*.png menufn/screenshots/round28/standalone/
ls -la menufn/screenshots/round28/standalone

if [ "${GITHUB_REF:-}" = "refs/heads/main" ]; then
  echo "== Commit fresh screenshots =="
  if [ -f menufn/screenshots/round28/round28.md ]; then
    EXE_HASH="$(sha256sum menufn/aurora.exe | awk '{print $1}')"
    sed -i "s/@EXE_SHA256@/$EXE_HASH/g" menufn/screenshots/round28/round28.md
    echo "round28.md final exe hash: $EXE_HASH"
  fi
  git config user.name "Aurora Builder"
  git config user.email "aurora-builder@users.noreply.github.com"
  git add -A menufn/screenshots
  if git diff --cached --quiet; then echo "screenshots unchanged"; else git commit -m "Round 28: fresh screenshots, self-test, perf and updater proof" && git push; fi

  echo "== Package and upload release assets (old assets kept) =="
  python - <<'PY'
import os, zipfile
root = "menufn/screenshots/round28"
out = "aurora-round28-screenshots.zip"
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for folder in ("full", "mid", "narrow", "standalone"):
        d = os.path.join(root, folder)
        for name in sorted(os.listdir(d)):
            if name.lower().endswith(".png"):
                z.write(os.path.join(d, name), arcname="round28/%s/%s" % (folder, name))
    for name in ("ratings.txt", "round28.md", "provenance.txt"):
        p = os.path.join(root, name)
        if os.path.isfile(p):
            z.write(p, arcname="round28/" + name)
        else:
            print("WARNING missing report:", p)
    rp = "aurora-resources.txt"
    if os.path.isfile(rp):
        z.write(rp, arcname="round28/aurora-resources.txt")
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
    print("has round28:", any(n.endswith("round28.md") for n in names))
print("zip size:", os.path.getsize(out))
PY
  cp menufn/aurora.exe aurora-round28.exe
  sha256sum aurora-round28.exe | awk '{print $1 "  aurora-round28.exe"}' > aurora-round28.exe.sha256
  cat aurora-round28.exe.sha256
  gh release view aurora-latest --repo "$GITHUB_REPOSITORY" >/dev/null 2>&1 || gh release create aurora-latest --title "Aurora latest" --notes "Aurora latest build" --repo "$GITHUB_REPOSITORY"
  gh release upload aurora-latest aurora-round28.exe aurora-round28-screenshots.zip aurora-round28.exe.sha256 --clobber --repo "$GITHUB_REPOSITORY"
  gh release view aurora-latest --json assets --repo "$GITHUB_REPOSITORY"
fi
echo "pipeline done"
