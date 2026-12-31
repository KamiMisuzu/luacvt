#include "lua.h"
#include "lauxlib.h"

static int l_add(lua_State* L) {
    lua_Integer a = luaL_checkinteger(L, 1);
    lua_Integer b = luaL_checkinteger(L, 2);
    lua_pushinteger(L, a + b);
    return 1;
}

static int l_greet(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    luaL_Buffer b;
    luaL_buffinit(L, &b);
    luaL_addstring(&b, "hello ");
    luaL_addstring(&b, name);
    luaL_pushresult(&b);
    return 1;
}

static int l_eval(lua_State* L) {
    const char* src = luaL_checkstring(L, 1);
    if (luaL_loadstring(L, src) != LUA_OK) return lua_error(L);
    lua_call(L, 0, 1);
    return 1;
}

static int l_kind(lua_State* L) {
    static int token = 7;
    lua_pushlightuserdata(L, &token);
    int light = lua_islightuserdata(L, -1);
    lua_pushlightuserdata(L, &token);
    int same = lua_rawequal(L, -1, -2);
    lua_pop(L, 2);
    lua_pushboolean(L, light);
    lua_pushboolean(L, same);
    return 2;
}

#ifdef _WIN32
__declspec(dllexport)
#endif
int luaopen_luacapi(lua_State* L) {
    static const luaL_Reg funcs[] = {
        {"add", l_add},
        {"greet", l_greet},
        {"eval", l_eval},
        {"kind", l_kind},
        {NULL, NULL},
    };
    luaL_newlib(L, funcs);
    return 1;
}
