#ifndef luaconf_h
#define luaconf_h

#include <limits.h>
#include <stddef.h>

#define LUA_NUMBER double
#define LUA_INTEGER long long
#define LUA_UNSIGNED unsigned long long
#define LUA_KCONTEXT ptrdiff_t

#define LUAI_MAXSTACK 1000000
#define LUA_EXTRASPACE (sizeof(void*))
#define LUA_IDSIZE 60
#define LUAL_BUFFERSIZE ((int)(16 * sizeof(void*) * sizeof(LUA_NUMBER)))
#define LUAI_MAXALIGN LUA_NUMBER n; double u; void* s; LUA_INTEGER i; long l

#if defined(_WIN32)
#define LUA_USE_WINDOWS
#define LUA_DL_DLL
#endif

#define luai_likely(x) (x)
#define l_likely(x) (x)
#define luai_unlikely(x) (x)
#define l_unlikely(x) (x)
#define LUA_MAXINTEGER LLONG_MAX
#define LUA_MININTEGER LLONG_MIN
#define LUAI_UACINT LUA_INTEGER
#define LUA_INTEGER_FMT "%lld"

#endif
