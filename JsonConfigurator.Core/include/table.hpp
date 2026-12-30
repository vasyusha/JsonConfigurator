#pragma once
#include "preset.hpp"

namespace JsonConfigurator::Core
{
    /// Положение внутри документа сохраняется вместе с ревизией. Индексы относятся к исходным массивам.
    struct TableSelection
    {
        /// Индекс объекта навигации.
        int group = -1;
        /// Номер активной таблицы из описания.
        int tab = 0;
        /// Индекс записи до сортировки либо -1 для инспектора группы.
        int row = -1;
        /// Направление сортировки активного столбца.
        bool descending = false;
        /// Номер столбца, -1 сохраняет порядок документа.
        int sort = -1;
        /// Редактируется корневой объект.
        bool document = false;
        /// Указатель значения дополнительной коллекции, открытого в инспекторе.
        std::string chip;
        /// Поиск в списке навигации.
        std::string search;
        /// Область предпросмотра.
        std::string scope = "document";
    };

    /// Транзакция диалога или инспектора с явным подтверждением.
    struct TableDraft
    {
        /// Неопубликованное дерево, включая точные числа.
        Json data;
        /// Выделение после подтверждения.
        TableSelection selection;
        /// Заголовок, путь и набор полей диалога. Пустое значение означает обычный инспектор.
        Json dialog;
    };

    /// Проверяет наличие компоновки 1.3.
    bool IsTable(const Preset& preset);
    /// Пересчитывает выбор и строит данные для WPF. feedback содержит непринятый ввод.
    Json TableView(const Preset& preset, const Json& root, TableSelection& state, const Json& dialog,
                   const Json& feedback, bool staged, const Json* prepared = nullptr, std::string* preview = nullptr);
    /// Выполняет навигацию без изменения документа.
    void TableMove(const Preset& preset, const Json& root, TableSelection& state, const Json& command);
    /// Создаёт новую запись на частной копии или удаляет выбранную.
    void TableChange(const Preset& preset, TableDraft& draft, const Json& command, bool adding);
    /// Копирует или сдвигает группу либо строку в исходном массиве документа.
    void TableQuick(const Preset& preset, TableDraft& draft, const Json& command);
    /// Проверяет поля диалога, разрешая незаполненные вложенные коллекции новой группы.
    void CheckDialog(const Preset& preset, TableDraft& draft);
}

