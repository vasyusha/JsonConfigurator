using System.Windows;
using JsonConfigurator.UI.Editors;

namespace JsonConfigurator.UI;

public partial class MainWindow
{
    /// <summary>Редактирует имя, тип и текст выбранного значения.</summary>
    private void NodeForm(FreeNode? existing)
    {
        Form(existing == null ? "Новый элемент" : "Свойства элемента", existing == null, panel =>
        {
            var name = container.Kind == "Объект" ? Field(panel, "Имя поля", existing?.Name ?? "") : null;
            var kind = Choice(panel, "Тип", types, existing?.Kind ?? "Строка");
            kind.IsEnabled = existing == null;
            var label = LabelFor(panel, "Значение");
            var value = new System.Windows.Controls.TextBox { Text = existing?.Value ?? "", AcceptsReturn = true };
            panel.Children.Add(value);
            var boolean = Choice(panel, "Логическое значение", ["true","false"], existing?.Value == "true" ? "true" : "false");
            // Обновляет видимость полей при смене варианта ввода.
            void Update()
            {
                label.Visibility = value.Visibility = kind.SelectedIndex is 2 or 3 ? Visibility.Visible : Visibility.Collapsed;
                boolean.Visibility = panel.Children[panel.Children.IndexOf(boolean)-1].Visibility =
                    kind.SelectedIndex == 4 ? Visibility.Visible : Visibility.Collapsed;
            }
            kind.SelectionChanged += (_,_) => Update();
            Update();
            if (existing != null)
            {
                var initial = (name?.Text, value.Text, boolean.SelectedIndex);
                inspectorChanged = () => initial != (name?.Text, value.Text, boolean.SelectedIndex);
                if (name != null) name.TextChanged += (_, _) => UpdateCaptions();
                value.TextChanged += (_, _) => UpdateCaptions();
                boolean.SelectionChanged += (_, _) => UpdateCaptions();
            }
            return () =>
            {
                Edit(new { action = "node", parent = container.Pointer,
                    index = existing == null ? -1 : container.Children.IndexOf(existing),
                    name = name?.Text ?? "", kind = (string)kind.SelectedItem,
                    value = kind.SelectedIndex == 4 ? (string)boolean.SelectedItem : value.Text });
                return null;
            };
        });
    }
}
