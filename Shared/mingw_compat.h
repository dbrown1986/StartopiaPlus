#pragma once

// Enforce 32-bit x86 target early regardless of compiler
#if !defined(_M_IX86) && !defined(__i386__) && !defined(_X86_)
    #error "StartopiaPlus must be compiled as 32-bit x86 (Win32 / i686)."
#endif

#if defined(_MSC_VER)
    // MSVC has native __try, __except, EXCEPTION_EXECUTE_HANDLER, __pragma, and _ReturnAddress().
    #define PATCHER_NAKED           __declspec(naked)
    #define PATCHER_CODE_SEG(seg)   __declspec(code_seg(seg))
    #define PAYLOAD_END_MARKER(id)  { __asm { mov eax, id } }
#else
    #include <intrin.h>
    #undef _ReturnAddress
    #define _ReturnAddress() __builtin_return_address(0)

    // Libstdc++'s <exception> defines __try as try and __catch as catch.
    // Include it first, then replace both with the same dead-code forms that
    // libstdc++ uses for -fno-exceptions. Do not leave __catch as catch,
    // or later libstdc++ headers expand to "catch" without a "try".
    #if defined(__cplusplus)
        #include <exception>
        #undef __try
        #undef __catch
        #undef __except
        #define __catch(X)              if (0)
    #endif

    // Stub MSVC-only keywords on GCC / Clang / MinGW
    #define __pragma(x)
    #define __try                   if (1)
    #define __except(expr)          else if (0)
    #ifndef EXCEPTION_EXECUTE_HANDLER
        #define EXCEPTION_EXECUTE_HANDLER 1
    #endif

    // Note: Do NOT redefine _exception_code() or GetExceptionCode() here;
    // MinGW's <excpt.h> already declares _exception_code(void).

    #define PATCHER_NAKED           __attribute__((naked))
    #define PATCHER_CODE_SEG(seg)   __attribute__((section(seg)))
    #define PAYLOAD_END_MARKER(id)  { __asm__ volatile ("movl $" #id ", %%eax" : : : "eax"); }
#endif