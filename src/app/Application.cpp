#include <AutoLayoutLib/AutoLayoutLib.hpp>
#include <AutoLayoutLib/Core/Fsm.hpp>
#include <AutoLayoutLib/Core/LayoutMap.hpp>
#include <AutoLayoutLib/Protocol/Contracts.hpp>
#include <Utils/UtilsFactory.hpp>
#include <cxxopts.hpp>
#include <iostream>
#include <nlohmann/json.hpp>

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#include <emscripten/version.h>
#endif

const std::string appName = "auto-layout";
const std::string NA = "[Not Found]";

int main(int argc, char **argv) {
  using namespace autolayout;
  using namespace autolayout::logging;
  using namespace autolayout::utils;

  try {
    // ---
    cxxopts::Options options(appName, "AutoLayout C++ Application");
    options.add_options()("h,help", "Print usage");
    options.add_options()("w,write2file", "Write output to file",
                          cxxopts::value<bool>()->default_value("false"));
    options.add_options()("check-config", "Validate default offline configuration and layout profile");
    options.add_options()("status", "Print daemon indicator state as JSON");
    auto result = options.parse(argc, argv);

#if !defined(__EMSCRIPTEN__)
    const bool showHelp = result.contains("help");
    const bool checkConfig = result.contains("check-config");
    const bool showStatus = result.contains("status");
#else
    const bool showHelp = result.count("help") > 0;
    const bool checkConfig = result.count("check-config") > 0;
    const bool showStatus = result.count("status") > 0;
#endif

    if (showHelp) {
      std::cout << options.help() << '\n';
      return EXIT_SUCCESS;
    }

    if (checkConfig || showStatus) {
      protocol::DaemonConfig cfg;
      cfg.mode = protocol::OperationMode::Shadow;
      cfg.offlineOnly = true;
      cfg.enLayout = "us";
      cfg.czLayoutProfile = "czenglish";
      cfg.persistentBlockedApps = {"org.keepassxc.KeePassXC", "bitwarden", "1password"};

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

      const nlohmann::json out = fsm.indicator();
      std::cout << out.dump(2) << '\n';
      return EXIT_SUCCESS;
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
