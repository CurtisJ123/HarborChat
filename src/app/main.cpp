#include "app/AppController.h"
#include "ui_bridge/WebViewApp.h"

#include <exception>
#include <sstream>
#include <string>

#include <objbase.h>
#include <windows.h>

namespace {

class ScopedComApartment {
  public:
    ScopedComApartment()
        : result_(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}

    ~ScopedComApartment() {
        if (result_ == S_OK || result_ == S_FALSE) {
            CoUninitialize();
        }
    }

    [[nodiscard]] bool ok() const {
        return result_ == S_OK || result_ == S_FALSE;
    }

    [[nodiscard]] HRESULT result() const {
        return result_;
    }

  private:
    HRESULT result_ {};
};

std::string format_hresult(HRESULT result) {
    std::ostringstream stream;
    stream << "0x" << std::hex << std::uppercase << static_cast<unsigned long>(result);
    return stream.str();
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    try {
        ScopedComApartment apartment;
        if (!apartment.ok()) {
            const auto message = "Failed to initialize the UI COM apartment (" + format_hresult(apartment.result()) + ").";
            MessageBoxA(nullptr, message.c_str(), "HarborChat", MB_OK | MB_ICONERROR);
            return 1;
        }

        harborchat::app::AppController controller;
        controller.initialize();

        harborchat::ui_bridge::WebViewApp app;
        return app.run(controller);
    } catch (const std::exception& exception) {
        MessageBoxA(nullptr, exception.what(), "HarborChat", MB_OK | MB_ICONERROR);
        return 1;
    }
}
