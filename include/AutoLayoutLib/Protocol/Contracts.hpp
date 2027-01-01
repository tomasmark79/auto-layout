#pragma once

#include <cstdint>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace autolayout::protocol {

  enum class OperationMode {
    Shadow,
    Assist,
    Auto,
  };

  enum class TextCorrectionMode {
    Off,
    MismatchOnly,
    Full,
  };

  enum class Language {
    Unknown,
    En,
    Cz,
  };

  enum class ContentPurpose {
    Normal,
    Password,
    Pin,
    Terminal,
    Code,
    Url,
    Email,
    Number,
  };

  enum class GuardVerdict {
    Allow,
    BlockSensitiveField,
    BlockTechnicalToken,
    BlockAmbiguousShort,
    BlockPaused,
    BlockAppSuppressed,
  };

  enum class IndicatorKind {
    Active,
    GuardBypassed,
    AppSuppressed,
    Paused,
  };

  enum class SuppressionScope {
    Session,
    Persistent,
  };

  enum class ControlCommandType {
    Pause,
    Resume,
    ToggleKillSwitch,
    SuppressApp,
    UnsuppressApp,
    UndoLast,
    SetMode,
    GetStatus,
  };

  struct FocusContext {
    std::string appId;
    std::string windowTitle;
    ContentPurpose purpose{ContentPurpose::Normal};
    std::string windowId{};
  };

  struct KeyStrokeEvent {
    std::uint32_t scancode{0};
    std::uint32_t keysym{0};
    std::string utf8;
    bool ctrl{false};
    bool alt{false};
    bool super{false};
    bool shift{false};
    std::uint64_t timestampMs{0};
  };

  struct LayoutProfile {
    std::string id;
    std::string xkbLayout;
    std::string xkbVariant;
    std::string displayName;
    bool isQwerty{true};
    std::map<std::string, std::string> usToLocal;
    std::map<std::string, std::string> raltDiacritics;
  };

  struct DaemonConfig {
    OperationMode mode{OperationMode::Shadow};
    bool offlineOnly{true};
    TextCorrectionMode textCorrection{TextCorrectionMode::MismatchOnly};
    std::string enLayout{"us"};
    std::string czLayoutProfile{"czenglish"};
    std::uint32_t pauseDefaultMinutes{10};
    std::string killSwitchShortcut;
    bool externalProviderEnabled{false};
    std::size_t maxEgressContextWords{6};
    std::vector<std::string> persistentBlockedApps;
  };

  struct DecisionEvent {
    std::uint64_t txId{0};
    std::uint64_t generationId{0};
    std::string token;
    std::string delimiter;
    Language detectedLang{Language::Unknown};
    std::string activeLayout;
    std::string targetLayout;
    double confidence{0.0};
    GuardVerdict guardVerdict{GuardVerdict::Allow};
    std::vector<std::string> reasonFeatures;
    std::optional<std::string> plannedEdit;
    OperationMode mode{OperationMode::Shadow};
  };

  struct ControlCommand {
    ControlCommandType type{ControlCommandType::GetStatus};
    std::optional<std::uint64_t> durationSeconds;
    std::optional<SuppressionScope> scope;
    std::optional<std::string> appId;
    std::optional<OperationMode> mode;
  };

  struct DaemonIndicatorState {
    IndicatorKind kind{IndicatorKind::Active};
    OperationMode mode{OperationMode::Shadow};
    Language detectedLang{Language::Unknown};
    std::string activeLayout{"us"};
    std::optional<GuardVerdict> bypassReason;
    std::optional<SuppressionScope> suppressionScope;
    std::optional<std::uint64_t> remainingPauseSeconds;
    bool offlineOnly{true};
  };

  // String conversions
  [[nodiscard]] std::string_view toString(OperationMode mode) noexcept;
  [[nodiscard]] std::string_view toString(TextCorrectionMode mode) noexcept;
  [[nodiscard]] std::string_view toString(Language lang) noexcept;
  [[nodiscard]] std::string_view toString(ContentPurpose purpose) noexcept;
  [[nodiscard]] std::string_view toString(GuardVerdict verdict) noexcept;
  [[nodiscard]] std::string_view toString(IndicatorKind kind) noexcept;
  [[nodiscard]] std::string_view toString(SuppressionScope scope) noexcept;
  [[nodiscard]] std::string_view toString(ControlCommandType type) noexcept;

  // nlohmann::json ADL serialization hooks
  void to_json(nlohmann::json &j, const OperationMode &v);
  void from_json(const nlohmann::json &j, OperationMode &v);

  void to_json(nlohmann::json &j, const TextCorrectionMode &v);
  void from_json(const nlohmann::json &j, TextCorrectionMode &v);

  void to_json(nlohmann::json &j, const Language &v);
  void from_json(const nlohmann::json &j, Language &v);

  void to_json(nlohmann::json &j, const ContentPurpose &v);
  void from_json(const nlohmann::json &j, ContentPurpose &v);

  void to_json(nlohmann::json &j, const GuardVerdict &v);
  void from_json(const nlohmann::json &j, GuardVerdict &v);

  void to_json(nlohmann::json &j, const IndicatorKind &v);
  void from_json(const nlohmann::json &j, IndicatorKind &v);

  void to_json(nlohmann::json &j, const SuppressionScope &v);
  void from_json(const nlohmann::json &j, SuppressionScope &v);

  void to_json(nlohmann::json &j, const ControlCommandType &v);
  void from_json(const nlohmann::json &j, ControlCommandType &v);

  void to_json(nlohmann::json &j, const FocusContext &v);
  void from_json(const nlohmann::json &j, FocusContext &v);

  void to_json(nlohmann::json &j, const KeyStrokeEvent &v);
  void from_json(const nlohmann::json &j, KeyStrokeEvent &v);

  void to_json(nlohmann::json &j, const LayoutProfile &v);
  void from_json(const nlohmann::json &j, LayoutProfile &v);

  void to_json(nlohmann::json &j, const DaemonConfig &v);
  void from_json(const nlohmann::json &j, DaemonConfig &v);

  void to_json(nlohmann::json &j, const DecisionEvent &v);
  void from_json(const nlohmann::json &j, DecisionEvent &v);

  void to_json(nlohmann::json &j, const ControlCommand &v);
  void from_json(const nlohmann::json &j, ControlCommand &v);

  void to_json(nlohmann::json &j, const DaemonIndicatorState &v);
  void from_json(const nlohmann::json &j, DaemonIndicatorState &v);

} // namespace autolayout::protocol
