#!/bin/bash
# sfizz(BSD-2)와 sfizz가 쓰는 라이브러리 중 실제로 컴파일되는 파일만 third_party/sfizz로 복사한다.
#
#   tools/vendor_sfizz.sh <sfizz 소스 폴더> <CPM 캐시 폴더>
#
# sfizz 소스: git clone --recurse-submodules https://github.com/sfztools/sfizz.git (검증: 93a3498)
# CPM 캐시:   sfizz를 한 번 cmake로 구성할 때 -DCPM_SOURCE_CACHE=<폴더>로 받아 둔 곳 (abseil·pugixml·dr_libs·libaiff)
# simde는 OB-Xf가 이미 가진 같은 버전(0.8.2)을 쓰고, WavPack은 쓰지 않는다 (pocketdaw/wavpack.h 대신 넣음).
set -euo pipefail
SFIZZ=$(cd "$1" && pwd); CPM=$(cd "$2" && pwd)
ROOT=$(cd "$(dirname "$0")/.." && pwd)
DST=$ROOT/third_party/sfizz
rm -rf "$DST/src" "$DST/external" "$DST/libs"
mkdir -p "$DST"/{src,external,libs}

copy_tree () { # <원본> <대상> : 소스·헤더·라이선스만
    (cd "$1" && find . -type f \( -name '*.h' -o -name '*.hpp' -o -name '*.hxx' -o -name '*.inc' -o -name '*.tcc' -o -name '*.ipp' -o -name '*.cpp' -o -name '*.c' -o -name '*.cc' \
        -o -iname 'LICENSE*' -o -iname 'COPYING*' \) -not -path '*/test*' -not -path '*/doc*' -not -path '*/example*' -not -path '*/benchmark*' -print0 \
        | xargs -0 -I{} install -D -m 644 {} "$2/{}")
}

copy_tree "$SFIZZ/src" "$DST/src"
cp "$SFIZZ/LICENSE" "$DST/LICENSE"
# tunings(Surge tuning-library)는 Dexed가 가진 새 헤더 전용 판을 같이 쓴다 (같은 이름공간이 두 벌 링크되지 않게)
for d in atomic_queue cephes cpuid hiir jsl kiss_fft spline st_audiofile threadpool; do
    copy_tree "$SFIZZ/external/$d" "$DST/external/$d"
done
# jsl은 확장자 없는 헤더(allocator, memory)를 쓴다
mkdir -p "$DST/external/jsl/include/jsl"
cp "$SFIZZ"/external/jsl/include/jsl/allocator "$SFIZZ"/external/jsl/include/jsl/memory "$DST/external/jsl/include/jsl/"
# cpuid의 플랫폼별 소스 가운데 sfizz가 컴파일하는 두 파일만 남긴다
find "$DST/external/cpuid" -name '*.cpp' ! -name cpuinfo.cpp ! -name version.cpp -delete
rm -rf "$DST/external/st_audiofile/thirdparty/libaiff" "$DST/external/st_audiofile/thirdparty/dr_libs" 2>/dev/null || true
# 다른 플랫폼·쓰지 않는 파일
rm -f "$DST/external/st_audiofile/src/st_audiofile_sndfile.c" "$DST/external/st_audiofile/src/st_info.c" "$DST/external/hiir/hiir/PolyphaseIir2Designer.cpp"

ABSL=$(ls -d "$CPM"/absl/*/ | head -1)
(cd "$ABSL" && find absl -type f \( -name '*.h' -o -name '*.inc' \) -not -name '*_test*' -not -path '*/testing/*' -print0 \
    | xargs -0 -I{} install -D -m 644 {} "$DST/libs/abseil/{}")
cp "$ABSL/LICENSE" "$DST/libs/abseil/LICENSE"
# sfizz가 실제로 링크하는 abseil 오브젝트 (sfizz를 정적 링크한 시험 프로그램의 링크 맵에서 뽑음)
for f in base/internal/cycleclock.cc base/internal/low_level_alloc.cc base/internal/raw_logging.cc base/internal/spinlock.cc \
         base/internal/spinlock_wait.cc base/internal/sysinfo.cc base/internal/thread_identity.cc base/throw_delegate.cc \
         base/internal/unscaledcycleclock.cc container/internal/hashtablez_sampler.cc \
         container/internal/hashtablez_sampler_force_weak_definition.cc container/internal/raw_hash_set.cc \
         debugging/internal/address_is_readable.cc debugging/stacktrace.cc hash/internal/city.cc hash/internal/hash.cc \
         strings/ascii.cc strings/charconv.cc strings/internal/charconv_bigint.cc strings/internal/charconv_parse.cc \
         strings/internal/memutil.cc strings/match.cc strings/numbers.cc strings/str_cat.cc strings/str_replace.cc \
         synchronization/internal/create_thread_identity.cc synchronization/internal/futex_waiter.cc \
         synchronization/internal/kernel_timeout.cc synchronization/internal/per_thread_sem.cc \
         synchronization/internal/waiter_base.cc synchronization/mutex.cc time/clock.cc time/duration.cc time/time.cc \
         time/internal/cctz/src/time_zone_fixed.cc time/internal/cctz/src/time_zone_if.cc time/internal/cctz/src/time_zone_impl.cc \
         time/internal/cctz/src/time_zone_info.cc time/internal/cctz/src/time_zone_libc.cc time/internal/cctz/src/time_zone_lookup.cc \
         time/internal/cctz/src/time_zone_posix.cc time/internal/cctz/src/zone_info_source.cc; do
    install -D -m 644 "$ABSL/absl/$f" "$DST/libs/abseil/absl/$f"
done
# cctz의 내부 헤더 (src 폴더 안에 있다)
cp "$ABSL"/absl/time/internal/cctz/src/*.h "$DST/libs/abseil/absl/time/internal/cctz/src/"

PUGI=$(ls -d "$CPM"/pugixml/*/ | head -1)
install -D -m 644 "$PUGI/src/pugixml.cpp" "$DST/libs/pugixml/pugixml.cpp"
install -D -m 644 "$PUGI/src/pugixml.hpp" "$DST/libs/pugixml/pugixml.hpp"
install -D -m 644 "$PUGI/src/pugiconfig.hpp" "$DST/libs/pugixml/pugiconfig.hpp"
install -D -m 644 "$PUGI/LICENSE.md" "$DST/libs/pugixml/LICENSE.md"

DR=$(ls -d "$CPM"/dr_libs/*/ | head -1)
for f in dr_wav.h dr_flac.h dr_mp3.h LICENSE; do install -D -m 644 "$DR/$f" "$DST/libs/dr_libs/$f"; done

AIFF=$(ls -d "$CPM"/libaiff/*/ | head -1)
(cd "$AIFF" && find . -maxdepth 2 -type f \( -name '*.c' -o -name '*.h' -o -name LICENSE \) -print0 | xargs -0 -I{} install -D -m 644 {} "$DST/libs/libaiff/{}")
echo "vendored into $DST ($(du -sh "$DST" | cut -f1))"
