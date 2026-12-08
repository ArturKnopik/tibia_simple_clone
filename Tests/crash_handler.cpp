// Prints a symbolized stack trace on access violations (helps debugging crashes in CI/tests).
#ifdef _WIN32
#include <windows.h>
#include <dbghelp.h>
#include <cstdio>
#pragma comment(lib, "dbghelp.lib")

static LONG WINAPI onException(EXCEPTION_POINTERS* ep) {
    if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    HANDLE proc = GetCurrentProcess();
    SymInitialize(proc, nullptr, TRUE);
    CONTEXT ctx = *ep->ContextRecord;
    STACKFRAME64 f{};
    f.AddrPC.Offset = ctx.Rip;
    f.AddrPC.Mode = AddrModeFlat;
    f.AddrFrame.Offset = ctx.Rbp;
    f.AddrFrame.Mode = AddrModeFlat;
    f.AddrStack.Offset = ctx.Rsp;
    f.AddrStack.Mode = AddrModeFlat;
    fprintf(stderr, "ACCESS VIOLATION stack:\n");
    for (int i = 0; i < 40 && StackWalk64(IMAGE_FILE_MACHINE_AMD64, proc, GetCurrentThread(), &f, &ctx, nullptr, SymFunctionTableAccess64,
                                          SymGetModuleBase64, nullptr);
         ++i) {
        char buf[sizeof(SYMBOL_INFO) + 256]{};
        auto* sym = reinterpret_cast<SYMBOL_INFO*>(buf);
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        DWORD64 d = 0;
        IMAGEHLP_LINE64 line{sizeof(line)};
        DWORD ld = 0;
        const bool hasSym = SymFromAddr(proc, f.AddrPC.Offset, &d, sym);
        const bool hasLine = SymGetLineFromAddr64(proc, f.AddrPC.Offset, &ld, &line);
        fprintf(stderr, "  %s  %s:%lu\n", hasSym ? sym->Name : "?", hasLine ? line.FileName : "", hasLine ? line.LineNumber : 0);
    }
    fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH;
}

static const bool installed = [] {
    AddVectoredExceptionHandler(1, onException);
    return true;
}();
#endif
