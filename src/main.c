/*
 * Clash GUI — a tiny tray launcher for the Clash (mihomo) core.
 *
 * It starts the core with your config file as-is, keeps subscriptions up to
 * date, and gracefully reloads the core when the active config changes.
 */
#include "common.h"
#include <shellapi.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "resource.h"

#define WND_CLASS        L"ClashWin32GUIWnd"
#define MUTEX_NAME       L"Local\\ClashWin32GUI"
#define UPDATE_CHECK_MS  (10 * 60 * 1000)
#define FAIL_RETRY_MS    (30ULL * 60 * 1000)
#define MAX_PROFILES     200
#define MAX_SUBS         64
#define MAX_FAILS        32

enum {
    WM_APP_TRAY = WM_APP + 1,
    WM_APP_CORE_EXIT,
    WM_APP_APPLY_DONE,
    WM_APP_SUB_RESULT,
    WM_APP_UPDATE_DONE,
    WM_APP_DIR_CHANGED,
    WM_APP_ALREADY,
    WM_APP_QUIT,
};

enum { TIMER_UPDATE = 1, TIMER_DEBOUNCE, TIMER_TRAY };

enum {
    ID_STATUS = 100, ID_UPDATE_SUBS,
    ID_ADD_SUB, ID_EDIT_PROFILE, ID_OPEN_DIR, ID_OPEN_DATA, ID_START, ID_RESTART, ID_STOP, ID_LOG,
    ID_SETTINGS, ID_EXIT,
    ID_PROFILE_BASE = 1000,
};

/* ------------------------------------------------------------------------ strings */

enum {
    S_RUNNING, S_STOPPED,
    S_PROFILES, S_NO_PROFILES, S_UPDATE_SUBS, S_UPDATING, S_ADD_SUB,
    S_EDIT_PROFILE, S_OPEN_DIR, S_OPEN_DATA, S_START, S_RESTART, S_STOP, S_LOG, S_SETTINGS,
    S_EXIT, S_ERROR, S_ERR_NO_CORE, S_ERR_NO_PROFILE, S_ERR_PROFILE_MISSING,
    S_ERR_START, S_CORE_EXITED, S_APPLIED, S_APPLY_FAILED, S_SUB_FAILED,
    S_SUB_DONE, S_SUB_DONE_FMT, S_SUB_BUSY, S_NO_SUBS, S_NOT_CLASH, S_ALREADY_RUNNING, S_NO_LOG,
    S_DLG_TITLE, S_DLG_NAME, S_DLG_URL, S_DLG_HINT, S_BTN_OK, S_BTN_CANCEL, S_ERR_INPUT, S_COUNT
};

static const wchar_t *const kStrZh[S_COUNT] = {
    [S_RUNNING] = L"内核运行中",
    [S_STOPPED] = L"内核已停止",
    [S_PROFILES] = L"配置",
    [S_NO_PROFILES] = L"(没有配置文件)",
    [S_UPDATE_SUBS] = L"立即更新订阅",
    [S_UPDATING] = L"正在更新订阅…",
    [S_ADD_SUB] = L"添加订阅…",
    [S_EDIT_PROFILE] = L"编辑当前配置",
    [S_OPEN_DIR] = L"打开配置目录",
    [S_OPEN_DATA] = L"打开数据目录",
    [S_START] = L"启动内核",
    [S_RESTART] = L"重启内核",
    [S_STOP] = L"停止内核",
    [S_LOG] = L"查看内核日志",
    [S_SETTINGS] = L"编辑设置",
    [S_EXIT] = L"退出",
    [S_ERROR] = L"出错了",
    [S_ERR_NO_CORE] = L"找不到 Mihomo 内核。请把 mihomo-windows-*.exe 放在程序旁边，或将它所在的目录加入 PATH。",
    [S_ERR_NO_PROFILE] = L"没有可用的配置。请添加订阅，或把 YAML 配置放进 profiles 目录。",
    [S_ERR_PROFILE_MISSING] = L"配置文件不存在：%ls",
    [S_ERR_START] = L"内核启动失败",
    [S_CORE_EXITED] = L"内核已退出 (代码 %lu)",
    [S_APPLIED] = L"已加载配置",
    [S_APPLY_FAILED] = L"配置未能加载",
    [S_SUB_FAILED] = L"订阅更新失败：%ls",
    [S_SUB_DONE] = L"订阅更新完成",
    [S_SUB_DONE_FMT] = L"成功 %d 个，失败 %d 个",
    [S_SUB_BUSY] = L"订阅正在更新，请稍候。",
    [S_NO_SUBS] = L"还没有订阅，可以通过“添加订阅”添加。",
    [S_NOT_CLASH] = L"下载的内容不是 Clash 配置 (找不到 proxies)。",
    [S_ALREADY_RUNNING] = L"已经在运行了，在托盘区找找它。",
    [S_NO_LOG] = L"还没有内核日志。",
    [S_DLG_TITLE] = L"添加订阅",
    [S_DLG_NAME] = L"名称：",
    [S_DLG_URL] = L"链接：",
    [S_DLG_HINT] = L"名称留空则使用域名。订阅会保存为 profiles 目录下的 YAML 文件，原样交给内核。",
    [S_BTN_OK] = L"确定",
    [S_BTN_CANCEL] = L"取消",
    [S_ERR_INPUT] = L"请输入以 http:// 或 https:// 开头的订阅链接。",
};

static const wchar_t *const kStrEn[S_COUNT] = {
    [S_RUNNING] = L"Core running",
    [S_STOPPED] = L"Core stopped",
    [S_PROFILES] = L"Profiles",
    [S_NO_PROFILES] = L"(no profiles)",
    [S_UPDATE_SUBS] = L"Update Subscriptions Now",
    [S_UPDATING] = L"Updating subscriptions…",
    [S_ADD_SUB] = L"Add Subscription…",
    [S_EDIT_PROFILE] = L"Edit Current Profile",
    [S_OPEN_DIR] = L"Open Profiles Folder",
    [S_OPEN_DATA] = L"Open Data Folder",
    [S_START] = L"Start Core",
    [S_RESTART] = L"Restart Core",
    [S_STOP] = L"Stop Core",
    [S_LOG] = L"View Core Log",
    [S_SETTINGS] = L"Edit Settings",
    [S_EXIT] = L"Exit",
    [S_ERROR] = L"Error",
    [S_ERR_NO_CORE] = L"Mihomo core not found. Put mihomo-windows-*.exe next to the program or add its directory to PATH.",
    [S_ERR_NO_PROFILE] = L"No profile. Add a subscription or drop a YAML config into the profiles folder.",
    [S_ERR_PROFILE_MISSING] = L"Profile not found: %ls",
    [S_ERR_START] = L"Failed to start the core",
    [S_CORE_EXITED] = L"Core exited (code %lu)",
    [S_APPLIED] = L"Profile loaded",
    [S_APPLY_FAILED] = L"Profile not loaded",
    [S_SUB_FAILED] = L"Subscription update failed: %ls",
    [S_SUB_DONE] = L"Subscriptions updated",
    [S_SUB_DONE_FMT] = L"%d succeeded, %d failed",
    [S_SUB_BUSY] = L"Subscriptions are already updating.",
    [S_NO_SUBS] = L"No subscriptions yet. Use \"Add Subscription\".",
    [S_NOT_CLASH] = L"The download is not a Clash config (no proxies found).",
    [S_ALREADY_RUNNING] = L"Already running. Look for it in the tray.",
    [S_NO_LOG] = L"No core log yet.",
    [S_DLG_TITLE] = L"Add Subscription",
    [S_DLG_NAME] = L"Name:",
    [S_DLG_URL] = L"URL:",
    [S_DLG_HINT] = L"Leave the name empty to use the domain. The subscription is saved as a YAML file in the profiles folder and handed to the core unchanged.",
    [S_BTN_OK] = L"OK",
    [S_BTN_CANCEL] = L"Cancel",
    [S_ERR_INPUT] = L"Enter a subscription URL starting with http:// or https://.",
};

static const wchar_t kIniZh[] =
    L"; Clash GUI 设置。修改后无需重启，下次用到时生效。\r\n"
    L"[General]\r\n"
    L"; 当前配置 (profiles 目录中的文件名)\r\n"
    L"Profile=\r\n"
    L"; 订阅自动更新间隔 (小时)，0 表示不自动更新\r\n"
    L"UpdateInterval=12\r\n"
    L"; 下载订阅时使用的 User-Agent\r\n"
    L"UserAgent=clash.meta\r\n"
    L"\r\n"
    L"\r\n"
    L"[Subscriptions]\r\n"
    L"; 文件名=订阅链接，例如：\r\n"
    L"; example.yaml=https://example.com/sub?token=xxx\r\n"
    L"\r\n"
    L"[Updated]\r\n";

static const wchar_t kIniEn[] =
    L"; Clash GUI settings. Changes take effect the next time they are used; no restart needed.\r\n"
    L"[General]\r\n"
    L"; Active profile (a file name in the profiles folder)\r\n"
    L"Profile=\r\n"
    L"; Subscription auto-update interval in hours, 0 disables\r\n"
    L"UpdateInterval=12\r\n"
    L"; User-Agent used to download subscriptions\r\n"
    L"UserAgent=clash.meta\r\n"
    L"\r\n"
    L"; Custom URL for \"Open Dashboard\"; empty picks automatically. Placeholders: {host} {port} {secret}\r\n"
    L"\r\n"
    L"[Subscriptions]\r\n"
    L"; file name=subscription URL, e.g.\r\n"
    L"; example.yaml=https://example.com/sub?token=xxx\r\n"
    L"\r\n"
    L"[Updated]\r\n";

static const wchar_t *const *g_str = kStrEn;
static BOOL g_zh;
#define T(id) (g_str[id])

/* ------------------------------------------------------------------------ types */

typedef struct {
    int mixedPort, httpPort;
    wchar_t ctrlHost[256];      /* raw host, no brackets */
    int ctrlPort;               /* 0: no external-controller */
    wchar_t secret[256];
    BOOL hasUI;
} ConfigInfo;

typedef struct {
    wchar_t core[MAX_PATH], home[MAX_PATH], config[MAX_PATH], pipe[128];
    BOOL forceRestart;
    HANDLE hJob;
    int result;
    wchar_t msg[512];
} ApplyJob;

enum { APPLY_FAILED, APPLY_RELOADED, APPLY_RESTART };

typedef struct {
    wchar_t name[MAX_PATH];
    wchar_t *url;
} SubItem;

typedef struct {
    SubItem items[MAX_SUBS];
    int count, proxyPort;
    wchar_t core[MAX_PATH], home[MAX_PATH], profilesDir[MAX_PATH], ua[256];
    HANDLE hJob;
} UpdateJob;

typedef struct {
    wchar_t name[MAX_PATH];
    BOOL ok;
    wchar_t msg[512];
} SubResult;

typedef struct {
    wchar_t file[MAX_PATH];
    wchar_t url[4096];
} AddSubData;

typedef struct {
    wchar_t name[MAX_PATH];
    ULONGLONG tick;
} FailRec;

/* ------------------------------------------------------------------------ state */

static HINSTANCE g_inst;
static HWND g_hwnd;
static UINT g_msgTaskbarCreated;
static BOOL g_trayAdded;
static HICON g_icons[2];            /* stopped, running */

static wchar_t g_exePath[MAX_PATH], g_exeDir[MAX_PATH];
static wchar_t g_ini[MAX_PATH], g_profilesDir[MAX_PATH], g_logPath[MAX_PATH];
static wchar_t g_profile[MAX_PATH];

static HANDLE g_job;
static HANDLE g_coreProc, g_coreWait;
static DWORD g_coreGen;
static BOOL g_coreRunning, g_userStopped;
static wchar_t g_coreExe[MAX_PATH];
static CoreCaps g_caps;
static wchar_t g_capsExe[MAX_PATH];
static ULONGLONG g_capsMtime;
static ConfigInfo g_running;        /* parsed from the config the core is running */
static wchar_t g_pipe[128];         /* private controller pipe of the running core, "" if unsupported */
static wchar_t g_ctrlHost[256], g_ctrlSecret[256];
static int g_ctrlPort;              /* effective TCP controller (from the profile) */
static ULONGLONG g_profileMtime;

static BOOL g_applyBusy, g_applyPending;
static BOOL g_updateBusy, g_updateManual;
static wchar_t g_activateAfterUpdate[MAX_PATH];
static FailRec g_fails[MAX_FAILS];

static wchar_t g_menuProfiles[MAX_PROFILES][MAX_PATH];
static BOOL g_inDialog;

/* ------------------------------------------------------------------------ helpers */

static ULONGLONG UnixNow(void)
{
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return (u.QuadPart - 116444736000000000ULL) / 10000000ULL;
}

static ULONGLONG FileMtime(const wchar_t *path)
{
    WIN32_FILE_ATTRIBUTE_DATA fa;
    ULARGE_INTEGER u;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fa)) return 0;
    u.LowPart = fa.ftLastWriteTime.dwLowDateTime;
    u.HighPart = fa.ftLastWriteTime.dwHighDateTime;
    return u.QuadPart;
}

static void ProfilePath(wchar_t *out)
{
    PathJoin(out, MAX_PATH, g_profilesDir, g_profile);
}

static void IniGet(const wchar_t *key, const wchar_t *def, wchar_t *out, DWORD n)
{
    GetPrivateProfileStringW(L"General", key, def, out, n, g_ini);
    TrimW(out);
}

static int IniGetInt(const wchar_t *key, int def)
{
    return (int)GetPrivateProfileIntW(L"General", key, def, g_ini);
}

static void IniSet(const wchar_t *key, const wchar_t *val)
{
    WritePrivateProfileStringW(L"General", key, val, g_ini);
}

static void Notify(const wchar_t *title, const wchar_t *msg, BOOL error)
{
    NOTIFYICONDATAW nid;
    if (!g_trayAdded) return;
    ZeroMemory(&nid, sizeof nid);
    nid.cbSize = sizeof nid;
    nid.hWnd = g_hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = error ? NIIF_ERROR : NIIF_INFO;
    lstrcpynW(nid.szInfoTitle, title, ARRAYSIZE(nid.szInfoTitle));
    lstrcpynW(nid.szInfo, msg && msg[0] ? msg : L" ", ARRAYSIZE(nid.szInfo));
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

static void EditFile(const wchar_t *path)
{
    wchar_t args[MAX_PATH + 4];
    if ((INT_PTR)ShellExecuteW(NULL, L"edit", path, NULL, NULL, SW_SHOWNORMAL) > 32) return;
    if ((INT_PTR)ShellExecuteW(NULL, L"open", path, NULL, NULL, SW_SHOWNORMAL) > 32) return;
    Fmt(args, ARRAYSIZE(args), L"\"%ls\"", path);
    ShellExecuteW(NULL, L"open", L"notepad.exe", args, NULL, SW_SHOWNORMAL);
}

/* Doubles '&' so menu text isn't treated as a mnemonic. */
static void MenuText(const wchar_t *s, wchar_t *out, size_t n)
{
    size_t o = 0;
    for (; *s && o + 2 < n; s++) {
        if (*s == L'&') out[o++] = L'&';
        out[o++] = *s;
    }
    out[o] = 0;
}

static void Append(wchar_t *out, size_t n, size_t *len, const wchar_t *s)
{
    while (*s && *len + 1 < n) out[(*len)++] = *s++;
    out[*len] = 0;
}

/* Downloads url directly, falling back to the running core's proxy port. */
static BOOL DownloadUrl(const wchar_t *url, const wchar_t *ua, int proxyPort, HttpBuf *b,
                        wchar_t *msg, int msgLen)
{
    wchar_t err[256] = L"";
    BOOL got = Http_Request(L"GET", url, NULL, NULL, NULL, 0, ua, b, err, ARRAYSIZE(err));
    if ((!got || b->status != 200) && proxyPort > 0) {
        wchar_t proxy[64], err2[256];
        HttpBuf b2;
        Fmt(proxy, ARRAYSIZE(proxy), L"127.0.0.1:%d", proxyPort);
        if (Http_Request(L"GET", url, proxy, NULL, NULL, 0, ua, &b2, err2, ARRAYSIZE(err2)) && b2.status == 200) {
            if (got) HttpBuf_Free(b);
            *b = b2;
            got = TRUE;
        } else if (b2.data) {
            HttpBuf_Free(&b2);
        }
    }
    if (!got) { lstrcpynW(msg, err, msgLen); return FALSE; }
    if (b->status != 200) {
        Fmt(msg, msgLen, L"HTTP %lu", b->status);
        HttpBuf_Free(b);
        return FALSE;
    }
    return TRUE;
}

static BOOL WriteWholeFile(const wchar_t *path, const void *data, DWORD size, wchar_t *msg, int msgLen)
{
    DWORD wr = 0;
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    BOOL ok = h != INVALID_HANDLE_VALUE && WriteFile(h, data, size, &wr, NULL) && wr == size;
    if (!ok) FormatWinErr(msg, msgLen, GetLastError(), NULL);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    if (!ok) DeleteFileW(path);
    return ok;
}

/* ------------------------------------------------------------------------ config parsing */

/* Copies a YAML scalar: strips quotes, or a trailing " #comment" from unquoted values. */
static void CleanValue(char *v)
{
    char *s = v, *e;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '"' || *s == '\'') {
        char q = *s++;
        e = strchr(s, q);
        if (e) *e = 0;
    } else {
        char *c = strstr(s, " #");
        if (c) *c = 0;
        e = s + strlen(s);
        while (e > s && (e[-1] == ' ' || e[-1] == '\t')) *--e = 0;
    }
    memmove(v, s, strlen(s) + 1);
}

static void ParseController(char *v, ConfigInfo *ci)
{
    char *colon = strrchr(v, ':');
    char *host = v;
    size_t n;
    if (!colon) return;
    *colon = 0;
    ci->ctrlPort = atoi(colon + 1);
    if (*host == '[') host++;
    n = strlen(host);
    if (n && host[n - 1] == ']') host[--n] = 0;
    if (!*host || !strcmp(host, "0.0.0.0") || !strcmp(host, "::")) host = "127.0.0.1";
    Utf8ToWide(host, ci->ctrlHost, ARRAYSIZE(ci->ctrlHost));
}

/* Reads only the few top-level keys this launcher needs. The file itself is never modified. */
static void ParseConfig(const wchar_t *path, ConfigInfo *ci)
{
    char *buf, *p;
    ZeroMemory(ci, sizeof *ci);
    buf = ReadFileTail(path, 64u * 1024 * 1024, NULL);
    if (!buf) return;
    p = buf;
    if (!strncmp(p, "\xEF\xBB\xBF", 3)) p += 3;
    while (*p) {
        char *line = p, *eol = strpbrk(p, "\r\n"), *colon, *key, *val, *k;
        if (eol) { *eol = 0; p = eol + 1; } else { p += strlen(p); }
        if (!*line || *line == ' ' || *line == '\t' || *line == '#' || *line == '-') continue;
        colon = strchr(line, ':');
        if (!colon) continue;
        *colon = 0;
        key = line;
        for (k = colon; k > key && (k[-1] == ' ' || k[-1] == '\t'); ) *--k = 0;
        val = colon + 1;
        CleanValue(val);
        if (!strcmp(key, "mixed-port"))               ci->mixedPort = atoi(val);
        else if (!strcmp(key, "port"))                ci->httpPort = atoi(val);
        else if (!strcmp(key, "external-controller")) ParseController(val, ci);
        else if (!strcmp(key, "secret"))              Utf8ToWide(val, ci->secret, ARRAYSIZE(ci->secret));
        else if (!strcmp(key, "external-ui"))         ci->hasUI = val[0] != 0;
    }
    free(buf);
}

static int ProxyPort(const ConfigInfo *ci)
{
    return ci->mixedPort > 0 ? ci->mixedPort : ci->httpPort;
}

/* Settings a hot reload cannot change: mihomo only rebuilds the controller on a restart. */
static BOOL ControllerChanged(const ConfigInfo *a, const ConfigInfo *b)
{
    return a->ctrlPort != b->ctrlPort || a->hasUI != b->hasUI ||
           wcscmp(a->ctrlHost, b->ctrlHost) || wcscmp(a->secret, b->secret);
}

/* ------------------------------------------------------------------------ tray */

static HICON MakeIcon(DWORD rgb)
{
    int sz = GetSystemMetrics(SM_CXSMICON), x, y;
    BITMAPINFO bi;
    void *bits = NULL;
    HDC dc;
    HBITMAP color, mask;
    ICONINFO ii;
    HICON icon;
    BYTE *maskBits;
    double c = sz / 2.0, R = c - 0.5, R1 = R * 0.56, R2 = R * 0.30;
    double cr = (rgb >> 16) & 255, cg = (rgb >> 8) & 255, cb = rgb & 255;

    ZeroMemory(&bi, sizeof bi);
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = sz;
    bi.bmiHeader.biHeight = -sz;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    dc = GetDC(NULL);
    color = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, dc);
    if (!color) return LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);

    for (y = 0; y < sz; y++) {
        for (x = 0; x < sz; x++) {
            double dx = x + 0.5 - c, dy = y + 0.5 - c, d = sqrt(dx * dx + dy * dy);
            double a = R - d + 0.5, w1 = R1 - d + 0.5, w2 = R2 - d + 0.5, w;
            a = a < 0 ? 0 : a > 1 ? 1 : a;
            w1 = w1 < 0 ? 0 : w1 > 1 ? 1 : w1;
            w2 = w2 < 0 ? 0 : w2 > 1 ? 1 : w2;
            w = w1 * (1 - w2);  /* white ring between R2 and R1 */
            ((DWORD *)bits)[y * sz + x] =
                ((DWORD)(a * 255 + 0.5) << 24) |
                ((DWORD)(cr + (255 - cr) * w + 0.5) << 16) |
                ((DWORD)(cg + (255 - cg) * w + 0.5) << 8) |
                (DWORD)(cb + (255 - cb) * w + 0.5);
        }
    }
    maskBits = (BYTE *)calloc((size_t)((sz + 15) / 16 * 2) * sz, 1);
    mask = CreateBitmap(sz, sz, 1, 1, maskBits);
    free(maskBits);

    ii.fIcon = TRUE;
    ii.xHotspot = ii.yHotspot = 0;
    ii.hbmMask = mask;
    ii.hbmColor = color;
    icon = CreateIconIndirect(&ii);
    DeleteObject(color);
    DeleteObject(mask);
    return icon ? icon : LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
}

static void FillTrayData(NOTIFYICONDATAW *nid)
{
    int state = g_coreRunning ? 1 : 0;
    ZeroMemory(nid, sizeof *nid);
    nid->cbSize = sizeof *nid;
    nid->hWnd = g_hwnd;
    nid->uID = 1;
    nid->uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid->uCallbackMessage = WM_APP_TRAY;
    nid->hIcon = g_icons[state];
    Fmt(nid->szTip, ARRAYSIZE(nid->szTip), L"%ls %ls\n%ls\n%ls", APP_TITLE, APP_VER_W,
        g_coreRunning ? T(S_RUNNING) : T(S_STOPPED), g_profile[0] ? g_profile : L"-");
}

static BOOL TrayAdd(void)
{
    NOTIFYICONDATAW nid;
    FillTrayData(&nid);
    g_trayAdded = Shell_NotifyIconW(NIM_ADD, &nid);
    return g_trayAdded;
}

static void UpdateTray(void)
{
    NOTIFYICONDATAW nid;
    if (!g_trayAdded) return;
    FillTrayData(&nid);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

static void TrayRemove(void)
{
    NOTIFYICONDATAW nid;
    if (!g_trayAdded) return;
    ZeroMemory(&nid, sizeof nid);
    nid.cbSize = sizeof nid;
    nid.hWnd = g_hwnd;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    g_trayAdded = FALSE;
}

/* ------------------------------------------------------------------------ profiles */

static int ListProfiles(void)
{
    WIN32_FIND_DATAW fd;
    wchar_t pat[MAX_PATH];
    HANDLE h;
    int n = 0;
    PathJoin(pat, MAX_PATH, g_profilesDir, L"*");
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (!EndsWithI(fd.cFileName, L".yaml") && !EndsWithI(fd.cFileName, L".yml")) continue;
        lstrcpynW(g_menuProfiles[n++], fd.cFileName, MAX_PATH);
    } while (n < MAX_PROFILES && FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}

static BOOL IsSubscription(const wchar_t *name)
{
    wchar_t v[8];
    return GetPrivateProfileStringW(L"Subscriptions", name, L"", v, ARRAYSIZE(v), g_ini) > 0;
}

/* Falls back to the first profile on disk when nothing usable is selected. */
static void EnsureProfileSelected(void)
{
    wchar_t path[MAX_PATH];
    if (g_profile[0]) {
        ProfilePath(path);
        if (FileExists(path) || IsSubscription(g_profile)) return;
    }
    if (ListProfiles() > 0) {
        lstrcpynW(g_profile, g_menuProfiles[0], MAX_PATH);
        IniSet(L"Profile", g_profile);
    }
}

/* ------------------------------------------------------------------------ core */

static BOOL FindCoreInDir(const wchar_t *dir, wchar_t *out)
{
    static const wchar_t prefix[] = L"mihomo-windows-";
    static const wchar_t pattern[] = L"mihomo-windows-*.exe";
    wchar_t pat[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    size_t len = wcslen(dir);
    BOOL found = FALSE;

    if (!len || len + ARRAYSIZE(pattern) + 1 > MAX_PATH) return FALSE;
    PathJoin(pat, ARRAYSIZE(pat), dir, pattern);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (_wcsnicmp(fd.cFileName, prefix, ARRAYSIZE(prefix) - 1) ||
            !EndsWithI(fd.cFileName, L".exe") ||
            len + wcslen(fd.cFileName) + 2 > MAX_PATH) continue;
        PathJoin(out, MAX_PATH, dir, fd.cFileName);
        found = TRUE;
        break;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

static BOOL FindCore(wchar_t *out)
{
    wchar_t pathEnv[32768], *p, *next;
    DWORD len;

    out[0] = 0;
    if (FindCoreInDir(g_exeDir, out)) return TRUE;
    len = GetEnvironmentVariableW(L"PATH", pathEnv, ARRAYSIZE(pathEnv));
    if (!len || len >= ARRAYSIZE(pathEnv)) return FALSE;
    for (p = pathEnv; p; p = next) {
        size_t n;
        next = wcschr(p, L';');
        if (next) *next++ = 0;
        TrimW(p);
        n = wcslen(p);
        if (n >= 2 && p[0] == L'"' && p[n - 1] == L'"') {
            p[n - 1] = 0;
            ++p;
            n -= 2;
        }
        /* Do not turn a relative or empty PATH entry into a search of the data directory. */
        if ((n >= 3 && p[1] == L':' && (p[2] == L'\\' || p[2] == L'/')) ||
            (n >= 2 && p[0] == L'\\' && p[1] == L'\\')) {
            if (FindCoreInDir(p, out)) return TRUE;
        }
    }
    return FALSE;
}

static const CoreCaps *GetCaps(const wchar_t *exe)
{
    ULONGLONG mt = FileMtime(exe);
    if (_wcsicmp(exe, g_capsExe) || mt != g_capsMtime) {
        Core_GetCaps(exe, g_exeDir, g_job, &g_caps);
        lstrcpynW(g_capsExe, exe, MAX_PATH);
        g_capsMtime = mt;
    }
    return &g_caps;
}

/* Builds the launcher's command-line additions. The config file itself is never touched:
 * a private named-pipe controller is used only for graceful reloads. */
static void BuildCoreArgs(const ConfigInfo *cfg, const CoreCaps *caps, wchar_t *args, size_t n)
{
    size_t len = 0;
    wchar_t tmp[MAX_PATH + 64];

    args[0] = 0;
    g_pipe[0] = 0;
    lstrcpynW(g_ctrlHost, cfg->ctrlHost, ARRAYSIZE(g_ctrlHost));
    lstrcpynW(g_ctrlSecret, cfg->secret, ARRAYSIZE(g_ctrlSecret));
    g_ctrlPort = cfg->ctrlPort;

    if (caps->pipe) {
        Fmt(g_pipe, ARRAYSIZE(g_pipe), L"\\\\.\\pipe\\ClashWin32GUI-%lu-%lu",
            GetCurrentProcessId(), GetTickCount());
        Fmt(tmp, ARRAYSIZE(tmp), L" -ext-ctl-pipe \"%ls\"", g_pipe);
        Append(args, n, &len, tmp);
    }
}

static VOID CALLBACK OnCoreExitCb(PVOID ctx, BOOLEAN timedOut)
{
    (void)timedOut;
    PostMessageW(g_hwnd, WM_APP_CORE_EXIT, (WPARAM)ctx, 0);
}

static BOOL StartCore(BOOL quiet)
{
    wchar_t path[MAX_PATH], err[512], args[2 * MAX_PATH + 256];

    if (g_coreProc) return TRUE;
    if (!FindCore(g_coreExe)) {
        if (!quiet) Notify(T(S_ERROR), T(S_ERR_NO_CORE), TRUE);
        return FALSE;
    }
    if (!g_profile[0]) {
        if (!quiet) Notify(T(S_ERROR), T(S_ERR_NO_PROFILE), TRUE);
        return FALSE;
    }
    ProfilePath(path);
    if (!FileExists(path)) {
        if (!quiet) {
            Fmt(err, ARRAYSIZE(err), T(S_ERR_PROFILE_MISSING), g_profile);
            Notify(T(S_ERROR), err, TRUE);
        }
        return FALSE;
    }
    ParseConfig(path, &g_running);
    BuildCoreArgs(&g_running, GetCaps(g_coreExe), args, ARRAYSIZE(args));
    if (!Core_Start(g_coreExe, g_exeDir, path, args, g_logPath, g_job, &g_coreProc, err, ARRAYSIZE(err))) {
        g_coreProc = NULL;
        Notify(T(S_ERR_START), err, TRUE);
        return FALSE;
    }
    g_coreGen++;
    if (!RegisterWaitForSingleObject(&g_coreWait, g_coreProc, OnCoreExitCb, (PVOID)(ULONG_PTR)g_coreGen,
                                     INFINITE, WT_EXECUTEONLYONCE))
        g_coreWait = NULL;
    g_coreRunning = TRUE;
    g_profileMtime = FileMtime(path);
    UpdateTray();
    return TRUE;
}

static void StopCore(void)
{
    HANDLE p = g_coreProc;
    if (!p) return;
    g_coreProc = NULL;
    g_coreRunning = FALSE;
    if (g_coreWait) {
        UnregisterWaitEx(g_coreWait, INVALID_HANDLE_VALUE);
        g_coreWait = NULL;
    }
    TerminateProcess(p, 0);
    WaitForSingleObject(p, 5000);
    CloseHandle(p);
}

static void OnCoreExit(DWORD gen)
{
    DWORD code = 0;
    wchar_t title[64], msg[512] = L"";
    char *log;

    if (!g_coreProc || gen != g_coreGen) return;
    GetExitCodeProcess(g_coreProc, &code);
    if (g_coreWait) {
        UnregisterWaitEx(g_coreWait, INVALID_HANDLE_VALUE);
        g_coreWait = NULL;
    }
    CloseHandle(g_coreProc);
    g_coreProc = NULL;
    g_coreRunning = FALSE;
    UpdateTray();

    log = ReadFileTail(g_logPath, 65536, NULL);
    if (log) { ExtractCoreError(log, msg, ARRAYSIZE(msg)); free(log); }
    Fmt(title, ARRAYSIZE(title), T(S_CORE_EXITED), code);
    Notify(title, msg, TRUE);
}

/* ------------------------------------------------------------------------ apply (test + graceful reload) */

static DWORD WINAPI ApplyThread(LPVOID param)
{
    ApplyJob *j = (ApplyJob *)param;
    if (!Core_Test(j->core, j->home, j->config, j->hJob, j->msg, ARRAYSIZE(j->msg))) {
        j->result = APPLY_FAILED;
    } else if (!j->forceRestart && j->pipe[0]) {
        int rc = Core_Reload(j->pipe, j->config, j->msg, ARRAYSIZE(j->msg));
        j->result = rc > 0 ? APPLY_RELOADED : rc == 0 ? APPLY_FAILED : APPLY_RESTART;
    } else {
        j->result = APPLY_RESTART;
    }
    if (!PostMessageW(g_hwnd, WM_APP_APPLY_DONE, 0, (LPARAM)j)) free(j);
    return 0;
}

/* Loads the selected profile into the core: validate with `core -t`, then reload in place through
 * the private pipe. Restarts only for cores without pipe support or when the controller changed. */
static void ApplyProfile(BOOL startIfStopped)
{
    wchar_t path[MAX_PATH];
    ConfigInfo next;
    ApplyJob *j;
    HANDLE t;

    ProfilePath(path);
    g_profileMtime = FileMtime(path);
    if (!g_coreRunning) {
        if (startIfStopped) {
            g_userStopped = FALSE;
            StartCore(FALSE);
        }
        return;
    }
    if (g_applyBusy) {
        g_applyPending = TRUE;
        return;
    }
    j = (ApplyJob *)calloc(1, sizeof *j);
    if (!j) return;
    ParseConfig(path, &next);
    lstrcpynW(j->core, g_coreExe, MAX_PATH);
    lstrcpynW(j->home, g_exeDir, MAX_PATH);
    lstrcpynW(j->config, path, MAX_PATH);
    lstrcpynW(j->pipe, g_pipe, ARRAYSIZE(j->pipe));
    j->forceRestart = ControllerChanged(&next, &g_running);
    j->hJob = g_job;
    t = CreateThread(NULL, 0, ApplyThread, j, 0, NULL);
    if (!t) { free(j); return; }
    CloseHandle(t);
    g_applyBusy = TRUE;
}

static void OnApplyDone(ApplyJob *j)
{
    const wchar_t *name = wcsrchr(j->config, L'\\');
    wchar_t title[128];
    name = name ? name + 1 : j->config;
    g_applyBusy = FALSE;

    if (j->result == APPLY_RESTART) {
        if (g_coreRunning) {
            StopCore();
            if (StartCore(FALSE)) Notify(T(S_APPLIED), name, FALSE);
        }
    } else if (j->result == APPLY_RELOADED) {
        if (g_coreRunning) ParseConfig(j->config, &g_running);
        Notify(T(S_APPLIED), name, FALSE);
    } else {
        Fmt(title, ARRAYSIZE(title), L"%ls: %ls", T(S_APPLY_FAILED), name);
        Notify(title, j->msg, TRUE);
    }
    UpdateTray();
    free(j);
    if (g_applyPending) {
        g_applyPending = FALSE;
        ApplyProfile(FALSE);
    }
}

static void SelectProfile(const wchar_t *name)
{
    lstrcpynW(g_profile, name, MAX_PATH);
    IniSet(L"Profile", g_profile);
    ApplyProfile(TRUE);
    UpdateTray();
}

/* ------------------------------------------------------------------------ subscriptions */

static FailRec *FindFail(const wchar_t *name, BOOL create)
{
    int i, oldest = 0;
    for (i = 0; i < MAX_FAILS; i++)
        if (g_fails[i].name[0] && !_wcsicmp(g_fails[i].name, name)) return &g_fails[i];
    if (!create) return NULL;
    for (i = 0; i < MAX_FAILS; i++) {
        if (!g_fails[i].name[0]) { oldest = i; break; }
        if (g_fails[i].tick < g_fails[oldest].tick) oldest = i;
    }
    lstrcpynW(g_fails[oldest].name, name, MAX_PATH);
    return &g_fails[oldest];
}

static BOOL DownloadSub(const UpdateJob *job, const SubItem *it, wchar_t *msg, int msgLen)
{
    HttpBuf b;
    wchar_t tmp[MAX_PATH], dst[MAX_PATH];
    BOOL ok;

    if (!DownloadUrl(it->url, job->ua, job->proxyPort, &b, msg, msgLen)) return FALSE;
    if (!strstr(b.data, "proxies:") && !strstr(b.data, "proxy-providers:")) {
        lstrcpynW(msg, T(S_NOT_CLASH), msgLen);
        HttpBuf_Free(&b);
        return FALSE;
    }
    PathJoin(dst, MAX_PATH, job->profilesDir, it->name);
    Fmt(tmp, MAX_PATH, L"%ls.download", dst);
    ok = WriteWholeFile(tmp, b.data, b.size, msg, msgLen);
    HttpBuf_Free(&b);
    if (!ok) return FALSE;

    /* never replace a working profile with one the core rejects */
    if (job->core[0] && !Core_Test(job->core, job->home, tmp, job->hJob, msg, msgLen)) {
        DeleteFileW(tmp);
        return FALSE;
    }
    if (!MoveFileExW(tmp, dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        FormatWinErr(msg, msgLen, GetLastError(), NULL);
        DeleteFileW(tmp);
        return FALSE;
    }
    return TRUE;
}

static DWORD WINAPI UpdateThread(LPVOID param)
{
    UpdateJob *job = (UpdateJob *)param;
    int i, ok = 0, fail = 0;
    for (i = 0; i < job->count; i++) {
        SubResult *r = (SubResult *)calloc(1, sizeof *r);
        if (r) {
            lstrcpynW(r->name, job->items[i].name, MAX_PATH);
            r->ok = DownloadSub(job, &job->items[i], r->msg, ARRAYSIZE(r->msg));
            if (r->ok) ok++; else fail++;
            if (!PostMessageW(g_hwnd, WM_APP_SUB_RESULT, 0, (LPARAM)r)) free(r);
        }
        free(job->items[i].url);
    }
    PostMessageW(g_hwnd, WM_APP_UPDATE_DONE, (WPARAM)ok, (LPARAM)fail);
    free(job);
    return 0;
}

static void UserAgent(wchar_t *out, size_t n)
{
    IniGet(L"UserAgent", DEFAULT_UA, out, (DWORD)n);
    if (!out[0]) lstrcpynW(out, DEFAULT_UA, (int)n);
}

/* manual: update everything now. only: limit to one subscription file name. */
static void CheckUpdates(BOOL manual, const wchar_t *only)
{
    const DWORD secLen = 65536;
    wchar_t *sec, *p;
    int hours, total = 0;
    ULONGLONG now = UnixNow();
    UpdateJob *job;
    HANDLE t;

    if (g_updateBusy) {
        if (manual) Notify(APP_TITLE, T(S_SUB_BUSY), FALSE);
        return;
    }
    hours = IniGetInt(L"UpdateInterval", 12);
    sec = (wchar_t *)malloc(secLen * sizeof(wchar_t));
    job = (UpdateJob *)calloc(1, sizeof *job);
    if (!sec || !job) { free(sec); free(job); return; }
    sec[0] = sec[1] = 0;
    GetPrivateProfileSectionW(L"Subscriptions", sec, secLen, g_ini);

    for (p = sec; *p; ) {
        wchar_t *next = p + wcslen(p) + 1, *eq = wcschr(p, L'='), *name = p, *url, path[MAX_PATH];
        BOOL due;
        FailRec *f;
        if (*p == L';' || *p == L'#' || !eq) { p = next; continue; }
        *eq = 0;
        url = eq + 1;
        TrimW(name);
        TrimW(url);
        p = next;
        if (!name[0] || !url[0]) continue;
        total++;
        if (only && _wcsicmp(only, name)) continue;
        PathJoin(path, MAX_PATH, g_profilesDir, name);
        due = manual || !FileExists(path);
        if (!due && hours > 0) {
            wchar_t ts[32];
            GetPrivateProfileStringW(L"Updated", name, L"0", ts, ARRAYSIZE(ts), g_ini);
            due = now - _wcstoui64(ts, NULL, 10) >= (ULONGLONG)hours * 3600;
        }
        if (!due) continue;
        if (!manual && (f = FindFail(name, FALSE)) && GetTickCount64() - f->tick < FAIL_RETRY_MS) continue;
        if (job->count >= MAX_SUBS) break;
        lstrcpynW(job->items[job->count].name, name, MAX_PATH);
        job->items[job->count].url = _wcsdup(url);
        if (job->items[job->count].url) job->count++;
    }
    free(sec);

    if (!job->count) {
        free(job);
        if (manual && !total) Notify(APP_TITLE, T(S_NO_SUBS), FALSE);
        return;
    }
    if (g_coreRunning) lstrcpynW(job->core, g_coreExe, MAX_PATH);
    else FindCore(job->core);
    job->proxyPort = g_coreRunning ? ProxyPort(&g_running) : 0;
    lstrcpynW(job->home, g_exeDir, MAX_PATH);
    lstrcpynW(job->profilesDir, g_profilesDir, MAX_PATH);
    UserAgent(job->ua, ARRAYSIZE(job->ua));
    job->hJob = g_job;

    t = CreateThread(NULL, 0, UpdateThread, job, 0, NULL);
    if (!t) {
        int i;
        for (i = 0; i < job->count; i++) free(job->items[i].url);
        free(job);
        return;
    }
    CloseHandle(t);
    g_updateBusy = TRUE;
    g_updateManual = manual;
    if (manual) Notify(APP_TITLE, T(S_UPDATING), FALSE);
}

static void OnSubResult(SubResult *r)
{
    if (r->ok) {
        wchar_t ts[32];
        FailRec *f = FindFail(r->name, FALSE);
        if (f) f->name[0] = 0;
        Fmt(ts, ARRAYSIZE(ts), L"%llu", UnixNow());
        WritePrivateProfileStringW(L"Updated", r->name, ts, g_ini);
        if (g_activateAfterUpdate[0] && !_wcsicmp(r->name, g_activateAfterUpdate)) {
            g_activateAfterUpdate[0] = 0;
            SelectProfile(r->name);
        } else if (!_wcsicmp(r->name, g_profile)) {
            ApplyProfile(FALSE);
        }
    } else {
        wchar_t title[128];
        FindFail(r->name, TRUE)->tick = GetTickCount64();
        Fmt(title, ARRAYSIZE(title), T(S_SUB_FAILED), r->name);
        Notify(title, r->msg, TRUE);
    }
    free(r);
}

static void OnUpdateDone(int ok, int fail)
{
    wchar_t path[MAX_PATH];
    g_updateBusy = FALSE;
    if (g_updateManual && (ok || fail)) {
        wchar_t msg[128];
        Fmt(msg, ARRAYSIZE(msg), T(S_SUB_DONE_FMT), ok, fail);
        Notify(T(S_SUB_DONE), msg, fail != 0);
    }
    EnsureProfileSelected();
    ProfilePath(path);
    if (!g_coreRunning && !g_userStopped && g_profile[0] && FileExists(path)) StartCore(FALSE);
    UpdateTray();
}

/* ------------------------------------------------------------------------ add-subscription dialog */

static void HostFromUrl(const wchar_t *url, wchar_t *out, size_t n)
{
    const wchar_t *s = wcsstr(url, L"://");
    size_t o = 0;
    s = s ? s + 3 : url;
    while (*s && *s != L'/' && *s != L'?' && *s != L':' && *s != L'#' && o + 1 < n) out[o++] = *s++;
    out[o] = 0;
}

static void SanitizeName(wchar_t *s)
{
    for (; *s; s++)
        if (*s < 32 || wcschr(L"\\/:*?\"<>|=;[]", *s)) *s = L'_';
}

static INT_PTR CALLBACK AddSubDlgProc(HWND d, UINT msg, WPARAM wp, LPARAM lp)
{
    AddSubData *data = (AddSubData *)GetWindowLongPtrW(d, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(d, DWLP_USER, lp);
        SetWindowTextW(d, T(S_DLG_TITLE));
        SetDlgItemTextW(d, IDC_LBL_NAME, T(S_DLG_NAME));
        SetDlgItemTextW(d, IDC_LBL_URL, T(S_DLG_URL));
        SetDlgItemTextW(d, IDC_HINT, T(S_DLG_HINT));
        SetDlgItemTextW(d, IDOK, T(S_BTN_OK));
        SetDlgItemTextW(d, IDCANCEL, T(S_BTN_CANCEL));
        if (OpenClipboard(d)) {   /* prefill a URL from the clipboard */
            HANDLE h = GetClipboardData(CF_UNICODETEXT);
            const wchar_t *txt = h ? (const wchar_t *)GlobalLock(h) : NULL;
            if (txt) {
                wchar_t buf[4096];
                lstrcpynW(buf, txt, ARRAYSIZE(buf));
                TrimW(buf);
                if (!_wcsnicmp(buf, L"http://", 7) || !_wcsnicmp(buf, L"https://", 8))
                    SetDlgItemTextW(d, IDC_URL, buf);
                GlobalUnlock(h);
            }
            CloseClipboard();
        }
        SetForegroundWindow(d);
        return TRUE;

    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            wchar_t name[MAX_PATH - 8];
            GetDlgItemTextW(d, IDC_URL, data->url, ARRAYSIZE(data->url));
            TrimW(data->url);
            if (_wcsnicmp(data->url, L"http://", 7) && _wcsnicmp(data->url, L"https://", 8)) {
                MessageBoxW(d, T(S_ERR_INPUT), T(S_DLG_TITLE), MB_ICONWARNING);
                return TRUE;
            }
            GetDlgItemTextW(d, IDC_NAME, name, ARRAYSIZE(name));
            TrimW(name);
            if (!name[0]) HostFromUrl(data->url, name, ARRAYSIZE(name));
            SanitizeName(name);
            if (!name[0]) lstrcpynW(name, L"subscription", ARRAYSIZE(name));
            if (EndsWithI(name, L".yaml") || EndsWithI(name, L".yml"))
                lstrcpynW(data->file, name, MAX_PATH);
            else
                Fmt(data->file, MAX_PATH, L"%ls.yaml", name);
            EndDialog(d, IDOK);
            return TRUE;
        }
        if (LOWORD(wp) == IDCANCEL) {
            EndDialog(d, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

static void AddSubscription(void)
{
    AddSubData *d;
    if (g_inDialog) return;
    d = (AddSubData *)calloc(1, sizeof *d);
    if (!d) return;
    g_inDialog = TRUE;
    if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_ADDSUB), g_hwnd, AddSubDlgProc, (LPARAM)d) == IDOK) {
        FailRec *f;
        WritePrivateProfileStringW(L"Subscriptions", d->file, d->url, g_ini);
        WritePrivateProfileStringW(L"Updated", d->file, NULL, g_ini);
        if ((f = FindFail(d->file, FALSE))) f->name[0] = 0;
        lstrcpynW(g_activateAfterUpdate, d->file, MAX_PATH);
        CheckUpdates(TRUE, d->file);
    }
    g_inDialog = FALSE;
    free(d);
}

/* ------------------------------------------------------------------------ menu */

static void Shutdown(void)
{
    static BOOL done;
    if (done) return;
    done = TRUE;
    StopCore();
    TrayRemove();
}

static void OnCommand(UINT id)
{
    wchar_t path[MAX_PATH];
    switch (id) {
    case ID_UPDATE_SUBS:
        CheckUpdates(TRUE, NULL);
        break;
    case ID_ADD_SUB:
        AddSubscription();
        break;
    case ID_EDIT_PROFILE:
        ProfilePath(path);
        if (FileExists(path)) EditFile(path);
        break;
    case ID_OPEN_DIR:
        ShellExecuteW(NULL, L"open", g_profilesDir, NULL, NULL, SW_SHOWNORMAL);
        break;
    case ID_OPEN_DATA:
        ShellExecuteW(NULL, L"open", g_exeDir, NULL, NULL, SW_SHOWNORMAL);
        break;
    case ID_START:
    case ID_RESTART:
        g_userStopped = FALSE;
        StopCore();
        StartCore(FALSE);
        UpdateTray();
        break;
    case ID_STOP:
        g_userStopped = TRUE;
        StopCore();
        UpdateTray();
        break;
    case ID_LOG:
        if (FileExists(g_logPath)) EditFile(g_logPath);
        else Notify(APP_TITLE, T(S_NO_LOG), FALSE);
        break;
    case ID_SETTINGS:
        EditFile(g_ini);
        break;
    case ID_EXIT:
        DestroyWindow(g_hwnd);
        break;
    default:
        if (id >= ID_PROFILE_BASE && id < ID_PROFILE_BASE + MAX_PROFILES) {
            const wchar_t *name = g_menuProfiles[id - ID_PROFILE_BASE];
            if (_wcsicmp(name, g_profile) || !g_coreRunning) SelectProfile(name);
        }
        break;
    }
}

static void ShowMenu(void)
{
    HMENU m = CreatePopupMenu(), pm = CreatePopupMenu();
    wchar_t buf[MAX_PATH + 64], text[2 * MAX_PATH + 128];
    int n, i, checked = -1;
    POINT pt;
    UINT cmd;

    Fmt(buf, ARRAYSIZE(buf), L"%ls  \x00B7  %ls", g_coreRunning ? T(S_RUNNING) : T(S_STOPPED),
        g_profile[0] ? g_profile : L"-");
    MenuText(buf, text, ARRAYSIZE(text));
    AppendMenuW(m, MF_STRING | MF_GRAYED, ID_STATUS, text);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);

    n = ListProfiles();
    for (i = 0; i < n; i++) {
        MenuText(g_menuProfiles[i], text, ARRAYSIZE(text));
        AppendMenuW(pm, MF_STRING, ID_PROFILE_BASE + i, text);
        if (!_wcsicmp(g_menuProfiles[i], g_profile)) checked = i;
    }
    if (!n) AppendMenuW(pm, MF_STRING | MF_GRAYED, 0, T(S_NO_PROFILES));
    else if (checked >= 0)
        CheckMenuRadioItem(pm, ID_PROFILE_BASE, ID_PROFILE_BASE + n - 1, ID_PROFILE_BASE + checked, MF_BYCOMMAND);
    AppendMenuW(pm, MF_SEPARATOR, 0, NULL);
    AppendMenuW(pm, MF_STRING | (g_updateBusy ? MF_GRAYED : 0), ID_UPDATE_SUBS,
                g_updateBusy ? T(S_UPDATING) : T(S_UPDATE_SUBS));
    AppendMenuW(pm, MF_STRING, ID_ADD_SUB, T(S_ADD_SUB));
    AppendMenuW(pm, MF_STRING | (g_profile[0] ? 0 : MF_GRAYED), ID_EDIT_PROFILE, T(S_EDIT_PROFILE));
    AppendMenuW(pm, MF_STRING, ID_OPEN_DIR, T(S_OPEN_DIR));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)pm, T(S_PROFILES));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);

    if (g_coreRunning) {
        AppendMenuW(m, MF_STRING, ID_RESTART, T(S_RESTART));
        AppendMenuW(m, MF_STRING, ID_STOP, T(S_STOP));
    } else {
        AppendMenuW(m, MF_STRING, ID_START, T(S_START));
    }
    AppendMenuW(m, MF_STRING, ID_LOG, T(S_LOG));
    AppendMenuW(m, MF_STRING, ID_SETTINGS, T(S_SETTINGS));
    AppendMenuW(m, MF_STRING, ID_OPEN_DATA, T(S_OPEN_DATA));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, ID_EXIT, T(S_EXIT));

    GetCursorPos(&pt);
    SetForegroundWindow(g_hwnd);
    cmd = (UINT)TrackPopupMenuEx(m, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, g_hwnd, NULL);
    PostMessageW(g_hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);
    if (cmd) OnCommand(cmd);
}

/* ------------------------------------------------------------------------ window */

static DWORD WINAPI WatchThread(LPVOID param)
{
    HANDLE h = FindFirstChangeNotificationW(g_profilesDir, FALSE,
                                            FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME);
    (void)param;
    if (h == INVALID_HANDLE_VALUE) return 0;
    while (WaitForSingleObject(h, INFINITE) == WAIT_OBJECT_0) {
        PostMessageW(g_hwnd, WM_APP_DIR_CHANGED, 0, 0);
        if (!FindNextChangeNotification(h)) break;
    }
    FindCloseChangeNotification(h);
    return 0;
}

static LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (uMsg == g_msgTaskbarCreated && uMsg) {
        g_trayAdded = FALSE;
        if (!TrayAdd()) SetTimer(hwnd, TIMER_TRAY, 2000, NULL);
        return 0;
    }
    switch (uMsg) {
    case WM_APP_TRAY:
        if (lParam == WM_LBUTTONUP || lParam == WM_RBUTTONUP) ShowMenu();
        return 0;
    case WM_TIMER:
        if (wParam == TIMER_UPDATE) {
            SetTimer(hwnd, TIMER_UPDATE, UPDATE_CHECK_MS, NULL);
            CheckUpdates(FALSE, NULL);
        } else if (wParam == TIMER_DEBOUNCE) {
            wchar_t path[MAX_PATH];
            ULONGLONG mt;
            KillTimer(hwnd, TIMER_DEBOUNCE);
            if (g_coreRunning && g_profile[0]) {
                ProfilePath(path);
                mt = FileMtime(path);
                if (mt && mt != g_profileMtime) ApplyProfile(FALSE);
            }
        } else if (wParam == TIMER_TRAY) {
            if (TrayAdd()) KillTimer(hwnd, TIMER_TRAY);
        }
        return 0;
    case WM_APP_CORE_EXIT:
        OnCoreExit((DWORD)wParam);
        return 0;
    case WM_APP_APPLY_DONE:
        OnApplyDone((ApplyJob *)lParam);
        return 0;
    case WM_APP_SUB_RESULT:
        OnSubResult((SubResult *)lParam);
        return 0;
    case WM_APP_UPDATE_DONE:
        OnUpdateDone((int)wParam, (int)lParam);
        return 0;
    case WM_APP_DIR_CHANGED:
        SetTimer(hwnd, TIMER_DEBOUNCE, 800, NULL);
        return 0;
    case WM_APP_ALREADY:
        Notify(APP_TITLE, T(S_ALREADY_RUNNING), FALSE);
        return 0;
    case WM_APP_QUIT:
        DestroyWindow(hwnd);
        return 0;
    case WM_POWERBROADCAST:
        if (wParam == PBT_APMRESUMEAUTOMATIC) SetTimer(hwnd, TIMER_UPDATE, 15000, NULL);
        return TRUE;
    case WM_QUERYENDSESSION:
        return TRUE;
    case WM_ENDSESSION:
        if (wParam) Shutdown();
        return 0;
    case WM_DESTROY:
        Shutdown();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

static void EnsureIni(void)
{
    const wchar_t *t = g_zh ? kIniZh : kIniEn;
    WORD bom = 0xFEFF;
    DWORD wr;
    HANDLE h;
    if (FileExists(g_ini)) return;
    /* UTF-16 LE with BOM so the Win32 profile APIs keep non-ASCII names intact */
    h = CreateFileW(g_ini, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    WriteFile(h, &bom, sizeof bom, &wr, NULL);
    WriteFile(h, t, (DWORD)(wcslen(t) * sizeof(wchar_t)), &wr, NULL);
    CloseHandle(h);
}

/* Keep all application data next to the executable. */
static void InitPaths(void) {
    wchar_t *slash, p[MAX_PATH];

    GetModuleFileNameW(NULL, g_exePath, MAX_PATH);
    lstrcpynW(g_exeDir, g_exePath, MAX_PATH);
    slash = wcsrchr(g_exeDir, L'\\');
    if (slash) slash[slash == g_exeDir + 2 && g_exeDir[1] == L':' ? 1 : 0] = 0;
    PathJoin(g_ini, MAX_PATH, g_exeDir, L"ClashGUI.ini");
    PathJoin(g_profilesDir, MAX_PATH, g_exeDir, L"profiles");
    PathJoin(p, MAX_PATH, g_exeDir, L"logs");
    CreateDirectoryW(p, NULL);
    PathJoin(g_logPath, MAX_PATH, p, L"core.log");
    PathJoin(p, MAX_PATH, g_exeDir, L"core");
    CreateDirectoryW(p, NULL);
    CreateDirectoryW(g_profilesDir, NULL);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, PWSTR pCmdLine, int nCmdShow) {
	UNREFERENCED_PARAMETER(hPrevInstance);
	UNREFERENCED_PARAMETER(nCmdShow);

	// 定义窗口类的属性
	WNDCLASSEXW wc = { 0 };
	wc.cbSize = sizeof wc;
	wc.lpfnWndProc = WindowProc;   // 设置消息处理函数
	wc.hInstance = hInstance;      // 设置应用程序实例
	wc.lpszClassName = WND_CLASS;  // 设置类名，用于CreateWindow时引用
	wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP));

    wchar_t path[MAX_PATH];
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
    BOOL wantExit = pCmdLine && wcsstr(pCmdLine, L"--exit") != NULL;

    g_inst = hInstance;
    g_str = kStrEn;

    HANDLE mutex = CreateMutexW(NULL, TRUE, MUTEX_NAME);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND other = FindWindowW(WND_CLASS, NULL);
        if (wantExit) {
            /* let --exit tell the running copy to stop its core and shut down */
            int i;
            if (other) PostMessageW(other, WM_APP_QUIT, 0, 0);
            for (i = 0; i < 100 && FindWindowW(WND_CLASS, NULL); i++) Sleep(100);
        } else if (other) {
            PostMessageW(other, WM_APP_ALREADY, 0, 0);
        }
        return 0;
    }
    if (wantExit) return 0;

    InitPaths();
    SetCurrentDirectoryW(g_exeDir);
    EnsureIni();

    GetPrivateProfileStringW(L"General", L"Profile", L"", g_profile, MAX_PATH, g_ini);
    TrimW(g_profile);
    EnsureProfileSelected();

    /* the core (and any `core -t`) dies with us, even if we crash */
    g_job = CreateJobObjectW(NULL, NULL);
    if (g_job) {
        ZeroMemory(&li, sizeof li);
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }

    g_icons[0] = MakeIcon(0x9AA0A6);
    g_icons[1] = MakeIcon(0x2F80ED);

    RegisterClassExW(&wc);
    g_hwnd = CreateWindowExW(0, WND_CLASS, APP_TITLE, WS_OVERLAPPED, 0, 0, 0, 0, NULL, NULL, hInstance, NULL);
    if (!g_hwnd) return 1;

    /* let back-to-back launches reach an elevated instance when we run elevated (TUN) */
    g_msgTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    ChangeWindowMessageFilterEx(g_hwnd, g_msgTaskbarCreated, MSGFLT_ALLOW, NULL);
    ChangeWindowMessageFilterEx(g_hwnd, WM_APP_QUIT, MSGFLT_ALLOW, NULL);
    ChangeWindowMessageFilterEx(g_hwnd, WM_APP_ALREADY, MSGFLT_ALLOW, NULL);
    if (!TrayAdd()) SetTimer(g_hwnd, TIMER_TRAY, 2000, NULL);  /* explorer may not be up yet at logon */

    ProfilePath(path);
    if (g_profile[0] && FileExists(path)) {
        StartCore(FALSE);
    } else {
        if (!g_profile[0] || !IsSubscription(g_profile)) Notify(APP_TITLE, T(S_ERR_NO_PROFILE), FALSE);
    }
    // 否则所选的订阅尚未下载；下面的更新将启动核心

    HANDLE t = CreateThread(NULL, 0, WatchThread, NULL, 0, NULL);
    if (t) CloseHandle(t);
    SetTimer(g_hwnd, TIMER_UPDATE, 3000, NULL);

	// Run the message loop.
	MSG msg = { 0 };
	while (GetMessageW(&msg, NULL, 0, 0) > 0) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
    if (mutex) CloseHandle(mutex);
	// msg.wParam包含PostQuitMessage传递的退出代码，通常返回0表示正常退出
	return (int)msg.wParam;
}
