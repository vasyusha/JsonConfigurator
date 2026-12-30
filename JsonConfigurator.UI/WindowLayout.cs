using System.Text.Json;
using System.Windows;
using System.Windows.Controls;

namespace JsonConfigurator.UI;

/// <summary>Размеры и порядок WPF-колонок, проверенные ядром.</summary>
internal sealed record ColumnView(double[] Widths, bool[] Stars, int[] Order);

/// <summary>Транспортное представление локальных настроек активного редактора.</summary>
internal sealed record LayoutView(double[] Panels, double[] Fields, Dictionary<int, ColumnView> Columns,
    bool Shown, double Height, string Scope)
{
    internal static readonly JsonSerializerOptions Options = new() { PropertyNamingPolicy = JsonNamingPolicy.CamelCase };

    /// <summary>Возвращает только фактические размеры содержимого без разделителей.</summary>
    internal static double[] Measure(Grid grid, params int[] indices) =>
        indices.Select(i => grid.ColumnDefinitions[i].ActualWidth).ToArray();

    /// <summary>Пропорции вместо фиксированной ширины позволяют менять размер окна.</summary>
    internal static void Apply(Grid grid, double[] widths, params int[] indices)
    {
        for (int i = 0; i < widths.Length; i++)
            grid.ColumnDefinitions[indices[i]].Width = new GridLength(widths[i], GridUnitType.Star);
    }
}

public partial class MainWindow
{
    /// <summary>Сохраняет размеры перед скрытием активной рабочей области.</summary>
    private void SaveActiveLayout()
    {
        if (!IsLoaded) return;
        try
        {
            if (FormHost.Content is FormEditor editor) editor.SaveLayout();
            else
            {
                bool shown = JsonPanel.Visibility == Visibility.Visible;
                double ratio = shown && PreviewRow.ActualHeight > 0
                    ? PreviewRow.ActualHeight / (PreviewRow.ActualHeight + EditorRow.ActualHeight) : previewRatio;
                var state = new LayoutView(LayoutView.Measure(FreeWorkspace,0,2,4), LayoutView.Measure(TableHeader,1,3),
                    new(), shown, ratio, scope.ToString());
                freeSession.Execute("layoutSave",JsonSerializer.Serialize(state,LayoutView.Options));
            }
        }
        catch (FormatException error) { Title = "Не удалось сохранить вид • " + error.Message; }
    }

    /// <summary>Восстанавливает разделители и видимость панели свободного документа.</summary>
    private void LoadFreeLayout(bool reset)
    {
        var state = JsonSerializer.Deserialize<LayoutView>(
            freeSession.Execute(reset ? "layoutReset" : "layoutLoad",""),LayoutView.Options)!;
        LayoutView.Apply(FreeWorkspace,state.Panels.Length == 0 ? [23,47,30] : state.Panels,0,2,4);
        LayoutView.Apply(TableHeader,state.Fields.Length == 0 ? [3,2] : state.Fields,1,3);
        previewRatio = state.Height;
        scope = int.Parse(state.Scope);
        SetPreview(state.Shown);
    }

    /// <summary>Возвращает исходный вид одного редактора, сохраняя поля и журнал.</summary>
    private void ResetLayout(object sender, RoutedEventArgs e)
    {
        try
        {
            if (FormHost.Content is FormEditor editor) editor.RestoreLayout(true);
            else LoadFreeLayout(true);
        }
        catch (FormatException error) { MessageBox.Show(this,error.Message,"Настройки вида"); }
    }
}

public partial class FormEditor
{
    /// <summary>Размеры вкладок, которые в текущем сеансе ещё не открывались.</summary>
    private Dictionary<int, ColumnView> savedColumns = new();

    /// <summary>Собирает измерения WPF. Выбор профиля и запись выполняет Core.</summary>
    internal void SaveLayout()
    {
        var panes = tables ? LayoutView.Measure(Workspace,0,2,4) : LayoutView.Measure(SimpleLayout,0,2);
        foreach (var (index, group) in columns)
        {
            var positions = index == displayedTab
                ? group.OrderBy(c => c.DisplayIndex).Select(c => Array.IndexOf(group,c)).ToArray()
                : order[index];
            // Пустая таблица может показывать минимум вместо ширины, заданной пользователем.
            var widths = group.Select(c => c.Width.IsStar || c.Width.IsAbsolute ? c.Width.Value : c.ActualWidth).ToArray();
            savedColumns[index] = new(widths,group.Select(c => c.Width.IsStar).ToArray(),positions);
        }
        bool shown = PreviewHeight.Height.Value > 0;
        var state = new LayoutView(panes,[],savedColumns,shown,shown ? PreviewHeight.Height.Value : previewSize.Value,
            tables ? model.GetProperty("preferredScope").GetString()! : "document");
        session.Execute("layoutSave", JsonSerializer.Serialize(state,LayoutView.Options));
    }

    /// <summary>Восстанавливает вид без пересоздания редакторов инспектора.</summary>
    internal void RestoreLayout(bool reset)
    {
        var state = JsonSerializer.Deserialize<LayoutView>(
            session.Execute(reset ? "layoutReset" : "layoutLoad",""),LayoutView.Options)!;
        if (!tables)
        {
            LayoutView.Apply(SimpleLayout,state.Panels.Length == 0 ? [3,2] : state.Panels,0,2);
            return;
        }
        LayoutView.Apply(Workspace,state.Panels.Length == 0 ? [220,380,320] : state.Panels,0,2,4);
        savedColumns = state.Columns;
        previewSize = new(state.Height);
        SetPreview(state.Shown);
        if (!reset) return;
        order.Clear();
        columns.Clear();
        displayedTab = -1;
        if (input.Count == 0) PaintTable(Request("tableView"),true);
        else BindColumns(model,model.GetProperty("tab").GetInt32());
    }
}