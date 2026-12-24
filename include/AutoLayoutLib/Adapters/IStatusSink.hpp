#pragma once

#include "AutoLayoutLib/Protocol/Contracts.hpp"

namespace autolayout::adapters {

  class IStatusSink {
  public:
    virtual ~IStatusSink() = default;

    virtual void publishIndicator(const protocol::DaemonIndicatorState &state) = 0;
    virtual void publishDecision(const protocol::DecisionEvent &event) = 0;
  };

} // namespace autolayout::adapters
