#ifndef _LUA_CONFIG_H_
#define _LUA_CONFIG_H_
// Etapa 8j: master switch do Lua no cliente.
// 1 = Lua ativo (comportamento baseline). 0 = Lua neutralizado
// (state nunca criado; Generic_Call/DoFile ja tem guarda NULL).
#ifndef ENABLE_CLIENT_LUA
#define ENABLE_CLIENT_LUA 1
#endif
#endif // _LUA_CONFIG_H_
