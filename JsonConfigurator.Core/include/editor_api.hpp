#pragma once
#include <string>

namespace JsonConfigurator::Core
{
    /// Разбирает строки PARAM справочника Revit и возвращает массив определений.
    std::string ParseParameters(const std::string& text);

    /// Загружает JSON или ФОП из файла с поддержкой кириллических путей.
    std::string ReadFileText(const std::string& path, std::string* original = nullptr);
    /// Сравнивает пути Windows и физические файлы, включая ссылки.
    bool SameFile(const std::string& left, const std::string& right);
    /// Запись UTF-8 через временный файл в каталоге назначения.
    void SaveFileText(const std::string& path, const std::string& text, const std::string* expected);

    /// Непрозрачный владелец документа и его истории для моста C++/CLI.
    void* CreateSession();
    /// Освобождает документ и журнал отмены.
    void DestroySession(void* session) noexcept;
    /// Переносит проверенный снимок файла в другой режим без повторного чтения с диска.
    void OpenFreeFrom(void* target, void* source, const std::string& path);
    /// Открывает снимок из окна выбора в отдельном сеансе универсальной формы.
    void OpenFormFrom(void* target, void* source, const std::string& path);
    /// Команды выполняются синхронно в потоке редактора.
    std::string Execute(void* handle, const std::string& command, const std::string& argument);
}
