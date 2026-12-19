# 사용자 시나리오 — 프로세스 자원 사용량 프로파일링 도구

| 항목 | 내용 |
|---|---|
| 팀명 | 고준협 |
| 팀원 (이름/학번) | 고준협 / [2020151003] |
| 제출일 | 2026년 11월 30일 |
| 문서 버전 | v1 |

## 1. 프로젝트 개요

Linux에서 지정한 외부 명령 또는 이미 실행 중인 PID를 대상으로 CPU 사용률, 실제 물리 메모리 점유량(RSS), I/O 바이트 변화를 일정 간격으로 측정하고 CSV로 기록하는 C 기반 프로세스 프로파일링 도구이다. 외부 명령 실행 모드에서는 `fork()`와 `execvp()`로 대상 프로세스를 만들고 부모 프로세스가 `/proc/[PID]/stat`, `/proc/[PID]/io`를 읽어 모니터링한다. PID 모니터링 모드에서는 새로운 자식 프로세스를 만들지 않고 대상 PID의 `/proc` 정보를 확인한다.

CPU 사용률은 두 샘플 사이의 프로세스 CPU 시간 증가량을 실제 경과 시간으로 나눈 값으로 계산한다. `/proc/[PID]/stat`의 `utime`과 `stime`은 clock tick 단위이므로 `sysconf(_SC_CLK_TCK)`로 초 단위로 변환한다. 단일 코어 기준 백분율은 `ΔCPU초 / Δ경과초 × 100`이며, 멀티코어에서 프로세스가 여러 코어를 동시에 사용하면 100%를 초과할 수 있다. RSS는 `/proc/[PID]/stat`의 `rss` 페이지 수를 `sysconf(_SC_PAGESIZE)`로 KiB로 변환한다. I/O는 `/proc/[PID]/io`의 `read_bytes`, `write_bytes` 누적 카운터를 읽어 CSV에는 누적값을, 요약에는 샘플 간 증가량의 합을 사용한다. `rchar`, `wchar`는 논리적 read/write 호출량이므로 블록 장치 I/O인 `read_bytes`, `write_bytes`와 구분한다.

`stat`의 `comm` 필드는 공백이나 괄호를 포함할 수 있으므로 첫 번째 `(`와 마지막 `)`를 기준으로 명령명 구간을 건너뛴 뒤 뒤쪽 필드를 위치로 파싱한다. 시그널 핸들러는 `volatile sig_atomic_t` 종료 플래그만 변경하고, 파일 닫기·메모리 해제·자식 회수는 주 제어 흐름에서 수행한다. 부분 읽기·쓰기와 `EINTR`는 재시도하거나 오류를 기록하고, EOF와 `/proc` 접근 실패는 대상 종료 또는 권한 문제로 구분하여 처리한다.

## 2. 사용자

| 사용자 | 설명 |
|---|---|
| 시스템프로그래밍 수강생 | 명령 또는 PID를 지정하여 프로세스 자원 변화를 관찰하고 CSV 및 최종 요약으로 결과를 분석한다. |

## 3. 시나리오

### SC-01. 외부 명령 실행 및 자원 사용량 프로파일링

- **사용자**: 시스템프로그래밍 수강생
- **상황**: `/bin/sleep 5`처럼 직접 실행할 수 있는 외부 명령의 자원 사용량을 측정한다.
- **목표**: 자식 프로세스의 실행 중 샘플과 종료 요약을 저장한다.

**진행 흐름**

1. 사용자가 `--interval-ms`, `--output`, `--` 뒤의 명령과 인자를 입력한다.
2. 프로파일러는 `fork()`를 호출한다. 자식은 `execvp()`로 명령을 실행하고, 부모는 자식 PID를 기준으로 `/proc/PID/stat`와 `/proc/PID/io`를 읽는다.
3. 부모는 `clock_gettime(CLOCK_MONOTONIC, ...)`으로 간격을 계산하고 CPU·RSS·I/O 샘플을 CSV에 기록한다.
4. 대상이 종료되면 부모는 `wait4()`로 자식을 회수하고 `struct rusage`의 종료 통계를 확인한 뒤 최대 CPU 관측값, 최대 RSS, 누적 I/O를 출력한다.

**실행 예시**

```bash
./procprof --interval-ms 500 --output result.csv -- /bin/sleep 5
```

예상 출력 예시(설계 단계):

```text
Monitoring child pid=18420
Summary: samples=10, max_cpu_percent=0.4, max_rss_kib=1320, read_bytes=0, write_bytes=0
Child exit status=0
```

**결과**: `result.csv`에 `elapsed_ms,pid,cpu_percent,rss_kib,read_bytes,write_bytes` 헤더와 샘플이 저장되고, 프로세스 종료 뒤 자식 회수 및 요약 출력이 이루어진다. 출력 파일 디스크립터와 동적 메모리는 정상 경로에서 정리한다.

### SC-02. 실행 중인 프로세스의 PID 지정 모니터링

- **사용자**: 시스템프로그래밍 수강생
- **상황**: 다른 셸에서 실행 중인 프로세스의 PID를 알고 있다.
- **목표**: 새 자식을 생성하지 않고 대상 프로세스의 `/proc` 자원 변화를 기록한다.

**진행 흐름**

1. 사용자가 `--pid`와 출력 파일 및 측정 간격을 입력한다.
2. 프로파일러는 PID가 양의 정수인지 확인하고 `/proc/PID/stat` 접근으로 존재 여부를 점검한다.
3. `read_process_stat()`과 `read_process_io()`가 샘플을 수집하고 `calculate_cpu_usage()`가 직전 샘플과 비교해 CPU 사용률을 계산한다.
4. 대상 PID가 사라지면 `/proc` 읽기 결과를 종료로 판단하고 마지막으로 완성된 샘플까지 저장한 뒤 요약을 출력한다. 이 모드에서는 `wait4()`를 호출하지 않는다.

**실행 예시**

```bash
sleep 8 & target_pid=$!
./procprof --pid "$target_pid" --interval-ms 500 --output pid-result.csv
```

예상 출력 예시(설계 단계):

```text
Monitoring pid=18431
Target process ended; finalizing samples.
Summary: samples=16, max_cpu_percent=0.2, max_rss_kib=1284, read_bytes=0, write_bytes=0
```

**결과**: `pid-result.csv`에 누적 `read_bytes`, `write_bytes`와 샘플별 CPU·RSS가 저장된다. 대상이 종료된 뒤에도 프로파일러가 자신이 만든 파일·메모리만 정리하며, 일반 PID에 대해 자식 회수를 시도하지 않는다.

### SC-03. 모니터링 중 Ctrl+C 또는 예외 발생

- **사용자**: 시스템프로그래밍 수강생
- **상황**: 장시간 모니터링 중 Ctrl+C를 입력하거나 잘못된 PID·파일 경로·권한 오류가 발생한다.
- **기대 동작**: 완료된 측정 데이터를 보존하고 안전하게 종료 상태를 알린다.

**진행 흐름**

1. 시작 시 `sigaction()`으로 `SIGINT` 처리기를 등록한다. 처리기는 `g_stop_requested = 1`만 설정한다.
2. 주기 측정 루프는 `nanosleep()` 또는 관련 시스템 호출이 `EINTR`로 끊겨도 종료 플래그를 확인하고 새로운 샘플 수집을 중단한다.
3. 외부 명령 실행 모드이면 부모가 자식의 상태를 확인하고 필요할 때 `kill()`로 종료 신호를 보낸 뒤 `wait4()`로 회수한다. PID 모드에서는 대상 프로세스를 종료하지 않는다.
4. CSV를 `fsync()`까지 강제하지는 않지만 마지막 정상 `write()`가 완료된 범위까지 보존하고 `close()`한다. 파일 디스크립터, 동적 메모리, 자식 상태를 정리한 뒤 종료 사유를 출력한다.

**실행 예시**

```bash
./procprof --interval-ms 500 --output interrupt.csv -- /bin/sleep 60
# 사용자가 실행 중 Ctrl+C 입력
```

예상 출력 예시(설계 단계):

```text
SIGINT received; stopping new samples.
Child terminated and reaped.
Summary: samples=4, max_cpu_percent=0.5, max_rss_kib=1320, read_bytes=0, write_bytes=0
Exit: interrupted (partial CSV retained)
```

잘못된 PID는 `invalid PID` 또는 `process not found`를 출력하고 측정을 시작하지 않는다. `/proc/PID/io` 권한이 없으면 해당 I/O 필드를 사용할 수 없음을 명시하고 CPU·RSS 측정은 계속하거나, 초기 필수 샘플을 확보하지 못하면 오류로 종료한다. 결과 파일 생성·쓰기 실패는 오류 원인을 `strerror(errno)`로 출력하고 열린 자원을 정리한다.

**결과**: 중단 전에 완료된 CSV 레코드는 유지되고, 외부 명령 모드의 자식은 고아 프로세스로 남지 않는다. 시그널 핸들러에서 안전하지 않은 출력이나 메모리 해제를 수행하지 않는다.

## 4. 시스템 구조

### 4.1 프로세스·스레드 구성

외부 명령 실행 모드:

```text
[사용자]
    |
    v
[프로파일러 부모 프로세스]
    |-- fork() --> [자식 프로세스]
    |                  |-- execvp()
    |                  |-- 외부 명령 실행
    |-- /proc/PID/stat, /proc/PID/io 읽기
    |-- CPU·RSS·I/O 계산 및 CSV write()
    |-- wait4() 자식 회수
    |-- 최종 요약 출력 및 cleanup
```

PID 모니터링 모드는 프로파일러 단일 프로세스가 대상 PID의 `/proc` 파일을 읽으며, 새로운 자식이나 스레드를 생성하지 않는다. 구현 범위를 단순하게 유지하기 위해 측정 루프는 단일 스레드로 구성한다.

| 프로세스/스레드 | 역할 | 생성·종료 방식 |
|---|---|---|
| 프로파일러 부모/단일 메인 스레드 | 인자 처리, 샘플 수집, 계산, CSV 기록, 시그널 플래그 확인, 요약 및 정리 | 프로그램 시작 후 실행, 정상·오류·SIGINT 경로에서 정리 후 종료 |
| 외부 명령 자식 프로세스 | `execvp()`로 지정된 명령 실행 | `fork()`로 생성, 명령 종료 또는 중단 후 부모가 `wait4()`로 회수 |
| 일반 PID 대상 | 이미 실행 중인 외부 프로세스 | 프로파일러가 생성·종료하지 않으며 `/proc` 소멸을 감지 |

주요 자료 구조는 `MonitorConfig`(모드, PID, 간격, 출력 경로, 명령 인자), `ProcessSample`(경과 시간, PID, CPU tick, RSS KiB, I/O 누적값), `MonitorSummary`(샘플 수, 관측 최대값, I/O 증가량 합계)이다. `StatInfo`와 `IoInfo`는 `/proc` 원시 값을 파싱한 임시 구조체이다.

### 4.2 IPC·동기화 방식

| 사용 위치 | 방식 | 사용 이유 |
|---|---|---|
| 부모와 외부 명령 자식 | `fork()` 후 자식의 `execvp()`, 부모의 `wait4()` | 외부 명령을 실행하고 종료 상태·자원 통계를 회수하기 위해 사용 |
| 모니터링 중 Ctrl+C | `sigaction(SIGINT, ...)`와 `volatile sig_atomic_t` 종료 플래그 | 비동기 시그널 처리기에서는 플래그만 바꾸고 실제 정리는 주 루프에서 수행 |
| CSV 파일 기록 | 부모 프로세스의 단독 `open()`·`write()` | 단일 스레드와 단일 작성자 구조이므로 공유 메모리·mutex·pipe가 필요하지 않음 |
| PID 모드 | IPC 없음, `/proc` 조회 | 생성하지 않은 대상에 대해 직접 상태를 관찰하는 모드이므로 `wait4()`를 사용하지 않음 |

### 4.3 데이터 저장 형식

| 파일/데이터 | 형식 (텍스트/바이너리) | 구조 |
|---|---|---|
| 측정 결과 CSV | 텍스트 | `elapsed_ms`(경과 ms), `pid`, `cpu_percent`(구간 %), `rss_kib`(RSS KiB), `read_bytes`·`write_bytes`(누적 바이트) |
| 프로세스 상태 | `/proc` 텍스트 | `/proc/PID/stat`의 utime/stime/rss, `/proc/PID/io`의 read_bytes/write_bytes를 파싱 |
| 메모리 내 요약 | C 구조체 | 최대 CPU 관측값, 최대 RSS 관측값, 샘플 수, 이전-현재 I/O 차이의 누적 |

CSV는 첫 줄에 헤더를 기록하며, 필드에 쉼표나 개행이 들어가지 않는 숫자 중심 형식이다. `read_bytes`와 `write_bytes`는 누적값이고, 요약의 누적 I/O는 각 샘플 간 증가량의 합이다. 관측 간격 사이의 순간적인 최대값을 놓칠 수 있으므로 “관측된 최대값”으로 표현한다.

## 5. 역할 분담

| 팀원 | 담당 |
|---|---|
| 고준협 / [2020151003] | 전체 설계·구현·테스트. REQ-001~REQ-009, FEAT-001~FEAT-012, FUNC-001~FUNC-015, TEST-001~TEST-010의 분석과 구현을 담당한다. |

## 6. 기타 메모

- 본 문서는 1차 설계 문서이며, 테스트 시트의 실제 결과와 통과 여부는 구현 및 실행 후 기입한다.
- `wait4()`와 `getrusage()`는 프로파일러가 직접 생성한 외부 명령 자식에만 사용한다. 일반 PID 모니터링에서는 `/proc` 종료 감지만 사용한다.
- `read_bytes`·`write_bytes` 접근이 권한 부족으로 실패하면 오류 상태를 구분해 사용자에게 알린다. `/proc`의 필드가 부분적으로 읽히거나 형식이 잘못되면 해당 샘플을 폐기하고 오류를 기록한다.
- PID 재사용으로 인한 오추적을 줄이기 위해 시작 시점의 `/proc/PID/stat` starttime을 저장하고, 이후 샘플에서 동일한 starttime인지 확인한다. 불일치하면 기존 대상이 종료되고 PID가 재사용된 것으로 보고 모니터링을 종료한다.

