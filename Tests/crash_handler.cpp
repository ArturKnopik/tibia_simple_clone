// Prints a symbolized stack trace on access violations (helps debugging crashes in CI/tests).
#ifdef _WIN32
// <windows.h> must come before <dbghelp.h>; the blank line keeps clang-format from reordering them.
#include <windows.h>

#include <cstdio>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")

static LONG WINAPI onException(EXCEPTION_POINTERS* exceptionPointers)
{
	if (exceptionPointers->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) {
		return EXCEPTION_CONTINUE_SEARCH;
	}
	HANDLE proc = GetCurrentProcess();
	SymInitialize(proc, nullptr, TRUE);
	CONTEXT context = *exceptionPointers->ContextRecord;
	STACKFRAME64 stackFrame{};
	stackFrame.AddrPC.Offset = context.Rip;
	stackFrame.AddrPC.Mode = AddrModeFlat;
	stackFrame.AddrFrame.Offset = context.Rbp;
	stackFrame.AddrFrame.Mode = AddrModeFlat;
	stackFrame.AddrStack.Offset = context.Rsp;
	stackFrame.AddrStack.Mode = AddrModeFlat;
	fprintf(stderr, "ACCESS VIOLATION stack:\n");
	for (int i = 0; i < 40 && StackWalk64(IMAGE_FILE_MACHINE_AMD64, proc, GetCurrentThread(), &stackFrame, &context,
	                                      nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr);
	     ++i) {
		char buffer[sizeof(SYMBOL_INFO) + 256]{};
		auto* symbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
		symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
		symbol->MaxNameLen = 255;
		DWORD64 symbolDisplacement = 0;
		IMAGEHLP_LINE64 line{sizeof(line)};
		DWORD lineDisplacement = 0;
		const bool hasSym = SymFromAddr(proc, stackFrame.AddrPC.Offset, &symbolDisplacement, symbol);
		const bool hasLine = SymGetLineFromAddr64(proc, stackFrame.AddrPC.Offset, &lineDisplacement, &line);
		fprintf(stderr, "  %s  %s:%lu\n", hasSym ? symbol->Name : "?", hasLine ? line.FileName : "",
		        hasLine ? line.LineNumber : 0);
	}
	fflush(stderr);
	return EXCEPTION_CONTINUE_SEARCH;
}

static const bool installed = [] {
	AddVectoredExceptionHandler(1, onException);
	return true;
}();
#endif
