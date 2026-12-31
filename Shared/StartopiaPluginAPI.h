// Shared logging API for Startopia+ plugins.
//
// The loader owns StartopiaPlugins.log and the optional CLI console. Plugins
// call the helpers below. When StartopiaPluginsLoader.dll is not present, the
// helpers return 0 and the plugin can keep using its own log file.

#ifndef STARTOPIAPLUS_PLUGIN_API_H
#define STARTOPIAPLUS_PLUGIN_API_H

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

#define STARTOPIAPLUS_LOG_API_VERSION 1

typedef int (__cdecl *StartopiaPlusLogWriteFn)(const char* source, const char* level, const char* message);
typedef int (__cdecl *StartopiaPlusLogSetStatusFn)(const char* source, const char* status);
typedef int (__cdecl *StartopiaPlusIsConsoleEnabledFn)(void);

#ifdef __cplusplus
}
#endif

#if defined(__cplusplus)

inline StartopiaPlusLogWriteFn SP_GetLogWrite(void)
{
    HMODULE hLoader = GetModuleHandleA("StartopiaPluginsLoader.dll");
    if (!hLoader) return nullptr;
    return reinterpret_cast<StartopiaPlusLogWriteFn>(GetProcAddress(hLoader, "StartopiaPlusLogWrite"));
}

inline int SP_LogAvailable(void)
{
    return SP_GetLogWrite() != nullptr ? 1 : 0;
}

inline int SP_LogWrite(const char* source, const char* level, const char* message)
{
    StartopiaPlusLogWriteFn fn = SP_GetLogWrite();
    if (!fn) return 0;
    return fn(source, level, message);
}

inline void SP_LogSetStatus(const char* source, const char* status)
{
    HMODULE hLoader = GetModuleHandleA("StartopiaPluginsLoader.dll");
    if (!hLoader) return;
    StartopiaPlusLogSetStatusFn fn = reinterpret_cast<StartopiaPlusLogSetStatusFn>(
        GetProcAddress(hLoader, "StartopiaPlusLogSetStatus"));
    if (fn) fn(source, status);
}

inline int SP_IsConsoleEnabled(void)
{
    HMODULE hLoader = GetModuleHandleA("StartopiaPluginsLoader.dll");
    if (!hLoader) return 0;
    StartopiaPlusIsConsoleEnabledFn fn = reinterpret_cast<StartopiaPlusIsConsoleEnabledFn>(
        GetProcAddress(hLoader, "StartopiaPlusIsConsoleEnabled"));
    return fn ? fn() : 0;
}

#endif // __cplusplus

#endif // STARTOPIAPLUS_PLUGIN_API_H
