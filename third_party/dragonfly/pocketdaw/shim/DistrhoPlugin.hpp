// PocketDAW: Dragonfly DSP 코드가 DPF에서 쓰는 것만 대신 정의한다 (DPF 전체는 넣지 않는다).
#pragma once

#include <cmath>
#include <limits>

/** DPF의 d_isNotEqual과 같다: 두 값이 float 오차 범위 밖으로 다르면 참. */
template <typename T>
static inline bool d_isNotEqual (const T& v1, const T& v2)
{
    return std::abs (v1 - v2) >= std::numeric_limits<T>::epsilon();
}
