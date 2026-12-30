#include "layout.hpp"
#include "table.hpp"
#include "editor_api.hpp"
#include <algorithm>
#include <filesystem>
#include <set>

namespace JsonConfigurator::Core
{
    namespace
    {
        /// Разрешены только размеры, порядок колонок и параметры предпросмотра.
        Json Normalize(const Preset* preset, const Json& input)
        {
            const bool table = preset && IsTable(*preset);
            Json result = {{"panels",Json::array()},{"fields",Json::array()},{"columns",Json::object()},
                           {"shown",table},{"height",table ? 180.0 : 0.30},{"scope",preset ? "document" : "0"}};
            if (!input.is_object()) return result;
            auto sizes = [](const Json& values, size_t count)
            {
                return values.is_array() && values.size() == count &&
                    std::all_of(values.begin(),values.end(),[](const Json& n)
                    { return n.is_number() && n >= 0.001 && n <= 20000; });
            };
            if (input.contains("panels") && sizes(input.at("panels"),preset && !table ? 2 : 3))
                result["panels"] = input.at("panels");
            if (!preset && input.contains("fields") && sizes(input.at("fields"),2))
                result["fields"] = input.at("fields");
            if (input.contains("shown") && input.at("shown").is_boolean()) result["shown"] = input.at("shown");
            if (input.contains("height") && input.at("height").is_number())
                result["height"] = std::clamp(input.at("height").get<double>(),table ? 90.0 : 0.15,table ? 1500.0 : 0.75);
            if (input.contains("scope") && input.at("scope").is_string())
            {
                const auto& scope = input.at("scope");
                if ((!preset && (scope == "0" || scope == "1" || scope == "2")) ||
                    (table && (scope == "document" || scope == "navigationItem" || scope == "tableRow")))
                    result["scope"] = scope;
            }
            if (!table || !input.contains("columns") || !input.at("columns").is_object()) return result;
            const auto& tabs = preset->schema.at("x-ui").at("tables");
            for (size_t t = 0; t < tabs.size(); ++t)
            {
                auto key = std::to_string(t);
                if (!input.at("columns").contains(key)) continue;
                const auto& item = input.at("columns").at(key);
                const auto count = tabs.at(t).at("columns").size();
                if (!item.contains("widths") || !sizes(item.at("widths"),count) || !item.contains("order")) continue;
                const auto& order = item.at("order");
                if (!order.is_array() || order.size() != count) continue;
                std::set<size_t> seen;
                for (const auto& n : order)
                    if (n.is_number_integer() && n >= 0 && n < count) seen.insert(n.get<size_t>());
                if (!item.contains("stars")) continue;
                const auto& stars = item.at("stars");
                if (seen.size() == count && stars.is_array() && stars.size() == count &&
                    std::all_of(stars.begin(),stars.end(),[](const Json& value){ return value.is_boolean(); }))
                    result["columns"][key] = {{"widths",item.at("widths")},{"stars",stars},{"order",order}};
            }
            return result;
        }
    }

    Json EditorLayout(const std::string& folder, const Preset* preset, const std::string& command, const std::string& argument)
    {
        namespace fs = std::filesystem;
        const auto defaults = Normalize(preset,nullptr);
        if (folder.empty()) return defaults;
        const auto directory = fs::path(std::u8string(folder.begin(),folder.end())) / "JsonConfigurator";
        const auto file = directory / "layouts-v1.json";
        const auto encoded = file.u8string();
        const std::string path(encoded.begin(),encoded.end());
        const std::string key = preset ? "preset:" + preset->schema.at("x-ui").at("id").get<std::string>() : "free";
        Json profiles = Json::object();
        std::error_code error;
        const bool exists = fs::exists(file,error);
        std::string original;
        if (exists)
        {
            if (fs::file_size(file,error) > 1024 * 1024 || error)
                throw std::invalid_argument("Файл настроек вида недоступен или слишком велик.");
            const auto parsed = Json::parse(ReadFileText(path,&original),nullptr,false);
            if (parsed.is_object()) profiles = parsed;
        }
        if (command == "layoutLoad")
            return profiles.contains(key) ? Normalize(preset,profiles.at(key)) : defaults;
        if (command == "layoutReset") profiles.erase(key);
        else profiles[key] = Normalize(preset,Json::parse(argument));
        fs::create_directories(directory);
        const auto text = profiles.dump(2);
        if (text.size() > 1024 * 1024) throw std::invalid_argument("Слишком много настроек вида.");
        SaveFileText(path,text,exists ? &original : nullptr);
        return command == "layoutReset" ? defaults : profiles.at(key);
    }
}