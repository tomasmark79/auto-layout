#pragma once

#include "AutoLayoutLib/Protocol/Contracts.hpp"

#include <functional>

namespace autolayout::adapters {

  class IContextProvider {
  public:
    using FocusCallback = std::function<void(const protocol::FocusContext &)>;

    virtual ~IContextProvider() = default;

    [[nodiscard]] virtual protocol::FocusContext currentFocus() const = 0;
    virtual void onFocusChanged(FocusCallback callback) = 0;
  };

} // namespace autolayout::adapters
