// no_dark_edges - SHVI plugin
//
// Removes the dark screen-edge gradient (top, bottom and sides of the picture) on
// the supported Xbox Series build (PE timestamp 1794606036) running under a
// VIctory runtime. Based on OverkillLabs3's research on the console build.
//
// Every frame the post-processing setup copies two gradient parameter blocks from
// globals into the frame constants. The plugin points those loads at its own
// table, which mirrors the globals each frame with the gradient strengths zeroed.
// If the game code does not match byte for byte, it logs that and changes nothing.
//
// no_dark_edges.ini next to the plugin: [screen] enabled=1 (0 = the game's look),
// read again every few seconds. Everything goes to shvi\shvi.log ("no_dark_edges:").

#include <shvi/shvi.hpp>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <tlhelp32.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>

namespace {

constexpr std::uint32_t TITLE_TIMESTAMP = 1794606036;
constexpr std::uint32_t TITLE_SIZE      = 0x0B06D000;

void Log(const char* fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    shvi::api()->log(buf);
}

std::uintptr_t FindTitleBase() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (snap == INVALID_HANDLE_VALUE) return 0;
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    std::uintptr_t found = 0;
    for (BOOL ok = Module32FirstW(snap, &me); ok && !found; ok = Module32NextW(snap, &me)) {
        auto base = reinterpret_cast<std::uintptr_t>(me.modBaseAddr);
        if (me.modBaseSize != TITLE_SIZE) continue;
        auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) continue;
        auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        if (nt->Signature == IMAGE_NT_SIGNATURE && nt->FileHeader.TimeDateStamp == TITLE_TIMESTAMP) found = base;
    }
    CloseHandle(snap);
    return found;
}

std::wstring IniPath() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&IniPath), &self);
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(self, path, MAX_PATH);
    std::wstring p(path);
    const auto slash = p.find_last_of(L"\\/");
    return (slash == std::wstring::npos ? std::wstring() : p.substr(0, slash + 1)) + L"no_dark_edges.ini";
}

// ---- No dark edges -------------------------------------------------------------------
// The post-processing setup copies two screen-gradient parameter blocks from globals
// (RVA 0xAB4982C.., 0xAB49884..) into the frame constants every frame. Same idea as the
// console "No Dark Edges" patch: the loads are pointed at our own table, which mirrors
// the globals every frame except for the gradient strengths, which are zeroed.
constexpr std::uintptr_t RVA_EDGE_GLOBALS = 0x0AB49820;
constexpr std::size_t EDGE_GLOBALS_SIZE = 0xA0;
struct EdgeSite { std::uintptr_t rva; std::uint8_t dispAt, len; std::uintptr_t target; };
constexpr EdgeSite EDGE_SITES[] = {
    {0x0162FA9A, 4, 8, 0x0AB49830},   // vmovaps   xmm0, [block 1 + 4]
    {0x0162FAA2, 4, 8, 0x0AB4982C},   // vunpcklpd xmm1, xmm0, [block 1]
    {0x0162FAAF, 5, 10, 0x0AB49844},  // vinsertps xmm0, xmm0, [block 1 + 0x18]
    {0x0162FAC9, 4, 8, 0x0AB49848},   // vmovss    xmm0, [block 1 strength]
    {0x0162FADB, 4, 9, 0x0AB4984C},   // vshufps   xmm0, xmm0, [block 1 strength + 4]
    {0x0162FBB8, 4, 8, 0x0AB498A0},   // vmovss    xmm0, [block 2 strength]
    {0x0162FBC6, 4, 9, 0x0AB498A4},   // vshufps   xmm0, xmm0, [block 2 strength + 4]
};
// Table offsets (relative to RVA_EDGE_GLOBALS) that are overridden.
constexpr struct { std::size_t off; float value; } EDGE_OVERRIDES[] = {
    {0x0C, 1.1f},                               // block 1 edge level = its centre level
    {0x28, 0.0f}, {0x2C, 0.0f}, {0x30, 0.0f},   // block 1 strengths
    {0x80, 0.0f}, {0x84, 0.0f}, {0x88, 0.0f},   // block 2 strengths
};

struct EdgePatch {
    std::uintptr_t base = 0;
    std::uint8_t* table = nullptr;   // 16-byte aligned like the globals (table + 0x10 <-> 0xAB49830)
    std::int32_t orig[std::size(EDGE_SITES)] = {};
    std::int32_t moved[std::size(EDGE_SITES)] = {};
    bool on = false;
};
EdgePatch g_edges;

// Writes 4-byte code displacements with every other thread of the game paused, so
// none of them can run an instruction while its bytes are half written.
void WriteCodeDisps(std::uintptr_t base, const std::int32_t* values) {
    HANDLE threads[512];
    int count = 0;
    const DWORD self = GetCurrentThreadId(), pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        THREADENTRY32 te{sizeof(te)};
        for (BOOL ok = Thread32First(snap, &te); ok && count < 512; ok = Thread32Next(snap, &te)) {
            if (te.th32OwnerProcessID != pid || te.th32ThreadID == self) continue;
            if (HANDLE t = OpenThread(THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID)) {
                if (SuspendThread(t) != static_cast<DWORD>(-1)) threads[count++] = t;
                else CloseHandle(t);
            }
        }
        CloseHandle(snap);
    }
    for (std::size_t i = 0; i < std::size(EDGE_SITES); ++i) {
        auto* at = reinterpret_cast<std::uint8_t*>(base + EDGE_SITES[i].rva + EDGE_SITES[i].dispAt);
        DWORD old;
        if (VirtualProtect(at, 4, PAGE_EXECUTE_READWRITE, &old)) {
            std::memcpy(at, &values[i], 4);
            VirtualProtect(at, 4, old, &old);
        }
    }
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    for (int i = 0; i < count; ++i) { ResumeThread(threads[i]); CloseHandle(threads[i]); }
}

void RefreshEdgeTable() {
    if (!g_edges.on) return;
    std::memcpy(g_edges.table, reinterpret_cast<const void*>(g_edges.base + RVA_EDGE_GLOBALS), EDGE_GLOBALS_SIZE);
    for (const auto& o : EDGE_OVERRIDES) std::memcpy(g_edges.table + o.off, &o.value, 4);
}

bool PrepareEdges(std::uintptr_t base) {
    for (std::size_t i = 0; i < std::size(EDGE_SITES); ++i) {
        const auto& s = EDGE_SITES[i];
        auto* ins = reinterpret_cast<std::uint8_t*>(base + s.rva);
        std::memcpy(&g_edges.orig[i], ins + s.dispAt, 4);
        if (reinterpret_cast<std::uintptr_t>(ins) + s.len + g_edges.orig[i] != base + s.target) {
            Log("no_dark_edges: dark-edge code does not match at RVA 0x%llX; edges left alone",
                static_cast<unsigned long long>(s.rva));
            return false;
        }
    }
    // The table must be within rel32 reach: look for free space just past the image.
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    for (std::uintptr_t p = base + TITLE_SIZE; p < base + 0x7F000000; p += si.dwAllocationGranularity) {
        if (void* m = VirtualAlloc(reinterpret_cast<void*>(p), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)) {
            g_edges.table = static_cast<std::uint8_t*>(m) + 0x20;   // + 0x20: keeps 0xAB49830 <-> 16-byte aligned
            break;
        }
    }
    if (!g_edges.table) { Log("no_dark_edges: no memory near the game for the edge table"); return false; }
    for (std::size_t i = 0; i < std::size(EDGE_SITES); ++i) {
        const auto& s = EDGE_SITES[i];
        const std::uintptr_t next = base + s.rva + s.len;
        const std::uintptr_t to = reinterpret_cast<std::uintptr_t>(g_edges.table) + (s.target - RVA_EDGE_GLOBALS);
        const std::int64_t d = static_cast<std::int64_t>(to) - static_cast<std::int64_t>(next);
        if (d < INT32_MIN || d > INT32_MAX) { Log("no_dark_edges: edge table out of reach"); return false; }
        g_edges.moved[i] = static_cast<std::int32_t>(d);
    }
    g_edges.base = base;
    return true;
}

void SetEdges(bool on) {
    if (!g_edges.base || on == g_edges.on) return;
    if (on) { g_edges.on = true; RefreshEdgeTable(); }
    WriteCodeDisps(g_edges.base, on ? g_edges.moved : g_edges.orig);
    g_edges.on = on;
    Log("no_dark_edges: dark screen edges %s", on ? "removed" : "back to the game's");
}

bool ReadEnabled(const std::wstring& ini) {
    return GetPrivateProfileIntW(L"screen", L"enabled", 1, ini.c_str()) != 0;
}

void ScriptMain(void*) {
    const std::uintptr_t base = FindTitleBase();
    if (!base) { Log("no_dark_edges: game image not found; nothing changed"); return; }
    const std::wstring ini = IniPath();
    if (GetPrivateProfileIntW(L"screen", L"enabled", -1, ini.c_str()) == -1)
        WritePrivateProfileStringW(L"screen", L"enabled", L"1", ini.c_str());
    if (!PrepareEdges(base)) return;
    SetEdges(ReadEnabled(ini));
    for (unsigned frame = 0;; ++frame) {
        RefreshEdgeTable();
        if (frame % 180 == 0) SetEdges(ReadEnabled(ini));
        shvi::wait(0);
    }
}

}  // namespace

extern "C" SHVI_PLUGIN_EXPORT int shvi_plugin_load(const shvi_api* api) {
    if (!api || api->abi_major != SHVI_ABI_MAJOR) return SHVI_E_ABI_MISMATCH;
    shvi::api() = api;
    return api->script_register(SHVI_THIS_MODULE, &ScriptMain, nullptr);
}
