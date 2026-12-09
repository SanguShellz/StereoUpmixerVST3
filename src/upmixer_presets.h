#pragma once
// Presets.
//
// A preset is a small text file  <folder of the .vst3>\StereoUpmixer_presets\<Name>.preset  with one "Parameter=value" per line, in plain units:
//     Mode=7.1          (Auto, 2.1, 5.1, 7.1)
//     Rear=-3           (dB)
//     Separation=70     (%)
//     Highpass=off
// Parameters that are not listed are left alone (they keep the value from the host / config line).
//
// The one-line file  StereoUpmixer_presets\active_preset.txt  names the preset that is in force ("none" or a missing file = no preset).
// The processor (which runs inside the Windows audio service) watches that file from a background thread and, whenever it or the
// named preset file changes, applies the preset's values on top of the host's. A shortcut that does
//     cmd /c echo Movie> "...\StereoUpmixer_presets\active_preset.txt"
// is therefore enough to switch presets while audio plays. The settings panel uses the same files.
#include "upmixer_params.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cwctype>
#endif

namespace stereo_upmixer_vst {

struct Preset {
	bool has[kNumParams];
	double v[kNumParams];                       // plain units, already snapped to the parameter's step
	Preset () { clear (); }
	void clear () { for (int i = 0; i < kNumParams; ++i) { has[i] = false; v[i] = 0.0; } }
	bool any () const { for (int i = 0; i < kNumParams; ++i) if (has[i]) return true; return false; }
};

// ---- text format (portable) ---------------------------------------------------------------------------------------------
inline std::string trim_ascii (const std::string & s) {
	size_t a = 0, b = s.size ();
	while (a < b && (unsigned char)s[a] <= ' ') ++a;
	while (b > a && (unsigned char)s[b - 1] <= ' ') --b;
	return s.substr (a, b - a);
}
inline std::string lower_ascii (std::string s) {
	for (char & c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
	return s;
}
inline int find_param (const std::string & name) {
	const std::string n = lower_ascii (trim_ascii (name));
	for (int i = 0; i < kNumParams; ++i) if (lower_ascii (param_def (i).name) == n) return i;
	return -1;
}

inline bool parse_value (int id, const std::string & text, double & out) {
	const std::string t = lower_ascii (trim_ascii (text));
	if (t.empty ()) return false;
	if (id == kMode) {
		if (t == "auto") { out = 0; return true; }
		if (t == "2.1") { out = 1; return true; }
		if (t == "5.1") { out = 2; return true; }
		if (t == "7.1") { out = 3; return true; }
	}
	if (id == kHighpass) {
		if (t == "on" || t == "true" || t == "yes") { out = 1; return true; }
		if (t == "off" || t == "false" || t == "no") { out = 0; return true; }
	}
	char * end = nullptr;
	const double d = std::strtod (t.c_str (), &end);
	if (end == t.c_str ()) return false;
	const std::string rest = trim_ascii (std::string (end));
	if (!(rest.empty () || rest == "db" || rest == "hz" || rest == "ms" || rest == "%")) return false;
	if (id == kMode && (d < 0 || d > 3)) return false;
	out = d;
	return true;
}

// Returns the number of parameters found. Unknown names and bad values are ignored.
inline int parse_preset (const std::string & text, Preset & p) {
	p.clear ();
	int count = 0;
	size_t pos = 0;
	while (pos <= text.size ()) {
		size_t e = text.find_first_of ("\r\n", pos);
		if (e == std::string::npos) e = text.size ();
		std::string line = trim_ascii (text.substr (pos, e - pos));
		pos = e + 1;
		if (line.empty () || line[0] == '#' || line[0] == ';') continue;
		const size_t eq = line.find ('=');
		if (eq == std::string::npos) continue;
		const int id = find_param (line.substr (0, eq));
		double val;
		if (id < 0 || !parse_value (id, line.substr (eq + 1), val)) continue;
		p.v[id] = plain_from_norm (id, norm_from_plain (id, val));      // clamp and snap to the step
		if (!p.has[id]) ++count;
		p.has[id] = true;
	}
	return count;
}

inline std::string format_preset (const double * plain) {
	std::string s = "# Stereo Upmixer preset (plain units). Delete lines you do not want the preset to touch.\r\n";
	char buf[96];
	for (int i = 0; i < kNumParams; ++i) {
		const double v = plain_from_norm (i, norm_from_plain (i, plain[i]));
		if (i == kMode) {
			const char * names[] = { "Auto", "2.1", "5.1", "7.1" };
			std::snprintf (buf, sizeof buf, "Mode=%s\r\n", names[(int)std::lround (v) & 3]);
		} else if (i == kHighpass) {
			std::snprintf (buf, sizeof buf, "Highpass=%s\r\n", v > 0.5 ? "on" : "off");
		} else {
			std::snprintf (buf, sizeof buf, "%s=%g\r\n", param_def (i).name, v);
		}
		s += buf;
	}
	return s;
}

#ifdef _WIN32
// ---- files (Windows) ----------------------------------------------------------------------------------------------------
inline std::wstring module_dir () {
	HMODULE m = nullptr;
	GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&module_dir, &m);
	wchar_t buf[1024] = {};
	const DWORD n = GetModuleFileNameW (m, buf, 1023);
	std::wstring p (buf, n);
	const size_t k = p.find_last_of (L"\\/");
	return k == std::wstring::npos ? std::wstring () : p.substr (0, k);
}
inline std::wstring presets_dir () { return module_dir () + L"\\StereoUpmixer_presets"; }
inline std::wstring active_path () { return presets_dir () + L"\\active_preset.txt"; }
inline std::wstring preset_path (const std::wstring & name) { return presets_dir () + L"\\" + name + L".preset"; }

inline std::wstring lower_w (std::wstring s) { for (wchar_t & c : s) c = (wchar_t)std::towlower (c); return s; }

// Letters, digits, space, '-' and '_' only; "none" is reserved (it means "no preset").
inline bool valid_name (const std::wstring & n) {
	if (n.empty () || n.size () > 64 || n.front () == L' ' || n.back () == L' ') return false;
	for (wchar_t c : n) if (!(std::iswalnum (c) || c == L' ' || c == L'-' || c == L'_')) return false;
	return lower_w (n) != L"none";
}

inline bool read_text (const std::wstring & path, std::string & out) {
	HANDLE h = CreateFileW (path.c_str (), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (h == INVALID_HANDLE_VALUE) return false;
	out.clear ();
	char buf[4096]; DWORD n = 0;
	while (ReadFile (h, buf, sizeof buf, &n, nullptr) && n > 0) { out.append (buf, n); if (out.size () > 65536) break; }
	CloseHandle (h);
	return true;
}

inline bool write_text_atomic (const std::wstring & path, const std::string & data) {
	const std::wstring tmp = path + L".tmp";
	HANDLE h = CreateFileW (tmp.c_str (), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (h == INVALID_HANDLE_VALUE) return false;
	DWORD w = 0;
	const BOOL ok = WriteFile (h, data.data (), (DWORD)data.size (), &w, nullptr) && w == data.size ();
	CloseHandle (h);
	if (!ok || !MoveFileExW (tmp.c_str (), path.c_str (), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { DeleteFileW (tmp.c_str ()); return false; }
	return true;
}

inline std::string to_utf8 (const std::wstring & w) {
	if (w.empty ()) return std::string ();
	const int n = WideCharToMultiByte (CP_UTF8, 0, w.data (), (int)w.size (), nullptr, 0, nullptr, nullptr);
	std::string s ((size_t)(n > 0 ? n : 0), '\0');
	if (n > 0) WideCharToMultiByte (CP_UTF8, 0, w.data (), (int)w.size (), &s[0], n, nullptr, nullptr);
	return s;
}

// First line of a text file as text; UTF-8 (with or without BOM), else the ANSI code page (what "cmd echo" writes).
inline std::wstring first_line_w (std::string s) {
	if (s.size () >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) s.erase (0, 3);
	const size_t e = s.find_first_of ("\r\n");
	if (e != std::string::npos) s.erase (e);
	s = trim_ascii (s);
	if (s.empty ()) return std::wstring ();
	int n = MultiByteToWideChar (CP_UTF8, MB_ERR_INVALID_CHARS, s.data (), (int)s.size (), nullptr, 0);
	UINT cp = CP_UTF8;
	if (n <= 0) { cp = CP_ACP; n = MultiByteToWideChar (cp, 0, s.data (), (int)s.size (), nullptr, 0); }
	if (n <= 0) return std::wstring ();
	std::wstring w ((size_t)n, L'\0');
	MultiByteToWideChar (cp, cp == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0, s.data (), (int)s.size (), &w[0], n);
	return w;
}

// Active preset name; empty = no preset (file missing, or it says "none"). Returns false when the file could not be read reliably
// right now (being rewritten, or empty): callers should keep the previous state and try again.
inline bool read_active (std::wstring & name) {
	std::string t;
	if (!read_text (active_path (), t)) {
		const DWORD e = GetLastError ();
		if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) { name.clear (); return true; }
		return false;
	}
	std::wstring w = first_line_w (t);
	if (w.empty ()) return false;
	if (lower_w (w) == L"none") w.clear ();
	name = w;
	return true;
}

inline bool write_active (const std::wstring & name) {
	CreateDirectoryW (presets_dir ().c_str (), nullptr);
	return write_text_atomic (active_path (), to_utf8 (name.empty () ? std::wstring (L"none") : name) + "\r\n");
}

inline bool load_preset (const std::wstring & name, Preset & p) {
	if (!valid_name (name)) return false;
	std::string t;
	if (!read_text (preset_path (name), t)) return false;
	parse_preset (t, p);
	return true;
}

inline std::vector<std::wstring> list_presets () {
	std::vector<std::wstring> v;
	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileW ((presets_dir () + L"\\*.preset").c_str (), &fd);
	if (h == INVALID_HANDLE_VALUE) return v;
	do {
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
		std::wstring n (fd.cFileName);
		n.resize (n.size () - 7);                       // strip ".preset"
		if (valid_name (n)) v.push_back (n);
	} while (FindNextFileW (h, &fd));
	FindClose (h);
	std::sort (v.begin (), v.end (), [] (const std::wstring & a, const std::wstring & b) { return lower_w (a) < lower_w (b); });
	return v;
}

// ---- background watcher (used by the processor) -------------------------------------------------------------------------
// Polls active_preset.txt (and the preset file it names) four times a second. The audio thread only compares an atomic counter
// and, when it changed, copies the preset with a non-blocking lock.
class PresetWatcher {
public:
	PresetWatcher () { InitializeCriticalSection (&cs_); stopEvt_ = CreateEventW (nullptr, TRUE, FALSE, nullptr); }
	~PresetWatcher () { stop (); if (stopEvt_) CloseHandle (stopEvt_); DeleteCriticalSection (&cs_); }
	PresetWatcher (const PresetWatcher &) = delete;
	PresetWatcher & operator= (const PresetWatcher &) = delete;

	void start () {
		if (thread_ || !stopEvt_) return;
		ResetEvent (stopEvt_);
		thread_ = CreateThread (nullptr, 0, &PresetWatcher::threadProc, this, 0, nullptr);
	}
	void stop () {
		if (!thread_) return;
		SetEvent (stopEvt_);
		WaitForSingleObject (thread_, 3000);
		CloseHandle (thread_);
		thread_ = nullptr;
	}
	unsigned version () const { return ver_.load (std::memory_order_acquire); }
	bool fetch (Preset & p, unsigned & v) {
		if (!TryEnterCriticalSection (&cs_)) return false;
		p = cur_; v = ver_.load (std::memory_order_acquire);
		LeaveCriticalSection (&cs_);
		return true;
	}

private:
	static DWORD WINAPI threadProc (LPVOID self) { static_cast<PresetWatcher *> (self)->loop (); return 0; }
	void loop () {
		std::wstring last = L"\x1";                     // sentinel: forces the first publish
		do {
			std::wstring name;
			if (read_active (name)) {
				std::wstring key = name;
				if (!name.empty () && valid_name (name)) {
					WIN32_FILE_ATTRIBUTE_DATA fad;
					if (GetFileAttributesExW (preset_path (name).c_str (), GetFileExInfoStandard, &fad))
						key += L"|" + std::to_wstring (((unsigned long long)fad.ftLastWriteTime.dwHighDateTime << 32) | fad.ftLastWriteTime.dwLowDateTime)
						     + L"|" + std::to_wstring (fad.nFileSizeLow);
					else key += L"|missing";
				}
				if (key != last) {
					Preset p;
					const bool ok = name.empty () || load_preset (name, p);   // a missing / unreadable preset keeps the previous one in force
					if (ok) {
						EnterCriticalSection (&cs_);
						cur_ = p;
						ver_.fetch_add (1, std::memory_order_release);
						LeaveCriticalSection (&cs_);
						last = key;
					}
				}
			}
		} while (WaitForSingleObject (stopEvt_, 250) == WAIT_TIMEOUT);
	}
	CRITICAL_SECTION cs_;
	HANDLE stopEvt_ {nullptr};
	HANDLE thread_ {nullptr};
	Preset cur_;
	std::atomic<unsigned> ver_ {0};
};

#else  // not Windows (offline test hosts): no files, no watcher
class PresetWatcher {
public:
	void start () {}
	void stop () {}
	unsigned version () const { return 0; }
	bool fetch (Preset &, unsigned &) { return false; }
};
#endif

} // namespace stereo_upmixer_vst
