using Microsoft.Win32;
using System.Text.Json;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;

namespace JsonConfigurator.UI;

public partial class FormEditor
{
    /// <summary>Только режим отображения. Типы и разбор ввода определяет ядро.</summary>
    private readonly Dictionary<string,bool> plain = new();

    /// <summary>Открывает локальный файл выбранного справочника.</summary>
    private bool LoadSource(string id, Window owner)
    {
        var file = new OpenFileDialog { Filter = "Справочники|*.txt;*.tsv;*.json|Все файлы|*.*" };
        if (file.ShowDialog(owner) != true) return false;
        var count = session.Execute("sourceLoad",JsonSerializer.Serialize(new { id, path = file.FileName }));
        Status.Text = $"Загружено записей — {count}";
        return true;
    }

    /// <summary>Показывает результаты поиска C++ и возвращает индекс выбранной записи.</summary>
    private void PickSource(string path, string id)
    {
        if (input.Count != 0) throw new FormatException("Сначала исправьте ввод.");
        var window = new Window { Owner = dialog ?? host, Title = "Выбор из справочника",
            Background = (System.Windows.Media.Brush)FindResource("CanvasBrush"), Foreground = Foreground,
            Width = 620, Height = 480, MinHeight = 250, MinWidth = 390, WindowStartupLocation = WindowStartupLocation.CenterOwner };
        var layout = new DockPanel { Margin = new Thickness(16) };
        window.Content = layout;
        var search = new TextBox { Margin = new Thickness(0,0,0,8) };
        AutomationProperties.SetName(search,"Поиск по имени или GUID");
        DockPanel.SetDock(search,Dock.Top);
        layout.Children.Add(search);
        var buttons = new WrapPanel { Margin = new Thickness(0,10,0,0) };
        DockPanel.SetDock(buttons,Dock.Bottom);
        layout.Children.Add(buttons);
        var list = new ListBox { DisplayMemberPath = "Label" };
        ScrollViewer.SetHorizontalScrollBarVisibility(list, ScrollBarVisibility.Auto);
        var notice = new TextBlock { TextWrapping = TextWrapping.Wrap };
        DockPanel.SetDock(notice,Dock.Bottom);
        layout.Children.Add(notice);
        layout.Children.Add(list);
        void Search()
        {
            var rows = Request("sourceFind",new { id, query = search.Text });
            list.ItemsSource = rows.EnumerateArray().Select(r => new { Label = r.GetProperty("label").GetString(),
                Index = r.GetProperty("index").GetInt32() }).ToArray();
            list.SelectedValuePath = "Index";
            list.SelectedIndex = 0;
            notice.Text = rows.GetArrayLength() == 0 ? "Нет записей. Загрузите файл или измените поиск." : "";
        }
        ActionButton(buttons,"Загрузить файл",() =>
        {
            try { if (LoadSource(id,window)) Search(); }
            catch (FormatException error) { notice.Text = error.Message; }
        });
        ActionButton(buttons,"Отмена",() => window.DialogResult = false).IsCancel = true;
        ActionButton(buttons,"Выбрать",() =>
        {
            if (list.SelectedValue is not int index) return;
            session.Execute("sourceApply",JsonSerializer.Serialize(new { path,index }));
            window.DialogResult = true;
        },true).IsDefault = true;
        search.TextChanged += (_,_) => Search();
        Search();
        window.Loaded += (_,_) => search.Focus();
        if (window.ShowDialog() == true) RefreshForm();
    }
}

