#ifndef VEXIS_BASE_TYPED_MESSAGE_CACHE_H_
#define VEXIS_BASE_TYPED_MESSAGE_CACHE_H_

#include <algorithm>
#include <cstddef>
#include <deque>
#include <mutex>
#include <utility>
#include <vector>

namespace Vexis {

// A subscriber owns exactly one cache, so a string-keyed unordered_map and
// std::any add no value on its hot path. This strongly typed circular cache
// keeps the public snapshot semantics while allocating storage only once.
template<typename T>
class TypedMessageCache {
public:
  explicit TypedMessageCache(int capacity)
      : buffer_(static_cast<size_t>(std::max(1, capacity))) {}

  void PushBack(T value) {
    T evicted{};
    {
      std::lock_guard<std::mutex> lock(mutex_);
      const size_t cap = buffer_.size();
      if (size_ < cap) {
        size_t idx = start_ + size_;
        if (idx >= cap) idx -= cap;
        buffer_[idx] = std::move(value);
        ++size_;
      } else {
        evicted = std::move(buffer_[start_]);
        buffer_[start_] = std::move(value);
        if (++start_ == cap) start_ = 0;
      }
    }
    // Destroy evicted element outside the lock.
  }

  std::deque<T> GetAll(std::size_t num = 0) const {
    std::unique_lock<std::mutex> lock(mutex_);
    const size_t cap = buffer_.size();
    const size_t requested = num == 0 ? cap : std::min(num, cap);
    const size_t count = std::min(requested, size_);
    // Allocate outside the producer lock. Account for pushes or Clear during allocation.
    lock.unlock();
    std::deque<T> result(count);
    lock.lock();
    const size_t actual = std::min(requested, size_);
    if (actual > count) result.resize(actual);
    const size_t idx = (start_ + size_ - actual) % cap;
    const size_t first = std::min(actual, cap - idx);
    std::copy_n(buffer_.begin() + idx, first, result.begin());
    std::copy_n(buffer_.begin(), actual - first, result.begin() + first);
    lock.unlock();
    result.resize(actual);
    return result;
  }

  void Clear() {
    std::unique_lock<std::mutex> lock(mutex_);
    if (size_ == 0) return;
    const size_t cap = buffer_.size();
    lock.unlock();
    std::vector<T> evicted(cap);
    lock.lock();
    evicted.swap(buffer_);
    start_ = 0;
    size_ = 0;
    lock.unlock();
  }

private:
  mutable std::mutex mutex_;
  std::vector<T> buffer_;
  size_t start_{0};
  size_t size_{0};
};

}  // namespace Vexis

#endif  // VEXIS_BASE_TYPED_MESSAGE_CACHE_H_
