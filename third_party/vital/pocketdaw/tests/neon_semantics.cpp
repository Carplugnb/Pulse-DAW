// PocketDAW: VitaRM SIMD 함수가 arm64(NEON)와 x86(SSE2)에서 같은 값을 내는지 본다.
// tools/check_vital_neon.sh가 두 번 빌드(x86 / aarch64 + qemu)해서 출력(연산별 해시)을 비교한다.
// NaN의 비트 모양(부호·페이로드)은 CPU마다 달라 비교에서 뺀다.
#include "poly_values.h"
#include "poly_utils.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <random>
using namespace vital;
int main() {
  std::mt19937 rng(42); std::uniform_real_distribution<float> d(-3e9f, 3e9f), s(-4.f, 4.f);
  unsigned long long hs[5] = {1469598103934665603ULL,1469598103934665603ULL,1469598103934665603ULL,1469598103934665603ULL,1469598103934665603ULL}; int cur=0;
  auto mix = [&](const void* p, size_t n){ auto& h=hs[cur]; auto* b=(const unsigned char*)p; for(size_t i=0;i<n;i++){h^=b[i]; h*=1099511628211ULL;} };
  float special[] = { NAN, -NAN, INFINITY, -INFINITY, 2147483648.0f, -2147483648.0f, 2.5f, -2.5f, 0.5f, -0.5f, 1.5f };
  for (int it = 0; it < 20000; ++it) {
    float a[4], b[4];
    for (int i=0;i<4;i++){ a[i] = (it%3==0)? d(rng) : s(rng); b[i] = s(rng); if (it%7==0) a[i] = special[(it+i)%11]; if (it%11==0) b[i]=special[(it*3+i)%11]; }
    poly_float A(a[0],a[1],a[2],a[3]), B(b[0],b[1],b[2],b[3]);
    cur=0; poly_int ti = utils::toInt(A); unsigned r[4]; for(int i=0;i<4;i++) r[i]=ti[i]; mix(r,16);
    cur=1; poly_float mx = poly_float::max(A,B), mn = poly_float::min(A,B); float o[8]; for(int i=0;i<4;i++){o[i]=mx[i];o[4+i]=mn[i];} mix(o,32);
    cur=2; poly_int ia = utils::toInt(B * 1e9f), ib = utils::toInt(A); poly_int m = poly_int::min(ia, ib); for(int i=0;i<4;i++) r[i]=m[i]; mix(r,16);
    cur=3; float sm = B.sum(); if (std::isnan(sm)) sm = 12345.0f; mix(&sm,4);
    cur=4; poly_float sq = utils::sqrt(poly_float::abs(B)); for(int i=0;i<4;i++) o[i]=sq[i]; mix(o,16);
  }
  for(int i=0;i<5;i++) printf("%016llx ", hs[i]); printf("\n");
}
