#include "table.hpp"
#include "bindings.hpp"
#include <set>
#include <algorithm>
#include <stdexcept>
#include <windows.h>

namespace JsonConfigurator::Core
{
    namespace
    {
        using Pointer = Json::json_pointer;

        /// Отказывает в недоступной команде до публикации ревизии.
        [[noreturn]] void Reject(const std::string& message)
        {
            throw std::invalid_argument(message);
        }

        /// Проверяет границы сегментов, включая индексы 1 и 10.
        bool Under(const std::string& path, const std::string& base)
        {
            return path == base || (path.size() > base.size() && path[base.size()] == '/' && path.starts_with(base));
        }

        /// Возвращает указатель источника относительно родительской строки.
        std::string Source(const Json& spec)
        {
            return spec.at("source").at("path").get<std::string>();
        }

        /// Строковое представление ячейки без изменения значения в JSON.
        std::string Display(const Json& obj, const std::string& path)
        {
            Pointer pointer(path);
            if (!obj.contains(pointer)) return {};
            const auto& value = obj.at(pointer);
            return value.is_string() ? value.get<std::string>() : Render(value);
        }

        /// Переводит UTF-8 в UTF-16 для поиска без учёта регистра, включая кириллицу.
        std::wstring Wide(const std::string& value)
        {
            auto length = MultiByteToWideChar(CP_UTF8,0,value.c_str(),-1,nullptr,0);
            std::wstring result(length,L'\0');
            if (length) MultiByteToWideChar(CP_UTF8,0,value.c_str(),-1,result.data(),length);
            if (length) result.pop_back();
            return result;
        }

        /// Представление привязок одного снимка. Указатели вычисляются заново после удаления.
        struct Layout
        {
            /// Метаданные компоновки.
            const Preset& profile;
            const Json& ui;
            /// Текущее дерево документа.
            const Json& root;
            /// Объект навигации.
            const Json& nav;
            /// Описание вкладок.
            const Json& tables;
            /// Путь массива навигации.
            std::string groups;
            /// Индексы видимых групп в исходном порядке.
            std::vector<int> visible;

            /// Строит список по полям поиска из пресета.
            Layout(const Preset& preset, const Json& value, const TableSelection& state)
                : profile(preset), ui(preset.schema.at("x-ui")), root(value), nav(ui.at("navigation")),
                  tables(ui.at("tables")), groups(Source(nav))
            {
                auto search = nav.value("search",std::vector<std::string>{nav.at("title"),nav.at("key")});
                auto query = Wide(state.search);
                for (int i = 0; i < Count(groups); ++i)
                {
                    const auto& item = root.at(Pointer(groups) / static_cast<size_t>(i));
                    if (query.empty() || std::any_of(search.begin(),search.end(),[&](const auto& field)
                    {
                        auto text = Wide(Display(item,field));
                        return !text.empty() && FindStringOrdinal(FIND_FROMSTART,text.c_str(),-1,query.c_str(),-1,TRUE) >= 0;
                    })) visible.push_back(i);
                }
            }

            /// Отсутствующий необязательный массив показывается пустым.
            int Count(const std::string& path) const
            {
                Pointer p(path);
                return root.contains(p) ? static_cast<int>(root.at(p).size()) : 0;
            }

            /// Путь выбранной группы.
            std::string Group(const TableSelection& state) const
            {
                if (state.group < 0) Reject("Сначала выберите группу.");
                return groups + "/" + std::to_string(state.group);
            }

            /// Путь текущей таблицы.
            std::string List(const TableSelection& state) const
            {
                return Group(state) + Source(tables.at(state.tab));
            }

            /// Обновляет выделение при смене фильтра и после удаления.
            void Normalize(TableSelection& state) const
            {
                if (std::find(visible.begin(),visible.end(),state.group) == visible.end())
                {
                    state.chip.clear();
                    state.group = visible.empty() ? -1 : visible.front();
                    state.row = -1;
                }
                if (state.group < 0 || state.row >= Count(List(state))) state.row = -1;
            }

            /// Поднимается от ошибочного поля к таблице и группе, сохраняя физические индексы.
            void Locate(TableSelection& state, const std::string& path) const
            {
                state.chip.clear();
                state.search.clear();
                state.row = -1;
                state.document = true;
                for (int i = 0; i < Count(groups); ++i)
                {
                    auto group = groups + "/" + std::to_string(i);
                    if (!Under(path,group)) continue;
                    state.group = i;
                    state.document = false;
                    for (const auto& spec : ui.value("collections",Json::array()))
                    {
                        auto where = group + Source(spec);
                        auto members = BoundField(profile,where).value("x-ui",Json::object()).value("members",Json::array());
                        if (!members.empty() && root.contains(Pointer(where)))
                        {
                            for (const auto& entry : MemberEntries(root.at(Pointer(where)),members,where))
                                if (path == entry.at("path").get<std::string>()) { state.chip = path; return; }
                            continue;
                        }
                        for (int n = 0; n < Count(where); ++n)
                        {
                            auto key = where + "/" + std::to_string(n);
                            if (Under(path,key)) { state.chip = key; return; }
                        }
                    }
                    for (size_t t = 0; t < tables.size(); ++t)
                    {
                        auto list = group + Source(tables.at(t));
                        if (!Under(path,list)) continue;
                        state.tab = static_cast<int>(t);
                        state.sort = -1;
                        for (int r = 0; r < Count(list); ++r)
                            if (Under(path,list + "/" + std::to_string(r))) { state.row = r; break; }
                        break;
                    }
                    break;
                }
            }
        };

        /// Выбирает только поля объекта инспектора или перечисленные в модальном окне.
        Json Inspector(const Json& rows, const std::string& base, const std::vector<std::string>& exclude,
                       const Json& dialog)
        {
            Json output = Json::array();
            auto depth = std::count(base.begin(),base.end(),'/');
            auto append = [&](const Json& source)
            {
                auto row = source;
                row["depth"] = row.at("depth").get<int>() - depth;
                row.erase("issues");
                row.erase("issueCount");
                if (row.at("path").get<std::string>() == base) row["action"] = "";
                output.push_back(std::move(row));
            };
            if (!dialog.is_null() && dialog.contains("fields"))
            {
                for (const auto& name : dialog.at("fields"))
                {
                    auto field = base + name.get<std::string>();
                    for (const auto& row : rows)
                    {
                        const auto& path = row.at("path").get_ref<const std::string&>();
                        if (Under(path,field) || (Under(field,path) && row.at("present") == false)) append(row);
                    }
                }
                return output;
            }
            for (const auto& row : rows)
            {
                const auto& path = row.at("path").get_ref<const std::string&>();
                if (!Under(path,base)) continue;
                if (std::any_of(exclude.begin(),exclude.end(),[&](const auto& key){return Under(path,key);})) continue;
                append(row);
            }
            return output;
        }

        /// Заголовок кнопки с учётом метаданных выбранной коллекции.
        std::string AddLabel(const Json& ui, const Json& spec)
        {
            if (spec.contains("addText")) return spec.at("addText").get<std::string>();
            if (spec.contains("createDialog"))
                return ui.at("dialogs").at(spec.at("createDialog").get<std::string>()).at("title").get<std::string>();
            return "Добавить";
        }

        /// Допускает создание отсутствующей коллекции и учитывает maxItems.
        bool CanAdd(const Preset& preset, const Json& root, const std::string& path)
        {
            Pointer p(path);
            if (!root.contains(p.parent_pointer())) return false;
            const Json* schema = &preset.ui;
            std::vector<std::string> parts;
            while (!p.empty()) { parts.push_back(p.back()); p.pop_back(); }
            for (auto i = parts.rbegin(); i != parts.rend(); ++i)
                schema = schema->at("type") == "array" ? &schema->at("items") : &schema->at("properties").at(*i);
            Pointer ptr(path);
            return !root.contains(ptr) || root.at(ptr).size() < schema->value("maxItems",size_t{2000});
        }
    }

    /// Используется только для скомпилированного tableInspector.
    bool IsTable(const Preset& preset)
    {
        return !preset.expanded.is_null() && preset.schema.at("x-ui").at("editor") == "tableInspector";
    }

    /// Представление не содержит указателей на изменяемое дерево.
    Json TableView(const Preset& preset, const Json& root, TableSelection& state, const Json& dialog,
                   const Json& feedback, bool staged, const Json* prepared, std::string* preview)
    {
        Layout layout(preset,root,state);
        layout.Normalize(state);
        const auto& ui = layout.ui;
        const auto& nav = layout.nav;
        Json projected;
        if (!prepared)
        {
            auto copy = root;
            projected = FormRows(preset,copy,feedback,!feedback.is_null());
        }
        const auto& rows = prepared ? *prepared : projected;
        auto summary = rows.front();
        auto group = state.group < 0 ? "" : layout.Group(state);
        auto list = group.empty() ? "" : layout.List(state);
        auto selected = state.row < 0 ? "" : list + "/" + std::to_string(state.row);
        auto base = state.document || group.empty() ? "" : selected.empty() ? group : selected;
        if (!state.chip.empty() && root.contains(Pointer(state.chip))) base = state.chip;
        std::vector<std::string> excluded;
        if (base.empty()) excluded.push_back(layout.groups);
        if (!dialog.is_null()) base = dialog.at("path").get<std::string>();
        auto& table = layout.tables.at(state.tab);
        Json view = {
            {"title",preset.schema.at("title")},{"search",state.search},{"group",state.group},{"tab",state.tab},
            {"row",state.row},{"groupPath",group},{"listPath",list},{"navPath",layout.groups},
            {"navTitle",nav.value("label","Группы")},{"addGroup",AddLabel(ui,nav)},
            {"canGroup",CanAdd(preset,root,layout.groups)},{"confirmGroup",nav.value("confirmDelete",true)},
            {"addRow",AddLabel(ui,table)},{"canRow",!list.empty() && CanAdd(preset,root,list)},
            {"confirmRow",table.value("confirmDelete",false)},{"empty",group.empty() ? nav.value("emptyText","Нет групп") : table.value("emptyText","Нет записей")},
            {"navigation",Json::array()},{"tabs",Json::array()},{"columns",table.at("columns")},
            {"items",Json::array()},{"collections",Json::array()},{"summary",std::move(summary)},
            {"toolbar",ui.value("toolbar",std::vector<std::string>{"new","open","undo","save","validate","preview"})},
            {"groupUp",state.search.empty() && state.group > 0},
            {"groupDown",state.search.empty() && state.group >= 0 && state.group + 1 < layout.Count(layout.groups)},
            {"rowUp",state.sort < 0 && state.row > 0},
            {"rowDown",state.sort < 0 && state.row >= 0 && state.row + 1 < layout.Count(list)},
            {"staged",staged},{"dialog",dialog},{"sort",state.sort},{"descending",state.descending},
            {"explicit",ui.contains("inspector") && ui.at("inspector").at("commitMode") == "explicit"}
        };
        // Даже первая отклонённая правка остаётся в поле WPF. Разрешаем её сброс
        // без создания ревизии или публикации синтаксически неполного значения.
        if (!staged && view.at("explicit").get<bool>() && !feedback.is_null() &&
            feedback.contains("values") && !feedback.at("values").empty())
            view["staged"] = true;
        view["sources"] = Json::array();
        if (ui.contains("dataSources"))
            for (const auto& [id,source] : ui.at("dataSources").items())
                view["sources"].push_back({{"id",id},{"title",source.at("title")}});
        for (auto i : layout.visible)
        {
            const auto& item = root.at(Pointer(layout.groups) / static_cast<size_t>(i));
            auto label = Display(item,nav.at("title").get<std::string>());
            auto key = Display(item,nav.at("key").get<std::string>());
            if (label.empty()) label = "№ " + std::to_string(i + 1);
            view["navigation"].push_back({{"index",i},{"label",key.empty() || key == label ? label : key + "  ·  " + label}});
        }
        if (!group.empty())
        {
            for (const auto& spec : layout.tables)
            {
                auto path = group + Source(spec);
                if (base == group) excluded.push_back(path);
                view["tabs"].push_back(spec.at("title").get<std::string>() + "  ·  " + std::to_string(layout.Count(path)));
            }
            for (const auto& spec : ui.value("collections",Json::array()))
            {
                auto path = group + Source(spec);
                if (base == group) excluded.push_back(path);
                Json chips = Json::array();
                auto members = BoundField(preset,path).value("x-ui",Json::object()).value("members",Json::array());
                if (!members.empty())
                {
                    if (root.contains(Pointer(path)))
                        for (const auto& entry : MemberEntries(root.at(Pointer(path)),members,path)) chips.push_back(entry.at("label"));
                    view["collections"].push_back({{"title",spec.at("title")},{"path",path},{"chips",chips},
                        {"members",members},{"enabled",true},{"confirm",spec.value("confirmDelete",false)}});
                    continue;
                }
                for (int i = 0; i < layout.Count(path); ++i)
                {
                    const auto& obj = root.at(Pointer(path) / static_cast<size_t>(i));
                    chips.push_back(Display(obj,spec.value("display","")));
                }
                view["collections"].push_back({{"title",spec.at("title")},{"path",path},{"chips",chips},
                    {"add",AddLabel(ui,spec)},{"enabled",CanAdd(preset,root,path)},{"confirm",spec.value("confirmDelete",false)}});
            }
            for (int i = 0; i < layout.Count(list); ++i)
            {
                const auto& item = root.at(Pointer(list) / static_cast<size_t>(i));
                Json cells = Json::array();
                for (const auto& column : table.at("columns"))
                {
                    auto field = column.at("field").get<std::string>();
                    auto label = Display(item,field);
                    const auto& schema = BoundField(preset,list + "/" + std::to_string(i) + field);
                    auto meta = schema.value("x-ui",Json::object());
                    if (meta.contains("labels"))
                    {
                        if (!item.contains(Pointer(field))) label = schema.value("default",label);
                        label = meta.value("aliases",Json::object()).value(label,label);
                        label = meta.at("labels").value(label,label);
                    }
                    cells.push_back(label);
                }
                view["items"].push_back({{"index",i},{"cells",std::move(cells)}});
            }
            if (state.sort >= 0)
            {
                auto& items = view.at("items");
                auto field = table.at("columns").at(state.sort).at("field").get<std::string>();
                // Для перечислений сравниваем видимые подписи. Совпадающие подписи
                // сохраняют порядок исходных записей, включая устаревшие коды.
                const bool labeled = !items.empty() && BoundField(preset,list + "/0" + field)
                    .value("x-ui",Json::object()).contains("labels");
                std::stable_sort(items.begin(),items.end(),[&](const Json& a,const Json& b)
                {
                    const auto& data = root.at(Pointer(list));
                    auto key = [&](const Json& entry)
                    {
                        if (labeled) return entry.at("cells").at(state.sort);
                        const auto& item = data.at(entry.at("index").get<size_t>());
                        Pointer ptr(field);
                        return item.contains(ptr) ? Document::Parse(Render(item.at(ptr))).At() : Json(nullptr);
                    };
                    auto x = key(a), y = key(b);
                    return state.descending ? y < x : x < y;
                });
            }
        }
        view["fields"] = Inspector(rows,base,excluded,dialog);
        view["inspector"] = base.empty() ? "Документ" : base == group ? "Группа" : "Свойства записи";
        Json scopes = Json::array();
        for (const auto& scope : ui.value("preview",std::vector<std::string>{"document","navigationItem","tableRow"}))
            if (scope == "document" || (scope == "navigationItem" && !group.empty()) || (scope == "tableRow" && !selected.empty()))
                scopes.push_back(scope);
        // Пока нет строки, показываем доступную область, не забывая выбор пользователя.
        auto scope = state.scope;
        if (std::find(scopes.begin(),scopes.end(),Json(scope)) == scopes.end())
            scope = scopes.empty() ? "document" : scopes.front().get<std::string>();
        view["scopes"] = scopes;
        view["preferredScope"] = state.scope;
        view["scope"] = scope;
        if (preview && scope == "document")
        {
            if (preview->empty()) *preview = Render(root);
            view["preview"] = *preview;
        }
        else view["preview"] = Render(root.at(Pointer(scope == "tableRow" ? selected : scope == "navigationItem" ? group : "")));
        return view;
    }

    /// Операции представления не записываются в журнал изменений.
    void TableMove(const Preset& preset, const Json& root, TableSelection& state, const Json& command)
    {
        Layout layout(preset,root,state);
        layout.Normalize(state);
        auto action = command.at("action").get<std::string>();
        int index = command.value("index",-1);
        if (action != "sort" && action != "scope") state.chip.clear();
        if (action == "search")
        {
            state.search = command.at("text").get<std::string>();
            state.document = false;
        }
        else if (action == "group")
        {
            if (std::find(layout.visible.begin(),layout.visible.end(),index) == layout.visible.end()) Reject("Нет такой группы.");
            state.group = index;
            state.row = -1;
            state.document = false;
        }
        else if (action == "document")
        {
            state.row = -1;
            state.document = true;
        }
        else if (action == "tab")
        {
            layout.tables.at(index);
            state.tab = index;
            state.sort = state.row = -1;
            state.document = false;
        }
        else if (action == "row")
        {
            if (index < -1 || index >= layout.Count(layout.List(state))) Reject("Нет такой записи.");
            state.row = index;
            state.document = false;
        }
        else if (action == "sort")
        {
            layout.tables.at(state.tab).at("columns").at(index);
            const bool clear = state.sort == index && state.descending;
            state.descending = state.sort == index && !clear;
            state.sort = clear ? -1 : index;
        }
        else if (action == "chip")
        {
            const auto& spec = layout.ui.at("collections").at(command.at("collection").get<size_t>());
            auto path = layout.Group(state) + Source(spec);
            auto members = BoundField(preset,path).value("x-ui",Json::object()).value("members",Json::array());
            if (!members.empty())
            {
                state.chip = MemberEntries(root.at(Pointer(path)),members,path).at(index).at("path").get<std::string>();
                state.row = -1;
                state.document = false;
                return;
            }
            if (index < 0 || index >= layout.Count(path)) Reject("Нет такого элемента коллекции.");
            state.row = -1;
            state.document = false;
            state.chip = path + "/" + std::to_string(index);
        }
        else if (action == "issue") layout.Locate(state,command.at("path").get<std::string>());
        else if (action == "scope") state.scope = command.at("text").get<std::string>();
        else Reject("Неизвестная команда представления.");
    }

    /// Применяет структурную команду через проверенный набор действий FormRows.
    void TableChange(const Preset& preset, TableDraft& draft, const Json& command, bool adding)
    {
        auto& root = draft.data;
        auto& state = draft.selection;
        Layout layout(preset,root,state);
        layout.Normalize(state);
        auto kind = command.at("kind").get<std::string>();
        bool group = kind == "group";
        bool chip = kind == "collection";
        if (!group && !chip && kind != "row") Reject("Неизвестное действие таблицы.");
        const auto& spec = group ? layout.nav : chip ? layout.ui.at("collections").at(command.at("collection").get<size_t>())
                                                     : layout.tables.at(state.tab);
        auto path = group ? layout.groups : layout.Group(state) + Source(spec);
        auto apply = [&](const std::string& action,const std::string& target)
        {
            FormRows(preset,root,Json{{"action",action},{"path",target},{"values",Json::object()}});
        };
        state.document = false;
        state.chip.clear();
        auto members = BoundField(preset,path).value("x-ui",Json::object()).value("members",Json::array());
        if (chip && !members.empty())
        {
            auto index = command.at(adding ? "member" : "index").get<int>();
            state.chip = ChangeMember(root,path,members,index,adding);
            state.row = -1;
            if (adding) draft.dialog = {{"path",state.chip},{"title",members.at(index).at("title")},{"kind",kind}};
            EvaluateForm(preset,root,false);
            return;
        }
        if (adding)
        {
            if (!CanAdd(preset,root,path)) Reject("Добавление недоступно.");
            if (!root.contains(Pointer(path))) apply("enable",path);
            int index = layout.Count(path);
            apply("add",path);
            auto& items = root.at(Pointer(path));
            if (spec.contains("defaults"))
                for (const auto& [key,value] : spec.at("defaults").items()) items.at(index)[key] = value;
            if (group && spec.value("nextId",false))
            {
                auto key = spec.at("key").get<std::string>();
                std::set<std::string> used;
                for (int i = 0; i < index; ++i) used.insert(Display(items.at(i),key));
                int number = 1;
                while (used.contains(std::to_string(number))) ++number;
                items.at(index)[Pointer(key)] = std::to_string(number);
            }
            state.search.clear();
            if (group) state.group = index;
            state.row = group || chip ? -1 : index;
            draft.dialog = spec.contains("createDialog") ?
                layout.ui.at("dialogs").at(spec.at("createDialog").get<std::string>()) :
                Json{{"title",AddLabel(layout.ui,spec)}};
            draft.dialog["path"] = path + "/" + std::to_string(index);
            draft.dialog["kind"] = kind;
            if (chip) state.chip = draft.dialog.at("path").get<std::string>();
        }
        else
        {
            auto index = group ? state.group : chip ? command.at("index").get<int>() : state.row;
            if (index < 0 || index >= layout.Count(path)) Reject("Выберите удаляемую запись.");
            apply("remove",path + "/" + std::to_string(index));
            if (group)
            {
                state.row = -1;
                Layout after(preset,root,state);
                if (after.visible.empty()) state.search.clear();
                else
                {
                    auto iter = std::lower_bound(after.visible.begin(),after.visible.end(),index);
                    state.group = iter == after.visible.end() ? after.visible.back() : *iter;
                }
            }
            else if (!chip) state.row = (std::min)(index,layout.Count(path) - 1);
            if (layout.Count(path) == 0 && spec.value("omitEmpty",false)) apply("disable",path);
        }
        EvaluateForm(preset,root,false);
    }

    void TableQuick(const Preset& preset, TableDraft& draft, const Json& command)
    {
        auto& root = draft.data;
        auto& state = draft.selection;
        Layout layout(preset,root,state);
        const auto kind = command.at("kind").get<std::string>();
        const bool group = kind == "group";
        if (!group && kind != "row") Reject("Нужна группа или строка.");
        const auto action = command.at("action").get<std::string>();
        const bool copy = action == "duplicate";
        if (!copy && group && !state.search.empty()) Reject("Очистите поиск перед перемещением группы.");
        if (!copy && !group && state.sort >= 0) Reject("Снимите сортировку перед перемещением строки.");
        const auto path = group ? layout.groups : layout.List(state);
        if (copy && !CanAdd(preset,root,path)) Reject("Достигнут предел записей.");
        auto& items = root.at(Pointer(path));
        int& index = group ? state.group : state.row;
        index = QuickEdit(items,index,action);
        std::string id;
        if (copy)
        {
            if (group && layout.nav.value("nextId",false)) id = layout.nav.at("key").get<std::string>();
            AssignCopyKeys(preset,items,path,index,id);
            if (group) state.search.clear();
            else { state.sort = -1; state.descending = false; }
        }
        state.document = false;
        state.chip.clear();
        EvaluateForm(preset,root,false);
        if (copy)
        {
            // Вычисляемое поле могло вернуть прежний ключ после назначения нового.
            const auto& shape = BoundField(preset,path,true);
            const auto ui = shape.value("x-ui",Json::object());
            const auto unique = ui.value("uniqueBy",Json::object()).value("path","");
            const auto& list = root.at(Pointer(path));
            for (const auto& key : {id,unique})
            {
                if (key.empty() || !list.at(index).contains(Pointer(key))) continue;
                const Pointer ptr(key);
                const auto& value = list.at(index).at(ptr);
                for (const auto& item : list)
                    if (&item != &list.at(index) && item.contains(ptr) && item.at(ptr) == value)
                        Reject("Ключ копии повторяется. Создайте запись вручную.");
            }
        }
    }

    /// Неполные дочерние таблицы не мешают создать саму группу.
    void CheckDialog(const Preset& preset, TableDraft& draft)
    {
        // И создание, и правка в инспекторе используют реальный адрес листа.
        const auto& chip = draft.selection.chip;
        if (!chip.empty())
        {
            Layout layout(preset,draft.data,draft.selection);
            for (const auto& spec : layout.ui.at("collections"))
            {
                auto base = layout.Group(draft.selection) + Source(spec);
                if (!Under(chip,base)) continue;
                auto meta = BoundField(preset,base).value("x-ui",Json::object());
                if (!meta.contains("members")) continue;
                auto entries = MemberEntries(draft.data.at(Pointer(base)),meta.at("members"),base);
                for (const auto& selected : entries)
                {
                    if (selected.at("path").get<std::string>() != chip) continue;
                    for (const auto& other : entries)
                        if (selected.at("path") != other.at("path") && selected.at("member") == other.at("member") &&
                            selected.at("label") == other.at("label")) Reject("Такое значение уже есть в коллекции.");
                }
            }
        }
        if (draft.dialog.is_null() && chip.empty()) return;
        auto view = TableView(preset,draft.data,draft.selection,draft.dialog,nullptr,true);
        if (draft.dialog.is_null() || draft.dialog.at("kind") != "group")
        {
            auto base = draft.dialog.is_null() ? chip : draft.dialog.at("path").get<std::string>();
            for (const auto& issue : view.at("summary").at("issues"))
                if (Under(issue.at("path").get<std::string>(),base)) Reject(issue.at("message").get<std::string>());
        }
        for (const auto& field : view.at("fields"))
        {
            if (field.at("kind") == "array" || field.at("kind") == "object") continue;
            auto error = field.at("error").get<std::string>();
            if (!error.empty()) Reject(field.at("title").get<std::string>() + " — " + error);
        }
    }
}
