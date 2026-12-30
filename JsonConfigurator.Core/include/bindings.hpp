#pragma once
#include "preset.hpp"

namespace JsonConfigurator::Core
{
    /// Возвращает поле проекции схемы по указателю данных, включая индексы массивов.
    const Json& BoundField(const Preset& preset, const std::string& path, bool fullSchema = false);
    /// Перечисляет элементы неоднородной коллекции без преобразования оригинала.
    Json MemberEntries(const Json& value, const Json& members, const std::string& base);
    /// Добавляет элемент на копии или удаляет только выбранную ветвь.
    std::string ChangeMember(Json& root, const std::string& base, const Json& members, int index, bool adding);
    /// Читает локальный справочник и проверяет столбцы до замены текущего.
    Json ReadSource(const Json& spec, const std::string& file);
    /// Подготавливает найденные строки с устойчивым индексом исходной записи.
    Json FindSource(const Json& spec, const Json& rows, const std::string& query);
    /// Переносит связанные поля выбранной записи в редактируемую копию.
    void MapSource(const Preset& preset, const Json& catalogs, Json& root, const Json& request);
}
