#include <AutoLayoutLib/AutoLayoutLib.hpp>

#ifndef PROJECT_VERSION
#define PROJECT_VERSION "0.0.1"
#endif

namespace autolayout::v1 {

  namespace {
    constexpr const char *kLibName = "AutoLayoutLib v" PROJECT_VERSION;
  } // namespace

  /**
   * @brief Constructs a AutoLayoutLib instance from the given application context.
   *
   * Initializes the library by setting up the logger and asset manager from the
   * provided application context. If no logger is supplied in the context, a
   * NullLogger is used as a fallback. The constructor validates the asset manager
   * and sets the initialization flag accordingly.
   *
   * @param context The application context containing the logger and asset manager
   *                dependencies required for library initialization.
   *
   * @note If the asset manager is null or fails validation, an error is logged
   *       and the library remains uninitialized (isInitialized_ will be false).
   */

  AutoLayoutLib::AutoLayoutLib(const autolayout::utils::UtilsFactory::ApplicationContext &context)
      : logger_(context.logger ? context.logger
                               : std::make_shared<autolayout::logging::NullLogger>()),
        assetManager_(context.assetManager) {

    if (!assetManager_ || !assetManager_->validate()) {
      logger_->errorStream() << "Invalid or missing asset manager";
      return;
    }
    logger_->infoStream() << kLibName << " initialized ...";
    isInitialized_ = true;
  }

  AutoLayoutLib::~AutoLayoutLib() {
    if (isInitialized_) {
      logger_->infoStream() << kLibName << " ... destructed";
    } else {
      logger_->infoStream() << kLibName << " ... (not initialized) destructed";
    }
  }

  bool AutoLayoutLib::isInitialized() const noexcept { return isInitialized_; }

  const std::shared_ptr<autolayout::assets::IAssetManager> &
      AutoLayoutLib::getAssetManager() const noexcept {
    return assetManager_;
  }

  // Example method to demonstrate library functionality
  void AutoLayoutLib::performLibraryTask() {
    if (!isInitialized_) {
      logger_->errorStream() << "Cannot perform task: " << kLibName << " is not initialized";
      return;
    }
    logger_->infoStream() << "Performing a task in " << kLibName << " using the asset manager";

    // Example usage of the asset manager
    const char *assetName = "AutoLayoutLogo.svg";
    auto asset = assetManager_->getAssetsPath() / assetName;
    if (std::filesystem::exists(asset)) {
      logger_->infoStream() << "Successfully loaded asset: " << assetName;
    } else {
      logger_->errorStream() << "Failed to load asset: " << assetName;
    }
  }
} // namespace autolayout::v1
