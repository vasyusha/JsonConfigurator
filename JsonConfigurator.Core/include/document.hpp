#pragma once
#include <nlohmann/json.hpp>
#include <string_view>

namespace JsonConfigurator::Core
{
    /// Универсальное дерево JSON. Порядок полей сохраняется.
    class Document
    {
    public:
        /// Объекты сохраняют порядок добавления ключей.
        using Value = nlohmann::ordered_json;

        /// Создаёт документ с произвольным корнем, по умолчанию объектом.
        explicit Document(Value root = Value::object());

        /// Читает UTF-8, отклоняя повторные ключи и чрезмерную вложенность.
        static Document Parse(std::string_view text);

        /// Возвращает значение по JSON Pointer RFC 6901. Пустой путь означает корень.
        const Value& At(std::string_view path = "") const;

        /// Применяет операции JSON Patch RFC 6902 целиком или оставляет дерево неизменным.
        void Apply(const Value& operations);

    private:
        /// Корень ревизии без служебных данных интерфейса.
        Value root_;
    };
}
