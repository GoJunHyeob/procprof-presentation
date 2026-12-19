#!/usr/bin/env python3
"""Run reproducible final-demo cases and save the *actual* terminal output.

Usage: python3 tests/final_demo.py [capture-directory]
"""
import csv
import json
from pathlib import Path
import re
import signal
import subprocess
import sys
import time

root = Path(__file__).resolve().parents[1]
app = root / "procprof"
capture = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / "demo-capture"
capture.mkdir(parents=True, exist_ok=True)
results = {}

def save(name, command, stdout, stderr, code, check):
    transcript = f"$ {command}\n{stdout}"
    if stderr:
        transcript += f"[stderr]\n{stderr}"
    transcript += f"[exit code] {code}\n[검증] {check}\n"
    (capture / f"{name}.txt").write_text(transcript, encoding="utf-8")
    results[name] = {"command": command, "exit_code": code, "check": check, "transcript": transcript}
    print(f"{name}: {check}")

def csv_info(path):
    with path.open(newline="", encoding="utf-8") as stream:
        reader = csv.DictReader(stream)
        data = list(reader)
        header = reader.fieldnames
    expected = ["elapsed_ms", "pid", "cpu_percent", "rss_kib", "read_bytes", "write_bytes"]
    return data, header == expected

build = subprocess.run(["make", "-B"], cwd=root, text=True, capture_output=True)
save("01_build", "make -B", build.stdout, build.stderr, build.returncode,
     "컴파일 성공" if build.returncode == 0 else "컴파일 실패")
if build.returncode != 0:
    raise SystemExit(1)

normal_csv = capture / "normal.csv"
args = [str(app), "--interval-ms", "200", "--output", str(normal_csv), "--", "/bin/sleep", "2"]
normal = subprocess.run(args, text=True, capture_output=True, timeout=8)
data, header_ok = csv_info(normal_csv)
normal_ok = normal.returncode == 0 and header_ok and len(data) >= 2 and "Child exit status=0" in normal.stdout
save("02_normal", "./procprof --interval-ms 200 --output normal.csv -- /bin/sleep 2",
     normal.stdout + f"$ head -n 4 normal.csv\n" + "\n".join(normal_csv.read_text().splitlines()[:4]) + "\n",
     normal.stderr, normal.returncode, f"CSV 헤더 일치, 샘플 {len(data)}행, 자식 회수" if normal_ok else "검증 실패")

cmd_a = [str(app), "--interval-ms", "200", "--output", str(capture / "parallel-a.csv"), "--", "/bin/sleep", "2"]
cmd_b = [str(app), "--interval-ms", "200", "--output", str(capture / "parallel-b.csv"), "--", "/bin/sleep", "3"]
first = subprocess.Popen(cmd_a, text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
second = subprocess.Popen(cmd_b, text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
a_out, a_err = first.communicate(timeout=8)
b_out, b_err = second.communicate(timeout=8)
a_rows, a_header = csv_info(capture / "parallel-a.csv")
b_rows, b_header = csv_info(capture / "parallel-b.csv")
parallel_ok = first.returncode == second.returncode == 0 and a_header and b_header and len(a_rows) > 0 and len(b_rows) > 0
parallel_text = (a_out + b_out
                 + "$ head -n 2 parallel-a.csv\n" + "\n".join((capture / "parallel-a.csv").read_text().splitlines()[:2]) + "\n"
                 + "$ head -n 2 parallel-b.csv\n" + "\n".join((capture / "parallel-b.csv").read_text().splitlines()[:2]) + "\n")
save("03_parallel", "./procprof --interval-ms 200 --output parallel-a.csv -- /bin/sleep 2 &\n$ ./procprof --interval-ms 200 --output parallel-b.csv -- /bin/sleep 3 &\n$ wait", parallel_text,
     a_err + b_err, f"A={first.returncode}, B={second.returncode}",
     f"A {len(a_rows)}행, B {len(b_rows)}행, 파일 분리" if parallel_ok else "검증 실패")

bad = subprocess.run([str(app), "--pid", "abc", "--output", str(capture / "bad.csv")], text=True, capture_output=True)
missing = subprocess.run([str(app), "--pid", "99999999", "--output", str(capture / "missing.csv")], text=True, capture_output=True)
invalid_ok = bad.returncode != 0 and missing.returncode != 0 and not (capture / "bad.csv").exists() and not (capture / "missing.csv").exists()
save("04_invalid", "./procprof --pid abc --output bad.csv\n$ ./procprof --pid 99999999 --output missing.csv",
     bad.stdout + missing.stdout,
     bad.stderr + missing.stderr, f"abc={bad.returncode}, missing={missing.returncode}",
     "잘못된 입력 거부, 결과 파일 없음" if invalid_ok else "검증 실패")

interrupt_csv = capture / "interrupt.csv"
child = subprocess.Popen([str(app), "--interval-ms", "200", "--output", str(interrupt_csv), "--", "/bin/sleep", "60"],
                         text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
time.sleep(0.7)
child.send_signal(signal.SIGINT)
int_out, int_err = child.communicate(timeout=8)
int_data, int_header = csv_info(interrupt_csv)
match = re.search(r"Monitoring child pid=(\d+)", int_out)
reaped = bool(match) and not Path(f"/proc/{match.group(1)}").exists()
interrupt_ok = child.returncode == 130 and int_header and len(int_data) >= 1 and reaped
save("05_interrupt", "./procprof --interval-ms 200 --output interrupt.csv -- /bin/sleep 60  [Ctrl+C]",
     int_out + f"$ head -n 3 interrupt.csv\n" + "\n".join(interrupt_csv.read_text().splitlines()[:3]) + "\n",
     int_err, child.returncode,
     f"CSV {len(int_data)}행 보존, 자식 회수, 종료 코드 130" if interrupt_ok else "검증 실패")

tests = subprocess.run(["make", "test"], cwd=root, text=True, capture_output=True, timeout=40)
test_ok = tests.returncode == 0 and "TOTAL 10/10 PASS" in tests.stdout
save("06_tests", "make test", tests.stdout, tests.stderr, tests.returncode,
     "명세 TEST-001~010 전체 통과" if test_ok else "검증 실패")

all_ok = all((normal_ok, parallel_ok, invalid_ok, interrupt_ok, test_ok))
(capture / "results.json").write_text(json.dumps({"all_ok": all_ok, "results": results}, ensure_ascii=False, indent=2), encoding="utf-8")
print(f"FINAL DEMO: {'PASS' if all_ok else 'FAIL'}")
raise SystemExit(0 if all_ok else 1)
