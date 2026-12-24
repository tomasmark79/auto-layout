#pragma once

#include "AutoLayoutLib/Protocol/Contracts.hpp"

#include <functional>

namespace autolayout::adapters {

  class IInputCapture {
  public:
    using KeyCallback = std::function<void(const protocol::KeyStrokeEvent &)>;
    using CursorCallback = std::function<void()>;
    using PasteCallback = std::function<void()>;

    virtual ~IInputCapture() = default;

    virtual bool start() = 0;
    virtual void stop() = 0;
    virtual void onKeyStroke(KeyCallback callback) = 0;
    virtual void onCursorMoved(CursorCallback callback) = 0;
    virtual void onExternalPaste(PasteCallback callback) = 0;
  };

} // namespace autolayout::adapters
