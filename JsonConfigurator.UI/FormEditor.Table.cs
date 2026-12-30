using System.ComponentModel;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Media;

namespace JsonConfigurator.UI;

/// <summary>Отображает подготовленную ядром компоновку, сохраняя исходные индексы при сортировке.</summary>
public partial class FormEditor
{
    /// <summary>Индекс строки JSON и текст навигации.</summary>
    private sealed record NavigationItem(int Index, string Label);
    /// <summary>Индекс и уже отформатированные ячейки из ядра.</summary>
    private sealed record RecordItem(int Index, string[] Cells);
    /// <summary>Признак выбранной компоновки 1.3.</summary>
    private bool tables;
    /// <summary>Подавляет события от обновления привязок.</summary>
    private bool painting;
    /// <summary>Последний снимок для команд интерфейса.</summary>
    private JsonElement model;
    /// <summary>Последний снимок основного окна без промежуточных состояний диалога.</summary>
    private JsonElement painted;
    /// <summary>Окно ввода новой записи.</summary>
    private Window? dialog;
    /// <summary>Сообщения формы создания.</summary>
    private TextBlock? dialogError;
    /// <summary>Высота перед сворачиванием предпросмотра.</summary>
    private GridLength previewSize = new(180);
    /// <summary>Порядок столбцов по вкладкам текущего окна.</summary>
    private readonly Dictionary<int, int[]> order = new();
    /// <summary>Настроенные пользователем колонки по вкладкам текущего окна.</summary>
    private readonly Dictionary<int, DataGridColumn[]> columns = new();
    /// <summary>Вкладка, к которой относятся видимые колонки.</summary>
    private int displayedTab = -1;

    /// <summary>Команды панели при первой отрисовке.</summary>
    private bool toolsReady;

    /// <summary>Размещает общие редакторы и предпросмотр в рабочей области.</summary>
    private void PrepareTable()
    {
        tables = true;
        // Резервируем место под строки даже при переносе команд на вторую строку.
        void ResizePreview(object sender, SizeChangedEventArgs e) =>
            PreviewHeight.MaxHeight = Math.Max(90,ActualHeight - Tools.ActualHeight - Status.ActualHeight - 358);
        SizeChanged += ResizePreview;
        Tools.SizeChanged += ResizePreview;
        Status.SizeChanged += ResizePreview;
        void ResizeDetails(object sender, SizeChangedEventArgs e) =>
            GroupDetails.MaxHeight = Math.Clamp(CenterPane.ActualHeight - RowActions.ActualHeight -
                GroupActions.ActualHeight - Tabs.ActualHeight - 112, 40, 100);
        CenterPane.SizeChanged += ResizeDetails;
        RowActions.SizeChanged += ResizeDetails;
        GroupActions.SizeChanged += ResizeDetails;
        Tabs.SizeChanged += ResizeDetails;

        SimpleLayout.Visibility = Visibility.Collapsed;
        TableLayout.Visibility = Visibility.Visible;
        SimpleEditor.Child = null;
        InspectorHost.Child = Scroll;
        SimplePreview.Children.Remove(Preview);
        CodeHost.Child = Preview;
        SimplePreview.Children.Remove(IssuePanel);
        LeftPane.Children.Insert(LeftPane.Children.Count - 1, IssuePanel);
        IssuePanel.Margin = new Thickness(0,4,0,4);
        IssuePanel.MaxHeight = 85;
        RootButton.Visibility = PreviewButton.Visibility = Visibility.Visible;
    }

    /// <summary>Получает независимый снимок. JSON документа разбирает только ядро.</summary>
    private JsonElement Request(string command, object? arguments = null)
    {
        var json = session.Execute(command, arguments == null ? "" : JsonSerializer.Serialize(arguments));
        return JsonSerializer.Deserialize<JsonElement>(json);
    }

    /// <summary>Создаёт кнопку действия без привязки к именам полей документа.</summary>
    private Button ActionButton(Panel panel, string caption, Action handler, bool selected = false)
    {
        var button = new Button { Content = caption, Padding = new Thickness(8,4,8,4) };
        if (selected) button.Style = (Style)FindResource("PrimaryButton");
        button.Click += (_, _) => Run(handler);
        panel.Children.Add(button);
        return button;
    }

    /// <summary>Обновляет только видимые редакторы, сохраняя позицию курсора при вводе.</summary>
    private void PaintTable(JsonElement view, bool typing = false)
    {
        painting = true;
        try
        {
            model = view;
            var fields = view.GetProperty("fields");
            if (typing) UpdateRows(fields);
            else
            {
                panels.Clear();
                Fields.Children.Clear();
                input.Clear();
                plain.Clear();
                foreach (var row in fields.EnumerateArray()) RenderRow(row);
            }
            if (dialog != null)
            {
                dialogError!.Text = "";
                return;
            }
            bool Same(string key) => painted.ValueKind == JsonValueKind.Object &&
                JsonElement.DeepEquals(painted.GetProperty(key), view.GetProperty(key));
            string Text(string key) => view.GetProperty(key).GetString()!;
            int Index(string key) => view.GetProperty(key).GetInt32();
            bool Flag(string key) => view.GetProperty(key).GetBoolean();
            Title = Text("title") + "  •  JsonConfigurator";
            PresetTitle.Text = Text("title");
            if (!toolsReady)
            {
                string[] names = ["new","open","undo","redo","validate","save","document","preview"];
                var buttons = names.Select((key,index) => (key, button:Tools.Children[index])).ToDictionary(x => x.key,x => x.button);
                Tools.Children.Clear();
                foreach (var key in view.GetProperty("toolbar").Deserialize<string[]>()!.Distinct())
                {
                    Tools.Children.Add(buttons[key]);
                    if (key == "undo") Tools.Children.Add(Forward);
                    if (key == "save") Tools.Children.Add(SaveAsButton);
                }
                Tools.Children.Add(RootButton);
                foreach (var source in view.GetProperty("sources").EnumerateArray())
                    ActionButton(Tools,"Загрузить " + source.GetProperty("title").GetString(),
                        () => LoadSource(source.GetProperty("id").GetString()!, host));
                // Компактные команды помещаются в одну строку при минимальной ширине окна.
                foreach (var button in Tools.Children.OfType<Button>())
                {
                    button.Padding = new Thickness(6,6,6,6);
                    button.Margin = new Thickness(0,2,5,2);
                }
                toolsReady = true;
            }
            bool editing = Flag("staged");
            ExplicitActions.Visibility = editing ? Visibility.Visible : Visibility.Collapsed;
            LeftPane.IsEnabled = RootButton.IsEnabled = Scopes.IsEnabled = !editing && input.Count == 0;
            GroupActions.IsEnabled = RowActions.IsEnabled = Chips.IsEnabled = Tabs.IsEnabled = Records.IsEnabled = LeftPane.IsEnabled;
            IssuePanel.IsEnabled = !editing;
            Forward.IsEnabled = session.Execute("canRedo",PendingInput) != "";
            Back.IsEnabled = input.Count > 0 || editing || session.Execute("canUndo","") != "";
            Status.Text = editing ? "Изменения инспектора ожидают подтверждения." :
                session.Execute("path","") is { Length: > 0 } path ? path : "Новый документ";
            InspectorTitle.Text = Text("inspector");
            NavigationTitle.Text = Text("navTitle");
            if (SearchBox.Text != Text("search")) SearchBox.Text = Text("search");
            if (!Same("navigation"))
            {
                var choices = view.GetProperty("navigation").EnumerateArray()
                    .Select(x => new NavigationItem(x.GetProperty("index").GetInt32(), x.GetProperty("label").GetString()!)).ToArray();
                Groups.ItemsSource = choices;
            }
            Groups.SelectedValue = Index("group");
            GroupTitle.Text = (Groups.SelectedItem as NavigationItem)?.Label ?? "";
            if (!typing && Groups.SelectedItem != null) Groups.ScrollIntoView(Groups.SelectedItem);
            GroupAdd.Content = Text("addGroup");
            GroupAdd.IsEnabled = Flag("canGroup");
            GroupActions.Visibility = RowActions.Visibility = Index("group") < 0 ? Visibility.Collapsed : Visibility.Visible;
            RowAdd.Content = Text("addRow");
            RowAdd.IsEnabled = Flag("canRow");
            RowRemove.IsEnabled = Index("row") >= 0;
            GroupQuick.Visibility = GroupActions.Visibility;
            CopyGroup.IsEnabled = Flag("canGroup");
            CopyRow.IsEnabled = Flag("canRow") && RowRemove.IsEnabled;
            GroupUp.IsEnabled = Flag("groupUp");
            GroupDown.IsEnabled = Flag("groupDown");
            RowUp.IsEnabled = Flag("rowUp");
            RowDown.IsEnabled = Flag("rowDown");
            GroupQuick.ToolTip = Text("search").Length == 0 ? null : "Для перемещения очистите поиск.";
            RowActions.ToolTip = Index("sort") < 0 ? null : "Для перемещения снимите сортировку щелчком по заголовку до исчезновения стрелки.";
            if (!Same("tabs") || !Same("tab"))
            {
                Tabs.Children.Clear();
                int tab = 0;
                foreach (var title in view.GetProperty("tabs").EnumerateArray())
                {
                    int index = tab++;
                    ActionButton(Tabs, title.GetString()!, () => MoveTo("tab", index), index == Index("tab"));
                }
            }
            if (!Same("collections"))
            {
                Chips.Children.Clear();
                int collection = 0;
                foreach (var spec in view.GetProperty("collections").EnumerateArray())
                {
                    int id = collection++;
                    var line = new WrapPanel();
                    Chips.Children.Add(line);
                    line.Children.Add(new TextBlock { Text = spec.GetProperty("title").GetString(), Margin = new Thickness(0,0,9,0),
                        Foreground = (Brush)FindResource("MutedBrush"), VerticalAlignment = VerticalAlignment.Center });
                    if (spec.TryGetProperty("members",out var members))
                    {
                        int number = 0;
                        foreach (var member in members.EnumerateArray())
                        {
                            int memberIndex = number++;
                            ActionButton(line,member.GetProperty("addText").GetString()!,
                                () => BeginCreate("collection",id,memberIndex)).Tag = spec.GetProperty("path").GetString();
                        }
                    }
                    else
                    {
                        var button = ActionButton(line,spec.GetProperty("add").GetString()!, () => BeginCreate("collection", id));
                        button.IsEnabled = spec.GetProperty("enabled").GetBoolean();
                        button.Tag = spec.GetProperty("path").GetString();
                    }
                    int chipIndex = 0;
                    foreach (var entry in spec.GetProperty("chips").EnumerateArray())
                    {
                        int index = chipIndex++;
                        var chip = new StackPanel { Orientation = Orientation.Horizontal };
                        line.Children.Add(chip);
                        var edit = ActionButton(chip,entry.GetString()!, () =>
                        {
                            RequireAccepted();
                            PaintTable(Request("tableMove",new { action = "chip", collection = id, index }));
                        });
                        // В именах из документа подчёркивание не обозначает клавишу доступа.
                        edit.Content = new TextBlock { Text = entry.GetString(), MaxWidth = 240, TextTrimming = TextTrimming.CharacterEllipsis };
                        System.Windows.Automation.AutomationProperties.SetName(edit, entry.GetString()!);
                        edit.Margin = new Thickness(0,3,1,3);
                        edit.ToolTip = "Редактировать • " + entry.GetString();
                        var remove = ActionButton(chip,"×", () => Remove("collection",spec.GetProperty("confirm").GetBoolean(),id,index));
                        remove.Padding = new Thickness(7,4,7,4);
                        remove.ToolTip = "Удалить " + entry.GetString();
                    }
                }
            }
            BindColumns(view, Index("tab"));
            if (!Same("items") || !Same("tab"))
            {
                var items = view.GetProperty("items").EnumerateArray().Select(x =>
                    new RecordItem(x.GetProperty("index").GetInt32(), x.GetProperty("cells").Deserialize<string[]>()!)).ToArray();
                Records.ItemsSource = items;
            }
            Records.SelectedValue = Index("row");
            if (!typing && Records.SelectedItem != null) Records.ScrollIntoView(Records.SelectedItem);
            EmptyMessage.Text = Records.Items.Count == 0 ? Text("empty") : "";
            if (!Same("scopes") || !Same("scope"))
            {
                Scopes.Children.Clear();
                foreach (var entry in view.GetProperty("scopes").EnumerateArray())
                {
                    var key = entry.GetString()!;
                    var label = key switch { "document" => "Весь файл", "navigationItem" => "Группа", _ => "Выбранный объект" };
                    ActionButton(Scopes,label,() => MoveTo("scope",text:key), key == Text("scope"));
                }
            }
            if (!Same("preview")) Preview.Text = Text("preview");
            ShowIssues(view.GetProperty("summary"));
            painted = view;
        }
        finally { painting = false; }
    }

    /// <summary>Сохраняет ширину и перестановки заголовков при переключении вкладок.</summary>
    private void BindColumns(JsonElement view, int tab)
    {
        if (displayedTab != tab)
        {
            if (displayedTab >= 0)
                order[displayedTab] = Records.Columns.OrderBy(col => col.DisplayIndex).Select(col => Records.Columns.IndexOf(col)).ToArray();
            Records.Columns.Clear();
            if (!columns.TryGetValue(tab, out var saved))
            {
                var style = new Style(typeof(TextBlock));
                style.Setters.Add(new Setter(ToolTipProperty,new Binding("Text") { RelativeSource = RelativeSource.Self }));
                style.Setters.Add(new Setter(MarginProperty, new Thickness(8,0,8,0)));
                style.Setters.Add(new Setter(VerticalAlignmentProperty, VerticalAlignment.Center));
                style.Setters.Add(new Setter(TextBlock.TextTrimmingProperty, TextTrimming.CharacterEllipsis));
                saved = view.GetProperty("columns").EnumerateArray().Select((x,i) => (DataGridColumn)new DataGridTextColumn
                {
                    Header = x.GetProperty("label").GetString(), Binding = new Binding($"Cells[{i}]"),
                    Width = new DataGridLength(1, DataGridLengthUnitType.Star), ElementStyle = style, CanUserSort = true
                }).ToArray();
                if (savedColumns.TryGetValue(tab,out var sizes))
                {
                    order[tab] = sizes.Order;
                    for (int i = 0; i < saved.Length; ++i)
                        saved[i].Width = new DataGridLength(sizes.Widths[i],sizes.Stars[i] ? DataGridLengthUnitType.Star : DataGridLengthUnitType.Pixel);
                }
                columns[tab] = saved;
            }
            foreach (var col in saved)
            {
                col.ClearValue(DataGridColumn.DisplayIndexProperty);
                Records.Columns.Add(col);
            }
            if (order.TryGetValue(tab, out var positions))
                for (int i = 0; i < positions.Length; i++) Records.Columns[positions[i]].DisplayIndex = i;
            displayedTab = tab;
        }
        for (int i = 0; i < Records.Columns.Count; i++)
            Records.Columns[i].SortDirection = view.GetProperty("sort").GetInt32() != i ? null :
                view.GetProperty("descending").GetBoolean() ? ListSortDirection.Descending : ListSortDirection.Ascending;
    }

    /// <summary>Оставляет некорректный ввод в редакторе и предотвращает его случайную потерю.</summary>
    private void RequireAccepted()
    {
        if (input.Count > 0) throw new FormatException("Исправьте ввод или нажмите «Отменить».");
        if (model.GetProperty("staged").GetBoolean()) throw new FormatException("Примените или сбросьте изменения инспектора.");
    }

    /// <summary>Передаёт переход в ядро. Возвращаемый снимок уже содержит новое выделение.</summary>
    private void MoveTo(string action, int index = -1, string text = "", string path = "")
    {
        RequireAccepted();
        PaintTable(Request("tableMove",new { action, index, text, path }));
    }

    /// <summary>Отправляет запрос поиска в Core.</summary>
    private void SearchChanged(object sender, TextChangedEventArgs e)
    {
        if (tables && !painting) Run(() => MoveTo("search",text:SearchBox.Text));
    }

    /// <summary>Выбор исходного элемента навигации.</summary>
    private void GroupChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!painting && Groups.SelectedItem is NavigationItem item) Run(() => MoveTo("group",item.Index));
    }

    /// <summary>Выбор исходной строки даже после сортировки.</summary>
    private void RowChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!painting && Records.SelectedItem is RecordItem item) Run(() => MoveTo("row",item.Index));
    }

    /// <summary>Сортировка затрагивает только проекцию.</summary>
    private void ColumnSorted(object sender, DataGridSortingEventArgs e)
    {
        e.Handled = true;
        Run(() => MoveTo("sort",Records.Columns.IndexOf(e.Column)));
    }

    /// <summary>Передаёт вид записи и выбранную команду без изменения коллекций в WPF.</summary>
    private void QuickClick(object sender, RoutedEventArgs e) => Run(() =>
    {
        RequireAccepted();
        var parts = ((string)((Button)sender).Tag).Split(':');
        session.Execute("tableQuick", JsonSerializer.Serialize(new { kind = parts[0], action = parts[1] }));
        RefreshForm();
    });

    /// <summary>Открывает поля документа.</summary>
    private void SelectRoot(object sender, RoutedEventArgs e) => Run(() => MoveTo("document"));
    /// <summary>Открывает поля группы.</summary>
    private void SelectGroup(object sender, RoutedEventArgs e) => Run(() => MoveTo("row"));
    /// <summary>Запускает диалог группы.</summary>
    private void AddGroup(object sender, RoutedEventArgs e) => Run(() => BeginCreate("group"));
    /// <summary>Запускает диалог строки.</summary>
    private void AddRow(object sender, RoutedEventArgs e) => Run(() => BeginCreate("row"));
    /// <summary>Удаляет текущую группу.</summary>
    private void RemoveGroup(object sender, RoutedEventArgs e) => Run(() => Remove("group",model.GetProperty("confirmGroup").GetBoolean()));
    /// <summary>Удаляет текущую запись.</summary>
    private void RemoveRow(object sender, RoutedEventArgs e) => Run(() => Remove("row",model.GetProperty("confirmRow").GetBoolean()));

    /// <summary>При необходимости запрашивает подтверждение перед транзакцией.</summary>
    private void Remove(string kind, bool confirm, int collection = -1, int index = -1)
    {
        RequireAccepted();
        if (confirm)
        {
            bool group = kind == "group";
            var prompt = new TextBlock
            {
                Text = group ? "Удалить группу со всеми вложенными данными?" : "Удалить выбранный объект?",
                TextWrapping = TextWrapping.Wrap, FontSize = 17
            };
            var confirmation = new EditorDialog(host, group ? "Удаление группы" : "Подтверждение удаления",
                GroupTitle.Text, prompt, group ? "Удалить группу" : "Удалить", () => null, "×");
            if (confirmation.ShowDialog() != true) return;
        }
        session.Execute("tableRemove", JsonSerializer.Serialize(new { kind, collection, index }));
        RefreshForm();
    }

    /// <summary>Один рендерер строит и правый инспектор, и отдельное окно создания.</summary>
    private void BeginCreate(string kind, int collection = -1, int member = -1)
    {
        RequireAccepted();
        var draft = Request("tableBegin",new { kind, collection, member });
        var spec = draft.GetProperty("dialog");
        var title = spec.GetProperty("title").GetString()!;
        dialog = new Window
        {
            Title = title, Owner = host, ShowInTaskbar = false, WindowStartupLocation = WindowStartupLocation.CenterOwner,
            MaxHeight = SystemParameters.WorkArea.Height * 0.9,
            Width = 490, Height = 530, MinWidth = 370, MinHeight = 300, Foreground = Foreground,
            Background = (Brush)FindResource("SurfaceBrush"), FontSize = FontSize
        };
        var layout = new DockPanel { Margin = new Thickness(20) };
        dialog.Content = layout;
        var heading = new TextBlock { Text = title, FontSize = 19, FontWeight = FontWeights.SemiBold, Margin = new Thickness(4,0,0,14) };
        DockPanel.SetDock(heading,Dock.Top);
        layout.Children.Add(heading);
        var actions = new WrapPanel { HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0,12,0,0) };
        DockPanel.SetDock(actions,Dock.Bottom);
        layout.Children.Add(actions);
        dialogError = new TextBlock { Foreground = (Brush)FindResource("WarningBrush"), TextWrapping = TextWrapping.Wrap };
        DockPanel.SetDock(dialogError,Dock.Bottom);
        layout.Children.Add(dialogError);
        ActionButton(actions,"Отмена",() => dialog.DialogResult = false).IsCancel = true;
        ActionButton(actions,spec.TryGetProperty("confirmText",out var caption) ? caption.GetString()! : "Создать",() =>
        {
            Commit();
            session.Execute("tableApply","");
            dialog.DialogResult = true;
        },true).IsDefault = true;
        InspectorHost.Child = null;
        layout.Children.Add(Scroll);
        try
        {
            PaintTable(draft);
            Scroll.ScrollToTop();
            dialog.ShowDialog();
        }
        finally
        {
            layout.Children.Remove(Scroll);
            InspectorHost.Child = Scroll;
            dialog = null;
            dialogError = null;
            session.Execute("tableCancel","");
            RefreshForm();
        }
    }

    /// <summary>Публикует правку инспектора одной ревизией.</summary>
    private void ApplyInspector(object sender, RoutedEventArgs e) => Run(() =>
    {
        Commit();
        session.Execute("tableApply","");
        RefreshForm();
    });

    /// <summary>Возвращает последний опубликованный снимок.</summary>
    private void CancelInspector(object sender, RoutedEventArgs e) => Run(() =>
    {
        session.Execute("tableCancel","");
        RefreshForm();
    });

    /// <summary>Восстанавливает высоту предпросмотра после сворачивания.</summary>
    private void SwitchPreview(object sender, RoutedEventArgs e)
    {
        bool open = PreviewHeight.Height.Value > 0;
        if (open) previewSize = PreviewHeight.Height;
        SetPreview(!open);
    }

    /// <summary>Устанавливает видимость и запомненную высоту предпросмотра.</summary>
    private void SetPreview(bool shown)
    {
        PreviewHeight.MinHeight = shown ? 90 : 0;
        PreviewHeight.Height = shown ? previewSize : new GridLength(0);
        PreviewHandle.Height = new GridLength(shown ? 9 : 0);
        PreviewDivider.Visibility = shown ? Visibility.Visible : Visibility.Collapsed;
    }

    /// <summary>Сохраняет приоритет локальной отмены в текстовом поле.</summary>
    internal void TableShortcut(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.S && Keyboard.Modifiers == (ModifierKeys.Control | ModifierKeys.Shift))
        {
            SaveAs(sender,e);
            e.Handled = true;
            return;
        }
        if (Keyboard.Modifiers != ModifierKeys.Control) return;
        switch (e.Key)
        {
            case Key.N: NewFile(sender,e); break;
            case Key.O: OpenFile(sender,e); break;
            case Key.S: Save(sender,e); break;
            case Key.Y:
                if (Keyboard.FocusedElement is TextBox { IsReadOnly:false, CanRedo:true }) return;
                if (Forward.IsEnabled) Redo(sender,e);
                break;
            case Key.Z:
                if (Keyboard.FocusedElement is TextBox { IsReadOnly:false, CanUndo:true }) return;
                if (Back.IsEnabled) Undo(sender,e);
                break;
            default: return;
        }
        e.Handled = true;
    }
}
