// SteamLinkTwoPass: a SteamVR driver (driver_steamlink_twopass.dll) that turns on NVENC two-pass rate control
// (quarter-resolution first pass) for Steam Link's HEVC stream. Nothing else: the picture, its size, the bitrate
// and everything on the headset stay Steam Link's own. NVIDIA GPUs only (it hooks NVENC). See README.md.
// SPDX-License-Identifier: MIT
//
// CREDITS: this is the two-pass switch of RuBi by Minty245 (https://github.com/Minty245/RuBi, MIT), taken out on
// its own. Derived from RuBi's pc/driver/rubi.cpp at commit 6bc3b40: its log, its import patching of
// driver_vrlink.dll and its two-pass switch. Everything else RuBi does (full colour 4:4:4 / 4:2:2 for the Steam
// Frame, bitrate multiplier, adaptive quantisation, presets, pacing patches, settings app, headset part) is left
// out. RuBi's licence: third_party/RUBI_LICENSE.txt. See CREDITS.md.
//
// How: when driver_vrlink.dll is loaded in vrserver, its imports of GetProcAddress / NvEncodeAPICreateInstance are
// pointed at this file, so the NVENC function list Steam Link receives has our nvEncInitializeEncoder and
// nvEncReconfigureEncoder in it. Both pass Steam Link's parameters on with multiPass set. Only memory of the
// running vrserver is changed, never a file; closing SteamVR undoes it.
//
// Setting: %LOCALAPPDATA%\SteamLinkTwoPass\twopass.txt, one line "two_pass=1" (default when the file is missing)
//          or "two_pass=0". Read when a stream starts (NVENC may refuse a rate-control change mid-stream).
// Off switch: an empty file %TEMP%\steamlink_twopass_off (checked when SteamVR starts): the driver hooks nothing.
// Log: %LOCALAPPDATA%\SteamLinkTwoPass\logs\twopass.log
// Stays out while RuBi or Steam Link Pyrowave is loaded in vrserver (they hook the same encoder).

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <mutex>
#include <set>

#include "nvEncodeAPI.h"
#include "openvr_driver.h"

#ifndef TWOPASS_VERSION
#define TWOPASS_VERSION "dev"
#endif

// ---------------------------------------------------------------------------------------------------------------
// Log
// ---------------------------------------------------------------------------------------------------------------
static std::mutex g_log_mutex;
static HANDLE g_log_file = INVALID_HANDLE_VALUE;

// %LOCALAPPDATA%\SteamLinkTwoPass<tail> into path (MAX_PATH wide chars); false if it does not fit.
static bool data_path(wchar_t *path, const wchar_t *tail)
{
	DWORD l = GetEnvironmentVariableW(L"LOCALAPPDATA", path, MAX_PATH);
	if (!l || l + wcslen(L"\\SteamLinkTwoPass") + wcslen(tail) >= MAX_PATH) return false;
	wcscat(path, L"\\SteamLinkTwoPass");
	wcscat(path, tail);
	return true;
}

static void say(const char *fmt, ...)
{
	char buf[600];
	SYSTEMTIME st;
	GetLocalTime(&st);
	int n = snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d.%03d ", st.wYear, st.wMonth, st.wDay, st.wHour,
	                 st.wMinute, st.wSecond, st.wMilliseconds);
	va_list ap;
	va_start(ap, fmt);
	n += vsnprintf(buf + n, sizeof(buf) - n - 2, fmt, ap);
	va_end(ap);
	if (n > (int)sizeof(buf) - 3) n = sizeof(buf) - 3;
	buf[n++] = '\r';
	buf[n++] = '\n';
	std::lock_guard<std::mutex> lk(g_log_mutex);
	if (g_log_file == INVALID_HANDLE_VALUE) {
		wchar_t dir[MAX_PATH];
		if (!data_path(dir, L"")) return;
		CreateDirectoryW(dir, nullptr);
		if (!data_path(dir, L"\\logs")) return;
		CreateDirectoryW(dir, nullptr);
		if (!data_path(dir, L"\\logs\\twopass.log")) return;
		g_log_file = CreateFileW(dir, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
		                         FILE_ATTRIBUTE_NORMAL, nullptr);
		if (g_log_file == INVALID_HANDLE_VALUE) return;
	}
	DWORD w = 0;
	WriteFile(g_log_file, buf, (DWORD)n, &w, nullptr);
}

// ---------------------------------------------------------------------------------------------------------------
// Setting and off switch
// ---------------------------------------------------------------------------------------------------------------
static bool off_switch()
{
	char path[MAX_PATH + 32];
	DWORD n = GetTempPathA(MAX_PATH, path);
	if (!n || n >= MAX_PATH) return false;
	strcat(path, "steamlink_twopass_off");
	return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

// two_pass from twopass.txt; on when the file or the line is missing.
static bool want_two_pass()
{
	wchar_t path[MAX_PATH];
	if (!data_path(path, L"\\twopass.txt")) return true;
	FILE *f = _wfopen(path, L"rb");
	if (!f) return true;
	bool on = true;
	char line[128];
	while (fgets(line, sizeof(line), f)) {
		const char *p = line;
		while (*p == ' ' || *p == '\t') p++;
		if (strncmp(p, "two_pass", 8) != 0) continue;
		p += 8;
		while (*p == ' ' || *p == '\t') p++;
		if (*p != '=') continue;
		on = atoi(p + 1) != 0;
	}
	fclose(f);
	return on;
}

static bool other_hook_loaded()
{
	return GetModuleHandleW(L"driver_rubi.dll") || GetModuleHandleW(L"driver_mrr_twopass.dll") || GetModuleHandleW(L"driver_slfc.dll") ||
	       GetModuleHandleW(L"SteamFramePyrowaveBackend.dll");
}

// ---------------------------------------------------------------------------------------------------------------
// NVENC hooks
// ---------------------------------------------------------------------------------------------------------------
static std::atomic<FARPROC> g_orig_create{nullptr}, g_orig_gpa{nullptr};
static PNVENCINITIALIZEENCODER g_init;
static PNVENCRECONFIGUREENCODER g_reconf;
static PNVENCGETLASTERROR g_lasterr;
static std::atomic<bool> g_active{false};
// Latched at stream start: two-pass is on for this encoder session, on every config that goes to it.
static void *g_session = nullptr;

static bool is_hevc(const NV_ENC_INITIALIZE_PARAMS &ip)
{
	return memcmp(&ip.encodeGUID, &NV_ENC_CODEC_HEVC_GUID, sizeof(GUID)) == 0;
}

// Steam Link's parameters with two-pass on, as a copy (theirs stay untouched). False if there is nothing to change.
static bool with_two_pass(NV_ENC_INITIALIZE_PARAMS &ip, NV_ENC_CONFIG &store)
{
	if (!ip.encodeConfig || !is_hevc(ip)) return false;
	store = *ip.encodeConfig;
	store.rcParams.multiPass = NV_ENC_TWO_PASS_QUARTER_RESOLUTION;
	ip.encodeConfig = &store;
	return true;
}

static NVENCSTATUS NVENCAPI hook_Init(void *encoder, NV_ENC_INITIALIZE_PARAMS *ip)
{
	g_session = nullptr;
	if (!g_active.load() || !ip || ip->version != NV_ENC_INITIALIZE_PARAMS_VER) return g_init(encoder, ip);
	const bool want = want_two_pass();
	say("stream start: %s %ux%u, two-pass setting %s", is_hevc(*ip) ? "HEVC" : "not HEVC", ip->encodeWidth,
	    ip->encodeHeight, want ? "on" : "off");
	if (want) {
		static NV_ENC_CONFIG cfg;
		NV_ENC_INITIALIZE_PARAMS q = *ip;
		if (!with_two_pass(q, cfg)) {
			say("  left as Steam Link's own (%s)", is_hevc(*ip) ? "Steam Link gave no encoder config" : "two-pass is for HEVC streams only");
		} else {
			NVENCSTATUS r = g_init(encoder, &q);
			if (r == NV_ENC_SUCCESS) {
				g_session = encoder;
				say("  two-pass (quarter resolution) is on for this stream");
				return r;
			}
			say("  NVENC refused two-pass (%d: %s): Steam Link's own settings for this stream", (int)r,
			    g_lasterr ? g_lasterr(encoder) : "?");
		}
	}
	return g_init(encoder, ip);
}

// Steam Link reconfigures the encoder on nearly every frame (bitrate, frame rate) with its own config: two-pass has
// to be put on each of them, or the first reconfigure would switch it off again.
static NVENCSTATUS NVENCAPI hook_Reconfigure(void *encoder, NV_ENC_RECONFIGURE_PARAMS *p)
{
	if (!g_session || g_session != encoder || !p || p->version != NV_ENC_RECONFIGURE_PARAMS_VER) return g_reconf(encoder, p);
	static NV_ENC_CONFIG cfg;
	NV_ENC_RECONFIGURE_PARAMS q = *p;
	if (!with_two_pass(q.reInitEncodeParams, cfg)) return g_reconf(encoder, p);
	NVENCSTATUS r = g_reconf(encoder, &q);
	if (r == NV_ENC_SUCCESS) return r;
	// Refused with two-pass: once more exactly as Steam Link sent it. If that works, two-pass was the reason and
	// stays off for the rest of this stream; if not, the failure is Steam Link's to handle as always.
	char err[160];
	snprintf(err, sizeof(err), "%s", g_lasterr ? g_lasterr(encoder) : "?");
	NVENCSTATUS r2 = g_reconf(encoder, p);
	if (r2 == NV_ENC_SUCCESS) {
		g_session = nullptr;
		say("NVENC refused a reconfigure with two-pass (%d: %s): two-pass off for the rest of this stream", (int)r, err);
	}
	return r2;
}

template <typename F> static void swap_entry(F &slot, F &orig, F hook)
{
	if (!slot || slot == hook) return;
	orig = slot;
	DWORD old = 0;
	if (!VirtualProtect(&slot, sizeof(void *), PAGE_READWRITE, &old)) return;
	slot = hook;
	VirtualProtect(&slot, sizeof(void *), old, &old);
}

static NVENCSTATUS NVENCAPI hook_CreateInstance(NV_ENCODE_API_FUNCTION_LIST *list)
{
	auto orig = reinterpret_cast<NVENCSTATUS(NVENCAPI *)(NV_ENCODE_API_FUNCTION_LIST *)>(g_orig_create.load());
	if (!orig) return NV_ENC_ERR_INVALID_CALL;
	NVENCSTATUS r = orig(list);
	if (r != NV_ENC_SUCCESS || !list) return r;
	if (other_hook_loaded()) {
		say("RuBi or Steam Link Pyrowave is loaded in SteamVR: staying out (use one of them at a time)");
		return r;
	}
	if (list->version != NV_ENCODE_API_FUNCTION_LIST_VER) {
		say("NVENC function list version 0x%08x (expected 0x%08x): staying out", list->version, NV_ENCODE_API_FUNCTION_LIST_VER);
		return r;
	}
	g_lasterr = list->nvEncGetLastErrorString;
	swap_entry(list->nvEncInitializeEncoder, g_init, (PNVENCINITIALIZEENCODER)hook_Init);
	swap_entry(list->nvEncReconfigureEncoder, g_reconf, (PNVENCRECONFIGUREENCODER)hook_Reconfigure);
	g_active.store(g_init && g_reconf && list->nvEncInitializeEncoder == (PNVENCINITIALIZEENCODER)hook_Init &&
	               list->nvEncReconfigureEncoder == (PNVENCRECONFIGUREENCODER)hook_Reconfigure);
	say("NVENC function list patched (%s)", g_active.load() ? "active" : "INCOMPLETE, inactive");
	return r;
}

static FARPROC WINAPI hook_GetProcAddress(HMODULE m, LPCSTR name)
{
	auto orig = reinterpret_cast<FARPROC(WINAPI *)(HMODULE, LPCSTR)>(g_orig_gpa.load());
	if (!orig) return nullptr;
	FARPROC r = orig(m, name);
	if (r && reinterpret_cast<uintptr_t>(name) > 0xFFFF && strcmp(name, "NvEncodeAPICreateInstance") == 0 &&
	    r != reinterpret_cast<FARPROC>(hook_CreateInstance)) {
		g_orig_create.store(r);
		return reinterpret_cast<FARPROC>(hook_CreateInstance);
	}
	return r;
}

// ---------------------------------------------------------------------------------------------------------------
// Import patching of driver_vrlink.dll
// ---------------------------------------------------------------------------------------------------------------
static bool istarts(const char *s, const char *prefix) { return _strnicmp(s, prefix, strlen(prefix)) == 0; }

template <typename DllFilter>
static int patch_import(HMODULE mod, const char *proc, FARPROC fn, std::atomic<FARPROC> *orig_out, DllFilter dll_ok)
{
	auto base = reinterpret_cast<uint8_t *>(mod);
	auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
	if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
	auto nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
	if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
	const auto &dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
	if (!dir.VirtualAddress) return 0;
	int patched = 0;
	for (auto desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR *>(base + dir.VirtualAddress); desc->Name; ++desc) {
		if (!dll_ok(reinterpret_cast<const char *>(base + desc->Name)) || !desc->OriginalFirstThunk) continue;
		auto names = reinterpret_cast<const IMAGE_THUNK_DATA *>(base + desc->OriginalFirstThunk);
		auto iat = reinterpret_cast<FARPROC *>(base + desc->FirstThunk);
		for (; names->u1.AddressOfData; ++names, ++iat) {
			if (names->u1.Ordinal & IMAGE_ORDINAL_FLAG) continue;
			auto ibn = reinterpret_cast<const IMAGE_IMPORT_BY_NAME *>(base + names->u1.AddressOfData);
			if (strcmp(reinterpret_cast<const char *>(ibn->Name), proc) != 0 || *iat == fn) continue;
			FARPROC expected = nullptr;
			orig_out->compare_exchange_strong(expected, *iat);
			DWORD old = 0;
			if (VirtualProtect(iat, sizeof(FARPROC), PAGE_READWRITE, &old)) {
				*iat = fn;
				VirtualProtect(iat, sizeof(FARPROC), old, &old);
				++patched;
			}
		}
	}
	return patched;
}

static std::atomic<bool> g_stop{false};

static DWORD WINAPI scan_thread(LPVOID)
{
	std::set<HMODULE> seen;
	while (!g_stop.load()) {
		HMODULE m = GetModuleHandleW(L"driver_vrlink.dll");
		if (m && !seen.count(m)) {
			seen.insert(m);
			if (other_hook_loaded()) {
				say("RuBi or Steam Link Pyrowave is loaded in SteamVR: not hooking (use one of them at a time)");
			} else {
				int a = patch_import(m, "NvEncodeAPICreateInstance", reinterpret_cast<FARPROC>(hook_CreateInstance),
				                     &g_orig_create, [](const char *d) { return istarts(d, "nvencodeapi"); });
				int b = patch_import(m, "GetProcAddress", reinterpret_cast<FARPROC>(hook_GetProcAddress), &g_orig_gpa,
				                     [](const char *d) {
					                     return istarts(d, "kernel32") || istarts(d, "kernelbase") ||
					                            istarts(d, "api-ms-win-core-libraryloader");
				                     });
				say("Steam Link's driver found: imports patched (NvEncodeAPICreateInstance %d, GetProcAddress %d)%s", a, b,
				    a + b ? "" : " - nothing to hook, Steam Link runs as it is");
			}
		}
		Sleep(500);
	}
	return 0;
}

// ---------------------------------------------------------------------------------------------------------------
// SteamVR driver
// ---------------------------------------------------------------------------------------------------------------
class TwoPassProvider : public vr::IServerTrackedDeviceProvider
{
public:
	vr::EVRInitError Init(vr::IVRDriverContext *ctx) override
	{
		VR_INIT_SERVER_DRIVER_CONTEXT(ctx);
		if (off_switch()) {
			say("SteamLinkTwoPass %s: %%TEMP%%\\steamlink_twopass_off is present, inactive", TWOPASS_VERSION);
			return vr::VRInitError_None;
		}
		say("SteamLinkTwoPass %s loaded (the two-pass switch of RuBi, https://github.com/Minty245/RuBi)", TWOPASS_VERSION);
		if (!m_thread) m_thread = CreateThread(nullptr, 0, scan_thread, nullptr, 0, nullptr);
		return vr::VRInitError_None;
	}
	void Cleanup() override
	{
		g_stop.store(true);   // the hooks stay for the life of vrserver (unpatching under Steam Link is unsafe)
		VR_CLEANUP_SERVER_DRIVER_CONTEXT();
	}
	const char *const *GetInterfaceVersions() override { return vr::k_InterfaceVersions; }
	void RunFrame() override {}
	bool ShouldBlockStandbyMode() override { return false; }
	void EnterStandby() override {}
	void LeaveStandby() override {}

private:
	HANDLE m_thread = nullptr;
};

static TwoPassProvider g_provider;

extern "C" __declspec(dllexport) void *HmdDriverFactory(const char *interface_name, int *return_code)
{
	if (interface_name && strcmp(interface_name, vr::IServerTrackedDeviceProvider_Version) == 0) {
		if (return_code) *return_code = vr::VRInitError_None;
		return &g_provider;
	}
	if (return_code) *return_code = vr::VRInitError_Init_InterfaceNotFound;
	return nullptr;
}

BOOL WINAPI DllMain(HINSTANCE hmod, DWORD reason, LPVOID)
{
	if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(hmod);
	return TRUE;
}
