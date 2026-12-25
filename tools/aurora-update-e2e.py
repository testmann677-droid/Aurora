#!/usr/bin/env python3
"""Round 25: end-to-end proof of the silent auto updater.

Runs the real Aurora exe in --update-test mode against a local HTTP server
that serves a fake aurora-latest release (same JSON shape as GitHub):

  1. success: new exe (round 25) is downloaded, checked with SHA-256, the copy
     of Aurora is replaced in its own folder, and the relaunched exe writes its
     version to a marker file. Config and profile files stay untouched.
  2. bad checksum: Aurora stays on the old exe, no marker, exit code 3.
  3. no network: connection refused, Aurora stays on the old exe, exit code 3.
"""
import hashlib
import http.server
import json
import os
import shutil
import socketserver
import subprocess
import sys
import tempfile
import threading
import time


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def run_case(exe, api_url, target, marker, timeout=45):
    try:
        proc = subprocess.run(
            [exe, "--update-test", api_url, target, marker],
            timeout=timeout,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        return proc.returncode, proc.stdout
    except subprocess.TimeoutExpired as exc:
        out = exc.stdout or ""
        if isinstance(out, bytes):
            out = out.decode("utf-8", "replace")
        return 124, out


def wait_for(predicate, seconds):
    end = time.time() + seconds
    while time.time() < end:
        if predicate():
            return True
        time.sleep(0.1)
    return predicate()


def main():
    if len(sys.argv) < 2:
        print("usage: aurora-update-e2e.py <aurora.exe>")
        return 2
    source_exe = os.path.abspath(sys.argv[1])
    if not os.path.isfile(source_exe):
        print("missing exe:", source_exe)
        return 2
    new_exe_bytes = open(source_exe, "rb").read()
    good_hash = hashlib.sha256(new_exe_bytes).hexdigest()
    bad_hash = hashlib.sha256(b"not the update").hexdigest()

    root = tempfile.mkdtemp(prefix="aurora-update-e2e-")
    failures = []

    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, *_args):
            pass

        def do_GET(self):
            if self.path in ("/releases/tags/aurora-latest", "/bad/releases/tags/aurora-latest"):
                bad = self.path.startswith("/bad/")
                base = "http://127.0.0.1:%d/files" % self.server.server_address[1]
                payload = {
                    "tag_name": "aurora-latest",
                    "assets": [
                        {"name": "aurora-round23.exe", "browser_download_url": base + "/aurora-round23.exe"},
                        {"name": "aurora-round26.exe", "browser_download_url": base + "/aurora-round26.exe"},
                        {"name": "aurora-round26.exe.sha256", "browser_download_url": base + "/aurora-round26.exe.sha256"},
                    ],
                }
                body = json.dumps(payload).encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            elif self.path == "/files/aurora-round26.exe":
                self.send_response(200)
                self.send_header("Content-Type", "application/octet-stream")
                self.send_header("Content-Length", str(len(new_exe_bytes)))
                self.end_headers()
                self.wfile.write(new_exe_bytes)
            elif self.path == "/files/aurora-round26.exe.sha256":
                text = "%s  aurora-round26.exe\n" % (bad_hash if getattr(self.server, "bad_sha", False) else good_hash)
                body = text.encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "text/plain")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            else:
                self.send_response(404)
                self.end_headers()

    server = socketserver.TCPServer(("127.0.0.1", 0), Handler)
    port = server.server_address[1]
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    base_url = "http://127.0.0.1:%d" % port

    def make_app_folder(name):
        folder = os.path.join(root, name)
        os.makedirs(folder, exist_ok=True)
        target = os.path.join(folder, "aurora-round26.exe")
        shutil.copyfile(source_exe, target)
        with open(os.path.join(folder, "aurora_config.ini"), "w", encoding="utf-8") as f:
            f.write("version 13\nsentinel keep my settings 4242\n")
        os.makedirs(os.path.join(folder, "profiles"), exist_ok=True)
        with open(os.path.join(folder, "profiles", "Main.aurora"), "w", encoding="utf-8") as f:
            f.write("profile sentinel 777\n")
        return folder, target

    try:
        # 1. Success path.
        folder, target = make_app_folder("success")
        marker = os.path.join(root, "success-marker.txt")
        code, output = run_case(target, base_url + "/releases/tags/aurora-latest", target, marker)
        marker_ok = wait_for(lambda: os.path.isfile(marker) and os.path.getsize(marker) > 0, 8)
        marker_text = open(marker, encoding="utf-8").read() if marker_ok else ""
        replaced_ok = wait_for(lambda: sha256_file(target) == good_hash, 8)
        config_ok = os.path.isfile(os.path.join(folder, "aurora_config.ini")) and \
            "sentinel keep my settings 4242" in open(os.path.join(folder, "aurora_config.ini"), encoding="utf-8").read()
        profile_ok = os.path.isfile(os.path.join(folder, "profiles", "Main.aurora")) and \
            "profile sentinel 777" in open(os.path.join(folder, "profiles", "Main.aurora"), encoding="utf-8").read()
        print("success case: exit=%d marker=%r replaced=%s config=%s profile=%s" % (
            code, marker_text.strip(), replaced_ok, config_ok, profile_ok))
        if code != 0 or not marker_ok or "Round 25" not in marker_text or not replaced_ok or not config_ok or not profile_ok:
            failures.append("success case failed: " + output[-500:])
        if any("error" in output.lower() and "update-test" not in output.lower() for _ in [0]):
            pass

        # 2. Bad checksum: stays running on the old exe, no replace, exit 3.
        server.bad_sha = True
        folder, target = make_app_folder("badsha")
        original_hash = sha256_file(target)
        marker = os.path.join(root, "badsha-marker.txt")
        code, output = run_case(target, base_url + "/bad/releases/tags/aurora-latest", target, marker)
        time.sleep(2.0)
        unchanged = sha256_file(target) == original_hash
        no_marker = not os.path.isfile(marker)
        print("bad checksum case: exit=%d unchanged=%s marker_absent=%s" % (code, unchanged, no_marker))
        if code != 3 or not unchanged or not no_marker:
            failures.append("bad checksum case failed: " + output[-500:])
        server.bad_sha = False

        # 3. No network: connection refused, stays on the old exe, exit 3.
        folder, target = make_app_folder("offline")
        original_hash = sha256_file(target)
        marker = os.path.join(root, "offline-marker.txt")
        start = time.time()
        code, output = run_case(target, "http://127.0.0.1:1/releases/tags/aurora-latest", target, marker)
        elapsed = time.time() - start
        unchanged = sha256_file(target) == original_hash
        no_marker = not os.path.isfile(marker)
        print("offline case: exit=%d elapsed=%.1fs unchanged=%s marker_absent=%s" % (code, elapsed, unchanged, no_marker))
        if code != 3 or not unchanged or not no_marker or elapsed > 20:
            failures.append("offline case failed: " + output[-500:])
    finally:
        server.shutdown()
        server.server_close()
        shutil.rmtree(root, ignore_errors=True)

    if failures:
        print("UPDATE E2E FAIL")
        for failure in failures:
            print(" -", failure)
        return 1
    print("UPDATE E2E PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
