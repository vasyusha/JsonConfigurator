<h1 align="center"><img src="docs/images/banner.svg" width="100%" alt="JsonConfigurator — От формы к готовому JSON"></h1>

<p align="center">
  <img src="docs/images/stack.svg" alt="Windows x64 · .NET 10 · Пресеты 1.3 · C++20 · WPF">
</p>
<p align="center">
  <a href="https://github.com/vasyusha/JsonConfigurator/releases/download/v1.0.0-beta.1/JsonConfigurator-win-x64.zip"><img src="docs/images/install.svg" alt="Скачать JsonConfigurator v1.0.0-beta.1 для Windows x64">></a>
</p>
<p align="center">
  <a href="https://github.com/vasyusha/JsonConfigurator/releases/tag/v1.0.0-beta.1">v1.0.0-beta.1</a> ·
  <a href="docs/INSTALL.md">Установка</a> ·
  <a href="#demo">Демонстрация</a> ·
  <a href="#start">Быстрый старт</a> ·
  <a href="#presets">Пресеты</a> ·
  <a href="#build">Сборка</a>
</p>

[![План проверок в JsonConfigurator — таблица, инспектор и предпросмотр выбранной записи](docs/images/editor.png)](docs/images/editor.png)

<a name="demo"></a>
## Как это работает

В разделе **Стены** выберите строку **Стадия**. Замените «Проект» на «Эскиз» в инспекторе. В режиме «Выбранный объект» видно, как при каждом нажатии клавиши меняется поле `expected`.

![Ввод слова «Эскиз» вместо «Проект» и синхронное обновление JSON в пресете InspectionPlan](docs/images/demo.gif)

## Два способа создать документ

| Свободный JSON | Форма по пресету |
| --- | --- |
| Соберите дерево из объектов и массивов. Добавляйте строки, числа, логические значения и `null`. | Выберите схему. Редактор построит форму, покажет обязательные поля и объяснит ошибки ввода. |

**[Аудит параметров VPlug](Presets/ParameterAudit.json)** позволяет объединять проверки в группы, выбирать категории и задавать фильтры. Выберите параметр из файла общих параметров (ФОП), чтобы заполнить имя и GUID вместе. Для редактирования конфигурации Revit не требуется.

<a name="start"></a>
## Быстрый старт

1. Установите .NET Desktop Runtime 10 x64 и Visual C++ Redistributable v14 x64 по [инструкции для Windows](docs/INSTALL.md).
2. [Скачайте ZIP для Windows x64](https://github.com/vasyusha/JsonConfigurator/releases/download/v1.0.0-beta.1/JsonConfigurator-win-x64.zip) или [соберите архив](#build). Распакуйте весь `JsonConfigurator-win-x64.zip` и запустите `JsonConfigurator.exe`.
3. Нажмите **Пресеты…** и выберите [InspectionPlan.json](Presets/InspectionPlan.json) из папки `Presets` рядом с программой.
4. Сохраните [демонстрационный документ](examples/InspectionPlan.sample.json) из репозитория и загрузите его через **Открыть JSON**. Повторите [пример](#demo) и сохраните копию через **Ctrl+Shift+S**.

<a name="presets"></a>
## Свой пресет

Опишите структуру данных в JSON Schema, добавьте настройки интерфейса в `x-ui` и откройте схему через **Пресеты…**. Для начала возьмите один из примеров.

| Пример | Что можно изучить |
| --- | --- |
| [Export](Presets/Export.json) | [Поля и вложенные объекты](docs/FORMS_1.1.md) |
| [Order](Presets/Order.json) | [Зависимости и вычисляемые значения](docs/RULES_1.2.md) |
| [InspectionPlan](Presets/InspectionPlan.json) | [Таблица и инспектор](docs/TABLE_INSPECTOR.md), [контракт 1.3](docs/PRESETS_1.3.md) |

<details>
<summary><strong>Как подготовить пресет с помощью ИИ</strong></summary>

Передайте ИИ [руководство](docs/AI_PRESETS.md) и обезличенный пример готового JSON. Укажите обязательные поля, условия и ограничения. Откройте предложенную схему в JsonConfigurator и проверьте результат на копии данных.

</details>

<a name="build"></a>

## Сборка и проверка

В Visual Studio 2026 установите разработку классических приложений на C++ и .NET, MSVC v145 x64, поддержку C++/CLI, Windows SDK и .NET 10 SDK. Откройте `JsonConfigurator.slnx`, выберите x64 и назначьте запускаемым проектом `JsonConfigurator.UI`.

При сборке из Visual Studio EXE находится в `JsonConfigurator.UI/bin/x64/Release/net10.0-windows/JsonConfigurator.exe`. Для Debug замените `Release` на `Debug`. Для переноса используйте весь архив поставки вместе с библиотеками и пресетами.

Из корня исходников в PowerShell 7 на базе .NET 10 выполните

```powershell
pwsh -NoProfile -File tests/Build-Release.ps1
pwsh -NoProfile -STA -File tests/Check-Dpi.ps1 -Sample -Scale 1.5
```

Первая команда создаёт `release/JsonConfigurator-win-x64.zip`. Вторая проверяет компоновку на демонстрационных данных в трёх размерах окна без смены системного масштаба.

## Устройство редактора

- [Нативное ядро](docs/NATIVE_CORE.md) на C++ управляет документом, правилами и историей. C++/CLI связывает его с интерфейсом WPF.
- [Таблица и инспектор](docs/TABLE_INSPECTOR.md) и [контракт пресетов 1.3](docs/PRESETS_1.3.md) описывают настройку форм.
- [Руководство для создания пресетов с ИИ](docs/AI_PRESETS.md) поможет подготовить свой формат.

В состав исходников входит nlohmann/json под [лицензией MIT](JsonConfigurator.Core/third_party/nlohmann/LICENSE.MIT). Эта лицензия относится к библиотеке.
