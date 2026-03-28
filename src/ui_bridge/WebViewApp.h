#pragma once

#include "app/AppController.h"

namespace harborchat::ui_bridge {

class WebViewApp {
  public:
    int run(app::AppController& controller);
};

}  // namespace harborchat::ui_bridge
