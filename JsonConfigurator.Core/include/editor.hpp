#pragma once
#include "document.hpp"

namespace JsonConfigurator::Core
{
    /// Тип дерева с сохранением порядка полей.
    using Json = Document::Value;
    /// Читает дерево с точными числовыми лексемами.
    Document ReadExact(const std::string& text);
    /// Восстанавливает исходное написание числовых значений.
    std::string Render(const Json& value);
    /// Снимок для элементов управления. Служебные поля не входят в экспорт.
    Json EditorView(const Json& root);
    /// Меняет порядок или копирует элемент, возвращает индекс результата.
    int QuickEdit(Json& items, int index, const std::string& action);
    /// Применяет ввод формы к копии дерева до публикации ревизии.
    void Edit(Json& root, const Json& form);
}
