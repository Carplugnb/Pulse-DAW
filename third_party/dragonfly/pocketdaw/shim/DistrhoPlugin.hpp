#pragma once
// PocketDAW: Dragonfly DSP가 DPF에서 쓰는 것만 (DPF 없이 빌드하려고)
#include <cmath>
#include <cstdint>
#include <limits>

template <typename T>
static inline bool d_isEqual (const T& v1, const T& v2) { return std::abs (v1 - v2) < std::numeric_limits<T>::epsilon(); }
template <typename T>
static inline bool d_isNotEqual (const T& v1, const T& v2) { return std::abs (v1 - v2) >= std::numeric_limits<T>::epsilon(); }
