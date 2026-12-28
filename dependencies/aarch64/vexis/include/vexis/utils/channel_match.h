#ifndef CHANNEL_MATCH_H_
#define CHANNEL_MATCH_H_

#include <functional>
#include <mutex>
#include <condition_variable>
#include <memory>
#include <string>
#include <deque>
#include <vector>
#include <atomic>
#include <algorithm>
#include <typeindex>
#include <unordered_map>

#include "vexis/base/channel_base.h"
#include "vexis/base/managed_thread.h"
#include "vexis/registry/match_types.h"
#include "vexis/registry/timestamp.h"

struct MatchResult {
  std::string main_topic;
  Common::Time main_time;

  size_t FrameCount(const std::string& topic) const {
    const auto found = frames_.find(topic);
    return found == frames_.end() ? 0 : found->second.messages.size();
  }

  template<typename MessageType>
  std::vector<std::shared_ptr<const MessageType>> ReadAll(
      const std::string& topic) const {
    std::vector<std::shared_ptr<const MessageType>> result;
    const auto found = frames_.find(topic);
    if (found == frames_.end() ||
        found->second.message_type != std::type_index(typeid(MessageType))) {
      return result;
    }
    result.reserve(found->second.messages.size());
    for (const auto& message : found->second.messages) {
      result.push_back(std::static_pointer_cast<const MessageType>(message));
    }
    return result;
  }

  template<typename MessageType>
  std::shared_ptr<const MessageType> ReadMain() const {
    const auto found = frames_.find(main_topic);
    if (found == frames_.end() || found->second.messages.empty() ||
        found->second.message_type != std::type_index(typeid(MessageType))) {
      return {};
    }
    return std::static_pointer_cast<const MessageType>(
        found->second.messages.front());
  }

private:
  struct TopicFrames {
    explicit TopicFrames(std::type_index type) : message_type(type) {}
    std::type_index message_type;
    std::vector<std::shared_ptr<void>> messages;
  };

  void AddFrame(const std::string& topic,
                std::type_index message_type,
                std::shared_ptr<void> message) {
    auto found = frames_.find(topic);
    if (found == frames_.end()) {
      found = frames_.emplace(topic, TopicFrames(message_type)).first;
    }
    if (found->second.message_type == message_type && message) {
      found->second.messages.push_back(std::move(message));
    }
  }

  void SetFrames(const std::string& topic,
                 std::type_index message_type,
                 std::vector<std::shared_ptr<void>>&& messages) {
    if (messages.empty()) return;
    auto found = frames_.find(topic);
    if (found == frames_.end()) {
      found = frames_.emplace(topic, TopicFrames(message_type)).first;
    }
    if (found->second.message_type != message_type) return;
    if (found->second.messages.empty()) {
      found->second.messages = std::move(messages);
    } else {
      found->second.messages.reserve(
          found->second.messages.size() + messages.size());
      for (auto& msg : messages) {
        if (msg) found->second.messages.push_back(std::move(msg));
      }
    }
  }

  std::unordered_map<std::string, TopicFrames> frames_;
  friend class ChannelMatch;
};

class ChannelMatch {
public:
  enum class Mode { kSingleThread, kMultiThread };

  using MatchCallback = std::function<void(const MatchResult&)>;

  explicit ChannelMatch(Mode mode = Mode::kSingleThread);
  ~ChannelMatch();

  [[nodiscard]] bool SetMainChannel(Common::SubscriberChannelBase& ch,
                                    int cache_capacity,
                                    MatchCallback callback);

  [[nodiscard]] bool AddSlaveChannel(Common::SubscriberChannelBase& ch,
                                     int cache_capacity,
                                     MatchPolicy policy,
                                     int64_t tolerance_nsec = 0);

  [[nodiscard]] bool Start();
  void Stop();

  void RequestMatch();
  std::string LastError() const;

private:
  struct RuntimeConfig;

  void RunOneMatch();
  void RunQueuedMatch();
  void ReleasePool();
  void MatchLoop();

  void FilterByPolicy(
      const std::deque<std::shared_ptr<void>>& cache,
      const std::vector<int64_t>& precomputed_times,
      const Common::Time& main_time,
      MatchPolicy policy,
      int64_t tolerance_nsec,
      bool timestamps_monotonic,
      std::vector<std::shared_ptr<void>>& result);

  std::shared_ptr<const RuntimeConfig> config_;
  std::vector<int64_t> timestamp_scratch_;
  std::vector<std::shared_ptr<void>> match_scratch_;

  // 模式
  Mode mode_;

  // 单线程模式
  Vexis::ManagedThread match_thread_;
  mutable std::mutex mutex_;
  std::condition_variable cv_;
  std::atomic<bool> running_{false};
  bool new_data_flag_;

  // 多线程模式：进程级共享线程池 + 防并发标志
  std::atomic<Vexis::PthreadPool*> pool_{nullptr};
  bool pool_acquired_{false};
  std::atomic<bool> task_busy_{false};
  std::atomic<bool> release_pending_{false};
  std::string last_error_;
};


namespace Vexis {
using ::MatchResult;
using ::ChannelMatch;
}  // namespace Vexis

#endif  // CHANNEL_MATCH_H_
