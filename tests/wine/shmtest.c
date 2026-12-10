// Wine 공유 메모리 검사: 리눅스 파일을 Z:\ 경로로 매핑해서 리눅스 프로세스와 블록을 주고받는다.
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
int wmain (int argc, wchar_t** argv)
{
    HANDLE f = CreateFileW (argv[1], GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) { printf ("open failed %lu\n", GetLastError()); return 2; }
    HANDLE m = CreateFileMappingW (f, NULL, PAGE_READWRITE, 0, 0, NULL);
    if (! m) { printf ("mapping failed %lu\n", GetLastError()); return 3; }
    volatile uint8_t* p = (volatile uint8_t*) MapViewOfFile (m, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    if (! p) { printf ("view failed %lu\n", GetLastError()); return 4; }
    volatile uint32_t* req = (volatile uint32_t*) (p + 64);
    volatile uint32_t* resp = (volatile uint32_t*) (p + 128);
    volatile float* data = (volatile float*) (p + 256);
    printf ("magic %08x\n", *(volatile uint32_t*) p); fflush (stdout);
    uint32_t last = *req;
    for (;;)
    {
        uint32_t r = __atomic_load_n (req, __ATOMIC_ACQUIRE);
        if (r == last) { YieldProcessor(); continue; }
        if (r == 0xffffffffu) break;
        for (int i = 0; i < 512; ++i) data[i] = data[i] * 2.0f;
        last = r;
        __atomic_store_n (resp, r, __ATOMIC_RELEASE);
    }
    printf ("done\n");
    return 0;
}
