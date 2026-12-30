#pragma once
#include "editor.hpp"

namespace JsonConfigurator::Core
{
    /// Схема и подготовленные подписи формы существуют только в памяти редактора.
    struct Preset
    {
        /// Схема Draft 2020-12 в пределах профилей 1.1–1.3.
        Json schema;
        /// Метаданные WPF, в том числе подписанные списки и начальные значения.
        Json ui;
        /// Схема 1.3 с локальными ссылками, раскрытыми для адресной диагностики.
        Json expanded;
    };

    /// Проверяет исходную схему перед открытием или записью.
    void ValidatePreset(const Preset& preset, const Json& value);
    /// Назначает копии свободные ключи из uniqueBy и nextId, сохраняя типы.
    void AssignCopyKeys(const Preset& preset, Json& items, const std::string& path, int index, const std::string& nextId);
    /// Загружает и проверяет описание формы 1.1–1.3.
    Preset LoadForm(const std::string& file);
    /// Пересчитывает черновик либо проверяет итоговые правила без изменения данных.
    void EvaluateForm(const Preset& p, Json& value, bool verify);
    /// Создаёт черновик по схеме.
    Json NewForm(const Preset& p);
    /// Строки текущего документа и ссылки на неизменяемые поля схемы сеанса.
    struct FormSnapshot
    {
        Json rows;
        /// Отформатированный документ для повторной навигации по этой версии.
        std::string preview;
        std::vector<const Json*> rules;
    };
    /// Один проход для подготовки представления и последующего ввода.
    FormSnapshot ProjectForm(const Preset& p, const Json& root);
    /// Строит строки при null, применяет ввод или возвращает диагностику непринятого текста.
    Json FormRows(const Preset& p, Json& root, const Json& request, bool feedback = false, const FormSnapshot* cached = nullptr);
}
