# Wine 공유 메모리 검사

브리지가 Wine 안의 Windows 호스트와 오디오를 주고받는 방식(리눅스 파일을 `Z:\` 경로로 매핑)이
실제로 같은 메모리를 보는지, 왕복이 얼마나 걸리는지 JUCE 없이 확인하는 작은 검사.

```
x86_64-w64-mingw32-gcc -O2 -municode -o shmtest.exe shmtest.c
python3 shm_roundtrip.py
```

블록 2000개(512 샘플)를 주고받고 데이터를 확인한다. 2코어 클라우드 VM, Wine 9.0에서 결과:
중간값 약 1µs, 99%가 약 50µs 안에 돌아옴.
`/run/user/<uid>` 폴더가 없으면 Ubuntu의 Wine 9.0이 시작하자마자 죽으니 먼저 만들어 둔다.
