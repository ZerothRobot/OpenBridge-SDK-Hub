#ifndef SPSC_QUEUE_H_
#define SPSC_QUEUE_H_

#include <atomic>
#include <cstddef>
#include <memory>
#include <optional>
#include <utility>

namespace Vexis {

// ============================================================
// SPSCQueue: Single-Producer Single-Consumer 无锁环形缓冲区
//
// 单生产者：Push()，只写 tail，不持锁，不阻塞
// 单消费者：Pop()，只写 head，不持锁，不阻塞
//
// 模板参数 T 必须是 move-only 类型（move 构造/赋值）
// 默认容量 1024，可通过构造函数指定
//
// 内存布局：capacity_/buffer_ 与 head_/tail_ 分别放在不同缓存行，
// 避免生产者写 tail_ 与消费者写 head_ 之间的 false sharing。
// ============================================================

template <typename T>
class SPSCQueue {
public:
  explicit SPSCQueue(size_t capacity = 1024)
      : capacity_(capacity), buffer_(new T[capacity]) {}

  ~SPSCQueue() = default;

  SPSCQueue(const SPSCQueue&) = delete;
  SPSCQueue& operator=(const SPSCQueue&) = delete;

  // 生产者侧调用（DDS 回调线程）
  // 返回 true：入队成功；返回 false：队列满，消息被丢弃
  [[nodiscard]] bool Push(T&& msg) {
    const size_t tail = tail_.load(std::memory_order_relaxed);
    size_t next_tail = tail + 1;
    if (next_tail == capacity_) next_tail = 0;
    if (next_tail == cached_head_) {
      cached_head_ = head_.load(std::memory_order_acquire);
      if (next_tail == cached_head_) {
        return false;  // 队列满
      }
    }
    buffer_[tail] = std::move(msg);
    tail_.store(next_tail, std::memory_order_release);
    return true;
  }

  // 消费者侧调用（写入线程）
  // 返回 true：出队成功；返回 false：队列空
  [[nodiscard]] bool Pop(T& msg) {
    const size_t head = head_.load(std::memory_order_relaxed);
    if (head == cached_tail_) {
      cached_tail_ = tail_.load(std::memory_order_acquire);
      if (head == cached_tail_) {
        return false;  // 队列空
      }
    }
    msg = std::move(buffer_[head]);
    size_t next_head = head + 1;
    if (next_head == capacity_) next_head = 0;
    head_.store(next_head, std::memory_order_release);
    return true;
  }

  // 消费者侧调用，返回 std::optional<T>
  // 队列空时返回 std::nullopt，避免与默认构造值混淆
  std::optional<T> Pop() {
    const size_t head = head_.load(std::memory_order_relaxed);
    if (head == cached_tail_) {
      cached_tail_ = tail_.load(std::memory_order_acquire);
      if (head == cached_tail_) {
        return std::nullopt;
      }
    }
    std::optional<T> msg(std::in_place, std::move(buffer_[head]));
    size_t next_head = head + 1;
    if (next_head == capacity_) next_head = 0;
    head_.store(next_head, std::memory_order_release);
    return msg;
  }

  size_t Capacity() const { return capacity_; }

  void Reset(size_t new_capacity) {
    capacity_ = new_capacity;
    buffer_ = std::make_unique<T[]>(capacity_);
    head_.store(0, std::memory_order_relaxed);
    tail_.store(0, std::memory_order_relaxed);
    cached_head_ = 0;
    cached_tail_ = 0;
  }

  bool IsEmpty() const {
    return head_.load(std::memory_order_acquire) ==
           tail_.load(std::memory_order_acquire);
  }

  bool IsFull() const {
    const size_t tail = tail_.load(std::memory_order_relaxed);
    size_t next_tail = tail + 1;
    if (next_tail == capacity_) next_tail = 0;
    return next_tail == head_.load(std::memory_order_acquire);
  }

  // Producer-only fast check using cached_head_ to avoid cross-core cache
  // bouncing until the ring approaches capacity.
  bool CanPush() {
    const size_t tail = tail_.load(std::memory_order_relaxed);
    size_t next_tail = tail + 1;
    if (next_tail == capacity_) next_tail = 0;
    if (next_tail == cached_head_) {
      cached_head_ = head_.load(std::memory_order_acquire);
      return next_tail != cached_head_;
    }
    return true;
  }

  size_t SizeApprox() const {
    size_t head = head_.load(std::memory_order_relaxed);
    size_t tail = tail_.load(std::memory_order_relaxed);
    if (tail >= head) return tail - head;
    return capacity_ - head + tail;
  }

private:
  size_t capacity_;
  std::unique_ptr<T[]> buffer_;
  // 生产者/消费者热字段分别对齐到独立缓存行，消除 false sharing
  alignas(64) std::atomic<size_t> head_{0};  // 仅消费者写
  size_t cached_tail_{0};                    // 仅消费者读写
  alignas(64) std::atomic<size_t> tail_{0};  // 仅生产者写
  size_t cached_head_{0};                    // 仅生产者读写
};

}  // namespace Vexis

#endif  // SPSC_QUEUE_H_
