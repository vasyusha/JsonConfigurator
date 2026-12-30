#pragma once

namespace JsonConfigurator::Interop
{
    /// Владеет одним сеансом Core. Dispose освобождает дерево и историю.
    public ref class NativeDocument sealed
    {
        /// Единственный владелец непрозрачного сеанса Core.
        void* session_;
    public:
        /// Выделяет независимый сеанс.
        NativeDocument();
        /// Детерминированное освобождение из Dispose.
        ~NativeDocument();
        /// Страховка при пропущенном Dispose.
        !NativeDocument();
        /// Открывает проверенный снимок файла без повторного выбора пути.
        void OpenFreeFrom(NativeDocument^ source, System::String^ path);
        /// Открывает снимок из окна выбора в отдельном сеансе универсальной формы.
        void OpenFormFrom(NativeDocument^ source, System::String^ path);
        /// Передаёт команду и аргумент в UTF-8. Ошибки Core возвращаются как FormatException.
        System::String^ Execute(System::String^ command, System::String^ argument);
    };
}
