#define NOMINMAX
#include <Windows.h>
#include "editor_api.hpp"
#include <filesystem>
#include <fstream>
#include <vector>
#include <stdexcept>

namespace JsonConfigurator::Core
{
    namespace
    {
        /// Преобразует путь UTF-8 в UTF-16 без подстановки потерянных символов.
        std::wstring Wide(const std::string& path)
        {
            if (path.find('\0') != std::string::npos) throw std::invalid_argument("Недопустимый путь.");
            int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), static_cast<int>(path.size()), nullptr, 0);
            if (!count) throw std::invalid_argument("Некорректный путь к файлу.");
            std::wstring result(count, 0);
            MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), static_cast<int>(path.size()), result.data(), count);
            return result;
        }
    }

    bool SameFile(const std::string& left, const std::string& right)
    {
        if (left.empty() || right.empty()) return false;
        namespace fs = std::filesystem;
        const auto a = fs::absolute(Wide(left)).lexically_normal();
        const auto b = fs::absolute(Wide(right)).lexically_normal();
        std::error_code ec;
        return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL ||
            fs::equivalent(a, b, ec);
    }

    /// Читает UTF-8 с BOM или без него и UTF-16 обоих порядков байтов с BOM.
    std::string ReadFileText(const std::string& path, std::string* original)
    {
        std::ifstream input(std::filesystem::path(Wide(path)), std::ios::binary);
        if (!input) throw std::runtime_error("Не удалось открыть файл.");
        input.exceptions(std::ios::badbit);
        std::string bytes((std::istreambuf_iterator<char>(input)), {});
        if (original) *original = bytes;
        if (bytes.starts_with("\xEF\xBB\xBF")) return bytes.substr(3);
        bool be = bytes.starts_with("\xFE\xFF");
        if (!be && !bytes.starts_with("\xFF\xFE")) return bytes;
        if (bytes.size() % 2) throw std::invalid_argument("Неполный символ UTF-16.");
        std::wstring data;
        for (size_t i = 2; i < bytes.size(); i += 2)
        {
            unsigned char lo = bytes[i + be], hi = bytes[i + !be];
            data.push_back(static_cast<wchar_t>(lo | (hi << 8)));
        }
        int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, data.data(), static_cast<int>(data.size()), nullptr, 0, nullptr, nullptr);
        if (!count) throw std::invalid_argument("Пустой или некорректный UTF-16.");
        std::string result(count, 0);
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, data.data(), static_cast<int>(data.size()), result.data(), count, nullptr, nullptr);
        return result;
    }

    /// Подменяет файл только после успешной записи и закрытия временной копии в той же папке.
    void SaveFileText(const std::string& path, const std::string& text, const std::string* expected)
    {
        const auto target = Wide(path);
        // Не создаём заново удалённый оригинал и не заменяем внезапно появившийся файл.
        const bool existed = GetFileAttributesW(target.c_str()) != INVALID_FILE_ATTRIBUTES;
        if (expected && !existed)
            throw std::runtime_error("Исходный файл удалён или недоступен. Сохраните копию под другим именем.");
        auto temp = target + L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetTickCount64()) + L".tmp";
        HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("Не удалось создать временный файл.");
        DWORD written = 0;
        bool ok = text.size() <= MAXDWORD &&
            WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) &&
            written == text.size() && FlushFileBuffers(file);
        ok = CloseHandle(file) && ok;
        // Не допускаем параллельной записи во время сверки.
        // Windows требует закрыть дескриптор назначения перед MoveFileExW.
        HANDLE guard = INVALID_HANDLE_VALUE;
        if (ok && existed)
        {
            guard = CreateFileW(target.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            ok = guard != INVALID_HANDLE_VALUE;
            if (ok && expected)
            {
                char buffer[16384];
                size_t offset = 0;
                DWORD count = 0;
                while ((ok = ReadFile(guard, buffer, sizeof(buffer), &count, nullptr) != FALSE) && count)
                {
                    if (expected->compare(offset, count, buffer, count) != 0) { ok = false; break; }
                    offset += count;
                }
                if (!ok || offset != expected->size())
                {
                    CloseHandle(guard);
                    DeleteFileW(temp.c_str());
                    throw std::runtime_error("Файл изменён другой программой. Откройте его заново или сохраните копию под другим именем.");
                }
            }
        }
        if (guard != INVALID_HANDLE_VALUE) CloseHandle(guard);
        ok = ok && MoveFileExW(temp.c_str(), target.c_str(),
            MOVEFILE_WRITE_THROUGH | (existed ? MOVEFILE_REPLACE_EXISTING : 0));
        if (!ok)
        {
            DeleteFileW(temp.c_str());
            throw std::runtime_error("Ошибка записи. Проверьте права доступа и свободное место.");
        }
    }
}

