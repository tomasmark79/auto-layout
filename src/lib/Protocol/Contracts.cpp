#include "AutoLayoutLib/Protocol/Contracts.hpp"

#include <stdexcept>

namespace autolayout::protocol {

  namespace {

    template <typename EnumT>
    EnumT parseEnum(const std::string &raw,
                    std::initializer_list<std::pair<const char *, EnumT>> table,
                    std::string_view typeName) {
      for (const auto &[name, value] : table) {
        if (raw == name) {
          return value;
        }
      }
      throw std::invalid_argument("Unknown " + std::string(typeName) + ": " + raw);
    }

  } // namespace

  std::string_view toString(OperationMode mode) noexcept {
    switch (mode) {
    case OperationMode::Shadow: return "shadow";
    case OperationMode::Assist: return "assist";
    case OperationMode::Auto: return "auto";
    }
    return "shadow";
  }

  std::string_view toString(TextCorrectionMode mode) noexcept {
    switch (mode) {
    case TextCorrectionMode::Off: return "off";
    case TextCorrectionMode::MismatchOnly: return "mismatch_only";
    case TextCorrectionMode::Full: return "full";
    }
    return "mismatch_only";
  }

  std::string_view toString(Language lang) noexcept {
    switch (lang) {
    case Language::Unknown: return "unknown";
    case Language::En: return "en";
    case Language::Cz: return "cz";
    }
    return "unknown";
  }

  std::string_view toString(ContentPurpose purpose) noexcept {
    switch (purpose) {
    case ContentPurpose::Normal: return "normal";
    case ContentPurpose::Password: return "password";
    case ContentPurpose::Pin: return "pin";
    case ContentPurpose::Terminal: return "terminal";
    case ContentPurpose::Code: return "code";
    case ContentPurpose::Url: return "url";
    case ContentPurpose::Email: return "email";
    case ContentPurpose::Number: return "number";
    }
    return "normal";
  }

  std::string_view toString(GuardVerdict verdict) noexcept {
    switch (verdict) {
    case GuardVerdict::Allow: return "allow";
    case GuardVerdict::BlockSensitiveField: return "block_sensitive_field";
    case GuardVerdict::BlockTechnicalToken: return "block_technical_token";
    case GuardVerdict::BlockAmbiguousShort: return "block_ambiguous_short";
    case GuardVerdict::BlockPaused: return "block_paused";
    case GuardVerdict::BlockAppSuppressed: return "block_app_suppressed";
    }
    return "allow";
  }

  std::string_view toString(IndicatorKind kind) noexcept {
    switch (kind) {
    case IndicatorKind::Active: return "active";
    case IndicatorKind::GuardBypassed: return "guard_bypassed";
    case IndicatorKind::AppSuppressed: return "app_suppressed";
    case IndicatorKind::Paused: return "paused";
    }
    return "active";
  }

  std::string_view toString(SuppressionScope scope) noexcept {
    switch (scope) {
    case SuppressionScope::Session: return "session";
    case SuppressionScope::Persistent: return "persistent";
    }
    return "session";
  }

  std::string_view toString(ControlCommandType type) noexcept {
    switch (type) {
    case ControlCommandType::Pause: return "pause";
    case ControlCommandType::Resume: return "resume";
    case ControlCommandType::ToggleKillSwitch: return "toggle_kill_switch";
    case ControlCommandType::SuppressApp: return "suppress_app";
    case ControlCommandType::UnsuppressApp: return "unsuppress_app";
    case ControlCommandType::UndoLast: return "undo_last";
    case ControlCommandType::SetMode: return "set_mode";
    case ControlCommandType::GetStatus: return "get_status";
    }
    return "get_status";
  }

  void to_json(nlohmann::json &j, const OperationMode &v) { j = toString(v); }

  void from_json(const nlohmann::json &j, OperationMode &v) {
    v = parseEnum<OperationMode>(j.get<std::string>(),
                                 {{"shadow", OperationMode::Shadow},
                                  {"assist", OperationMode::Assist},
                                  {"auto", OperationMode::Auto}},
                                 "OperationMode");
  }

  void to_json(nlohmann::json &j, const TextCorrectionMode &v) { j = toString(v); }

  void from_json(const nlohmann::json &j, TextCorrectionMode &v) {
    v = parseEnum<TextCorrectionMode>(j.get<std::string>(),
                                      {{"off", TextCorrectionMode::Off},
                                       {"mismatch_only", TextCorrectionMode::MismatchOnly},
                                       {"full", TextCorrectionMode::Full}},
                                      "TextCorrectionMode");
  }

  void to_json(nlohmann::json &j, const Language &v) { j = toString(v); }

  void from_json(const nlohmann::json &j, Language &v) {
    v = parseEnum<Language>(
        j.get<std::string>(),
        {{"unknown", Language::Unknown}, {"en", Language::En}, {"cz", Language::Cz}}, "Language");
  }

  void to_json(nlohmann::json &j, const ContentPurpose &v) { j = toString(v); }

  void from_json(const nlohmann::json &j, ContentPurpose &v) {
    v = parseEnum<ContentPurpose>(j.get<std::string>(),
                                  {{"normal", ContentPurpose::Normal},
                                   {"password", ContentPurpose::Password},
                                   {"pin", ContentPurpose::Pin},
                                   {"terminal", ContentPurpose::Terminal},
                                   {"code", ContentPurpose::Code},
                                   {"url", ContentPurpose::Url},
                                   {"email", ContentPurpose::Email},
                                   {"number", ContentPurpose::Number}},
                                  "ContentPurpose");
  }

  void to_json(nlohmann::json &j, const GuardVerdict &v) { j = toString(v); }

  void from_json(const nlohmann::json &j, GuardVerdict &v) {
    v = parseEnum<GuardVerdict>(j.get<std::string>(),
                                {{"allow", GuardVerdict::Allow},
                                 {"block_sensitive_field", GuardVerdict::BlockSensitiveField},
                                 {"block_technical_token", GuardVerdict::BlockTechnicalToken},
                                 {"block_ambiguous_short", GuardVerdict::BlockAmbiguousShort},
                                 {"block_paused", GuardVerdict::BlockPaused},
                                 {"block_app_suppressed", GuardVerdict::BlockAppSuppressed}},
                                "GuardVerdict");
  }

  void to_json(nlohmann::json &j, const IndicatorKind &v) { j = toString(v); }

  void from_json(const nlohmann::json &j, IndicatorKind &v) {
    v = parseEnum<IndicatorKind>(j.get<std::string>(),
                                 {{"active", IndicatorKind::Active},
                                  {"guard_bypassed", IndicatorKind::GuardBypassed},
                                  {"app_suppressed", IndicatorKind::AppSuppressed},
                                  {"paused", IndicatorKind::Paused}},
                                 "IndicatorKind");
  }

  void to_json(nlohmann::json &j, const SuppressionScope &v) { j = toString(v); }

  void from_json(const nlohmann::json &j, SuppressionScope &v) {
    v = parseEnum<SuppressionScope>(
        j.get<std::string>(),
        {{"session", SuppressionScope::Session}, {"persistent", SuppressionScope::Persistent}},
        "SuppressionScope");
  }

  void to_json(nlohmann::json &j, const ControlCommandType &v) { j = toString(v); }

  void from_json(const nlohmann::json &j, ControlCommandType &v) {
    v = parseEnum<ControlCommandType>(j.get<std::string>(),
                                      {{"pause", ControlCommandType::Pause},
                                       {"resume", ControlCommandType::Resume},
                                       {"toggle_kill_switch", ControlCommandType::ToggleKillSwitch},
                                       {"suppress_app", ControlCommandType::SuppressApp},
                                       {"unsuppress_app", ControlCommandType::UnsuppressApp},
                                       {"undo_last", ControlCommandType::UndoLast},
                                       {"set_mode", ControlCommandType::SetMode},
                                       {"get_status", ControlCommandType::GetStatus}},
                                      "ControlCommandType");
  }

  void to_json(nlohmann::json &j, const FocusContext &v) {
    j = nlohmann::json{
        {"app_id", v.appId},
        {"window_title", v.windowTitle},
        {"purpose", v.purpose},
        {"window_id", v.windowId},
    };
  }

  void from_json(const nlohmann::json &j, FocusContext &v) {
    v.appId = j.value("app_id", "");
    v.windowTitle = j.value("window_title", "");
    v.purpose = j.value("purpose", ContentPurpose::Normal);
    v.windowId = j.value("window_id", "");
  }

  void to_json(nlohmann::json &j, const KeyStrokeEvent &v) {
    j = nlohmann::json{
        {"scancode", v.scancode}, {"keysym", v.keysym},
        {"utf8", v.utf8},         {"ctrl", v.ctrl},
        {"alt", v.alt},           {"super", v.super},
        {"shift", v.shift},       {"timestamp_ms", v.timestampMs},
    };
  }

  void from_json(const nlohmann::json &j, KeyStrokeEvent &v) {
    v.scancode = j.value("scancode", std::uint32_t{0});
    v.keysym = j.value("keysym", std::uint32_t{0});
    v.utf8 = j.value("utf8", "");
    v.ctrl = j.value("ctrl", false);
    v.alt = j.value("alt", false);
    v.super = j.value("super", false);
    v.shift = j.value("shift", false);
    v.timestampMs = j.value("timestamp_ms", std::uint64_t{0});
  }

  void to_json(nlohmann::json &j, const LayoutProfile &v) {
    j = nlohmann::json{
        {"id", v.id},
        {"xkb_layout", v.xkbLayout},
        {"xkb_variant", v.xkbVariant},
        {"display_name", v.displayName},
        {"is_qwerty", v.isQwerty},
        {"us_to_local", v.usToLocal},
        {"ralt_diacritics", v.raltDiacritics},
    };
  }

  void from_json(const nlohmann::json &j, LayoutProfile &v) {
    v.id = j.at("id").get<std::string>();
    v.xkbLayout = j.at("xkb_layout").get<std::string>();
    v.xkbVariant = j.value("xkb_variant", "");
    v.displayName = j.value("display_name", v.id);
    v.isQwerty = j.value("is_qwerty", true);
    v.usToLocal = j.value("us_to_local", std::map<std::string, std::string>{});
    v.raltDiacritics = j.value("ralt_diacritics", std::map<std::string, std::string>{});
  }

  void to_json(nlohmann::json &j, const DaemonConfig &v) {
    j = nlohmann::json{
        {"mode", v.mode},
        {"offline_only", v.offlineOnly},
        {"text_correction", v.textCorrection},
        {"en_layout", v.enLayout},
        {"cz_layout_profile", v.czLayoutProfile},
        {"pause_default_minutes", v.pauseDefaultMinutes},
        {"kill_switch_shortcut", v.killSwitchShortcut},
        {"external_provider_enabled", v.externalProviderEnabled},
        {"max_egress_context_words", v.maxEgressContextWords},
        {"persistent_blocked_apps", v.persistentBlockedApps},
    };
  }

  void from_json(const nlohmann::json &j, DaemonConfig &v) {
    v.mode = j.value("mode", OperationMode::Shadow);
    v.offlineOnly = j.value("offline_only", true);
    v.textCorrection = j.value("text_correction", TextCorrectionMode::MismatchOnly);
    v.enLayout = j.value("en_layout", "us");
    v.czLayoutProfile = j.value("cz_layout_profile", "czenglish");
    v.pauseDefaultMinutes = j.value("pause_default_minutes", std::uint32_t{10});
    v.killSwitchShortcut = j.value("kill_switch_shortcut", "");
    v.externalProviderEnabled = j.value("external_provider_enabled", false);
    v.maxEgressContextWords = j.value("max_egress_context_words", std::size_t{6});
    v.persistentBlockedApps = j.value("persistent_blocked_apps", std::vector<std::string>{});
  }

  void to_json(nlohmann::json &j, const DecisionEvent &v) {
    j = nlohmann::json{
        {"tx_id", v.txId},
        {"generation_id", v.generationId},
        {"token", v.token},
        {"delimiter", v.delimiter},
        {"detected_lang", v.detectedLang},
        {"active_layout", v.activeLayout},
        {"target_layout", v.targetLayout},
        {"confidence", v.confidence},
        {"guard_verdict", v.guardVerdict},
        {"reason_features", v.reasonFeatures},
        {"planned_edit",
         v.plannedEdit.has_value() ? nlohmann::json(*v.plannedEdit) : nlohmann::json(nullptr)},
        {"mode", v.mode},
    };
  }

  void from_json(const nlohmann::json &j, DecisionEvent &v) {
    v.txId = j.value("tx_id", std::uint64_t{0});
    v.generationId = j.value("generation_id", std::uint64_t{0});
    v.token = j.value("token", "");
    v.delimiter = j.value("delimiter", "");
    v.detectedLang = j.value("detected_lang", Language::Unknown);
    v.activeLayout = j.value("active_layout", "");
    v.targetLayout = j.value("target_layout", "");
    v.confidence = j.value("confidence", 0.0);
    v.guardVerdict = j.value("guard_verdict", GuardVerdict::Allow);
    v.reasonFeatures = j.value("reason_features", std::vector<std::string>{});
    if (j.contains("planned_edit") && !j["planned_edit"].is_null()) {
      v.plannedEdit = j["planned_edit"].get<std::string>();
    } else {
      v.plannedEdit.reset();
    }
    v.mode = j.value("mode", OperationMode::Shadow);
  }

  void to_json(nlohmann::json &j, const ControlCommand &v) {
    j = nlohmann::json{
        {"type", v.type},
        {"duration_seconds", v.durationSeconds.has_value() ? nlohmann::json(*v.durationSeconds)
                                                           : nlohmann::json(nullptr)},
        {"scope", v.scope.has_value() ? nlohmann::json(*v.scope) : nlohmann::json(nullptr)},
        {"app_id", v.appId.has_value() ? nlohmann::json(*v.appId) : nlohmann::json(nullptr)},
        {"mode", v.mode.has_value() ? nlohmann::json(*v.mode) : nlohmann::json(nullptr)},
    };
  }

  void from_json(const nlohmann::json &j, ControlCommand &v) {
    v.type = j.at("type").get<ControlCommandType>();
    if (j.contains("duration_seconds") && !j["duration_seconds"].is_null()) {
      v.durationSeconds = j["duration_seconds"].get<std::uint64_t>();
    } else {
      v.durationSeconds.reset();
    }
    if (j.contains("scope") && !j["scope"].is_null()) {
      v.scope = j["scope"].get<SuppressionScope>();
    } else {
      v.scope.reset();
    }
    if (j.contains("app_id") && !j["app_id"].is_null()) {
      v.appId = j["app_id"].get<std::string>();
    } else {
      v.appId.reset();
    }
    if (j.contains("mode") && !j["mode"].is_null()) {
      v.mode = j["mode"].get<OperationMode>();
    } else {
      v.mode.reset();
    }
  }

  void to_json(nlohmann::json &j, const DaemonIndicatorState &v) {
    j = nlohmann::json{
        {"kind", v.kind},
        {"mode", v.mode},
        {"detected_lang", v.detectedLang},
        {"active_layout", v.activeLayout},
        {"bypass_reason",
         v.bypassReason.has_value() ? nlohmann::json(*v.bypassReason) : nlohmann::json(nullptr)},
        {"suppression_scope", v.suppressionScope.has_value() ? nlohmann::json(*v.suppressionScope)
                                                             : nlohmann::json(nullptr)},
        {"remaining_pause_seconds", v.remainingPauseSeconds.has_value()
                                        ? nlohmann::json(*v.remainingPauseSeconds)
                                        : nlohmann::json(nullptr)},
        {"offline_only", v.offlineOnly},
    };
  }

  void from_json(const nlohmann::json &j, DaemonIndicatorState &v) {
    v.kind = j.value("kind", IndicatorKind::Active);
    v.mode = j.value("mode", OperationMode::Shadow);
    v.detectedLang = j.value("detected_lang", Language::Unknown);
    v.activeLayout = j.value("active_layout", "us");
    if (j.contains("bypass_reason") && !j["bypass_reason"].is_null()) {
      v.bypassReason = j["bypass_reason"].get<GuardVerdict>();
    } else {
      v.bypassReason.reset();
    }
    if (j.contains("suppression_scope") && !j["suppression_scope"].is_null()) {
      v.suppressionScope = j["suppression_scope"].get<SuppressionScope>();
    } else {
      v.suppressionScope.reset();
    }
    if (j.contains("remaining_pause_seconds") && !j["remaining_pause_seconds"].is_null()) {
      v.remainingPauseSeconds = j["remaining_pause_seconds"].get<std::uint64_t>();
    } else {
      v.remainingPauseSeconds.reset();
    }
    v.offlineOnly = j.value("offline_only", true);
  }

} // namespace autolayout::protocol
