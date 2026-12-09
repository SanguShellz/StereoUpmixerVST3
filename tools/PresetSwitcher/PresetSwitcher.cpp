// Stereo Upmixer - Preset Manager
//
// Left:  the list of presets (the *.preset files). Click one and it is put in force at once: its name is written to
//        active_preset.txt, which the plug-in (inside the Windows audio service) watches. "None" releases the preset.
// Right: the same 16 controls as the plug-in's settings panel. While a preset is selected, moving a control rewrites that preset
//        file (after a short pause) and the plug-in follows live, so you can tune by ear. With "None" selected the controls edit a
//        draft that is not applied: type a name and press "Save as" to turn the draft into a preset and put it in force.
//
// A control shown with a trailing * is not stored in that preset (the plug-in leaves it to the host / config line). Touching it
// stores it. "Reset all" sets every control to its default and stores all of them.
//
// Put PresetSwitcher.exe in the StereoUpmixer_presets folder (next to the *.preset files and active_preset.txt) and run it.
// If you keep it elsewhere it looks for a StereoUpmixer_presets folder next to itself, then in
//   %LOCALAPPDATA%\EqualizerAPO-XT\config\VSTPlugins\StereoUpmixer_presets
// A folder given on the command line wins:  PresetSwitcher.exe "D:\some\folder"
//
// No window, for shortcuts / hotkeys / scripts:   PresetSwitcher.exe /set Movie      (puts "Movie" in force and exits)
//                                                 PresetSwitcher.exe /set none       (releases the preset)
//                                                 PresetSwitcher.exe /set "Late Night" "D:\some\folder"
// Exit code 0 = done, 1 = failed (a message box says why).
//
// Build: see build.bat (MSVC, static CRT, no redistributable needed).

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <cwctype>
#include <algorithm>
#include <string>
#include <vector>

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif

namespace {

// ---- parameters (same table, order and names as the plug-in's upmixer_params.h) ----------------------------------------------
enum ParamId { kFront = 0, kCenter, kSide, kRear, kLfe, kCrossover, kFocus, kAmount, kCenterFocus, kLowCut, kHighCut,
               kRearShare, kRearDelay, kHighpass, kMode, kSeparation, kBassFeed, kNumParams };

struct ParamDef { const char * name; const wchar_t * units; double lo, hi, step, def; };
const ParamDef kDefs[kNumParams] = {
	{ "Front",       L"dB",  -30,   12, 0.5,    0 },
	{ "Center",      L"dB",  -30,   12, 0.5,    0 },
	{ "Side",        L"dB",  -30,   12, 0.5,    0 },
	{ "Rear",        L"dB",  -30,   12, 0.5,    0 },
	{ "LFE",         L"dB",  -30,   30, 0.5,    0 },
	{ "Crossover",   L"Hz",   40,  300, 5,    100 },
	{ "Focus",       L"%",     0,  100, 5,     50 },
	{ "Amount",      L"%",     0,  100, 5,     60 },
	{ "CenterFocus", L"%",     0,  100, 5,     50 },
	{ "LowCut",      L"Hz",  100, 1000, 25,   200 },
	{ "HighCut",     L"Hz", 2000,16000, 250, 7000 },
	{ "RearShare",   L"%",     0,  100, 5,     50 },
	{ "RearDelay",   L"ms",    0,   30, 1,     12 },
	{ "Highpass",    L"",      0,    1, 1,      0 },
	{ "Mode",        L"",      0,    3, 1,      0 },
	{ "Separation",  L"%",     0,  100, 5,     50 },
	{ "BassFeed",    L"%",     0,  100, 5,      0 },
};
const wchar_t * kModeNames[4] = { L"Auto", L"2.1", L"5.1", L"7.1" };

// Panel order (same as the plug-in's settings panel): left column, then right column.
const int kOrder[18] = { kMode, kFront, kCenter, kSide, kRear, kLfe, kCrossover, kHighpass, kBassFeed,       // left column (9 rows)
                         kFocus, kAmount, kCenterFocus, kLowCut, kHighCut, kRearShare, kRearDelay, kSeparation, -1 };   // right column

int steps_of (int id) { return (int)std::lround ((kDefs[id].hi - kDefs[id].lo) / kDefs[id].step); }
double snap (int id, double v) {                               // clamp and snap to the step, like plain_from_norm (norm_from_plain ())
	const ParamDef & d = kDefs[id];
	double n = (v - d.lo) / (d.hi - d.lo);
	n = n < 0 ? 0 : (n > 1 ? 1 : n);
	const int s = steps_of (id);
	if (s > 0) n = std::round (n * s) / s;
	return d.lo + n * (d.hi - d.lo);
}

// ---- text helpers ---------------------------------------------------------------------------------------------------------------
std::string trim_ascii (const std::string & s) {
	size_t a = 0, b = s.size ();
	while (a < b && (unsigned char)s[a] <= ' ') ++a;
	while (b > a && (unsigned char)s[b - 1] <= ' ') --b;
	return s.substr (a, b - a);
}
std::string lower_ascii (std::string s) { for (char & c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); return s; }
std::wstring lower_w (std::wstring s) { for (wchar_t & c : s) c = (wchar_t)std::towlower (c); return s; }

int find_param (const std::string & name) {
	const std::string n = lower_ascii (trim_ascii (name));
	for (int i = 0; i < kNumParams; ++i) if (lower_ascii (kDefs[i].name) == n) return i;
	return -1;
}

bool parse_value (int id, const std::string & text, double & out) {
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

struct Values {
	double v[kNumParams];
	bool has[kNumParams];
	void defaults () { for (int i = 0; i < kNumParams; ++i) { v[i] = kDefs[i].def; has[i] = true; } }
	Values () { defaults (); }
};

void parse_preset (const std::string & text, Values & p) {
	for (int i = 0; i < kNumParams; ++i) { p.v[i] = kDefs[i].def; p.has[i] = false; }
	size_t pos = 0;
	while (pos <= text.size ()) {
		size_t e = text.find_first_of ("\r\n", pos);
		if (e == std::string::npos) e = text.size ();
		const std::string line = trim_ascii (text.substr (pos, e - pos));
		pos = e + 1;
		if (line.empty () || line[0] == '#' || line[0] == ';') continue;
		const size_t eq = line.find ('=');
		if (eq == std::string::npos) continue;
		const int id = find_param (line.substr (0, eq));
		double val;
		if (id < 0 || !parse_value (id, line.substr (eq + 1), val)) continue;
		p.v[id] = snap (id, val);
		p.has[id] = true;
	}
}

std::string format_preset (const Values & p) {
	std::string s = "# Stereo Upmixer preset (plain units). Delete lines you do not want the preset to touch.\r\n";
	char buf[96];
	for (int i = 0; i < kNumParams; ++i) {
		if (!p.has[i]) continue;
		const double v = snap (i, p.v[i]);
		if (i == kMode) {
			const char * names[] = { "Auto", "2.1", "5.1", "7.1" };
			std::snprintf (buf, sizeof buf, "Mode=%s\r\n", names[(int)std::lround (v) & 3]);
		} else if (i == kHighpass) {
			std::snprintf (buf, sizeof buf, "Highpass=%s\r\n", v > 0.5 ? "on" : "off");
		} else {
			std::snprintf (buf, sizeof buf, "%s=%g\r\n", kDefs[i].name, v);
		}
		s += buf;
	}
	return s;
}

// ---- files ---------------------------------------------------------------------------------------------------------------------
std::wstring g_dir;

bool valid_name (const std::wstring & n) {                     // same rule as the plug-in; "none" is reserved
	if (n.empty () || n.size () > 64 || n.front () == L' ' || n.back () == L' ') return false;
	for (wchar_t c : n) if (!(std::iswalnum (c) || c == L' ' || c == L'-' || c == L'_')) return false;
	return lower_w (n) != L"none";
}
bool dir_exists (const std::wstring & d) { const DWORD a = GetFileAttributesW (d.c_str ()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
std::wstring preset_path (const std::wstring & n) { return g_dir + L"\\" + n + L".preset"; }
std::wstring active_path () { return g_dir + L"\\active_preset.txt"; }

std::wstring exe_dir () {
	wchar_t buf[MAX_PATH * 2] = {};
	const DWORD n = GetModuleFileNameW (nullptr, buf, MAX_PATH * 2 - 1);
	std::wstring p (buf, n);
	const size_t k = p.find_last_of (L"\\/");
	return k == std::wstring::npos ? L"." : p.substr (0, k);
}

std::wstring find_presets_dir (const std::wstring & given) {
	if (!given.empty ()) return given;
	const std::wstring here = exe_dir ();
	if (GetFileAttributesW ((here + L"\\active_preset.txt").c_str ()) != INVALID_FILE_ATTRIBUTES) return here;
	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileW ((here + L"\\*.preset").c_str (), &fd);
	if (h != INVALID_HANDLE_VALUE) { FindClose (h); return here; }
	if (dir_exists (here + L"\\StereoUpmixer_presets")) return here + L"\\StereoUpmixer_presets";
	wchar_t la[MAX_PATH] = {};
	if (GetEnvironmentVariableW (L"LOCALAPPDATA", la, MAX_PATH) > 0) {
		const std::wstring d = std::wstring (la) + L"\\EqualizerAPO-XT\\config\\VSTPlugins\\StereoUpmixer_presets";
		if (dir_exists (d)) return d;
	}
	return here;
}

std::vector<std::wstring> list_presets () {
	std::vector<std::wstring> v;
	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileW ((g_dir + L"\\*.preset").c_str (), &fd);
	if (h == INVALID_HANDLE_VALUE) return v;
	do {
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
		std::wstring n (fd.cFileName);
		if (n.size () <= 7) continue;
		n.resize (n.size () - 7);                              // strip ".preset"
		if (valid_name (n)) v.push_back (n);
	} while (FindNextFileW (h, &fd));
	FindClose (h);
	std::sort (v.begin (), v.end (), [] (const std::wstring & a, const std::wstring & b) { return lower_w (a) < lower_w (b); });
	return v;
}

std::string to_utf8 (const std::wstring & w) {
	if (w.empty ()) return std::string ();
	const int n = WideCharToMultiByte (CP_UTF8, 0, w.data (), (int)w.size (), nullptr, 0, nullptr, nullptr);
	std::string s ((size_t)(n > 0 ? n : 0), '\0');
	if (n > 0) WideCharToMultiByte (CP_UTF8, 0, w.data (), (int)w.size (), &s[0], n, nullptr, nullptr);
	return s;
}

bool read_text (const std::wstring & path, std::string & out) {
	HANDLE h = CreateFileW (path.c_str (), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (h == INVALID_HANDLE_VALUE) return false;
	out.clear ();
	char buf[4096]; DWORD n = 0;
	while (ReadFile (h, buf, sizeof buf, &n, nullptr) && n > 0) { out.append (buf, n); if (out.size () > 65536) break; }
	CloseHandle (h);
	return true;
}

bool write_text_atomic (const std::wstring & path, const std::string & data) {
	const std::wstring tmp = path + L".tmp";
	HANDLE h = CreateFileW (tmp.c_str (), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (h == INVALID_HANDLE_VALUE) return false;
	DWORD w = 0;
	const BOOL ok = WriteFile (h, data.data (), (DWORD)data.size (), &w, nullptr) && w == data.size ();
	CloseHandle (h);
	if (!ok || !MoveFileExW (tmp.c_str (), path.c_str (), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { DeleteFileW (tmp.c_str ()); return false; }
	return true;
}

// First line of a text file as text: UTF-8 (with or without BOM), else the ANSI code page (what "cmd echo" writes).
std::wstring first_line_w (std::string s) {
	if (s.size () >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) s.erase (0, 3);
	const size_t e = s.find_first_of ("\r\n");
	if (e != std::string::npos) s.erase (e);
	s = trim_ascii (s);
	if (s.empty ()) return std::wstring ();
	UINT cp = CP_UTF8;
	int n = MultiByteToWideChar (cp, MB_ERR_INVALID_CHARS, s.data (), (int)s.size (), nullptr, 0);
	if (n <= 0) { cp = CP_ACP; n = MultiByteToWideChar (cp, 0, s.data (), (int)s.size (), nullptr, 0); }
	if (n <= 0) return std::wstring ();
	std::wstring w ((size_t)n, L'\0');
	MultiByteToWideChar (cp, cp == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0, s.data (), (int)s.size (), &w[0], n);
	return w;
}

// false = could not be read reliably right now (keep the previous state).
bool read_active (std::wstring & name) {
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

bool write_active (const std::wstring & name) {
	CreateDirectoryW (g_dir.c_str (), nullptr);
	return write_text_atomic (active_path (), to_utf8 (name.empty () ? std::wstring (L"none") : name) + "\r\n");
}

std::wstring file_key (const std::wstring & name) {            // changes whenever the preset file is rewritten
	WIN32_FILE_ATTRIBUTE_DATA fad;
	if (!GetFileAttributesExW (preset_path (name).c_str (), GetFileExInfoStandard, &fad)) return L"missing";
	return std::to_wstring (((unsigned long long)fad.ftLastWriteTime.dwHighDateTime << 32) | fad.ftLastWriteTime.dwLowDateTime) + L"|" + std::to_wstring (fad.nFileSizeLow);
}

bool load_preset (const std::wstring & name, Values & p) {
	std::string t;
	if (!read_text (preset_path (name), t)) return false;
	parse_preset (t, p);
	return true;
}

// ---- UI state --------------------------------------------------------------------------------------------------------------------
const int kIdList = 100, kIdName = 101, kIdSave = 102, kIdDelete = 103, kIdReset = 104, kIdTop = 105, kIdCtl = 200;   // kIdCtl + param id
const UINT_PTR kPollTimer = 1, kSaveTimer = 2;

HWND g_wnd, g_list, g_name, g_btnSave, g_btnDelete, g_btnReset, g_top, g_status, g_listLabel;
HWND g_lab[kNumParams], g_ctl[kNumParams], g_val[kNumParams];
HFONT g_font;
int g_dpi = 96;

std::vector<std::wstring> g_names;       // presets in the list (list index = position + 1; index 0 is "None")
std::wstring g_current;                  // preset in force / being edited ("" = None, editing the draft)
Values g_vals;                           // what the controls show
bool g_loaded = false;                   // first poll done
bool g_dirty = false;                    // control changed, file not yet written
std::wstring g_lastKey;                  // file_key of g_current after our last read / write

int S (int v) { return MulDiv (v, g_dpi, 96); }

void set_status (const std::wstring & t) { SetWindowTextW (g_status, t.c_str ()); }

std::wstring value_text (int id) {
	const double v = snap (id, g_vals.v[id]);
	wchar_t b[48];
	if (id == kHighpass) return L"";                           // the checkbox text says it
	if (id == kMode) return L"Auto follows the output bus";   // as in the XT panel
	if (kDefs[id].step < 1) std::swprintf (b, 48, L"%.1f %ls", v, kDefs[id].units);
	else std::swprintf (b, 48, L"%.0f %ls", v, kDefs[id].units);
	return b;
}

void update_control (int id) {
	const ParamDef & d = kDefs[id];
	const int pos = (int)std::lround ((snap (id, g_vals.v[id]) - d.lo) / d.step);
	if (id == kHighpass) SendMessageW (g_ctl[id], BM_SETCHECK, pos ? BST_CHECKED : BST_UNCHECKED, 0);
	else if (id == kMode) SendMessageW (g_ctl[id], CB_SETCURSEL, pos, 0);
	else SendMessageW (g_ctl[id], TBM_SETPOS, TRUE, pos);
	SetWindowTextW (g_val[id], value_text (id).c_str ());
	std::string n = d.name;
	if (!g_vals.has[id]) n += " *";
	SetWindowTextA (g_lab[id], n.c_str ());
}
void update_all_controls () { for (int i = 0; i < kNumParams; ++i) update_control (i); }

void select_in_list () {
	int sel = 0;
	for (size_t i = 0; i < g_names.size (); ++i) if (lower_w (g_names[i]) == lower_w (g_current)) sel = (int)i + 1;
	SendMessageW (g_list, LB_SETCURSEL, sel, 0);
}

void rebuild_list () {
	SendMessageW (g_list, WM_SETREDRAW, FALSE, 0);
	SendMessageW (g_list, LB_RESETCONTENT, 0, 0);
	SendMessageW (g_list, LB_ADDSTRING, 0, (LPARAM)L"None (manual / config line)");
	for (auto & n : g_names) SendMessageW (g_list, LB_ADDSTRING, 0, (LPARAM)n.c_str ());
	select_in_list ();
	SendMessageW (g_list, WM_SETREDRAW, TRUE, 0);
	InvalidateRect (g_list, nullptr, TRUE);
}

void status_for_current () {
	if (g_current.empty ()) { set_status (L"No preset in force. Controls edit a draft (not applied)."); return; }
	bool partial = false;
	for (int i = 0; i < kNumParams; ++i) if (!g_vals.has[i]) partial = true;
	set_status (L"In force: " + g_current + (partial ? L"   (* = left to host)" : L""));
}

bool save_current () {                                         // writes g_current's file from the controls
	KillTimer (g_wnd, kSaveTimer);
	g_dirty = false;
	if (g_current.empty ()) return true;
	CreateDirectoryW (g_dir.c_str (), nullptr);
	if (!write_text_atomic (preset_path (g_current), format_preset (g_vals))) { set_status (L"Cannot write " + preset_path (g_current)); return false; }
	g_lastKey = file_key (g_current);
	return true;
}

// Makes `name` the preset shown / edited. Does not write active_preset.txt.
void show_preset (const std::wstring & name) {
	g_current = name;
	if (!name.empty ()) {
		Values p;
		if (load_preset (name, p)) g_vals = p;
		else { set_status (L"\"" + name + L"\" has no .preset file"); select_in_list (); g_lastKey = L"missing"; update_all_controls (); return; }
		g_lastKey = file_key (name);
	}
	select_in_list ();
	update_all_controls ();
	status_for_current ();
}

// The user picked an entry in the list.
void choose (int index) {
	if (g_dirty) save_current ();
	const std::wstring name = index <= 0 || (size_t)index > g_names.size () ? std::wstring () : g_names[(size_t)index - 1];
	if (!write_active (name)) { set_status (L"Cannot write " + active_path ()); return; }
	show_preset (name);
}

void poll () {
	std::vector<std::wstring> now = list_presets ();
	if (now != g_names) { g_names = now; rebuild_list (); }
	if (!g_loaded) {
		std::wstring a;
		if (read_active (a)) { g_loaded = true; show_preset (a); }
		return;
	}
	if (g_dirty) return;                                       // do not override edits in progress
	std::wstring a;
	if (!read_active (a)) return;
	if (lower_w (a) != lower_w (g_current)) { show_preset (a); return; }          // changed from outside (panel, shortcut, script)
	if (!g_current.empty ()) {
		const std::wstring k = file_key (g_current);
		if (k != g_lastKey && k != L"missing") show_preset (g_current);           // file edited from outside
	}
}

void on_value_changed (int id) {
	g_vals.has[id] = true;
	update_control (id);
	if (g_current.empty ()) { set_status (L"Draft (not applied). Type a name and press Save as."); return; }
	g_dirty = true;
	SetTimer (g_wnd, kSaveTimer, 200, nullptr);
	status_for_current ();
}

void do_save_as () {
	wchar_t buf[128] = {};
	GetWindowTextW (g_name, buf, 127);
	std::wstring name (buf);
	while (!name.empty () && name.back () == L' ') name.pop_back ();
	while (!name.empty () && name.front () == L' ') name.erase (0, 1);
	if (!valid_name (name)) { set_status (L"Name: letters, digits, space, - and _ only (and not \"none\")"); return; }
	if (g_dirty) save_current ();
	const std::wstring prev = g_current;
	g_current = name;
	if (!save_current ()) { g_current = prev; return; }
	const bool activeOk = write_active (name);
	g_names = list_presets ();
	rebuild_list ();
	SetWindowTextW (g_name, L"");
	set_status (activeOk ? L"Saved and in force: " + name : L"Preset saved, but cannot write " + active_path ());
}

void do_delete () {
	if (g_current.empty ()) { set_status (L"Pick a preset to delete"); return; }
	if (MessageBoxW (g_wnd, (L"Delete preset \"" + g_current + L"\"?").c_str (), L"Upmixer Presets", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
	KillTimer (g_wnd, kSaveTimer);
	g_dirty = false;
	if (!DeleteFileW (preset_path (g_current).c_str ())) { set_status (L"Cannot delete " + g_current); return; }
	const std::wstring gone = g_current;
	write_active (L"");
	g_current.clear ();                                        // the controls keep their values as a draft
	g_names = list_presets ();
	rebuild_list ();
	set_status (L"Deleted: " + gone + L". Controls now edit a draft.");
}

void do_reset () {
	g_vals.defaults ();
	update_all_controls ();
	if (g_current.empty ()) { set_status (L"Draft reset to defaults (not applied)"); return; }
	g_dirty = true;
	SetTimer (g_wnd, kSaveTimer, 200, nullptr);
	set_status (L"Reset to defaults: " + g_current);
}

// ---- window --------------------------------------------------------------------------------------------------------------------
HWND mk (const wchar_t * cls, const wchar_t * text, DWORD style, int x, int y, int w, int h, int id = 0) {
	HWND c = CreateWindowExW (0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, g_wnd, (HMENU)(INT_PTR)id, GetModuleHandleW (nullptr), nullptr);
	SendMessageW (c, WM_SETFONT, (WPARAM)g_font, TRUE);
	return c;
}

void build_ui () {
	const int M = S (12), listW = S (210), colGap = S (20), labW = S (96), sldW = S (150), valW = S (84), rowH = S (34);
	const int colW = labW + sldW + valW;
	const int rightX = M + listW + colGap;
	const int top = M + S (22);
	const int listH = rowH * 9 - S (50);

	g_listLabel = mk (L"STATIC", L"Presets", SS_LEFT, M, M, listW, S (20));
	g_list = mk (L"LISTBOX", L"", WS_TABSTOP | WS_VSCROLL | WS_BORDER | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, M, top, listW, listH, kIdList);
	SendMessageW (g_list, LB_SETITEMHEIGHT, 0, S (28));

	const int nameY = top + listH + S (8);
	g_name = mk (L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, M, nameY, listW, S (28), kIdName);
	SendMessageW (g_name, EM_LIMITTEXT, 64, 0);
	SendMessageW (g_name, EM_SETCUEBANNER, TRUE, (LPARAM)L"New preset name");
	const int btnY = nameY + S (34);
	g_btnSave = mk (L"BUTTON", L"Save as", WS_TABSTOP | BS_PUSHBUTTON, M, btnY, (listW - S (8)) / 2, S (30), kIdSave);
	g_btnDelete = mk (L"BUTTON", L"Delete", WS_TABSTOP | BS_PUSHBUTTON, M + (listW + S (8)) / 2, btnY, (listW - S (8)) / 2, S (30), kIdDelete);

	for (int k = 0; k < 18; ++k) {
		const int id = kOrder[k];
		if (id < 0) continue;
		const int col = k / 9, row = k % 9;
		const int x = rightX + col * (colW + colGap), y = top + row * rowH;
		g_lab[id] = mk (L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE, x, y, labW, rowH - S (4));
		if (id == kHighpass) {
			g_ctl[id] = mk (L"BUTTON", L"On (L/R high-pass at the crossover)", WS_TABSTOP | BS_AUTOCHECKBOX, x + labW, y, sldW + valW, rowH - S (4), kIdCtl + id);
		} else if (id == kMode) {
			g_ctl[id] = mk (L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, x + labW, y, S (80), S (200), kIdCtl + id);
			for (int i = 0; i < 4; ++i) SendMessageW (g_ctl[id], CB_ADDSTRING, 0, (LPARAM)kModeNames[i]);
			SendMessageW (g_ctl[id], CB_SETITEMHEIGHT, (WPARAM)-1, S (22));
		} else {
			g_ctl[id] = mk (TRACKBAR_CLASSW, L"", WS_TABSTOP | TBS_HORZ | TBS_NOTICKS, x + labW, y, sldW, rowH - S (4), kIdCtl + id);
			SendMessageW (g_ctl[id], TBM_SETRANGE, TRUE, MAKELPARAM (0, steps_of (id)));
			SendMessageW (g_ctl[id], TBM_SETLINESIZE, 0, 1);
			SendMessageW (g_ctl[id], TBM_SETPAGESIZE, 0, std::max (1, steps_of (id) / 10));
		}
		if (id == kMode) g_val[id] = mk (L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE, x + labW + S (88), y, sldW + valW - S (88), rowH - S (4));
		else if (id == kHighpass) g_val[id] = mk (L"STATIC", L"", SS_LEFT, x, y, 1, 1);
		else g_val[id] = mk (L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE, x + labW + sldW + S (6), y, valW - S (6), rowH - S (4));
	}

	g_btnReset = mk (L"BUTTON", L"Reset all", WS_TABSTOP | BS_PUSHBUTTON, rightX, btnY, S (120), S (30), kIdReset);
	g_top = mk (L"BUTTON", L"Always on top", WS_TABSTOP | BS_AUTOCHECKBOX, rightX + S (134), btnY, S (130), S (30), kIdTop);
	g_status = mk (L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS, rightX, btnY + S (34), colW * 2 + colGap, S (24));

	RECT r = { 0, 0, rightX + colW * 2 + colGap + M, btnY + S (34) + S (24) + M };
	AdjustWindowRect (&r, (DWORD)GetWindowLongPtrW (g_wnd, GWL_STYLE), FALSE);
	SetWindowPos (g_wnd, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

int param_from_hwnd (HWND h) { for (int i = 0; i < kNumParams; ++i) if (g_ctl[i] == h) return i; return -1; }

LRESULT CALLBACK wndProc (HWND w, UINT m, WPARAM wp, LPARAM lp) {
	switch (m) {
	case WM_HSCROLL: {
		const int id = param_from_hwnd ((HWND)lp);
		if (id >= 0 && id != kHighpass && id != kMode) {
			const int pos = (int)SendMessageW (g_ctl[id], TBM_GETPOS, 0, 0);
			g_vals.v[id] = snap (id, kDefs[id].lo + pos * kDefs[id].step);
			on_value_changed (id);
			return 0;
		}
		break;
	}
	case WM_COMMAND: {
		const int id = LOWORD (wp), code = HIWORD (wp);
		if (id == kIdList && code == LBN_SELCHANGE) { choose ((int)SendMessageW (g_list, LB_GETCURSEL, 0, 0)); return 0; }
		if (id == kIdSave && code == BN_CLICKED) { do_save_as (); return 0; }
		if (id == kIdDelete && code == BN_CLICKED) { do_delete (); return 0; }
		if (id == kIdReset && code == BN_CLICKED) { do_reset (); return 0; }
		if (id == kIdTop && code == BN_CLICKED) {
			const bool on = SendMessageW (g_top, BM_GETCHECK, 0, 0) == BST_CHECKED;
			SetWindowPos (w, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
			return 0;
		}
		if (id == kIdCtl + kMode && code == CBN_SELCHANGE) {
			const int pos = (int)SendMessageW (g_ctl[kMode], CB_GETCURSEL, 0, 0);
			if (pos >= 0) { g_vals.v[kMode] = pos; on_value_changed (kMode); }
			return 0;
		}
		if (id == kIdCtl + kHighpass && code == BN_CLICKED) {
			g_vals.v[kHighpass] = SendMessageW (g_ctl[kHighpass], BM_GETCHECK, 0, 0) == BST_CHECKED ? 1 : 0;
			on_value_changed (kHighpass);
			return 0;
		}
		break;
	}
	case WM_TIMER:
		if (wp == kPollTimer) { poll (); return 0; }
		if (wp == kSaveTimer) { if (g_dirty) save_current (); else KillTimer (w, kSaveTimer); return 0; }
		break;
	case WM_CLOSE:
		if (g_dirty) save_current ();
		DestroyWindow (w);
		return 0;
	case WM_DESTROY:
		KillTimer (w, kPollTimer);
		PostQuitMessage (0);
		return 0;
	}
	return DefWindowProcW (w, m, wp, lp);
}

} // namespace

int WINAPI wWinMain (HINSTANCE inst, HINSTANCE, PWSTR, int show) {
	SetProcessDPIAware ();
	{ HDC dc = GetDC (nullptr); g_dpi = GetDeviceCaps (dc, LOGPIXELSX); ReleaseDC (nullptr, dc); }
	INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_BAR_CLASSES };
	InitCommonControlsEx (&icc);

	int argc = 0;
	wchar_t ** argv = CommandLineToArgvW (GetCommandLineW (), &argc);
	// Command line:  [folder]   or   /set <name|none> [folder]
	std::wstring folder, setName;
	bool doSet = false;
	for (int i = 1; i < argc; ++i) {
		const std::wstring a = argv[i];
		if ((a == L"/set" || a == L"-set" || a == L"--set") && i + 1 < argc) { doSet = true; setName = argv[++i]; }
		else if (!a.empty () && a[0] != L'/' && folder.empty ()) folder = a;
	}
	if (argv) LocalFree (argv);
	g_dir = find_presets_dir (folder);

	if (doSet) {                                               // headless: switch and exit
		const bool none = lower_w (setName) == L"none";
		std::wstring err;
		if (!none && !valid_name (setName)) err = L"\"" + setName + L"\" is not a valid preset name.";
		else if (!none && GetFileAttributesW (preset_path (setName).c_str ()) == INVALID_FILE_ATTRIBUTES) err = L"There is no preset \"" + setName + L"\" in\n" + g_dir;
		else if (!write_active (none ? std::wstring () : setName)) err = L"Cannot write " + active_path ();
		if (!err.empty ()) { MessageBoxW (nullptr, err.c_str (), L"Upmixer Presets", MB_ICONWARNING); return 1; }
		return 0;
	}

	NONCLIENTMETRICSW ncm = {}; ncm.cbSize = sizeof ncm;
	SystemParametersInfoW (SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
	LOGFONTW lf = ncm.lfMessageFont;                           // Segoe UI 9 pt regular, like the XT panel
	wcscpy_s (lf.lfFaceName, L"Segoe UI");
	lf.lfHeight = -MulDiv (9, g_dpi, 72); lf.lfWidth = 0; lf.lfWeight = FW_NORMAL;
	g_font = CreateFontIndirectW (&lf);
	if (!g_font) g_font = CreateFontIndirectW (&ncm.lfMessageFont);

	WNDCLASSW wc = {};
	wc.lpfnWndProc = wndProc; wc.hInstance = inst; wc.lpszClassName = L"StereoUpmixerPresetManager";
	wc.hCursor = LoadCursorW (nullptr, IDC_ARROW);
	wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
	wc.hIcon = (HICON)LoadImageW (inst, MAKEINTRESOURCEW (1), IMAGE_ICON, GetSystemMetrics (SM_CXICON), GetSystemMetrics (SM_CYICON), LR_SHARED);
	if (!wc.hIcon) wc.hIcon = LoadIconW (nullptr, IDI_APPLICATION);
	RegisterClassW (&wc);

	g_wnd = CreateWindowExW (0, wc.lpszClassName, L"Stereo Upmixer Presets", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
	                         CW_USEDEFAULT, CW_USEDEFAULT, S (900), S (420), nullptr, nullptr, inst, nullptr);
	if (HICON small = (HICON)LoadImageW (inst, MAKEINTRESOURCEW (1), IMAGE_ICON, GetSystemMetrics (SM_CXSMICON), GetSystemMetrics (SM_CYSMICON), LR_SHARED))
		SendMessageW (g_wnd, WM_SETICON, ICON_SMALL, (LPARAM)small);
	build_ui ();
	g_vals.defaults ();
	update_all_controls ();

	if (!dir_exists (g_dir)) {
		MessageBoxW (nullptr, (L"Presets folder not found:\n" + g_dir + L"\n\nPut PresetSwitcher.exe in the StereoUpmixer_presets folder, or pass the folder as an argument.\nThe folder is created when you save a preset.").c_str (),
		             L"Upmixer Presets", MB_ICONWARNING);
	}

	g_names = list_presets ();
	rebuild_list ();                                           // poll () only rebuilds on a change, so the "None" row needs this
	poll ();
	SetTimer (g_wnd, kPollTimer, 500, nullptr);
	ShowWindow (g_wnd, show);
	UpdateWindow (g_wnd);

	MSG msg;
	while (GetMessageW (&msg, nullptr, 0, 0) > 0) {
		if (!IsDialogMessageW (g_wnd, &msg)) { TranslateMessage (&msg); DispatchMessageW (&msg); }
	}
	return (int)msg.wParam;
}
