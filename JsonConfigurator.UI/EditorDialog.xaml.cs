using System.Windows;
using System.Windows.Input;

namespace JsonConfigurator.UI;

/// <summary>Модальная оболочка форм и подтверждений редактора.</summary>
public partial class EditorDialog : Window
{
    /// <summary>Действие подтверждения, возвращающее текст ошибки при отказе.</summary>
    private readonly Func<string?> commit;

    /// <summary>Настраивает заголовок, владельца и область формы.</summary>
    internal EditorDialog(Window owner, string title, string subtitle, UIElement fields,
        string action, Func<string?> commit, string icon = "＋")
    {
        InitializeComponent();
        Owner = owner;
        MaxHeight = SystemParameters.WorkArea.Height * 0.9;
        Title = title;
        Subtitle.Text = subtitle;
        Fields.Content = fields;
        Confirm.Content = action;
        IconText.Text = icon;
        this.commit = commit;
        ContentRendered += (_, _) => Fields.MoveFocus(new TraversalRequest(FocusNavigationDirection.First));
    }

    /// <summary>Закрывает окно только после успешного применения.</summary>
    private void Accept(object sender, RoutedEventArgs e)
    {
        var reason = commit();
        if (reason == null) DialogResult = true;
        else Error.Text = reason;
    }

    /// <summary>Перемещает окно за заголовок.</summary>
    private void DragHeader(object sender, MouseButtonEventArgs e)
    {
        if (e.LeftButton == MouseButtonState.Pressed) DragMove();
    }

    /// <summary>Отменяет ввод без отправки команды.</summary>
    private void CloseDialog(object sender, RoutedEventArgs e) => DialogResult = false;
}
