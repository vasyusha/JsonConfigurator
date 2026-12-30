#include "table.hpp"
#include "layout.hpp"
#include "bindings.hpp"
#include <optional>
#include "editor_api.hpp"
#include <unordered_set>
#include <stdexcept>
#include <utility>
#include <deque>
#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>

namespace JsonConfigurator::Core
{
    /// Принимает готовое дерево во владение.
    Document::Document(Value root) : root_(std::move(root)) {}

    /// Проверяет глубину и уникальность имён до построения дерева.
    Document Document::Parse(std::string_view text)
    {
        if (text.find('\0') != std::string_view::npos)
            throw std::invalid_argument("Недопустимый нулевой байт JSON.");
        std::vector<std::unordered_set<std::string>> keys;
        auto validate = [&](int depth, Value::parse_event_t event, Value& value)
        {
            using Event = Value::parse_event_t;
            if ((event == Event::object_start || event == Event::array_start) && depth >= 64)
                throw std::invalid_argument("Превышена глубина JSON (64).");
            if (event == Event::object_start) keys.emplace_back();
            if (event == Event::object_end) keys.pop_back();
            if (event == Event::key && !keys.back().insert(value.get<std::string>()).second)
                throw std::invalid_argument("Повторяющееся имя поля JSON.");
            return true;
        };
        return Document(Value::parse(text, validate));
    }

    /// Чтение по JSON Pointer без создания промежуточных узлов.
    const Document::Value& Document::At(std::string_view path) const
    {
        return root_.at(Value::json_pointer(std::string(path)));
    }

    /// Публикует патч только после выполнения последней операции.
    void Document::Apply(const Value& operations)
    {
        auto updated = root_.patch(operations);
        root_.swap(updated);
    }



}

namespace JsonConfigurator::Core
{
    using Value = Document::Value;

    /// После проверки синтаксиса сохраняем точные числовые лексемы, которые
    // double не воспроизведёт. Входной JSON не может содержать binary.
    void PreserveNumbers(Value& value, std::string_view text, size_t& pos)
    {
        if (value.is_structured())
        {
            for (auto& child : value) PreserveNumbers(child, text, pos);
            return;
        }
        if (!value.is_number()) return;
        while (pos < text.size())
        {
            char c = text[pos];
            if (c == '-' || (c >= '0' && c <= '9')) break;
            ++pos;
            if (c == '"')
            {
                while (pos < text.size())
                {
                    char ch = text[pos++];
                    if (ch == '"') break;
                    if (ch == '\\') ++pos;
                }
            }
        }
        size_t start = pos;
        while (pos < text.size() && std::string_view("-+.0123456789Ee").find(text[pos]) != std::string_view::npos)
            ++pos;
        auto token = text.substr(start, pos - start);
        if (token.empty()) throw std::logic_error("Ошибка чтения числа.");
        if (token != value.dump())
            value = Value::binary(std::vector<uint8_t>(token.begin(), token.end()));
    }

    /// Отделяет числовые лексемы от служебных данных редактора.
    Document ReadExact(const std::string& text)
    {
        Value root = Document::Parse(text).At();
        size_t pos = 0;
        PreserveNumbers(root, text, pos);
        return Document(std::move(root));
    }

    /// Запись вложенного значения с ограничением глубины.
    void Write(const Value& value, std::string& out, int depth)
    {
        if (depth > 64 || (depth == 64 && value.is_structured()))
            throw std::invalid_argument("Превышена глубина JSON (64).");
        if (value.is_binary())
        {
            const auto& bytes = value.get_binary();
            out.append(bytes.begin(), bytes.end());
        }
        else if (!value.is_structured()) out += value.dump();
        else
        {
            const bool object = value.is_object();
            out += object ? '{' : '[';
            for (auto it = value.begin(); it != value.end(); ++it)
            {
                if (it != value.begin()) out += ',';
                out += '\n';
                out.append(2 * (depth + 1), ' ');
                if (object) out += Value(it.key()).dump() + ": ";
                Write(*it, out, depth + 1);
            }
            if (!value.empty())
            {
                out += '\n';
                out.append(2 * depth, ' ');
            }
            out += object ? '}' : ']';
        }
    }

    /// Выводит документ либо выбранную ветвь.
    std::string Render(const Value& value)
    {
        std::string text;
        Write(value, text, 0);
        return text;
    }

    namespace
    {
        /// Общая для истории одного документа привязка. «Сохранить как» меняет её и для отмены.
        struct FileState
        {
            std::string path;      ///< Путь последней успешной записи или открытия.
            std::string original;  ///< Байты файла до декодирования, включая BOM.
            std::string baseline;  ///< Представление JSON для сравнения с редактором.
        };

        /// Полный снимок для одного шага отмены.
        struct Revision
        {
            /// Исходные данные, включая неизвестные поля.
            Document document;
            /// Новая привязка при создании и открытии, общая при редактировании.
            std::shared_ptr<FileState> file = std::make_shared<FileState>();
            /// Позиция и вкладка при возврате к этой ревизии.
            std::string selection;
            /// Выделенная строка внутри контейнера свободного редактора.
            int row = -1;
            /// Позиция внутри универсальной таблицы.
            TableSelection table;
        };
    }

    /// Независимый сеанс одного режима редактирования.
    struct Session
    {
        /// Одна версия пресета на весь сеанс, включая историю отмены.
        Preset preset;
        /// Сеанс универсальной формы изолирован от свободного редактора.
        bool form = false;
        /// Частное дерево незавершённого диалога или инспектора.
        std::optional<TableDraft> draft;
        /// Только активное представление, без копирования в историю.
        FormSnapshot projection;
        /// Локальные справочники редактора не входят в данные и историю документа.
        Json catalogs = Json::object();
        /// Серия ввода в одном текстовом поле занимает одну ревизию отмены.
        std::string typingGroup;
        /// Снимок файла между выбором пути и подтверждением режима.
        std::string pending;
        /// Последняя принятая ревизия.
        Revision current;
        std::string pendingBytes; ///< Исходный файл до выбора режима.
        std::string schemaPath;   ///< Схема формы, защищённая от перезаписи.
        std::string directory;    ///< Каталог поставляемых пресетов.
        std::string settings;     ///< Папка локальных параметров пользователя.
        std::string slot;         ///< Место редактора в главном окне.
        bool changed = false;     ///< Отличие принятой ревизии от сохранённой.
        /// Не более 30 предыдущих ревизий.
        std::deque<Revision> undo;
        /// Отменённые ревизии этого сеанса до следующей принятой правки.
        std::deque<Revision> redo;
    };

    namespace
    {
        // Команды синхронные. Финализатор моста может освободить соседний сеанс в другом потоке.
        std::recursive_mutex sessionsMutex;
        std::unordered_set<Session*> sessions;

        /// При замене формы её старый экземпляр жив до подтверждения пользователя.
        void CheckOwner(const Session& owner, const std::string& path, bool opening)
        {
            if (path.empty()) return;
            for (auto other : sessions)
            {
                if (other == &owner) continue;
                if (opening && (owner.slot.empty() || owner.slot == other->slot)) continue;
                if (SameFile(path, other->current.file->path))
                    throw std::invalid_argument("Файл открыт в другом режиме. Используйте другой путь.");
            }
        }

        /// Защищает также скрытые формы, файлы поставки и внешние схемы x-ui.
        void CheckDestination(const Session& owner, const std::string& path)
        {
            if (path.empty()) throw std::invalid_argument("Выберите путь сохранения.");
            CheckOwner(owner,path,false);
            const auto reject = [] { throw std::invalid_argument("Нельзя перезаписать пресет. Выберите другой файл."); };
            for (auto other : sessions)
                if (SameFile(path,other->schemaPath)) reject();
            const auto target = std::filesystem::path(std::u8string(path.begin(),path.end()));
            const auto parent = target.parent_path().u8string();
            if (SameFile(owner.directory,std::string(parent.begin(),parent.end()))) reject();
            std::error_code ec;
            if (std::filesystem::is_regular_file(target,ec))
            {
                const auto existing = Json::parse(ReadFileText(path),nullptr,false);
                if (existing.is_object() && existing.contains("x-ui") &&
                    (existing.contains("properties") || existing.contains("$schema"))) reject();
            }
        }
    }

    /// Создаёт независимый пустой сеанс.
    void* CreateSession()
    {
        std::lock_guard lock(sessionsMutex);
        auto session = std::make_unique<Session>();
        sessions.insert(session.get());
        return session.release();
    }
    /// Освобождает состояние при Dispose или финализации моста.
    void DestroySession(void* session) noexcept
    {
        std::lock_guard lock(sessionsMutex);
        sessions.erase(static_cast<Session*>(session));
        delete static_cast<Session*>(session);
    }

    /// Передаёт именно те байты, которые пользователь подтвердил после распознавания.
    void OpenFreeFrom(void* target, void* source, const std::string& path)
    {
        std::lock_guard lock(sessionsMutex);
        CheckOwner(*static_cast<Session*>(target),path,true);
        static_cast<Session*>(target)->pendingBytes = std::move(static_cast<Session*>(source)->pendingBytes);
        static_cast<Session*>(target)->pending = std::move(static_cast<Session*>(source)->pending);
        Execute(target, "loadFree", path);
    }

    /// Не перечитывает файл после выбора пресета и не создаёт лишний шаг отмены.
    void OpenFormFrom(void* target, void* source, const std::string& path)
    {
        std::lock_guard lock(sessionsMutex);
        auto& form = *static_cast<Session*>(target);
        CheckOwner(form,path,true);
        auto& pending = static_cast<Session*>(source)->pending;
        if (!form.form || !form.undo.empty() || pending.empty()) throw std::invalid_argument("Нужен новый сеанс формы.");
        auto normalized = Document::Parse(pending).At();
        ValidatePreset(form.preset,normalized);
        EvaluateForm(form.preset,normalized,true);
        auto document = ReadExact(pending);
        auto root = document.At();
        auto projection = ProjectForm(form.preset,root);
        form.current.document = std::move(document);
        form.current.file->path = path;
        form.current.file->original = std::move(static_cast<Session*>(source)->pendingBytes);
        form.changed = false;
        form.projection = std::move(projection);
        form.current.file->baseline = form.projection.preview;
        pending.clear();
    }

    /// Каталог поставки необязателен. Недоступные записи не блокируют свободный режим.
    static Json Installed(const std::string& directory)
    {
        namespace fs = std::filesystem;
        Json files = Json::array();
        std::error_code ec;
        for (fs::directory_iterator it(fs::path(std::u8string(directory.begin(),directory.end())),ec), end;
             !ec && it != end; it.increment(ec))
        {
            std::error_code readError;
            if (!it->is_regular_file(readError)) continue;
            auto ext = it->path().extension().wstring();
            if (_wcsicmp(ext.c_str(),L".json") != 0) continue;
            auto bytes = it->path().u8string();
            files.push_back(std::string(bytes.begin(),bytes.end()));
        }
        std::sort(files.begin(),files.end(),[](const Json& left, const Json& right)
        {
            const auto& a = left.get_ref<const std::string&>();
            const auto& b = right.get_ref<const std::string&>();
            return a.size() == b.size() ? a < b : a.size() < b.size();
        });
        return files;
    }

    /// Отбирает все подходящие схемы. Ошибка одного файла не отключает остальные.
    static Json Choices(const Session& session, const Json& files)
    {
        auto data = Document::Parse(session.pending).At();
        Json list = Json::array();
        std::unordered_set<std::string> seen;
        for (const auto& file : files)
        {
            try
            {
                auto p = LoadForm(file.get<std::string>());
                // После обновления в каталоге может остаться идентичная копия под старым именем.
                auto signature = p.schema.dump();
                if (seen.contains(signature)) continue;
                ValidatePreset(p,data);
                EvaluateForm(p,data,true);
                Json blank = NewForm(p);
                FormRows(p,blank,nullptr);
                FormRows(p,data,nullptr);
                seen.emplace(std::move(signature));
                list.push_back({{"kind","form"},{"file",file},{"title",p.schema.at("title").get<std::string>()
                    + " · " + p.schema.at("x-ui").at("id").get<std::string>()}});
            }
            catch (const std::exception&) { continue; }
        }
        std::map<std::string,size_t> counts;
        for (const auto& entry : list) ++counts[entry.at("title").get<std::string>()];
        for (auto& entry : list)
            if (entry.contains("file") && counts.at(entry.at("title").get<std::string>()) > 1)
                entry.at("title").get_ref<std::string&>() += " · " + entry.at("file").get<std::string>();
        list.push_back({{"kind","free"} ,{"title","Свободный JSON"}});
        return list;
    }

    /// Привязывает указатель к фактическому элементу выбранной коллекции.
    static std::string ResolveBinding(const Session& session, const Json& request)
    {
        using Pointer = Json::json_pointer;
        const auto& root = session.current.document.At();
        const auto& ui = session.preset.schema.at("x-ui");
        auto scope = request.at("scope").get<std::string>();
        Pointer base;
        if (scope == "navigationItem" || scope == "tableRow")
        {
            base = Pointer(ui.at("navigation").at("source").at("path").get<std::string>()) /
                   request.at("group").get<size_t>();
            root.at(base);
            if (scope == "tableRow")
            {
                const auto& tables = ui.at("tables");
                auto it = std::find_if(tables.begin(),tables.end(),[&](const Json& t){ return t.at("id") == request.at("table"); });
                if (it == tables.end()) throw std::invalid_argument("Таблица не найдена.");
                base = Pointer(base.to_string() + it->at("source").at("path").get<std::string>()) /
                       request.at("row").get<size_t>();
            }
        }
        else if (scope == "current" || scope == "parent")
        {
            base = Pointer(request.at("current").get<std::string>());
            root.at(base);
            if (scope == "parent")
            {
                if (base.empty()) throw std::invalid_argument("У корня нет родителя.");
                base.pop_back();
            }
        }
        else if (scope != "root") throw std::invalid_argument("Неизвестный контекст.");
        root.at(base);
        Pointer suffix(request.value("path",""));
        Pointer result(base.to_string() + suffix.to_string());
        return Json{{"pointer",result.to_string()},{"present",root.contains(result)}}.dump();
    }

    /// Обрабатывает запросы интерфейса. Редактирование всегда идёт на копии.
    std::string Execute(void* handle, const std::string& requested, const std::string& argument)
    {
        std::lock_guard lock(sessionsMutex);
        // Подтверждённая замена снимает черновик только после успешной проверки новой ревизии.
        const bool replace = requested == "formReplace" || requested == "formReset";
        const std::string command = !replace ? requested : requested == "formReplace" ? "formOpen" : "formNew";
        auto& session = *static_cast<Session*>(handle);
        auto& current = session.current;
        auto& back = session.undo;
        auto& file = *current.file;
        if (command == "workspace")
        {
            auto info = Json::parse(argument);
            session.settings = info.value("settings","");
            session.slot = info.at("slot").get<std::string>();
            session.directory = info.at("directory").get<std::string>();
            return {};
        }
        if (command == "layoutLoad" || command == "layoutSave" || command == "layoutReset")
        {
            auto layout = EditorLayout(session.settings,session.form ? &session.preset : nullptr,command,argument);
            if (session.form && command != "layoutSave")
            {
                current.table.scope = layout.at("scope").get<std::string>();
                if (session.draft) session.draft->selection.scope = current.table.scope;
            }
            return layout.dump();
        }
        const bool dirty = session.draft || session.changed || argument == "pending";
        if (command == "canRedo")
            return !session.draft && argument != "pending" && !session.redo.empty() ? "1" : "";
        if (command == "modified") return dirty ? "1" : "";
        if (command == "caption")
        {
            const auto separator = file.path.find_last_of("/\\");
            auto name = file.path.empty() ? "Новый документ" : file.path.substr(separator == std::string::npos ? 0 : separator + 1);
            return (dirty ? "* " : "") + name;
        }
        if (command == "saveTarget")
        {
            if (argument == "pending" || session.draft)
                throw std::invalid_argument("Сначала примените, исправьте или отмените ввод в инспекторе.");
            return file.path;
        }
        if (command == "formPreset" && !session.form && back.empty())
        {
            auto preset = LoadForm(argument);
            auto root = NewForm(preset);
            auto view = FormRows(preset, root, nullptr).dump();
            current.document = Document(std::move(root));
            session.schemaPath = argument;
            current.file = std::make_shared<FileState>();
            session.changed = false;
            current.file->baseline = Render(current.document.At());
            session.preset = std::move(preset);
            session.form = true;
            return view;
        }
        if (session.form)
        {
            if (command == "formLayout") return IsTable(session.preset) ? "tableInspector" : "form";
            if (IsTable(session.preset))
            {
                auto& draft = session.draft;
                auto& projection = session.projection;
                auto prepared = [&]() -> const Json*
                {
                    if (projection.rows.is_null())
                        projection = ProjectForm(session.preset,draft ? draft->data : current.document.At());
                    return &projection.rows;
                };
                auto& preset = session.preset;
                if (command == "sourceLoad" || command == "sourceFind")
                {
                    auto request = Document::Parse(argument).At();
                    auto id = request.at("id").get<std::string>();
                    const auto& spec = preset.schema.at("x-ui").at("dataSources").at(id);
                    if (command == "sourceFind")
                        return session.catalogs.contains(id) ? FindSource(spec,session.catalogs.at(id),request.value("query","")).dump() : "[]";
                    auto rows = ReadSource(spec,request.at("path").get<std::string>());
                    session.catalogs[id] = std::move(rows);
                    return std::to_string(session.catalogs.at(id).size());
                }
                if (command == "sourceApply")
                {
                    auto request = Document::Parse(argument).At();
                    auto candidate = draft ? *draft : TableDraft{current.document.At(),current.table,{}};
                    auto shown = TableView(preset,candidate.data,candidate.selection,candidate.dialog,nullptr,true,prepared());
                    bool found = false;
                    for (const auto& field : shown.at("fields"))
                        if (field.contains("source") && field.at("path") == request.at("path")) found = true;
                    if (!found) throw std::invalid_argument("Поле справочника недоступно.");
                    MapSource(preset,session.catalogs,candidate.data,request);
                    EvaluateForm(preset,candidate.data,false);
                    bool liveSource = !draft && !shown.at("explicit").get<bool>();
                    draft = std::move(candidate);
                    projection = {};
                    if (!liveSource) return "";
                    try { return Execute(handle,"tableApply",""); }
                    catch (...) { draft.reset(); throw; }
                }
                if (command == "tableView" || command == "tableMove" || command == "tableFeedback" ||
                    command == "tableBegin" || command == "tableCancel")
                {
                    if (command == "tableCancel" && draft) { draft.reset(); projection = {}; }
                    if (command == "tableMove" || command == "tableBegin")
                    {
                        if (draft) throw std::invalid_argument("Примените или отмените правку.");
                        session.typingGroup.clear();
                    }
                    auto selection = draft ? draft->selection : current.table;
                    if (command == "tableMove")
                        TableMove(preset,current.document.At(),selection,Document::Parse(argument).At());
                    if (command == "tableBegin")
                    {
                        TableDraft nextDraft{current.document.At(),selection,{}};
                        TableChange(preset,nextDraft,Document::Parse(argument).At(),true);
                        auto nextView = ProjectForm(preset,nextDraft.data);
                        auto result = TableView(preset,nextDraft.data,nextDraft.selection,nextDraft.dialog,nullptr,true,&nextView.rows,&nextView.preview).dump();
                        projection = std::move(nextView);
                        draft = std::move(nextDraft);
                        return result;
                    }
                    Json feedback = command == "tableFeedback" ? Document::Parse(argument).At() : Json(nullptr);
                    auto result = TableView(preset,draft ? draft->data : current.document.At(),selection,
                        draft ? draft->dialog : Json(nullptr),feedback,draft.has_value(),feedback.is_null() ? prepared() : nullptr,feedback.is_null() ? &projection.preview : nullptr).dump();
                    if (draft) draft->selection = selection;
                    else current.table = selection;
                    return result;
                }
                if (command == "tableApply" && !draft) throw std::invalid_argument("Нет черновика.");
                if (draft && !replace && command != "tableApply" && command != "formInput" && command != "formEdit" &&
                    command != "formEndInput" && command != "read" && command != "path" && command != "canUndo" &&
                    command != "view") throw std::invalid_argument("Примените или отмените правку.");
                const auto& ui = preset.schema.at("x-ui");
                if ((command == "formInput" || command == "formEdit") &&
                    (draft || (ui.contains("inspector") && ui.at("inspector").at("commitMode") == "explicit")))
                {
                    auto candidate = draft ? *draft : TableDraft{current.document.At(),current.table,{}};
                    auto request = Document::Parse(argument);
                    if (command == "formInput" && !request.At().value("action","").empty())
                        throw std::invalid_argument("Ожидается ввод поля.");
                    if (!candidate.dialog.is_null())
                    {
                        auto shown = TableView(preset,candidate.data,candidate.selection,candidate.dialog,nullptr,true,prepared());
                        auto allowed = [&](const std::string& path, const std::string& action)
                        {
                            for (const auto& field : shown.at("fields"))
                            {
                                if (field.at("path").get<std::string>() != path) continue;
                                if (action.empty() || action == field.at("action").get<std::string>() ||
                                    (action == "add" && field.at("kind") == "array") ||
                                    (action == "convert" && field.contains("convert"))) return;
                            }
                            throw std::invalid_argument("Поле недоступно в диалоге.");
                        };
                        for (const auto& pair : request.At().at("values").items()) allowed(pair.key(),"");
                        auto action = request.At().value("action","");
                        if (!action.empty()) allowed(request.At().at("path").get<std::string>(),action);
                    }
                    FormRows(preset,candidate.data,request.At(),false,projection.rows.is_null() ? nullptr : &projection);
                    EvaluateForm(preset,candidate.data,false);
                    auto nextView = ProjectForm(preset,candidate.data);
                    if (command == "formInput" && request.At().value("tableView",false))
                    {
                        auto result = TableView(preset,candidate.data,candidate.selection,candidate.dialog,nullptr,true,&nextView.rows,&nextView.preview).dump();
                        projection = std::move(nextView);
                        draft = std::move(candidate);
                        return result;
                    }
                    auto text = Render(candidate.data);
                    projection = std::move(nextView);
                    draft = std::move(candidate);
                    if (command == "formInput") return Json{{"rows",projection.rows},{"preview",text}}.dump();
                    return text;
                }
            }
            if (command == "formResolve") return ResolveBinding(session, Document::Parse(argument).At());
            if (command == "formFeedback")
            {
                auto copy = current.document.At();
                return FormRows(session.preset, copy, Document::Parse(argument).At(), true).dump();
            }
            if (command == "formEndInput")
            {
                session.typingGroup.clear();
                return {};
            }
            if (command == "view")
            {
                auto root = current.document.At();
                return FormRows(session.preset, root, nullptr).dump();
            }
            if (command == "save" || command == "validate")
            {
                session.typingGroup.clear();
                auto normalized = Document::Parse(Render(current.document.At())).At();
                ValidatePreset(session.preset, normalized);
                EvaluateForm(session.preset, normalized, true);
                if (command == "validate") return {};
            }
            else if (command != "read" && command != "path" && command != "undo" && command != "redo" && command != "canUndo"
                && command != "formNew" && command != "formOpen" && command != "formEdit" && command != "formInput"
                && !(IsTable(session.preset) && (command == "tableApply" || command == "tableRemove" || command == "tableQuick")))
                throw std::invalid_argument("Команда недоступна для формы.");
        }
        if (command == "matches") return Choices(session,Installed(argument)).dump();
        if (command == "probe")
        {
            std::string bytes;
            auto text = ReadFileText(argument,&bytes);
            Document::Parse(text);
            session.pendingBytes = std::move(bytes);
            session.pending = std::move(text);
            return {};
        }
        if (command == "cancel") { session.pendingBytes.clear(); session.pending.clear(); return {}; }
        if (command == "view") return EditorView(current.document.At()).dump();
        if (command == "save")
        {
            const auto& target = argument.empty() ? file.path : argument;
            CheckDestination(session,target);
            const auto text = Render(current.document.At());
            FileState saved{target,text,text};
            SaveFileText(target,text,SameFile(target,file.path) ? &file.original : nullptr);
            file = std::move(saved);
            session.changed = false;
            return {};
        }
        if (command == "read") return Render(current.document.At(argument));
        if (command == "path") return file.path;
        if (command == "select") { current.selection = argument; return {}; }
        if (command == "canUndo") return back.empty() ? "" : "1";
        if (command == "selectedRow") return std::to_string(current.row);
        if (command == "selectRow") { current.row = std::stoi(argument); return {}; }
        if (command == "undo" || command == "redo")
        {
            const bool redo = command == "redo";
            auto& from = redo ? session.redo : back;
            auto& to = redo ? back : session.redo;
            if (from.empty()) throw std::logic_error(redo ? "Нет действий для повтора." : "Нет изменений для отмены.");
            CheckOwner(session,from.back().file->path,true);
            const bool changed = Render(from.back().document.At()) != from.back().file->baseline;
            to.push_back(std::move(current));
            current = std::move(from.back());
            from.pop_back();
            session.typingGroup.clear();
            session.projection = {};
            session.changed = changed;
            return current.selection;
        }

        std::string group;
        bool tableSnapshot = false;
        FormSnapshot nextView;
        Revision next;
        if (session.form)
        {
            next.table.scope = current.table.scope;
            if (command == "tableApply" || command == "tableRemove" || command == "tableQuick")
            {
                TableDraft candidate{current.document.At(),current.table,{}};
                if (command == "tableQuick")
                    TableQuick(session.preset,candidate,Document::Parse(argument).At());
                else if (command == "tableRemove")
                    TableChange(session.preset,candidate,Document::Parse(argument).At(),false);
                else
                {
                    candidate = *session.draft;
                    CheckDialog(session.preset,candidate);
                }
                next.document = Document(std::move(candidate.data));
                next.table = std::move(candidate.selection);
                next.file = current.file;
            }
            else if (command == "formOpen")
            {
                CheckOwner(session,argument,true);
                auto text = ReadFileText(argument,&next.file->original);
                auto normalized = Document::Parse(text).At();
                ValidatePreset(session.preset, normalized);
                EvaluateForm(session.preset, normalized, true);
                next.document = ReadExact(text);
                next.file->path = argument;
            }
            else if (command == "formNew") next.document = Document(NewForm(session.preset));
            else
            {
                next.table = current.table;
                auto root = current.document.At();
                auto request = Document::Parse(argument);
                const auto& edit = request.At();
                if (command == "formInput")
                {
                    if (!edit.value("action", "").empty()) throw std::invalid_argument("Ожидается ввод поля.");
                    tableSnapshot = IsTable(session.preset) && edit.value("tableView",false);
                    const auto& values = edit.at("values");
                    if (edit.value("typing", false) && values.is_object() && values.size() == 1)
                        group = ":" + values.begin().key();
                }
                FormRows(session.preset, root, edit);
                EvaluateForm(session.preset, root, false);
                next.document = Document(std::move(root));
                next.file = current.file;
            }
            if (command != "tableApply" || session.projection.rows.is_null())
                nextView = ProjectForm(session.preset,next.document.At());
        }
        else if (command == "quick")
        {
            auto root = current.document.At();
            const auto request = Document::Parse(argument);
            const auto& edit = request.At();
            auto& items = root.at(Json::json_pointer(edit.at("parent").get<std::string>()));
            next.row = QuickEdit(items,current.row,edit.at("action").get<std::string>());
            next.selection = current.selection;
            next.document = Document(std::move(root));
            next.file = current.file;
        }
        else if (command == "edit")
        {
            auto root = current.document.At();
            Edit(root, Document::Parse(argument).At());
            next.document = Document(std::move(root));
            next.file = current.file;
        }
        else if (command == "newFree")
        {
            next.document = Document(argument == "array" ? Json::array() : Json::object());
        }
        else if (command == "loadFree")
        {
            CheckOwner(session,argument,true);
            next.document = ReadExact(session.pending);
            next.file->original = session.pendingBytes;
            next.file->path = argument;
        }
        else if (command == "patch")
        {
            next = current;
            auto operations = ReadExact(argument);
            next.document.Apply(operations.At());
        }
        else if (command == "open" || command == "init")
        {
            next.document = ReadExact(argument);
        }
        else throw std::invalid_argument("Неизвестная команда документа.");

        // Сначала проверяем весь результат, затем публикуем одну ревизию.
        auto text = nextView.preview.empty() ? Render(next.document.At()) : nextView.preview;
        const bool live = command == "formInput";
        std::string snapshot;
        if (tableSnapshot)
            snapshot = TableView(session.preset,next.document.At(),next.table,nullptr,nullptr,false,&nextView.rows).dump();
        else if (live) snapshot = Json{{"rows",std::move(nextView.rows)},{"preview",text}}.dump();
        if (command == "init") { back.clear(); session.redo.clear(); }
        else if ((!live && command != "tableApply" && command != "formEdit" && command != "patch" && command != "edit") || text != Render(current.document.At()))
        {
            if (group.empty() || group != session.typingGroup)
            {
                back.push_back(std::move(current));
                if (back.size() > 30) back.pop_front();
            }
            session.redo.clear();
            session.typingGroup = std::move(group);
        }
        if (replace || command == "tableApply") session.draft.reset();
        if (!nextView.rows.is_null()) session.projection = std::move(nextView);
        else if (command != "tableApply") session.projection = {};
        if (command == "loadFree") { session.pending.clear(); session.pendingBytes.clear(); }
        if (command == "init" || command == "formNew" || command == "formOpen" ||
            command == "loadFree" || command == "newFree") next.file->baseline = text;
        session.changed = text != next.file->baseline;
        current = std::move(next);
        if (live) return snapshot;
        return text;
    }
}
