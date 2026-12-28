#pragma once
#include "vexis/comms/communication.h"
#include "vexis/comms/backends.h"
namespace Vexis::Comms {
struct NoChannels { explicit NoChannels(const internal::RuntimePtr&) {} };
struct NoServices { explicit NoServices(const internal::RuntimePtr&) {} };
struct NoActions { explicit NoActions(const internal::RuntimePtr&) {} };
template<class ChannelSet = NoChannels, class ServiceSet = NoServices, class ActionSet = NoActions>
class NodeBase {
 public:
  NodeBase(const NodeBase&) = delete;
  NodeBase& operator=(const NodeBase&) = delete;
  NodeBase(NodeBase&&) noexcept = default;
  NodeBase& operator=(NodeBase&&) noexcept = default;
  bool Ok() const noexcept {return runtime_ && runtime_->Ok();}
  explicit operator bool() const noexcept {return Ok();}
  std::string LastError() const {return runtime_ ? runtime_->LastError() : "node is not initialized";}
  std::string AppId() const {return runtime_->app_id();}
  std::string NodeName() const {return runtime_->node_name();}
  std::string Topic(const std::string& name) const {return runtime_->topic(name);}
  const internal::RuntimePtr& RuntimeHandle() const noexcept {return runtime_;}
 protected:
  explicit NodeBase(internal::RuntimePtr runtime)
      : runtime_(std::move(runtime)), channels(runtime_), services(runtime_), actions(runtime_) {}
  NodeBase(NodeIdentity identity, RuntimeOptions options)
      : NodeBase(internal::InitializeNode(identity, std::move(options))) {}
 private:
  internal::RuntimePtr runtime_;
 public:
  ChannelSet channels;
  ServiceSet services;
  ActionSet actions;
};
}
