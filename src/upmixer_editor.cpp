#include "upmixer_editor.h"
#include "upmixer_params.h"
#include "upmixer_presets.h"

#if SMTG_OS_WINDOWS

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commctrl.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#ifdef _MSC_VER



#endif

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace stereo_upmixer_vst {

namespace {
const wchar_t * kClassName = L"StereoUpmixerEditorWnd";
const UINT_PTR kTimerId = 1;
const int kBtnDefaults = 9000;
const int kPresetCombo = 9001, kBtnSave = 9002, kBtnDelete = 9003, kNameEdit = 9004;
const int kCtlBase = 1000;          // control id = kCtlBase + param id

// ---- Panel size -------------------------------------------------------------------------------------------
// kUserScale makes the whole panel bigger or smaller (1.0 = original size, 1.5 = 50 % larger, 2.0 = double).
// On top of that the panel follows the Windows display scaling (DPI) automatically.
// To change it without rebuilding, put a number (0.5 - 3.0) in  StereoUpmixer_presets\panel_scale.txt  and reopen the panel.
const double kUserScale = 1.0;
// -----------------------------------------------------------------------------------------------------------
double gScale = 1.0;
int kLabelW = 90, kSliderW = 210, kValueW = 78, kRowH = 28, kGap = 8, kMargin = 12, kColW = 0;
int kModeW = 110, kBtnW = 130, kBtnH = 26;
int S (int v) { return (int)std::lround (v * gScale); }
double loadUserScale () {
	std::string t;
	if (read_text (presets_dir () + L"\\panel_scale.txt", t)) {
		const double d = std::atof (trim_ascii (t).c_str ());
		if (d >= 0.5 && d <= 3.0) return d;
	}
	return kUserScale;
}
void initMetrics () {
	int dpi = 96;
	if (HDC dc = GetDC (nullptr)) { dpi = GetDeviceCaps (dc, LOGPIXELSX); ReleaseDC (nullptr, dc); }
	gScale = loadUserScale () * (dpi > 96 ? dpi / 96.0 : 1.0);
	kLabelW = S (90); kSliderW = S (210); kValueW = S (78); kRowH = S (28); kGap = S (8); kMargin = S (12);
	kModeW = S (110); kBtnW = S (130); kBtnH = S (26);
	kColW = kLabelW + kSliderW + kValueW + kGap * 2;
}
const int kRows = 9;

// Two columns of up to nine rows (-1 = empty).
const int kLayout[2][kRows] = {
	{ kMode, kFront, kCenter, kSide, kRear, kLfe, kCrossover, kHighpass, kBassFeed },
	{ kFocus, kAmount, kCenterFocus, kLowCut, kHighCut, kRearShare, kRearDelay, kSeparation, -1 },
};
} // namespace

struct UpmixerEditor::Impl {
	EditController * controller {nullptr};
	HWND wnd {nullptr};
	HWND ctl[kNumParams] {};
	HWND val[kNumParams] {};
	HFONT font {nullptr};
	bool updating {false};
	// presets
	HWND presetCombo {nullptr}, nameEdit {nullptr}, status {nullptr};
	std::wstring activeName;                      // preset in force ("" = manual)
	std::wstring lastSeen {L"\x1"};               // last content of active_preset.txt that was handled (sentinel = not yet)
	std::vector<std::wstring> names;
	int tick {0};
	static bool classRegistered;

	static int width () { return kMargin * 2 + kColW * 2 + kMargin; }
	static int height () { return kMargin * 2 + kRows * kRowH + kBtnH + kGap + kBtnH + kMargin * 2; }

	static int toPos (int id, double norm) { return (int)std::lround (norm * param_steps (id)); }
	static double toNorm (int id, int pos) { const int s = param_steps (id); return s > 0 ? (double)pos / s : 0.0; }

	void setValueText (int id, double norm) {
		if (id == kMode || id == kHighpass) return;
		String128 s {};
		if (controller->getParamStringByValue ((ParamID)id, norm, s) != kResultOk) return;
		wchar_t buf[160];
		int n = 0;
		for (; n < 127 && s[n]; ++n) buf[n] = (wchar_t)s[n];
		const char * u = param_def (id).units;
		if (u && *u) { buf[n++] = L' '; for (; *u && n < 158; ++u) buf[n++] = (wchar_t)*u; }
		buf[n] = 0;
		SetWindowTextW (val[id], buf);
	}

	// Host/automation -> controls
	void syncFromController () {
		updating = true;
		for (int id = 0; id < kNumParams; ++id) {
			if (!ctl[id]) continue;
			const double norm = controller->getParamNormalized ((ParamID)id);
			if (id == kMode) {
				const int idx = toPos (id, norm);
				if ((int)SendMessageW (ctl[id], CB_GETCURSEL, 0, 0) != idx) SendMessageW (ctl[id], CB_SETCURSEL, idx, 0);
			} else if (id == kHighpass) {
				const int on = norm >= 0.5 ? BST_CHECKED : BST_UNCHECKED;
				if ((int)SendMessageW (ctl[id], BM_GETCHECK, 0, 0) != on) SendMessageW (ctl[id], BM_SETCHECK, on, 0);
			} else {
				const int pos = toPos (id, norm);
				if ((int)SendMessageW (ctl[id], TBM_GETPOS, 0, 0) != pos) SendMessageW (ctl[id], TBM_SETPOS, TRUE, pos);
				setValueText (id, norm);
			}
		}
		updating = false;
	}

	// Controls -> host
	void pushValue (int id, double norm) {
		controller->beginEdit ((ParamID)id);
		controller->setParamNormalized ((ParamID)id, norm);
		controller->performEdit ((ParamID)id, norm);
		controller->endEdit ((ParamID)id);
		if (id != kMode && id != kHighpass) setValueText (id, norm);
	}

	void setStatus (const std::wstring & t) { if (status) SetWindowTextW (status, t.c_str ()); }

	void refreshList () {
		names = list_presets ();
		SendMessageW (presetCombo, CB_RESETCONTENT, 0, 0);
		SendMessageW (presetCombo, CB_ADDSTRING, 0, (LPARAM)L"(manual)");
		for (size_t i = 0; i < names.size (); ++i) SendMessageW (presetCombo, CB_ADDSTRING, 0, (LPARAM)names[i].c_str ());
		selectActiveInList ();
	}

	void selectActiveInList () {
		int sel = 0;
		for (size_t i = 0; i < names.size (); ++i) if (names[i] == activeName) sel = (int)i + 1;
		SendMessageW (presetCombo, CB_SETCURSEL, sel, 0);
	}

	// Applies a preset's values to the panel / host parameters (the processor applies the same file on its own).
	void applyPreset (const std::wstring & name) {
		Preset p;
		if (!load_preset (name, p)) { setStatus (L"Cannot read preset " + name); return; }
		for (int id = 0; id < kNumParams; ++id) if (p.has[id]) pushValue (id, norm_from_plain (id, p.v[id]));
		syncFromController ();
		activeName = name;
		selectActiveInList ();
		setStatus (L"Preset in force: " + name);
	}

	// A change made by hand takes the preset out of force (the processor then follows the host parameters again).
	void userEdited () {
		if (activeName.empty ()) return;
		write_active (L"");
		lastSeen.clear ();
		activeName.clear ();
		selectActiveInList ();
		setStatus (L"Manual settings (preset released)");
	}

	// Follows active_preset.txt, so a shortcut that switches presets is reflected here.
	void pollPresets () {
		if (names != list_presets ()) refreshList ();
		std::wstring n;
		if (!read_active (n)) return;
		if (n == lastSeen) return;
		lastSeen = n;
		if (n.empty ()) { activeName.clear (); selectActiveInList (); setStatus (L"Manual settings"); }
		else applyPreset (n);
	}

	void onPresetPicked () {
		const int idx = (int)SendMessageW (presetCombo, CB_GETCURSEL, 0, 0);
		if (idx < 0) return;
		if (idx == 0) {
			write_active (L"");
			lastSeen.clear (); activeName.clear ();
			setStatus (L"Manual settings");
			return;
		}
		const std::wstring name = names[(size_t)idx - 1];
		write_active (name);
		lastSeen = name;
		applyPreset (name);
		SetWindowTextW (nameEdit, name.c_str ());
	}

	void onSave () {
		wchar_t buf[80] = {};
		GetWindowTextW (nameEdit, buf, 79);
		std::wstring name (buf);
		while (!name.empty () && name.back () == L' ') name.pop_back ();
		while (!name.empty () && name.front () == L' ') name.erase (0, 1);
		if (name.empty ()) name = activeName;
		if (name.empty ()) { setStatus (L"Type a name, then press Save as"); return; }
		if (!valid_name (name)) { setStatus (L"Name: letters, digits, space, - and _ only (and not \"none\")"); return; }
		double plain[kNumParams];
		for (int id = 0; id < kNumParams; ++id) plain[id] = plain_from_norm (id, controller->getParamNormalized ((ParamID)id));
		CreateDirectoryW (presets_dir ().c_str (), nullptr);
		if (!write_text_atomic (preset_path (name), format_preset (plain))) { setStatus (L"Cannot write to " + presets_dir ()); return; }
		write_active (name);
		lastSeen = name; activeName = name;
		refreshList ();
		setStatus (L"Saved preset: " + name);
	}

	void onDelete () {
		const int idx = (int)SendMessageW (presetCombo, CB_GETCURSEL, 0, 0);
		if (idx <= 0) { setStatus (L"Pick a preset to delete"); return; }
		const std::wstring name = names[(size_t)idx - 1];
		if (!DeleteFileW (preset_path (name).c_str ())) { setStatus (L"Cannot delete " + name); return; }
		if (activeName == name) { write_active (L""); lastSeen.clear (); activeName.clear (); }
		refreshList ();
		setStatus (L"Deleted preset: " + name);
	}

	void resetAll () {
		userEdited ();
		for (int id = 0; id < kNumParams; ++id) pushValue (id, norm_from_plain (id, param_def (id).def));
		syncFromController ();
	}

	void onSlider (HWND h) {
		if (updating) return;
		for (int id = 0; id < kNumParams; ++id)
			if (ctl[id] == h && id != kMode && id != kHighpass) {
				userEdited ();
				pushValue (id, toNorm (id, (int)SendMessageW (h, TBM_GETPOS, 0, 0)));
				return;
			}
	}

	void create (HWND parent);

	static LRESULT CALLBACK wndProc (HWND h, UINT m, WPARAM w, LPARAM l) {
		Impl * self = (Impl *)GetWindowLongPtrW (h, GWLP_USERDATA);
		switch (m) {
		case WM_NCCREATE:
			SetWindowLongPtrW (h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW *)l)->lpCreateParams);
			break;
		case WM_HSCROLL:
			if (self) self->onSlider ((HWND)l);
			return 0;
		case WM_COMMAND:
			if (!self || self->updating) break;
			if (LOWORD (w) == kBtnDefaults && HIWORD (w) == BN_CLICKED) { self->resetAll (); return 0; }
			if (LOWORD (w) == kBtnSave && HIWORD (w) == BN_CLICKED) { self->onSave (); return 0; }
			if (LOWORD (w) == kBtnDelete && HIWORD (w) == BN_CLICKED) { self->onDelete (); return 0; }
			if (LOWORD (w) == kPresetCombo && HIWORD (w) == CBN_SELCHANGE) { self->onPresetPicked (); return 0; }
			if (LOWORD (w) == kCtlBase + kMode && HIWORD (w) == CBN_SELCHANGE) {
				const int idx = (int)SendMessageW (self->ctl[kMode], CB_GETCURSEL, 0, 0);
				if (idx >= 0) { self->userEdited (); self->pushValue (kMode, toNorm (kMode, idx)); }
				return 0;
			}
			if (LOWORD (w) == kCtlBase + kHighpass && HIWORD (w) == BN_CLICKED) {
				const bool on = SendMessageW (self->ctl[kHighpass], BM_GETCHECK, 0, 0) == BST_CHECKED;
				self->userEdited ();
				self->pushValue (kHighpass, on ? 1.0 : 0.0);
				return 0;
			}
			break;
		case WM_TIMER:
			if (self && w == kTimerId) {
				self->syncFromController ();                          // follows host automation / preset changes
				if (++self->tick % 5 == 0) self->pollPresets ();      // once a second
			}
			return 0;
		case WM_CTLCOLORSTATIC: {
			HDC dc = (HDC)w;
			SetBkMode (dc, TRANSPARENT);
			return (LRESULT)GetSysColorBrush (COLOR_BTNFACE);
		}
		case WM_ERASEBKGND: {
			RECT rc; GetClientRect (h, &rc);
			FillRect ((HDC)w, &rc, GetSysColorBrush (COLOR_BTNFACE));
			return 1;
		}
		}
		return DefWindowProcW (h, m, w, l);
	}
};
bool UpmixerEditor::Impl::classRegistered = false;

static HINSTANCE moduleHandle () {
	HMODULE m = nullptr;
	GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
	                    (LPCWSTR)&moduleHandle, &m);
	return (HINSTANCE)m;
}

void UpmixerEditor::Impl::create (HWND parent) {
	HINSTANCE inst = moduleHandle ();
	if (!classRegistered) {
		INITCOMMONCONTROLSEX icc { sizeof (icc), ICC_BAR_CLASSES };
		InitCommonControlsEx (&icc);
		WNDCLASSW wc {};
		wc.lpfnWndProc = &Impl::wndProc;
		wc.hInstance = inst;
		wc.hCursor = LoadCursorW (nullptr, IDC_ARROW);
		wc.lpszClassName = kClassName;
		RegisterClassW (&wc);   // already-registered is fine
		classRegistered = true;
	}
	{
		// 12 px = 9 pt at 96 dpi, the size the layout metrics were designed for. gScale already contains the DPI factor, so the
		// system font (whose height is already DPI-scaled) must not be used here: that scaled the text twice.
		LOGFONTW lf {};
		wcscpy (lf.lfFaceName, L"Segoe UI");
		lf.lfHeight = -(LONG)std::lround (12 * gScale);
		lf.lfWeight = FW_NORMAL;
		lf.lfCharSet = DEFAULT_CHARSET;
		lf.lfQuality = CLEARTYPE_QUALITY;
		font = CreateFontIndirectW (&lf);
		if (!font) font = (HFONT)GetStockObject (DEFAULT_GUI_FONT);
	}
	wnd = CreateWindowExW (0, kClassName, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, width (), height (),
	                       parent, nullptr, inst, this);
	if (!wnd) return;

	auto setFont = [&] (HWND h) { SendMessageW (h, WM_SETFONT, (WPARAM)font, TRUE); };
	for (int col = 0; col < 2; ++col) {
		for (int row = 0; row < kRows; ++row) {
			const int id = kLayout[col][row];
			if (id < 0) continue;
			const int x = kMargin + col * (kColW + kMargin);
			const int y = kMargin + row * kRowH;
			wchar_t name[64] = {};
			for (int i = 0; param_def (id).name[i] && i < 63; ++i) name[i] = (wchar_t)param_def (id).name[i];

			HWND lab = CreateWindowExW (0, L"STATIC", name, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
			                            x, y, kLabelW, kRowH - 4, wnd, nullptr, inst, nullptr);
			setFont (lab);
			const int cx = x + kLabelW + kGap;
			if (id == kMode) {
				ctl[id] = CreateWindowExW (0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
				                           cx, y, kModeW, kRowH * 6, wnd, (HMENU)(INT_PTR)(kCtlBase + id), inst, nullptr);
				const wchar_t * items[] = { L"Auto", L"2.1", L"5.1", L"7.1" };
				for (auto * it : items) SendMessageW (ctl[id], CB_ADDSTRING, 0, (LPARAM)it);
				val[id] = CreateWindowExW (0, L"STATIC", L"Auto follows the output bus", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
				                           cx + kModeW + kGap, y, kSliderW + kValueW - kModeW - kGap, kRowH - 4, wnd, nullptr, inst, nullptr);
				setFont (val[id]);
			} else if (id == kHighpass) {
				ctl[id] = CreateWindowExW (0, L"BUTTON", L"On (L/R high-pass at the crossover)", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
				                           cx, y, kSliderW + kValueW, kRowH - 4, wnd, (HMENU)(INT_PTR)(kCtlBase + id), inst, nullptr);
			} else {
				ctl[id] = CreateWindowExW (0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS,
				                           cx, y, kSliderW, kRowH - 2, wnd, (HMENU)(INT_PTR)(kCtlBase + id), inst, nullptr);
				SendMessageW (ctl[id], TBM_SETRANGE, TRUE, MAKELONG (0, param_steps (id)));
				SendMessageW (ctl[id], TBM_SETPAGESIZE, 0, std::max (1, param_steps (id) / 10));
				val[id] = CreateWindowExW (0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
				                           cx + kSliderW + kGap, y, kValueW, kRowH - 4, wnd, nullptr, inst, nullptr);
				setFont (val[id]);
			}
			setFont (ctl[id]);
		}
	}
	HWND btn = CreateWindowExW (0, L"BUTTON", L"Reset to defaults", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
	                            kMargin, kMargin * 2 + kRows * kRowH, kBtnW, kBtnH, wnd, (HMENU)(INT_PTR)kBtnDefaults, inst, nullptr);
		setFont (btn);
	status = CreateWindowExW (0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
	                          kMargin + kBtnW + kGap * 2, kMargin * 2 + kRows * kRowH, width () - (kMargin + kBtnW + kGap * 2) - kMargin, kBtnH, wnd, nullptr, inst, nullptr);
	setFont (status);

	// Preset row: [Preset: <drop-down>] [Delete] [<name>] [Save as]
	{
		const int y = kMargin * 2 + kRows * kRowH + kBtnH + kGap;
		const int bw = S (80), ew = S (170);
		int x = kMargin;
		HWND lab = CreateWindowExW (0, L"STATIC", L"Preset", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE, x, y, kLabelW, kBtnH, wnd, nullptr, inst, nullptr);
		setFont (lab);
		x += kLabelW + kGap;
		presetCombo = CreateWindowExW (0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
		                               x, y, kSliderW, kRowH * 8, wnd, (HMENU)(INT_PTR)kPresetCombo, inst, nullptr);
		setFont (presetCombo);
		x += kSliderW + kGap;
		HWND del = CreateWindowExW (0, L"BUTTON", L"Delete", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, x, y, bw, kBtnH, wnd, (HMENU)(INT_PTR)kBtnDelete, inst, nullptr);
		setFont (del);
		x += bw + kGap * 2;
		nameEdit = CreateWindowExW (WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, x, y, ew, kBtnH, wnd, (HMENU)(INT_PTR)kNameEdit, inst, nullptr);
		SendMessageW (nameEdit, EM_LIMITTEXT, 64, 0);
		setFont (nameEdit);
		x += ew + kGap;
		HWND save = CreateWindowExW (0, L"BUTTON", L"Save as", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, x, y, bw, kBtnH, wnd, (HMENU)(INT_PTR)kBtnSave, inst, nullptr);
		setFont (save);
		lastSeen = L"\x1";                                                 // makes the first poll show / apply the preset that is in force
		tick = 0;
		refreshList ();
		pollPresets ();
	}

	syncFromController ();
	SetTimer (wnd, kTimerId, 200, nullptr);
}

UpmixerEditor::UpmixerEditor (EditController * c) : EditorView (c) {
	initMetrics ();
	rect = ViewRect (0, 0, Impl::width (), Impl::height ());
	impl_ = new Impl;
	impl_->controller = c;
}

UpmixerEditor::~UpmixerEditor () { delete impl_; }

tresult PLUGIN_API UpmixerEditor::isPlatformTypeSupported (FIDString type) {
	return FIDStringsEqual (type, kPlatformTypeHWND) ? kResultTrue : kResultFalse;
}

void UpmixerEditor::attachedToParent () {
	impl_->create ((HWND)systemWindow);
}

void UpmixerEditor::removedFromParent () {
	if (impl_->wnd) {
		KillTimer (impl_->wnd, kTimerId);
		DestroyWindow (impl_->wnd);
		impl_->wnd = nullptr;
	}
	if (impl_->font && impl_->font != GetStockObject (DEFAULT_GUI_FONT)) DeleteObject (impl_->font);
	impl_->font = nullptr;
	for (int i = 0; i < kNumParams; ++i) { impl_->ctl[i] = nullptr; impl_->val[i] = nullptr; }
	impl_->presetCombo = impl_->nameEdit = impl_->status = nullptr;
}

} // namespace stereo_upmixer_vst

#else  // not Windows: no editor
namespace stereo_upmixer_vst {
UpmixerEditor::UpmixerEditor (Steinberg::Vst::EditController * c) : EditorView (c) {}
UpmixerEditor::~UpmixerEditor () {}
Steinberg::tresult PLUGIN_API UpmixerEditor::isPlatformTypeSupported (Steinberg::FIDString) { return Steinberg::kResultFalse; }
void UpmixerEditor::attachedToParent () {}
void UpmixerEditor::removedFromParent () {}
}
#endif
