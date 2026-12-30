#include "bindings.hpp"
#include "editor_api.hpp"
#include <sstream>
#include <windows.h>

namespace JsonConfigurator::Core
{
    namespace
    {
        using Pointer = Json::json_pointer;

        /// Сравнивает без учёта регистра, включая русские имена.
        bool Contains(const std::string& value, const std::string& query)
        {
            if (query.empty()) return true;
            auto wide = [](const std::string& text)
            {
                auto count = MultiByteToWideChar(CP_UTF8,0,text.c_str(),-1,nullptr,0);
                std::wstring result(count,L'\0');
                MultiByteToWideChar(CP_UTF8,0,text.c_str(),-1,result.data(),count);
                return result;
            };
            auto data = wide(value);
            auto key = wide(query);
            return FindStringOrdinal(FIND_FROMSTART,data.c_str(),-1,key.c_str(),-1,TRUE) >= 0;
        }
    }

    /// Разрешает только пути, реально объявленные в схеме.
    const Json& BoundField(const Preset& preset, const std::string& path, bool fullSchema)
    {
        Pointer ptr(path);
        std::vector<std::string> tokens;
        while (!ptr.empty()) { tokens.push_back(ptr.back()); ptr.pop_back(); }
        auto field = fullSchema ? &preset.expanded : &preset.ui;
        for (auto it = tokens.rbegin(); it != tokens.rend(); ++it)
            field = field->at("type") == "array" ? &field->at("items") : &field->at("properties").at(*it);
        return *field;
    }

    /// Для каждого листа сохраняет путь, индекс описания и подпись.
    Json MemberEntries(const Json& value, const Json& members, const std::string& base)
    {
        Json entries = Json::array();
        auto visit = [&](const Json& obj, const Pointer& parent)
        {
            for (const auto& [key, data] : obj.items())
            {
                for (size_t i = 0; i < members.size(); ++i)
                {
                    const auto& spec = members.at(i);
                    if (spec.at("key").get<std::string>() != key) continue;
                    auto leaf = [&](const Json& v, const Pointer& path)
                    {
                        auto label = v.is_string() ? v.get<std::string>() : Render(v);
                        entries.push_back({{"path",path.to_string()},{"member",i},{"label",spec.value("prefix","") + label}});
                    };
                    if (data.is_array())
                        for (size_t j = 0; j < data.size(); ++j) leaf(data.at(j),parent / key / j);
                    else leaf(data,parent / key);
                }
            }
        };
        if (value.is_array())
            for (size_t i = 0; i < value.size(); ++i) visit(value.at(i),Pointer(base) / i);
        else visit(value,Pointer(base));
        return entries;
    }

    /// Не сворачивает существующие массивы. Удаляет только опустевшие контейнеры.
    std::string ChangeMember(Json& root, const std::string& base, const Json& members, int index, bool adding)
    {
        Pointer ptr(base);
        if (adding)
        {
            const auto& spec = members.at(index);
            auto key = spec.at("key").get<std::string>();
            Json initial = spec.at("type") == "integer" ? Json(0) : Json("");
            Json added{{key,initial}};
            if (!root.contains(ptr))
            {
                root.at(ptr.parent_pointer())[ptr.back()] = added;
                return (ptr / key).to_string();
            }
            auto& target = root.at(ptr);
            if (target.is_object() && target.size() == 1 && target.contains(key))
            {
                auto& field = target.at(key);
                if (!field.is_array()) field = Json::array({field});
                field.push_back(initial);
                return (ptr / key / (field.size()-1)).to_string();
            }
            if (!target.is_array()) target = Json::array({target});
            target.push_back(added);
            return (ptr / (target.size()-1) / key).to_string();
        }
        auto entries = MemberEntries(root.at(ptr),members,base);
        Pointer path(entries.at(index).at("path").get<std::string>());
        for (;;)
        {
            auto& parent = root.at(path.parent_pointer());
            if (parent.is_array()) parent.erase(static_cast<size_t>(std::stoull(path.back())));
            else parent.erase(path.back());
            if (path == ptr || !parent.empty()) break;
            path.pop_back();
        }
        return {};
    }

    /// ФОП использует общий проверенный парсер, обычный TSV — индексы с нуля.
    Json ReadSource(const Json& spec, const std::string& file)
    {
        auto data = ReadFileText(file);
        Json records = Json::array();
        auto type = spec.at("type");
        if (type == "sharedParameters") records = Document::Parse(ParseParameters(data)).At();
        else if (type == "json") records = Document::Parse(data).At();
        else
        {
            std::istringstream input(data);
            for (std::string line; std::getline(input,line);)
            {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty()) continue;
                std::istringstream stream(line);
                std::vector<std::string> fields;
                for (std::string f; std::getline(stream,f,'\t');) fields.push_back(f);
                if (fields.empty() || (spec.contains("recordType") && spec.at("recordType") != fields.front())) continue;
                Json obj = Json::object();
                for (const auto& [name, pos] : spec.at("indices").items())
                {
                    auto index = pos.get<size_t>();
                    if (index >= fields.size()) throw std::invalid_argument("Нет столбца TSV — " + name);
                    obj[name] = fields[index];
                }
                records.push_back(std::move(obj));
            }
        }
        if (!records.is_array() || records.empty()) throw std::invalid_argument("Справочник должен содержать записи.");
        for (const auto& record : records)
        {
            auto check = [&](const std::string& key)
            {
                if (!record.contains(key) || !record.at(key).is_string())
                    throw std::invalid_argument("Ожидается строковый столбец " + key);
            };
            for (const auto& column : spec.at("columns")) check(column.get<std::string>());
            for (const auto& pair : spec.at("mapping").items()) check(pair.key());
        }
        return records;
    }

    /// Индекс берётся до фильтрации, одинаковые имена не склеиваются.
    Json FindSource(const Json& spec, const Json& rows, const std::string& query)
    {
        Json result = Json::array();
        for (size_t i = 0; i < rows.size(); ++i)
        {
            std::string label;
            for (const auto& col : spec.at("columns"))
            {
                if (!label.empty()) label += "  ·  ";
                label += rows.at(i).at(col.get<std::string>()).get<std::string>();
            }
            if (Contains(label,query)) result.push_back({{"index",i},{"label",label}});
        }
        return result;
    }

    /// Подстановка производится только в соседние строковые свойства из mapping.
    void MapSource(const Preset& preset, const Json& catalogs, Json& root, const Json& request)
    {
        const auto& ui = preset.schema.at("x-ui");
        auto path = request.at("path").get<std::string>();
        auto id = BoundField(preset,path).at("x-ui").at("source").get<std::string>();
        auto& parent = root.at(Pointer(path).parent_pointer());
        const auto& row = catalogs.at(id).at(request.at("index").get<size_t>());
        for (const auto& [column, field] : ui.at("dataSources").at(id).at("mapping").items())
            parent[field.get<std::string>()] = row.at(column);
    }
}
