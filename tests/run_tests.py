#!/usr/bin/env python3
"""Run the ten design-spec cases. Results are observations, not invented values."""
import csv
import os
from pathlib import Path
import re
import signal
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "procprof"
PROBE_SRC = ROOT / "tests" / "probe.c"
results = []

def record(test_id, passed, detail):
    results.append((test_id, "PASS" if passed else "FAIL", detail))
    print(f"{test_id}: {results[-1][1]} — {detail}")

def run(*args, timeout=10):
    return subprocess.run([str(APP), *map(str, args)], text=True, capture_output=True, timeout=timeout)

def rows(path):
    with path.open(newline="") as f:
        return list(csv.DictReader(f))

with tempfile.TemporaryDirectory(prefix="procprof-tests-", dir=ROOT / "tests") as tmp:
    d = Path(tmp)
    probe = d / "probe"
    subprocess.run(["cc", "-std=c11", "-O0", str(PROBE_SRC), "-o", str(probe)], check=True)
    unit = d / "unit"
    subprocess.run(["cc", "-std=c11", "-D_POSIX_C_SOURCE=200809L", "-I", str(ROOT / "include"), str(ROOT / "tests/unit.c"), str(ROOT / "src/proc_parser.c"), "-o", str(unit)], check=True)

    p = run("--interval-ms", "100", "--output", d / "t1.csv", "--", "/bin/sleep", "1")
    record("TEST-001", p.returncode == 0 and "Child exit status=0" in p.stdout and len(rows(d / "t1.csv")) >= 1, "외부 명령 및 자식 회수")

    target = subprocess.Popen(["/bin/sleep", "2"])
    try:
        p = run("--pid", target.pid, "--interval-ms", "100", "--output", d / "t2.csv", timeout=5)
        row_count = len(rows(d / "t2.csv")) if (d / "t2.csv").exists() else -1
        record("TEST-002", p.returncode == 0 and "Exit: target ended" in p.stdout and row_count >= 1, f"기존 PID 종료 감지: rc={p.returncode}, rows={row_count}, exit={p.stdout.splitlines()[-1] if p.stdout else p.stderr.strip()}")
    finally:
        target.wait(timeout=5)

    p = run("--interval-ms", "50", "--output", d / "t3.csv", "--", probe, "cpu")
    cpu = [float(r["cpu_percent"]) for r in rows(d / "t3.csv")]
    unit_result = subprocess.run([str(unit)], capture_output=True)
    record("TEST-003", p.returncode == 0 and cpu and max(cpu) > 0 and min(cpu) >= 0 and unit_result.returncode == 0, f"CPU 구간값 관측: 최대 {max(cpu, default=0):.2f}%; 공식 24%/0초 경계 검증")

    p = run("--interval-ms", "100", "--output", d / "t4.csv", "--", probe, "memory")
    rss = [int(r["rss_kib"]) for r in rows(d / "t4.csv")]
    record("TEST-004", p.returncode == 0 and rss and max(rss) > 8 * 1024 and f"max_rss_kib={max(rss)}" in p.stdout, f"관측 최대 RSS {max(rss, default=0)} KiB")

    p = run("--interval-ms", "100", "--output", d / "t5.csv", "--", probe, "io", d / "payload")
    io_rows = rows(d / "t5.csv")
    write_counts = [int(r["write_bytes"]) for r in io_rows]
    summary_match = re.search(r"write_bytes=(\d+)", p.stdout)
    summary_write = int(summary_match.group(1)) if summary_match else -1
    delta = write_counts[-1] - write_counts[0] if write_counts else -1
    record("TEST-005", p.returncode == 0 and len(write_counts) >= 2 and delta > 0 and summary_write == delta and unit_result.returncode == 0, f"I/O 카운터 증가={delta}, 요약={summary_write}")

    p = run("--interval-ms", "100", "--output", d / "t6.csv", "--", "/bin/sleep", "1")
    header = (d / "t6.csv").read_text().splitlines()[0]
    fields = "elapsed_ms,pid,cpu_percent,rss_kib,read_bytes,write_bytes"
    record("TEST-006", p.returncode == 0 and header == fields and all(len(r) == 6 for r in rows(d / "t6.csv")), "CSV 헤더와 6개 필드")

    missing = 99999999
    p = run("--pid", missing, "--output", d / "t7.csv")
    record("TEST-007", p.returncode != 0 and "process not found" in p.stderr and not (d / "t7.csv").exists(), "없는 PID 거부")

    p = subprocess.Popen([str(APP), "--interval-ms", "100", "--output", str(d / "t8.csv"), "--", "/bin/sleep", "60"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    time.sleep(0.4)
    p.send_signal(signal.SIGINT)
    stdout, stderr = p.communicate(timeout=5)
    child_match = re.search(r"Monitoring child pid=(\d+)", stdout)
    reaped = bool(child_match) and not Path(f"/proc/{child_match.group(1)}").exists()
    record("TEST-008", p.returncode == 130 and "Exit: interrupted" in stdout and len(rows(d / "t8.csv")) >= 1 and reaped, "SIGINT 후 CSV 보존 및 자식 회수")

    p = run("--interval-ms", "100", "--output", d / "t9.csv", "--", "/bin/sleep", "1")
    child_match = re.search(r"Monitoring child pid=(\d+)", p.stdout)
    reaped = bool(child_match) and not Path(f"/proc/{child_match.group(1)}").exists()
    record("TEST-009", p.returncode == 0 and "Child rusage:" in p.stdout and "Child exit status=0" in p.stdout and reaped,
           f"자식 회수 및 rusage: rc={p.returncode}, reaped={reaped}, child_line={next((line for line in p.stdout.splitlines() if line.startswith('Child ')), '없음')}, stderr={p.stderr.strip()}")

    p = run("--output", d / "nonexistent" / "t10.csv", "--", "/bin/true")
    path_failure = p.returncode != 0 and "open CSV" in p.stderr
    full_failure = True
    if Path("/dev/full").exists():
        p = run("--output", "/dev/full", "--", "/bin/true")
        full_failure = p.returncode != 0 and "open CSV" in p.stderr
    record("TEST-010", path_failure and full_failure, "출력 경로 및 /dev/full 쓰기 실패")

print(f"TOTAL {sum(r[1] == 'PASS' for r in results)}/{len(results)} PASS")
raise SystemExit(0 if all(r[1] == "PASS" for r in results) else 1)
