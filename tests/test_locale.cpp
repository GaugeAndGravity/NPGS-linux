#include <clocale>
#include <iostream>
#include <string>
#include <string_view>
#include "Engine/Core/System/UI/I18n/I18nManager.h"

int main(int argc, char** argv)
{
    if (argc != 2) return 2;

    const std::string localeBefore = std::setlocale(LC_ALL, nullptr);
    const std::string_view expected = argv[1];
    auto& i18n = Npgs::System::I18nManager::Get();
    if (i18n.GetCurrentLanguageCode() != expected)
    {
        std::cerr << "Expected startup language " << expected << ", got "
                  << i18n.GetCurrentLanguageCode() << '\n';
        return 1;
    }

    constexpr auto key = "i18ntext.ui.main_menu.btn_new_sim";
    if (i18n.Get(key) != (expected == "zh" ? "新的模拟" : "NEW SIMULATION"))
    {
        std::cerr << "Startup language did not load its translations\n";
        return 1;
    }
    if (localeBefore != std::setlocale(LC_ALL, nullptr))
    {
        std::cerr << "Startup language selection changed the process locale\n";
        return 1;
    }

    i18n.SetLanguage("zh_flavor");
    if (i18n.GetCurrentLanguageCode() != "zh_flavor" || i18n.Get(key) != "创造世界")
    {
        std::cerr << "Manual language selection did not override the startup language\n";
        return 1;
    }
}
