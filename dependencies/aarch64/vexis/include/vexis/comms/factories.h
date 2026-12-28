#pragma once
#include "vexis/comms/communication.h"
#include "vexis/comms/backends.h"

namespace Vexis::Comms::dev {
namespace detail {
struct Factory : Channels, Services, Actions {
  using Channels::MakePublisher;
  using Channels::MakeSubscriber;
  using Services::MakeServer;
  using Services::MakeClient;
  using Actions::MakeServer;
  using Actions::MakeClient;
};
}
template<class T>
auto Publisher(const std::string& topic, const typename T::PublisherOptions& options = {}) {
  return detail::Factory::MakePublisher<T>(internal::CurrentRuntime(), topic, options);
}
template<class T>
auto Subscriber(typename T::Callback callback, const std::string& topic,
                const typename T::SubscriberOptions& options = {}) {
  return detail::Factory::MakeSubscriber<T>(internal::CurrentRuntime(), std::move(callback), topic, options);
}
template<class T>
auto ServiceClient(const std::string& name, const typename T::ClientOptions& options = {}) {
  return detail::Factory::MakeClient<T>(internal::CurrentRuntime(), name, options);
}
template<class T>
auto ServiceServer(typename T::Callback callback, const std::string& name,
                   const typename T::ServerOptions& options = {}) {
  return detail::Factory::MakeServer<T>(internal::CurrentRuntime(), std::move(callback), name, options);
}
template<class T>
auto ActionClient(const std::string& name, const typename T::ResultCallback& on_result,
                  const typename T::FeedbackCallback& on_feedback = nullptr,
                  const typename T::ClientOptions& options = {}) {
  return detail::Factory::MakeClient<T>(internal::CurrentRuntime(), on_result, on_feedback, name, options);
}
template<class T>
auto ActionServer(const typename T::GoalCallback& on_goal,
                  const typename T::CancelCallback& on_cancel, const std::string& name,
                  const typename T::ServerOptions& options = {}) {
  return detail::Factory::MakeServer<T>(internal::CurrentRuntime(), on_goal, on_cancel, name, options);
}
}
