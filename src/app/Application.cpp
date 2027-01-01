#include <AutoLayoutLib/Adapters/EvdevShadowCapture.hpp>
#include <AutoLayoutLib/Adapters/UmbrielAdapter.hpp>
#include <AutoLayoutLib/Adapters/WtypeTextInjector.hpp>
#include <AutoLayoutLib/AutoLayoutLib.hpp>
#include <AutoLayoutLib/Core/Corrector.hpp>
#include <AutoLayoutLib/Core/Estimator.hpp>
#include <AutoLayoutLib/Core/Fsm.hpp>
#include <AutoLayoutLib/Core/LayoutMap.hpp>
#include <AutoLayoutLib/Protocol/Contracts.hpp>
#include <Utils/UtilsFactory.hpp>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cxxopts.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <nlohmann/json.hpp>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#include <emscripten/version.h>
#endif

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <AutoLayoutLib/Adapters/Win32Adapter.hpp>
#include <windows.h>
#endif

namespace {

  const std::string appName = "auto-layout";
  const std::string NA = "[Not Found]";

  std::atomic<bool> gStopSignal{false};

  void handleStopSignal(int /*sig*/) { gStopSignal.store(true); }

  std::size_t utf8CodepointLength(unsigned char lead) noexcept {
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

  std::filesystem::path executableDirectory() {
#if defined(_WIN32)
    wchar_t buf[1024]{};
    const DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    if (len > 0 && len < std::size(buf)) {
      return std::filesystem::path(buf).parent_path();
    }
#endif
    return {};
  }

  std::optional<nlohmann::json> tryLoadJsonFromCandidates(const std::string &relativePath,
                                                          const std::string &assetsDir) {
    std::vector<std::filesystem::path> candidates = {
        std::filesystem::path(assetsDir) / relativePath,
        std::filesystem::current_path() / "assets" / relativePath,
        std::filesystem::current_path() / relativePath,
    };
    if (const auto exeDir = executableDirectory(); !exeDir.empty()) {
      candidates.push_back(exeDir / "assets" / relativePath);
      candidates.push_back(exeDir / relativePath);
    }
    for (const auto &path : candidates) {
      if (std::filesystem::exists(path)) {
        std::ifstream file(path);
        if (file.is_open()) {
          nlohmann::json j;
          file >> j;
          return j;
        }
      }
    }
    return std::nullopt;
  }

  struct LoadedEstimator {
    autolayout::core::LanguageLayoutEstimator estimator;
    std::size_t lexiconEntries{0};
    std::string dictSource;
  };

  std::string normalizeLayoutAlias(std::string_view raw) {
    if (raw == "cz" || raw == "czenglish" || raw == "cze") {
      return "cze";
    }
    if (raw == "en" || raw == "us") {
      return "us";
    }
    return {};
  }

  LoadedEstimator
      loadEstimator(const std::shared_ptr<autolayout::assets::IAssetManager> &assetManager) {
    const std::string assetsDir = assetManager ? assetManager->getAssetsPath().string() : "assets";

    auto layoutProfile = autolayout::core::LayoutMap::makeCzenglishProfile();
    if (const auto layoutJson = tryLoadJsonFromCandidates("layouts/czenglish.json", assetsDir)) {
      layoutProfile = layoutJson->get<autolayout::protocol::LayoutProfile>();
    }

    auto lexicon = autolayout::core::LexiconData::makeBuiltinMinimal();
    if (const auto lexJson = tryLoadJsonFromCandidates("lang/cz_en_lexicon.json", assetsDir)) {
      lexicon = autolayout::core::LexiconData::fromJson(*lexJson);
    }

    std::string dictSource = "builtin";
    std::vector<std::filesystem::path> dictCandidates;
    if (const char *envDir = std::getenv("AUTO_LAYOUT_DICT_DIR");
        envDir != nullptr && envDir[0] != '\0') {
      dictCandidates.emplace_back(envDir);
    }
    dictCandidates.emplace_back(std::filesystem::path(assetsDir) / "dicts");
    if (const auto exeDir = executableDirectory(); !exeDir.empty()) {
      dictCandidates.emplace_back(exeDir / "assets" / "dicts");
    }
    dictCandidates.emplace_back(std::filesystem::current_path() / "build" / "builddir-debug" /
                                "assets" / "dicts");
    dictCandidates.emplace_back("/run/current-system/sw/share/auto-layout/dicts");

    for (const auto &candidate : dictCandidates) {
      if (std::filesystem::is_directory(candidate) &&
          std::filesystem::exists(candidate / "cz_ascii_to_diacritics.tsv")) {
        lexicon.mergeDictDirectory(candidate);
        dictSource = candidate.string();
        break;
      }
    }

    const std::size_t totalEntries = lexicon.totalEntryCount();
    return LoadedEstimator{
        autolayout::core::LanguageLayoutEstimator(autolayout::core::LayoutMap(layoutProfile), "us",
                                                  std::move(lexicon)),
        totalEntries,
        std::move(dictSource),
    };
  }

  std::vector<autolayout::protocol::DecisionEvent> feedLine(autolayout::core::CoreFsm &fsm,
                                                            const std::string &line) {
    std::vector<autolayout::protocol::DecisionEvent> decisions;
    std::size_t i = 0;
    while (i < line.size()) {
      const std::size_t len =
          std::min(utf8CodepointLength(static_cast<unsigned char>(line[i])), line.size() - i);
      autolayout::protocol::KeyStrokeEvent ev;
      ev.utf8 = line.substr(i, len);
      i += len;
      auto res = fsm.onKeyStroke(ev);
      if (res.decision.has_value()) {
        decisions.push_back(*res.decision);
      }
    }
    autolayout::protocol::KeyStrokeEvent trailingSpace;
    trailingSpace.utf8 = " ";
    auto endRes = fsm.onKeyStroke(trailingSpace);
    if (endRes.decision.has_value()) {
      decisions.push_back(*endRes.decision);
    }
    return decisions;
  }

  void printDecisionPretty(const autolayout::protocol::DecisionEvent &d) {
    using namespace autolayout::protocol;
    std::cout << "  [" << d.token << "] "
              << "lang=" << toString(d.detectedLang) << " (" << d.confidence << ") "
              << "layout=" << d.activeLayout;
    if (d.targetLayout != d.activeLayout) {
      std::cout << "->" << d.targetLayout;
    }
    std::cout << " guard=" << toString(d.guardVerdict);
    if (d.plannedEdit.has_value()) {
      std::cout << " edit=\"" << *d.plannedEdit << "\"";
    }
    if (!d.reasonFeatures.empty()) {
      std::cout << " reasons=[";
      for (std::size_t idx = 0; idx < d.reasonFeatures.size(); ++idx) {
        if (idx > 0) {
          std::cout << ',';
        }
        std::cout << d.reasonFeatures[idx];
      }
      std::cout << ']';
    }
    std::cout << '\n';
  }

  int runShadowRepl(autolayout::core::CoreFsm &fsm, std::size_t lexiconEntries,
                    const std::string &dictSource) {
    using namespace autolayout::protocol;
    bool jsonMode = false;
    std::cout << "AutoLayout Shadow REPL (offline-only, read-only; no text is modified)\n"
              << "Lexicon loaded: " << lexiconEntries << " entries (source: " << dictSource << ")\n"
              << "Commands: :layout <us|cze>, :focus <normal|password|terminal|code>, "
                 ":pause, :resume, :suppress <app>, :json, :status, :help, :quit\n";

    std::string line;
    std::uint64_t tick = 0;
    while (true) {
      std::cout << "\nshadow> " << std::flush;
      if (!std::getline(std::cin, line)) {
        break;
      }
      if (line.empty()) {
        continue;
      }
      if (line == ":quit" || line == ":q") {
        break;
      }
      if (line == ":help") {
        std::cout << "  :layout <us|cze>   Switch simulated active layout\n"
                  << "  :focus <purpose>   normal | password | terminal | code\n"
                  << "  :pause / :resume   Toggle global kill-switch pause\n"
                  << "  :suppress <app>    Suppress app for current session\n"
                  << "  :json              Toggle raw JSON decision output\n"
                  << "  :status            Print current indicator state\n"
                  << "  :quit              Exit REPL\n";
        continue;
      }
      if (line == ":json") {
        jsonMode = !jsonMode;
        std::cout << "  json mode: " << (jsonMode ? "on" : "off") << '\n';
        continue;
      }
      if (line == ":status") {
        std::cout << nlohmann::json(fsm.indicator()).dump(2) << '\n';
        continue;
      }
      if (line == ":pause") {
        fsm.onControlCommand(
            {ControlCommandType::Pause, std::nullopt, std::nullopt, std::nullopt, std::nullopt},
            tick++);
        std::cout << nlohmann::json(fsm.indicator()).dump() << '\n';
        continue;
      }
      if (line == ":resume") {
        fsm.onControlCommand(
            {ControlCommandType::Resume, std::nullopt, std::nullopt, std::nullopt, std::nullopt},
            tick++);
        std::cout << nlohmann::json(fsm.indicator()).dump() << '\n';
        continue;
      }
      if (line.rfind(":layout ", 0) == 0) {
        std::string rawLayout = line.substr(8);
        while (!rawLayout.empty() && (rawLayout.back() == ' ' || rawLayout.back() == '\t')) {
          rawLayout.pop_back();
        }
        const std::string normalized = normalizeLayoutAlias(rawLayout);
        if (normalized.empty()) {
          std::cout << "  unknown layout '" << rawLayout
                    << "' (valid: us, cze / aliases: en, cz, czenglish)\n";
          continue;
        }
        fsm.onLayoutChanged(normalized);
        std::cout << "  active_layout=" << fsm.indicator().activeLayout << '\n';
        if (normalized == "cze") {
          std::cout << "  note: typos like kolib59k / c9l9me happen when active_layout=us\n";
        }
        continue;
      }
      if (line.rfind(":focus ", 0) == 0) {
        const std::string p = line.substr(7);
        ContentPurpose purpose = ContentPurpose::Normal;
        if (p == "password") {
          purpose = ContentPurpose::Password;
        } else if (p == "terminal") {
          purpose = ContentPurpose::Terminal;
        } else if (p == "code") {
          purpose = ContentPurpose::Code;
        }
        fsm.onFocusChanged({"repl", "Shadow REPL", purpose});
        std::cout << "  focus_purpose=" << toString(purpose)
                  << " indicator=" << toString(fsm.indicator().kind) << '\n';
        continue;
      }
      if (line.rfind(":suppress ", 0) == 0) {
        fsm.onControlCommand({ControlCommandType::SuppressApp, std::nullopt,
                              SuppressionScope::Session, line.substr(10), std::nullopt},
                             tick++);
        std::cout << "  suppressed=" << line.substr(10) << '\n';
        continue;
      }

      const auto decisions = feedLine(fsm, line);
      if (decisions.empty()) {
        std::cout << "  (no tokens emitted — indicator=" << toString(fsm.indicator().kind) << ")\n";
        continue;
      }
      for (const auto &d : decisions) {
        if (jsonMode) {
          std::cout << nlohmann::json(d).dump() << '\n';
        } else {
          printDecisionPretty(d);
        }
      }
    }
    return EXIT_SUCCESS;
  }

  int runReplay(autolayout::core::CoreFsm &fsm, const std::string &path) {
    using namespace autolayout::protocol;
    std::string input;
    if (path == "-") {
      std::ostringstream ss;
      ss << std::cin.rdbuf();
      input = ss.str();
    } else {
      std::ifstream file(path);
      if (!file.is_open()) {
        std::cerr << "Failed to open replay file: " << path << '\n';
        return EXIT_FAILURE;
      }
      std::ostringstream ss;
      ss << file.rdbuf();
      input = ss.str();
    }

    nlohmann::json decisionsJson = nlohmann::json::array();
    std::size_t totalTokens = 0;
    std::size_t guardBlocked = 0;
    std::size_t plannedEdits = 0;
    std::size_t plannedSwitches = 0;

    std::istringstream lines(input);
    std::string line;
    while (std::getline(lines, line)) {
      const auto decisions = feedLine(fsm, line);
      for (const auto &d : decisions) {
        ++totalTokens;
        if (d.guardVerdict != GuardVerdict::Allow) {
          ++guardBlocked;
        }
        if (d.plannedEdit.has_value()) {
          ++plannedEdits;
        }
        if (d.targetLayout != d.activeLayout) {
          ++plannedSwitches;
        }
        decisionsJson.push_back(d);
      }
    }

    const nlohmann::json summary = {
        {"total_tokens", totalTokens},   {"guard_blocked", guardBlocked},
        {"planned_edits", plannedEdits}, {"planned_switches", plannedSwitches},
        {"decisions", decisionsJson},
    };
    std::cout << summary.dump(2) << '\n';
    return EXIT_SUCCESS;
  }

  int runShadowUmbriel(autolayout::core::CoreFsm &fsm, const autolayout::core::LayoutMap &layoutMap,
                       std::size_t lexiconEntries, const std::string &dictSource, bool jsonMode) {
#if !defined(__linux__)
    (void)fsm;
    (void)layoutMap;
    (void)lexiconEntries;
    (void)dictSource;
    (void)jsonMode;
    std::cerr << "--shadow-umbriel is only supported on Linux\n";
    return EXIT_FAILURE;
#else
    using namespace autolayout::adapters;
    using namespace autolayout::protocol;

    gStopSignal.store(false);
    std::signal(SIGINT, handleStopSignal);
    std::signal(SIGTERM, handleStopSignal);

    std::mutex fsmMutex;
    UmbrielAdapter umbriel;
    EvdevShadowCapture capture(layoutMap);

    umbriel.onFocusChanged([&](const FocusContext &focus) {
      std::lock_guard<std::mutex> lock(fsmMutex);
      fsm.onFocusChanged(focus);
      std::cout << "[focus] app=" << (focus.appId.empty() ? "<none>" : focus.appId)
                << " purpose=" << toString(focus.purpose)
                << " indicator=" << toString(fsm.indicator().kind) << std::endl;
    });

    umbriel.onLayoutChanged([&](std::string_view layout) {
      std::string prev;
      {
        std::lock_guard<std::mutex> lock(fsmMutex);
        prev = fsm.indicator().activeLayout;
        fsm.onLayoutChanged(layout);
      }
      capture.setActiveLayout(layout);
      std::cout << "[layout] " << prev << " -> " << layout << std::endl;
    });

    capture.onCursorMoved([&]() {
      std::lock_guard<std::mutex> lock(fsmMutex);
      fsm.onCursorMoved();
    });

    capture.onKeyStroke([&](const KeyStrokeEvent &ev) {
      std::lock_guard<std::mutex> lock(fsmMutex);
      // Never process or log characters inside sensitive/terminal/suppressed windows.
      if (fsm.indicator().kind != IndicatorKind::Active) {
        return;
      }
      auto step = fsm.onKeyStroke(ev);
      if (step.decision.has_value()) {
        if (jsonMode) {
          std::cout << nlohmann::json(*step.decision).dump() << std::endl;
        } else {
          printDecisionPretty(*step.decision);
          std::cout << std::flush;
        }
      }
    });

    std::cout << "AutoLayout live Shadow Mode (Umbriel/Wayland, strictly read-only)\n"
              << "Lexicon loaded: " << lexiconEntries << " entries (source: " << dictSource << ")\n"
              << "Press Ctrl+C to stop.\n"
              << std::flush;

    if (!umbriel.start()) {
      std::cerr << "Warning: failed to start 'umbriel subscribe keyboard_layout,windows'\n";
    }
    if (!capture.start()) {
      umbriel.stop();
      std::cerr << "Error: no readable keyboard devices found under /dev/input/event*\n";
      return EXIT_FAILURE;
    }

    const auto devices = capture.openedDevices();
    std::cout << "[capture] listening read-only on " << devices.size() << " keyboard(s):";
    for (const auto &d : devices) {
      std::cout << ' ' << d;
    }
    std::cout << std::endl;

    while (!gStopSignal.load()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    capture.stop();
    umbriel.stop();
    std::cout << "\n[shadow-umbriel] stopped cleanly." << std::endl;
    return EXIT_SUCCESS;
#endif
  }

  int runAutoUmbriel(autolayout::core::CoreFsm &fsm, const autolayout::core::LayoutMap &layoutMap,
                     std::size_t lexiconEntries, const std::string &dictSource, bool noSwitch,
                     autolayout::protocol::TextCorrectionMode textCorrection, bool jsonMode) {
#if !defined(__linux__)
    (void)fsm;
    (void)layoutMap;
    (void)lexiconEntries;
    (void)dictSource;
    (void)noSwitch;
    (void)textCorrection;
    (void)jsonMode;
    std::cerr << "--auto-umbriel is only supported on Linux\n";
    return EXIT_FAILURE;
#else
    using namespace autolayout::adapters;
    using namespace autolayout::core;
    using namespace autolayout::protocol;

    gStopSignal.store(false);
    std::signal(SIGINT, handleStopSignal);
    std::signal(SIGTERM, handleStopSignal);

    std::mutex fsmMutex;
    std::atomic<bool> isInjecting{false};
    std::atomic<std::uint32_t> droppedDuringInject{0};
    std::uint64_t tick = 0;

    UmbrielAdapter umbriel;
    EvdevShadowCapture capture(layoutMap);
    ReverseCorrector corrector;
    WtypeTextInjector injector([&](std::uint64_t expectedGen) {
      return fsm.buffer().generationId() == expectedGen;
    }, &isInjecting);

    umbriel.onFocusChanged([&](const FocusContext &focus) {
      std::lock_guard<std::mutex> lock(fsmMutex);
      fsm.onFocusChanged(focus);
      std::cout << "[focus] app=" << (focus.appId.empty() ? "<none>" : focus.appId)
                << " purpose=" << toString(focus.purpose)
                << " indicator=" << toString(fsm.indicator().kind) << std::endl;
    });

    umbriel.onLayoutChanged([&](std::string_view layout) {
      std::string prev;
      {
        std::lock_guard<std::mutex> lock(fsmMutex);
        prev = fsm.indicator().activeLayout;
        fsm.onLayoutChanged(layout);
      }
      capture.setActiveLayout(layout);
      std::cout << "[layout] " << prev << " -> " << layout << std::endl;
    });

    capture.onCursorMoved([&]() {
      if (isInjecting.load()) {
        return;
      }
      std::lock_guard<std::mutex> lock(fsmMutex);
      fsm.onCursorMoved();
    });

    capture.onKeyStroke([&](const KeyStrokeEvent &ev) {
      // Ignore synthetic events emitted by wtype during correction/undo.
      if (isInjecting.load()) {
        droppedDuringInject.fetch_add(1);
        return;
      }

      std::lock_guard<std::mutex> lock(fsmMutex);
      ++tick;

      // Global kill-switch: Ctrl+Alt+P toggles immediate pause/resume.
      if (ev.ctrl && ev.alt && !ev.super &&
          (ev.utf8 == "p" || ev.utf8 == "P" || ev.scancode == 25U)) {
        ControlCommand cmd;
        cmd.type = ControlCommandType::ToggleKillSwitch;
        fsm.onControlCommand(cmd, tick);
        std::cout << "[kill-switch] indicator=" << toString(fsm.indicator().kind) << std::endl;
        return;
      }

      // Single-step Undo: Alt+Backspace restores the last edited token + previous layout.
      if (ev.alt && !ev.ctrl && !ev.super && ev.keysym == 0xff08U) {
        if (fsm.state() == FsmState::UndoWindow) {
          const bool ok = corrector.applyUndo(fsm, injector, umbriel, tick);
          std::cout << "[undo] " << (ok ? "restored" : "failed")
                    << " layout=" << fsm.indicator().activeLayout << std::endl;
        }
        return;
      }

      // Never process or rewrite inside sensitive, terminal, paused, or suppressed windows.
      if (fsm.indicator().kind != IndicatorKind::Active) {
        return;
      }

      auto step = fsm.onKeyStroke(ev);
      if (!step.decision.has_value()) {
        return;
      }

      DecisionEvent d = *step.decision;
      if (noSwitch) {
        d.targetLayout = d.activeLayout;
      }
      if (textCorrection == TextCorrectionMode::Off) {
        d.plannedEdit.reset();
      } else if (textCorrection == TextCorrectionMode::MismatchOnly && d.plannedEdit.has_value() &&
                 !ReverseCorrector::isPhysicalMismatchDecision(d)) {
        d.plannedEdit.reset();
      }

      const bool canApplyEdit = d.plannedEdit.has_value() && d.confidence >= 0.90;
      const bool canApplySwitch = d.targetLayout != d.activeLayout && d.confidence >= 0.85;
      if (!canApplyEdit) {
        d.plannedEdit.reset();
      }
      const bool shouldApply =
          d.guardVerdict == GuardVerdict::Allow && (canApplyEdit || canApplySwitch);

      if (shouldApply) {
        droppedDuringInject.store(0);
        const auto start = std::chrono::steady_clock::now();
        const auto outcome = corrector.applyDecision(fsm, d, injector, umbriel);
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::steady_clock::now() - start)
                                   .count();
        const auto dropped = droppedDuringInject.load();
        const std::string appNameCur = fsm.focus().appId.empty() ? "<none>" : fsm.focus().appId;
        if (jsonMode) {
          nlohmann::json j = d;
          j["apply_status"] = static_cast<int>(outcome.status);
          j["app"] = appNameCur;
          j["apply_ms"] = elapsedMs;
          j["dropped_keys"] = dropped;
          std::cout << j.dump() << std::endl;
        } else if (outcome.status == CorrectionStatus::Applied) {
          std::cout << "[applied] \"" << d.token << "\"";
          if (d.plannedEdit.has_value()) {
            std::cout << " -> \"" << *d.plannedEdit << "\"";
          }
          if (d.targetLayout != d.activeLayout) {
            std::cout << " layout=" << d.activeLayout << "->" << d.targetLayout;
          }
          std::cout << " app=" << appNameCur << " ms=" << elapsedMs;
          if (dropped > 0) {
            std::cout << " [WARN: dropped_keys=" << dropped << "]";
          }
          std::cout << " (Alt+Backspace = Undo)" << std::endl;
        } else if (outcome.status == CorrectionStatus::AbortedRace) {
          std::cout << "[aborted-race] \"" << d.token << "\" app=" << appNameCur
                    << " ms=" << elapsedMs << std::endl;
        } else if (outcome.status == CorrectionStatus::LayoutSwitchFailed) {
          std::cout << "[layout-switch-failed] \"" << d.token << "\" target=" << d.targetLayout
                    << " app=" << appNameCur << " ms=" << elapsedMs << std::endl;
        }
      } else if (jsonMode) {
        std::cout << nlohmann::json(d).dump() << std::endl;
      }
    });

    std::cout
        << "AutoLayout live Phase 2 AUTO Mode (Umbriel/Wayland)\n"
        << "Lexicon loaded: " << lexiconEntries << " entries (source: " << dictSource << ")\n"
        << "Layout switching: " << (noSwitch ? "DISABLED (--no-switch)" : "ENABLED (us <-> cze)")
        << "\n"
        << "Text correction: "
        << (textCorrection == TextCorrectionMode::Off
                ? "DISABLED (--layout-only)"
                : (textCorrection == TextCorrectionMode::MismatchOnly
                       ? "MISMATCH-ONLY (default; physical layout typos only)"
                       : "FULL (--enable-text-edits)"))
        << "\n"
        << "Shortcuts: Alt+Backspace = 1-step Undo | Ctrl+Alt+P = Kill-switch | Ctrl+C = Quit\n"
        << std::flush;

    if (!umbriel.start()) {
      std::cerr << "Warning: failed to start 'umbriel subscribe keyboard_layout,windows'\n";
    }
    if (!capture.start()) {
      umbriel.stop();
      std::cerr << "Error: no readable keyboard devices found under /dev/input/event*\n";
      return EXIT_FAILURE;
    }

    const auto devices = capture.openedDevices();
    std::cout << "[capture] listening on " << devices.size() << " keyboard(s):";
    for (const auto &d : devices) {
      std::cout << ' ' << d;
    }
    std::cout << std::endl;

    while (!gStopSignal.load()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    capture.stop();
    umbriel.stop();
    std::cout << "\n[auto-umbriel] stopped cleanly." << std::endl;
    return EXIT_SUCCESS;
#endif
  }

  struct TrayLogRedirect {
    std::ofstream file;
    std::streambuf *oldCout{nullptr};
    std::streambuf *oldCerr{nullptr};

    explicit TrayLogRedirect(bool enable) {
      if (!enable) {
        return;
      }
      const auto exeDir = executableDirectory();
      const auto logPath =
          exeDir.empty() ? std::filesystem::path("auto-layout.log") : (exeDir / "auto-layout.log");
      file.open(logPath, std::ios::out | std::ios::app);
      if (file.is_open()) {
        oldCout = std::cout.rdbuf(file.rdbuf());
        oldCerr = std::cerr.rdbuf(file.rdbuf());
      }
    }

    ~TrayLogRedirect() {
      if (oldCout != nullptr) {
        std::cout.rdbuf(oldCout);
      }
      if (oldCerr != nullptr) {
        std::cerr.rdbuf(oldCerr);
      }
    }
  };

  std::string formatOptionalHkl(const std::optional<std::uint64_t> &hkl) {
    if (!hkl.has_value()) {
      return "<none>";
    }
    std::ostringstream oss;
    oss << "0x" << std::hex << *hkl;
    return oss.str();
  }

  int runShadowWindows(autolayout::core::CoreFsm &fsm, std::size_t lexiconEntries,
                       const std::string &dictSource, bool jsonMode, bool enableTray) {
#if !defined(_WIN32)
    (void)fsm;
    (void)lexiconEntries;
    (void)dictSource;
    (void)jsonMode;
    (void)enableTray;
    std::cerr << "--shadow-windows is only supported on Windows\n";
    return EXIT_FAILURE;
#else
    using namespace autolayout::adapters;
    using namespace autolayout::protocol;

    TrayLogRedirect logRedirect(enableTray);
    gStopSignal.store(false);
    std::signal(SIGINT, handleStopSignal);
    std::signal(SIGTERM, handleStopSignal);

    std::mutex fsmMutex;
    std::uint64_t tick = 0;

    Win32LayoutBackend layoutBackend;
    Win32ContextProvider contextProvider;
    Win32InputCapture capture;

    layoutBackend.refreshLayouts();

    contextProvider.onFocusChanged([&](const FocusContext &focus) {
      std::lock_guard<std::mutex> lock(fsmMutex);
      fsm.onFocusChanged(focus);
      std::cout << "[focus] app=" << (focus.appId.empty() ? "<none>" : focus.appId)
                << " purpose=" << toString(focus.purpose)
                << " indicator=" << toString(fsm.indicator().kind) << std::endl;
    });

    layoutBackend.onLayoutChanged([&](std::string_view layout) {
      std::string prev;
      {
        std::lock_guard<std::mutex> lock(fsmMutex);
        prev = fsm.indicator().activeLayout;
        fsm.onLayoutChanged(layout);
      }
      std::cout << "[layout] " << prev << " -> " << layout << std::endl;
    });

    capture.onCursorMoved([&]() {
      std::lock_guard<std::mutex> lock(fsmMutex);
      fsm.onCursorMoved();
    });

    capture.onExternalPaste([&]() {
      std::lock_guard<std::mutex> lock(fsmMutex);
      fsm.onExternalPaste();
    });

    capture.onKillSwitchToggle([&]() {
      std::lock_guard<std::mutex> lock(fsmMutex);
      ControlCommand cmd;
      cmd.type = ControlCommandType::ToggleKillSwitch;
      fsm.onControlCommand(cmd, ++tick);
      std::cout << "[kill-switch] indicator=" << toString(fsm.indicator().kind) << std::endl;
    });

    capture.onKeyStroke([&](const KeyStrokeEvent &ev) {
      std::lock_guard<std::mutex> lock(fsmMutex);
      ++tick;
      auto step = fsm.onKeyStroke(ev);
      if (!step.decision.has_value()) {
        return;
      }
      if (jsonMode) {
        std::cout << nlohmann::json(*step.decision).dump() << std::endl;
      } else {
        printDecisionPretty(*step.decision);
      }
    });

    std::cout << "AutoLayout live Shadow Mode (Windows, strictly read-only)\n"
              << "Lexicon loaded: " << lexiconEntries << " entries (source: " << dictSource << ")\n"
              << "Czech target: first Czech keyboard in order"
              << (layoutBackend.czHkl().has_value() ? " (detected)" : " (NOT FOUND)")
              << " czHkl=" << formatOptionalHkl(layoutBackend.czHkl())
              << " enHkl=" << formatOptionalHkl(layoutBackend.enHkl()) << "\n"
              << "Shortcuts: Ctrl+Alt+P = Kill-switch | Ctrl+C = Quit\n"
              << std::flush;

    if (!capture.start()) {
      std::cerr << "Error: failed to install WH_KEYBOARD_LL hook\n";
      return EXIT_FAILURE;
    }

    capture.runMessageLoop(gStopSignal, enableTray, [&]() {
      contextProvider.pollFocus();
      layoutBackend.pollLayout();
    }, [&]() {
      std::lock_guard<std::mutex> lock(fsmMutex);
      return "AutoLayout Shadow [" + std::string(toString(fsm.indicator().kind)) + "] " +
             fsm.indicator().activeLayout;
    }, [&]() {
      std::lock_guard<std::mutex> lock(fsmMutex);
      ControlCommand cmd;
      cmd.type = ControlCommandType::ToggleKillSwitch;
      fsm.onControlCommand(cmd, ++tick);
    });

    capture.stop();
    std::cout << "\n[shadow-windows] stopped cleanly." << std::endl;
    return EXIT_SUCCESS;
#endif
  }

  int runAutoWindows(autolayout::core::CoreFsm &fsm, std::size_t lexiconEntries,
                     const std::string &dictSource, bool noSwitch,
                     autolayout::protocol::TextCorrectionMode textCorrection, bool jsonMode,
                     bool enableTray) {
#if !defined(_WIN32)
    (void)fsm;
    (void)lexiconEntries;
    (void)dictSource;
    (void)noSwitch;
    (void)textCorrection;
    (void)jsonMode;
    (void)enableTray;
    std::cerr << "--auto-windows is only supported on Windows\n";
    return EXIT_FAILURE;
#else
    using namespace autolayout::adapters;
    using namespace autolayout::core;
    using namespace autolayout::protocol;

    TrayLogRedirect logRedirect(enableTray);
    gStopSignal.store(false);
    std::signal(SIGINT, handleStopSignal);
    std::signal(SIGTERM, handleStopSignal);

    std::mutex fsmMutex;
    std::uint64_t tick = 0;

    Win32LayoutBackend layoutBackend;
    Win32ContextProvider contextProvider;
    Win32InputCapture capture;
    ReverseCorrector corrector;
    Win32TextInjector injector([&]() { return fsm.buffer().generationId(); });

    layoutBackend.refreshLayouts();

    contextProvider.onFocusChanged([&](const FocusContext &focus) {
      std::lock_guard<std::mutex> lock(fsmMutex);
      fsm.onFocusChanged(focus);
      std::cout << "[focus] app=" << (focus.appId.empty() ? "<none>" : focus.appId)
                << " purpose=" << toString(focus.purpose)
                << " indicator=" << toString(fsm.indicator().kind) << std::endl;
    });

    layoutBackend.onLayoutChanged([&](std::string_view layout) {
      std::string prev;
      {
        std::lock_guard<std::mutex> lock(fsmMutex);
        prev = fsm.indicator().activeLayout;
        fsm.onLayoutChanged(layout);
      }
      std::cout << "[layout] " << prev << " -> " << layout << std::endl;
    });

    capture.onCursorMoved([&]() {
      std::lock_guard<std::mutex> lock(fsmMutex);
      fsm.onCursorMoved();
    });

    capture.onExternalPaste([&]() {
      std::lock_guard<std::mutex> lock(fsmMutex);
      fsm.onExternalPaste();
    });

    capture.onKillSwitchToggle([&]() {
      std::lock_guard<std::mutex> lock(fsmMutex);
      ControlCommand cmd;
      cmd.type = ControlCommandType::ToggleKillSwitch;
      fsm.onControlCommand(cmd, ++tick);
      std::cout << "[kill-switch] indicator=" << toString(fsm.indicator().kind) << std::endl;
    });

    capture.onUndoRequested([&]() {
      std::lock_guard<std::mutex> lock(fsmMutex);
      if (fsm.state() == FsmState::UndoWindow) {
        const bool ok = corrector.applyUndo(fsm, injector, layoutBackend, ++tick);
        std::cout << "[undo] " << (ok ? "restored" : "failed")
                  << " layout=" << fsm.indicator().activeLayout << std::endl;
      }
    });

    capture.onKeyStroke([&](const KeyStrokeEvent &ev) {
      std::lock_guard<std::mutex> lock(fsmMutex);
      ++tick;

      if (fsm.indicator().kind != IndicatorKind::Active) {
        return;
      }

      auto step = fsm.onKeyStroke(ev);
      if (!step.decision.has_value()) {
        return;
      }

      DecisionEvent d = *step.decision;
      if (noSwitch) {
        d.targetLayout = d.activeLayout;
      }
      if (textCorrection == TextCorrectionMode::Off) {
        d.plannedEdit.reset();
      } else if (textCorrection == TextCorrectionMode::MismatchOnly && d.plannedEdit.has_value() &&
                 !ReverseCorrector::isPhysicalMismatchDecision(d)) {
        d.plannedEdit.reset();
      }

      const bool canApplyEdit = d.plannedEdit.has_value() && d.confidence >= 0.90;
      const bool canApplySwitch = d.targetLayout != d.activeLayout && d.confidence >= 0.85;
      if (!canApplyEdit) {
        d.plannedEdit.reset();
      }
      const bool shouldApply =
          d.guardVerdict == GuardVerdict::Allow && (canApplyEdit || canApplySwitch);

      if (shouldApply) {
        const auto outcome = corrector.applyDecision(fsm, d, injector, layoutBackend);
        if (jsonMode) {
          nlohmann::json j = d;
          j["apply_status"] = static_cast<int>(outcome.status);
          std::cout << j.dump() << std::endl;
        } else if (outcome.status == CorrectionStatus::Applied) {
          std::cout << "[applied] \"" << d.token << "\"";
          if (d.plannedEdit.has_value()) {
            std::cout << " -> \"" << *d.plannedEdit << "\"";
          }
          if (d.targetLayout != d.activeLayout) {
            std::cout << " layout=" << d.activeLayout << "->" << d.targetLayout;
          }
          std::cout << " (Alt+Backspace = Undo)" << std::endl;
        } else if (outcome.status == CorrectionStatus::AbortedRace) {
          std::cout << "[aborted-race] \"" << d.token << "\"" << std::endl;
        } else if (outcome.status == CorrectionStatus::LayoutSwitchFailed) {
          std::cout << "[layout-switch-failed] \"" << d.token << "\" target=" << d.targetLayout
                    << std::endl;
        }
      } else if (jsonMode) {
        std::cout << nlohmann::json(d).dump() << std::endl;
      }
    });

    std::cout
        << "AutoLayout live Phase 2 AUTO Mode (Windows)\n"
        << "Lexicon loaded: " << lexiconEntries << " entries (source: " << dictSource << ")\n"
        << "Layout switching: " << (noSwitch ? "DISABLED (--no-switch)" : "ENABLED (us <-> cze)")
        << "\n"
        << "Text correction: "
        << (textCorrection == TextCorrectionMode::Off
                ? "DISABLED (--layout-only)"
                : (textCorrection == TextCorrectionMode::MismatchOnly
                       ? "MISMATCH-ONLY (default; physical layout typos only)"
                       : "FULL (--enable-text-edits)"))
        << "\n"
        << "Czech target: first Czech keyboard in order"
        << (layoutBackend.czHkl().has_value() ? " (detected)" : " (NOT FOUND)")
        << " czHkl=" << formatOptionalHkl(layoutBackend.czHkl())
        << " enHkl=" << formatOptionalHkl(layoutBackend.enHkl()) << "\n"
        << "Shortcuts: Alt+Backspace = 1-step Undo | Ctrl+Alt+P = Kill-switch | Ctrl+C = Quit\n"
        << std::flush;

    if (!capture.start()) {
      std::cerr << "Error: failed to install WH_KEYBOARD_LL hook\n";
      return EXIT_FAILURE;
    }

    capture.runMessageLoop(gStopSignal, enableTray, [&]() {
      contextProvider.pollFocus();
      layoutBackend.pollLayout();
    }, [&]() {
      std::lock_guard<std::mutex> lock(fsmMutex);
      return "AutoLayout [" + std::string(toString(fsm.indicator().kind)) + "] " +
             fsm.indicator().activeLayout;
    }, [&]() {
      std::lock_guard<std::mutex> lock(fsmMutex);
      ControlCommand cmd;
      cmd.type = ControlCommandType::ToggleKillSwitch;
      fsm.onControlCommand(cmd, ++tick);
    });

    capture.stop();
    std::cout << "\n[auto-windows] stopped cleanly." << std::endl;
    return EXIT_SUCCESS;
#endif
  }

} // namespace

int main(int argc, char **argv) {
  using namespace autolayout;
  using namespace autolayout::logging;
  using namespace autolayout::utils;

#if defined(_WIN32)
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleCP(CP_UTF8);
#endif

  try {
    // ---
    cxxopts::Options options(appName, "AutoLayout C++ Application");
    options.add_options()("h,help", "Print usage");
    options.add_options()("w,write2file", "Write output to file",
                          cxxopts::value<bool>()->default_value("false"));
    options.add_options()("check-config",
                          "Validate default offline configuration and layout profile");
    options.add_options()("status", "Print daemon indicator state as JSON");
    options.add_options()("shadow-repl",
                          "Interactive offline Shadow Mode REPL for testing typing decisions");
    options.add_options()("replay", "Replay text file (or '-' for stdin) in Shadow Mode as JSON",
                          cxxopts::value<std::string>());
    options.add_options()("replay-layout", "Initial layout for --replay (us or cze)",
                          cxxopts::value<std::string>()->default_value("us"));
    options.add_options()("shadow-umbriel",
                          "Live read-only Shadow Mode attached to Umbriel + evdev keyboards");
    options.add_options()(
        "auto-umbriel",
        "Live Auto Mode on Umbriel/Wayland (physical-mismatch edits by default; --layout-only or "
        "--enable-text-edits)");
    options.add_options()("no-switch",
                          "Disable automatic layout switching in --auto-umbriel / --auto-windows");
    options.add_options()(
        "layout-only",
        "Disable all text rewriting in --auto-umbriel / --auto-windows (layout switching only)");
    options.add_options()(
        "only-mismatch",
        "Rewrite only physical layout mismatches (default in auto modes; skip plain ASCII "
        "diacritics)");
    options.add_options()("enable-text-edits",
                          "Enable full text rewriting including plain ASCII Czech diacritics");
    options.add_options()("shadow-windows",
                          "Live read-only Shadow Mode on Windows (WH_KEYBOARD_LL hook)");
    options.add_options()(
        "auto-windows",
        "Live Auto Mode on Windows (physical-mismatch edits by default; --layout-only or "
        "--enable-text-edits)");
    options.add_options()("tray", "Hide console window and run with a Windows system tray icon");
    options.add_options()("json",
                          "Emit decision events as JSON lines (for live shadow/auto modes)");
    auto result = options.parse(argc, argv);

#if !defined(__EMSCRIPTEN__)
    const bool showHelp = result.contains("help");
    const bool checkConfig = result.contains("check-config");
    const bool showStatus = result.contains("status");
    const bool shadowRepl = result.contains("shadow-repl");
    const bool hasReplay = result.contains("replay");
    const bool shadowUmbriel = result.contains("shadow-umbriel");
    const bool autoUmbriel = result.contains("auto-umbriel");
    const bool shadowWindows = result.contains("shadow-windows");
    const bool autoWindows = result.contains("auto-windows");
    const bool enableTray = result.contains("tray");
    const bool noSwitch = result.contains("no-switch");
    const bool layoutOnly = result.contains("layout-only");
    const bool enableTextEdits = result.contains("enable-text-edits");
    const bool onlyMismatch = result.contains("only-mismatch");
    const bool jsonMode = result.contains("json");
#else
    const bool showHelp = result.count("help") > 0;
    const bool checkConfig = result.count("check-config") > 0;
    const bool showStatus = result.count("status") > 0;
    const bool shadowRepl = result.count("shadow-repl") > 0;
    const bool hasReplay = result.count("replay") > 0;
    const bool shadowUmbriel = result.count("shadow-umbriel") > 0;
    const bool autoUmbriel = result.count("auto-umbriel") > 0;
    const bool shadowWindows = result.count("shadow-windows") > 0;
    const bool autoWindows = result.count("auto-windows") > 0;
    const bool enableTray = result.count("tray") > 0;
    const bool noSwitch = result.count("no-switch") > 0;
    const bool layoutOnly = result.count("layout-only") > 0;
    const bool enableTextEdits = result.count("enable-text-edits") > 0;
    const bool onlyMismatch = result.count("only-mismatch") > 0;
    const bool jsonMode = result.count("json") > 0;
#endif

    const protocol::TextCorrectionMode textCorrection =
        layoutOnly
            ? protocol::TextCorrectionMode::Off
            : (onlyMismatch ? protocol::TextCorrectionMode::MismatchOnly
                            : (enableTextEdits ? protocol::TextCorrectionMode::Full
                                               : protocol::TextCorrectionMode::MismatchOnly));

    if (showHelp) {
      std::cout << options.help() << '\n';
      return EXIT_SUCCESS;
    }

    if (checkConfig || showStatus || shadowRepl || hasReplay || shadowUmbriel || autoUmbriel ||
        shadowWindows || autoWindows) {
      protocol::DaemonConfig cfg;
      cfg.mode = (autoUmbriel || autoWindows) ? protocol::OperationMode::Auto
                                              : protocol::OperationMode::Shadow;
      cfg.offlineOnly = true;
      cfg.textCorrection = textCorrection;
      cfg.enLayout = "us";
      cfg.czLayoutProfile = "czenglish";
      cfg.persistentBlockedApps = {"org.keepassxc.KeePassXC", "bitwarden", "1password"};

      if (checkConfig || showStatus) {
        const auto profile = core::LayoutMap::makeCzenglishProfile();
        core::CoreFsm fsm(cfg);
        if (checkConfig) {
          const nlohmann::json out = {
              {"status", "ok"},
              {"config", cfg},
              {"cz_layout_profile", profile},
          };
          std::cout << out.dump(2) << '\n';
          return EXIT_SUCCESS;
        }
        std::cout << nlohmann::json(fsm.indicator()).dump(2) << '\n';
        return EXIT_SUCCESS;
      }

      auto ctx =
          UtilsFactory::createFullContext(appName, LoggerConfig{.level = Level::LOG_WARNING,
                                                                .enableFileLogging = false,
                                                                .logFilePath = "application.log",
                                                                .colorOutput = false,
                                                                .appPrefix = appName});
      auto loaded = loadEstimator(ctx.assetManager);
      const auto layoutMap = loaded.estimator.layoutMap();
      core::CoreFsm fsm(cfg, std::move(loaded.estimator));
      fsm.onFocusChanged({"cli", "Shadow Mode", protocol::ContentPurpose::Normal});

      if ((shadowRepl || shadowUmbriel || autoUmbriel || shadowWindows || autoWindows) &&
          loaded.dictSource == "builtin") {
        std::cerr << "Warning: full Hunspell dictionary not found (running with tiny builtin "
                     "lexicon; run 'make debug' inside nix develop or set AUTO_LAYOUT_DICT_DIR).\n";
      }

      if (autoWindows) {
        return runAutoWindows(fsm, loaded.lexiconEntries, loaded.dictSource, noSwitch,
                              textCorrection, jsonMode, enableTray);
      }
      if (shadowWindows) {
        return runShadowWindows(fsm, loaded.lexiconEntries, loaded.dictSource, jsonMode,
                                enableTray);
      }
      if (autoUmbriel) {
        return runAutoUmbriel(fsm, layoutMap, loaded.lexiconEntries, loaded.dictSource, noSwitch,
                              textCorrection, jsonMode);
      }
      if (shadowUmbriel) {
        return runShadowUmbriel(fsm, layoutMap, loaded.lexiconEntries, loaded.dictSource, jsonMode);
      }
      if (shadowRepl) {
        return runShadowRepl(fsm, loaded.lexiconEntries, loaded.dictSource);
      }
      const std::string replayLayout =
          normalizeLayoutAlias(result["replay-layout"].as<std::string>());
      if (!replayLayout.empty()) {
        fsm.onLayoutChanged(replayLayout);
      }
      return runReplay(fsm, result["replay"].as<std::string>());
    }

    // ---
    auto ctx = UtilsFactory::createFullContext(
        appName, LoggerConfig{.level = Level::LOG_INFO,
                              .enableFileLogging = result["write2file"].as<bool>(),
                              .logFilePath = "application.log",
                              .colorOutput = true,
                              .appPrefix = appName});
    // ---
    ctx.logger->infoStream()
        << appName << " (c) "
        << ctx.customStringsLoader->getLocalizedString("Author", "cs").value_or(NA) << " - "
        << ctx.customStringsLoader->getLocalizedString("GitHub", "cs").value_or(NA) << ": "
        << ctx.customStringsLoader->getCustomKey("GitHub", "url").value_or(NA);
    ctx.logger->infoStream() << ctx.platformInfo->getPlatformName() << " platform detected.";
#if defined(__EMSCRIPTEN__)
    ctx.logger->infoStream() << "Compiled with Emscripten " << __EMSCRIPTEN_MAJOR__ << '.'
                             << __EMSCRIPTEN_MINOR__ << '.' << __EMSCRIPTEN_TINY__;
#endif

    // ---
    auto library = std::make_unique<autolayout::v1::AutoLayoutLib>(ctx);
    if (!library->isInitialized()) {
      ctx.logger->errorStream() << "Library initialization failed";
      return EXIT_FAILURE;
    }

    library->performLibraryTask();

    // ---
    ctx.logger->infoStream() << appName << " ... shutting down";
    return EXIT_SUCCESS;

  } catch (const std::exception &e) {
    std::cerr << "Fatal error: " << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
