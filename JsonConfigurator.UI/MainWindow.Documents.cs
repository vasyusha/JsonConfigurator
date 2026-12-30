using System.IO;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using JsonConfigurator.UI.Editors;
using Microsoft.Win32;

namespace JsonConfigurator.UI;

public partial class MainWindow
{
    /// <summary>Передаёт ядру место редактора и каталог схем установки.</summary>
    internal static void RegisterEditor(Interop.NativeDocument session, string slot) =>
        session.Execute("workspace", JsonSerializer.Serialize(new { slot, directory = Path.Combine(AppContext.BaseDirectory, "Presets"),
            settings = AppContext.GetData("JsonConfigurator.SettingsRoot") as string ?? Environment.GetEnvironmentVariable("LOCALAPPDATA") ?? Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData) }));

    /// <summary>Показывает системный диалог, когда нет пути или выбрано «Сохранить как».</summary>
    internal static string? SaveDocument(Window owner, Interop.NativeDocument session, string input, bool saveAs)
    {
        var path = session.Execute("saveTarget",input);
        if (saveAs || path.Length == 0)
        {
            var picker = new SaveFileDialog
            {
                Filter = "JSON (*.json)|*.json", DefaultExt = ".json", OverwritePrompt = true,
                FileName = path.Length == 0 ? "document.json" : Path.GetFileName(path),
                InitialDirectory = Path.GetDirectoryName(path) ?? ""
            };
            if (picker.ShowDialog(owner) != true) return null;
            session.Execute("save",picker.FileName);
        }
        else session.Execute("save","");
        return session.Execute("path","");
    }

    /// <summary>Снимок входного файла до выбора редактора.</summary>
    private readonly Interop.NativeDocument pendingSession = new();
    /// <summary>Отдельный сеанс свободного JSON.</summary>
    private readonly Interop.NativeDocument freeSession = new();
    /// <summary>Позиция выбранной строки в полном списке навигации.</summary>
    private int Position => root.Containers().ToList().IndexOf(container);
    /// <summary>Передаёт состояние навигации для отмены.</summary>
    private void Track()
    {
        freeSession.Execute("select", Position.ToString());
    }

    /// <summary>Привязывает снимок, подготовленный ядром, к текущему режиму.</summary>
    private void ProjectDocument(int position)
    {
        var text = freeSession.Execute("view", "");
        var view = JsonSerializer.Deserialize<FreeView>(text, Options)!;
        root = view.Root;
        types = view.Types;
        container = root.Containers().ElementAtOrDefault(position) ?? root;
    }

    /// <summary>Передаёт значения полей формы и получает новый снимок.</summary>
    private void Edit(object fields)
    {
        int position = Position;
        freeSession.Execute("edit", JsonSerializer.Serialize(fields));
        ProjectDocument(position);
    }

    /// <summary>Восстанавливает выбор после замены документа.</summary>
    private void ResetView(int position = 0)
    {
        refreshing = true;
        Search.Clear();
        container = root.Containers().ElementAtOrDefault(position) ?? root;
        Refresh();
    }

    /// <summary>Запрашивает отмену и возвращает позицию контейнера.</summary>
    private void Undo(object? sender, RoutedEventArgs e)
    {
        if (FreeInput.Length != 0) { ResetInspector(); return; }
        if (freeSession.Execute("canUndo", "") != "") RestoreFree("undo");
    }

    /// <summary>Повторяет действие активного свободного документа.</summary>
    private void Redo(object? sender, RoutedEventArgs e)
    {
        if (RedoButton.IsEnabled) RestoreFree("redo");
    }

    /// <summary>Запрашивает сохранённую позицию после перехода по журналу.</summary>
    private void RestoreFree(string command)
    {
        string selection;
        try { selection = freeSession.Execute(command, ""); }
        catch (FormatException error) { Status.Text = error.Message; return; }
        int.TryParse(selection, out int position);
        ProjectDocument(position);
        ResetView(position);
        RestoreRow();
        Status.Text = command == "undo" ? "Изменение отменено." : "Изменение повторено.";
    }

    /// <summary>Выделяет элемент после перестановки или перехода по истории.</summary>
    private void RestoreRow()
    {
        Rows.SelectedIndex = int.Parse(freeSession.Execute("selectedRow",""));
        if (Rows.SelectedItem != null) Rows.ScrollIntoView(Rows.SelectedItem);
    }

    /// <summary>Передаёт адрес контейнера и операцию ядру.</summary>
    private void QuickFree(object sender, RoutedEventArgs e)
    {
        try
        {
            int position = Position;
            freeSession.Execute("quick", JsonSerializer.Serialize(new { parent = container.Pointer, action = (string)((Button)sender).Tag }));
            ProjectDocument(position);
            Refresh();
            RestoreRow();
        }
        catch (FormatException error) { Status.Text = error.Message; }
    }

    /// <summary>Обрабатывает сочетания клавиш, сохраняя локальную отмену в TextBox.</summary>
    private void Shortcut(object sender, KeyEventArgs e)
    {
        if (FormHost.Content is FormEditor editor)
        {
            editor.TableShortcut(sender,e);
            return;
        }
        if (e.Key == Key.S && Keyboard.Modifiers == (ModifierKeys.Control | ModifierKeys.Shift))
        {
            ExportAs(sender,e);
            e.Handled = true;
            return;
        }
        if (Keyboard.Modifiers != ModifierKeys.Control) return;
        switch (e.Key)
        {
            case Key.N: NewDocument(sender, e); break;
            case Key.O: OpenDocument(sender, e); break;
            case Key.S: Export(sender,e); break;
            case Key.Y:
                if (Keyboard.FocusedElement is TextBox { IsReadOnly:false, CanRedo:true }) return;
                Redo(sender,e);
                break;
            case Key.Z:
                if (Keyboard.FocusedElement is TextBox { IsReadOnly: false, CanUndo: true }) return;
                Undo(sender, e);
                break;
            default: return;
        }
        e.Handled = true;
    }

    /// <summary>Открывает форму выбора режима и создания документа.</summary>
    private void NewDocument(object sender, RoutedEventArgs e)
    {
        var panel = new StackPanel();
        var mode = Choice(panel, "Режим", ["Аудит параметров", "Свободный JSON"], "Свободный JSON");
        bool IsAudit() => mode.SelectedIndex == 0;
        var freeFields = new StackPanel();
        panel.Children.Add(freeFields);
        var kind = Choice(freeFields, "Корневой элемент", ["Объект", "Массив"], "Объект");
        // Переключает видимые поля выбора режима.
        void Update()
        {

            freeFields.Visibility = !IsAudit() ? Visibility.Visible : Visibility.Collapsed;
        }
        mode.SelectionChanged += (_, _) => Update();
        Update();
        LabelFor(panel, "Название аудита задаётся в разделе «Документ».");
        var dialog = new EditorDialog(this, "Новый документ", "JsonConfigurator", panel, "Создать", () =>
        {
            try
            {
                if (IsAudit()) return null;
                if (!ConfirmFree()) return "Документ оставлен без изменений.";
                freeSession.Execute("newFree", kind.SelectedIndex == 0 ? "object" : "array");
                return null;
            }
            catch (FormatException error) { return error.Message; }
        });
        if (dialog.ShowDialog() != true) return;
        if (IsAudit())
        {
            ShowProfile(DefaultProfile, create: true);
            return;
        }
        ProjectDocument(0);
        ResetView();
    }

    /// <summary>Запрашивает путь через стандартное окно Windows.</summary>
    private void OpenDocument(object sender, RoutedEventArgs e)
    {
        var picker = new OpenFileDialog { Filter = "JSON (*.json)|*.json|Все файлы (*.*)|*.*", CheckFileExists = true };
        if (picker.ShowDialog(this) == true) LoadDocument(picker.FileName);
    }

    /// <summary>Предлагает доступные режимы по результату распознавания в Core.</summary>
    private void LoadDocument(string path)
    {
        try
        {
            pendingSession.Execute("probe", path);
            var folder = Path.Combine(AppContext.BaseDirectory, "Presets");
            var options = JsonSerializer.Deserialize<JsonElement[]>(pendingSession.Execute("matches", folder))!;
            var panel = new StackPanel();
            var choices = options.Select(x => x.GetProperty("title").GetString()!).ToArray();
            var mode = Choice(panel, "Открыть в режиме", choices, choices[0]);
            LabelFor(panel, choices.Length == 1 ? "Подходящий пресет не найден. Доступен свободный режим." :
                "Выберите подходящий редактор. Документ откроется в текущем окне.");
            var dialog = new EditorDialog(this, "Открыть документ", Path.GetFileName(path), panel, "Открыть файл", () => null, "↗");
            if (dialog.ShowDialog() != true) return;
            var option = options[mode.SelectedIndex];
            var kind = option.GetProperty("kind").GetString();
            if (kind == "form")
            {
                var profile = option.GetProperty("file").GetString()!;
                ShowProfile(profile,pendingSession,path);
                return;
            }
            if (!ConfirmFree()) return;
            freeSession.OpenFreeFrom(pendingSession, path);
            ProjectDocument(0);
            ResetView();
        }
        catch (FormatException ex) { Status.Text = "Не удалось открыть JSON. " + ex.Message; }
        finally { pendingSession.Execute("cancel", ""); }
    }
}
