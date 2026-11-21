/* just enough of the Playdate API to compile PlayLoop's engine on the host */
#pragma once
#include <stdint.h>
typedef struct lua_State lua_State;
typedef int (*lua_CFunction)(lua_State *L);
typedef enum { kEventInit, kEventInitLua } PDSystemEvent;
typedef enum { kMicInputHeadset } MicSource;
typedef int (*AudioSourceFunction)(void *c, int16_t *l, int16_t *r, int len);
typedef int (*MicCallback)(void *c, int16_t *d, int len);
struct sys { void (*resetElapsedTime)(void); float (*getElapsedTime)(void); void (*logToConsole)(const char *f, ...); };
struct snd { void *(*addSource)(AudioSourceFunction f, void *c, int st); void (*setMicCallback)(MicCallback cb, void *c, MicSource s); };
struct lua { int (*addFunction)(lua_CFunction f, const char *n, const char **e); int (*getArgInt)(int); float (*getArgFloat)(int);
             void (*pushInt)(int); void (*pushFloat)(float); };
typedef struct { const struct sys *system; const struct snd *sound; const struct lua *lua; } PlaydateAPI;
