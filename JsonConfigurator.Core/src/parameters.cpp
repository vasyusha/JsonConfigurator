#include "editor_api.hpp"
#include "document.hpp"
#include <sstream>
#include <unordered_map>
#include <stdexcept>

namespace JsonConfigurator::Core
{
    /// Убирает повторы пары GUID и имени, сообщает номер строки при конфликте.
    std::string ParseParameters(const std::string& text)
    {
        std::istringstream input(text);
        auto result = Document::Value::array();
        std::unordered_map<std::string, std::string> seen;
        size_t number = 0;
        for (std::string line; std::getline(input, line);)
        {
            ++number;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::istringstream fields(line);
            std::string tag, guid, name;
            std::getline(fields, tag, '\t');
            if (tag != "PARAM") continue;
            std::getline(fields, guid, '\t');
            std::getline(fields, name, '\t');
            auto fail = [&]() { throw std::invalid_argument("Ошибка имени или GUID в строке ФОП " + std::to_string(number)); };
            if (name.find_first_not_of(" \t") == std::string::npos || guid.size() != 36) fail();
            for (size_t i = 0; i < guid.size(); ++i)
            {
                auto& c = guid[i];
                if (i == 8 || i == 13 || i == 18 || i == 23)
                {
                    if (c != '-') fail();
                    continue;
                }
                if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
                if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f')) fail();
            }
            auto [it, inserted] = seen.emplace(guid, name);
            if (!inserted && it->second != name) fail();
            if (inserted) result.push_back({{"name", name}, {"guid", guid}});
        }
        if (result.empty()) throw std::invalid_argument("В ФОП отсутствуют строки PARAM.");
        return result.dump();
    }
}
