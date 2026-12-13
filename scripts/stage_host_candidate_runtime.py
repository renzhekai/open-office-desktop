#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Assemble a gold candidate with a tested host and optional shared llama.cpp server.

Copies the WASM candidate runtime build/full-source-run-wasm-candidate (the default entry when this
script was written) without user state, the stage inventory or foreign offline help.
Stages the matched OpenOffice.exe and openoffice_native_engine.dll from build/full-source-host/bin
from a passing build_full_source_host.cmd run. The copy is made in a sibling staging directory,
verified file by file, then renamed. Nothing in the source runtime is modified; an existing target is
never overwritten. The marker openoffice-host-candidate.json records the replaced host and the build
and test logs it came from.

With --ai-engine <llama.cpp folder> the built-in AI engine is added as ai-engine/vulkan and
ai-engine/cpu (from the release folders win-vulkan-x64 and win-cpu-x64), each file checked again
after copying and recorded in the marker.

Usage:
    python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-host-saveas --build-label new-saveas-2
    python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai \
        --build-label builtin-ai-1 --ai-engine dependencies/llama.cpp-b12202
"""

import argparse
import datetime
import hashlib
import json
import os
import re
import shutil
import sys
import uuid
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))  # python -I
from gold_runtime import gold_files, STAGE_MANIFEST

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "build" / "full-source-run-wasm-candidate"
HOST = ROOT / "build" / "full-source-host" / "bin" / "OpenOffice.exe"
CLI = HOST.with_name("openoffice-cli.exe")
PDF_TOOLS = HOST.with_name("openoffice_pdf_tools.dll")
PLUGIN = HOST.with_name("openoffice_native_engine.dll")
HOST_EVIDENCE = ROOT / "build" / "full-source" / "host-evidence"
TEST_RESULTS = [ROOT / "build" / "full-source-host" / name
                for name in ("engine-contract-results.txt", "native-ui-results.txt", "assistant-results.txt", "cli-results.txt")]
EVIDENCE = ROOT / "evidence" / "host-candidate"
SKIP_TOP_LEVEL = {"openoffice-profile", STAGE_MANIFEST}
MARKER = "openoffice-host-candidate.json"


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def stage_engine(source, target):
    cpu = source / "win-cpu-x64"
    vk = source / "win-vulkan-x64"
    # b12202 的 PE 导入表、动态后端及许可证。绝不按构建机的指令集裁切。
    shared = {"llama-server.exe", "llama-server-impl.dll", "llama.dll", "llama-common.dll",
              "mtmd.dll", "ggml.dll", "ggml-base.dll", "libomp.dll", "LICENSE-LLVM-OpenMP",
              "ggml-cpu-x64.dll", "ggml-cpu-sse42.dll"}
    for folder in (cpu, vk):
        shared.update(p.name for p in folder.glob("ggml-cpu-*.dll"))
    for name in sorted(shared):
        if sha256(cpu / name) != sha256(vk / name):
            sys.exit(f"engine builds cannot share {name}: different contents")
    record = {"source": str(source), "layout": "shared-cpu", "builds": {}}
    for folder, origin, names in (("cpu", cpu, shared), ("vulkan", vk, {"llama-server.exe", "ggml-vulkan.dll"})):
        dest = target / folder
        dest.mkdir(parents=True)
        hashes = {}
        for name in sorted(names):
            shutil.copy2(origin / name, dest / name)
            hashes[name] = sha256(dest / name)
            if hashes[name] != sha256(origin / name):
                sys.exit(f"engine copy verification failed: {dest / name}")
        record["builds"][folder] = {"from": origin.name, "files": len(names),
                                    "llama_server_sha256": hashes["llama-server.exe"], "sha256": hashes}
    return record


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--target", type=Path, required=True)
    parser.add_argument("--build-label", required=True)
    parser.add_argument("--ai-engine", type=Path, help="llama.cpp release folder with win-vulkan-x64 and win-cpu-x64")
    args = parser.parse_args()
    engine_source = None
    if args.ai_engine:
        engine_source = args.ai_engine if args.ai_engine.is_absolute() else ROOT / args.ai_engine
        for build in ("win-vulkan-x64", "win-cpu-x64"):
            if not (engine_source / build / "llama-server.exe").is_file():
                sys.exit(f"{engine_source / build} has no llama-server.exe")
    if not re.fullmatch(r"[a-z0-9-]+", args.build_label):
        parser.error("build label must contain lowercase alphanumeric/hyphen")
    target = args.target if args.target.is_absolute() else ROOT / args.target
    if target.exists():
        sys.exit(f"{target} exists; refusing to overwrite")
    if (SOURCE / MARKER).exists():
        sys.exit("the source runtime already is a host candidate; stage from the default entry only")
    report_path = EVIDENCE / f"candidate-runtime-{target.name}.json"
    if report_path.exists():
        sys.exit(f"{report_path} exists")

    logs = HOST_EVIDENCE / args.build_label
    ctest_log = logs / "ctest.log"
    if not ctest_log.is_file() or "100% tests passed" not in ctest_log.read_text(encoding="utf-8", errors="replace"):
        sys.exit(f"{ctest_log} does not record a passing CTest run")
    build_log = logs / "build.log"
    recorded = {Path(row["Path"]).name: row["Hash"].lower()
                for row in json.loads((logs / "host-files.json").read_text(encoding="utf-8-sig"))}
    for binary in (HOST, PLUGIN, CLI, PDF_TOOLS):
        if not binary.is_file() or sha256(binary) != recorded.get(binary.name):
            sys.exit(f"{binary.name} does not match the tested build")
    for results in TEST_RESULTS:
        if not results.is_file() or ", 0 failed," not in results.read_text(encoding="utf-8", errors="replace"):
            sys.exit(f"{results} does not record a passing suite")

    staging = target.parent / f".{target.name}.staging-{uuid.uuid4().hex}"
    staging.mkdir(parents=True)
    copied = 0
    exclusions = {}
    for rel, path in gold_files(SOURCE, exclusions):
        (staging / rel).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, staging / rel)
        copied += 1

    destination = staging / "OpenOffice.exe"
    previous = sha256(destination)
    shutil.copy2(HOST, destination)
    host_sha = sha256(destination)
    if host_sha != sha256(HOST):
        sys.exit(f"copy verification failed; staging kept at {staging}")
    if host_sha == previous:
        sys.exit(f"the built host equals the source runtime host; staging kept at {staging}")

    verified = mismatches = 0
    for dirpath, _, filenames in os.walk(staging):
        for name in filenames:
            rel = (Path(dirpath) / name).relative_to(staging).as_posix()
            if rel == "OpenOffice.exe":
                continue
            if sha256(Path(dirpath) / name) != sha256(SOURCE / rel):
                mismatches += 1
            verified += 1
    if mismatches or verified + 1 != copied:
        sys.exit(f"verification failed: {mismatches} mismatches, {verified} verified, {copied} copied; "
                 f"staging kept at {staging}")

    from build_installer import CRT, CRT_FILES, CRT_DESTINATIONS
    extra = [(PLUGIN, PLUGIN.name), (CLI, CLI.name), (PDF_TOOLS, PDF_TOOLS.name)] + [(CRT / name, (Path(folder) / name).as_posix())
                                      for folder in CRT_DESTINATIONS for name in CRT_FILES]
    for binary, rel in extra:
        target_file = staging / rel
        if target_file.exists():
            sys.exit(f"unexpected runtime collision: {rel}")
        shutil.copy2(binary, target_file)
        if sha256(target_file) != (recorded[binary.name] if binary in (PLUGIN, CLI, PDF_TOOLS) else sha256(binary)):
            sys.exit(f"copy verification failed: {rel}")
        copied += 1
    if host_sha != recorded[HOST.name]:
        sys.exit("host changed during staging")
    engine_record = stage_engine(engine_source, staging / "ai-engine") if engine_source else None

    marker = {
        "kind": "open-office-host-candidate-runtime",
        "created_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "source_runtime": str(SOURCE),
        "source_wasm_candidate_marker_sha256": sha256(SOURCE / "openoffice-wasm-candidate.json"),
        "policy": "gold", "exclusions": exclusions,
        "note": "WASM marker preserved. Stage inventory, user profile and selected help languages omitted.",
        "skipped_top_level": sorted(SKIP_TOP_LEVEL),
        "files_copied": copied, "files_verified_identical": verified,
        "cli": {"path": CLI.name, "sha256": recorded[CLI.name], "bytes": CLI.stat().st_size, "build_label": args.build_label},
        "native_engine": {"path": PLUGIN.name, "sha256": recorded[PLUGIN.name], "bytes": PLUGIN.stat().st_size,
                          "build_label": args.build_label, "built_from": str(PLUGIN)},
        "host": {"path": "OpenOffice.exe", "previous_sha256": previous, "sha256": host_sha,
                 "bytes": destination.stat().st_size, "built_from": str(HOST),
                 "build_label": args.build_label,
                 "build_log_sha256": sha256(build_log), "ctest_log_sha256": sha256(ctest_log),
                 "test_results_sha256": {p.name: sha256(p) for p in TEST_RESULTS}},
        "gui_regression_verified": False,
    }
    if engine_record:
        marker["ai_engine"] = engine_record
        marker["note"] += "; ai-engine/ holds the built-in AI engine (llama.cpp), added after the copy check"
    (staging / MARKER).write_text(json.dumps(marker, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    staging.rename(target)
    EVIDENCE.mkdir(parents=True, exist_ok=True)
    report = dict(marker, target=str(target), marker_sha256=sha256(target / MARKER))
    with open(report_path, "x", encoding="utf-8", newline="\n") as handle:
        json.dump(report, handle, ensure_ascii=False, indent=2)
        handle.write("\n")
    print(json.dumps({"target": str(target), "copied": copied, "verified_identical": verified,
                      "host_sha256": host_sha, "report": str(report_path)}, ensure_ascii=False))


if __name__ == "__main__":
    main()
