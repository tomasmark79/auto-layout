#pragma once

#include "Utils/UtilsFactory.hpp"

#include <memory>

namespace autolayout::v1 {
  class AutoLayoutLib {

  public:
    explicit AutoLayoutLib(const autolayout::utils::UtilsFactory::ApplicationContext &context);
    ~AutoLayoutLib();
    AutoLayoutLib(const AutoLayoutLib &other) = delete;
    AutoLayoutLib &operator=(const AutoLayoutLib &other) = delete;
    AutoLayoutLib(AutoLayoutLib &&other) = delete;
    AutoLayoutLib &operator=(AutoLayoutLib &&other) = delete;

    [[nodiscard]] bool isInitialized() const noexcept;
    [[nodiscard]]
    const std::shared_ptr<autolayout::assets::IAssetManager> &getAssetManager() const noexcept;
    void performLibraryTask();

  private:
    bool isInitialized_{false};

    std::shared_ptr<autolayout::logging::ILogger> logger_;
    std::shared_ptr<autolayout::assets::IAssetManager> assetManager_;
  };

} // namespace autolayout::v1
