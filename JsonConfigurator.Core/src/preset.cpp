#include "bindings.hpp"
#include <sstream>
#include "editor_api.hpp"
#include <algorithm>
#include <regex>
#include <cmath>
#include <set>
#include <map>
#include <stdexcept>

namespace JsonConfigurator::Core
{
    namespace
    {
        /// Ошибка установки пресета, отличная от ошибки проверяемого документа.
        [[noreturn]] void Invalid(const std::string& reason)
        {
            throw std::invalid_argument("Пресет — " + reason);
        }

        /// Разрешены только локальные ссылки на одно определение.
        const Json& Resolve(const Json& root, const Json& reference)
        {
            auto ref = reference.get<std::string>();
            if (!ref.starts_with("#/$defs/") || ref.find('/', 8) != std::string::npos)
                Invalid("допустимы только ссылки #/$defs/имя");
            return root.at("$defs").at(Json::json_pointer(ref.substr(7)));
        }

        /// Проверяет профиль при загрузке, включая неактивные ветви условий.
        void Inspect(const Json& root, const Json& schema, std::set<const Json*>& stack,
                     std::set<const Json*>& done)
        {
            if (done.contains(&schema)) return;
            if (!schema.is_object() || stack.size() >= 48 || !stack.insert(&schema).second)
                Invalid("схема должна быть объектом без циклических ссылок");
            auto child = [&](const Json& s) { Inspect(root, s, stack, done); };
            for (const auto& [key, v] : schema.items())
            {
                if (key == "$ref") child(Resolve(root, v));
                else if (key == "$defs" || key == "properties")
                {
                    if (!v.is_object()) Invalid(key);
                    for (const auto& s : v) child(s);
                }
                else if (key == "anyOf" || key == "allOf" || key == "oneOf")
                {
                    if (!v.is_array() || v.empty()) Invalid(key);
                    for (const auto& s : v) child(s);
                }
                else if (key == "items" || key == "if" || key == "then" || key == "else" || key == "not") child(v);
                else if (key == "enum" || key == "required")
                {
                    if (!v.is_array() || v.empty()) Invalid(key);
                    std::set<std::string> seen;
                    for (const auto& name : v)
                        if (!name.is_string() || !seen.insert(name.get<std::string>()).second) Invalid(key);
                }
                else if (key == "type")
                {
                    if (v != "object" && v != "array" && v != "string" && v != "integer" &&
                        v != "number" && v != "boolean" && v != "null") Invalid("неизвестный type");
                }
                else if (key == "maximum" || key == "minimum")
                {
                    if (!v.is_number()) Invalid(key);
                }
                else if (key == "maxItems" || key == "minItems" || key == "minLength" || key == "maxLength")
                {
                    if (!v.is_number_unsigned()) Invalid(key);
                }
                else if (key == "pattern")
                {
                    if (!v.is_string() || v.get_ref<const std::string&>().size() > 256) Invalid(key);
                    const std::regex test(v.get<std::string>());
                }
                else if (key == "additionalProperties")
                {
                    if (!v.is_boolean()) Invalid(key);
                }
                else if (key == "x-ui")
                {
                    if (!v.is_object()) Invalid(key);
                }
                else if (key != "$schema" && key != "$id" && key != "title" && key != "description" &&
                         key != "default" && key != "const") Invalid("неподдерживаемое ключевое слово " + key);
            }
            stack.erase(&schema);
            done.insert(&schema);
        }

        /// Применяет подмножество Draft 2020-12. Пустая строка означает успех.
        std::string Check(const Json& root, const Json& s, const Json& v, const std::string& path)
        {
            auto same = [&](const Json& rule) { return Check(root, rule, v, path); };
            auto fail = [&](const std::string& message) { return path + ": " + message; };
            if (s.contains("$ref"))
                if (auto error = same(Resolve(root, s.at("$ref"))); !error.empty()) return error;
            if (s.contains("type"))
            {
                const auto& t = s.at("type");
                if (!(t == v.type_name() || (t == "integer" && v.is_number_integer())))
                    return fail("ожидается " + t.get<std::string>());
            }
            // Смешанное сравнение signed/unsigned в JSON может переполнить Int64.
            if (v.is_number_unsigned() && v.get<uint64_t>() > static_cast<uint64_t>(INT64_MAX) &&
                s.contains("maximum") && s.at("maximum").is_number_integer() &&
                (!s.at("maximum").is_number_unsigned() || v.get<uint64_t>() > s.at("maximum").get<uint64_t>()))
                return fail("число вне диапазона");
            if (v.is_number() && ((s.contains("minimum") && v < s.at("minimum")) ||
                (s.contains("maximum") && v > s.at("maximum")))) return fail("число вне диапазона");
            if (v.is_array() && s.contains("maxItems") && v.size() > s.at("maxItems").get<size_t>())
                return fail("слишком много элементов");
            if (s.contains("x-ui"))
            {
                const auto& meta = s.at("x-ui");
                if (meta.value("regexSyntax",false) && v.is_string())
                {
                    try { const std::regex validated(v.get_ref<const std::string&>()); }
                    catch (const std::regex_error&) { return fail("Неверное регулярное выражение."); }
                }
                if (meta.value("format","") == "guid" && v.is_string())
                {
                    static const std::regex guid("[0-9A-Fa-f]{8}(-[0-9A-Fa-f]{4}){3}-[0-9A-Fa-f]{12}");
                    if (!std::regex_match(v.get_ref<const std::string&>(),guid)) return fail("Ожидается GUID 8-4-4-4-12.");
                }
            }
            if (s.contains("enum"))
            {
                const auto& list = s.at("enum");
                if (std::find(list.begin(), list.end(), v) == list.end()) return fail("значение вне списка");
            }
            if (s.contains("const") && s.at("const") != v) return fail("неверная константа");
            if (s.contains("not") && same(s.at("not")).empty()) return fail("запрещённое значение");
            if (v.is_string())
            {
                const auto& text = v.get_ref<const std::string&>();
                size_t length = std::count_if(text.begin(), text.end(), [](unsigned char ch){ return (ch & 0xC0) != 0x80; });
                if (length < s.value("minLength", size_t{0}))
                    return fail("Минимум символов — " + s.at("minLength").dump() + ".");
                if (length > s.value("maxLength", SIZE_MAX))
                    return fail("Максимум символов — " + s.at("maxLength").dump() + ".");
                if (s.contains("pattern"))
                {
                    const auto& pattern = s.at("pattern").get_ref<const std::string&>();
                    // Один и тот же шаблон применяется к сотням полей КР.
                    thread_local std::map<std::string, std::regex> patterns;
                    if (patterns.size() >= 64) patterns.clear();
                    if (!std::regex_search(text, patterns.try_emplace(pattern, pattern).first->second)) return fail("строка не соответствует шаблону");
                }
            }
            if (v.is_object())
            {
                if (s.contains("required"))
                    for (const auto& field : s.at("required"))
                        if (!v.contains(field.get<std::string>())) return (Json::json_pointer(path) / field.get<std::string>()).to_string() + ": обязательное поле";
                for (const auto& [key, value] : v.items())
                {
                    if (s.contains("properties") && s.at("properties").contains(key))
                    {
                        auto error = Check(root, s.at("properties").at(key), value, (Json::json_pointer(path) / key).to_string());
                        if (!error.empty()) return error;
                    }
                    else if (!s.value("additionalProperties", true)) return fail("неизвестное поле " + key);
                }
            }
            if (v.is_array())
            {
                if (v.size() < s.value("minItems", size_t{0})) return fail("недостаточно элементов");
                if (s.contains("items"))
                    for (size_t i = 0; i < v.size(); ++i)
                    {
                        auto error = Check(root, s.at("items"), v[i], path + "/" + std::to_string(i));
                        if (!error.empty()) return error;
                    }
            }
            if (s.contains("allOf"))
                for (const auto& rule : s.at("allOf"))
                    if (auto error = same(rule); !error.empty()) return error;
            if (s.contains("if"))
            {
                auto branch = Check(root,s.at("if"),v,path).empty() ? "then" : "else";
                if (s.contains(branch))
                    if (auto error = same(s.at(branch)); !error.empty()) return error;
            }
            if (s.contains("oneOf"))
            {
                size_t matches = 0;
                for (const auto& rule : s.at("oneOf")) if (same(rule).empty()) ++matches;
                if (matches != 1) return fail("нужен ровно один подходящий вариант");
            }
            if (s.contains("anyOf"))
            {
                for (const auto& rule : s.at("anyOf")) if (same(rule).empty()) return {};
                return fail("не подходит ни один вариант схемы");
            }
            return {};
        }
    }

    /// Проверка схемы выполняется до принятия ревизии и перед экспортом.
    void AssignCopyKeys(const Preset& preset, Json& items, const std::string& path, int index, const std::string& nextId)
    {
        const auto& array = BoundField(preset,path,true);
        std::set<std::string> keys;
        if (!nextId.empty()) keys.insert(nextId);
        if (array.contains("x-ui") && array.at("x-ui").contains("uniqueBy"))
            keys.insert(array.at("x-ui").at("uniqueBy").at("path").get<std::string>());
        for (const auto& key : keys)
        {
            const Json::json_pointer ptr(key);
            auto& copy = items.at(index);
            if (!copy.contains(ptr) && key != nextId) continue;
            const auto& field = BoundField(preset,path + "/" + std::to_string(index) + key,true);
            std::set<std::string> used;
            for (const auto& item : items)
                if (item.contains(ptr)) used.insert(item.at(ptr).dump());
            auto assign = [&](const Json& value)
            {
                if (used.contains(value.dump()) || !Check(preset.schema,field,value,key).empty()) return false;
                copy[ptr] = value;
                return true;
            };
            bool found = false;
            if (field.contains("enum"))
            {
                for (const auto& value : field.at("enum"))
                    if ((found = assign(value))) break;
            }
            else
            {
                const bool number = field.at("type") == "integer";
                const auto base = !number && copy.contains(ptr) && copy.at(ptr).is_string()
                    ? copy.at(ptr).get<std::string>() : std::string{};
                const auto start = number ? field.value("minimum",int64_t{1}) : 1;
                for (int64_t i = 0; i <= static_cast<int64_t>(used.size()) + 1; ++i)
                {
                    if (number)
                    {
                        if (start > INT64_MAX - i) break;
                        found = assign(start + i);
                    }
                    else
                    {
                        const auto suffix = std::to_string(i + 1);
                        found = (key != nextId && assign(base + "-" + suffix)) || assign(suffix);
                    }
                    if (found) break;
                }
            }
            if (!found) throw std::invalid_argument("Не удалось подобрать свободное значение " + key + ". Создайте запись вручную.");
        }
    }

    void ValidatePreset(const Preset& preset, const Json& value)
    {
        if (preset.schema.is_null()) Invalid("пресет не загружен");
        auto error = Check(preset.schema, preset.schema, value, "");
        if (!error.empty()) throw std::invalid_argument(error);
    }

    namespace
    {
        /// Разрешает только описанные в профиле 1.1 свойства узла.
        void FormKeys(const Json& node, const std::string& allowed)
        {
            if (!node.is_object()) throw std::invalid_argument("Ожидается объект схемы.");
            for (const auto& [key, value] : node.items())
                if (key.empty() || key.find(' ') != std::string::npos || allowed.find(" " + key + " ") == std::string::npos)
                    throw std::invalid_argument("Форма не поддерживает ключ " + key);
        }

        /// Проверяет синтаксис обеих ветвей и ссылки, даже если объект ещё не создан.
        void Expression(const Json& e, const Json& props, const std::set<std::string>& blocked, int depth = 0)
        {
            if (depth > 20 || e.is_object()) Invalid("недопустимое выражение");
            if (!e.is_array()) return;
            static const std::map<std::string, size_t> arity = {
                {"field",1},{"exists",1},{"not",1},{"count",1},{"unique",1},{"sum",1},
                {"eq",2},{"ne",2},{"lt",2},{"le",2},{"gt",2},{"ge",2},{"and",2},{"or",2},
                {"add",2},{"sub",2},{"mul",2},{"div",2},{"concat",2},{"if",3}
            };
            auto op = e.at(0).get<std::string>();
            if (!arity.contains(op) || e.size() != arity.at(op) + 1) Invalid("операция или число аргументов — " + op);
            if (op == "field" || op == "exists")
            {
                auto name = e.at(1).get<std::string>();
                if (!props.contains(name) || blocked.contains(name)) Invalid("неизвестная или циклическая ссылка — " + name);
                return;
            }
            for (size_t i = 1; i < e.size(); ++i) Expression(e.at(i), props, blocked, depth + 1);
        }

        /// Проверяет правила объекта. Формулы могут читать уже объявленные вычисляемые поля.
        void InspectRules(const Json& s, const Json& ui)
        {
            const auto& props = s.at("properties");
            std::set<std::string> pending;
            for (const auto& [key, child] : props.items())
                if (child.contains("x-ui") && child.at("x-ui").contains("compute")) pending.insert(key);
            for (const auto& [key, child] : props.items())
            {
                if (!child.contains("x-ui")) continue;
                const auto& field = child.at("x-ui");
                if (field.contains("compute"))
                {
                    if (child.at("type") == "array" || child.at("type") == "object" || child.contains("default"))
                        Invalid(key + " — формула требует скаляр без default");
                    Expression(field.at("compute"), props, pending);
                    pending.erase(key);
                }
                for (auto condition : {"visibleWhen","requiredWhen"})
                    if (field.contains(condition)) Expression(field.at(condition), props, {});
            }
            if (!ui.contains("checks")) return;
            if (!ui.at("checks").is_array()) Invalid("checks");
            for (const auto& rule : ui.at("checks"))
            {
                FormKeys(rule, " when assert message target ");
                if (rule.contains("target") && !props.contains(rule.at("target").get<std::string>()))
                    Invalid("checks.target — неизвестное поле");
                if (rule.at("message").get<std::string>().empty()) Invalid("checks.message");
                if (rule.contains("when")) Expression(rule.at("when"), props, {});
                Expression(rule.at("assert"), props, {});
            }
        }

        /// Ограничивает арифметику конечными значениями JSON.
        Json Finite(double number)
        {
            if (!std::isfinite(number)) Invalid("переполнение вычисления");
            return number;
        }

        /// Интерпретатор без доступа к файлам, скриптам и произвольным функциям.
        Json Eval(const Json& e, const Json& obj)
        {
            if (!e.is_array()) return e;
            const auto op = e.at(0).get<std::string>();
            if (op == "field" || op == "exists")
            {
                auto name = e.at(1).get<std::string>();
                if (op == "exists") return obj.contains(name);
                if (!obj.contains(name)) return nullptr;
                const auto& v = obj.at(name);
                if (v.is_binary()) return Document::Parse(Render(v)).At();
                return v;
            }
            auto arg = [&](size_t i) { return Eval(e.at(i), obj); };
            auto a = arg(1);
            if (op == "if") return arg(a.get<bool>() ? 2 : 3);
            if (op == "not") return !a.get<bool>();
            if (op == "and") return a.get<bool>() && arg(2).get<bool>();
            if (op == "or") return a.get<bool>() || arg(2).get<bool>();
            if (op == "count" || op == "unique" || op == "sum")
            {
                if (!a.is_array()) Invalid(op + " — ожидается массив");
                if (op == "count") return a.size();
                if (op == "unique")
                {
                    std::set<Json> seen;
                    for (const auto& v : a)
                    {
                        if (v.is_structured()) Invalid("unique — нужны скаляры");
                        if (!seen.insert(v.is_binary() ? Document::Parse(Render(v)).At() : v).second) return false;
                    }
                    return true;
                }
                double sum = 0;
                for (const auto& v : a)
                {
                    auto n = v.is_binary() ? Document::Parse(Render(v)).At() : v;
                    if (!n.is_number()) Invalid("sum — нужны числа");
                    sum += n.get<double>();
                }
                return Finite(sum);
            }
            auto b = arg(2);
            if (op == "eq") return a == b;
            if (op == "ne") return a != b;
            if (op == "concat")
            {
                auto text = a.get<std::string>() + b.get<std::string>();
                if (text.size() > 65536) Invalid("слишком длинная строка формулы");
                return text;
            }
            if (!a.is_number() || !b.is_number()) Invalid(op + " — ожидаются числа");
            double x = a.get<double>(), y = b.get<double>();
            if (op == "lt") return x < y;
            if (op == "le") return x <= y;
            if (op == "gt") return x > y;
            if (op == "ge") return x >= y;
            if (op == "add") return Finite(x + y);
            if (op == "sub") return Finite(x - y);
            if (op == "mul") return Finite(x * y);
            if (y == 0) Invalid("деление на ноль");
            return Finite(x / y);
        }

        /// Единое условие нарушения правила для подсветки и экспорта.
        bool Failed(const Json& rule, const Json& obj)
        {
            return (!rule.contains("when") || Eval(rule.at("when"),obj).get<bool>()) &&
                   !Eval(rule.at("assert"),obj).get<bool>();
        }

        /// Сообщения хранятся раздельно, включая несколько правил для одного адреса.
        using Issues = std::map<std::string,std::vector<std::string>>;

        /// Собирает ошибки всех полей по JSON Pointer, не останавливаясь на первом нарушении.
        void Collect(const Json& schema, const Json& value, const Json::json_pointer& path,
                     Issues& errors)
        {
            if (schema.at("type") == "variant") return;
            auto address = path.to_string();
            if (value.is_object())
            {
                const auto& props = schema.at("properties");
                for (const auto& [key, child] : props.items())
                {
                    if (value.contains(key)) Collect(child, value.at(key), path / key, errors);
                    else if (child.contains("x-ui") && child.at("x-ui").contains("requiredWhen") &&
                             Eval(child.at("x-ui").at("requiredWhen"), value).get<bool>())
                        errors[(path / key).to_string()].push_back("Включите и заполните обязательное поле.");
                }
                if (schema.contains("x-ui") && schema.at("x-ui").contains("checks"))
                    for (const auto& rule : schema.at("x-ui").at("checks"))
                    {
                        auto target = rule.contains("target") ? (path / rule.at("target").get<std::string>()).to_string() : address;
                        try
                        {
                            if (Failed(rule, value)) errors[target].push_back(rule.at("message").get<std::string>());
                        }
                        catch (const std::exception& ex)
                        {
                            errors[target].push_back(std::string("Ошибка проверки — ") + ex.what());
                        }
                    }
                return;
            }
            if (value.is_array())
            {
                if (value.size() < schema.value("minItems", size_t{0}))
                    errors[address].push_back("Минимальное число элементов — " + schema.at("minItems").dump() + ".");
                if (schema.contains("maxItems") && value.size() > schema.at("maxItems").get<size_t>())
                    errors[address].push_back("Максимальное число элементов — " + schema.at("maxItems").dump() + ".");
                for (size_t i = 0; i < value.size(); ++i)
                    Collect(schema.at("items"), value.at(i), path / i, errors);
                return;
            }
            auto message = Check(schema, schema, value, "");
            if (message.empty()) return;
            if (value.is_number() && schema.contains("minimum") && value < schema.at("minimum"))
                message = "Минимальное значение — " + schema.at("minimum").dump() + ".";
            else if (value.is_number() && schema.contains("maximum") && value > schema.at("maximum"))
                message = "Максимальное значение — " + schema.at("maximum").dump() + ".";
            else if (message.starts_with(": ")) message.erase(0, 2);
            errors[address].push_back(message);
        }

        /// Назначает безопасную цель перехода. Кнопки удаления не получают фокус.
        std::string FocusTarget(const Json& row)
        {
            if (row.at("action") == "enable") return "enable";
            if (row.at("kind") == "array") return "add";
            if (row.at("kind") == "object" || row.at("readOnly") == true || row.at("kind") == "null")
                return "group";
            return "field";
        }

        /// Формирует подсказки и единый список в порядке формы, сохраняя исходные пути.
        void Attach(Json& rows, const Issues& errors)
        {
            std::map<std::string,size_t> visible;
            std::map<size_t,Json> grouped;
            for (size_t i = 0; i < rows.size(); ++i)
            {
                rows[i]["error"] = "";
                if (!errors.empty()) visible.emplace(rows[i].at("path").get<std::string>(), i);
            }
            for (const auto& [key, messages] : errors)
            {
                Json::json_pointer pointer(key);
                while (!visible.contains(pointer.to_string())) pointer = pointer.parent_pointer();
                auto path = pointer.to_string();
                auto index = visible.at(path);
                auto& row = rows.at(index);
                auto& text = row.at("error").get_ref<std::string&>();
                for (const auto& message : messages)
                {
                    if (!text.empty()) text += "\n";
                    if (path != key) text += key + " — ";
                    text += message;
                    grouped[index].push_back({{"path",key},{"target",path},{"focus",FocusTarget(row)},
                        {"title",row.at("title")},{"message",message}});
                }
            }
            Json list = Json::array();
            for (auto& [index, entries] : grouped)
                for (auto& entry : entries) list.push_back(std::move(entry));
            rows.front()["issueCount"] = list.size();
            rows.front()["issues"] = std::move(list);
        }

        /// Обходит вложенные объекты снизу вверх. При чтении сверяет результат без изменения файла.
        void Process(const Json& s, Json& obj, const Json::json_pointer& path, bool verify)
        {
            if (s.at("type") == "variant") return;
            if (obj.is_array())
            {
                for (size_t i = 0; i < obj.size(); ++i) Process(s.at("items"), obj.at(i), path / i, verify);
                return;
            }
            if (!obj.is_object()) return;
            const auto& props = s.at("properties");
            for (const auto& [key, child] : props.items())
                if (obj.contains(key)) Process(child, obj.at(key), path / key, verify);
            for (const auto& [key, child] : props.items())
            {
                if (!child.contains("x-ui")) continue;
                const auto& field = child.at("x-ui");
                if (!field.contains("compute")) continue;
                auto result = Eval(field.at("compute"), obj);
                auto type = child.at("type").get<std::string>();
                if (type == "integer" && result.is_number_float())
                {
                    auto n = result.get<double>();
                    if (std::trunc(n) != n || std::abs(n) > 9007199254740991.) Invalid(key + " — требуется точное целое");
                    result = static_cast<int64_t>(n);
                }
                if (type != result.type_name() && !(type == "integer" && result.is_number_integer()))
                    Invalid((path / key).to_string() + " — тип результата должен быть " + type);
                if (verify)
                {
                    if (!obj.contains(key) || obj.at(key) != result) Invalid((path / key).to_string() + " — неверный результат формулы");
                }
                else obj[key] = std::move(result);
            }
            if (!verify) return;
            for (const auto& [key, child] : props.items())
            {
                if (!child.contains("x-ui")) continue;
                const auto& field = child.at("x-ui");
                if (field.contains("requiredWhen") && Eval(field.at("requiredWhen"),obj).get<bool>() && !obj.contains(key))
                    Invalid((path / key).to_string() + " — обязательное поле");
            }
            if (s.contains("x-ui") && s.at("x-ui").contains("checks"))
                for (const auto& rule : s.at("x-ui").at("checks"))
                    if (Failed(rule, obj))
                        Invalid(path.to_string() + " — " + rule.at("message").get<std::string>());
        }

        /// Проверяет структуру до построения контролов, в том числе скрытые необязательные поля.
        void InspectForm(const Json& s, int depth, bool extended, bool property = false, bool modern = false)
        {
            if (depth > 16) Invalid("слишком глубокая форма");
            auto t = s.at("type").get<std::string>();
            static const Json emptyUi = Json::object();
            const auto& ui = s.contains("x-ui") ? s.at("x-ui") : emptyUi;
            std::string allowed = depth ? " control label hint order " : " version editor id control label hint order ";
            if (extended && property) allowed += "visibleWhen requiredWhen compute ";
            if (modern && property) allowed += "source trim arguments textMode labels aliases members ";
            if (extended && t == "object") allowed += "checks ";
            FormKeys(ui, allowed);
            ui.value("label", "");
            ui.value("hint", "");
            if (ui.contains("order"))
            {
                if (t != "object" || !ui.at("order").is_array()) Invalid("x-ui.order");
                std::set<std::string> seen;
                for (const auto& entry : ui.at("order"))
                {
                    auto name = entry.get<std::string>();
                    if (!s.at("properties").contains(name) || !seen.insert(name).second)
                        Invalid("неизвестный или повторный ключ x-ui.order — " + name);
                }
            }
            auto control = ui.value("control", "");
            std::string keys = depth ? " " : " $schema $id ";
            keys += " type title description x-ui ";
            s.value("title", "");
            s.value("description", "");
            if (ui.contains("control") && !(t == "string" &&
                (s.contains("enum") ? control == "select" : control == "multiline" || control == "text")))
                Invalid("несовместимый x-ui.control");
            if (t == "object")
            {
                keys += "properties required additionalProperties ";
                const auto& props = s.at("properties");
                if (!props.is_object()) Invalid("properties");
                for (const auto& key : s.value("required", Json::array()))
                    if (!props.contains(key.get<std::string>())) Invalid("ключ required отсутствует в properties");
                for (const auto& child : props) InspectForm(child, depth + 1, extended, true, modern);
                if (extended) InspectRules(s, ui);
            }
            else if (t == "array")
            {
                keys += "items minItems maxItems ";
                InspectForm(s.at("items"), depth + 1, extended, false, modern);
            }
            else
            {
                keys += "default ";
                if (t == "variant") keys += "branches ";
                if (t == "string") keys += "enum minLength maxLength ";
                if (t == "integer" || t == "number") keys += "minimum maximum ";
                if (s.contains("default") && t != "variant")
                {
                    FormKeys(s, keys);
                    if (auto error = Check(s, s, s.at("default"), "default"); !error.empty()) Invalid(error);
                }
            }
            FormKeys(s, keys);
            for (auto [lo, hi] : { std::pair{"minimum","maximum"}, {"minItems","maxItems"}, {"minLength","maxLength"} })
                if (s.contains(lo) && s.contains(hi) && s.at(lo) > s.at(hi)) Invalid("минимум больше максимума");
        }

        /// Создаёт черновик с обязательными ключами, включая вложенные объекты.
        Json Initial(const Json& s)
        {
            const auto& t = s.at("type");
            if (t == "object")
            {
                Json result = Json::object();
                for (const auto& name : s.value("required", Json::array()))
                {
                    auto key = name.get<std::string>();
                    result[key] = Initial(s.at("properties").at(key));
                }
                return result;
            }
            if (t == "array") return Json::array();
            if (s.contains("default")) return s.at("default");
            if (s.contains("enum")) return s.at("enum").front();
            if (t == "string") return "";
            if (t == "boolean") return false;
            if (t == "null") return nullptr;
            return 0;
        }

        /// Разворачивает локальные определения для представления. Строгая проверка использует исходник.
        Json Expand(const Json& root, const Json& s, size_t& budget, int depth = 0)
        {
            if (depth > 40 || budget == 0) Invalid("слишком сложная схема");
            --budget;
            auto child = [&](const Json& node) { return Expand(root, node, budget, depth + 1); };
            Json result = s.contains("$ref") ? child(Resolve(root, s.at("$ref"))) : Json::object();
            for (const auto& [key, value] : s.items())
            {
                if (key == "$ref" || key == "$defs") continue;
                if (key == "properties")
                {
                    if (!result.contains(key)) result[key] = Json::object();
                    for (const auto& [name, property] : value.items())
                    {
                        if (result[key].contains(name) && result[key].at(name) != child(property))
                            Invalid("повторное определение свойства " + name);
                        result[key][name] = child(property);
                    }
                }
                else if (key == "anyOf" || key == "oneOf" || key == "allOf")
                {
                    if (result.contains(key) && key != "allOf") Invalid("повторное определение " + key);
                    for (const auto& branch : value) result[key].push_back(child(branch));
                }
                else if (key == "items" || key == "if" || key == "then" || key == "else" || key == "not")
                    result[key] = child(value);
                else if (key == "required" && result.contains(key))
                {
                    for (const auto& name : value)
                        if (std::find(result[key].begin(), result[key].end(), name) == result[key].end())
                            result[key].push_back(name);
                }
                else if (key == "x-ui" && result.contains(key)) result[key].update(value);
                else
                {
                    if (key == "type" && result.contains(key) && result[key] != value) Invalid("конфликт типов $ref");
                    result[key] = value;
                }
            }
            if (result.contains("x-ui"))
            {
                const auto& meta = result.at("x-ui");
                std::string keys = " label hint control order compute visibleWhen requiredWhen checks uniqueBy anyPresent preferred labels jsonLabel source regexSyntax format trim members aliases arguments textMode ";
                if (!depth) keys += "version id editor toolbar navigation tables collections dialogs inspector preview dataSources ";
                FormKeys(meta,keys);
            }
            if ((result.contains("then") || result.contains("else")) && !result.contains("if"))
                Invalid("ветвь без if");
            auto t = result.value("type", "");
            for (auto key : {"minimum","maximum"})
                if (result.contains(key) && !t.empty() && t != "number" && t != "integer") Invalid("граница у нечислового поля");
            if (result.contains("enum") && !t.empty() && t != "string") Invalid("enum требует string");
            if (result.contains("const") && !t.empty() &&
                !Check(root,Json{{"type",t}},result.at("const"),"").empty()) Invalid("тип const");
            if (result.contains("x-ui"))
            {
                const auto& meta = result.at("x-ui");
                if (meta.contains("preferred") && (!meta.at("preferred").is_number_unsigned() ||
                    (!result.contains("anyOf") && !result.contains("oneOf")))) Invalid("preferred требует индекс варианта");
                if (meta.contains("control") && meta.at("control") != "variant" &&
                    meta.at("control") != "text" && meta.at("control") != "select" &&
                    meta.at("control") != "multiline") Invalid("неизвестный control");
            }
            if (result.contains("allOf"))
            {
                auto base = t;
                for (const auto& branch : result.at("allOf"))
                    if (branch.contains("type"))
                    {
                        if (!base.empty() && branch.at("type") != base) Invalid("конфликт типов allOf");
                        base = branch.at("type").get<std::string>();
                    }
            }
            if (result.contains("properties") && !t.empty() && t != "object") Invalid("properties требует object");
            if (result.contains("items") && !t.empty() && t != "array") Invalid("items требует array");
            if (result.contains("pattern") && !t.empty() && t != "string") Invalid("pattern требует string");
            if (result.contains("default") && !Check(root, s, result.at("default"), "").empty())
                Invalid("default не соответствует схеме");
            return result;
        }

        /// Добавляет поля составных ограничений в единый набор доступных редакторов.
        void IncludeFields(Json& fields, const Json& part, bool conditional)
        {
            if (part.contains("properties"))
                for (const auto& [key, child] : part.at("properties").items())
                {
                    if (!fields.contains(key)) fields[key] = child;
                    else if (child.contains("type") && fields.at(key).contains("type") &&
                             child.at("type") != fields.at(key).at("type"))
                    {
                        if (!conditional) Invalid("несовместимые типы allOf — " + key);
                        fields[key] = Json{{"anyOf",Json::array({fields.at(key),child})}};
                    }
                }
            if (part.contains("allOf"))
                for (const auto& branch : part.at("allOf")) IncludeFields(fields, branch, conditional);
            for (auto key : {"then","else"})
                if (part.contains(key)) IncludeFields(fields, part.at(key), true);
        }

        /// Создаёт проекцию для существующего механизма форм. Вариант редактируется одним JSON-значением.
        Json Shape(const Json& s, int depth = 0)
        {
            if (depth > 16) Invalid("слишком глубокая форма");
            Json result = Json::object();
            for (auto key : {"title","description","default","enum","minimum","maximum","minLength","maxLength",
                             "minItems","maxItems","required","additionalProperties"})
                if (s.contains(key)) result[key] = s.at(key);
            static const Json emptyUi = Json::object();
            const auto& ui = s.contains("x-ui") ? s.at("x-ui") : emptyUi;
            Json display = Json::object();
            for (auto key : {"label","hint","control","order","checks","compute","visibleWhen","requiredWhen","source","trim","arguments","textMode","labels","aliases","members"})
                if (ui.contains(key)) display[key] = ui.at(key);
            if (!depth)
            {
                display["version"] = "1.3";
                display["editor"] = ui.at("editor");
                display["id"] = ui.at("id");
            }
            if (s.contains("const") && s.at("const").is_structured()) Invalid("нужен скаляр const");
            if (s.contains("const") && !result.contains("default")) result["default"] = s.at("const");
            auto type = s.value("type", "");
            if (type.empty() && s.contains("properties")) type = "object";
            if (type.empty() && s.contains("allOf"))
                for (const auto& branch : s.at("allOf"))
                    if (branch.contains("type")) { type = branch.at("type").get<std::string>(); break; }
            if (type.empty() && s.contains("enum")) type = "string";
            if (type.empty() && s.contains("const")) type = s.at("const").type_name();
            if (type.empty() && (s.contains("anyOf") || s.contains("oneOf")))
            {
                const auto& variants = s.contains("oneOf") ? s.at("oneOf") : s.at("anyOf");
                if (display.contains("control") && display.at("control") != "variant") Invalid("нужен control variant");
                display.erase("control");
                if (!display.contains("hint")) display["hint"] = "Значение JSON. Строки вводите в кавычках.";
                const auto& first = variants.at(ui.value("preferred",size_t{0}));
                result["type"] = "variant";
                result["branches"] = s;
                if (display.contains("compute")) Invalid("формула требует конкретный тип");
                if (!result.contains("default")) result["default"] = Initial(Shape(first,depth + 1));
            }
            else
            {
                if (type.empty()) Invalid("полю нужен type или вариант схемы");
                result["type"] = type;
            }
            if (type == "object")
            {
                Json fields = Json::object();
                IncludeFields(fields,s,false);
                if (s.contains("allOf"))
                    for (const auto& branch : s.at("allOf"))
                        for (const auto& key : branch.value("required",Json::array()))
                        {
                            if (!result.contains("required")) result["required"] = Json::array();
                            auto& required = result.at("required");
                            if (std::find(required.begin(),required.end(),key) == required.end()) required.push_back(key);
                        }
                result["properties"] = Json::object();
                for (const auto& [key, field] : fields.items()) result["properties"][key] = Shape(field,depth + 1);
            }
            if (type == "array") result["items"] = Shape(s.at("items"),depth + 1);
            if (!display.empty()) result["x-ui"] = std::move(display);
            return result;
        }

        /// Разрешает относительный указатель в описании полей, без обращения к данным пользователя.
        const Json& SchemaAt(const Json& start, const std::string& path)
        {
            Json::json_pointer pointer(path);
            std::vector<std::string> tokens;
            while (!pointer.empty()) { tokens.push_back(pointer.back()); pointer.pop_back(); }
            auto node = &start;
            for (auto i = tokens.rbegin(); i != tokens.rend(); ++i)
            {
                if (!node->contains("properties") || !node->at("properties").contains(*i))
                    Invalid("неизвестный путь " + path);
                node = &node->at("properties").at(*i);
            }
            return *node;
        }

        /// Проверяет контексты выбора, таблицы и ссылки на диалоги до первой команды.
        void Layout(const Json& ui, const Json& shape)
        {
            auto editor = ui.at("editor").get<std::string>();
            if (editor != "form" && editor != "tableInspector") Invalid("неизвестный editor");
            auto dialogs = ui.value("dialogs", Json::object());
            if (!dialogs.is_object()) Invalid("dialogs");
            std::set<std::string> used;
            auto collection = [&](const Json& config, const Json& base, const std::string& scope) -> const Json&
            {
                const auto& source = config.at("source");
                FormKeys(source, " scope path ");
                if (source.at("scope").get<std::string>() != scope) Invalid("неверный scope " + scope);
                const auto& list = SchemaAt(base, source.at("path").get<std::string>());
                if (!config.contains("columns") && !config.contains("key") && list.value("x-ui",Json::object()).contains("members"))
                    return list;
                if (list.at("type") != "array") Invalid("источник должен быть массивом");
                if (config.contains("columns") || config.contains("key"))
                    if (list.at("items").at("type") != "object")
                    Invalid("коллекция требует массив объектов");
                const auto& item = list.at("items");
                for (auto k : {"label","addText","emptyText"}) config.value(k,"");
                for (auto k : {"confirmDelete","omitEmpty"}) config.value(k,false);
                if (config.contains("createDialog"))
                {
                    auto name = config.at("createDialog").get<std::string>();
                    const auto& dialog = dialogs.at(name);
                    FormKeys(dialog," title confirmText fields ");
                    dialog.value("confirmText","");
                    if (!dialog.at("fields").is_array() || dialog.at("title").get<std::string>().empty()) Invalid("диалог " + name);
                    if (dialog.at("fields").empty()) Invalid("нужны поля диалога");
                    std::set<std::string> paths;
                    for (const auto& f : dialog.at("fields"))
                    {
                        auto path = f.get<std::string>();
                        for (const auto& old : paths)
                            if (old == path || old.starts_with(path + "/") || path.starts_with(old + "/"))
                                Invalid("пересекающиеся поля диалога");
                        paths.insert(path);
                        SchemaAt(item,path);
                    }
                    used.insert(name);
                }
                return item;
            };
            if (editor == "tableInspector")
            {
                const auto& nav = ui.at("navigation");
                FormKeys(nav,  " source nextId key title search createDialog confirmDelete label addText emptyText ");
                nav.value("nextId",false);
                if (ui.contains("dataSources"))
                {
                    const auto& sources = ui.at("dataSources");
                    if (!sources.is_object()) Invalid("dataSources");
                    for (const auto& source : sources)
                    {
                        FormKeys(source," type title columns mapping indices recordType ");
                        auto type = source.at("type").get<std::string>();
                        if (type != "json" && type != "tsv" && type != "sharedParameters") Invalid("тип источника");
                        if (source.at("title").get<std::string>().empty() || source.at("columns").get<std::vector<std::string>>().empty() ||
                            !source.at("mapping").is_object() || source.at("mapping").empty()) Invalid("описание источника");
                        if (type == "tsv")
                        {
                            if (!source.at("indices").is_object()) Invalid("indices");
                            for (const auto& pos : source.at("indices")) if (!pos.is_number_unsigned()) Invalid("indices");
                            source.value("recordType","");
                        }
                    }
                }
                const auto& item = collection(nav,shape,"root");
                if (nav.contains("confirmDelete")) nav.at("confirmDelete").get<bool>();
                for (auto key : {"key","title"})
                {
                    const auto& type = SchemaAt(item,nav.at(key).get<std::string>()).at("type");
                    if (type != "string" && type != "integer") Invalid("нужен строковый или целый ключ навигации");
                }
                for (const auto& field : nav.value("search",std::vector<std::string>{})) SchemaAt(item,field);
                std::set<std::string> ids;
                std::set<std::string> sources;
                auto registerList = [&](const Json& spec) -> const Json&
                {
                    const auto& element = collection(spec,item,"navigationItem");
                    auto path = spec.at("source").at("path").get<std::string>();
                    for (const auto& other : sources)
                        if (other == path || other.starts_with(path + "/") || path.starts_with(other + "/"))
                            Invalid("пересекающиеся источники коллекций");
                    sources.insert(path);
                    if (spec.value("omitEmpty",false))
                    {
                        Json::json_pointer ptr(path);
                        auto required = SchemaAt(item,ptr.parent_pointer().to_string()).value("required",Json::array());
                        if (std::find(required.begin(),required.end(),Json(ptr.back())) != required.end())
                            Invalid("нельзя скрывать обязательную коллекцию");
                    }
                    return element;
                };
                if (ui.contains("collections") && !ui.at("collections").is_array()) Invalid("collections");
                for (const auto& spec : ui.value("collections",Json::array()))
                {
                    FormKeys(spec," source title display createDialog addText confirmDelete omitEmpty ");
                    if (spec.at("title").get<std::string>().empty()) Invalid("название коллекции");
                    SchemaAt(registerList(spec),spec.value("display",""));
                }
                if (!ui.at("tables").is_array() || ui.at("tables").empty()) Invalid("tables");
                for (const auto& table : ui.at("tables"))
                {
                    FormKeys(table, " defaults id title source columns createDialog addText emptyText confirmDelete omitEmpty ");
                    if (table.at("title").get<std::string>().empty()) Invalid("title таблицы");
                    auto id = table.at("id").get<std::string>();
                    if (id.empty() || !ids.insert(id).second) Invalid("id таблицы");
                    const auto& row = registerList(table);
                    if (table.contains("defaults"))
                    {
                        if (!table.at("defaults").is_object()) Invalid("defaults");
                        for (const auto& pair : table.at("defaults").items()) row.at("properties").at(pair.key());
                    }
                    if (!table.at("columns").is_array() || table.at("columns").empty()) Invalid("columns");
                    for (const auto& column : table.at("columns"))
                    {
                        FormKeys(column," field label ");
                        SchemaAt(row,column.at("field").get<std::string>());
                        if (column.at("label").get<std::string>().empty()) Invalid("label");
                    }
                }
            }
            else if (ui.contains("navigation") || ui.contains("tables") || ui.contains("collections")) Invalid("для таблиц нужен tableInspector");
            if (used.size() != dialogs.size()) Invalid("неиспользуемый диалог");
            if (ui.contains("inspector"))
            {
                FormKeys(ui.at("inspector")," commitMode ");
                auto mode = ui.at("inspector").at("commitMode");
                if (mode != "live" && mode != "explicit") Invalid("commitMode");
            }
            if (ui.contains("preview") && ui.at("preview").empty()) Invalid("нужна область предпросмотра");
            for (const auto& scope : ui.value("preview",std::vector<std::string>{}))
                if (scope != "document" && scope != "navigationItem" && scope != "tableRow") Invalid("preview");
            for (const auto& action : ui.value("toolbar",std::vector<std::string>{}))
                if (action != "new" && action != "open" && action != "undo" && action != "save" &&
                    action != "validate" && action != "preview") Invalid("неизвестная команда " + action);
        }

        /// Проверяет ссылки на соседние поля до открытия даже пустого документа.
        void CheckBindings(const Json& shape, const Json& sources)
        {
            if (shape.contains("items")) CheckBindings(shape.at("items"),sources);
            if (!shape.contains("properties")) return;
            const auto& fields = shape.at("properties");
            for (const auto& [name,field] : fields.items())
            {
                auto meta = field.value("x-ui",Json::object());
                if (meta.contains("source") && !sources.empty())
                {
                    const auto& catalog = sources.at(meta.at("source").get<std::string>());
                    std::set<std::string> targets;
                    for (const auto& target : catalog.at("mapping"))
                    {
                        auto key = target.get<std::string>();
                        const auto& dest = fields.at(key);
                        if (!targets.insert(key).second || dest.at("type") != "string" ||
                            dest.value("x-ui",Json::object()).contains("compute")) Invalid("поле справочника");
                    }
                    if (!targets.contains(name)) Invalid("сопоставление не заполняет поле источника");
                }
                for (auto key : {"arguments","aliases","labels"})
                {
                    if (!meta.contains(key)) continue;
                    if (!meta.at(key).is_object()) Invalid(key);
                    auto choices = field.at("enum").get<std::vector<std::string>>();
                    for (const auto& [code,value] : meta.at(key).items())
                    {
                        auto target = value.get<std::string>();
                        if (std::find(choices.begin(),choices.end(),code) == choices.end()) Invalid(key);
                        if (std::string(key) == "arguments" && (target == name || !fields.contains(target) ||
                            fields.at(target).value("x-ui",Json::object()).contains("compute"))) Invalid(key);
                        if (std::string(key) == "aliases" && (meta.at(key).contains(target) ||
                            std::find(choices.begin(),choices.end(),target) == choices.end())) Invalid(key);
                    }
                }
                CheckBindings(field,sources);
            }
        }

        /// Проверяет настройки правил даже у необязательных свойств пустого документа.
        void Rules13(const Json& s, const Json& shape)
        {
            static const Json emptyUi = Json::object();
            const auto& ui = s.contains("x-ui") ? s.at("x-ui") : emptyUi;
            if (ui.contains("uniqueBy"))
            {
                const auto& rule = ui.at("uniqueBy");
                FormKeys(rule," path message ");
                if (shape.at("type") != "array" || rule.at("message").get<std::string>().empty()) Invalid("uniqueBy");
                const auto& t = SchemaAt(shape.at("items"),rule.at("path").get<std::string>()).at("type");
                if (t != "string" && t != "integer") Invalid("uniqueBy требует строку или целое число");
            }
            if (ui.contains("anyPresent"))
            {
                const auto& rule = ui.at("anyPresent");
                FormKeys(rule," paths message target ");
                auto paths = rule.at("paths").get<std::vector<std::string>>();
                if (paths.empty() || rule.at("message").get<std::string>().empty() || shape.at("type") != "object")
                    Invalid("anyPresent");
                for (const auto& pointer : paths) SchemaAt(shape,pointer);
                SchemaAt(shape,rule.value("target",""));
            }
            if (ui.contains("regexSyntax") && (!ui.at("regexSyntax").is_boolean() || shape.at("type") != "string")) Invalid("regexSyntax требует строку");
            if (ui.contains("format") && (ui.at("format") != "guid" || shape.at("type") != "string")) Invalid("неизвестный format");
            if (ui.contains("textMode") && (shape.at("type") != "variant" || (ui.at("textMode") != "string" && ui.at("textMode") != "lines"))) Invalid("textMode");
            if (ui.contains("members"))
            {
                if (shape.at("type") != "variant" || !ui.at("members").is_array() || ui.at("members").empty()) Invalid("members");
                std::set<std::string> seen;
                for (const auto& member : ui.at("members"))
                {
                    FormKeys(member," key type title addText prefix ");
                    auto key = member.at("key").get<std::string>();
                    if (!seen.insert(key).second || member.at("title").get<std::string>().empty() ||
                        member.at("addText").get<std::string>().empty()) Invalid("members.key");
                    const auto& rule = s.at("anyOf").at(0).at("properties").at(key).at("anyOf").at(0);
                    if (rule.at("type") != member.at("type") ||
                        (member.at("type") != "integer" && member.at("type") != "string")) Invalid("members.type");
                }
            }
            if (s.contains("properties"))
                for (const auto& [key, child] : s.at("properties").items())
                    Rules13(child,shape.at("properties").at(key));
            if (s.contains("items")) Rules13(s.at("items"),shape.at("items"));
        }

        /// Путь дочернего поля всегда экранируется по RFC 6901.
        void Diagnose13(const Json& s, const Json& v, Json::json_pointer path, Issues& errors)
        {
            const auto address = path.to_string();
            auto report = [&](const std::string& location, const std::string& reason)
            {
                auto& messages = errors[location];
                if (std::find(messages.begin(),messages.end(),reason) == messages.end()) messages.push_back(reason);
            };
            static const Json emptyUi = Json::object();
            const auto& ui = s.contains("x-ui") ? s.at("x-ui") : emptyUi;
            if (v.is_array() && ui.contains("uniqueBy"))
            {
                const auto& rule = ui.at("uniqueBy");
                auto suffix = rule.at("path").get<std::string>();
                Json::json_pointer ptr(suffix);
                std::map<std::string,size_t> seen;
                for (size_t i = 0; i < v.size(); ++i)
                {
                    if (!v.at(i).contains(ptr)) continue;
                    auto [it, first] = seen.emplace(v.at(i).at(ptr).dump(),i);
                    if (first) continue;
                    for (size_t row : {it->second,i})
                        report((path / row).to_string() + suffix,rule.at("message").get<std::string>());
                }
            }
            if (v.is_object() && ui.contains("anyPresent"))
            {
                const auto& rule = ui.at("anyPresent");
                bool found = false;
                for (const auto& field : rule.at("paths"))
                {
                    Json::json_pointer ptr(field.get<std::string>());
                    if (!v.contains(ptr)) continue;
                    const auto& data = v.at(ptr);
                    if (data.is_string() ? !data.get_ref<const std::string&>().empty() : !data.empty()) found = true;
                }
                if (!found) report(address + rule.value("target",""),rule.at("message").get<std::string>());
            }
            if (v.is_object() && s.contains("required"))
                for (const auto& field : s.at("required"))
                {
                    auto name = field.get<std::string>();
                    if (!v.contains(name)) report((path / name).to_string(),"Заполните обязательное поле.");
                }
            if (v.is_object() && s.contains("properties"))
                for (const auto& [key, child] : s.at("properties").items())
                    if (v.contains(key)) Diagnose13(child,v.at(key),path / key,errors);
            if (v.is_array() && s.contains("items"))
                for (size_t i = 0; i < v.size(); ++i) Diagnose13(s.at("items"),v.at(i),path / i,errors);
            if (s.contains("allOf"))
                for (const auto& branch : s.at("allOf")) Diagnose13(branch,v,path,errors);
            if (s.contains("if"))
            {
                auto key = Check(s,s.at("if"),v,"").empty() ? "then" : "else";
                if (s.contains(key)) Diagnose13(s.at(key),v,path,errors);
            }
            Json local = Json::object();
            for (auto key : {"type","const","not","pattern","anyOf","oneOf","enum","minimum","maximum",
                             "minLength","maxLength","minItems","maxItems"})
                if (s.contains(key)) local[key] = s.at(key);
            if (ui.contains("anyPresent")) local.erase("anyOf");
            if (ui.contains("regexSyntax") || ui.contains("format")) local["x-ui"] = ui;
            if (ui.contains("members"))
            {
                for (const auto& entry : MemberEntries(v,ui.at("members"),address))
                {
                    const auto& member = ui.at("members").at(entry.at("member").get<size_t>());
                    auto pointer = entry.at("path").get<std::string>();
                    auto suffix = Json::json_pointer(pointer.substr(address.size()));
                    const auto& rule = s.at("anyOf").front().at("properties").at(member.at("key").get<std::string>()).at("anyOf").front();
                    auto problem = Check(rule,rule,v.at(suffix),"");
                    if (!problem.empty()) report(pointer,problem.substr(2));
                }
            }
            auto error = Check(local,local,v,"");
            if (!error.empty() && !errors.contains(address)) report(address,error.substr(2));
        }

        /// Выбирает проекцию, не меняя исходные ограничения схемы.
        const Json& Fields(const Preset& p)
        {
            return p.expanded.is_null() ? p.schema : p.ui;
        }

        /// Дополняет базовую проверку формы правилами расширенного профиля.
        void FormIssues(const Preset& p, const Json& value, Issues& errors)
        {
            Collect(Fields(p),value,Json::json_pointer{},errors);
            if (!p.expanded.is_null()) Diagnose13(p.expanded,value,Json::json_pointer{},errors);
        }

        /// Меняет только оболочку значения. Вложенные числа остаются в точном представлении.
        bool ConvertVariant(const Json& rule, const Json& value, Json& result)
        {
            if (!rule.contains("branches") || (value.is_array() && value.size() != 1)) return false;
            result = value.is_array() ? value.front() : Json::array({value});
            const auto& schema = rule.at("branches");
            return Check(schema,schema,Document::Parse(Render(result)).At(),"").empty();
        }

        /// Строит строки представления и привязывает их к узлам неизменяемой схемы.
        void Rows(const Json& s, const Json* v, Json::json_pointer path, std::string label,
                  bool optional, bool item, Json& rows, std::vector<const Json*>& rules)
        {
            if (rows.size() >= 12000) Invalid("больше 12000 строк формы");
            std::string kind = s.at("type");
            if (s.contains("enum")) kind = "select";
            static const Json emptyUi = Json::object();
            const auto& ui = s.contains("x-ui") ? s.at("x-ui") : emptyUi;
            kind = ui.value("control", kind);
            std::string value;
            if (v && kind != "array" && kind != "object")
                value = kind != "variant" && v->is_string() ? v->get<std::string>() : Render(*v);
            auto address = path.to_string();
            // Формируем строку сразу в конечном контейнере без временных массивов пар.
            auto& field = rows.emplace_back(Json::object());
            field.get_ref<Json::object_t&>().reserve(15);
            field["path"] = address;
            field["depth"] = std::count(address.begin(),address.end(),'/');
            field["title"] = ui.value("label",s.value("title",label));
            field["hint"] = ui.value("hint",s.value("description",""));
            field["kind"] = kind;
            field["options"] = s.value("enum",Json::array());
            field["value"] = value;
            field["present"] = v != nullptr;
            field["readOnly"] = ui.contains("compute");
            field["action"] = ui.contains("compute") ? "" : item ? "remove" : optional ? (v ? "disable" : "enable") : "";
            if (ui.contains("labels") && s.contains("enum"))
            {
                Json keys = Json::array(), captions = Json::array();
                for (const auto& option : s.at("enum"))
                {
                    auto name = option.get<std::string>();
                    if (ui.contains("aliases") && ui.at("aliases").contains(name))
                    {
                        if (value == name) rows.back()["value"] = ui.at("aliases").at(name);
                        continue;
                    }
                    keys.push_back(option);
                    captions.push_back(ui.at("labels").value(name,name));
                }
                rows.back()["options"] = std::move(keys);
                rows.back()["captions"] = std::move(captions);
            }
            if (ui.contains("source")) rows.back()["source"] = ui.at("source");
            if (kind == "variant" && v && ui.contains("textMode"))
            {
                bool list = ui.at("textMode") == "lines";
                bool plain = list ? v->is_array() : v->is_string();
                std::string text;
                if (plain && list)
                {
                    for (const auto& token : *v)
                    {
                        if (!token.is_string()) { plain = false; break; }
                        const auto& line = token.get_ref<const std::string&>();
                        if (line.empty() || line.find_first_of("\r\n") != std::string::npos) { plain = false; break; }
                        if (!text.empty()) text += "\r\n";
                        text += line;
                    }
                }
                else if (plain) text = v->get<std::string>();
                rows.back()["plain"] = plain ? Json(text) : Json(nullptr);
                rows.back()["formatLabel"] = list ? "По строкам" : "Строка";
                rows.back()["hint"] = list ? "Одно значение в строке или массив JSON." : "JSON позволяет ввести число или строку в кавычках.";
                rows.back()["action"] = "";
            }
            if (kind == "variant" && v && !ui.contains("textMode") && !ui.contains("members"))
            {
                Json converted;
                rows.back()["convert"] = ConvertVariant(s,*v,converted)
                    ? (v->is_array() ? "В одно значение" : "В массив") : "";
            }
            rules.push_back(&s);
            if (!v) return;
            if (ui.contains("members"))
            {
                const auto& members = ui.at("members");
                for (const auto& entry : MemberEntries(*v,members,address))
                {
                    const auto& member = s.at("x-ui").at("members").at(entry.at("member").get<size_t>());
                    auto pointer = entry.at("path").get<std::string>();
                    Rows(member,&v->at(Json::json_pointer(pointer.substr(address.size()))),
                         Json::json_pointer(pointer),"",false,false,rows,rules);
                }
            }
            if (kind == "object")
            {
                auto required = s.value("required", Json::array());
                auto order = ui.value("order", std::vector<std::string>{});
                std::set<std::string> listed(order.begin(), order.end());
                for (const auto& [key, child] : s.at("properties").items())
                    if (!listed.contains(key)) order.push_back(key);
                for (const auto& key : order)
                {
                    const auto& child = s.at("properties").at(key);
                    auto field = child.value("x-ui", Json::object());
                    if (field.contains("visibleWhen") && !Eval(field.at("visibleWhen"), *v).get<bool>()) continue;
                    bool needed = field.contains("requiredWhen") && Eval(field.at("requiredWhen"), *v).get<bool>();
                    auto index = rows.size();
                    Rows(child, v->contains(key) ? &v->at(key) : nullptr, path / key, key,
                        std::find(required.begin(),required.end(),key) == required.end(), false, rows, rules);
                    if (needed) rows.at(index).at("title").get_ref<std::string&>() += " *";
                }
            }
            if (kind == "array")
                for (size_t i = 0; i < v->size(); ++i)
                    Rows(s.at("items"), &v->at(i), path / i, "№ " + std::to_string(i + 1), false, true, rows, rules);
        }
    }

    /// Проверяет профиль универсальных форм независимо от специализированного аудита.
    Preset LoadForm(const std::string& file)
    {
        Preset p;
        p.schema = Document::Parse(ReadFileText(file)).At();
        const auto& ui = p.schema.at("x-ui");
        bool modern = ui.at("version") == "1.3";
        if (!modern && ((ui.at("version") != "1.1" && ui.at("version") != "1.2") || ui.at("editor") != "form" || ui.at("id").get<std::string>().empty()
            || p.schema.at("title").get<std::string>().empty())) Invalid("нужен пресет версии 1.1–1.3");
        if (p.schema.value("$schema", "https://json-schema.org/draft/2020-12/schema") !=
            "https://json-schema.org/draft/2020-12/schema") Invalid("нужен Draft 2020-12");
        if (!modern) InspectForm(p.schema, 0, ui.at("version") == "1.2");
        std::set<const Json*> stack, done;
        Inspect(p.schema, p.schema, stack, done);
        if (modern)
        {
            if (ui.at("id").get<std::string>().empty() || p.schema.at("title").get<std::string>().empty())
                Invalid("укажите id и title");
            size_t budget = 10000;
            p.expanded = Expand(p.schema,p.schema,budget);
            p.ui = Shape(p.expanded);
            InspectForm(p.ui,0,true,false,true);
            Rules13(p.expanded,p.ui);
            Layout(ui,p.ui);
            CheckBindings(p.ui,ui.value("dataSources",Json::object()));
        }
        return p;
    }

    /// Пересчитывает черновик или сверяет вычисленные поля и бизнес-правила.
    void EvaluateForm(const Preset& p, Json& value, bool verify)
    {
        if (p.schema.at("x-ui").at("version") != "1.1")
            Process(Fields(p), value, Json::json_pointer{}, verify);
        if (verify && !p.expanded.is_null())
        {
            Issues errors;
            Diagnose13(p.expanded,value,Json::json_pointer{},errors);
            if (!errors.empty()) Invalid(errors.begin()->first + " — " + errors.begin()->second.front());
        }
    }

    /// Готовит начальное значение формы.
    Json NewForm(const Preset& p)
    {
        auto root = Initial(Fields(p));
        EvaluateForm(p, root, false);
        return root;
    }

    /// Применяет ввод к копии документа. Адреса и разрешённые действия задаёт только схема.
    FormSnapshot ProjectForm(const Preset& p, const Json& root)
    {
        FormSnapshot result{Json::array(),Render(root),{}};
        Rows(Fields(p), &root, Json::json_pointer{}, "", false, false, result.rows, result.rules);
        Issues errors;
        FormIssues(p, Document::Parse(result.preview).At(), errors);
        Attach(result.rows, errors);
        return result;
    }

    /// Применяет ввод на копии. Повторно используем только снимок той же ревизии.
    Json FormRows(const Preset& p, Json& root, const Json& request, bool feedback, const FormSnapshot* cached)
    {
        if (request.is_null()) return ProjectForm(p,root).rows;
        FormSnapshot local{Json::array(),{},{}};
        if (feedback) cached = nullptr;
        if (!cached) Rows(Fields(p), &root, Json::json_pointer{}, "", false, false, local.rows, local.rules);
        const auto& rows = cached ? cached->rows : local.rows;
        const auto& rules = cached ? cached->rules : local.rules;
        Issues errors;
        const auto& values = request.at("values");
        if (!values.is_object()) Invalid("values");
        size_t used = 0;
        for (size_t position = 0; position < rows.size(); ++position)
        {
            const auto& row = rows.at(position);
            const auto& path = row.at("path").get_ref<const std::string&>();
            if (!values.contains(path) || !row.at("present").get<bool>()) continue;
            if (row.at("readOnly") == true) Invalid(path + " — вычисляемое поле");
            auto kind = row.at("kind");
            if (kind == "object" || kind == "array" || kind == "null") Invalid(path);
            ++used;
            auto text = values.at(path).get<std::string>();
            const auto& spec = *rules.at(position);
            auto meta = spec.value("x-ui",Json::object());
            if (meta.value("trim",false))
            {
                auto first = text.find_first_not_of(" \t\r\n");
                text = first == std::string::npos ? "" : text.substr(first,text.find_last_not_of(" \t\r\n") - first + 1);
            }
            if (request.contains("plain") && request.at("plain").contains(path) && request.at("plain").at(path) == true)
            {
                if (!meta.contains("textMode")) Invalid("не поддерживается текстовый ввод");
                if (meta.at("textMode") == "string") text = Json(text).dump();
                else
                {
                    Json list = Json::array();
                    std::istringstream input(text);
                    for (std::string line; std::getline(input,line);)
                    {
                        if (!line.empty() && line.back() == '\r') line.pop_back();
                        if (!line.empty()) list.push_back(line);
                    }
                    text = list.dump();
                }
            }
            if (text == row.at("value").get<std::string>()) continue;
            if (kind == "select" && !p.expanded.is_null())
            {
                const auto& choices = row.at("options");
                if (std::find(choices.begin(),choices.end(),Json(text)) == choices.end()) Invalid("значение вне списка");
                if (meta.contains("arguments"))
                {
                    Json::json_pointer field(path);
                    auto& obj = root.at(field.parent_pointer());
                    const auto& config = meta.at("arguments");
                    auto before = config.value(obj.at(field.back()).get<std::string>(),"");
                    auto after = config.value(text,"");
                    if (before != after && !before.empty())
                    {
                        if (values.contains((field.parent_pointer() / before).to_string()))
                            Invalid("Смените вариант отдельно от его старого аргумента.");
                        obj.erase(before);
                    }
                    if (!after.empty() && !obj.contains(after))
                    {
                        const auto& parent = BoundField(p,field.parent_pointer().to_string());
                        obj[after] = Initial(parent.at("properties").at(after));
                    }
                }
            }
            Json value = text;
            if (kind == "variant")
            {
                try { value = ReadExact(text).At(); }
                catch (const std::exception&)
                {
                    if (!feedback) Invalid(path + " — ожидается значение JSON");
                    errors[path].push_back("Введите одно значение JSON.");
                    continue;
                }
            }
            else if (kind == "integer" || kind == "number" || kind == "boolean")
            {
                try
                {
                    auto parsed = Document::Parse(text);
                    auto& n = parsed.At();
                    if (kind == "boolean" ? !n.is_boolean() : kind == "integer" ? !n.is_number_integer() : !n.is_number())
                        Invalid(path);
                    value = ReadExact(text).At();
                }
                catch (const std::exception&)
                {
                    if (!feedback) Invalid(path + " — ожидается " + kind.get<std::string>());
                    errors[path].push_back(kind == "integer" ? "Введите целое число." :
                        kind == "number" ? "Введите число, используя точку для дробной части." : "Ожидается true или false.");
                    continue;
                }
            }
            root.at(Json::json_pointer(path)) = std::move(value);
        }
        if (used != values.size()) Invalid("неизвестное поле");
        if (feedback)
        {
            try
            {
                EvaluateForm(p, root, false);
                auto normalized = Document::Parse(Render(root)).At();
                Issues other;
                FormIssues(p, normalized, other);
                errors.merge(other);
                Json trial = Json::array();
                local.rules.clear();
                Rows(Fields(p), &root, Json::json_pointer{}, "", false, false, trial, local.rules);
            }
            catch (const std::exception& ex)
            {
                for (const auto& entry : values.items()) errors.try_emplace(entry.key(), 1, ex.what());
            }
            Attach(local.rows, errors);
            return std::move(local.rows);
        }
        auto action = request.value("action", "");
        if (action.empty()) return {};
        for (size_t i = 0; i < rows.size(); ++i)
        {
            const auto& row = rows.at(i);
            if (row.at("path") != request.at("path")) continue;
            Json::json_pointer path(row.at("path").get<std::string>());
            const auto& rule = *rules.at(i);
            if (action == "convert" && row.contains("convert"))
            {
                Json converted;
                if (!ConvertVariant(rule,root.at(path),converted)) Invalid("невозможно преобразовать без потери данных");
                root.at(path) = std::move(converted);
            }
            else if (action == "add" && rule.at("type") == "array" && row.at("present") == true)
            {
                auto& array = root.at(path);
                if (array.size() >= rule.value("maxItems", size_t{2000})) Invalid("достигнут предел массива");
                array.push_back(Initial(rule.at("items")));
            }
            else if (action != row.at("action").get<std::string>()) Invalid("действие недоступно");
            else if (action == "enable") root.at(path.parent_pointer())[path.back()] = Initial(rule);
            else if (action == "disable") root.at(path.parent_pointer()).erase(path.back());
            else root.at(path.parent_pointer()).erase(static_cast<size_t>(std::stoull(path.back())));
            return {};
        }
        Invalid("нет такого поля");
    }
}
