namespace JsonConfigurator.UI.Editors;

/// <summary>Снимок свободного редактора.</summary>
internal sealed class FreeView
{
    /// <summary>Корневое значение для навигации.</summary>
    public FreeNode Root { get; init; } = new();
    /// <summary>Варианты в списке типов.</summary>
    public string[] Types { get; init; } = [];
}

/// <summary>Данные элемента для таблицы, дерева и инспектора.</summary>
internal sealed class FreeNode
{
    /// <summary>Имя узла.</summary>
    public string Name { get; init; } = "";
    /// <summary>Адрес узла.</summary>
    public string Pointer { get; init; } = "";

    /// <summary>Отображаемое название типа.</summary>
    public string Kind { get; init; } = "";
    /// <summary>Текст для поля ввода без преобразования чисел.</summary>
    public string Value { get; init; } = "";
    /// <summary>Вложенные строки в исходном порядке.</summary>
    public List<FreeNode> Children { get; init; } = [];
    /// <summary>Доступна ли навигация внутрь элемента.</summary>
    public bool Container { get; init; }
    /// <summary>Правая колонка таблицы.</summary>
    public string Detail => Container ? $"{Kind} · {Children.Count}" : $"{Kind}  {Value}";

    /// <summary>Порядок обхода левой панели.</summary>
    internal IEnumerable<FreeNode> Containers()
    {
        yield return this;
        foreach (var child in Children.Where(c => c.Container))
            foreach (var nested in child.Containers()) yield return nested;
    }
}

