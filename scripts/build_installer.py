#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Build the Open Office installer with the project-local Inno Setup 6.7.4 and optionally test it.

Inputs are the verified default-entry runtime, the Visual C++ runtime DLLs from the local Visual
Studio VC\\Redist folder and installer/OpenOffice.iss (with its Chinese messages and notes). The
compiler's signature, the runtime host and the CRT files are checked first; an existing setup or
evidence file is never overwritten. --test installs the result silently into a new folder under
build/installer-check (no shortcuts), compares every installed file with its source, starts the
installed OpenOffice.exe the way a double-click would and records which msvcp140.dll it loaded,
then uninstalls silently and checks that the uninstall entry and installed files are gone.

Usage:
    python -I scripts/build_installer.py --test
    python -I scripts/build_installer.py --test --same-day 2   # a second build on the same day: ...-yyyymmdd-2-win64
"""

import argparse
import datetime
import filecmp
import hashlib
import json
import os
import subprocess
import sys
import time
import winreg
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))  # python -I
from gold_runtime import gold_files

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "build" / "full-source-run-stage8-tuned-only-r2"  # --source overrides
MANIFESTS = ROOT / "build" / "installer-manifests"
CRT = Path(r"D:\Microsoft Visual Studio\18\Community\VC\Redist\MSVC\14.51.36231\x64\Microsoft.VC145.CRT")
CRT_FILES = ["msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll", "vcruntime140.dll", "vcruntime140_1.dll"]
CRT_DESTINATIONS = ["", "converter"]
ISCC = ROOT / "dependencies" / "innosetup-6.7.4" / "install" / "ISCC.exe"
SCRIPT = ROOT / "installer" / "OpenOffice.iss"
TEXT_FILES = [SCRIPT, ROOT / "installer" / "ChineseSimplified.isl", ROOT / "installer" / "安装前说明.txt"]
ENGINE_LICENSES = ROOT / "installer" / "third-party" / "llama.cpp-LICENSES.txt"  # installed into ai-engine
DIST = ROOT / "dist"
EVIDENCE = ROOT / "evidence" / "installer"
CHECK = ROOT / "build" / "installer-check"
APP_ID = "{ABE6780B-54BF-4D7B-B666-31FA29478AAA}"
CHECK_ID = "{1B556D2B-E56A-44A2-9658-DC1A1B5BEED4}"
CHECK_NAME = None  # folder name under build/installer-check; the setup name unless retesting
UNINSTALL_KEY = rf"HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\{APP_ID}_is1"


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def powershell(command):
    command = "[Console]::OutputEncoding=[System.Text.Encoding]::UTF8; " + command
    return subprocess.run(["powershell", "-NoProfile", "-Command", command], capture_output=True,
                          text=True, encoding="utf-8", errors="replace").stdout.strip()


def signature(path):
    out = powershell(f"$s = Get-AuthenticodeSignature -LiteralPath '{path}'; "
                     "$s.Status.ToString() + '|' + $s.SignerCertificate.Subject")
    status, _, subject = out.partition("|")
    return {"status": status, "subject": subject}


def file_version(path):
    return powershell(f"(Get-Item -LiteralPath '{path}').VersionInfo.FileVersion")


def registry(key):
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key.split("\\", 1)[1]) as handle:
            values = [winreg.EnumValue(handle, i) for i in range(winreg.QueryInfoKey(handle)[1])]
            return {name: value.hex() if isinstance(value, bytes) else value for name, value, _ in values}
    except FileNotFoundError:
        return None


def runtime_files(stats=None):
    yield from gold_files(SOURCE, stats)


def payload(stats):
    runtime = list(runtime_files(stats))
    stats.update(runtime_files=len(runtime), runtime_bytes=sum(p.stat().st_size for _, p in runtime))
    yield from runtime
    for folder in CRT_DESTINATIONS:
        for name in CRT_FILES:
            rel = (Path(folder) / name).as_posix()
            if (SOURCE / rel).is_file():
                if sha256(SOURCE / rel) != sha256(CRT / name):
                    sys.exit(f"staged CRT differs from signed distribution: {rel}")
            else:
                yield rel, CRT / name
    if (SOURCE / "ai-engine").is_dir():
        yield "ai-engine/llama.cpp-LICENSES.txt", ENGINE_LICENSES


def write_manifest(path, marker):
    stats, blobs, destinations = {}, {}, set()
    lines = []
    total = unique = 0
    for rel, source in payload(stats):
        target = Path(rel)
        if rel.casefold() in destinations:
            sys.exit(f"duplicate Windows installation path: {rel}")
        destinations.add(rel.casefold())
        digest = sha256(source)
        size = source.stat().st_size
        total += size
        if digest not in blobs:
            blobs[digest] = source
            unique += size
        elif not filecmp.cmp(blobs[digest], source, shallow=False):
            sys.exit(f"content mismatch for shared source: {rel}")
        # Reuse only the Source. Inno writes independent files at every destination.
        parent = str(target.parent).replace("{", "{{")
        dest = "{app}" if parent == "." else "{app}\\" + parent
        name = target.name.replace("{", "{{")
        lines.append(f'Source: "{blobs[digest]}"; DestDir: "{dest}"; DestName: "{name}"; Flags: ignoreversion\n')
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("x", encoding="utf-8-sig", newline="\n") as handle:
        handle.writelines(lines)
    stats["installer_exclusions"] = {k: v for k, v in stats.items() if k.startswith("excluded_")}
    for key, value in marker.get("exclusions", {}).items():
        if key.startswith("excluded_") and key in stats:
            stats[key] += value
    stats.update(policy="gold", payload_files=len(lines), payload_bytes=total, unique_source_blobs=len(blobs),
                 deduplicated_files=len(lines) - len(blobs), unique_source_bytes=unique,
                 deduplicated_bytes=total - unique, files_manifest=str(path), files_manifest_sha256=sha256(path))
    return stats


def ensure_bom(path):
    data = path.read_bytes()
    if not data.startswith(b"\xef\xbb\xbf"):
        data.decode("utf-8")  # must already be UTF-8
        path.write_bytes(b"\xef\xbb\xbf" + data)  # Inno Setup reads BOM-less files as ANSI


def clean_environment():
    env = {key: os.environ[key] for key in ("SystemRoot", "SystemDrive", "WINDIR", "USERPROFILE", "USERNAME",
                                            "TEMP", "TMP", "APPDATA", "LOCALAPPDATA", "PROGRAMDATA",
                                            "COMPUTERNAME", "HOMEDRIVE", "HOMEPATH") if key in os.environ}
    env["PATH"] = os.pathsep.join([str(Path(os.environ["SystemRoot"]) / "System32"), os.environ["SystemRoot"]])
    return env


def smoke_test(app, target, software=False):
    smoke = target / ("software-launch-report.json" if software else "launch-report.json")
    command = [str(app / "OpenOffice.exe"), "--smoke-report", str(smoke), "--exit-after-ms", "12000"]
    if software:
        command.append("--disable-gpu")
    process = subprocess.Popen(command, cwd=target, env=clean_environment())
    try:
        time.sleep(6)
        loaded = powershell("(Get-Process -Id %d).Modules | Where-Object { $_.ModuleName -like 'msvcp140*' -or "
                            "$_.ModuleName -like 'vcruntime140*' } | ForEach-Object { $_.FileName }" % process.pid)
        exit_code = process.wait(timeout=180)
    finally:
        if process.poll() is None:
            process.kill()
            process.wait(timeout=10)
    launch = json.loads(smoke.read_text(encoding="utf-8")) if smoke.is_file() else {}
    paths = loaded.splitlines()
    local = bool(paths) and all(Path(p).resolve().parent == app.resolve() for p in paths)
    profile = (app / "openoffice-profile").is_dir()
    ok = (exit_code == 0 and launch.get("engine_connected") is True and launch.get("window_rendered") is True
          and local and profile and (not software or launch.get("disable_gpu_requested") is True))
    if (app / "openoffice_native_engine.dll").is_file():
        ok = (ok and launch.get("engine_lazy_loaded") is True and launch.get("cef_initialized") is False
              and launch.get("default_profile_created") is True)
    return {"exit_code": exit_code, "report": launch, "crt_modules_loaded": paths,
            "crt_loaded_from_app": local, "default_profile_created": profile, "ok": ok}


def verify_installed(app):
    mismatches, expected = [], set()
    for rel, source in payload({}):
        expected.add(rel)
        installed = app / rel
        if not installed.is_file() or installed.stat().st_size != source.stat().st_size or sha256(installed) != sha256(source):
            mismatches.append(rel)
    installed_files, links = set(), []
    for item in app.rglob("*"):
        rel = item.relative_to(app).as_posix()
        if item.is_file():
            installed_files.add(rel)
        if item.is_symlink() or item.is_junction() or (item.is_file() and item.stat().st_nlink > 1):
            links.append(rel)
    extra = sorted(installed_files - expected)
    expected_extra = ["unins000.dat", "unins000.exe"]
    return {"installed_files": len(installed_files), "sha256_verified": len(expected) - len(mismatches),
            "file_mismatches": mismatches[:20], "extra_files": extra, "expected_extra_files": expected_extra,
            "engine_licenses_installed": "ai-engine/llama.cpp-LICENSES.txt" in installed_files,
            "links": links[:20], "files_ok": not mismatches and not links and extra == expected_extra}


def user_path():
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, "Environment") as key:
            return winreg.QueryValueEx(key, "Path")
    except FileNotFoundError:
        return None


def test_installer(setup, report, cn_space=False):
    name = CHECK_NAME or setup.stem
    live = ROOT / "build/assistant-live" / ("phase4-cli" if report.get("cli") else "phase1-pack")
    target = live / name / "测试 安装" if cn_space else CHECK / name
    if target.exists():
        sys.exit(f"{target} exists; refusing to reuse a test folder")
    previous = registry(UNINSTALL_KEY)
    isolated = previous is not None and "cli" in report and report["cli"] and report.get("isolated_test_supported")
    test_key = UNINSTALL_KEY.replace(APP_ID, CHECK_ID) if isolated else UNINSTALL_KEY
    if registry(test_key) is not None:
        sys.exit("Open Office is already registered as installed for this user; not testing over it")
    target.mkdir(parents=True)
    app = target / ("Open Office" if cn_space else "app")
    log = target / "setup.log"
    started = time.time()
    original_path = user_path()
    install = subprocess.run([str(setup), "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/NOICONS",
                              *(["/OfficeInstallCheck=1"] if isolated else []), "/TASKS=", f"/DIR={app}", f"/LOG={log}"], timeout=1800)
    installed_after = round(time.time() - started)
    entry = registry(test_key)
    deadline = time.time() + 60
    while entry is None and time.time() < deadline and install.returncode == 0:
        time.sleep(1)
        entry = registry(test_key)
    test = {"folder": str(target), "install_exit_code": install.returncode, "ok": False,
            "install_seconds": installed_after, "test_key": test_key, "user_path_unchanged": user_path() == original_path,
            "uninstall_entry_seen_after_seconds": round(time.time() - started) if entry else None,
            "uninstall_entry_after_install": entry}
    report["install_test"] = test
    uninstaller = app / "unins000.exe"
    if not entry or Path(entry.get("Inno Setup: App Path", "")) != app or not uninstaller.is_file():
        test["error"] = "installation not registered at the requested path"
        return
    try:
        test.update(verify_installed(app))
        if not test["files_ok"]:
            return
        test["launch"] = smoke_test(app, target)
        if cn_space:
            test["software_launch"] = smoke_test(app, target, software=True)
    except (OSError, ValueError, subprocess.SubprocessError) as exc:
        test["error"] = str(exc)
        return
    finally:
        removal = subprocess.run([str(uninstaller), "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART",
                                  f"/LOG={target / 'uninstall.log'}"], timeout=600)
        deadline = time.time() + 300
        while time.time() < deadline and (registry(test_key) is not None or app.exists()):
            time.sleep(1)
        remaining = sorted(p.relative_to(app).as_posix() for p in app.rglob("*") if p.is_file())
        test["uninstall"] = {"exit_code": removal.returncode, "entry_removed": registry(test_key) is None,
                             "folder_removed": not app.exists(), "remaining_files": len(remaining),
                             "remaining_outside_profile": [p for p in remaining if not p.startswith("openoffice-profile/")][:20]}
    test["uninstall"]["user_path_restored"] = user_path() == original_path
    test["prior_install_unchanged"] = previous == registry(UNINSTALL_KEY)
    test["ok"] = (test["prior_install_unchanged"] and test["user_path_unchanged"] and test["uninstall"]["user_path_restored"] and install.returncode == 0 and test["launch"]["ok"] and (not cn_space or test["software_launch"]["ok"])
                  and removal.returncode == 0 and test["uninstall"]["entry_removed"] and test["uninstall"]["folder_removed"])


def retest(setup, cn_space):
    build_report = EVIDENCE / f"{setup.stem}.json"
    built = json.loads(build_report.read_text(encoding="utf-8"))
    if sha256(setup) != built["setup_sha256"]:
        sys.exit("the setup does not match its build record")
    number = 1
    while (EVIDENCE / f"{setup.stem}-retest-{number}.json").exists() or (CHECK / f"{setup.stem}-retest-{number}").exists():
        number += 1
    name = f"{setup.stem}-retest-{number}"
    report = {"kind": "open-office-installer-retest", "created_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
              "setup": str(setup), "setup_sha256": built["setup_sha256"], "build_record": str(build_report)}
    report.update(cli=built.get("cli"), isolated_test_supported=built.get("isolated_test_supported", False))
    global CHECK_NAME
    CHECK_NAME = name
    test_installer(setup, report, cn_space)
    add_test_summary(report)
    with open(EVIDENCE / f"{name}.json", "x", encoding="utf-8", newline="\n") as handle:
        json.dump(report, handle, ensure_ascii=False, indent=2)
        handle.write("\n")
    print(json.dumps({"retest": name, "test_ok": report["test_ok"]}, ensure_ascii=False))
    return 0 if report["test_ok"] else 1


def add_test_summary(report):
    install_test = report.get("install_test", {})
    report["test_ok"] = install_test.get("ok", False)
    report["install_match"] = install_test.get("files_ok", False)


def main():
    global SOURCE
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--test", action="store_true")
    parser.add_argument("--check-cn-space-path", action="store_true",
                        help="test in a Chinese path with spaces and repeat launch with --disable-gpu")
    parser.add_argument("--source", type=Path, help="runtime folder to package (default: %s)" % SOURCE)
    parser.add_argument("--same-day", type=int, metavar="N",
                        help="Nth build of the day (N >= 2): adds -N to the date so the day's earlier setup is kept")
    parser.add_argument("--retest", type=Path, metavar="SETUP_EXE",
                        help="test an already built setup again (checked against its build record) without compiling")
    args = parser.parse_args()
    if args.source:
        SOURCE = (args.source if args.source.is_absolute() else ROOT / args.source).resolve()
    if args.retest:
        return retest(args.retest.resolve(), args.check_cn_space_path)
    marker = json.loads((SOURCE / "openoffice-host-candidate.json").read_text(encoding="utf-8"))
    if sha256(SOURCE / "OpenOffice.exe") != marker["host"]["sha256"]:
        sys.exit("the source runtime host is not the recorded one")
    cli = SOURCE / "openoffice-cli.exe"
    if cli.exists() or "cli" in marker or SOURCE.name == "full-source-run-phase4-cli":
        if not cli.is_file() or sha256(cli) != marker.get("cli", {}).get("sha256"):
            sys.exit("CLI differs from candidate marker")
    plugin = SOURCE / "openoffice_native_engine.dll"
    plugin_record = marker.get("native_engine")
    plugin_signature = None
    if plugin_record or plugin.exists() or SOURCE.name in ("full-source-run-phase2-a2", "full-source-run-phase3-ux"):
        if not plugin_record or not plugin.is_file() or sha256(plugin) != plugin_record["sha256"]:
            sys.exit("native engine differs from candidate marker")
        plugin_signature = signature(plugin)
        # Local development binaries have no publisher certificate. Pin their exact build hash.
        if plugin_signature["status"] not in ("NotSigned", "Valid"):
            sys.exit(f"native engine signature check failed: {plugin_signature}")
    for folder, build in marker.get("ai_engine", {}).get("builds", {}).items():
        for name, expected in build.get("sha256", {}).items():
            if sha256(SOURCE / "ai-engine" / folder / name) != expected:
                sys.exit(f"engine file differs from candidate marker: {folder}/{name}")
    # Without its themes (and the filled Chinese strings) the presentation editor opens read-only.
    if not (SOURCE / "editors" / "sdkjs" / "slide" / "themes" / "themes.js").is_file():
        sys.exit("the source runtime has no presentation themes; run scripts/complete_runtime_extras.py on it first")
    compiler_signature = signature(ISCC)
    if compiler_signature["status"] != "Valid" or "Pyrsys B.V." not in compiler_signature["subject"]:
        sys.exit(f"ISCC.exe signature not valid: {compiler_signature}")
    crt = {}
    for name in CRT_FILES:
        path = CRT / name
        crt[name] = {"sha256": sha256(path), "version": file_version(path), "signature": signature(path)}
        if crt[name]["signature"]["status"] != "Valid":
            sys.exit(f"{path} signature not valid")

    date = datetime.date.today().strftime("%Y%m%d")
    if args.same_day is not None:
        if args.same_day < 2:
            sys.exit("--same-day starts at 2; the first build of a day has no number")
        date += f"-{args.same_day}"
    stem = f"OpenOffice-Setup-0.1.0-dev-{date}-win64"
    setup = DIST / f"{stem}.exe"
    report_path = EVIDENCE / f"{stem}.json"
    log_path = EVIDENCE / f"{stem}-iscc.log"
    manifest = MANIFESTS / f"{stem}.iss"
    for path in (setup, report_path, log_path, manifest, setup.with_name(setup.name + ".sha256.txt")):
        if path.exists():
            sys.exit(f"{path} exists; refusing to overwrite")
    for path in TEXT_FILES:
        ensure_bom(path)
    EVIDENCE.mkdir(parents=True, exist_ok=True)
    stats = write_manifest(manifest, marker)

    started = time.time()
    compile_result = subprocess.run([str(ISCC), f"/DSourceDir={SOURCE}", f"/DCrtDir={CRT}", f"/DOutputDir={DIST}",
                                     f"/DBuildDate={date}", f"/DFilesManifest={manifest}", str(SCRIPT)], capture_output=True)
    compile_seconds = round(time.time() - started, 2)
    log_path.write_bytes(compile_result.stdout + b"\n--- stderr ---\n" + compile_result.stderr)
    if compile_result.returncode != 0 or not setup.is_file():
        sys.exit(f"ISCC failed with {compile_result.returncode}; see {log_path}")

    report = {
        "kind": "open-office-installer", "isolated_test_supported": True,
        "created_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "setup": str(setup), "setup_bytes": setup.stat().st_size, "setup_sha256": sha256(setup),
        "setup_signed": False,
        "compile_seconds": compile_seconds,
        "compiler": {"path": str(ISCC), "version": file_version(ISCC), "signature": compiler_signature},
        "source_runtime": str(SOURCE),
        "source_host_candidate_marker_sha256": sha256(SOURCE / "openoffice-host-candidate.json"),
        "host_sha256": marker["host"]["sha256"], "cli": marker.get("cli"),
        "native_engine": plugin_record, "native_engine_signature": plugin_signature,
        **stats,
        "crt_dir": str(CRT), "crt_files": crt, "crt_destinations": ["{app}", "{app}\\converter"],
        "crt_license": "Visual Studio Distributable Code: files in VC\\Redist may be distributed unmodified with "
                       "the program (https://learn.microsoft.com/en-us/visualstudio/releases/2026/redistribution)",
        "script_sha256": {p.name: sha256(p) for p in TEXT_FILES},
        "engine_licenses_sha256": sha256(ENGINE_LICENSES) if (SOURCE / "ai-engine").is_dir() else None,
        "iscc_log": str(log_path),
        "tested_on_other_machine": False,
    }
    if args.test or args.check_cn_space_path:
        test_installer(setup, report, args.check_cn_space_path)
        add_test_summary(report)
    with open(report_path, "x", encoding="utf-8", newline="\n") as handle:
        json.dump(report, handle, ensure_ascii=False, indent=2)
        handle.write("\n")
    (setup.with_name(setup.name + ".sha256.txt")).write_text(f"{report['setup_sha256']}  {setup.name}\n",
                                                             encoding="ascii")
    summary = {"setup": str(setup), "bytes": report["setup_bytes"], "sha256": report["setup_sha256"],
               "compile_seconds": report["compile_seconds"], "test_ok": report.get("install_test", {}).get("ok")}
    print(json.dumps(summary, ensure_ascii=False))
    return 0 if report.get("install_test", {}).get("ok", True) else 1


if __name__ == "__main__":
    sys.exit(main())
