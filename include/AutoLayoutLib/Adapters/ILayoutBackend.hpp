#pragma once

#include <functional>
#include <string>
#include <string_view>

namespace autolayout::adapters {

  class ILayoutBackend {
  public:
    using LayoutCallback = std::function<void(std::string_view xkbLayout)>;

    virtual ~ILayoutBackend() = default;

    [[nodiscard]] virtual std::string currentLayout() const = 0;
    [[nodiscard]] virtual bool switchLayout(std::string_view targetXkbLayout) = 0;
    virtual void onLayoutChanged(LayoutCallback callback) = 0;
  };

} // namespace autolayout::adapters
