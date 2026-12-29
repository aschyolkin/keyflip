#include <atspi/atspi.h>

#include "access.h"
#include <QFileInfo>

#include <algorithm>
#include <limits>
#include <utility>

namespace {

struct Unref {
    void operator()(void *p) const { g_object_unref(p); }
};

template<typename T>
using Object = std::unique_ptr<T, Unref>;
using Node = Object<AtspiAccessible>;

Node retain(AtspiAccessible *node)
{
    return Node(node ? static_cast<AtspiAccessible *>(g_object_ref(node)) : nullptr);
}

bool has(AtspiStateSet *states, AtspiStateType state)
{
    return states && atspi_state_set_contains(states, state);
}

void refresh(AtspiAccessible *node)
{
#if defined(ATSPI_MINOR_VERSION) && ATSPI_MINOR_VERSION >= 52
    atspi_accessible_clear_cache_single(node);
#else
    atspi_accessible_clear_cache(node);
#endif
}

// Some applications leave a focused descendant in each inactive window.
bool active(AtspiAccessible *window)
{
    refresh(window);
    Object<AtspiStateSet> states(atspi_accessible_get_state_set(window));
    return has(states.get(), ATSPI_STATE_ACTIVE) && !has(states.get(), ATSPI_STATE_DEFUNCT);
}

Node windowOf(AtspiAccessible *node)
{
    Node current = retain(node);
    for (int i = 0; current && i < 64; ++i) {
        Node parent(atspi_accessible_get_parent(current.get(), nullptr));
        if (parent && atspi_accessible_get_role(parent.get(), nullptr) == ATSPI_ROLE_APPLICATION)
            return current;
        current = std::move(parent);
    }
    return {};
}

// Bound the cold search. Normally a focus event supplies the node directly.
struct Search {
    const gint64 deadline = g_get_monotonic_time() + 300 * G_TIME_SPAN_MILLISECOND;
    int remaining = 2048;
    int konsolePid = 0;

    Node find(AtspiAccessible *node, int depth = 0)
    {
        if (!node || depth > 64)
            return {};
        if (depth == 1 && konsolePid > 0
            && atspi_accessible_get_process_id(node, nullptr) != static_cast<guint>(konsolePid))
            return {};
        if (depth == 2 && !active(node))
            return {};
        if (depth >= 2) {
            Object<AtspiStateSet> states(atspi_accessible_get_state_set(node));
            if (has(states.get(), ATSPI_STATE_FOCUSED)) {
                // Qt also marks the terminal's enclosing splitters as focused.
                const auto role = atspi_accessible_get_role(node, nullptr);
                if (!konsolePid || role == ATSPI_ROLE_TERMINAL || role == ATSPI_ROLE_PASSWORD_TEXT)
                    return retain(node);
            }
        }
        const int children = atspi_accessible_get_child_count(node, nullptr);
        for (int i = 0; i < children && remaining > 0 && g_get_monotonic_time() < deadline; ++i) {
            --remaining;
            Node child(atspi_accessible_get_child_at_index(node, i, nullptr));
            if (auto match = find(child.get(), depth + 1))
                return match;
        }
        return {};
    }
};

Access::Status statusOf(AtspiAccessible *node, bool requireFocus = true)
{
    using Status = Access::Status;
    if (!node)
        return Status::Unavailable;
    refresh(node);
    Object<AtspiStateSet> states(atspi_accessible_get_state_set(node));
    if ((requireFocus && !has(states.get(), ATSPI_STATE_FOCUSED)) || has(states.get(), ATSPI_STATE_DEFUNCT))
        return Status::Unavailable;
    const auto role = atspi_accessible_get_role(node, nullptr);
    if (role == ATSPI_ROLE_INVALID || role == ATSPI_ROLE_UNKNOWN)
        return Status::Unavailable;
    if (role == ATSPI_ROLE_PASSWORD_TEXT)
        return Status::Protected;
    if (role == ATSPI_ROLE_TERMINAL)
        return Status::Terminal;
    if (!has(states.get(), ATSPI_STATE_EDITABLE) || has(states.get(), ATSPI_STATE_READ_ONLY))
        return Status::ReadOnly;
    std::unique_ptr<GHashTable, decltype(&g_hash_table_unref)> attributes(
        atspi_accessible_get_attributes(node, nullptr), g_hash_table_unref);
    if (attributes) {
        for (const auto *key : {"text-input-type", "input-type", "type"}) {
            const auto *value = static_cast<const char *>(g_hash_table_lookup(attributes.get(), key));
            if (value && g_ascii_strcasecmp(value, "password") == 0)
                return Status::Protected;
        }
    }
    return Status::Editable;
}

int query(AtspiText *text, gint (*function)(AtspiText *, GError **))
{
    GError *error = nullptr;
    const int value = function(text, &error);
    if (!error)
        return value;
    g_error_free(error);
    return -1;
}

struct Range {
    int start = -1;
    int end = -1;
    bool operator==(const Range &) const = default;
};

Range selection(AtspiText *text)
{
    if (query(text, atspi_text_get_n_selections) != 1)
        return {};
    auto *range = atspi_text_get_selection(text, 0, nullptr);
    if (!range)
        return {};
    Range result{range->start_offset, range->end_offset};
    g_boxed_free(ATSPI_TYPE_RANGE, range);
    if (result.start > result.end)
        std::swap(result.start, result.end);
    return result;
}

bool selectRange(AtspiText *text, Range range)
{
    const int count = query(text, atspi_text_get_n_selections);
    if (count == 0)
        atspi_text_add_selection(text, range.start, range.end, nullptr);
    else if (count == 1)
        atspi_text_set_selection(text, 0, range.start, range.end, nullptr);
    else
        return false;
    return selection(text) == range;
}

constexpr auto focusEvent = "object:state-changed:focused";
constexpr auto textEvent = "object:text-changed";

} // namespace

struct Access::Impl {
    int init = atspi_init();
    Object<AtspiEventListener> listener;
    Object<AtspiEventListener> mutation;
    Node watched;
    Node hint, target, window;
    Object<AtspiText> text;
    Object<AtspiEditableText> editor;
    Status status = Status::Unavailable;
    Range range;
    QString original;
    bool isSelection = false;
    bool lost = false;
    bool qt = false;
    bool singleLine = false;
    quint64 generation = 0;
    std::function<void()> focusChanged;

    // Qt exposes UTF-16 offsets. Other bridges use Unicode code points.
    int units(const QString &value) const
    {
        const auto pairs = qt ? 0 : std::count_if(value.cbegin(), value.cend(),
                                                  [](QChar c) { return c.isHighSurrogate(); });
        return static_cast<int>(value.size() - pairs);
    }

    QString read(Range span) const
    {
        if (span.start < 0 || span.end <= span.start)
            return {};
        std::unique_ptr<gchar, decltype(&g_free)> utf8(
            atspi_text_get_text(text.get(), span.start, span.end, nullptr), g_free);
        if (!utf8)
            return {};
        const auto value = QString::fromUtf8(utf8.get());
        return units(value) == span.end - span.start ? value : QString{};
    }

    static void onFocus(AtspiEvent *event, void *data)
    {
        auto &self = *static_cast<Impl *>(data);
        if (!event->detail1 || event->source != self.hint.get()) {
            ++self.generation;
            self.focusChanged();
        }
        if (event->detail1)
            self.hint = retain(event->source);
        else if (self.hint.get() == event->source)
            self.hint.reset();
        if (self.target && (event->detail1 ? event->source != self.target.get()
                                           : event->source == self.target.get()))
            self.lost = true;
        g_boxed_free(ATSPI_TYPE_EVENT, event);
    }

    static void changed(AtspiEvent *event, void *data)
    {
        auto &self = *static_cast<Impl *>(data);
        if (event->source == self.watched.get())
            ++self.generation;
        g_boxed_free(ATSPI_TYPE_EVENT, event);
    }
};

Access::Access(std::function<void()> focusChanged) : d(std::make_unique<Impl>())
{
    d->focusChanged = std::move(focusChanged);
    if (d->init != 0 && d->init != 1)
        return;
    if (d->init == 0)
        atspi_set_timeout(300, 500);
    d->listener.reset(atspi_event_listener_new(Impl::onFocus, d.get(), nullptr));
    if (d->listener && !atspi_event_listener_register(d->listener.get(), focusEvent, nullptr))
        d->listener.reset();
}

Access::~Access()
{
    watchEdit(false);
    if (d->listener)
        atspi_event_listener_deregister(d->listener.get(), focusEvent, nullptr);
    const bool owner = d->init == 0;
    d.reset();
    if (owner)
        atspi_exit();
}

Access::Status Access::focus(bool search, int konsolePid)
{
    d->original.clear();
    d->isSelection = false;
    d->text.reset();
    d->editor.reset();
    d->window.reset();
    d->target.reset();
    d->lost = false;
    d->status = Status::Unavailable;
    if (d->init != 0 && d->init != 1)
        return d->status;

    auto pin = [&](Node candidate) {
        d->target = std::move(candidate);
        d->lost = false;
        const Status status = statusOf(d->target.get());
        if (status == Status::Unavailable)
            return false;
        d->window = windowOf(d->target.get());
        if (!d->window || !active(d->window.get()) || d->lost)
            return false;
        d->status = status;
        return true;
    };
    if (konsolePid > 0 || !pin(retain(d->hint.get()))) {
        if (!search)
            return Status::Unavailable;
        Node desktop(atspi_get_desktop(0));
        Search scan;
        scan.konsolePid = konsolePid;
        if (!pin(scan.find(desktop.get())))
            return Status::Unavailable;
        d->hint = retain(d->target.get());
    }
    if (d->status == Status::Editable) {
        d->text.reset(atspi_accessible_get_text_iface(d->target.get()));
        d->editor.reset(atspi_accessible_get_editable_text_iface(d->target.get()));
        Node app(atspi_accessible_get_application(d->target.get(), nullptr));
        std::unique_ptr<gchar, decltype(&g_free)> toolkit(
            app ? atspi_accessible_get_toolkit_name(app.get(), nullptr) : nullptr, g_free);
        d->qt = toolkit && g_ascii_strcasecmp(toolkit.get(), "Qt") == 0;
        if (!toolkit || !*toolkit)
            d->editor.reset();
        Object<AtspiStateSet> states(atspi_accessible_get_state_set(d->target.get()));
        d->singleLine = !has(states.get(), ATSPI_STATE_MULTI_LINE);
    }
    return d->status;
}

bool Access::stillFocused()
{
    return !d->lost && d->status != Status::Unavailable && active(d->window.get())
        && statusOf(d->target.get()) == d->status && !d->lost;
}

QString Access::repeatKey() const
{
    if (!d->target || d->lost || d->range.end < 0)
        return {};
    return QStringLiteral("atspi:%1:%2:%3")
        .arg(quintptr(d->target.get())).arg(d->generation).arg(d->range.end);
}

void Access::watchEdit(bool enable)
{
    if (d->mutation) {
        atspi_event_listener_deregister(d->mutation.get(), textEvent, nullptr);
        d->mutation.reset();
        d->watched.reset();
    }
    if (!enable || !d->target || d->lost)
        return;
    Node app(atspi_accessible_get_application(d->target.get(), nullptr));
    if (!app)
        return;
    d->mutation.reset(atspi_event_listener_new(Impl::changed, d.get(), nullptr));
    if (d->mutation && atspi_event_listener_register_with_app(d->mutation.get(), textEvent,
                                                              nullptr, app.get(), nullptr))
        d->watched = retain(d->target.get());
    else
        d->mutation.reset();
}

bool Access::available() const
{
    return d->listener != nullptr;
}

QString Access::program() const
{
    auto *source = d->hint.get();
    if (!source)
        return {};
    const auto pid = atspi_accessible_get_process_id(source, nullptr);
    if (!pid)
        return {};
    return QFileInfo(QFileInfo(QStringLiteral("/proc/%1/exe").arg(pid)).symLinkTarget()).fileName();
}

QString Access::resultKey(const QString &replacement) const
{
    if (!d->target || d->lost || !d->isSelection || d->range.start < 0)
        return {};
    return QStringLiteral("atspi:%1:%2:%3")
        .arg(quintptr(d->target.get())).arg(d->generation).arg(d->range.start + d->units(replacement));
}

bool Access::canReplace() const
{
    if (d->lost || d->status != Status::Editable || !d->text || !d->editor)
        return false;
    // QLineEdit can truncate an existing suffix when an insertion exceeds maxLength.
    if (!d->qt || !d->singleLine)
        return true;
    const int end = d->isSelection ? d->range.end : query(d->text.get(), atspi_text_get_caret_offset);
    return end >= 0 && end == query(d->text.get(), atspi_text_get_character_count);
}

QString Access::before(int maxChars)
{
    d->isSelection = false;
    d->original.clear();
    auto *text = d->text.get();
    if (!text || maxChars <= 0 || !stillFocused() || query(text, atspi_text_get_n_selections) != 0)
        return {};
    const int end = query(text, atspi_text_get_caret_offset);
    if (end <= 0)
        return {};
    d->range = {std::max(0, end - maxChars), end};
    d->original = d->read(d->range);
    return d->original;
}

bool Access::beforeUnchanged()
{
    auto *text = d->text.get();
    return text && !d->isSelection && !d->original.isEmpty() && stillFocused()
        && query(text, atspi_text_get_n_selections) == 0
        && query(text, atspi_text_get_caret_offset) == d->range.end
        && d->read(d->range) == d->original;
}

bool Access::suffixSelected(int chars)
{
    if (!d->text || d->isSelection || chars <= 0 || chars > d->original.size() || !stillFocused())
        return false;
    const auto suffix = d->original.right(chars);
    const Range word{d->range.end - d->units(suffix), d->range.end};
    return selection(d->text.get()) == word && d->read(word) == suffix;
}

bool Access::selectBefore(int chars)
{
    auto *text = d->text.get();
    if (chars <= 0 || chars > d->original.size() || !beforeUnchanged())
        return false;
    const QString expected = d->original.right(chars);
    const Range word{d->range.end - d->units(expected), d->range.end};
    if (expected.at(0).isLowSurrogate() || !selectRange(text, word))
        return false;
    d->range = word;
    d->original = expected;
    d->isSelection = stillFocused() && d->read(word) == expected;
    return d->isSelection;
}

QString Access::selected()
{
    d->isSelection = false;
    d->original.clear();
    if (!d->text || !stillFocused())
        return {};
    d->range = selection(d->text.get());
    d->original = d->read(d->range);
    d->isSelection = !d->original.isEmpty();
    return d->original;
}

bool Access::replace(const QString &replacement, bool reselect)
{
    if (!canReplace() || !d->isSelection || replacement.isEmpty() || replacement.contains(QChar::Null))
        return false;
    auto *text = d->text.get();
    auto *editor = d->editor.get();
    const Range old = d->range;
    const QString original = std::move(d->original);
    d->isSelection = false;
    const auto bytes = replacement.toUtf8();
    const int count = query(text, atspi_text_get_character_count);
    if (count < old.end || bytes.size() > std::numeric_limits<int>::max() - count
        || !stillFocused() || selection(text) != old || d->read(old) != original)
        return false;

    // Deselect first so an editor cannot implicitly replace the selection on insert.
    atspi_text_set_caret_offset(text, old.end, nullptr);
    if (query(text, atspi_text_get_n_selections) != 0
        || query(text, atspi_text_get_caret_offset) != old.end
        || d->read(old) != original || !stillFocused())
        return false;

    // Insert after the original. Only remove the original once both fragments
    // are present and checked. A transport failure can follow a successful edit.
    const int length = d->units(replacement);
    // Qt's AT-SPI bridge calls QString::resize(length), unlike the byte-based C API.
    const int size = static_cast<int>(d->qt ? replacement.size() : bytes.size());
    atspi_editable_text_insert_text(editor, old.end, bytes.constData(), size, nullptr);
    // Keep the original target pinned even on focus loss. Only a verified
    // rollback of our own insertion is allowed there after focus moves.
    if (statusOf(d->target.get(), false) != Status::Editable)
        return false;
    const int total = query(text, atspi_text_get_character_count);
    const int added = total - count;
    if (added < 0 || added > length || d->read(old) != original)
        return false;
    const QString inserted = d->read({old.end, old.end + added});
    if (inserted == replacement && added == length && stillFocused()) {
        atspi_editable_text_delete_text(editor, old.start, old.end, nullptr);
        const Range result{old.start, old.start + length};
        if (query(text, atspi_text_get_character_count) == count + length - (old.end - old.start)
            && stillFocused() && d->read(result) == replacement) {
            if (reselect)
                return selectRange(text, result);
            return atspi_text_set_caret_offset(text, result.end, nullptr);
        }
    }
    // A length limit may truncate the insertion. Roll back only a verified
    // prefix, and only while the original is intact at the same offsets.
    if (statusOf(d->target.get(), false) == Status::Editable
        && query(text, atspi_text_get_character_count) == total
        && d->read(old) == original) {
        if (added > 0 && !inserted.isEmpty() && replacement.startsWith(inserted)
            && d->read({old.end, old.end + added}) == inserted)
            atspi_editable_text_delete_text(editor, old.end, old.end + added, nullptr);
        if (stillFocused() && query(text, atspi_text_get_character_count) == count && d->read(old) == original)
            selectRange(text, old);
    }
    return false;
}

int Access::terminalPid() const
{
    if (d->status != Status::Terminal || !d->target)
        return -1;
    return static_cast<int>(atspi_accessible_get_process_id(d->target.get(), nullptr));
}

// Konsole uses screen-cell offsets and may include the end cell in get_text.
// Read only the cursor row. Never guess a character offset for a partial row.
Access::TerminalPrefix Access::terminalPrefix(int columns, bool withSelection)
{
    if (d->status != Status::Terminal || columns <= 0 || !stillFocused())
        return {};
    Object<AtspiText> text(atspi_accessible_get_text_iface(d->target.get()));
    if (!text || query(text.get(), atspi_text_get_n_selections) != int(withSelection))
        return {};
    const int caret = query(text.get(), atspi_text_get_caret_offset);
    const int column = caret % columns;
    if (column < 3 || column > 4096)
        return {};
    const int start = caret - column;
    auto read = [&](int end) {
        std::unique_ptr<gchar, decltype(&g_free)> utf8(
            atspi_text_get_text(text.get(), start, end, nullptr), g_free);
        return QString::fromUtf8(utf8.get());
    };
    const auto first = read(start + 1);
    if (first.size() != 1 && first.size() != 2)
        return {};
    const bool inclusive = first.size() == 2;
    const auto line = read(caret - int(inclusive));
    if (line.size() != column || !line.startsWith(first) || line.contains('\n')
        || query(text.get(), atspi_text_get_caret_offset) != caret)
        return {};
    if (!withSelection)
        return {caret, line};

    // Konsole 23.08 reports the last selected cell, just as in get_text.
    const auto range = selection(text.get());
    if (range.start < start || range.start >= caret || range.end - start > columns - int(inclusive))
        return {};
    int end = range.end + int(inclusive);
    if (end > caret) {
        // A drag past the last glyph can select all the padding to the right.
        auto extended = read(range.end);
        if (extended.endsWith('\n'))
            extended.chop(1);
        if (!extended.startsWith(line) || !extended.mid(column).trimmed().isEmpty())
            return {};
        end = caret;
    }
    if (end <= range.start)
        return {};
    return {caret, line, range.start - start, end - start};
}

void Access::forgetText()
{
    d->original.clear();
    d->isSelection = false;
}
