/*
 * NB 实验室 · 注册机
 *
 * 原生 Win32 实现。生成离线激活码，并可把激活域名指向不可达地址以保持激活状态。
 */

#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <stdint.h>
#include <ctype.h>

#ifndef DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
#define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 ((DPI_AWARENESS_CONTEXT)-4)
#endif

/* ============================================================================
 * SHA-1
 * ==========================================================================*/

typedef struct {
    uint32_t      h[5];
    uint64_t      len;
    unsigned char buf[64];
    size_t        n;
} SHA1_CTX;

static uint32_t rotl32(uint32_t x, int n)
{
    return (x << n) | (x >> (32 - n));
}

static void sha1_init(SHA1_CTX *c)
{
    c->h[0] = 0x67452301;
    c->h[1] = 0xEFCDAB89;
    c->h[2] = 0x98BADCFE;
    c->h[3] = 0x10325476;
    c->h[4] = 0xC3D2E1F0;
    c->len  = 0;
    c->n    = 0;
}

static void sha1_block(SHA1_CTX *c, const unsigned char *p)
{
    uint32_t w[80];
    uint32_t a;
    uint32_t b;
    uint32_t c_hash;
    uint32_t d;
    uint32_t e;
    uint32_t f;
    uint32_t k;
    uint32_t t;
    int      i;

    for (i = 0; i < 16; i++) {
        w[i] = ((uint32_t)p[i * 4]     << 24)
             | ((uint32_t)p[i * 4 + 1] << 16)
             | ((uint32_t)p[i * 4 + 2] << 8)
             | ((uint32_t)p[i * 4 + 3]);
    }
    for (i = 16; i < 80; i++) {
        w[i] = rotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    }

    a  = c->h[0];
    b  = c->h[1];
    c_hash = c->h[2];
    d  = c->h[3];
    e  = c->h[4];

    for (i = 0; i < 80; i++) {
        if (i < 20) {
            f = (b & c_hash) | ((~b) & d);
            k = 0x5A827999;
        } else if (i < 40) {
            f = b ^ c_hash ^ d;
            k = 0x6ED9EBA1;
        } else if (i < 60) {
            f = (b & c_hash) | (b & d) | (c_hash & d);
            k = 0x8F1BBCDC;
        } else {
            f = b ^ c_hash ^ d;
            k = 0xCA62C1D6;
        }

        t  = rotl32(a, 5) + f + e + k + w[i];
        e  = d;
        d  = c_hash;
        c_hash = rotl32(b, 30);
        b  = a;
        a  = t;
    }

    c->h[0] += a;
    c->h[1] += b;
    c->h[2] += c_hash;
    c->h[3] += d;
    c->h[4] += e;
}

static void sha1_update(SHA1_CTX *c, const void *data, size_t len)
{
    const unsigned char *p = (const unsigned char *)data;

    c->len += (uint64_t)len;

    /* 缓冲区未满时先补齐，填满 64 字节即压缩一块 */
    while (len && c->n < 64) {
        c->buf[c->n++] = *p++;
        len--;
    }
    if (c->n == 64) {
        sha1_block(c, c->buf);
        c->n = 0;
    }

    while (len >= 64) {
        sha1_block(c, p);
        p   += 64;
        len -= 64;
    }

    /* 剩余不足一块的字节留在缓冲区，由下一次 update 或 final 继续处理 */
    while (len) {
        c->buf[c->n++] = *p++;
        len--;
        if (c->n == 64) {
            sha1_block(c, c->buf);
            c->n = 0;
        }
    }
}

static void sha1_final(SHA1_CTX *c, unsigned char out[20])
{
    uint64_t      bits;
    unsigned char pad;
    unsigned char zero;
    unsigned char len_bytes[8];
    int           i;

    bits = c->len * 8;
    pad  = 0x80;
    zero = 0;

    /* 填充规则：补 0x80，再补 0x00 至 n == 56，最后写入 8 字节大端长度 */
    sha1_update(c, &pad, 1);
    while (c->n != 56) {
        sha1_update(c, &zero, 1);
    }
    for (i = 0; i < 8; i++) {
        len_bytes[i] = (unsigned char)((bits >> (56 - i * 8)) & 0xff);
    }
    sha1_update(c, len_bytes, 8);

    for (i = 0; i < 5; i++) {
        out[i * 4]     = (unsigned char)(c->h[i] >> 24);
        out[i * 4 + 1] = (unsigned char)(c->h[i] >> 16);
        out[i * 4 + 2] = (unsigned char)(c->h[i] >> 8);
        out[i * 4 + 3] = (unsigned char)(c->h[i]);
    }
}

/* ============================================================================
 * MD5
 * ==========================================================================*/

typedef struct {
    uint32_t      a;
    uint32_t      b;
    uint32_t      c;
    uint32_t      d;
    uint64_t      len;
    unsigned char buf[64];
    size_t        n;
} MD5_CTX;

static const uint32_t MD5_K[64] = {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee,
    0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
    0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be,
    0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
    0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa,
    0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed,
    0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
    0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c,
    0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
    0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05,
    0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039,
    0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
    0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1,
    0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391
};

static const int MD5_S[64] = {
    7,  12, 17, 22, 7,  12, 17, 22, 7,  12, 17, 22, 7,  12, 17, 22,
    5,  9,  14, 20, 5,  9,  14, 20, 5,  9,  14, 20, 5,  9,  14, 20,
    4,  11, 16, 23, 4,  11, 16, 23, 4,  11, 16, 23, 4,  11, 16, 23,
    6,  10, 15, 21, 6,  10, 15, 21, 6,  10, 15, 21, 6,  10, 15, 21
};

static void md5_init(MD5_CTX *x)
{
    x->a   = 0x67452301;
    x->b   = 0xefcdab89;
    x->c   = 0x98badcfe;
    x->d   = 0x10325476;
    x->len = 0;
    x->n   = 0;
}

static void md5_block(MD5_CTX *x, const unsigned char *p)
{
    uint32_t m[16];
    uint32_t a;
    uint32_t b;
    uint32_t c;
    uint32_t d;
    uint32_t f;
    uint32_t tmp;
    int      g;
    int      i;

    for (i = 0; i < 16; i++) {
        m[i] = ((uint32_t)p[i * 4])
             | ((uint32_t)p[i * 4 + 1] << 8)
             | ((uint32_t)p[i * 4 + 2] << 16)
             | ((uint32_t)p[i * 4 + 3] << 24);
    }

    a = x->a;
    b = x->b;
    c = x->c;
    d = x->d;

    for (i = 0; i < 64; i++) {
        if (i < 16) {
            f = (b & c) | (~b & d);
            g = i;
        } else if (i < 32) {
            f = (d & b) | (~d & c);
            g = (5 * i + 1) % 16;
        } else if (i < 48) {
            f = b ^ c ^ d;
            g = (3 * i + 5) % 16;
        } else {
            f = c ^ (b | ~d);
            g = (7 * i) % 16;
        }

        tmp = d;
        d   = c;
        c   = b;
        b   = b + rotl32(a + f + MD5_K[i] + m[g], MD5_S[i]);
        a   = tmp;
    }

    x->a += a;
    x->b += b;
    x->c += c;
    x->d += d;
}

static void md5_update(MD5_CTX *x, const void *data, size_t len)
{
    const unsigned char *p = (const unsigned char *)data;

    x->len += (uint64_t)len;

    while (len && x->n < 64) {
        x->buf[x->n++] = *p++;
        len--;
    }
    if (x->n == 64) {
        md5_block(x, x->buf);
        x->n = 0;
    }

    while (len >= 64) {
        md5_block(x, p);
        p   += 64;
        len -= 64;
    }

    while (len) {
        x->buf[x->n++] = *p++;
        len--;
        if (x->n == 64) {
            md5_block(x, x->buf);
            x->n = 0;
        }
    }
}

static void md5_final(MD5_CTX *x, unsigned char out[16])
{
    uint64_t      bits;
    unsigned char pad;
    unsigned char zero;
    unsigned char len_bytes[8];
    int           i;

    bits = x->len * 8;
    pad  = 0x80;
    zero = 0;

    md5_update(x, &pad, 1);
    while (x->n != 56) {
        md5_update(x, &zero, 1);
    }
    for (i = 0; i < 8; i++) {
        len_bytes[i] = (unsigned char)((bits >> (i * 8)) & 0xff);
    }
    md5_update(x, len_bytes, 8);

    /*
     * MD5 输出为小端序：out[0..3]=a、out[4..7]=b、out[8..11]=c、out[12..15]=d。
     * 按字节交替写入会得到错误的摘要。
     */
    for (i = 0; i < 4; i++) {
        out[i]      = (unsigned char)(x->a >> (i * 8));
        out[4 + i]  = (unsigned char)(x->b >> (i * 8));
        out[8 + i]  = (unsigned char)(x->c >> (i * 8));
        out[12 + i] = (unsigned char)(x->d >> (i * 8));
    }
}

/* ============================================================================
 * 摘要辅助
 * ==========================================================================*/

static void sha1_hex(const void *data, size_t len, char out[41])
{
    static const char hex[] = "0123456789abcdef";

    SHA1_CTX      c;
    unsigned char d[20];
    int           i;

    sha1_init(&c);
    sha1_update(&c, data, len);
    sha1_final(&c, d);

    for (i = 0; i < 20; i++) {
        out[i * 2]     = hex[d[i] >> 4];
        out[i * 2 + 1] = hex[d[i] & 15];
    }
    out[40] = 0;
}

static void md5_hex(const void *data, size_t len, char out[33])
{
    static const char hex[] = "0123456789abcdef";

    MD5_CTX       c;
    unsigned char d[16];
    int           i;

    md5_init(&c);
    md5_update(&c, data, len);
    md5_final(&c, d);

    for (i = 0; i < 16; i++) {
        out[i * 2]     = hex[d[i] >> 4];
        out[i * 2 + 1] = hex[d[i] & 15];
    }
    out[32] = 0;
}

/*
 * 取 md5(src) 十六进制前 4 个字符，逐字符取其 ASCII 码拼成十进制串，再截前 4 位。
 *
 * 每个字符的 ASCII 码为 48-57 或 97-102，拼接后长度 8-12 位，buf[16] 足够。
 * snprintf 返回的是「本应写入的长度」，缓冲区不足时该值大于剩余空间，
 * 后续用 sizeof(buf) - n 计算会下溢，因此每轮判断余量。
 */
static void md5ascii4(const char *src, char out[5])
{
    char  h[33];
    char  buf[16];
    int   n;
    int   i;
    int   wrote;

    md5_hex(src, strlen(src), h);

    n = 0;
    for (i = 0; i < 4; i++) {
        if ((size_t)n >= sizeof(buf) - 1) {
            break;
        }

        wrote = snprintf(buf + n, sizeof(buf) - (size_t)n, "%d", (int)(unsigned char)h[i]);
        if (wrote < 0) {
            break;
        }
        n += wrote;
    }

    if (n < 4) {
        memset(buf, '0', 4);
        n = 4;
    }

    memcpy(out, buf, 4);
    out[4] = 0;
}

/* ============================================================================
 * UTF-8 转宽字符
 *
 * 转换结果放在轮换缓冲里：同一条语句中多次调用 utf8_to_wide() 时，彼此不会覆盖。
 * ==========================================================================*/

#define UTF8_POOL_SLOTS 8
#define UTF8_POOL_CHARS 4096

static wchar_t g_utf8_pool[UTF8_POOL_SLOTS][UTF8_POOL_CHARS];
static int           g_utf8_pool_index   = 0;

static const wchar_t *utf8_to_wide(const char *s)
{
    wchar_t *b;
    int      n;

    b         = g_utf8_pool[g_utf8_pool_index];
    g_utf8_pool_index   = (g_utf8_pool_index + 1) % UTF8_POOL_SLOTS;

    if (!s) {
        b[0] = 0;
        return b;
    }

    n = MultiByteToWideChar(CP_UTF8, 0, s, -1, b, UTF8_POOL_CHARS);
    if (n <= 0) {
        b[0] = 0;
    }
    return b;
}

/* ============================================================================
 * 全局状态
 * ==========================================================================*/

static HINSTANCE g_instance;
static HWND      g_window;
static HWND      g_tab_control;
static HFONT     g_font_ui;
static HFONT     g_font_mono;
static int           g_dpi               = 96;
static HANDLE        g_single_instance   = NULL;

#define MAX_CONTROLS_PER_PAGE 128

static HWND g_page[2][MAX_CONTROLS_PER_PAGE];
static int  g_page_count[2];

/* 激活码页控件 */
static HWND g_label_uuid;
static HWND g_edit_uuid;
static HWND g_label_fingerprint;
static HWND g_edit_fingerprint;
static HWND g_label_days;
static HWND g_edit_days;
static HWND g_button_reload;
static HWND g_button_generate;
static HWND g_static_status;
static HWND g_label_result;
static HWND g_edit_result;

/* 联网阻断页控件 */
static HWND g_label_hosts_title;
static HWND g_button_hosts;
static HWND g_static_hosts_state;
static HWND g_static_description;
static HWND g_static_hosts_message;

/* 设备信息 */
static char g_raw[64][192];
static int           g_raw_count         = 0;
static char g_uuid[64][41];
static int           g_uuid_count        = 0;
static char g_fingerprint[33] = "";

/* 控件标识符 */
#define IDC_EDIT_UUID           1001
#define IDC_EDIT_FINGERPRINT    1002
#define IDC_EDIT_DAYS           1003
#define IDC_EDIT_RESULT         1004
#define IDC_BUTTON_RELOAD       1005
#define IDC_BUTTON_GENERATE     1006
#define IDC_BUTTON_HOSTS        1007
#define IDC_STATIC_STATUS       1008
#define IDC_STATIC_HOSTS_STATE  1009
#define IDC_STATIC_DESCRIPTION  1010
#define IDC_LABEL_HOSTS_TITLE   1011
#define IDC_LABEL_HOSTS_MESSAGE 1012
#define IDC_TAB                  1100

#define WM_APP_LAYOUT (WM_APP + 1)
#define WM_DEV_READY  (WM_APP + 2)
#define WM_DEV_FAILED (WM_APP + 3)

/* 布局边距，单位为 96 DPI 下的逻辑像素 */
#define PAD_X     10
#define PAD_Y     12
#define GAP       7
#define LABEL_PAD 2
#define GROUP_PAD 4
#define BTN_PAD   18

/* 采集超时与输入上限 */
#define CAPTURE_TIMEOUT_MS 25000
#define HOSTS_WAIT_MS      30000
#define MAX_DAYS           9999

/* 把 96 DPI 下的逻辑像素换算成当前 DPI 的物理像素 */
static int scale_for_dpi(int v)
{
    return MulDiv(v, g_dpi, 96);
}

/* ============================================================================
 * 字体度量
 * ==========================================================================*/

static int measure_text_width(const char *utf8, HFONT font)
{
    const wchar_t *w;
    HDC            hdc;
    HFONT          old;
    SIZE           size;

    w    = utf8_to_wide(utf8);
    hdc   = GetDC(NULL);
    old  = (HFONT)SelectObject(hdc, font);
    size.cx = 0;
    size.cy = 0;

    GetTextExtentPoint32W(hdc, w, (int)wcslen(w), &size);

    SelectObject(hdc, old);
    ReleaseDC(NULL, hdc);

    return size.cx;
}

static int measure_font_height(HFONT font)
{
    HDC         hdc;
    HFONT       old;
    TEXTMETRICW tm;

    hdc  = GetDC(NULL);
    old = (HFONT)SelectObject(hdc, font);

    GetTextMetricsW(hdc, &tm);

    SelectObject(hdc, old);
    ReleaseDC(NULL, hdc);

    return tm.tmHeight;
}

/* ============================================================================
 * 控件登记与创建
 * ==========================================================================*/

static void register_control(int page, HWND h)
{
    if (page < 0 || page >= 2) {
        return;
    }
    if (!h) {
        return;
    }
    if (g_page_count[page] >= MAX_CONTROLS_PER_PAGE) {
        return;
    }

    g_page[page][g_page_count[page]] = h;
    g_page_count[page]++;
}

static HWND create_control(int page, const wchar_t *cls, const wchar_t *text, DWORD style,
                    DWORD exstyle, int id, HFONT font, int x, int y, int w, int h)
{
    HWND c;

    c = CreateWindowExW(exstyle, cls, text,
                        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | style,
                        x, y, w, h, g_window, (HMENU)(INT_PTR)id, g_instance, NULL);
    if (!c) {
        return NULL;
    }

    SendMessageW(c, WM_SETFONT, (WPARAM)font, TRUE);

    /*
     * WM_SETFONT 会让单行 EDIT 与 BUTTON 重新计算高度，覆盖创建时传入的值，
     * 因此在这里重新定位一次。z-order 提到 Tab 之上，避免被 Tab 背景遮挡。
     */
    SetWindowPos(c, HWND_TOP, x, y, w, h, SWP_NOACTIVATE);

    register_control(page, c);

    return c;
}

static HWND create_label(int page, int id, const char *utf8, int x, int y, int w, int h)
{
    return create_control(page, L"STATIC", utf8_to_wide(utf8), SS_LEFT | SS_NOPREFIX,
                   0, id, g_font_ui, x, y, w, h);
}

/* ============================================================================
 * 子进程输出捕获
 * ==========================================================================*/

/*
 * 把管道中的可读数据追加到 out，返回新的写入长度。
 * outsz 为总容量，始终保留一个字节用于结尾 0。
 */
static size_t drain_pipe_output(HANDLE pipe_read, char *out, size_t outsz, size_t total)
{
    char  tmp[4096];
    DWORD avail;
    DWORD want;
    DWORD n;
    size_t room;
    size_t take;

    for (;;) {
        avail = 0;
        n     = 0;

        if (!PeekNamedPipe(pipe_read, NULL, 0, NULL, &avail, NULL)) {
            break;
        }
        if (avail == 0) {
            break;
        }

        want = (avail > sizeof(tmp)) ? (DWORD)sizeof(tmp) : avail;
        if (!ReadFile(pipe_read, tmp, want, &n, NULL)) {
            break;
        }
        if (n == 0) {
            break;
        }

        room = (total < outsz) ? (outsz - 1 - total) : 0;
        take = (n < room) ? n : room;
        if (take) {
            memcpy(out + total, tmp, take);
            total += take;
        }
        if (take < n) {
            break;
        }
    }

    return total;
}

static int capture_command_output(const wchar_t *cmd, char *out, size_t outsz, DWORD *exitcode)
{
    SECURITY_ATTRIBUTES sec_attr;
    HANDLE            pipe_read;
    HANDLE            wr;
    HANDLE            nulr;
    STARTUPINFOW      startup_info;
    PROCESS_INFORMATION proc_info;
    wchar_t          *cmdbuf;
    BOOL              ok;
    size_t            total;
    DWORD             start_tick;
    int               exited;
    DWORD             exit_code;

    pipe_read = NULL;
    wr       = NULL;
    nulr     = NULL;

    sec_attr.nLength              = sizeof(sec_attr);
    sec_attr.lpSecurityDescriptor = NULL;
    sec_attr.bInheritHandle       = TRUE;

    if (!CreatePipe(&pipe_read, &wr, &sec_attr, 0)) {
        if (outsz) {
            out[0] = 0;
        }
        if (exitcode) {
            *exitcode = 1;
        }
        return -1;
    }
    SetHandleInformation(pipe_read, HANDLE_FLAG_INHERIT, 0);

    nulr = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       &sec_attr, OPEN_EXISTING, 0, NULL);

    ZeroMemory(&startup_info, sizeof(startup_info));
    ZeroMemory(&proc_info, sizeof(proc_info));
    startup_info.cb          = sizeof(startup_info);
    startup_info.dwFlags     = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    startup_info.hStdOutput  = wr;
    startup_info.hStdError   = wr;
    startup_info.hStdInput   = (nulr != INVALID_HANDLE_VALUE) ? nulr : NULL;
    startup_info.wShowWindow = SW_HIDE;

    /*
     * 统一加 cmd /c 前缀。
     * 直接把 "powershell -NoProfile -Command \"...{$_.Index -eq 0}...\"" 交给
     * CreateProcessW 时，Win32 的参数解析会吃掉 $ 和 {}，PowerShell 收到的是
     * 残缺命令，取不到硬盘序列号。
     */
    cmdbuf = (wchar_t *)malloc((wcslen(cmd) + 16) * sizeof(wchar_t));
    if (!cmdbuf) {
        CloseHandle(pipe_read);
        if (outsz) {
            out[0] = 0;
        }
        if (exitcode) {
            *exitcode = 1;
        }
        return -1;
    }

    wcscpy(cmdbuf, L"cmd /c ");
    wcscat(cmdbuf, cmd);
    ok = CreateProcessW(NULL, cmdbuf, NULL, NULL, TRUE,
                        CREATE_NO_WINDOW, NULL, NULL, &startup_info, &proc_info);
    free(cmdbuf);

    CloseHandle(wr);
    if (nulr != INVALID_HANDLE_VALUE) {
        CloseHandle(nulr);
    }

    if (!ok) {
        CloseHandle(pipe_read);
        if (outsz) {
            out[0] = 0;
        }
        if (exitcode) {
            *exitcode = 1;
        }
        return -1;
    }

    /*
     * 轮询读取子进程输出，超时上限 CAPTURE_TIMEOUT_MS。
     * 用 PeekNamedPipe 探测可读长度后按块读取，子进程退出后再补读一次管道。
     */
    total     = 0;
    start_tick = GetTickCount();
    exited    = 0;

    for (;;) {
        total = drain_pipe_output(pipe_read, out, outsz, total);

        if (WaitForSingleObject(proc_info.hProcess, 30) == WAIT_OBJECT_0) {
            exited = 1;
            break;
        }
        if (GetTickCount() - start_tick > CAPTURE_TIMEOUT_MS) {
            break;
        }
    }

    if (exited) {
        total = drain_pipe_output(pipe_read, out, outsz, total);
    } else {
        TerminateProcess(proc_info.hProcess, 124);
    }

    exit_code = 124;
    GetExitCodeProcess(proc_info.hProcess, &exit_code);

    CloseHandle(pipe_read);
    CloseHandle(proc_info.hProcess);
    CloseHandle(proc_info.hThread);

    if (outsz) {
        out[(total < outsz) ? total : outsz - 1] = 0;
    }
    if (exitcode) {
        *exitcode = exit_code;
    }

    return 0;
}

/* ============================================================================
 * 设备标识采集
 * ==========================================================================*/

static void copy_lowercased(char *dst, const char *src, size_t cap)
{
    size_t i;

    for (i = 0; src[i] && i + 1 < cap; i++) {
        dst[i] = (char)tolower((unsigned char)src[i]);
    }
    dst[i] = 0;
}

static const char *g_blacklist[] = {
    "none", "default string", "to be filled by o.e.m.", "to be filled by oem",
    "o.e.m.", "00000000", "000000000000", "0123456789", "1234567890",
    "123456789", "bsn12345678901234567", "unknown", "standard profile",
    "not specified", "not available", "not defined", "invalid", "n/a", "na",
    "system serial number", "chassis serial number", "no asset tag"
};

static int is_placeholder_value(const char *s)
{
    char low[256];
    int  cnt;
    int  i;

    cnt = (int)(sizeof(g_blacklist) / sizeof(g_blacklist[0]));

    copy_lowercased(low, s, sizeof(low));

    for (i = 0; i < cnt; i++) {
        if (strcmp(low, g_blacklist[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

/*
 * 从 wmic / CIM 的输出里取序列号。
 * 跳过含 serialnumber 的表头行，返回第一行有效内容。
 */
static int parse_serial_output(const char *out, char *dst, size_t cap)
{
    const char *p;
    const char *e;
    size_t      len;
    size_t      line_start;
    size_t      line_len;
    char        line[256];
    char        low[256];

    p      = out;
    dst[0] = 0;

    while (*p) {
        e   = strchr(p, '\n');
        len = e ? (size_t)(e - p) : strlen(p);

        while (len > 0 && (p[len - 1] == '\r' || p[len - 1] == ' ' || p[len - 1] == '\t')) {
            len--;
        }

        line_start = 0;
        while (line_start < len && (p[line_start] == ' ' || p[line_start] == '\t')) {
            line_start++;
        }

        line_len = len - line_start;
        if (line_len >= sizeof(line)) {
            line_len = sizeof(line) - 1;
        }
        memcpy(line, p + line_start, line_len);
        line[line_len] = 0;

        if (line_len > 0) {
            copy_lowercased(low, line, sizeof(low));
            if (!strstr(low, "serialnumber")) {
                strncpy(dst, line, cap - 1);
                dst[cap - 1] = 0;
                return 1;
            }
        }

        if (!e) {
            break;
        }
        p = e + 1;
    }

    return 0;
}

static int read_disk_serial(char *dst, size_t cap)
{
    char  out[8192];
    DWORD exit_code;

    dst[0] = 0;

    /* WMIC 优先；Windows 11 已不再内置该命令，失败时改用 CIM 查询 */
    exit_code = 1;
    capture_command_output(L"wmic diskdrive where \"index=0\" get serialnumber",
                out, sizeof(out), &exit_code);
    if (exit_code == 0 && parse_serial_output(out, dst, cap) && dst[0] && !is_placeholder_value(dst)) {
        return 1;
    }

    dst[0] = 0;
    exit_code = 1;
    capture_command_output(L"powershell -NoProfile -Command \"(Get-CimInstance Win32_DiskDrive | Where-Object {$_.Index -eq 0}).SerialNumber\"",
                out, sizeof(out), &exit_code);
    if (exit_code == 0 && parse_serial_output(out, dst, cap) && dst[0] && !is_placeholder_value(dst)) {
        return 1;
    }

    dst[0] = 0;
    return 0;
}

static int is_hex_digit(char c)
{
    if (c >= '0' && c <= '9') {
        return 1;
    }
    if (c >= 'a' && c <= 'f') {
        return 1;
    }
    if (c >= 'A' && c <= 'F') {
        return 1;
    }
    return 0;
}

/*
 * 判断 MAC 是否属于虚拟化平台。
 * 比较前剔除分隔符并统一大写，避免 "00-50-56" 与 "00:50:56" 因写法不同而漏判。
 */
static int is_virtual_mac_prefix(const char *m)
{
    static const char *oui[] = {
        "000569",   /* VMware */
        "000C29",   /* VMware */
        "001C14",   /* VMware */
        "005056",   /* VMware */
        "00155D",   /* Hyper-V */
        "0003FF",   /* Hyper-V */
        "080027",   /* VirtualBox */
        "001C42",   /* Parallels */
        "00163E"    /* Xen */
    };

    char hex[13];
    int  n;
    int  i;

    n = 0;
    for (i = 0; m[i] && n < 12; i++) {
        char c = m[i];
        if (c == ':' || c == '-' || c == '.') {
            continue;
        }
        hex[n++] = (char)toupper((unsigned char)c);
    }
    hex[n] = 0;

    if (n < 6) {
        return 0;
    }

    for (i = 0; i < (int)(sizeof(oui) / sizeof(oui[0])); i++) {
        if (strncmp(hex, oui[i], 6) == 0) {
            return 1;
        }
    }
    return 0;
}

/*
 * 从 getmac 输出中提取物理网卡 MAC。
 * 保持 getmac 的原始写法（连字符、大写），过滤虚拟网卡前缀并去重。
 */
static int collect_physical_macs(char list[][192], int maxn)
{
    char   out[16384];
    DWORD  exit_code;
    size_t L;
    size_t i;
    int    n;
    int    ok;
    int    g;
    int    dup;
    int    k;
    char   mac[32];
    size_t b;
    char   sep;

    n         = 0;
    out[0]    = 0;
    exit_code = 1;

    if (capture_command_output(L"getmac", out, sizeof(out), &exit_code) != 0 || exit_code != 0) {
        return 0;
    }

    L = strlen(out);
    i = 0;
    while (i + 17 <= L) {
        ok = 1;

        for (g = 0; g < 6; g++) {
            b = i + (size_t)g * 3;
            if (!(is_hex_digit(out[b]) && is_hex_digit(out[b + 1]))) {
                ok = 0;
                break;
            }
            if (g < 5) {
                sep = out[b + 2];
                if (sep != '-' && sep != ':') {
                    ok = 0;
                    break;
                }
            }
        }

        if (ok) {
            memcpy(mac, out + i, 17);
            mac[17] = 0;

            if (!is_virtual_mac_prefix(mac) && !is_placeholder_value(mac)) {
                dup = 0;
                for (k = 0; k < n; k++) {
                    if (_stricmp(list[k], mac) == 0) {
                        dup = 1;
                        break;
                    }
                }
                if (!dup && n < maxn) {
                    snprintf(list[n], 192, "%.190s", mac);
                    n++;
                }
            }

            i += 17;
            continue;
        }

        i++;
    }

    return n;
}

/*
 * 采集设备信息，写入 g_raw / g_uuid / g_fingerprint。
 * 顺序固定为：系统盘序列号在前，各网卡 MAC 在后（按 getmac 输出顺序）。
 *
 * g_raw 最多 64 条，g_uuid 每条 41 字节（40 位十六进制 + 结尾 0），
 * 拼接缓冲因此需要 64 × 40 + 1 字节。
 */
static int read_device_info(void)
{
    char   serial[192];
    char   macs[32][192];
    char   src[1024];
    char   cat[64 * 41];
    int    mac_count;
    int    i;
    size_t pos;
    size_t l;

    g_raw_count           = 0;
    g_uuid_count          = 0;
    g_fingerprint[0] = 0;

    if (read_disk_serial(serial, sizeof(serial)) && g_raw_count < 64) {
        snprintf(g_raw[g_raw_count], 192, "%.190s", serial);
        g_raw_count++;
    }

    mac_count = collect_physical_macs(macs, 32);
    for (i = 0; i < mac_count && g_raw_count < 64; i++) {
        snprintf(g_raw[g_raw_count], 192, "%.190s", macs[i]);
        g_raw_count++;
    }

    /* uuid[i] = sha1(["browser","javascript","<原始值>"]) */
    for (i = 0; i < g_raw_count; i++) {
        snprintf(src, sizeof(src), "[\"browser\",\"javascript\",\"%.500s\"]", g_raw[i]);
        sha1_hex(src, strlen(src), g_uuid[i]);
        g_uuid_count++;
    }

    /* I = md5(uuid[0] + uuid[1] + ...) */
    if (g_uuid_count > 0) {
        pos    = 0;
        cat[0] = 0;

        for (i = 0; i < g_uuid_count; i++) {
            l = strlen(g_uuid[i]);
            if (pos + l >= sizeof(cat)) {
                break;
            }
            memcpy(cat + pos, g_uuid[i], l);
            pos += l;
        }
        cat[pos] = 0;

        md5_hex(cat, pos, g_fingerprint);
    }

    return g_raw_count;
}

/* ============================================================================
 * 激活码生成
 * ==========================================================================*/

typedef struct {
    const char *name;
    const char *pid;
    const char *app;
} Subject;

/*
 * 学科表。
 * app 字段标明该学科属于哪个客户端程序，用于生成结果的分组；
 * 输出顺序由 g_apps 决定，与本表排列顺序无关。
 */
static const Subject g_subjects[] = {
    { "初中物理", "CZWlTE4lVgz9",    "phy"  },
    { "高中物理", "GZWLcJQXfD9W",    "phy"  },
    { "初中化学", "CZHXNDZHTa75",    "chem" },
    { "高中化学", "GZHXXV8IClkO",    "chem" },
    { "初中生物", "JuFhE84jRhEh",    "bio"  },
    { "高中生物", "EjEViMk33jNr",    "bio"  },
    { "小学科学", "iwjngieNGEAiEI2", "sci"  }
};

#define SUBJECT_COUNT ((int)(sizeof(g_subjects) / sizeof(g_subjects[0])))

/* 客户端程序分组，决定输出顺序与标题 */
static const struct {
    const char *title;
    const char *app;
} g_apps[] = {
    { "【NB物理实验】", "phy"  },
    { "【NB化学实验】", "chem" },
    { "【NB生物实验】", "bio"  },
    { "【NB科学实验】", "sci"  }
};

#define APP_GROUP_COUNT ((int)(sizeof(g_apps) / sizeof(g_apps[0])))

/*
 * 生成激活码文本。
 * 每写完一行检查剩余容量，空间不足时停止写入，避免 pos 超过 cap 后 cap - pos 下溢。
 */
/*
 * 生成激活码文本。
 * 按 g_apps 的分组顺序输出，组内按 g_subjects 的排列顺序。
 *
 * 缓冲区容量不足时停止写入并截断，返回值说明是否完整生成：
 *   1 = 全部写入
 *   0 = 设备信息缺失，或缓冲区不足以容纳全部分组
 */
static int build_activation_text(int days, char *out, size_t cap)
{
    char   DD[8];
    char   D[8];
    char   S[8];
    char   C[8];
    char   raw_md5_src[256];
    char   code[32];
    size_t pos;
    int    a;
    int    i;
    int    emitted;
    int    group_start;
    int    wrote;
    size_t len;

    if (g_uuid_count == 0 || g_fingerprint[0] == 0) {
        return 0;
    }
    if (!out || cap < 32) {
        return 0;
    }

    snprintf(DD, sizeof(DD), "%04d", days);
    md5ascii4(g_fingerprint, D);

    pos     = 0;
    out[0]  = 0;
    emitted = 0;

    for (a = 0; a < APP_GROUP_COUNT; a++) {
        group_start = (int)pos;

        for (i = 0; i < SUBJECT_COUNT; i++) {
            if (strcmp(g_subjects[i].app, g_apps[a].app) != 0) {
                continue;
            }

            /* 先确认 pos 未越界，避免 cap - pos 无符号下溢 */
            if (pos >= cap) {
                out[cap - 1] = 0;
                return 0;
            }
            if (cap - pos < 64) {
                out[cap - 1] = 0;
                return 0;
            }

            snprintf(raw_md5_src, sizeof(raw_md5_src), "%s%s%s",
                     g_fingerprint, DD, g_subjects[i].pid);
            md5ascii4(g_subjects[i].pid, S);
            md5ascii4(raw_md5_src, C);
            snprintf(code, sizeof(code), "%s%s%s%s", D, DD, S, C);

            /* 组内第一条前输出标题；相邻两组之间留一个空行 */
            if ((int)pos == group_start) {
                if (emitted) {
                    wrote = snprintf(out + pos, cap - pos, "\r\n");
                    if (wrote < 0 || (size_t)wrote >= cap - pos) {
                        out[cap - 1] = 0;
                        return 0;
                    }
                    pos += (size_t)wrote;
                }

                wrote = snprintf(out + pos, cap - pos, "%s\r\n", g_apps[a].title);
                if (wrote < 0 || (size_t)wrote >= cap - pos) {
                    out[cap - 1] = 0;
                    return 0;
                }
                pos += (size_t)wrote;
            }

            wrote = snprintf(out + pos, cap - pos,
                             "    %s  %.4s-%.4s-%.4s-%.4s\r\n",
                             g_subjects[i].name,
                             code, code + 4, code + 8, code + 12);
            if (wrote < 0 || (size_t)wrote >= cap - pos) {
                out[cap - 1] = 0;
                return 0;
            }
            pos += (size_t)wrote;

            emitted = 1;
        }
    }

    /* 去掉末尾多余的换行，保持输出不以空行结尾 */
    len = strlen(out);
    while (len >= 2 && out[len - 2] == '\r' && out[len - 1] == '\n') {
        out[len - 2] = 0;
        len -= 2;
    }

    return 1;
}

/* ============================================================================
 * hosts 阻断
 * ==========================================================================*/

#define HOSTS_START "# NBLAB-ACTIVATION-BLOCK-START"
#define HOSTS_END   "# NBLAB-ACTIVATION-BLOCK-END"

static void get_hosts_path(wchar_t *dst, size_t cch)
{
    DWORD   n;
    wchar_t win[MAX_PATH];

    /* 允许环境变量覆盖路径，用于对临时文件做逻辑测试 */
    n = GetEnvironmentVariableW(L"NBLAB_HOSTS_PATH", dst, (DWORD)cch);
    if (n > 0 && n < cch) {
        return;
    }

    GetWindowsDirectoryW(win, MAX_PATH);
    _snwprintf(dst, cch, L"%s\\System32\\drivers\\etc\\hosts", win);
    dst[cch - 1] = 0;
}

static char *read_whole_file(const wchar_t *path, size_t *out_len)
{
    FILE  *f;
    long   size;
    char  *buf;
    size_t read_len;

    f = _wfopen(path, L"rb");
    if (!f) {
        *out_len = 0;
        return NULL;
    }

    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0) {
        size = 0;
    }

    buf = (char *)malloc((size_t)size + 1);
    if (!buf) {
        fclose(f);
        *out_len = 0;
        return NULL;
    }

    read_len = (size > 0) ? fread(buf, 1, (size_t)size, f) : 0;
    fclose(f);

    buf[read_len] = 0;
    *out_len = read_len;

    return buf;
}

typedef struct {
    size_t cstart;   /* 去空白后的起始 */
    size_t clen;     /* 去空白后的长度 */
    size_t tstart;   /* 整行起始 */
    size_t tend;     /* 整行结束（含换行） */
} Line;

static int split_into_lines(const char *buf, size_t len, Line **out_lines, size_t *out_count)
{
    size_t cap;
    size_t n;
    size_t ls_start;
    size_t i;
    size_t cend;
    Line  *ls;
    Line  *nl;

    cap      = 64;
    n        = 0;
    ls_start = 0;
    i        = 0;

    ls = (Line *)malloc(cap * sizeof(Line));
    if (!ls) {
        return 0;
    }

    while (i < len) {
        if (buf[i] == '\n') {
            cend = i;
            if (cend > ls_start && buf[cend - 1] == '\r') {
                cend--;
            }

            if (n >= cap) {
                cap *= 2;
                nl = (Line *)realloc(ls, cap * sizeof(Line));
                if (!nl) {
                    free(ls);
                    return 0;
                }
                ls = nl;
            }

            ls[n].cstart = ls_start;
            ls[n].clen   = cend - ls_start;
            ls[n].tstart = ls_start;
            ls[n].tend   = i + 1;
            n++;

            ls_start = i + 1;
        }
        i++;
    }

    if (ls_start < len) {
        cend = len;
        if (cend > ls_start && buf[cend - 1] == '\r') {
            cend--;
        }

        if (n >= cap) {
            cap *= 2;
            nl = (Line *)realloc(ls, cap * sizeof(Line));
            if (!nl) {
                free(ls);
                return 0;
            }
            ls = nl;
        }

        ls[n].cstart = ls_start;
        ls[n].clen   = cend - ls_start;
        ls[n].tstart = ls_start;
        ls[n].tend   = len;
        n++;
    }

    *out_lines = ls;
    *out_count     = n;

    return 1;
}

static int line_equals_marker(const char *buf, const Line *ln, const char *marker)
{
    size_t marker_len;
    size_t s;
    size_t e;

    marker_len = strlen(marker);
    s          = ln->cstart;
    e          = ln->cstart + ln->clen;

    while (s < e && (buf[s] == ' ' || buf[s] == '\t')) {
        s++;
    }
    while (e > s && (buf[e - 1] == ' ' || buf[e - 1] == '\t')) {
        e--;
    }

    if (e - s != marker_len) {
        return 0;
    }
    return memcmp(buf + s, marker, marker_len) == 0;
}

/* 判定阻断状态：START 与 END 成对出现，且 END 位于 START 之后 */
static int hosts_block_active(void)
{
    wchar_t hp[MAX_PATH];
    size_t  len;
    char   *buf;
    int     state;
    int     blocked;
    Line   *ls;
    size_t  n;
    size_t  i;

    len = 0;
    get_hosts_path(hp, MAX_PATH);

    buf = read_whole_file(hp, &len);
    if (!buf) {
        return 0;
    }

    state   = 0;
    blocked = 0;
    ls      = NULL;
    n       = 0;

    if (split_into_lines(buf, len, &ls, &n)) {
        for (i = 0; i < n; i++) {
            if (line_equals_marker(buf, &ls[i], HOSTS_START)) {
                state = 1;
            } else if (line_equals_marker(buf, &ls[i], HOSTS_END)) {
                if (state == 1) {
                    blocked = 1;
                    break;
                }
            }
        }
        free(ls);
    }

    free(buf);

    return blocked;
}

static int hosts_block_remove(void)
{
    wchar_t hp[MAX_PATH];
    size_t  len;
    char   *buf;
    Line   *ls;
    size_t  n;
    char   *out;
    size_t  write_pos;
    size_t  i;
    size_t  j;
    int     found;
    int     changed;
    int     ret;
    FILE   *f;
    const char *data;
    size_t  want;
    size_t  wr;
    int     flushok;
    size_t  span;

    len = 0;
    get_hosts_path(hp, MAX_PATH);

    buf = read_whole_file(hp, &len);
    if (!buf) {
        return 1;   /* 文件不存在视为成功 */
    }

    ls = NULL;
    n  = 0;
    if (!split_into_lines(buf, len, &ls, &n)) {
        free(buf);
        return 0;
    }

    out = (char *)malloc(len + 16);
    if (!out) {
        free(ls);
        free(buf);
        return 0;
    }

    write_pos = 0;
    i         = 0;
    changed = 0;

    while (i < n) {
        if (line_equals_marker(buf, &ls[i], HOSTS_START)) {
            j     = i + 1;
            found = 0;
            while (j < n) {
                if (line_equals_marker(buf, &ls[j], HOSTS_END)) {
                    found = 1;
                    break;
                }
                j++;
            }

            if (found) {
                /* 标记成对时整段删除，含两端标记行 */
                i = j + 1;
            } else {
                /* 仅有 START 时只删该行，其余内容原样保留 */
                i++;
            }
            changed = 1;
            continue;
        }

        if (line_equals_marker(buf, &ls[i], HOSTS_END)) {
            /* 仅有 END 时只删该行 */
            i++;
            changed = 1;
            continue;
        }

        span = ls[i].tend - ls[i].tstart;
        memcpy(out + write_pos, buf + ls[i].tstart, span);
        write_pos += span;
        i++;
    }

    free(ls);

    /*
     * 原地截断写入。etc 目录不允许创建新文件，只能以 "wb" 重写同一文件。
     * 删除后内容为空说明原文件只有标记段，此时写回一个换行，避免 hosts 变成 0 字节。
     */
    ret = 1;
    if (changed) {
        f = _wfopen(hp, L"wb");
        if (!f) {
            ret = 0;
        } else {
            data = (write_pos == 0) ? "\r\n" : out;
            want = (write_pos == 0) ? 2 : write_pos;
            wr   = fwrite(data, 1, want, f);
            flushok = (fflush(f) == 0);
            fclose(f);

            if (wr != want || !flushok) {
                ret = 0;
            }
        }
    }

    free(out);
    free(buf);

    return ret;
}

static int hosts_block_append(void)
{
    wchar_t     hp[MAX_PATH];
    static const char block[] =
        "# NBLAB-ACTIVATION-BLOCK-START\r\n"
        "0.0.0.1 activate-offline-backend.nobook.com\r\n"
        "0.0.0.1 activate-offline-backend.noteach.com.cn\r\n"
        "0.0.0.1 activate-offline.nobook.com\r\n"
        "0.0.0.1 activate-offline.noteach.com.cn\r\n"
        "# NBLAB-ACTIVATION-BLOCK-END\r\n";
    int         need_newline;
    FILE       *read_file;
    FILE       *f;
    long        size;
    int         ok;

    get_hosts_path(hp, MAX_PATH);

    if (hosts_block_active()) {
        return 1;   /* 已有配对，不重复追加 */
    }

    /*
     * 仅当文件非空且末尾不是换行符时补一个换行，避免标记行与上一行粘连。
     * 不写前置空行，反复开关不会累积空白行。
     */
    need_newline = 0;
    read_file = _wfopen(hp, L"rb");
    if (read_file) {
        if (fseek(read_file, 0, SEEK_END) == 0) {
            size = ftell(read_file);
            if (size > 0 && fseek(read_file, -1, SEEK_END) == 0) {
                need_newline = (fgetc(read_file) != '\n');
            }
        }
        fclose(read_file);
    }

    f = _wfopen(hp, L"ab");
    if (!f) {
        return 0;
    }

    if (need_newline) {
        fwrite("\r\n", 1, 2, f);
    }
    fwrite(block, 1, sizeof(block) - 1, f);

    ok = (fflush(f) == 0);
    fclose(f);

    return ok ? 1 : 0;
}

static int is_running_elevated(void)
{
    HANDLE        tok;
    TOKEN_ELEVATION el;
    DWORD         size;
    int           r;

    tok = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
        return 0;
    }

    el.TokenIsElevated = 0;
    size = 0;
    r  = 0;
    if (GetTokenInformation(tok, TokenElevation, &el, sizeof(el), &size)) {
        r = el.TokenIsElevated ? 1 : 0;
    }

    CloseHandle(tok);
    return r;
}

/* ============================================================================
 * 界面状态更新
 * ==========================================================================*/

/*
 * 切换页面：只切换控件可见性。
 * 控件在创建时已通过 SetWindowPos(c, HWND_TOP, ...) 置于 Tab 之上，
 * SW_SHOW / SW_HIDE 不改变 z-order，页间互不遮挡。
 */
static void show_page(int page)
{
    int  p;
    int  i;
    HWND c;

    for (p = 0; p < 2; p++) {
        for (i = 0; i < g_page_count[p]; i++) {
            c = g_page[p][i];
            if (!c) {
                continue;
            }
            ShowWindow(c, (p == page) ? SW_SHOW : SW_HIDE);
        }
    }
}

/*
 * 设置 STATIC 文本并强制重绘。
 * 控件背景由 WM_CTLCOLORSTATIC 提供；文字变短时旧内容须被完整覆盖，
 * 因此重绘时一并擦除背景，确保新旧内容不叠加。
 */
static void set_control_text(HWND h, const wchar_t *w)
{
    if (!h) {
        return;
    }
    SetWindowTextW(h, w);
    RedrawWindow(h, NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_UPDATENOW);
}

static void set_status_text(const char *utf8)
{
    if (g_static_status) {
        set_control_text(g_static_status, utf8_to_wide(utf8));
    }
}

static void set_hosts_message(const char *utf8)
{
    if (g_static_hosts_message) {
        set_control_text(g_static_hosts_message, utf8_to_wide(utf8));
    }
}

static void refresh_hosts_state(void)
{
    int on;

    if (!g_static_hosts_state) {
        return;
    }

    on = hosts_block_active();
    set_control_text(g_static_hosts_state, on ? utf8_to_wide("当前状态：已阻断") : utf8_to_wide("当前状态：未阻断"));

    if (g_button_hosts) {
        SetWindowTextW(g_button_hosts, on ? utf8_to_wide("关闭阻断") : utf8_to_wide("开启阻断"));
        InvalidateRect(g_button_hosts, NULL, TRUE);
    }
}

/* ============================================================================
 * 后台采集
 * ==========================================================================*/

/* 采集进行中标志；非零时界面线程不再发起新的采集 */
static volatile LONG g_device_busy = 0;

static DWORD WINAPI device_reader_thread(LPVOID param)
{
    int n;

    (void)param;

    n = read_device_info();
    InterlockedExchange(&g_device_busy, 0);

    PostMessageW(g_window, (n > 0) ? WM_DEV_READY : WM_DEV_FAILED, 0, 0);
    return 0;
}

/* 把已采集的数据写入控件；采集未完成时控件保持空白 */
static void refresh_device_ui(void)
{
    char   buf[64 * 48];
    size_t pos;
    int    i;
    int    wrote;

    if (g_edit_uuid) {
        pos    = 0;
        buf[0] = 0;

        for (i = 0; i < g_uuid_count; i++) {
            wrote = snprintf(buf + pos, sizeof(buf) - pos,
                             "%s%s", (i ? "\r\n" : ""), g_uuid[i]);
            if (wrote < 0 || (size_t)wrote >= sizeof(buf) - pos) {
                break;
            }
            pos += (size_t)wrote;
        }

        SetWindowTextW(g_edit_uuid, utf8_to_wide(buf));
    }

    if (g_edit_fingerprint) {
        SetWindowTextW(g_edit_fingerprint, utf8_to_wide(g_fingerprint));
    }
}

/*
 * 启动后台采集。
 * 已有数据且非强制时直接刷新界面；采集进行中则忽略本次请求。
 * force 为真表示丢弃旧数据重新采集，由「重新读取」按钮使用。
 */
static void start_device_read(int force)
{
    HANDLE thread_handle;
    int    n;

    if (!force && g_uuid_count > 0) {
        refresh_device_ui();
        set_status_text("已读取设备信息");
        return;
    }

    if (InterlockedCompareExchange(&g_device_busy, 1, 0) != 0) {
        set_status_text("正在读取设备信息…");
        return;
    }

    g_uuid_count          = 0;
    g_fingerprint[0] = 0;
    set_status_text("正在读取设备信息…");

    thread_handle = CreateThread(NULL, 0, device_reader_thread, NULL, 0, NULL);
    if (thread_handle) {
        CloseHandle(thread_handle);
        return;
    }

    /* 线程创建失败时退回同步采集，避免界面无响应 */
    n = read_device_info();
    InterlockedExchange(&g_device_busy, 0);
    refresh_device_ui();
    set_status_text(n > 0 ? "已读取设备信息" : "未能读取设备信息");
}

/* ============================================================================
 * 按钮动作
 * ==========================================================================*/

static int count_subject_codes(void)
{
    int k;
    int m;
    int n;

    n = 0;
    for (k = 0; k < APP_GROUP_COUNT; k++) {
        for (m = 0; m < SUBJECT_COUNT; m++) {
            if (strcmp(g_subjects[m].app, g_apps[k].app) == 0) {
                n++;
            }
        }
    }
    return n;
}

static void on_generate_codes(void)
{
    int    days;
    wchar_t db[32];
    wchar_t nb[16];
    int    v;
    char   result[8192];
    char   msg[64];

    if (g_uuid_count == 0 || g_fingerprint[0] == 0) {
        set_status_text("设备信息尚未读取完成");
        return;
    }

    days = MAX_DAYS;
    if (g_edit_days) {
        db[0] = 0;
        GetWindowTextW(g_edit_days, db, 32);

        v = _wtoi(db);
        if (v < 1) {
            v = 1;
        }
        if (v > MAX_DAYS) {
            v = MAX_DAYS;
        }
        days = v;

        _snwprintf(nb, 16, L"%d", days);
        SetWindowTextW(g_edit_days, nb);
    }

    /*
     * 设备信息缺失已在函数开头拦截，此处返回 0 只可能是缓冲区容量不足。
     */
    if (build_activation_text(days, result, sizeof(result))) {
        if (g_edit_result) {
            SetWindowTextW(g_edit_result, utf8_to_wide(result));
        }
        snprintf(msg, sizeof(msg), "已生成 %d 条激活码", count_subject_codes());
        set_status_text(msg);
    } else {
        if (g_edit_result) {
            SetWindowTextW(g_edit_result, utf8_to_wide("生成失败：结果超出缓冲区"));
        }
        set_status_text("生成失败：结果超出缓冲区");
    }
}

/*
 * 切换 hosts 阻断状态。
 * 状态提示与「当前状态」都写在本页，不复用页 0 的状态栏。
 */
static void on_toggle_hosts_block(void)
{
    int             want_on;
    int             ok;
    wchar_t         exe[MAX_PATH];
    SHELLEXECUTEINFOW sei;
    DWORD           err;
    int             exit_code;
    DWORD           wait;
    DWORD           child_exit;

    want_on = !hosts_block_active();

    if (is_running_elevated()) {
        set_hosts_message(want_on ? "正在写入 hosts…" : "正在移除阻断段…");
        ok = want_on ? hosts_block_append() : hosts_block_remove();
        refresh_hosts_state();

        if (ok) {
            set_hosts_message(want_on ? "已成功阻断" : "已恢复联网");
        } else {
            set_hosts_message(want_on ? "阻断失败：无法写入 hosts" : "恢复失败：无法写入 hosts");
        }
        return;
    }

    /* 未提权时以 runas 启动自身子进程，由子进程完成写入 */
    set_hosts_message("正在请求管理员权限…");

    exe[0] = 0;
    GetModuleFileNameW(NULL, exe, MAX_PATH);

    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize       = sizeof(sei);
    sei.fMask        = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    sei.lpVerb       = L"runas";
    sei.lpFile       = exe;
    sei.lpParameters = want_on ? L"--hosts-block-on" : L"--hosts-block-off";
    sei.nShow        = SW_HIDE;

    if (!ShellExecuteExW(&sei)) {
        err = GetLastError();
        if (err == ERROR_CANCELLED) {
            set_hosts_message("已取消授权");
        } else {
            set_hosts_message("无法启动提权进程");
        }
        refresh_hosts_state();
        return;
    }

    /* 提权子进程结束后，按其退出码判定是否成功 */
    exit_code = -1;
    if (sei.hProcess) {
        wait = WaitForSingleObject(sei.hProcess, HOSTS_WAIT_MS);
        child_exit = 1;
        GetExitCodeProcess(sei.hProcess, &child_exit);
        CloseHandle(sei.hProcess);

        if (wait == WAIT_TIMEOUT) {
            set_hosts_message("操作超时");
            refresh_hosts_state();
            return;
        }
        exit_code = (int)child_exit;
    }

    refresh_hosts_state();

    if (exit_code == 0) {
        set_hosts_message(want_on ? "已成功阻断" : "已恢复联网");
    } else {
        set_hosts_message(want_on ? "阻断失败：写入 hosts 未成功" : "恢复失败：写入 hosts 未成功");
    }
}

/* ============================================================================
 * 布局
 * ==========================================================================*/

static void layout_activation_page(int x, int y, int w, int h)
{
    int text_height_ui;
    int text_height_mono;
    int label_h;
    int edit_h;
    int btn_h;
    int gap;
    int pos_y;
    int bottom;
    int uuid_h;
    int reload_w;
    int label_days_w;
    int days_w;
    int row_h;
    int label_top;
    int edit_top;
    int edit_x;
    int gen_w;
    int result_h;

    text_height_ui   = measure_font_height(g_font_ui);
    text_height_mono = measure_font_height(g_font_mono);

    label_h = text_height_ui + scale_for_dpi(3);
    edit_h  = text_height_ui + scale_for_dpi(9);
    btn_h   = text_height_ui + scale_for_dpi(13);
    gap    = scale_for_dpi(GAP);

    pos_y     = y;
    bottom = y + h;

    if (g_label_uuid) {
        SetWindowPos(g_label_uuid, g_tab_control, x, pos_y, w, label_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    pos_y += label_h + scale_for_dpi(LABEL_PAD);

    /* UUID 框固定为三行高度；行数超出时使用垂直滚动，界面高度不随数据量变化 */
    uuid_h = text_height_mono * 3 + scale_for_dpi(10);
    if (g_edit_uuid) {
        SetWindowPos(g_edit_uuid, g_tab_control, x, pos_y, w, uuid_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    pos_y += uuid_h + gap;

    if (g_label_fingerprint) {
        SetWindowPos(g_label_fingerprint, g_tab_control, x, pos_y, w, label_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    pos_y += label_h + scale_for_dpi(LABEL_PAD);
    if (g_edit_fingerprint) {
        SetWindowPos(g_edit_fingerprint, g_tab_control, x, pos_y, w, edit_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    pos_y += edit_h + gap;

    reload_w = measure_text_width("重新读取", g_font_ui) + scale_for_dpi(30);
    if (reload_w < scale_for_dpi(96)) {
        reload_w = scale_for_dpi(96);
    }
    if (g_button_reload) {
        SetWindowPos(g_button_reload, g_tab_control, x, pos_y, reload_w, btn_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    pos_y += btn_h + gap;

    /*
     * 一行三项：有效天数标签、天数输入框、生成按钮。
     * 三者高度不同（标签 label_h、输入框 edit_h、按钮 btn_h），
     * 因此各自在本行内垂直居中，视觉中心线保持一致。
     *
     * 标签与输入框间距 4px；
     * 生成按钮与输入框间距 18px。
     */
    label_days_w = measure_text_width("有效天数", g_font_ui) + scale_for_dpi(LABEL_PAD);
    days_w    = measure_text_width("9999", g_font_ui) + scale_for_dpi(34);
    row_h     = btn_h;
    label_top   = pos_y + (row_h - label_h) / 2;
    edit_top  = pos_y + (row_h - edit_h) / 2;

    if (g_label_days) {
        SetWindowPos(g_label_days, g_tab_control, x, label_top, label_days_w, label_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    edit_x = x + label_days_w + scale_for_dpi(GROUP_PAD);

    /*
     * EDIT 处理 WM_SETFONT 时会按字体重算高度，SetWindowPos 的值被丢弃，
     * 这里用 MoveWindow 强制一次。
     */
    if (g_edit_days) {
        MoveWindow(g_edit_days, edit_x, edit_top, days_w, edit_h, TRUE);
    }

    gen_w = measure_text_width("生成激活码", g_font_ui) + scale_for_dpi(30);
    if (gen_w < scale_for_dpi(110)) {
        gen_w = scale_for_dpi(110);
    }
    if (g_button_generate) {
        SetWindowPos(g_button_generate, g_tab_control, edit_x + days_w + scale_for_dpi(BTN_PAD), pos_y, gen_w, row_h,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    pos_y += row_h + gap;

    if (g_static_status) {
        SetWindowPos(g_static_status, g_tab_control, x, pos_y, w, label_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    pos_y += label_h + gap;

    if (g_label_result) {
        SetWindowPos(g_label_result, g_tab_control, x, pos_y, w, label_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    pos_y += label_h + scale_for_dpi(LABEL_PAD);

    result_h = bottom - pos_y;
    if (result_h < edit_h * 2) {
        result_h = edit_h * 2;
    }
    if (g_edit_result) {
        SetWindowPos(g_edit_result, g_tab_control, x, pos_y, w, result_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

static void layout_hosts_page(int x, int y, int w, int h)
{
    int text_height_ui;
    int label_h;
    int btn_h;
    int gap;
    int pos_y;
    int block_w;
    int used;
    int avail;
    int desc_h;

    text_height_ui   = measure_font_height(g_font_ui);
    label_h = text_height_ui + scale_for_dpi(3);
    btn_h   = text_height_ui + scale_for_dpi(13);
    gap    = scale_for_dpi(GAP);

    pos_y = y;

    if (g_label_hosts_title) {
        SetWindowPos(g_label_hosts_title, g_tab_control, x, pos_y, w, label_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    pos_y += label_h + gap;

    /* 阻断按钮与状态文字同行，两者垂直居中 */
    block_w = measure_text_width("关闭阻断", g_font_ui) + scale_for_dpi(40);
    if (block_w < scale_for_dpi(120)) {
        block_w = scale_for_dpi(120);
    }
    if (g_button_hosts) {
        SetWindowPos(g_button_hosts, g_tab_control, x, pos_y, block_w, btn_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (g_static_hosts_state) {
        SetWindowPos(g_static_hosts_state, g_tab_control,
                     x + block_w + scale_for_dpi(GROUP_PAD),
                     pos_y + (btn_h - text_height_ui) / 2,
                     w - block_w - scale_for_dpi(GROUP_PAD),
                     text_height_ui,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    pos_y += btn_h + gap;

    if (g_static_hosts_message) {
        SetWindowPos(g_static_hosts_message, g_tab_control, x, pos_y, w, label_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    pos_y += label_h + gap;

    /* 说明文字按内容所需高度给框；剩余高度不足时收缩，避免最后一行被裁掉 */
    used  = text_height_ui * 10 + scale_for_dpi(16);
    avail = (y + h) - pos_y;
    desc_h = (used < avail) ? used : avail;
    if (desc_h < text_height_ui * 3) {
        desc_h = text_height_ui * 3;
    }
    if (g_static_description) {
        SetWindowPos(g_static_description, g_tab_control, x, pos_y, w, desc_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

static void layout_window(void)
{
    RECT rect;
    int  client_w;
    int  client_h;
    int  padX;
    int  padY;
    int  tabH;
    int  pos_x;
    int  pos_y;
    int  cwid;
    int  chgt;
    int  p;
    int  i;

    GetClientRect(g_window, &rect);
    client_w = rect.right - rect.left;
    client_h = rect.bottom - rect.top;

    /*
     * 水平与垂直边距分开：上下用 padY，左右用 padX。
     * 两者取同一个值时，左右会显得过宽，而上下反而偏紧。
     */
    padX = scale_for_dpi(PAD_X);
    padY = scale_for_dpi(PAD_Y);

    /*
     * Tab 只占标签头一条高度，不铺满客户区。
     * TabControl 会把控件矩形超出标签的部分绘制成自身背景色（#F9F9F9），
     * 与窗口背景（#F0F0F0）不同，高度过大时下方会露出一条灰带。
     */
    tabH = measure_font_height(g_font_ui) + scale_for_dpi(4);
    if (tabH < scale_for_dpi(20)) {
        tabH = scale_for_dpi(20);
    }
    if (g_tab_control) {
        SetWindowPos(g_tab_control, HWND_TOP, padX, padY, client_w - 2 * padX, tabH, SWP_NOACTIVATE);
    }

    /* 内容区左右留 padX，上与 Tab、下与窗口边缘各留 padY */
    pos_x   = padX;
    pos_y   = padY + tabH + padY;
    cwid = client_w - 2 * padX;
    chgt = client_h - pos_y - padY;
    if (cwid < scale_for_dpi(120)) {
        cwid = scale_for_dpi(120);
    }
    if (chgt < scale_for_dpi(120)) {
        chgt = scale_for_dpi(120);
    }

    layout_activation_page(pos_x, pos_y, cwid, chgt);
    layout_hosts_page(pos_x, pos_y, cwid, chgt);

    /* 页控件统一置于 Tab 之上，保证内容不被 Tab 背景覆盖 */
    for (p = 0; p < 2; p++) {
        for (i = 0; i < g_page_count[p]; i++) {
            if (g_page[p][i]) {
                SetWindowPos(g_page[p][i], HWND_TOP, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
        }
    }
}

/* ============================================================================
 * 字体与控件创建
 * ==========================================================================*/

/*
 * DPI 变化后字体被重建，各控件持有的仍是已销毁的旧句柄，
 * 必须把新字体重新发送给所有控件。
 * UUID 与结果框用等宽字体，其余用界面字体。
 */
static void apply_fonts_to_controls(void)
{
    int  page;
    int  i;
    int  id;
    HWND control;

    for (page = 0; page < 2; page++) {
        for (i = 0; i < g_page_count[page]; i++) {
            control = g_page[page][i];
            if (!control) {
                continue;
            }

            id = GetDlgCtrlID(control);
            if (id == IDC_EDIT_UUID || id == IDC_EDIT_RESULT) {
                SendMessageW(control, WM_SETFONT, (WPARAM)g_font_mono, TRUE);
            } else {
                SendMessageW(control, WM_SETFONT, (WPARAM)g_font_ui, TRUE);
            }
        }
    }

    if (g_tab_control) {
        SendMessageW(g_tab_control, WM_SETFONT, (WPARAM)g_font_ui, TRUE);
    }
}

static void create_fonts(void)
{
    NONCLIENTMETRICSW ncm;
    LOGFONTW          lf;
    LOGFONTW          lm;

    if (g_font_ui) {
        DeleteObject(g_font_ui);
    }
    if (g_font_mono) {
        DeleteObject(g_font_mono);
    }
    ZeroMemory(&ncm, sizeof(ncm));
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);

    /*
     * 使用系统消息字体，不做字号缩放。
     * 该字体已由系统按当前 DPI 提供，尺寸与系统其它控件一致。
     */
    lf = ncm.lfMessageFont;
    lf.lfWeight = FW_NORMAL;
    g_font_ui = CreateFontIndirectW(&lf);

    lm = lf;
    wcscpy(lm.lfFaceName, L"Consolas");
    lm.lfWeight  = FW_NORMAL;
    g_font_mono   = CreateFontIndirectW(&lm);
}

static void create_controls(void)
{
    DWORD          style_readonly;
    DWORD          style_readonly_multi;
    TCITEMW        ti;

    style_readonly       = ES_READONLY;
    style_readonly_multi = ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL | ES_NOHIDESEL;

    /* Tab 控件先行创建并置于 z-order 顶端 */
    g_tab_control = CreateWindowExW(0, WC_TABCONTROLW, L"",
                             WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                             0, 0, 100, 100, g_window, (HMENU)IDC_TAB, g_instance, NULL);
    SendMessageW(g_tab_control, WM_SETFONT, (WPARAM)g_font_ui, TRUE);
    SetWindowPos(g_tab_control, HWND_TOP, 0, 0, 100, 100, SWP_NOACTIVATE);

    ZeroMemory(&ti, sizeof(ti));
    ti.mask     = TCIF_TEXT;
    ti.pszText  = (LPWSTR)utf8_to_wide("激活码");
    TabCtrl_InsertItem(g_tab_control, 0, &ti);
    ti.pszText  = (LPWSTR)utf8_to_wide("联网阻断");
    TabCtrl_InsertItem(g_tab_control, 1, &ti);

    /* 激活码页 */
    g_label_uuid = create_label(0, 0, "设备 UUID（系统盘序列号 + 物理网卡 MAC，SHA-1 摘要）", 0, 0, 10, 10);
    g_edit_uuid = create_control(0, L"EDIT", L"", style_readonly_multi | ES_LEFT, WS_EX_CLIENTEDGE,
                         IDC_EDIT_UUID, g_font_mono, 0, 0, 10, 10);

    g_label_fingerprint = create_label(0, 0, "设备指纹（md5(uuid[0]+...+uuid[n])）", 0, 0, 10, 10);
    g_edit_fingerprint = create_control(0, L"EDIT", L"", style_readonly | ES_AUTOHSCROLL | ES_LEFT, WS_EX_CLIENTEDGE,
                       IDC_EDIT_FINGERPRINT, g_font_mono, 0, 0, 10, 10);

    g_button_reload = create_control(0, L"BUTTON", utf8_to_wide("重新读取"), BS_PUSHBUTTON | WS_TABSTOP,
                          0, IDC_BUTTON_RELOAD, g_font_ui, 0, 0, 10, 10);

    g_label_days = create_label(0, 0, "有效天数", 0, 0, 10, 10);
    g_edit_days = create_control(0, L"EDIT", L"9999", ES_NUMBER | ES_AUTOHSCROLL | ES_LEFT,
                         WS_EX_CLIENTEDGE, IDC_EDIT_DAYS, g_font_ui, 0, 0, 10, 10);

    g_button_generate = create_control(0, L"BUTTON", utf8_to_wide("生成激活码"), BS_DEFPUSHBUTTON | WS_TABSTOP,
                       0, IDC_BUTTON_GENERATE, g_font_ui, 0, 0, 10, 10);

    g_static_status = create_control(0, L"STATIC", utf8_to_wide("就绪"), SS_LEFT | SS_NOPREFIX,
                         0, IDC_STATIC_STATUS, g_font_ui, 0, 0, 10, 10);

    g_label_result = create_label(0, 0, "生成结果（激活时请断网，后续可联网）", 0, 0, 10, 10);
    g_edit_result = create_control(0, L"EDIT", L"", style_readonly_multi | ES_LEFT, WS_EX_CLIENTEDGE,
                           IDC_EDIT_RESULT, g_font_mono, 0, 0, 10, 10);

    /* 联网阻断页 */
    g_label_hosts_title = create_control(1, L"STATIC", utf8_to_wide("联网阻断"), SS_LEFT | SS_NOPREFIX,
                            0, IDC_LABEL_HOSTS_TITLE, g_font_ui, 0, 0, 10, 10);

    g_button_hosts = create_control(1, L"BUTTON", utf8_to_wide("开启阻断"), BS_PUSHBUTTON | WS_TABSTOP,
                         0, IDC_BUTTON_HOSTS, g_font_ui, 0, 0, 10, 10);

    g_static_hosts_state = create_control(1, L"STATIC", utf8_to_wide("当前状态：未阻断"), SS_LEFT | SS_NOPREFIX,
                             0, IDC_STATIC_HOSTS_STATE, g_font_ui, 0, 0, 10, 10);

    g_static_hosts_message = create_control(1, L"STATIC", utf8_to_wide("就绪"), SS_LEFT | SS_NOPREFIX,
                           0, IDC_LABEL_HOSTS_MESSAGE, g_font_ui, 0, 0, 10, 10);

    g_static_description = create_control(1, L"STATIC",
                       utf8_to_wide("实现方式：修改系统 hosts 文件，把以下激活域名指向 0.0.0.1。\r\n"
                          "· activate-offline-backend.nobook.com\r\n"
                          "· activate-offline-backend.noteach.com.cn\r\n"
                          "· activate-offline.nobook.com\r\n"
                          "· activate-offline.noteach.com.cn\r\n"
                          "\r\n"
                          "仅阻断上述激活校验域名，登录、实验数据、课件、软件更新等其它联网功能不受影响。"),
                       SS_LEFT | SS_NOPREFIX, 0, IDC_STATIC_DESCRIPTION, g_font_ui, 0, 0, 10, 10);
}

/* ============================================================================
 * 窗口初始化
 * ==========================================================================*/

/*
 * 设定窗口初始尺寸。
 * 以 620 × 620 逻辑尺寸为基准，再按屏幕工作区收缩，保证在低分辨率下也能完整显示。
 * 最终尺寸经 scale_for_dpi() 换算为物理像素。
 */
static LRESULT resize_window_to_default(void)
{
    RECT rcWork;
    int  win_w;
    int  win_h;
    int  maxW;
    int  maxH;

    win_w = scale_for_dpi(620);
    win_h = scale_for_dpi(620);

    if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &rcWork, 0)) {
        maxW = rcWork.right - rcWork.left - scale_for_dpi(40);
        maxH = rcWork.bottom - rcWork.top - scale_for_dpi(40);

        if (win_w > maxW) {
            win_w = maxW;
        }
        if (win_h > maxH) {
            win_h = maxH;
        }
    }

    /*
     * 只调整尺寸，不改位置。
     * 初始位置由 CreateWindowExW 的 CW_USEDEFAULT 交给系统决定，
     * 这里再改会把窗口挪到计算位置，启动时可见跳动。
     */
    SetWindowPos(g_window, NULL, 0, 0, win_w, win_h,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    return 0;
}

static void init_dpi(void)
{
    UINT window_dpi;
    HDC  hdc;

    /*
     * 只调高不调低 DPI。
     * GetDpiForWindow 在 WM_CREATE 期间可能返回 96（窗口尚未关联到显示器），
     * 直接覆盖会丢掉 wWinMain 预先取到的值，导致界面只有设计尺寸的一半。
     */
    window_dpi = GetDpiForWindow(g_window);
    if ((int)window_dpi > g_dpi) {
        g_dpi = (int)window_dpi;
    }

    if (g_dpi <= 0) {
        hdc    = GetDC(NULL);
        g_dpi = GetDeviceCaps(hdc, LOGPIXELSX);
        ReleaseDC(NULL, hdc);
    }
}

/* ============================================================================
 * 窗口过程
 * ==========================================================================*/

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    switch (msg) {
    case WM_CREATE: {
        g_window = hwnd;

        init_dpi();
        create_fonts();
        create_controls();
        start_device_read(0);
        refresh_hosts_state();
        show_page(0);
        layout_window();
        return 0;
    }

    case WM_DEV_READY: {
        refresh_device_ui();
        set_status_text("已读取设备信息");
        return 0;
    }

    case WM_DEV_FAILED: {
        set_status_text("未能读取设备信息");
        return 0;
    }

    case WM_SIZE: {
        if (g_tab_control) {
            layout_window();
        }
        return 0;
    }

    case WM_APP_LAYOUT: {
        resize_window_to_default();
        return 0;
    }

    case WM_NOTIFY: {
        LPNMHDR notify_hdr = (LPNMHDR)lparam;

        if (notify_hdr && notify_hdr->hwndFrom == g_tab_control && notify_hdr->code == TCN_SELCHANGE) {
            int sel = TabCtrl_GetCurSel(g_tab_control);
            show_page(sel < 0 ? 0 : sel);
            if (sel == 1) {
                refresh_hosts_state();
            }
        }
        return 0;
    }

    case WM_COMMAND: {
        int id = LOWORD(wparam);

        if (id == IDC_BUTTON_RELOAD) {
            start_device_read(1);
            return 0;
        }
        if (id == IDC_BUTTON_GENERATE) {
            on_generate_codes();
            return 0;
        }
        if (id == IDC_BUTTON_HOSTS) {
            on_toggle_hosts_block();
            return 0;
        }
        break;
    }

    case WM_CTLCOLORSTATIC: {
        HDC    hdc;
        HWND   c;
        wchar_t cls[32];

        hdc = (HDC)wparam;
        c   = (HWND)lparam;

        GetClassNameW(c, cls, 32);

        if (_wcsicmp(cls, L"Edit") == 0) {
            SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
            return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
        }

        /*
         * STATIC 文本背景用与窗口同色的实色刷。
         * 返回 NULL_BRUSH 时控件不擦背景，文字变短后旧内容会残留，
         * 表现为新旧文字叠加；实色刷既覆盖干净，也不会产生色带。
         */
        SetBkMode(hdc, TRANSPARENT);
        SetBkColor(hdc, GetSysColor(COLOR_BTNFACE));
        SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
        return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    }

    case WM_DPICHANGED: {
        RECT *new_rect;
        UINT  new_dpi;

        new_dpi = HIWORD(wparam);
        if (new_dpi > 0) {
            g_dpi = (int)new_dpi;
        }

        new_rect = (RECT *)lparam;
        SetWindowPos(g_window, NULL, new_rect->left, new_rect->top,
                     new_rect->right - new_rect->left, new_rect->bottom - new_rect->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);

        create_fonts();
        apply_fonts_to_controls();
        layout_window();
        return 0;
    }

    case WM_GETMINMAXINFO: {
        MINMAXINFO *minmax_info = (MINMAXINFO *)lparam;

        minmax_info->ptMinTrackSize.x = scale_for_dpi(520);
        minmax_info->ptMinTrackSize.y = scale_for_dpi(520);
        return 0;
    }

    case WM_CLOSE: {
        DestroyWindow(hwnd);
        return 0;
    }

    case WM_DESTROY: {
        PostQuitMessage(0);
        return 0;
    }

    default:
        break;
    }

    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

/* ============================================================================
 * 入口
 * ==========================================================================*/

/* 子进程模式：由提权后的自身进程执行一次 hosts 修改后退出 */
static int run_hosts_command(int on)
{
    int ok;

    ok = on ? hosts_block_append() : hosts_block_remove();
    return ok ? 0 : 1;
}

static int command_line_has(const wchar_t *cmdline, const wchar_t *arg)
{
    return (wcsstr(cmdline, arg) != NULL);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmdLine, int nShow)
{
    WNDCLASSEXW wc;
    MSG         msg;
    HWND        prev;
    HDC         hdc;

    (void)hPrev;
    (void)nShow;

    /* 子进程模式：只写 hosts，完成后立即退出 */
    if (command_line_has(lpCmdLine, L"--hosts-block-on")) {
        return run_hosts_command(1);
    }
    if (command_line_has(lpCmdLine, L"--hosts-block-off")) {
        return run_hosts_command(0);
    }

    g_instance = hInst;

    /*
     * DPI 感知：优先 Per-Monitor V2，失败再退回 System Aware。
     * 两个入口都尝试：只走 SetProcessDpiAwarenessContext 时，
     * 若 manifest 未声明，某些情况下进程仍会停留在 UNAWARE。
     */
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    /*
     * 在创建窗口前确定 DPI。
     * WM_CREATE 里 GetDpiForWindow 可能返回 96（窗口尚未关联显示器），
     * 导致后续所有 scale_for_dpi() 按 96 计算，界面尺寸只有应得的一半。
     */
    hdc = GetDC(NULL);
    g_dpi = GetDeviceCaps(hdc, LOGPIXELSX);
    ReleaseDC(NULL, hdc);
    if (g_dpi <= 0) {
        g_dpi = 96;
    }

    /* 单实例限制：已有窗口存在时前置该窗口并退出 */
    g_single_instance = CreateMutexW(NULL, FALSE, L"Local\\NBLabCrack_SingleInstance");
    if (g_single_instance && GetLastError() == ERROR_ALREADY_EXISTS) {
        prev = FindWindowW(L"NBLabCrackWnd", NULL);
        if (prev) {
            if (IsIconic(prev)) {
                ShowWindow(prev, SW_RESTORE);
            }
            SetForegroundWindow(prev);
        }
        CloseHandle(g_single_instance);
        return 0;
    }

    InitCommonControlsEx(&(INITCOMMONCONTROLSEX){ sizeof(INITCOMMONCONTROLSEX), ICC_TAB_CLASSES });

    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInst;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    wc.lpszClassName = L"NBLabCrackWnd";
    RegisterClassExW(&wc);

    g_window = CreateWindowExW(0, L"NBLabCrackWnd", utf8_to_wide("NB 实验室 · 注册机"),
                             WS_OVERLAPPEDWINDOW,
                             CW_USEDEFAULT, CW_USEDEFAULT, scale_for_dpi(620), scale_for_dpi(620),
                             NULL, NULL, hInst, NULL);
    if (!g_window) {
        return 1;
    }

    ShowWindow(g_window, SW_SHOW);
    UpdateWindow(g_window);

    /* 尺寸调整放到消息循环之后，此时创建参数已生效 */
    PostMessageW(g_window, WM_APP_LAYOUT, 0, 0);

    while (GetMessageW(&msg, NULL, 0, 0)) {
        if (IsDialogMessageW(g_window, &msg)) {
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_single_instance) {
        CloseHandle(g_single_instance);
    }

    return (int)msg.wParam;
}