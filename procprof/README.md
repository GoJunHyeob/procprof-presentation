# procprof

Linux 프로세스 하나의 CPU, RSS 메모리, 디스크 I/O 카운터를 주기적으로 읽어 CSV로 저장하는 C 프로그램입니다. 성능을 자동으로 최적화하지는 않으며, 최적화 전후를 비교할 자료를 제공합니다.

## 빌드와 실행

Ubuntu에서 GCC, make, Python 3(테스트용)이 필요합니다.

```bash
make
./procprof --interval-ms 500 --output result.csv -- /bin/sleep 5
./procprof --pid 1234 --interval-ms 500 --output pid-result.csv
make test
python3 tests/final_demo.py
```

옵션 `--interval-ms`는 1~60000의 정수이며 기본값은 500입니다. `--output`은 필수입니다. 외부 명령 모드에서는 `--` 뒤에 실행 파일과 인자를 넣습니다. PID 모드에서는 `--pid`를 넣고 `--`는 넣지 않습니다.

CSV 열은 `elapsed_ms,pid,cpu_percent,rss_kib,read_bytes,write_bytes`입니다. 첫 샘플은 비교 대상이 없어 CPU 0.00%로 기록합니다. 마지막 두 열은 `/proc/PID/io`의 프로세스 시작 이후 누적 카운터이며, 종료 요약의 I/O는 프로파일링 중 관측한 증가량입니다. RSS와 CPU 최대값은 측정 시점에서 관측된 최대값입니다.

## 코드와 학습 자료

- `src/main.c`: 옵션, 자식 실행·회수, 측정 루프, SIGINT 종료
- `src/proc_parser.c`: `/proc` 파싱, CPU·RSS·I/O 계산
- `src/output.c`: CSV 생성·기록과 최종 요약
- `include/procprof.h`: 공통 구조체와 함수 선언
- `tests/run_tests.py`, `tests/probe.c`: 명세 TEST-001~TEST-010 검증
- `tests/final_demo.py`: 최종 시연을 자동 재현하고 실제 로그·CSV를 `demo-capture/`에 저장
- `docs/설계_검증.md`: 설계 수정, ID 추적, 실행 결과
- `docs/기초학습.md`: 운영체제·시스템 호출·측정 지표 기초
- `docs/코드해설.md`: 파일·함수·두 실행 모드 설명
- `docs/시연_발표대본.md`: 20장 발표 대본과 시연 절차
- `docs/질의응답.md`: 예상 질문 50개

## 종료와 오류

Ctrl+C는 프로파일러의 종료 플래그를 세웁니다. 외부 명령 모드에서 아직 살아 있는 직접 자식에게 SIGTERM을 보내고, 1초 후에도 종료하지 않으면 SIGKILL을 보내 회수합니다. PID 모드에서는 대상에 시그널을 보내지 않습니다. `/proc/PID/io`를 읽을 수 없으면 잘못된 0으로 채우지 않고 오류로 종료합니다. 이미 완성되어 기록된 CSV 행은 남습니다.

`/proc`는 실행 중인 프로세스 정보를 그때그때 생성합니다. 아주 짧은 명령은 첫 샘플 전에 끝나서 헤더만 남을 수 있습니다. 읽기 권한과 저장 장치 종류에 따라 I/O 카운터 관측값은 달라집니다. 특히 tmpfs에 쓴 데이터는 `write_bytes`가 0일 수 있습니다.
