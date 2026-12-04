#include "lua.hpp"

#include "Config.hpp"
#include "Navi.hpp"

#include <QStandardPaths>
#include <cfloat>
#include <climits>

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

    pathBarGroup.fields = {
        boolField("visible", &m_config.pathBar.visible),
        boolField("back_button_visible", &m_config.pathBar.backButtonVisible),
        boolField("forward_button_visible", &m_config.pathBar.forwardButtonVisible),
        boolField("up_button_visible", &m_config.pathBar.upButtonVisible),
    };

    sortGroup.fields = {
        enumField("style", &m_config.sort.style,
                  new std::vector<std::string>{
                      "none", "modified_time", "birth_time", "extension",
                      "alphabetical", "natural", "size"}),
        boolField("case_sensitive", &m_config.sort.caseSensitive),
        boolField("reverse_order", &m_config.sort.reverseOrder),
    };

    markGroup.fields = {
        enumField("style", &m_config.mark.style,
                  new std::vector<std::string>{"header", "background"}),
        colorField("mark_color", m_config.mark.markColor),
        colorField("move_color", m_config.mark.moveColor),
        colorField("copy_color", m_config.mark.copyColor),
    };

    previewGroup.fields = {
        boolField("wrap_text", &m_config.preview.wrapText),
        intField("max_width", &m_config.preview.maxWidth, -1),
        intField("max_height", &m_config.preview.maxHeight, -1),
        intField("image_render_delay", &m_config.preview.imageRenderDelay, 0),
        stringField("font", &m_config.preview.font),
        intField("font_size", &m_config.preview.fontSize, 1),
        boolField("syntax_highlight", &m_config.preview.syntaxHighlight),
        intField("file_read_max_bytes", &m_config.preview.fileReadMaxBytes, 0),
    };

    lineNumberGroup.fields = {
        boolField("enabled", &m_config.line_number.enabled),
        boolField("relative", &m_config.line_number.relative),
    };

    optsGroup.fields = {
        boolField("show_hidden", &m_config.showHiddenFiles),
        boolField("show_symlinks", &m_config.showSymlinks),
        boolField("show_icons", &m_config.showIcons),
        boolField("double_click_to_open", &m_config.doubleClickToOpen),
        intField("scroll_off", &m_config.scrollOff, 0),
        subField("mark", &markGroup),
        subField("sort", &sortGroup),
        subField("preview", &previewGroup),
        subField("line_number", &lineNumberGroup),
        subField("pathbar", &pathBarGroup),
    };

    rootGroup.fields = {
        subField("opts", &optsGroup),
    };

    lua_pushlightuserdata(m_lua, this);
    lua_rawsetp(m_lua, LUA_REGISTRYINDEX, &kRKey);

    pushProxy(m_lua, &rootGroup);
    lua_setglobal(m_lua, "navi");
}
