# procprof · 시스템프로그래밍 텀프로젝트

Linux 프로세스 하나의 CPU, RSS 메모리, I/O 사용량을 주기적으로 측정해 CSV로 기록하는 C 프로그램과 발표 자료입니다.

## 빠른 실행

Ubuntu에서 GCC와 make가 설치된 상태로 (외부 라이브러리 없음):

```bash
make
./procprof --interval-ms 250 --output demo.csv -- /bin/sleep 2
head -n 5 demo.csv
```

이미 실행 중인 프로세스를 관찰하려면 `./procprof --pid PID --interval-ms 250 --output pid-demo.csv`를 사용합니다. 옵션과 기능, 테스트 명세는 `docs/고준협_spec.xlsx`에서 확인할 수 있습니다. Test 시트의 I열은 실제 결과, J열은 통과 여부이며 오른쪽으로 스크롤하면 볼 수 있습니다. 이 결과는 테스트 폴더를 제거하기 전 수행한 검증 기록입니다. 현재 저장소에는 자동 테스트 실행 파일이 없습니다.

## 발표 자료

- [최종 시연 발표자료](slides/고준협_procprof_최종시연_발표자료.pptx)
- [실제 터미널 캡처 6장](screenshots/)

발표자료의 터미널 화면은 Ubuntu에서 실제 실행한 장면을 캡처했습니다. PID나 측정 수치는 다시 실행하면 달라질 수 있습니다.

## 최종 제출 자료

- [사용자 시나리오](docs/고준협_user-scenario.md) · [요구사항 및 테스트 명세](docs/고준협_spec.xlsx)
- [최종 보고서 원본](docs/고준협_report.tex) · [보고서 PDF](docs/고준협_report.pdf)
- [발표자료](slides/고준협_procprof_최종시연_발표자료.pptx)

이 프로젝트는 DB와 접속 정보가 필요하지 않습니다. 보고서는 `cd docs && xelatex 고준협_report.tex`를 두 번 실행해 만들 수 있습니다. XeLaTeX, ko.TeX, TikZ와 한글 글꼴이 필요합니다.

## 시연 절차

저장소의 최상위 폴더에서 `make` 실행 후 아래 명령을 각각 실행합니다. 결과 파일 이름은 기존 파일을 덮어쓰므로 새로운 경로를 사용하세요.

```bash
# 정상 실행과 CSV 확인
./procprof --interval-ms 200 --output normal.csv -- /bin/sleep 2
head -n 4 normal.csv
# 별도 인스턴스 두 개를 동시에 실행하고 각각의 결과 확인
./procprof --interval-ms 200 --output concurrent-a.csv -- /bin/sleep 2 & a=$!
./procprof --interval-ms 200 --output concurrent-b.csv -- /bin/sleep 3 & b=$!
wait "$a"; wait "$b"
wc -l concurrent-a.csv concurrent-b.csv
# 잘못된 PID: 오류 출력과 비정상 종료 확인
./procprof --pid abc --output bad.csv
# 중단: 아래 명령을 실행하고 약 1초 후 Ctrl+C
./procprof --interval-ms 200 --output interrupt.csv -- /bin/sleep 60
head -n 4 interrupt.csv
```

각 인스턴스는 서로 다른 파일을 사용합니다. SIGINT 이후 완성된 CSV 행은 유지되며 직접 만든 자식은 종료·회수합니다. CSV 쓰기 실패 중 부분 행이 남을 수 있습니다. [시연 동영상 보기 또는 다운로드](https://drive.google.com/file/d/1YMf6_9_tbe2SCEReQeQZtDNWzedMGsfy/view?usp=drivesdk) (실제 터미널 녹화, 음성 없음).
