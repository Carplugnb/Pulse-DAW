/* PocketDAW: part of the changes made to Vital's source for the PocketDAW app (GPL-3.0-or-later, like the rest of this folder).
 *
 * An array that reads as zeros and only uses memory where something has been written.
 *
 * A synth makes a copy of every oscillator, comb filter and delay line for every pair of voices, and nearly all of them never
 * play: an oscillator that is off, unison voices a patch doesn't use, effects that are switched off. With new[] and memset each
 * of those took real memory (122 MB for one synth). Big blocks here come straight from the system, which hands out a page of
 * zeros the first time it is touched. */

#pragma once

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <new>
#include <utility>

#if defined(__linux__)
#include <sys/mman.h>
#endif

namespace vital {

  template<class T>
  class ZeroedMemory {
    public:
      static constexpr size_t kMinMappedBytes = 64 * 1024;

      ZeroedMemory() = default;
      explicit ZeroedMemory(size_t size) { allocate(size); }
      ZeroedMemory(ZeroedMemory&& other) noexcept { swap(other); }
      ZeroedMemory& operator=(ZeroedMemory&& other) noexcept { swap(other); return *this; }
      ZeroedMemory(const ZeroedMemory&) = delete;
      ZeroedMemory& operator=(const ZeroedMemory&) = delete;
      ~ZeroedMemory() { release(); }

      void allocate(size_t size) {
        release();
        bytes_ = size * sizeof(T);
#if defined(__linux__)
        if (bytes_ >= kMinMappedBytes) {
          void* block = mmap(nullptr, bytes_, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
          if (block != MAP_FAILED) {
            data_ = static_cast<T*>(block);
            mapped_ = true;
            return;
          }
        }
#endif
        data_ = static_cast<T*>(std::calloc(size > 0 ? size : 1, sizeof(T)));
        if (data_ == nullptr)
          throw std::bad_alloc();
      }

      // Back to zeros. A mapped block gives its pages back instead of writing over them.
      void clear() {
#if defined(__linux__)
        if (mapped_ && madvise(data_, bytes_, MADV_DONTNEED) == 0)
          return;
#endif
        if (data_)
          std::memset(static_cast<void*>(data_), 0, bytes_);
      }

      T* get() const { return data_; }
      T& operator[](size_t index) const { return data_[index]; }

    private:
      void swap(ZeroedMemory& other) noexcept {
        std::swap(data_, other.data_);
        std::swap(bytes_, other.bytes_);
        std::swap(mapped_, other.mapped_);
      }

      void release() {
#if defined(__linux__)
        if (mapped_)
          munmap(data_, bytes_);
        else
#endif
          std::free(data_);
        data_ = nullptr;
        bytes_ = 0;
        mapped_ = false;
      }

      T* data_ = nullptr;
      size_t bytes_ = 0;
      bool mapped_ = false;
  };
} // namespace vital
