#pragma once

#include "AutoLayoutLib/Protocol/Contracts.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace autolayout::adapters {

  inline constexpr std::uint16_t kWinLangCzech = 0x05U;
  inline constexpr std::uint16_t kWinLangEnglish = 0x09U;
  inline constexpr std::uint16_t kWinLangIdEnUs = 0x0409U;

  struct Win32LayoutSelection {
    std::optional<std::uint64_t> czHkl;
    std::optional<std::uint64_t> enHkl;
  };

  /// Extracts PRIMARYLANGID(LOWORD(hkl)).
  [[nodiscard]] std::uint16_t extractPrimaryLangId(std::uint64_t hkl) noexcept;

  /// Classifies a Win32 HKL handle as "cze" (Czech) or "us" (default / English).
  [[nodiscard]] std::string classifyWin32Hkl(std::uint64_t hkl);

  /// Selects the first Czech keyboard layout in order (0x05) and the preferred English layout
  /// (0x0409 US English if present, otherwise first 0x09 English layout).
  [[nodiscard]] Win32LayoutSelection
      selectWin32Layouts(const std::vector<std::uint64_t> &hkls) noexcept;

  /// Classifies a Windows executable name/path into a ContentPurpose for Guard gating.
  [[nodiscard]] protocol::ContentPurpose classifyWindowsProcess(std::string_view exeName);

} // namespace autolayout::adapters
