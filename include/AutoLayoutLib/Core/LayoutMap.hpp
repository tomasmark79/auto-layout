#pragma once

#include "AutoLayoutLib/Protocol/Contracts.hpp"

#include <string>
#include <string_view>
#include <unordered_map>

namespace autolayout::core {

  class LayoutMap {
  public:
    explicit LayoutMap(protocol::LayoutProfile profile);

    [[nodiscard]] static LayoutMap fromJson(const nlohmann::json &json);
    [[nodiscard]] static protocol::LayoutProfile makeCzenglishProfile();

    [[nodiscard]] const protocol::LayoutProfile &profile() const noexcept;
    [[nodiscard]] std::string mapUsToLocal(std::string_view utf8) const;
    [[nodiscard]] std::string mapLocalToUs(std::string_view utf8) const;

  private:
    protocol::LayoutProfile profile_;
    std::unordered_map<std::string, std::string> localToUs_;
  };

} // namespace autolayout::core
