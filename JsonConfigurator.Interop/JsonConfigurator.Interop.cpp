#include "pch.h"
#include "JsonConfigurator.Interop.h"
#include <vcclr.h>
#include "editor_api.hpp"
#include <exception>

namespace
{
    /// Преобразует ответ Core без потери кириллицы.
    System::String^ FromUtf8(const std::string& value)
    {
        return gcnew System::String(value.c_str(), 0, static_cast<int>(value.size()), System::Text::Encoding::UTF8);
    }

}

namespace JsonConfigurator::Interop
{
    /// Новый сеанс не зависит от наличия конкретного пресета.
    NativeDocument::NativeDocument() : session_(Core::CreateSession()) {}
    NativeDocument::~NativeDocument() { this->!NativeDocument(); }
    NativeDocument::!NativeDocument()
    {
        Core::DestroySession(session_);
        session_ = nullptr;
    }

    /// Копирует входную строку в буфер UTF-8 на время команды.
    static std::string Utf8(System::String^ value)
    {
        if (System::String::IsNullOrEmpty(value)) return {};
        auto bytes = System::Text::Encoding::UTF8->GetBytes(value);
        pin_ptr<System::Byte> first = &bytes[0];
        const unsigned char* raw = first;
        return std::string(reinterpret_cast<const char*>(raw), bytes->Length);
    }

    /// Переносит результат распознавания между двумя живыми сеансами.
    void NativeDocument::OpenFreeFrom(NativeDocument^ source, System::String^ path)
    {
        if (!session_ || !source || !source->session_) throw gcnew System::ObjectDisposedException("NativeDocument");
        try
        {
            Core::OpenFreeFrom(session_, source->session_, Utf8(path));
            System::GC::KeepAlive(source);
            System::GC::KeepAlive(this);
        }
        catch (const std::exception& ex)
        {
            throw gcnew System::FormatException(FromUtf8(ex.what()));
        }
    }

    /// Открывает снимок из окна выбора в отдельном сеансе универсальной формы.
    void NativeDocument::OpenFormFrom(NativeDocument^ source, System::String^ path)
    {
        if (!session_ || !source || !source->session_) throw gcnew System::ObjectDisposedException("NativeDocument");
        try
        {
            Core::OpenFormFrom(session_, source->session_, Utf8(path));
            System::GC::KeepAlive(source);
            System::GC::KeepAlive(this);
        }
        catch (const std::exception& ex)
        {
            throw gcnew System::FormatException(FromUtf8(ex.what()));
        }
    }

    /// Выполняет команду, переводит нативную ошибку в исключение CLR.
    System::String^ NativeDocument::Execute(System::String^ command, System::String^ argument)
    {
        if (!session_) throw gcnew System::ObjectDisposedException("NativeDocument");
        try
        {
            auto result = Core::Execute(session_, Utf8(command), Utf8(argument));
            System::GC::KeepAlive(this);
            return FromUtf8(result);
        }
        catch (const std::exception& ex)
        {
            throw gcnew System::FormatException(FromUtf8(ex.what()));
        }
    }
}
