#include "lua.hpp"

#include "Config.hpp"
#include "Navi.hpp"

#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <cctype>
#include <cfloat>
#include <climits>
#include <cmath>
#include <cstring>
#include <memory>
#include <unordered_map>

struct Group;

struct Field
{
    enum Kind
    {
        String,
        Enum,
        Bool,
        Float,
        Int,
        Color,
        Sub,
        StringList,
        Func,
        Getter // read-only value computed on access by `fn`
    } kind;
    const char *name;
    void *ptr        = nullptr; // std::string*, int*, float[4], or Group*
    lua_CFunction fn = nullptr;
    int min          = INT_MIN;
    int max          = INT_MAX;
    const std::vector<std::string> *enum_names = nullptr; // for Kind::Enum
    float fmin = -FLT_MAX; // range for Kind::Float
    float fmax = FLT_MAX;
};

struct Group
{
    std::vector<Field> fields;
};

namespace
{

Field
stringField(const char *name, std::string *p)
{
    return {Field::String, name, p, nullptr};
}

Field
intField(const char *name, int *p, int min = INT_MIN, int max = INT_MAX)
{
    return {Field::Int, name, p, nullptr, min, max};
}

Field
stringListField(const char *name, std::vector<std::string> *p)
{
    return {Field::StringList, name, p, nullptr};
}

Field
enumField(const char *name, void *p, const std::vector<std::string> *enum_names)
{
    return {Field::Enum, name, p, nullptr, INT_MIN, INT_MAX, enum_names};
}

Field
boolField(const char *name, bool *p)
{
    return {Field::Bool, name, p, nullptr};
}

Field
floatField(const char *name, float *p, float fmin = -FLT_MAX,
           float fmax = FLT_MAX)
{
    return {Field::Float, name,    p,    nullptr, INT_MIN,
            INT_MAX,      nullptr, fmin, fmax};
}

Field
colorField(const char *name, float *p)
{
    return {Field::Color, name, p, nullptr};
}

Field
subField(const char *name, Group *g)
{
    return {Field::Sub, name, g};
}

Field
funcField(const char *name, lua_CFunction fn)
{
    return {Field::Func, name, nullptr, fn};
}

// `fn` takes no arguments and pushes one value.
Field
getterField(const char *name, lua_CFunction fn)
{
    return {Field::Getter, name, nullptr, fn};
}

const Field *
findField(const Group *g, const char *name)
{
    for (const Field &f : g->fields)
        if (std::strcmp(f.name, name) == 0)
            return &f;
    return nullptr;
}

char kRKey; // its address is used as a registry key

Navi *
naviFrom(lua_State *L)
{
    lua_rawgetp(L, LUA_REGISTRYINDEX, &kRKey);
    auto *navi = static_cast<Navi *>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return navi;
}

// Lua function that calls a no-argument MuWM method.
template <void (Navi::*Method)()>
int
luaCall(lua_State *L)
{
    (naviFrom(L)->*Method)();
    return 0;
}

// Releases a Lua registry ref when the last copy of its handler is destroyed.
struct LuaRef
{
    lua_State *L;
    int ref;

    LuaRef(lua_State *L, int ref) : L(L), ref(ref) {}
    LuaRef(const LuaRef &) = delete;
    ~LuaRef()
    {
        luaL_unref(L, LUA_REGISTRYINDEX, ref);
    }
};

// Handlers always run on the main thread, even if registered from a coroutine.
lua_State *
mainThread(lua_State *L)
{
    lua_rawgeti(L, LUA_REGISTRYINDEX, LUA_RIDX_MAINTHREAD);
    lua_State *main = lua_tothread(L, -1);
    lua_pop(L, 1);
    return main;
}

int
traceback(lua_State *L)
{
    luaL_traceback(L, L, lua_tostring(L, 1), 1);
    return 1;
}

// Pushes the handler arguments for an event; returns how many.
int
pushEventData(lua_State *L, const EventData &data)
{
    if (const auto *p = std::get_if<PathChanged>(&data))
    {
        lua_pushstring(L, p->path.c_str());
        return 1;
    }
    return 0;
}

void
callRef(lua_State *L, int ref, const EventData &data)
{
    lua_pushcfunction(L, traceback);
    const int msgh = lua_gettop(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
    const int nargs = pushEventData(L, data);
    if (lua_pcall(L, nargs, 0, msgh) != LUA_OK)
    {
        qCritical().noquote() << "lua handler:" << lua_tostring(L, -1);
        lua_pop(L, 1);
    }
    lua_pop(L, 1); // the traceback function
}

// clang-format off
/*lua
  ---Bind keys to actions. An action is a Lua function or the name of a
  ---command (optionally followed by arguments, e.g. "goto_tab 2"). Call it
  ---with one key sequence and an action, or with a table of
  ---`["<C-n>"] = action` entries. Binding a key again replaces the old action.
  ---@param keys string|table<string, fun()|string> A vim-style key like "gg" or "<C-n>", or a table of keys to actions
  ---@param action? fun()|string The function to call or command to run; only when `keys` is a string
  ---@param mode? string "files", "marks" or "" (default) for every tab
  function navi.bind(keys, action, mode) end
*/
// clang-format on
void
bindOne(lua_State *L, int spec, int action, const QString &mode)
{
    if (lua_type(L, spec) != LUA_TSTRING)
        luaL_error(L, "navi.bind: keys must be strings like \"gg\" or "
                      "\"<C-n>\"");
    if (lua_type(L, action) != LUA_TFUNCTION
        && lua_type(L, action) != LUA_TSTRING)
        luaL_error(L, "navi.bind: the action must be a function or a command");

    Navi *navi         = naviFrom(L);
    const QString keys = QString::fromUtf8(lua_tostring(L, spec));
    QString command, args;

    if (lua_type(L, action) == LUA_TFUNCTION)
    {
        lua_pushvalue(L, action);
        auto ref = std::make_shared<LuaRef>(mainThread(L),
                                            luaL_ref(L, LUA_REGISTRYINDEX));
        // Anonymous command; the "lua:" prefix keeps it out of completions
        command
            = QStringLiteral("lua:") + QString::number(ref->ref) + ':' + keys;
        navi->addCommand(command, [ref](int, const QString &)
        { callRef(ref->L, ref->ref, EventData{}); });
    }
    else
    {
        const QString text
            = QString::fromUtf8(lua_tostring(L, action)).trimmed();
        const qsizetype sp = text.indexOf(QRegularExpression("\\s"));
        command            = sp < 0 ? text : text.left(sp);
        args               = sp < 0 ? QString() : text.mid(sp).trimmed();
    }
    navi->addBinding(keys, command, args, mode);
}

int
luaBind(lua_State *L)
{
    if (lua_type(L, 1) != LUA_TTABLE)
    {
        const QString mode = lua_isnoneornil(L, 3)
                                 ? QString()
                                 : QString::fromUtf8(luaL_checkstring(L, 3));
        bindOne(L, 1, 2, mode);
        return 0;
    }

    const QString mode = lua_isnoneornil(L, 2)
                             ? QString()
                             : QString::fromUtf8(luaL_checkstring(L, 2));
    lua_pushnil(L);
    while (lua_next(L, 1) != 0)
    {
        bindOne(L, lua_gettop(L) - 1, lua_gettop(L), mode); // key, value
        lua_pop(L, 1);
    }
    return 0;
}

// clang-format off
/*lua
  ---Write a message to the log
  ---@param message string
  function navi.log(message) end
*/
// clang-format on
int
luaLog(lua_State *L)
{
    qInfo().noquote() << "lua:" << luaL_checkstring(L, 1);
    return 0;
}

// clang-format off
/*lua
  ---A color: "#rrggbb", "#rrggbbaa" or a table {r, g, b, a} (0-1 each).
  ---@alias navi.Color string|number[]

  ---How marked files are shown: a tint on the line-number cell or on the row.
  ---@alias navi.MarkStyle "header"|"background"

  ---How files are ordered.
  ---@alias navi.SortStyle "none"|"modified_time"|"birth_time"|"extension"|"alphabetical"|"natural"|"size"

  ---A handle returned by navi.on and navi.once.
  ---@class navi.Listener
  ---@field off fun(self: navi.Listener): boolean Remove the handler; returns whether it was still registered.

  ---A handle returned by navi.after and navi.every.
  ---@class navi.Timer
  ---@field cancel fun(self: navi.Timer): boolean Stop the timer; returns whether it was still pending.

  ---navi.opts can also be called with a table of options: navi.opts { ... }.
  ---@class navi.opts
  ---@overload fun(opts: navi.opts.options)

  ---The table passed to navi.opts { ... }: any subset of navi.opts.
  ---@class (partial) navi.opts.options : navi.opts

  ---Quit navi
  function navi.quit() end
*/
// clang-format on

// ---------------------------------------------------------------------------
// Events

struct EventName
{
    const char *name;
    EventType type;
};

constexpr EventName kEventNames[] = {
    {"startup", EventType::Startup},
    {"quit", EventType::Quit},
    {"path.changed", EventType::PathChanged},
};

EventType
checkEventType(lua_State *L, int arg)
{
    const char *name = luaL_checkstring(L, arg);
    for (const EventName &e : kEventNames)
        if (std::strcmp(name, e.name) == 0)
            return e.type;
    luaL_error(L, "unknown event '%s'", name);
    return EventType::Startup; // not reached
}

// clang-format off
/*lua
  ---Names accepted by navi.on and navi.once.
  ---@alias navi.Event
  ---| "startup" # The UI is up (fires once).
  ---| "quit" # The window is closing.
  ---| "path.changed" # The current folder changed; its handler gets the new path.

  ---Register an event handler
  ---@param event navi.Event
  ---@param handler fun(arg?: string)
  ---@return navi.Listener listener Call listener:off() to remove the handler
  function navi.on(event, handler) end

  ---Register a handler that runs once, on the next occurrence of the event
  ---@param event navi.Event
  ---@param handler fun(arg?: string)
  ---@return navi.Listener listener Call listener:off() to remove the handler
  function navi.once(event, handler) end
*/
// clang-format on
template <bool Once>
int
luaOn(lua_State *L)
{
    const EventType type = checkEventType(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);

    lua_pushvalue(L, 2);
    auto ref = std::make_shared<LuaRef>(mainThread(L),
                                        luaL_ref(L, LUA_REGISTRYINDEX));

    const int id
        = naviFrom(L)->eventBus().add(type, [ref](const EventData &data)
    { callRef(ref->L, ref->ref, data); }, Once);

    lua_createtable(L, 0, 1);
    lua_pushinteger(L, id);
    lua_setfield(L, -2, "id");
    luaL_setmetatable(L, "navi.listener");
    return 1;
}

int
listenerOff(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_getfield(L, 1, "id");
    const int id = static_cast<int>(luaL_checkinteger(L, -1));
    lua_pushboolean(L, naviFrom(L)->eventBus().remove(id));
    return 1;
}

// ---------------------------------------------------------------------------
// Timers

std::unordered_map<uint64_t, QTimer *> g_timers;
uint64_t g_nextTimerId = 1;

bool
cancelTimer(uint64_t id)
{
    auto it = g_timers.find(id);
    if (it == g_timers.end())
        return false;
    QTimer *t = it->second;
    g_timers.erase(it);
    t->stop();
    t->deleteLater(); // may be called from the timer's own handler
    return true;
}

int
addTimer(lua_State *L, bool repeat)
{
    const lua_Integer ms = luaL_checkinteger(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    if (ms < 1 || ms > INT_MAX)
        return luaL_error(L, "the interval must be between 1 and %d ms",
                          INT_MAX);

    lua_pushvalue(L, 2);
    auto fn = std::make_shared<LuaRef>(mainThread(L),
                                       luaL_ref(L, LUA_REGISTRYINDEX));

    const uint64_t id = g_nextTimerId++;
    auto *timer       = new QTimer(naviFrom(L));
    timer->setInterval(static_cast<int>(ms));
    timer->setSingleShot(!repeat);
    QObject::connect(timer, &QTimer::timeout, timer, [id, fn, repeat]
    {
        callRef(fn->L, fn->ref, EventData{});
        if (!repeat)
            cancelTimer(id);
    });
    g_timers[id] = timer;
    timer->start();

    lua_createtable(L, 0, 1);
    lua_pushinteger(L, static_cast<lua_Integer>(id));
    lua_setfield(L, -2, "id");
    luaL_setmetatable(L, "navi.timer");
    return 1;
}

// clang-format off
/*lua
  ---Call a function once after a delay
  ---@param ms integer Delay in milliseconds, at least 1
  ---@param fn fun()
  ---@return navi.Timer timer Call timer:cancel() to stop it
  function navi.after(ms, fn) end

  ---Call a function repeatedly
  ---@param ms integer Interval in milliseconds, at least 1
  ---@param fn fun()
  ---@return navi.Timer timer Call timer:cancel() to stop it
  function navi.every(ms, fn) end
*/
// clang-format on
int
luaAfter(lua_State *L)
{
    return addTimer(L, false);
}

int
luaEvery(lua_State *L)
{
    return addTimer(L, true);
}

int
timerCancel(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_getfield(L, 1, "id");
    lua_pushboolean(
        L, cancelTimer(static_cast<uint64_t>(luaL_checkinteger(L, -1))));
    return 1;
}

// A metatable whose __index holds a single method, for the small token tables
// returned by navi.on and navi.after.
void
registerToken(lua_State *L, const char *mt, const char *method,
              lua_CFunction fn)
{
    luaL_newmetatable(L, mt);
    lua_newtable(L);
    lua_pushcfunction(L, fn);
    lua_setfield(L, -2, method);
    lua_setfield(L, -2, "__index");
    lua_pop(L, 1);
}

bool
parseHexColor(const char *str, float out[4])
{
    if (!str || str[0] != '#')
        return false;
    const size_t len = std::strlen(str + 1);
    if (len != 6 && len != 8)
        return false;

    unsigned v[4] = {0, 0, 0, 255};
    for (size_t i = 0; i < len / 2; i++)
    {
        char pair[3] = {str[1 + 2 * i], str[2 + 2 * i], '\0'};
        // strtoul alone would accept " f", "+f" etc., so check
        // the digits
        if (!std::isxdigit(static_cast<unsigned char>(pair[0]))
            || !std::isxdigit(static_cast<unsigned char>(pair[1])))
            return false;
        v[i] = static_cast<unsigned>(std::strtoul(pair, nullptr, 16));
    }
    for (int i = 0; i < 4; i++)
        out[i] = static_cast<float>(v[i]) / 255.0f;
    return true;
}

// Reads a "#rrggbb[aa]" string or {r, g, b, a} table into
// `out`.
void
readColor(lua_State *L, int val, const char *key, float out[4])
{
    if (lua_type(L, val) == LUA_TSTRING)
    {
        if (!parseHexColor(lua_tostring(L, val), out))
            luaL_error(L,
                       "option '%s': invalid color string (expected "
                       "\"#rrggbb\" or \"#rrggbbaa\")",
                       key);
        return;
    }
    if (lua_type(L, val) != LUA_TTABLE || lua_rawlen(L, val) != 4)
        luaL_error(L,
                   "option '%s' expects a color: \"#rrggbb[aa]\" "
                   "or a table "
                   "{r, g, b, a}",
                   key);
    for (int i = 0; i < 4; i++)
    {
        lua_rawgeti(L, val, i + 1);
        if (lua_type(L, -1) != LUA_TNUMBER)
            luaL_error(L, "option '%s': entry %d is not a number", key, i + 1);
        out[i] = static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 1);
    }
}

void
expectType(lua_State *L, int val, int type, const char *key, const char *what)
{
    if (lua_type(L, val) != type)
        luaL_error(L, "option '%s' expects %s", key, what);
}

void
mergeTable(lua_State *L, const Group *g, int val, const char *key);

// Write the value at absolute stack index `val` into field
// `key`. Raises a Lua error if invalid.
void
setField(lua_State *L, const Group *g, const char *key, int val)
{
    const Field *f = findField(g, key);
    if (!f)
        luaL_error(L, "unknown option '%s'", key);

    switch (f->kind)
    {
        case Field::StringList:
        {
            expectType(L, val, LUA_TTABLE, key, "a table of strings");
            std::vector<std::string> tmp;
            lua_pushnil(L);
            while (lua_next(L, val) != 0)
            {
                if (lua_type(L, -1) != LUA_TSTRING)
                    luaL_error(L,
                               "option '%s': all entries must "
                               "be strings",
                               key);
                tmp.push_back(lua_tostring(L, -1));
                lua_pop(L, 1);
            }
            if (tmp.empty())
                luaL_error(L, "option '%s' needs at least one name", key);
            *static_cast<std::vector<std::string> *>(f->ptr) = std::move(tmp);
            break;
        }

        case Field::Enum:
        {
            expectType(L, val, LUA_TSTRING, key, "a string");
            const char *s = lua_tostring(L, val);
            for (int i = 0; i < (int)f->enum_names->size(); i++)
                if (std::strcmp(s, f->enum_names->at(i).c_str()) == 0)
                {
                    *static_cast<int *>(f->ptr) = i;
                    goto done;
                }
            {
                // Built with a Lua buffer: luaL_error doesn't
                // return, so no std::string may be alive here.
                luaL_Buffer b;
                luaL_buffinit(L, &b);
                for (size_t i = 0; i < f->enum_names->size(); i++)
                {
                    if (i)
                        luaL_addstring(&b, ", ");
                    luaL_addstring(&b, f->enum_names->at(i).c_str());
                }
                luaL_pushresult(&b);
                luaL_error(L, "option '%s' expects one of: %s", key,
                           lua_tostring(L, -1));
            }
        done:
            break;
        }

        case Field::Float:
        {
            expectType(L, val, LUA_TNUMBER, key, "a number");
            const lua_Number n = lua_tonumber(L, val);
            if (!(n >= f->fmin && n <= f->fmax)) // also rejects NaN
                luaL_error(L, "option '%s' must be between %g and %g", key,
                           static_cast<double>(f->fmin),
                           static_cast<double>(f->fmax));
            *static_cast<float *>(f->ptr) = static_cast<float>(n);
            break;
        }

        case Field::Int:
        {
            expectType(L, val, LUA_TNUMBER, key, "a number");
            const lua_Number n = lua_tonumber(L, val);
            if (!(n == std::floor(n))) // also rejects NaN
                luaL_error(L, "option '%s' expects an integer", key);
            if (n < f->min || n > f->max)
                luaL_error(L, "option '%s' must be between %d and %d", key,
                           f->min, f->max);
            *static_cast<int *>(f->ptr) = static_cast<int>(n);
            break;
        }

        case Field::Bool:
        {
            expectType(L, val, LUA_TBOOLEAN, key, "a boolean");
            *static_cast<bool *>(f->ptr) = lua_toboolean(L, val);
            break;
        }

        case Field::String:
            expectType(L, val, LUA_TSTRING, key, "a string");
            *static_cast<std::string *>(f->ptr) = lua_tostring(L, val);
            break;

        case Field::Color:
        {
            float tmp[4];
            readColor(L, val, key, tmp);
            std::memcpy(f->ptr, tmp,
                        sizeof tmp); // all-or-nothing
            break;
        }

        case Field::Sub:
            mergeTable(L, static_cast<const Group *>(f->ptr), val, key);
            break;

        case Field::Func:
        case Field::Getter:
            luaL_error(L, "'%s' is read-only", key);
            break;
    }
}

// Assigns each entry of the table at `val` to the matching
// field of `g`.
void
mergeTable(lua_State *L, const Group *g, int val, const char *key)
{
    expectType(L, val, LUA_TTABLE, key, "a table");
    lua_pushnil(L);
    while (lua_next(L, val) != 0)
    {
        if (lua_type(L, -2) != LUA_TSTRING)
            luaL_error(L, "option '%s': keys must be strings", key);
        setField(L, g, lua_tostring(L, -2), lua_gettop(L));
        lua_pop(L, 1);
    }
}

void
pushColor(lua_State *L, const float c[4])
{
    lua_createtable(L, 4, 0);
    for (int i = 0; i < 4; i++)
    {
        lua_pushnumber(L, c[i]);
        lua_rawseti(L, -2, i + 1);
    }
}
void
pushProxy(lua_State *L, const Group *g);

void
pushField(lua_State *L, const Field *f)
{
    switch (f->kind)
    {
        case Field::StringList:
        {
            lua_createtable(
                L,
                static_cast<int>(
                    static_cast<std::vector<std::string> *>(f->ptr)->size()),
                0);
            int i = 1;
            for (const std::string &s :
                 *static_cast<std::vector<std::string> *>(f->ptr))
            {
                lua_pushstring(L, s.c_str());
                lua_rawseti(L, -2, i++);
            }
            break;
        }

        case Field::Enum:
            lua_pushstring(
                L, f->enum_names->at(*static_cast<int *>(f->ptr)).c_str());
            break;

        case Field::Bool:
            lua_pushboolean(L, *static_cast<bool *>(f->ptr));
            break;

        case Field::Float:
            lua_pushnumber(L, *static_cast<float *>(f->ptr));
            break;

        case Field::String:
            lua_pushstring(L, static_cast<std::string *>(f->ptr)->c_str());
            break;
        case Field::Int:
            lua_pushinteger(L, *static_cast<int *>(f->ptr));
            break;
        case Field::Color:
            pushColor(L, static_cast<float *>(f->ptr));
            break;
        case Field::Sub:
            pushProxy(L, static_cast<const Group *>(f->ptr));
            break;
        case Field::Func:
            lua_pushcfunction(L, f->fn);
            break;
        case Field::Getter:
            lua_pushcfunction(L, f->fn);
            lua_call(L, 0, 1);
            break;
    }
}

// The proxy closures carry their Group as upvalue 1.
const Group *
groupFrom(lua_State *L)
{
    return static_cast<const Group *>(lua_touserdata(L, lua_upvalueindex(1)));
}

int
proxyIndex(lua_State *L)
{
    const Field *f = lua_type(L, 2) == LUA_TSTRING
                         ? findField(groupFrom(L), lua_tostring(L, 2))
                         : nullptr;
    if (f)
        pushField(L, f);
    else
        lua_pushnil(L); // reading an unknown key gives nil
    return 1;
}

int
proxyNewIndex(lua_State *L)
{
    if (lua_type(L, 2) != LUA_TSTRING)
        return luaL_error(L, "option names must be strings");
    setField(L, groupFrom(L), lua_tostring(L, 2), 3);
    return 0;
}

// mu.config { ... } merges a table of options in one call.
int
proxyCall(lua_State *L)
{
    luaL_checktype(L, 2, LUA_TTABLE);
    mergeTable(L, groupFrom(L), 2, "config");
    return 0;
}
void
pushProxy(lua_State *L, const Group *g)
{
    const std::pair<const char *, lua_CFunction> metamethods[] = {
        {"__index", proxyIndex},
        {"__newindex", proxyNewIndex},
        {"__call", proxyCall},
    };

    lua_newtable(L); // the proxy
    lua_newtable(L); // its metatable
    for (auto [name, fn] : metamethods)
    {
        lua_pushlightuserdata(L, const_cast<Group *>(g));
        lua_pushcclosure(L, fn, 1);
        lua_setfield(L, -2, name);
    }
    lua_setmetatable(L, -2);
}

// std::filesystem doesn't expand "~", so resolve the path ourselves.
QString
configFilePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
           + "/navi/init.lua";
}

} // namespace

void
Navi::loadConfig()
{
    m_lua = luaL_newstate();
    if (!m_lua)
        return;

    luaL_openlibs(m_lua);

    initLuaBindings();

    const auto path = configFilePath();
    if (path.isEmpty() || !QFile::exists(path))
        return;

    if (luaL_loadfile(m_lua, path.toStdString().c_str()) != LUA_OK)
    {
        m_configError = QString::fromUtf8(lua_tostring(m_lua, -1));
        qCritical() << "Failed to load config file:" << m_configError;
        lua_pop(m_lua, 1);
        return;
    }

    // m_eventBus.clear();
    // lua_pushnil(m_lua);

    if (lua_pcall(m_lua, 0, 0, 0) != LUA_OK)
    {
        m_configError = QString::fromUtf8(lua_tostring(m_lua, -1));
        qCritical() << "Error in config file:" << m_configError;
        lua_pop(m_lua, 1);
        return;
    }
}

void
Navi::initLuaBindings()
{

    static Group rootGroup, optsGroup, markGroup, sortGroup, previewGroup,
        lineNumberGroup, pathBarGroup;

    // lua ---@class navi.opts.pathbar
    pathBarGroup.fields = {

        // lua ---@field path_visible? boolean Whether the path bar is shown.
        boolField("path_visible", &m_config.pathBar.pathVisible),

        // lua ---@field back_button_visible? boolean Whether the back button
        // is shown.
        boolField("back_button_visible", &m_config.pathBar.backButtonVisible),

        // lua ---@field forward_button_visible? boolean Whether the forward
        // button is shown.
        boolField("forward_button_visible",
                  &m_config.pathBar.forwardButtonVisible),

        // lua ---@field up_button_visible? boolean Whether the up button is
        // shown.
        boolField("up_button_visible", &m_config.pathBar.upButtonVisible),

        // lua ---@field refresh_button_visible? boolean Whether the reload
        // button is shown.
        boolField("refresh_button_visible",
                  &m_config.pathBar.refreshButtonVisible),
    };

    // lua ---@class navi.opts.sort
    sortGroup.fields = {

        // lua ---@field style? navi.SortStyle How files are ordered.
        enumField("style", &m_config.sort.style,
                  new std::vector<std::string>{
                      "none", "modified_time", "birth_time", "extension",
                      "alphabetical", "natural", "size"}),

        // lua ---@field case_sensitive? boolean Whether sorting distinguishes
        // upper and lower case.
        boolField("case_sensitive", &m_config.sort.caseSensitive),

        // lua ---@field reverse_order? boolean Whether to reverse the order.
        boolField("reverse_order", &m_config.sort.reverseOrder),
    };

    // lua ---@class navi.opts.mark
    markGroup.fields = {

        // lua ---@field style? navi.MarkStyle How marked files are shown.
        enumField("style", &m_config.mark.style,
                  new std::vector<std::string>{"header", "background"}),

        // lua ---@field mark_color? navi.Color Tint of plain marks.
        colorField("mark_color", m_config.mark.markColor),

        // lua ---@field move_color? navi.Color Tint of marks waiting to be
        // moved.
        colorField("move_color", m_config.mark.moveColor),

        // lua ---@field copy_color? navi.Color Tint of marks waiting to be
        // copied.
        colorField("copy_color", m_config.mark.copyColor),
    };

    // lua ---@class navi.opts.preview
    previewGroup.fields = {

        // lua ---@field wrap_text? boolean Whether to wrap long lines of text
        // previews.
        boolField("wrap_text", &m_config.preview.wrapText),

        // lua ---@field max_width? integer Maximum preview width in pixels; -1
        // for no limit.
        intField("max_width", &m_config.preview.maxWidth, -1),

        // lua ---@field max_height? integer Maximum preview height in pixels;
        // -1 for no limit.
        intField("max_height", &m_config.preview.maxHeight, -1),

        // lua ---@field image_render_delay? integer Delay in milliseconds
        // before an image preview is rendered.
        intField("image_render_delay", &m_config.preview.imageRenderDelay, 0),

        // lua ---@field font? string Font family of the text preview; empty
        // for the default.
        stringField("font", &m_config.preview.font),

        // lua ---@field font_size? integer Font size of the text preview; at
        // least 1.
        intField("font_size", &m_config.preview.fontSize, 1),

        // lua ---@field syntax_highlight? boolean Whether text previews are
        // syntax highlighted.
        boolField("syntax_highlight", &m_config.preview.syntaxHighlight),

        // lua ---@field file_read_max_bytes? integer How many bytes of a file
        // the text preview reads.
        intField("file_read_max_bytes", &m_config.preview.fileReadMaxBytes, 0),
    };

    // lua ---@class navi.opts.line_number
    lineNumberGroup.fields = {

        // lua ---@field enabled? boolean Whether line numbers are shown.
        boolField("enabled", &m_config.line_number.enabled),

        // lua ---@field relative? boolean Whether numbers are relative to the
        // cursor.
        boolField("relative", &m_config.line_number.relative),
    };

    // lua ---@class navi.opts
    optsGroup.fields = {

        // lua ---@field show_hidden? boolean Whether hidden files are shown.
        boolField("show_hidden", &m_config.showHiddenFiles),

        // lua ---@field show_symlinks? boolean Whether symlinks are shown.
        boolField("show_symlinks", &m_config.showSymlinks),

        // lua ---@field show_icons? boolean Whether file icons are shown.
        boolField("show_icons", &m_config.showIcons),

        // lua ---@field double_click_to_open? boolean Whether a double click
        // (rather than a single one) opens an entry.
        boolField("double_click_to_open", &m_config.doubleClickToOpen),

        // lua ---@field scroll_off? integer Rows kept visible around the
        // cursor.
        intField("scroll_off", &m_config.scrollOff, 0),

        // lua ---@field mark navi.opts.mark Mark display.
        subField("mark", &markGroup),

        // lua ---@field sort navi.opts.sort Sorting.
        subField("sort", &sortGroup),

        // lua ---@field preview navi.opts.preview The preview panel.
        subField("preview", &previewGroup),

        // lua ---@field line_number navi.opts.line_number Line numbers.
        subField("line_number", &lineNumberGroup),

        // lua ---@field pathbar navi.opts.pathbar The path bar.
        subField("pathbar", &pathBarGroup),
    };

    // lua ---@class navi
    rootGroup.fields = {

        // lua ---@field opts navi.opts Options. Assign them one by one
        // (navi.opts.show_hidden = true) or call it with a table.
        subField("opts", &optsGroup),

        funcField("quit", luaCall<&Navi::quit>),
        funcField("bind", luaBind),
        funcField("on", luaOn<false>),
        funcField("once", luaOn<true>),
        funcField("after", luaAfter),
        funcField("every", luaEvery),
        funcField("log", luaLog),
    };

    registerToken(m_lua, "navi.listener", "off", listenerOff);
    registerToken(m_lua, "navi.timer", "cancel", timerCancel);

    lua_pushlightuserdata(m_lua, this);
    lua_rawsetp(m_lua, LUA_REGISTRYINDEX, &kRKey);

    pushProxy(m_lua, &rootGroup);
    lua_setglobal(m_lua, "navi");
}
