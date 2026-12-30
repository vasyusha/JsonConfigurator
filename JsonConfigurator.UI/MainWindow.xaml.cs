using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using JsonConfigurator.UI.Editors;
using Microsoft.Win32;

namespace JsonConfigurator.UI;

/// <summary>Оболочка свободного JSON и запуска форм.</summary>
public partial class MainWindow : Window
{
    /// <summary>Подписи типов свободного редактора из Core.</summary>
    private string[] types = [];
    /// <summary>Корень снимка свободного режима.</summary>
    private FreeNode root = new() { Name = "$" };
    /// <summary>Открытый контейнер навигации.</summary>
    private FreeNode container;
    /// <summary>Номер и данные видимой строки таблицы.</summary>
    private sealed record Row(int Number, FreeNode Item);
    /// <summary>Элемент, отображаемый в инспекторе.</summary>
    private FreeNode? Selected => (Rows.SelectedItem as Row)?.Item;
    /// <summary>Область предпросмотра (документ, контейнер или строка).</summary>
    private int scope;
    /// <summary>Подавляет события выбора при смене источника списка.</summary>
    private bool refreshing;
    /// <summary>Предел глубины снимка с учётом оболочек WPF.</summary>
    private static readonly System.Text.Json.JsonSerializerOptions Options = new() { MaxDepth = 192 };

    /// <summary>Сравнивает видимые поля инспектора с их исходными значениями.</summary>
    private Func<bool>? inspectorChanged;
    /// <summary>Учитывает неприменённый ввод даже в скрытой вкладке.</summary>
    private bool FreeModified => freeSession.Execute("modified", FreeInput) != "";
    /// <summary>Только текст, который ещё не передан ядру.</summary>
    private string FreeInput => inspectorChanged?.Invoke() == true ? "pending" : "";

    /// <summary>Показывает состояние каждого режима даже в скрытой вкладке.</summary>
    internal void UpdateCaptions()
    {
        var local = FreeInput;
        Free.Tag = freeSession.Execute("caption", local);
        // Переход на другую строку пересоздаёт инспектор. Сначала завершаем его ввод.
        bool ready = local.Length == 0;
        Navigation.IsEnabled = Rows.IsEnabled = NavActions.IsEnabled = Actions.IsEnabled = ready;
        foreach (var button in Inspector.Children.OfType<Button>()) button.IsEnabled = ready;
        RedoButton.IsEnabled = freeSession.Execute("canRedo",local) != "";
        FreeQuick.Visibility = root.Container ? Visibility.Visible : Visibility.Collapsed;
        FreeQuick.IsEnabled = ready && Rows.SelectedIndex >= 0;
        FreeUp.IsEnabled = Rows.SelectedIndex > 0;
        FreeDown.IsEnabled = Rows.SelectedIndex + 1 < Rows.Items.Count;
        UndoButton.IsEnabled = !ready || freeSession.Execute("canUndo","") != "";
        Audit.Tag = defaultEditor?.Caption;
        Custom.Tag = customEditor?.Caption;
        Free.ToolTip = Free.Tag;
        Audit.ToolTip = Audit.Tag;
        DocumentTitle.Text = "/   " + Free.Tag;
        var editor = FormHost.Content as FormEditor;
        Title = editor == null ? Free.Tag + "  •  JsonConfigurator" : editor.Caption + "  •  " + editor.Title;
    }
    /// <summary>Подтверждает замену свободного документа.</summary>
    private bool ConfirmFree() => !FreeModified || MessageBox.Show(this,
        "Заменить свободный JSON без сохранения изменений?", "Свободный JSON",
        MessageBoxButton.YesNo, MessageBoxImage.Question, MessageBoxResult.No) == MessageBoxResult.Yes;

    /// <summary>Открывает пустой черновик аудита.</summary>
    public MainWindow()
    {

        RegisterEditor(freeSession, "free");
        freeSession.Execute("init", "{}");
        ProjectDocument(0);
        Closed += (_, _) => { pendingSession.Dispose(); freeSession.Dispose(); };
        container = root;
        InitializeComponent();
        // В рабочей области 1080p при 150% сохраняем доступ к нижнему краю окна.
        Height = Math.Min(Height,SystemParameters.WorkArea.Height);
        Width = Math.Min(Width,SystemParameters.WorkArea.Width);
        Refresh();
        try { LoadFreeLayout(false); }
        catch (FormatException error) { Status.Text = error.Message; }
        Closing += (_, args) =>
        {
            var changed = new List<string>();
            if (FreeModified) changed.Add("Свободный JSON — " + Free.Tag);
            if (defaultEditor?.Modified == true) changed.Add(defaultEditor.Title + " — " + defaultEditor.Caption);
            if (customEditor?.Modified == true) changed.Add(customEditor.Title + " — " + customEditor.Caption);
            if (changed.Count > 0)
                args.Cancel = MessageBox.Show(this, "Закрыть без сохранения изменений?\n\n" +
                    string.Join("\n",changed), "JsonConfigurator", MessageBoxButton.YesNo,
                    MessageBoxImage.Question, MessageBoxResult.No) != MessageBoxResult.Yes;
            if (!args.Cancel) SaveActiveLayout();
        };
        Closed += (_, _) => { defaultEditor?.Dispose(); customEditor?.Dispose(); };
        ShowProfile(DefaultProfile);
    }

    /// <summary>Штатный профиль приложения.</summary>
    private static string DefaultProfile => Path.Combine(AppContext.BaseDirectory, "Presets", "ParameterAudit.json");
    /// <summary>Представление штатного документа.</summary>
    private FormEditor? defaultEditor;
    /// <summary>Последняя выбранная внешняя форма.</summary>
    private FormEditor? customEditor;
    /// <summary>Заменяет только целевое представление после успешной загрузки схемы.</summary>
    private void ShowProfile(string profile, Interop.NativeDocument? pending = null, string path = "", bool create = false)
    {
        bool standard = string.Equals(Path.GetFullPath(profile), Path.GetFullPath(DefaultProfile), StringComparison.OrdinalIgnoreCase);
        var previous = standard ? defaultEditor : customEditor;
        if (standard && previous != null && pending == null && !create)
        {
            ActivateEditor(previous);
            return;
        }
        try
        {
            if (previous != null && previous == FormHost.Content) SaveActiveLayout();
            var next = new FormEditor(this,profile,pending,path,standard ? "audit" : "custom");
            if (previous != null && !previous.Confirm()) { next.Dispose(); return; }
            if (standard) defaultEditor = next;
            else
            {
                customEditor = next;
                Custom.Content = Path.GetFileNameWithoutExtension(profile);
                Custom.ToolTip = profile;
                Custom.Visibility = Visibility.Visible;
            }
            ActivateEditor(next,previous != null && previous == FormHost.Content);
            previous?.Dispose();
        }
        catch (FormatException error)
        {
            string message = $"Не удалось открыть {Path.GetFileName(profile)}. {error.Message}";
            if (!IsLoaded) Status.Text = message;
            else MessageBox.Show(this, message, "JsonConfigurator", MessageBoxButton.OK, MessageBoxImage.Warning);
        }
    }

    /// <summary>Меняет содержимое одного окна, сохраняя поля, выделение и историю других режимов.</summary>
    private void ActivateEditor(FormEditor? editor, bool saved = false)
    {
        if (!saved && FormHost.Content != editor) SaveActiveLayout();
        FormHost.Content = editor;
        FreeEditor.Visibility = editor == null ? Visibility.Visible : Visibility.Collapsed;
        FormHost.Visibility = editor == null ? Visibility.Collapsed : Visibility.Visible;
        UpdateCaptions();
        DocumentTitle.Visibility = editor == null ? Visibility.Visible : Visibility.Collapsed;
        Free.SetResourceReference(BackgroundProperty, editor == null ? "AccentBrush" : "SurfaceBrush");
        Audit.SetResourceReference(BackgroundProperty, editor != null && editor == defaultEditor ? "AccentBrush" : "SurfaceBrush");
        Custom.SetResourceReference(BackgroundProperty, editor != null && editor == customEditor ? "AccentBrush" : "SurfaceBrush");
    }

    /// <summary>Добавляет кнопку и связывает её с командой окна.</summary>
    private static Button AddButton(Panel panel, string title, Action run, bool primary = false)
    {
        var button = new Button { Content = title };
        if (primary) button.SetResourceReference(StyleProperty, "PrimaryButton");
        button.Click += (_, _) => run();
        panel.Children.Add(button);
        return button;
    }

    /// <summary>Размещает переносимую текстовую подпись.</summary>
    private static TextBlock LabelFor(Panel panel, string text)
    {
        var label = new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap };
        panel.Children.Add(label);
        return label;
    }

    /// <summary>Создаёт подписанное поле ввода.</summary>
    private static TextBox Field(Panel panel, string label, string value = "", bool multi = false)
    {
        LabelFor(panel, label);
        var box = new TextBox { Text = value, AcceptsReturn = multi, MinLines = multi ? 3 : 1,
            TextWrapping = multi ? TextWrapping.Wrap : TextWrapping.NoWrap };
        System.Windows.Automation.AutomationProperties.SetName(box, label);
        panel.Children.Add(box);
        return box;
    }

    /// <summary>Отображает список вариантов с выбранной строкой.</summary>
    private static ComboBox Choice(Panel panel, string label, string[] choices, string selected)
    {
        LabelFor(panel, label);
        var box = new ComboBox { ItemsSource = choices, SelectedItem = selected,
            Padding = new Thickness(7), Margin = new Thickness(0,5,0,12) };
        System.Windows.Automation.AutomationProperties.SetName(box, label);
        panel.Children.Add(box);
        return box;
    }

    /// <summary>Размещает редактор в диалоге создания или в инспекторе.</summary>
    private void Form(string title, bool modal, Func<StackPanel, Func<string?>> build)
    {
        var panel = new StackPanel();
        if (!modal) LabelFor(panel, title).Margin = new Thickness(0,0,0,15);
        var submit = build(panel);
        // Показывает ошибку команды непосредственно в форме.
        string? commit()
        {
            try { return submit(); }
            catch (FormatException error) { return error.Message; }
        }
        if (modal)
        {
            var action = "Добавить";
            var subtitle = container.Name;
            if (new EditorDialog(this, title, subtitle ?? "", panel, action, commit).ShowDialog() == true)
                Refresh();
            return;
        }
        var error = LabelFor(panel, "");
        error.SetResourceReference(ForegroundProperty, "WarningBrush");
        var actions = new WrapPanel();
        panel.Children.Add(actions);
        AddButton(actions, "Применить", () =>
        {
            var reason = commit();
            if (reason != null) { error.Text = reason; return; }
            Refresh();
        }, true);
        AddButton(actions, "Сбросить", ResetInspector);
        Inspector.Children.Add(panel);
    }

    /// <summary>Переключает вкладку без сброса второго сеанса.</summary>
    private void ChangeMode(object sender, RoutedEventArgs e)
    {
        if (sender == Audit) ShowProfile(DefaultProfile);
        else ActivateEditor(sender == Custom ? customEditor : null);
    }

    /// <summary>Обновляет список при поиске по имени или ID.</summary>
    private void Filter(object sender, TextChangedEventArgs e)
    {
        if (!IsLoaded || refreshing) return;
        FillNavigation();
    }

    /// <summary>Заполняет навигацию без повторного вызова обработчика выбора.</summary>
    private void FillNavigation()
    {
        bool previous = refreshing;
        refreshing = true;
        Placeholder.Text = "Поиск контейнера";
        Placeholder.Visibility = Search.Text.Length == 0 ? Visibility.Visible : Visibility.Collapsed;
        var entries = root.Containers();
        Navigation.ItemsSource = entries.Where(x => Matches(x)).ToList();
        Navigation.SelectedItem = container;
        if (Navigation.SelectedItem != null) Navigation.ScrollIntoView(Navigation.SelectedItem);
        refreshing = previous;
    }

    /// <summary>Проверяет соответствие строки тексту поиска.</summary>
    private bool Matches(FreeNode entry) =>
        entry.Name.Contains(Search.Text, StringComparison.OrdinalIgnoreCase);


    /// <summary>Нумерует видимые строки с единицы.</summary>
    private void SetRows(IEnumerable<FreeNode> items)
    {
        Rows.ItemsSource = items.Select((item, index) => new Row(index + 1, item)).ToList();
    }

    /// <summary>Отображает выбранный контейнер или группу.</summary>
    private void Navigate(object sender, SelectionChangedEventArgs e)
    {
        if (refreshing || Navigation.SelectedItem == null) return;
        container = (FreeNode)Navigation.SelectedItem;
        Refresh();
    }

    /// <summary>Обновляет панели и состояние кнопок.</summary>
    private void Refresh()
    {
        refreshing = true;
        Audit.SetResourceReference(BackgroundProperty, "SurfaceBrush");
        Free.SetResourceReference(BackgroundProperty, "AccentBrush");
        NavActions.Children.Clear();
        Actions.Children.Clear();
        NavTitle.Text = "КОНТЕЙНЕРЫ";
        DocumentTitle.ToolTip = freeSession.Execute("path", "");
        Totals.Text = $"Элементов {container.Children.Count}    |    UTF-8";
        FillNavigation();
        ShowFree();
        refreshing = false;
        TableHeader.Visibility = Rows.Items.Count == 0 ? Visibility.Collapsed : Visibility.Visible;
        FieldTitle.Text = "Имя поля";
        DetailTitle.Text = "Тип и значение";
        Track();
        ShowInspector();
        UpdateCaptions();
        UpdatePreview();
        Status.Text = "Перед сохранением примените или сбросьте изменения инспектора.";
    }

    /// <summary>Отображает команды и строки свободного режима.</summary>
    private void ShowFree()
    {
        Meta.Text = "JSON   /   " + container.Kind;
        if (!root.Container)
        {
            Heading.Text = "Корневое значение";
            Meta.Text = "JSON";
            Hint.Text = "Выберите строку, чтобы изменить значение в инспекторе.";
            SetRows([root]);
            return;
        }
        Heading.Text = container.Name + "   /   " + container.Kind;
        Hint.Text = "Выберите контейнер слева. Объект хранит именованные поля, массив — элементы по порядку.";
        AddButton(Actions, "＋ Добавить элемент", () => NodeForm(null), true);
        AddButton(NavActions, root.Kind == "Объект" ? "Корень → массив" : "Корень → объект", () =>
        {
            Edit(new { action = "toggle" });
            Refresh();
        }).IsEnabled = root.Children.Count == 0;
        SetRows(container.Children);
    }

    /// <summary>Возвращает только поля активной строки, не затрагивая журнал документа.</summary>
    private void ResetInspector()
    {
        ShowInspector();
        UpdateCaptions();
        Status.Text = "Ввод в инспекторе сброшен.";
    }

    /// <summary>Обновляет инспектор при выборе строки.</summary>
    private void Inspect(object sender, SelectionChangedEventArgs e)
    {
        if (refreshing) return;
        freeSession.Execute("selectRow",Rows.SelectedIndex.ToString());
        ShowInspector();
        UpdateCaptions();
        UpdatePreview();
    }

    /// <summary>Выбирает форму для активной строки или группы.</summary>
    private void ShowInspector()
    {
        inspectorChanged = null;
        Inspector.Children.Clear();
        if (Selected is FreeNode node)
        {
            NodeForm(node);
            if (node == root) return;
            if (node.Container) AddButton(Inspector, "Открыть", () => { container = node; Refresh(); });
            AddButton(Inspector, "Удалить", () =>
            {
                if (node.Children.Count > 0 && new EditorDialog(this, "Удаление элемента", node.Name,
                    new TextBlock { Text = "Удалить все вложенные элементы?" }, "Удалить", () => null, "×").ShowDialog() != true) return;
                Edit(new { action = "remove", path = node.Pointer });
                Refresh();
            });
        }
        else LabelFor(Inspector, "Выберите элемент в таблице для редактирования.");
    }

    /// <summary>Доля высоты окна под предпросмотр при повторном открытии.</summary>
    private double previewRatio = 0.30;

    /// <summary>Раскрывает область JSON и восстанавливает размер.</summary>
    private void TogglePreview(object sender, RoutedEventArgs e)
    {
        bool opening = JsonPanel.Visibility != Visibility.Visible;
        if (!opening && PreviewRow.ActualHeight > 0)
            previewRatio = PreviewRow.ActualHeight / (PreviewRow.ActualHeight + EditorRow.ActualHeight);

        SetPreview(opening);
    }

    /// <summary>Применяет показ и долю высоты без изменения данных.</summary>
    private void SetPreview(bool opening)
    {
        PreviewRow.MinHeight = opening ? 110 : 0;
        EditorRow.Height = new GridLength(opening ? 1 - previewRatio : 1, GridUnitType.Star);
        PreviewRow.Height = opening ? new GridLength(previewRatio, GridUnitType.Star) : new GridLength(0);
        JsonPanel.Visibility = opening ? Visibility.Visible : Visibility.Collapsed;
        JsonButton.SetResourceReference(BackgroundProperty, opening ? "SelectedBrush" : "SurfaceBrush");
        UpdatePreview();
    }

    /// <summary>Запрашивает текст всей текущей ревизии для просмотра.</summary>
    private string FullJson() => freeSession.Execute("read", "");

    /// <summary>Запрашивает у Core выбранный фрагмент JSON.</summary>
    private void UpdatePreview()
    {
        if (JsonPanel.Visibility != Visibility.Visible) return;
        Scopes.Children.Clear();
        // Добавляет кнопку выбора области просмотра.
        int visibleScope = scope == 2 && Selected == null ? 0 : scope;
        void Tab(int id, string name) => AddButton(Scopes, name, () => { scope = id; UpdatePreview(); }, visibleScope == id);
        Tab(0, "Весь файл");
        Tab(1, "Контейнер");
        if (Selected != null) Tab(2, "Выбранный объект");
        Preview.Text = visibleScope switch
        {
            1 => freeSession.Execute("read", container.Pointer),
            2 when Selected is { } entry => freeSession.Execute("read", entry.Pointer),
            _ => FullJson()
        };
    }

    /// <summary>Выбирает путь назначения и показывает результат сохранения.</summary>
    private void Export(object sender, RoutedEventArgs e) => SaveFree(false);

    /// <summary>Всегда запрашивает новое назначение.</summary>
    private void ExportAs(object sender, RoutedEventArgs e) => SaveFree(true);

    /// <summary>Передаёт ядру состояние инспектора и отображает результат записи.</summary>
    private void SaveFree(bool saveAs)
    {
        try
        {
            var path = SaveDocument(this,freeSession,FreeInput,saveAs);
            if (path == null) return;
            DocumentTitle.ToolTip = path;
            Status.Text = "Сохранено — " + path;
            UpdateCaptions();
        }
        catch (FormatException ex) { Status.Text = ex.Message; }
    }
}
