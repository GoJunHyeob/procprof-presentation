# procprof · 시스템프로그래밍 텀프로젝트

Linux 프로세스 하나의 CPU, RSS 메모리, I/O 사용량을 주기적으로 측정해 CSV로 기록하는 C 프로그램과 발표 자료입니다.

## 빠른 실행

Ubuntu에서 GCC, make, Python 3가 설치된 상태로:

```bash
cd procprof
make
./procprof --interval-ms 250 --output demo.csv -- /bin/sleep 2
head -n 5 demo.csv
make test
```

이미 실행 중인 프로세스를 관찰하려면 `./procprof --pid PID --interval-ms 250 --output pid-demo.csv`를 사용합니다. 옵션과 기능, 테스트 안내는 [`procprof/README.md`](procprof/README.md)를 참고하세요.

## 발표 자료

- [최종 시연 발표자료](고준협_procprof_최종시연_발표자료.pptx)
- [실제 터미널 캡처 6장](screenshots/)
- [슬라이드별 발표 대본](procprof/docs/시연_발표대본.md)
- [발표 당일 시연 실행 안내](procprof/docs/시연_실행안내.md)
- [예상 질문과 답변](procprof/docs/질의응답.md)

발표자료의 터미널 화면은 Ubuntu에서 실제 실행한 장면을 캡처했습니다. PID나 측정 수치는 다시 실행하면 달라질 수 있습니다.
