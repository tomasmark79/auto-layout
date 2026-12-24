#include "AutoLayoutLib/Adapters/Win32Helpers.hpp"

#include <cctype>
#include <unordered_set>

namespace autolayout::adapters {

  namespace {

    std::string lowercaseBasename(std::string_view path) {
      const auto pos = path.find_last_of("\\/");
      const std::string_view base = (pos == std::string_view::npos) ? path : path.substr(pos + 1);
      std::string lower;
      lower.reserve(base.size());
      for (char ch : base) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
      }
      return lower;
    }

  } // namespace

  std::uint16_t extractPrimaryLangId(std::uint64_t hkl) noexcept {
    return static_cast<std::uint16_t>(hkl & 0x3FFU);
  }

  std::string classifyWin32Hkl(std::uint64_t hkl) {
    return (extractPrimaryLangId(hkl) == kWinLangCzech) ? "cze" : "us";
  }

  Win32LayoutSelection selectWin32Layouts(const std::vector<std::uint64_t> &hkls) noexcept {
    Win32LayoutSelection sel;
    std::optional<std::uint64_t> fallbackEn;

    for (std::uint64_t hkl : hkls) {
      const auto langId = static_cast<std::uint16_t>(hkl & 0xFFFFU);
      const std::uint16_t primary = extractPrimaryLangId(hkl);

      if (primary == kWinLangCzech && !sel.czHkl.has_value()) {
        // Always pick the first Czech keyboard in order.
        sel.czHkl = hkl;
      }

      if (langId == kWinLangIdEnUs && !sel.enHkl.has_value()) {
        sel.enHkl = hkl;
      } else if (primary == kWinLangEnglish && !fallbackEn.has_value()) {
        fallbackEn = hkl;
      }
    }

    if (!sel.enHkl.has_value()) {
      sel.enHkl = fallbackEn;
    }
    return sel;
  }

  protocol::ContentPurpose classifyWindowsProcess(std::string_view exeName) {
    static const std::unordered_set<std::string> kTerminals = {
        "windowsterminal.exe",
        "wt.exe",
        "cmd.exe",
        "powershell.exe",
        "pwsh.exe",
        "conhost.exe",
        "mintty.exe",
        "alacritty.exe",
        "wezterm-gui.exe",
        "kitty.exe",
        "hyper.exe",
        "putty.exe",
        "git-bash.exe",
        "wsl.exe",
        // VM viewers and remote-desktop clients forward raw scancodes to the guest OS.
        "mstsc.exe",
        "rustdesk.exe",
        "anydesk.exe",
        "remote-viewer.exe",
        "virt-viewer.exe",
        "vmware.exe",
        "virtualboxvm.exe",
        "vncviewer.exe",
    };

    static const std::unordered_set<std::string> kPasswordManagers = {
        "keepassxc.exe", "keepass.exe", "bitwarden.exe",
        "1password.exe", "enpass.exe",  "dashlane.exe",
    };

    const std::string name = lowercaseBasename(exeName);
    if (kTerminals.contains(name)) {
      return protocol::ContentPurpose::Terminal;
    }
    if (kPasswordManagers.contains(name)) {
      return protocol::ContentPurpose::Password;
    }
    return protocol::ContentPurpose::Normal;
  }

} // namespace autolayout::adapters
