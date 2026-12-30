using JsonConfigurator.Interop;
using Microsoft.Win32;
using System.IO;
using System.Text.Json;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;

namespace JsonConfigurator.UI;

public partial class MainWindow
{
    /// <summary>Открывает описание формы в независимом сеансе.</summary>
    private void ChoosePreset(object sender, RoutedEventArgs e)
    {
        var dialog = new OpenFileDialog
        {
            Title = "Выберите пресет формы 1.1–1.3",
            Filter = "JSON Schema|*.json", InitialDirectory = Path.Combine(AppContext.BaseDirectory, "Presets")
        };
        if (dialog.ShowDialog(this) != true) return;
        ShowProfile(dialog.FileName);
    }
}

/// <summary>Встроенное представление формы. Данные и история принадлежат Core.</summary>
public partial class FormEditor : UserControl, IDisposable
{
    /// <summary>Владелец диалогов ввода и системных окон.</summary>
    private readonly Window host;
    /// <summary>Заголовок активной формы для общей оболочки.</summary>
    internal string Title { get; private set; } = "JsonConfigurator";
    /// <summary>Изолированный сеанс документа.</summary>
    private readonly NativeDocument session = new();
    /// <summary>Ввод, который ядро ещё не приняло, например незавершённое число.</summary>
    private readonly Dictionary<string, string> input = new();
    /// <summary>Панели по адресам для сохранения фокуса, выделения и позиции курсора.</summary>
    private readonly Dictionary<string, StackPanel> panels = new();

    /// <summary>Не принятый редактором текст не должен молча теряться при сохранении.</summary>
    private string PendingInput => input.Count == 0 ? "" : "pending";
    /// <summary>Имя и отметка изменений для кнопки режима.</summary>
    internal string Caption => session.Execute("caption",PendingInput);

    /// <summary>Подключает пресет и строит первый снимок.</summary>
    internal FormEditor(Window owner, string path, NativeDocument? pending = null, string document = "", string slot = "custom")
    {
        InitializeComponent();
        host = owner;
        try
        {
            MainWindow.RegisterEditor(session,slot);
            session.Execute("formPreset", path);
            if (session.Execute("formLayout","") == "tableInspector") PrepareTable();
            if (pending != null) session.OpenFormFrom(pending, document);
            try { RestoreLayout(false); }
            catch (FormatException error) { Status.Text = error.Message; }
            RefreshForm();
        }
        catch { session.Dispose(); throw; }
    }

    /// <summary>Учитывает также незавершённый текст, который ядро ещё не приняло.</summary>
    internal bool Modified => session.Execute("modified",PendingInput) != "";

    /// <summary>Подтверждает отказ от изменений перед заменой формы.</summary>
    internal bool Confirm() => !Modified || MessageBox.Show(host,
        "Продолжить без сохранения изменений?", Title, MessageBoxButton.YesNo,
        MessageBoxImage.Question, MessageBoxResult.No) == MessageBoxResult.Yes;

    /// <summary>Завершает сеанс только при замене формы или закрытии приложения.</summary>
    public void Dispose() => session.Dispose();

    /// <summary>Показывает ошибку ядра без очистки полей.</summary>
    private void Run(Action operation)
    {
        try { operation(); }
        catch (FormatException error) { (dialogError ?? Status).Text = error.Message; }
        finally
        {
            Forward.IsEnabled = session.Execute("canRedo",PendingInput) != "";
            if (host is MainWindow window) window.UpdateCaptions();
        }
    }

    /// <summary>Отправляет ввод в ядро. При ошибке текст остаётся доступен для исправления.</summary>
    private void Changed(string path, string value, bool typing = false)
    {
        input[path] = value;
        Back.IsEnabled = true;
        try
        {
            var response = session.Execute("formInput", JsonSerializer.Serialize(new { plain, values = input, typing, tableView = tables }));
            if (tables)
            {
                input.Clear();
                PaintTable(JsonSerializer.Deserialize<JsonElement>(response),true);
                return;
            }
            using var snapshot = JsonDocument.Parse(response);
            var view = snapshot.RootElement;
            input.Clear();
            UpdateRows(view.GetProperty("rows"));
            Preview.Text = view.GetProperty("preview").GetString()!;
            Back.IsEnabled = session.Execute("canUndo", "") != "";
            Status.Text = session.Execute("path", "") is { Length: > 0 } file ? file : "Новый документ";
        }
        catch (FormatException error)
        {
            Run(() =>
            {
                if (tables)
                {
                    PaintTable(Request("tableFeedback",new { plain, values = input }),true);
                    return;
                }
                var response = session.Execute("formFeedback", JsonSerializer.Serialize(new { values = input }));
                using var feedback = JsonDocument.Parse(response);
                UpdateRows(feedback.RootElement);
            });
            (dialogError ?? Status).Text = error.Message + " • Показан последний принятый JSON.";
        }
        finally
        {
            Forward.IsEnabled = session.Execute("canRedo",PendingInput) != "";
            if (host is MainWindow window) window.UpdateCaptions();
        }
    }

    /// <summary>Обновляет только изменившиеся строки, оставляя активный редактор на месте.</summary>
    private void UpdateRows(JsonElement rows)
    {
        var visible = rows.EnumerateArray().Select(r => r.GetProperty("path").GetString()!).ToHashSet();
        foreach (var key in panels.Keys.Where(k => !visible.Contains(k)).ToArray())
        {
            Fields.Children.Remove((Border)panels[key].Parent);
            panels.Remove(key);
            plain.Remove(key);
        }
        int index = 0;
        foreach (var row in rows.EnumerateArray())
        {
            var key = row.GetProperty("path").GetString()!;
            if (panels.TryGetValue(key, out var panel))
            {
                var header = (DockPanel)panel.Children[0];
                if (row.TryGetProperty("convert", out var caption))
                    SetConversion(header, caption.GetString()!);
                var label = (TextBlock)header.Children[header.Children.Count - 1];
                var title = row.GetProperty("title").GetString()!;
                if (label.Text != title)
                {
                    label.Text = title;
                    if (panel.Children.OfType<Control>().LastOrDefault() is Control field)
                        AutomationProperties.SetName(field, title);
                }
                if (!row.GetProperty("readOnly").GetBoolean() || (string?)panel.Tag == row.GetProperty("value").GetString())
                {
                    ShowError(panel, row);
                    index++;
                    continue;
                }
                Fields.Children.Remove((Border)panel.Parent);
            }
            RenderRow(row, index++);
        }
        if (!tables) ShowIssues(rows[0]);
    }

    /// <summary>Восстанавливает список полей, позицию прокрутки и предпросмотр.</summary>
    private void RefreshForm()
    {
        if (tables)
        {
            PaintTable(Request("tableView"));
            return;
        }
        var offset = Scroll.VerticalOffset;
        var rows = JsonSerializer.Deserialize<JsonElement[]>(session.Execute("view", ""))!;
        Title = rows[0].GetProperty("title").GetString() + "  •  JsonConfigurator";
        panels.Clear();
        Fields.Children.Clear();
        input.Clear();
        foreach (var row in rows) RenderRow(row);
        ShowIssues(rows[0]);
        Preview.Text = session.Execute("read", "");
        Back.IsEnabled = session.Execute("canUndo", "") != "";
        Status.Text = session.Execute("path", "") is { Length: > 0 } file ? file : "Новый документ";
        Forward.IsEnabled = session.Execute("canRedo",PendingInput) != "";
        Scroll.ScrollToVerticalOffset(offset);
    }

    /// <summary>Выводит готовый список ядра без повторного разбора текста ошибок.</summary>
    private void ShowIssues(JsonElement root)
    {
        var issues = root.GetProperty("issues");
        var signature = issues.GetRawText();
        if (signature == IssueList.Tag as string) return;
        IssueList.Tag = signature;
        IssueList.Children.Clear();
        int count = root.GetProperty("issueCount").GetInt32();
        IssuePanel.Visibility = count == 0 ? Visibility.Collapsed : Visibility.Visible;
        IssueTitle.Text = $"Ошибки · {count}";
        foreach (var issue in issues.EnumerateArray())
        {
            string Read(string key) => issue.GetProperty(key).GetString()!;
            var target = Read("target");
            var focus = Read("focus");
            var title = Read("title");
            var path = Read("path");
            var message = Read("message");
            var content = new StackPanel();
            content.Children.Add(new TextBlock
            {
                Text = title + "   " + path, TextTrimming = TextTrimming.CharacterEllipsis,
                Foreground = (System.Windows.Media.Brush)FindResource("WarningBrush"), FontWeight = FontWeights.SemiBold
            });
            content.Children.Add(new TextBlock { Text = message, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 3, 0, 0) });
            var link = new Button
            {
                Content = content, ToolTip = title + " " + path, Padding = new Thickness(9, 6, 9, 6),
                HorizontalContentAlignment = HorizontalAlignment.Stretch, Cursor = System.Windows.Input.Cursors.Hand
            };
            AutomationProperties.SetName(link, $"Перейти • {title} • {message}");
            link.Click += (_, _) => Run(() => NavigateIssue(target, focus));
            IssueList.Children.Add(link);
        }
    }

    /// <summary>Прокручивает форму и передаёт фокус указанному ядром элементу без вызова команды.</summary>
    private void NavigateIssue(string target, string focus)
    {
        if (tables && input.Count == 0) MoveTo("issue",path:target);
        if (!panels.TryGetValue(target, out var panel))
        {
            if (tables)
            {
                Button add = Chips.Children.OfType<Panel>().SelectMany(p => p.Children.OfType<Button>())
                    .FirstOrDefault(b => (string?)b.Tag == target) ??
                    (model.GetProperty("navPath").GetString() == target ? GroupAdd : RowAdd);
                add.Focus();
                add.BringIntoView();
            }
            return;
        }
        var border = (Border)panel.Parent;
        var header = (DockPanel)panel.Children[0];
        UIElement? control = focus switch
        {
            "field" => panel.Children.OfType<Control>().LastOrDefault(),
            "add" or "enable" => header.Children.OfType<Button>().FirstOrDefault(b => (string?)b.Tag == focus),
            _ => null
        };
        border.Focusable = true;
        (control ?? border).Focus();
        border.BringIntoView();
    }

    /// <summary>Отображает сообщение ядра и снимает подсветку сразу после исправления.</summary>
    private void ShowError(StackPanel panel, JsonElement row)
    {
        var message = row.GetProperty("error").GetString()!;
        var border = (Border)panel.Parent;
        var note = (TextBlock)panel.Children[panel.Children.Count - 1];
        if (note.Text == message) return;
        note.Text = message;
        note.Visibility = message.Length == 0 ? Visibility.Collapsed : Visibility.Visible;
        border.BorderBrush = message.Length == 0 ? null : note.Foreground;
        AutomationProperties.SetHelpText(panel.Children.OfType<Control>().LastOrDefault() ?? (UIElement)panel, message);
    }

    /// <summary>Ядро задаёт доступность и направление преобразования варианта.</summary>
    private static void SetConversion(DockPanel header, string caption)
    {
        var button = header.Children.OfType<Button>().First(b => (string?)b.Tag == "convert");
        button.Content = caption;
        button.Visibility = caption.Length == 0 ? Visibility.Collapsed : Visibility.Visible;
    }

    /// <summary>Преобразует строку протокола в элементы WPF и подключает события.</summary>
    private void RenderRow(JsonElement row, int index = -1)
    {
        string Read(string key) => row.GetProperty(key).GetString()!;
        string path = Read("path"), kind = Read("kind"), value = Read("value"), action = Read("action");
        int depth = row.GetProperty("depth").GetInt32();
        var panel = new StackPanel { Tag = value };
        panels[path] = panel;
        var border = new Border
        {
            Child = panel, BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(6),
            Padding = new Thickness(7, 5, 7, 6), Margin = new Thickness(depth * 13, depth == 0 ? 0 : 4, 0, 0)
        };
        if (index < 0) Fields.Children.Add(border);
        else Fields.Children.Insert(index, border);
        var header = new DockPanel();
        panel.Children.Add(header);
        void ButtonFor(string caption, string command)
        {
            var button = new Button { Content = caption, Tag = command };
            button.Click += (_, _) => Run(() => Commit(command, path));
            DockPanel.SetDock(button, Dock.Right);
            header.Children.Add(button);
        }
        if (action != "") ButtonFor(action switch
        {
            "enable" => "Включить", "disable" => "Исключить", _ => "Удалить"
        }, action);
        bool present = row.GetProperty("present").GetBoolean();
        if (row.TryGetProperty("convert", out var caption))
        {
            ButtonFor("", "convert");
            SetConversion(header, caption.GetString()!);
        }
        if (present && kind == "array") ButtonFor("+ Добавить", "add");
        if (tables && row.TryGetProperty("source",out var source))
        {
            var id = source.GetString()!;
            var catalog = model.GetProperty("sources").EnumerateArray().FirstOrDefault(s => s.GetProperty("id").GetString() == id);
            if (catalog.ValueKind == JsonValueKind.Object)
                DockPanel.SetDock(ActionButton(header,"Выбрать из " + catalog.GetProperty("title").GetString(),
                    () => PickSource(path,id)),Dock.Right);
        }
        header.Children.Add(new TextBlock
        {
            Text = Read("title"), FontWeight = FontWeights.SemiBold, FontSize = depth == 0 ? 19 : 14,
            VerticalAlignment = VerticalAlignment.Center, TextWrapping = TextWrapping.Wrap, ToolTip = path
        });
        if (Read("hint") != "") panel.Children.Add(new TextBlock
        {
            Text = Read("hint"), TextWrapping = TextWrapping.Wrap, Foreground = (System.Windows.Media.Brush)FindResource("MutedBrush")
        });
        var note = new TextBlock
        {
            Foreground = (System.Windows.Media.Brush)FindResource("WarningBrush"),
            Margin = new Thickness(0, 5, 0, 0), TextWrapping = TextWrapping.Wrap, Visibility = Visibility.Collapsed
        };
        panel.Children.Add(note);
        if (!present || kind is "object" or "array")
        {
            ShowError(panel, row);
            return;
        }
        Control field;
        if (kind == "boolean")
        {
            var check = new CheckBox { IsChecked = value == "true", Content = "Да", Foreground = Foreground };
            check.Checked += (_, _) => Changed(path, "true");
            check.Unchecked += (_, _) => Changed(path, "false");
            field = check;
        }
        else if (kind == "select")
        {
            var codes = row.GetProperty("options").Deserialize<string[]>()!;
            var labels = row.TryGetProperty("captions", out var names) ? names.Deserialize<string[]>()! : codes;
            var combo = new ComboBox { ItemsSource = codes.Zip(labels, (code, label) => new { Code = code, Label = label }).ToArray(),
                DisplayMemberPath = "Label", SelectedValuePath = "Code", SelectedValue = value };
            combo.SelectionChanged += (_, _) => { if (combo.SelectedValue is string code) Changed(path, code); };
            field = combo;
        }
        else
        {
            var box = new TextBox { Text = value, IsReadOnly = kind == "null", AcceptsReturn = kind is "multiline" or "variant",
                TextWrapping = TextWrapping.Wrap, MinHeight = kind is "multiline" or "variant" ? 80 : 32 };
            bool switching = false;
            if (tables && row.TryGetProperty("plain",out var simple))
            {
                plain[path] = simple.ValueKind == JsonValueKind.String;
                if (plain[path]) box.Text = simple.GetString()!;
                var toggle = new Button { Content = plain[path] ? "JSON" : Read("formatLabel") };
                DockPanel.SetDock(toggle,Dock.Right);
                header.Children.Insert(0,toggle);
                toggle.Click += (_, _) => Run(() =>
                {
                    if (input.ContainsKey(path)) throw new FormatException("Исправьте ввод перед переключением.");
                    var current = model.GetProperty("fields").EnumerateArray().First(f => f.GetProperty("path").GetString() == path);
                    var next = current.GetProperty(plain[path] ? "value" : "plain").GetString();
                    if (next == null) throw new FormatException("Для этого значения нужен режим JSON.");
                    switching = true;
                    box.Text = next;
                    switching = false;
                    plain[path] = !plain[path];
                    toggle.Content = plain[path] ? "JSON" : Read("formatLabel");
                });
            }
            box.TextChanged += (_, _) => { if (!switching) Changed(path, box.Text, true); };
            box.LostKeyboardFocus += (_, _) => session.Execute("formEndInput", "");
            field = box;
        }
        if (row.GetProperty("readOnly").GetBoolean())
        {
            if (field is TextBox text) text.IsReadOnly = true;
            else field.IsEnabled = false;
            field.ToolTip = "Вычисляется автоматически";
        }
        field.Margin = new Thickness(0, 5, 0, 0);
        AutomationProperties.SetName(field, Read("title"));
        panel.Children.Insert(panel.Children.Count - 1, field);
        ShowError(panel, row);
    }

    /// <summary>Отправляет ввод и структурную команду одной транзакцией.</summary>
    private void Commit(string action = "", string path = "")
    {
        if (input.Count == 0 && action == "") return;
        session.Execute("formEdit", JsonSerializer.Serialize(new { plain, values = input, action, path }));
        RefreshForm();
    }

    /// <summary>Проверяет заполненную форму.</summary>
    private void Check(object sender, RoutedEventArgs e) => Run(() =>
    {
        Commit();
        session.Execute("validate", "");
        Status.Text = "Документ соответствует схеме.";
    });

    /// <summary>Сбрасывает текущий ввод либо возвращает предыдущую ревизию.</summary>
    private void Undo(object sender, RoutedEventArgs e) => Run(() =>
    {
        if (tables && model.GetProperty("staged").GetBoolean()) session.Execute("tableCancel","");
        else if (input.Count == 0) session.Execute("undo", "");
        RefreshForm();
    });

    /// <summary>Восстанавливает следующую ревизию со всеми полями и выделением.</summary>
    private void Redo(object sender, RoutedEventArgs e) => Run(() =>
    {
        session.Execute("redo", "");
        RefreshForm();
    });

    /// <summary>Создаёт черновик по текущей схеме.</summary>
    private void NewFile(object sender, RoutedEventArgs e) => Run(() =>
    {
        if (!Confirm()) return;
        session.Execute("formReset", "");
        RefreshForm();
    });

    /// <summary>Открывает проверенный документ.</summary>
    private void OpenFile(object sender, RoutedEventArgs e) => Run(() =>
    {
        var dialog = new OpenFileDialog { Filter = "JSON|*.json" };
        if (dialog.ShowDialog(host) != true || !Confirm()) return;
        session.Execute("formReplace", dialog.FileName);
        RefreshForm();
    });

    /// <summary>Сохраняет только проверенный результат.</summary>
    private void Save(object sender, RoutedEventArgs e) => SaveForm(false);

    /// <summary>Запрашивает новое имя даже у ранее сохранённой формы.</summary>
    private void SaveAs(object sender, RoutedEventArgs e) => SaveForm(true);

    /// <summary>Не применяет ввод при открытии или отмене диалога.</summary>
    private void SaveForm(bool saveAs) => Run(() =>
    {
        var path = MainWindow.SaveDocument(host,session,PendingInput,saveAs);
        if (path != null) Status.Text = "Сохранено • " + path;
    });
}
