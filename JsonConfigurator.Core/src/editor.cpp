#include "editor.hpp"
#include <iterator>

namespace JsonConfigurator::Core
{
    namespace
    {
        /// Названия типов в порядке выбора свободного редактора.
        const std::vector<std::string> kinds{"Объект","Массив","Строка","Число","Логическое","null"};

        /// Кодирует один сегмент RFC 6901.
        std::string Segment(const std::string& key)
        {
            std::string result;
            for (char c : key)
                if (c == '~') result += "~0";
                else if (c == '/') result += "~1";
                else result += c;
            return result;
        }

        /// Формирует снимок для свободного редактора без преобразования чисел в double.
        Json NodeView(const Json& item, const std::string& name, const std::string& path)
        {
            size_t type = item.is_object() ? 0 : item.is_array() ? 1 : item.is_string() ? 2 :
                item.is_boolean() ? 4 : item.is_null() ? 5 : 3;
            auto children = Json::array();
            if (item.is_structured())
                for (const auto& [key, child] : item.items())
                    children.push_back(NodeView(child, item.is_array() ? "[" + key + "]" : key, path + "/" + Segment(key)));
            std::string value = item.is_structured() ? "" : item.is_string() ? item.get<std::string>() : Render(item);
            return {{"Name",name},{"Pointer",path},{"Kind",kinds[type]},{"Value",value},
                    {"Container",item.is_structured()},{"Children",std::move(children)}};
        }

        /// Создаёт значение по типу поля, не угадывая числа в строках.
        Json MakeValue(const Json& form)
        {
            const auto& kind = form.at("kind");
            auto text = form.at("value").get<std::string>();
            if (kind == kinds[0]) return Json::object();
            if (kind == kinds[1]) return Json::array();
            if (kind == kinds[2]) return text;
            if (kind == kinds[4]) return text == "true";
            if (kind == kinds[5]) return nullptr;
            auto value = ReadExact(text).At();
            if (kind != kinds[3] || (!value.is_number() && !value.is_binary()))
                throw std::invalid_argument("Введите число JSON.");
            return value;
        }

        /// Изменяет объект или массив, сохраняя порядок и содержимое переименованного контейнера.
        void EditNode(Json& root, const Json& form)
        {
            auto parent = form.at("parent").get<std::string>();
            auto& container = root.at(Json::json_pointer(parent));
            auto name = form.at("name").get<std::string>();
            auto index = form.at("index").get<int>();
            if (!container.is_structured()) { container = MakeValue(form); return; }
            if (container.is_array())
            {
                if (index < 0) container.push_back(MakeValue(form));
                else if (!container.at(index).is_structured()) container.at(index) = MakeValue(form);
                return;
            }
            if (index >= 0 && static_cast<size_t>(index) >= container.size())
                throw std::invalid_argument("Строка не найдена.");
            if (container.contains(name) && (index < 0 || std::next(container.begin(),index).key() != name))
                throw std::invalid_argument("Такое имя уже есть.");
            if (index < 0) { container[name] = MakeValue(form); return; }
            Json updated = Json::object();
            for (auto& [key, value] : container.items())
            {
                if (index-- == 0) updated[name] = value.is_structured() ? value : MakeValue(form);
                else updated[key] = value;
            }
            container = std::move(updated);
        }
    }

    /// Даёт WPF только данные для отображения и адреса выбранных элементов.
    Json EditorView(const Json& root)
    {
        return {{"Root",NodeView(root, "$", "")},{"Types",kinds}};
    }

    int QuickEdit(Json& items, int index, const std::string& action)
    {
        if (!items.is_structured() || index < 0 || static_cast<size_t>(index) >= items.size())
            throw std::invalid_argument("Выберите элемент.");
        const bool duplicate = action == "duplicate";
        if (!duplicate && action != "up" && action != "down")
            throw std::invalid_argument("Неизвестная операция.");
        const int target = index + (action == "up" ? -1 : 1);
        if (target < 0 || (!duplicate && static_cast<size_t>(target) >= items.size()))
            throw std::invalid_argument("Достигнута граница списка.");
        if (items.is_array())
        {
            if (duplicate)
            {
                const auto copy = items.at(index);
                items.insert(items.begin() + target,copy);
            }
            else items.at(index).swap(items.at(target));
        }
        else
        {
            // Перестраиваем ordered_json без сериализации и без изменения самих ключей.
            auto result = Json::object();
            std::vector<Json::const_iterator> order;
            for (auto it = items.cbegin(); it != items.cend(); ++it) order.push_back(it);
            if (!duplicate) std::swap(order.at(index),order.at(target));
            for (int i = 0; i < static_cast<int>(order.size()); ++i)
            {
                auto it = order.at(i);
                result[it.key()] = it.value();
                if (duplicate && i == index)
                {
                    const auto base = it.key() + " (копия)";
                    auto name = base;
                    for (int n = 2; items.contains(name); ++n) name = base + " " + std::to_string(n);
                    result[name] = it.value();
                }
            }
            items = std::move(result);
        }
        return target;
    }

    /// Применяет одну команду формы к рабочей копии документа.
    void Edit(Json& root, const Json& form)
    {
        const auto& action = form.at("action");
        if (action == "node") EditNode(root, form);
        else if (action == "remove")
            root = root.patch(Json::array({{{"op","remove"},{"path",form.at("path")}}}));
        else if (action == "toggle" && root.empty() && root.is_structured())
            root = root.is_array() ? Json::object() : Json::array();
        else throw std::invalid_argument("Недопустимая операция JSON.");
    }
}
