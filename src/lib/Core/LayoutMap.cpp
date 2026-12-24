#include "AutoLayoutLib/Core/LayoutMap.hpp"

#include <cstddef>

namespace autolayout::core {

  namespace {

    std::size_t utf8CharLength(unsigned char lead) noexcept {
      if ((lead & 0x80U) == 0U) {
        return 1;
      }
      if ((lead & 0xE0U) == 0xC0U) {
        return 2;
      }
      if ((lead & 0xF0U) == 0xE0U) {
        return 3;
      }
      if ((lead & 0xF8U) == 0xF0U) {
        return 4;
      }
      return 1;
    }

  } // namespace

  LayoutMap::LayoutMap(protocol::LayoutProfile profile) : profile_(std::move(profile)) {
    for (const auto &[usKey, localChar] : profile_.usToLocal) {
      localToUs_.emplace(localChar, usKey);
    }
  }

  LayoutMap LayoutMap::fromJson(const nlohmann::json &json) {
    return LayoutMap(json.get<protocol::LayoutProfile>());
  }

  protocol::LayoutProfile LayoutMap::makeCzenglishProfile() {
    protocol::LayoutProfile p;
    p.id = "czenglish";
    p.xkbLayout = "cze";
    p.xkbVariant = "";
    p.displayName = "Czech (czenglish)";
    p.isQwerty = true;
    p.usToLocal = {
        {"1", "ť"},
        {"2", "ě"},
        {"3", "š"},
        {"4", "č"},
        {"5", "ř"},
        {"6", "ž"},
        {"7", "ý"},
        {"8", "á"},
        {"9", "í"},
        {"0", "é"},
        {"[", "ú"},
        {";", "ů"},
    };
    p.raltDiacritics = {
        {"t", "ť"},
        {"d", "ď"},
        {"n", "ň"},
        {"o", "ó"},
    };
    return p;
  }

  const protocol::LayoutProfile &LayoutMap::profile() const noexcept {
    return profile_;
  }

  std::string LayoutMap::mapUsToLocal(std::string_view utf8) const {
    std::string out;
    out.reserve(utf8.size() * 2);
    std::size_t i = 0;
    while (i < utf8.size()) {
      const std::size_t len = utf8CharLength(static_cast<unsigned char>(utf8[i]));
      const std::size_t clampedLen = (i + len <= utf8.size()) ? len : (utf8.size() - i);
      const std::string_view ch = utf8.substr(i, clampedLen);
      if (const auto it = profile_.usToLocal.find(std::string(ch)); it != profile_.usToLocal.end()) {
        out.append(it->second);
      } else {
        out.append(ch);
      }
      i += clampedLen;
    }
    return out;
  }

  std::string LayoutMap::mapLocalToUs(std::string_view utf8) const {
    std::string out;
    out.reserve(utf8.size());
    std::size_t i = 0;
    while (i < utf8.size()) {
      const std::size_t len = utf8CharLength(static_cast<unsigned char>(utf8[i]));
      const std::size_t clampedLen = (i + len <= utf8.size()) ? len : (utf8.size() - i);
      const std::string_view ch = utf8.substr(i, clampedLen);
      if (const auto it = localToUs_.find(std::string(ch)); it != localToUs_.end()) {
        out.append(it->second);
      } else {
        out.append(ch);
      }
      i += clampedLen;
    }
    return out;
  }

} // namespace autolayout::core
