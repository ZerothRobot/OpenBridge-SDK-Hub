#ifndef VEXIS_UTILS_STATE_MACHINE_H_
#define VEXIS_UTILS_STATE_MACHINE_H_

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <initializer_list>
#include <mutex>
#include <memory>
#include <optional>
#include <queue>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "vexis/base/thread_runtime.h"

namespace Vexis {

// Thread-safe finite-state machine driven only by explicit events.
template<typename State,
         typename Event,
         typename StateHash = std::hash<State>,
         typename EventHash = std::hash<Event>,
         typename StateEqual = std::equal_to<State>,
         typename EventEqual = std::equal_to<Event>>
class StateMachine {
  using StateChangedCallback =
      std::function<void(const State&, const State&)>;

  struct PendingStateChange {
    State previous;
    State current;
    StateChangedCallback callback;
  };

  struct DispatchState {
    ~DispatchState() {
      if (executor_acquired) ThreadRuntime::ReleaseExecutor();
    }

    std::mutex mutex;
    std::condition_variable cv;
    std::deque<PendingStateChange> pending;
    bool dispatching{false};
    PthreadPool* executor{nullptr};
    bool executor_acquired{false};
  };

 public:
  enum class Mode {
    // Execute callbacks synchronously on the Trigger() call chain.
    kSingleThread,
    // Execute callbacks on the process-wide normal Vexis executor.
    kThreadPool
  };

  explicit StateMachine(State initial_state,
                        Mode mode = Mode::kSingleThread)
      : current_(std::move(initial_state)),
        mode_(mode),
        dispatch_state_(std::make_shared<DispatchState>()) {
    transitions_.try_emplace(current_);
  }

  ~StateMachine() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      state_changed_callback_ = {};
    }

    auto dispatch = std::move(dispatch_state_);
    if (dispatch && s_active_dispatch_ != dispatch.get()) {
      std::unique_lock<std::mutex> lock(dispatch->mutex);
      dispatch->cv.wait(lock, [&dispatch] {
        return !dispatch->dispatching;
      });
    }
  }

  StateMachine(const StateMachine&) = delete;
  StateMachine& operator=(const StateMachine&) = delete;

  void Define(const State& from, const Event& event, const State& to) {
    Define({from}, event, to);
  }

  void Define(std::initializer_list<State> from,
              const Event& event,
              const State& to) {
    DefineRange(from.begin(), from.end(), event, to);
  }

  void Define(const std::vector<State>& from,
              const Event& event,
              const State& to) {
    DefineRange(from.begin(), from.end(), event, to);
  }

  // The callback receives (previous state, current state, bound args...).
  template<typename Callback, typename... Args>
  void BindStateChanged(Callback&& callback, Args&&... args) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (mode_ == Mode::kThreadPool) {
      std::lock_guard<std::mutex> dispatch_lock(dispatch_state_->mutex);
      if (!dispatch_state_->executor_acquired) {
        dispatch_state_->executor = ThreadRuntime::AcquireExecutor();
        dispatch_state_->executor_acquired =
            dispatch_state_->executor != nullptr;
      }
    }
    state_changed_callback_ =
        std::bind(std::forward<Callback>(callback),
                  std::placeholders::_1,
                  std::placeholders::_2,
                  std::forward<Args>(args)...);
  }

  void ClearStateChangedCallback() {
    std::lock_guard<std::mutex> lock(mutex_);
    state_changed_callback_ = {};
  }

  // Returns false when the event is not valid in the current state.
  bool Trigger(const Event& event) {
    bool dispatch = false;
    std::shared_ptr<DispatchState> dispatch_state;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      std::optional<std::pair<State, State>> change;
      if (!ApplyEventLocked(
              event, state_changed_callback_ ? &change : nullptr)) {
        return false;
      }
      if (change) {
        dispatch_state = dispatch_state_;
        std::lock_guard<std::mutex> dispatch_lock(dispatch_state->mutex);
        dispatch_state->pending.push_back(
            {std::move(change->first), std::move(change->second),
             state_changed_callback_});
        if (!dispatch_state->dispatching) {
          dispatch_state->dispatching = true;
          dispatch = true;
        }
      }
    }
    if (dispatch) {
      bool submitted = false;
      PthreadPool* executor = nullptr;
      {
        std::lock_guard<std::mutex> lock(dispatch_state->mutex);
        executor = dispatch_state->executor;
      }
      if (mode_ == Mode::kThreadPool && executor) {
        try {
          submitted = executor->AddTask(
              TaskQoS::kNormal,
              [dispatch_state]() {
                DispatchStateChanges(dispatch_state);
              });
        } catch (...) {
          submitted = false;
        }
      }
      if (!submitted) DispatchStateChanges(dispatch_state);
    }
    return true;
  }

  State Current() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return current_;
  }

  std::optional<State> Previous() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return previous_;
  }

  std::optional<State> NextState(const Event& event) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto state_it = transitions_.find(current_);
    if (state_it == transitions_.end()) return std::nullopt;
    auto event_it = state_it->second.find(event);
    if (event_it == state_it->second.end()) return std::nullopt;
    return event_it->second;
  }

  bool CanTrigger(const Event& event) const {
    return NextState(event).has_value();
  }

  std::vector<Event> AvailableEvents() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Event> events;
    auto found = transitions_.find(current_);
    if (found == transitions_.end()) return events;
    events.reserve(found->second.size());
    for (const auto& transition : found->second) {
      events.push_back(transition.first);
    }
    return events;
  }

  bool CanReach(const State& target) const {
    return FindShortestPath(target).has_value();
  }

  // The returned path includes both the current state and target state.
  std::optional<std::vector<State>> FindShortestPath(
      const State& target) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_equal_(current_, target)) {
      return std::vector<State>{current_};
    }

    std::queue<State> pending;
    std::unordered_set<State, StateHash, StateEqual> visited;
    std::unordered_map<State, State, StateHash, StateEqual> previous;
    pending.push(current_);
    visited.insert(current_);

    bool found = false;
    while (!pending.empty() && !found) {
      State state = std::move(pending.front());
      pending.pop();
      auto transitions = transitions_.find(state);
      if (transitions == transitions_.end()) continue;
      for (const auto& item : transitions->second) {
        const State& next = item.second;
        if (!visited.insert(next).second) continue;
        previous.emplace(next, state);
        if (state_equal_(next, target)) {
          found = true;
          break;
        }
        pending.push(next);
      }
    }
    if (!found) return std::nullopt;

    std::vector<State> path{target};
    while (!state_equal_(path.back(), current_)) {
      path.push_back(previous.at(path.back()));
    }
    std::reverse(path.begin(), path.end());
    return path;
  }

 private:
  using EventTransitions =
      std::unordered_map<Event, State, EventHash, EventEqual>;

  static void DispatchStateChanges(
      const std::shared_ptr<DispatchState>& dispatch) {
    const auto* previous_dispatch = s_active_dispatch_;
    s_active_dispatch_ = dispatch.get();
    std::exception_ptr first_exception;
    while (true) {
      std::optional<PendingStateChange> change;
      {
        std::lock_guard<std::mutex> lock(dispatch->mutex);
        if (dispatch->pending.empty()) {
          dispatch->dispatching = false;
          dispatch->cv.notify_all();
          break;
        }
        change.emplace(std::move(dispatch->pending.front()));
        dispatch->pending.pop_front();
      }

      try {
        change->callback(change->previous, change->current);
      } catch (...) {
        if (!first_exception) first_exception = std::current_exception();
      }
    }
    s_active_dispatch_ = previous_dispatch;
    if (first_exception) std::rethrow_exception(first_exception);
  }

  bool ApplyEventLocked(
      const Event& event,
      std::optional<std::pair<State, State>>* change) {
    auto state_it = transitions_.find(current_);
    if (state_it == transitions_.end()) return false;
    auto event_it = state_it->second.find(event);
    if (event_it == state_it->second.end()) return false;
    if (state_equal_(current_, event_it->second)) return true;

    if (change) change->emplace(current_, event_it->second);
    previous_ = current_;
    current_ = event_it->second;
    return true;
  }

  template<typename Iterator>
  void DefineRange(Iterator begin,
                   Iterator end,
                   const Event& event,
                   const State& to) {
    if (begin == end) {
      throw std::invalid_argument(
          "StateMachine::Define requires at least one source state");
    }

    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = begin; it != end; ++it) {
      auto state_it = transitions_.find(*it);
      if (state_it == transitions_.end()) continue;
      auto event_it = state_it->second.find(event);
      if (event_it != state_it->second.end() &&
          !state_equal_(event_it->second, to)) {
        throw std::logic_error(
            "StateMachine transition conflicts with an existing rule");
      }
    }

    for (auto it = begin; it != end; ++it) {
      transitions_[*it].emplace(event, to);
    }
    transitions_.try_emplace(to);
  }

  mutable std::mutex mutex_;
  State current_;
  Mode mode_{Mode::kSingleThread};
  std::optional<State> previous_;
  StateChangedCallback state_changed_callback_;
  std::shared_ptr<DispatchState> dispatch_state_;
  std::unordered_map<State, EventTransitions, StateHash, StateEqual>
      transitions_;
  StateEqual state_equal_{};
  inline static thread_local const DispatchState* s_active_dispatch_{nullptr};
};

}  // namespace Vexis

#endif  // VEXIS_UTILS_STATE_MACHINE_H_
