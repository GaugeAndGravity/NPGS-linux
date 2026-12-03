#include "I18nManager.h"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include "Engine/Core/Runtime/AssetLoaders/GetAssetFullPath.h"
#include "nlohmann/json.hpp" // 引入 nlohmann::json 库

// 为方便使用，定义一个 using alias
using json = nlohmann::json;

_NPGS_BEGIN
_SYSTEM_BEGIN

namespace
{
std::string_view GetMessageLocale()
{
    // Read the environment without changing the process locale (e.g. LC_NUMERIC).
    for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"})
    {
        if (const char* value = std::getenv(name); value && *value)
            return value;
    }
    return "C";
}

std::string GetLocaleLanguage(std::string_view locale)
{
    // The catalog uses base languages; _flavor variants are selected manually.
    std::string code(locale.substr(0, locale.find_first_of("_-.@")));
    for (char& letter : code)
    {
        if (letter >= 'A' && letter <= 'Z')
            letter = static_cast<char>(letter - 'A' + 'a');
    }
    return code;
}

bool IsCLanguage(std::string_view code)
{
    return code == "c" || code == "posix";
}

std::string SelectStartupLanguage(const std::vector<I18nManager::LanguageInfo>& languages)
{
    const auto locale = GetMessageLocale();
    if (IsCLanguage(GetLocaleLanguage(locale)))
        return "en";

    // Like gettext, use LANGUAGE only outside the C/POSIX locale.
    const char* language = std::getenv("LANGUAGE");
    std::string_view preferences = language && *language ? std::string_view(language) : locale;
    while (!preferences.empty())
    {
        const auto separator = preferences.find(':');
        const auto code = GetLocaleLanguage(preferences.substr(0, separator));
        if (IsCLanguage(code))
            break;
        if (std::ranges::find(languages, code, &I18nManager::LanguageInfo::code) != languages.end())
            return code;
        if (separator == std::string_view::npos)
            break;
        preferences.remove_prefix(separator + 1);
    }
    return "en";
}
}

// --- [核心修改] 更新递归函数以处理新的JSON结构 ---
void ParseJsonRecursive(
    const json& j,
    const std::string& parent_key,
    const std::string& lang_code, // e.g., "en", "zh", "en_flavor", "zh_flavor"
    std::unordered_map<std::string, std::string>& dictionary)
{
    for (auto& [key, value] : j.items())
    {
        std::string current_key = parent_key.empty() ? key : parent_key + "." + key;

        if (value.is_object())
        {
            // 判断是否是翻译节点（包含 "en" 和 "zh" 键）
            if (value.contains("en") && value.contains("zh"))
            {
                // 是翻译节点，提取对应语言的文本
                if (value.contains(lang_code) && value[lang_code].is_string())
                {
                    dictionary[current_key] = value[lang_code].get<std::string>();
                }
                else
                {
                    // 如果风味语言不存在，则回退到标准语言
                    if (lang_code == "en_flavor" && value.contains("en"))
                        dictionary[current_key] = value["en"].get<std::string>();
                    else if (lang_code == "zh_flavor" && value.contains("zh"))
                        dictionary[current_key] = value["zh"].get<std::string>();
                }
            }
            else
            {
                // 是结构节点，继续递归
                ParseJsonRecursive(value, current_key, lang_code, dictionary);
            }
        }
    }
}

I18nManager::I18nManager()
{
    LoadAvailableLanguages();
    SetLanguage(SelectStartupLanguage(m_available_languages));
}

void I18nManager::LoadAvailableLanguages()
{
    m_available_languages.clear();
    const std::string filename = Runtime::Asset::GetAssetPath("Lang/translations.json");
    std::ifstream ifs(filename);
    if (!ifs.is_open())
        throw std::runtime_error("Cannot open translation asset '" + filename + "'");

    try
    {
        json data = json::parse(ifs);
        if (data.contains("_meta") && data["_meta"].contains("languages"))
        {
            for (const auto& lang_obj : data["_meta"]["languages"])
            {
                if (lang_obj.contains("code") && lang_obj.contains("name"))
                {
                    m_available_languages.push_back({
                        lang_obj["code"].get<std::string>(),
                        lang_obj["name"].get<std::string>()
                        });
                }
            }
        }
    }
    catch (json::parse_error& e)
    {
        throw std::runtime_error("Cannot parse translation asset '" + filename + "': " + e.what());
    }
}

// [核心修改] 更新 SetLanguage 函数
void I18nManager::SetLanguage(const std::string& lang_code)
{
    if (m_current_lang_code == lang_code && !m_dictionary.empty()) return;

    m_current_lang_code = lang_code;
    LoadDictionary();
    m_version++;

    for (auto const& [key, val] : m_callbacks)
    {
        if (val) val();
    }
}

static bool IsI18nKey(const std::string& key)
{
    if (key.empty() || key.find('.') == std::string::npos) return false;
    return key.rfind("i18ntext.", 0) == 0;
}

std::string I18nManager::Get(const std::string& key) const
{
    if (!IsI18nKey(key)) return key;

    auto it = m_dictionary.find(key);
    if (it != m_dictionary.end())
    {
        if (it->second.empty())
        {
            return "key:" + key+"的value为空";
        }
        return it->second;
    }
    return "key:"+key+"缺失";
}

std::string I18nManager::Get(const char* key) const
{
    if (!key) return "";
    return Get(std::string(key));
}

void I18nManager::RegisterCallback(void* observer, Callback cb)
{
    m_callbacks[observer] = cb;
}

void I18nManager::UnregisterCallback(void* observer)
{
    m_callbacks.erase(observer);
}

// --- [核心修改] 重写 LoadDictionary 函数以适应新结构 ---
void I18nManager::LoadDictionary()
{
    m_dictionary.clear();
    const std::string& lang_code = m_current_lang_code; // 直接使用成员变量

    if (lang_code.empty()) return;

    const std::string filename = Runtime::Asset::GetAssetPath("Lang/translations.json");
    std::ifstream ifs(filename);
    if (!ifs.is_open())
    {
        throw std::runtime_error("Cannot open translation asset '" + filename + "'");
    }

    try
    {
        json data = json::parse(ifs);
        // [修改] 传递 lang_code 和 i18ntext 子对象给递归函数
        if (data.contains("i18ntext"))
        {
            ParseJsonRecursive(data["i18ntext"], "i18ntext", lang_code, m_dictionary);
        }
    }
    catch (json::parse_error& e)
    {
        throw std::runtime_error("Cannot parse translation asset '" + filename + "': " + e.what());
    }
}

_SYSTEM_END
_NPGS_END
