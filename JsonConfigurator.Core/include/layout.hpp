#pragma once
#include "preset.hpp"

namespace JsonConfigurator::Core
{
    /// Загружает, сохраняет или сбрасывает вид текущего x-ui.id вне истории документа.
    Json EditorLayout(const std::string& folder, const Preset* preset, const std::string& command, const std::string& argument);
}