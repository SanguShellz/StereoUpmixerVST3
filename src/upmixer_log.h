#pragma once
// Diagnostic log (enabled by the UPMIXER_DIAG define in the .vcxproj; remove that define to compile it all out).
// Writes StereoUpmixer_log_<exe name>.txt to C:\Users\Public, or if that is not writable to the process's temp folder, or C:\Windows\Temp.
#if defined(UPMIXER_DIAG) && defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdio>
#include <cstdarg>

namespace stereo_upmixer_vst {
inline void diag_log (const char * fmt, ...) {
	char msg[600];
	va_list ap; va_start (ap, fmt);
	vsnprintf (msg, sizeof msg, fmt, ap);
	va_end (ap);
	char exe[260] = {0};
	GetModuleFileNameA (nullptr, exe, 259);
	const char * name = exe;
	for (const char * p = exe; *p; ++p) if (*p == '\\') name = p + 1;
	SYSTEMTIME t; GetLocalTime (&t);
	char line[900];
	const int n = snprintf (line, sizeof line, "%04d-%02d-%02d %02d:%02d:%02d [%s pid %lu] %s\r\n",
	                        t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, name, GetCurrentProcessId (), msg);
	// Try several places: the audio service runs as LocalService and may not be allowed to write to a file another account created.
	char path[300];
	HANDLE h = INVALID_HANDLE_VALUE;
	for (int attempt = 0; attempt < 3 && h == INVALID_HANDLE_VALUE; ++attempt) {
		if (attempt == 0) snprintf (path, sizeof path, "C:\\Users\\Public\\StereoUpmixer_log_%s.txt", name);
		else if (attempt == 1) { char tmp[260] = {0}; GetTempPathA (259, tmp); snprintf (path, sizeof path, "%sStereoUpmixer_log_%s.txt", tmp, name); }
		else snprintf (path, sizeof path, "C:\\Windows\\Temp\\StereoUpmixer_log_%s.txt", name);
		h = CreateFileA (path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	}
	if (h == INVALID_HANDLE_VALUE) return;
	DWORD w = 0;
	WriteFile (h, line, (DWORD)(n > 0 ? n : 0), &w, nullptr);
	CloseHandle (h);
}
}
#define DIAG(...) ::stereo_upmixer_vst::diag_log (__VA_ARGS__)
#else
#define DIAG(...) ((void)0)
#endif
