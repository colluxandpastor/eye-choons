#define UNICODE
#define _UNICODE
#define _WIN32_WINNT 0x0601
#define COBJMACROS

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <ole2.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <setupapi.h>
#include <initguid.h>
#include <usbiodef.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

#define MAX_QUEUE_TRACKS 4096
#define MAX_DEVICE_TRACKS 32768

// Custom Messages
#define WM_APP_DEVICE_CONNECTED    (WM_USER + 101)
#define WM_APP_DEVICE_DISCONNECTED (WM_USER + 102)

// Control IDs
#define IDC_BTN_PUSHALBUM  2001
#define IDC_BTN_ADDTRACKS  2002
#define IDC_BTN_EXPORT     2003
#define IDC_BTN_REFRESH    2004
#define IDC_BTN_SYNCQUEUE  2005
#define IDC_BTN_REMOVE     2006
#define IDC_BTN_CLEAR      2007
#define IDC_EDIT_SEARCH    2008
#define IDC_LIST_MAIN      2010
#define IDC_TREE_SIDEBAR   2011
#define IDC_ART_PREVIEW    2012
#define IDC_BTN_REPAIRLIB  2020
#define IDC_BTN_OPTIONS    2021

// Context Menu IDs
#define IDM_REVEAL_EXPLORER 4001
#define IDM_REMOVE_QUEUE    4002
#define IDM_CLEAR_QUEUE     4003
#define IDM_EXPORT_TRACKS   4004
#define IDM_COPY_INFO       4005
#define IDM_SELECT_ALL      4006
#define IDM_REFRESH_LIB     4007
#define IDM_DELETE_DEVICE   4008
#define IDM_REENCODE_DEVICE 4009

// Modern Clean Glossy Palette
#define COLOR_TOOLBAR_TOP   RGB(253, 254, 255)
#define COLOR_TOOLBAR_BOT   RGB(240, 243, 248)
#define COLOR_BORDER_LINE   RGB(214, 218, 226)
#define COLOR_SIDEBAR_BG    RGB(246, 248, 251)
#define COLOR_SIDEBAR_SEL   RGB(224, 235, 250)

#define COLOR_ZEBRA_EVEN    RGB(255, 255, 255)
#define COLOR_ZEBRA_ODD     RGB(249, 250, 253)
#define COLOR_ZEBRA_SEL     RGB(0, 114, 239)

#define COLOR_TEXT_MUTED    RGB(125, 132, 144)
#define COLOR_TEXT_SUCCESS  RGB(22, 138, 62)
#define COLOR_TEXT_PRIMARY  RGB(24, 28, 38)

typedef enum {
    VIEW_DEVICE_LIBRARY = 0,
    VIEW_TRANSFER_QUEUE = 1
} ActiveView;

typedef enum {
    STATUS_READY = 0,
    STATUS_DUPLICATE,
    STATUS_SYNCING,
    STATUS_SYNCED,
    STATUS_ERROR
} SyncStatus;

// Queued item to transfer to iPhone
typedef struct {
    wchar_t title[256];
    wchar_t artist[256];
    wchar_t album[256];
    wchar_t albumArtist[256];
    wchar_t track[32];
    wchar_t year[32];
    wchar_t filePath[MAX_PATH];
    long fileSize;
    long durationMs;
    int trackNum;
    int trackCountVal;
    int discNum;
    int yearVal;
    int isCompilation;
    char fileExt[16];
    int isMp4;
    SyncStatus status;
    int isDuplicate;
} QueueTrack;

// Item already on the iPhone
typedef struct {
    char title[256];
    char artist[256];
    char album[256];
    char normTitle[256];
    char normArtist[256];
    char normAlbum[256];
    char location[64];      // e.g. "IPAE.mp3"
    char remoteDir[64];     // e.g. "iTunes_Control/Music/F36"
    char artworkToken[32];  // e.g. "477"
    long long item_pid;
    long long fileSize;
    long long durationMs;
    int trackNum;
} DeviceTrack;

#include "apple_conduit.h"

// SQLite3 Pointers
typedef void sqlite3;
typedef void sqlite3_stmt;
typedef int (*sqlite3_open_t)(const char *, sqlite3 **);
typedef int (*sqlite3_close_t)(sqlite3 *);
typedef int (*sqlite3_prepare_v2_t)(sqlite3 *, const char *, int, sqlite3_stmt **, const char **);
typedef int (*sqlite3_step_t)(sqlite3_stmt *);
typedef long long (*sqlite3_column_int64_t)(sqlite3_stmt *, int);
typedef const unsigned char *(*sqlite3_column_text_t)(sqlite3_stmt *, int);
typedef int (*sqlite3_finalize_t)(sqlite3_stmt *);
typedef int (*sqlite3_exec_t)(sqlite3 *, const char *, int (*callback)(void*,int,char**,char**), void *, char **);
typedef const char *(*sqlite3_errmsg_t)(sqlite3 *);
typedef int (*sqlite3_bind_text_t)(sqlite3_stmt *, int, const char *, int, void (*)(void *));
typedef int (*sqlite3_bind_int64_t)(sqlite3_stmt *, int, long long);
typedef int (*sqlite3_bind_blob_t)(sqlite3_stmt *, int, const void *, int, void (*)(void *));
typedef int (*sqlite3_reset_t)(sqlite3_stmt *);
#define SQLITE_TRANSIENT_CB ((void (*)(void *))-1)


static sqlite3_open_t pSqlOpen = NULL;
static sqlite3_close_t pSqlClose = NULL;
static sqlite3_prepare_v2_t pSqlPrepare = NULL;
static sqlite3_step_t pSqlStep = NULL;
static sqlite3_column_int64_t pSqlColInt64 = NULL;
static sqlite3_column_text_t pSqlColText = NULL;
static sqlite3_finalize_t pSqlFinalize = NULL;
static sqlite3_exec_t pSqlExec = NULL;
static sqlite3_errmsg_t pSqlErrMsg = NULL;
static sqlite3_bind_text_t pSqlBindText = NULL;
static sqlite3_bind_int64_t pSqlBindInt64 = NULL;
static sqlite3_bind_blob_t pSqlBindBlob = NULL;
static sqlite3_reset_t pSqlReset = NULL;

// Global App State
static QueueTrack g_queue[MAX_QUEUE_TRACKS];
static int g_queueCount = 0;

static DeviceTrack *g_deviceTracks = NULL;
static int g_deviceTrackCount = 0;
static long long g_deviceAudioTotalBytes = 0;

static HWND g_hMainWnd = NULL;
static HWND g_hListView = NULL;
static HWND g_hSidebar = NULL;
static HWND g_hSearchEdit = NULL;
static HWND g_hBtnPushAlbum = NULL;
static HWND g_hBtnAddTracks = NULL;
static HWND g_hBtnExport = NULL;
static HWND g_hBtnRefresh = NULL;
static HWND g_hBtnRepairLib = NULL;
static HWND g_hBtnOptions = NULL;
static HWND g_hBtnSyncQueue = NULL;
static HWND g_hBtnRemove = NULL;
static HWND g_hBtnClear = NULL;

typedef enum {
    SORT_REGIME_APPLE = 0,          // Strip leading "The "/"An "/"A ", A-Z then '#'
    SORT_REGIME_LITERAL = 1,        // Strict literal A-Z (keep "The "/"An "/"A ")
    SORT_REGIME_NUMBERS_FIRST = 2,  // Strip articles, '#' (0-9/symbols) before A-Z
    SORT_REGIME_STRIP_TRACK_NUMS = 3 // Also strip leading track numbers ("01 ", "1-02 ") on titles
} SortRegime;

typedef enum {
    TRANSCODE_OFF = 0,       // Keep original files
    TRANSCODE_AUTO_256 = 1,  // AAC 256 kbps (Lossless & >256k -> M4A)
    TRANSCODE_AUTO_192 = 2,  // AAC 192 kbps (Lossless & >220k -> M4A)
    TRANSCODE_AUTO_160 = 3,  // AAC 160 kbps (Lossless & >192k -> M4A)
    TRANSCODE_AUTO_128 = 4   // AAC 128 kbps (Lossless & >160k -> M4A)
} TranscodeMode;

#define MAX_SORT_OVERRIDES 1024
typedef struct {
    char matchName[256];
    char sortAs[256];
} SortOverrideRule;

static SortRegime g_sortRegime = SORT_REGIME_APPLE;
static TranscodeMode g_transcodeMode = TRANSCODE_OFF;
static SortOverrideRule g_sortOverrides[MAX_SORT_OVERRIDES];
static int g_sortOverrideCount = 0;

static HTREEITEM g_hItemLibrary = NULL;
static HTREEITEM g_hItemQueue = NULL;

static ActiveView g_activeView = VIEW_DEVICE_LIBRARY;
static wchar_t g_searchText[128] = {0};

static int g_deviceConnected = 0;
static wchar_t g_deviceName[256] = L"Searching for iPhone...";
static int g_currentDeviceId = 0;
static char g_currentDeviceUdid[64] = {0};
static HANDLE g_hDevThread = NULL;
static volatile int g_devThreadRunning = 1;
static volatile int g_isSyncing = 0;

static char g_appDir[MAX_PATH] = {0};
static char g_localDbPath[MAX_PATH] = {0};
static wchar_t g_statusText[256] = L"Ready";

// Win32 ListView Param Helpers
static void LvSetParam(HWND hList, int item, LPARAM param) {
    LVITEMW lvi;
    memset(&lvi, 0, sizeof(LVITEMW));
    lvi.mask = LVIF_PARAM;
    lvi.iItem = item;
    lvi.iSubItem = 0;
    lvi.lParam = param;
    SendMessageW(hList, LVM_SETITEMW, 0, (LPARAM)&lvi);
}

static LPARAM LvGetParam(HWND hList, int item) {
    LVITEMW lvi;
    memset(&lvi, 0, sizeof(LVITEMW));
    lvi.mask = LVIF_PARAM;
    lvi.iItem = item;
    lvi.iSubItem = 0;
    if (SendMessageW(hList, LVM_GETITEMW, 0, (LPARAM)&lvi)) {
        return lvi.lParam;
    }
    return 0;
}

// Forward declarations
void SwitchView(ActiveView view);
void PopulateListView();
void CheckDuplicates();
int IsDuplicateOnDevice(const wchar_t *title, const wchar_t *artist, const wchar_t *album);
int ReadAudioMetadata(const wchar_t *filePath, QueueTrack *track);
void AddFileToQueue(const wchar_t *filePath);
void AddFolderToQueue(const wchar_t *folderPath);
int LoadDeviceLibrary();
int LoadLocalCachedLibrary();
DWORD WINAPI SyncQueueWorker(LPVOID param);
DWORD WINAPI PushAlbumWorker(LPVOID param);
DWORD WINAPI RepairLibraryWorker(LPVOID param);
DWORD WINAPI ApplySortRegimeWorker(LPVOID param);
DWORD WINAPI ReencodeLibraryWorker(LPVOID param);
DWORD WINAPI DeviceMonitorThread(LPVOID param);
void ExportSelectedTracks();
void OnPushAlbumClicked();
void OnRepairLibraryClicked();
void OnReencodeLibraryClicked(int selectedOnly);
void ShowOptionsDialog(void);
void UpdateSelectedArtworkPreview();
static void PreCacheDeviceArtwork(AppleSession *pSess);
static void calc_sha1(const unsigned char *data, size_t len, char hexOut[41]);
static int DownloadAfcFile(AppleSession *pSess, const char *remotePath, const char *localPath);
static int UploadAfcFile(AppleSession *pSess, const char *localPath, const char *remotePath);
static int RebuildSortMapAndOrders(sqlite3 *db);

static void SetSyncUiLocked(int locked) {
    BOOL en = locked ? FALSE : TRUE;
    g_isSyncing = locked ? 1 : 0;
    if (g_hBtnPushAlbum) EnableWindow(g_hBtnPushAlbum, en);
    if (g_hBtnAddTracks) EnableWindow(g_hBtnAddTracks, en);
    if (g_hBtnExport) EnableWindow(g_hBtnExport, en);
    if (g_hBtnRefresh) EnableWindow(g_hBtnRefresh, en);
    if (g_hBtnRepairLib) EnableWindow(g_hBtnRepairLib, en);
    if (g_hBtnOptions) EnableWindow(g_hBtnOptions, en);
    if (g_hBtnSyncQueue) EnableWindow(g_hBtnSyncQueue, en);
}

// Normalize string for fuzzy comparison
static void NormalizeStr(const char *in, char *out, int maxLen) {
    int o = 0;
    for (int i = 0; in[i] && o < maxLen - 1; ++i) {
        char c = in[i];
        if (isalnum((unsigned char)c)) {
            out[o++] = (char)tolower((unsigned char)c);
        }
    }
    out[o] = '\0';
}

static void NormalizeWideStr(const wchar_t *in, char *out, int maxLen) {
    char utf8[512] = {0};
    WideCharToMultiByte(CP_UTF8, 0, in, -1, utf8, sizeof(utf8), NULL, NULL);
    NormalizeStr(utf8, out, maxLen);
}

int IsSupportedAudioFile(const wchar_t *filePath) {
    if (!filePath || !filePath[0]) return 0;
    const wchar_t *ext = wcsrchr(filePath, L'.');
    if (!ext) return 0;
    if (_wcsicmp(ext, L".mp3") == 0 ||
        _wcsicmp(ext, L".m4a") == 0 ||
        _wcsicmp(ext, L".aac") == 0 ||
        _wcsicmp(ext, L".alac") == 0 ||
        _wcsicmp(ext, L".flac") == 0 ||
        _wcsicmp(ext, L".wav") == 0 ||
        _wcsicmp(ext, L".aiff") == 0 ||
        _wcsicmp(ext, L".aif") == 0) {
        return 1;
    }
    return 0;
}

int IsDuplicateOnDevice(const wchar_t *title, const wchar_t *artist, const wchar_t *album) {
    if (!g_deviceTracks || g_deviceTrackCount == 0) return 0;
    char normTitle[256] = {0};
    char normArtist[256] = {0};
    char normAlbum[256] = {0};
    NormalizeWideStr(title, normTitle, sizeof(normTitle));
    NormalizeWideStr(artist, normArtist, sizeof(normArtist));
    if (album) NormalizeWideStr(album, normAlbum, sizeof(normAlbum));
    if (normTitle[0] == '\0') return 0;

    for (int i = 0; i < g_deviceTrackCount; ++i) {
        if (strcmp(normTitle, g_deviceTracks[i].normTitle) == 0) {
            int artistMatch = 1;
            if (normArtist[0] != '\0' && strcmp(normArtist, "unknownartist") != 0 &&
                g_deviceTracks[i].normArtist[0] != '\0' && strcmp(g_deviceTracks[i].normArtist, "unknownartist") != 0) {
                artistMatch = (strcmp(normArtist, g_deviceTracks[i].normArtist) == 0);
            }
            if (!artistMatch) continue;

            // Allow live/remix/deluxe variants if both albums are known and differ
            if (normAlbum[0] != '\0' && strcmp(normAlbum, "unknownalbum") != 0 &&
                g_deviceTracks[i].normAlbum[0] != '\0' && strcmp(g_deviceTracks[i].normAlbum, "unknownalbum") != 0) {
                if (strcmp(normAlbum, g_deviceTracks[i].normAlbum) != 0) continue;
            }
            return 1;
        }
    }
    return 0;
}

void CheckDuplicates() {
    int writeIdx = 0;
    for (int i = 0; i < g_queueCount; ++i) {
        if (IsDuplicateOnDevice(g_queue[i].title, g_queue[i].artist, g_queue[i].album)) {
            // Already on the phone - do not keep in queue!
            continue;
        }
        if (writeIdx != i) {
            g_queue[writeIdx] = g_queue[i];
        }
        writeIdx++;
    }
    g_queueCount = writeIdx;
}

// Synchsafe integer conversion for ID3v2
static unsigned int read_syncsafe(const unsigned char *b) {
    return ((b[0] & 0x7F) << 21) | ((b[1] & 0x7F) << 14) | ((b[2] & 0x7F) << 7) | (b[3] & 0x7F);
}

static unsigned int read_be32(const unsigned char *b) {
    return ((unsigned int)b[0] << 24) | ((unsigned int)b[1] << 16) | ((unsigned int)b[2] << 8) | (unsigned int)b[3];
}

static unsigned long long read_be64(const unsigned char *b) {
    return ((unsigned long long)read_be32(b) << 32) | (unsigned long long)read_be32(b + 4);
}

static void parse_text_frame(const unsigned char *data, int dataSize, wchar_t *out, int maxLen) {
    if (dataSize <= 1 || maxLen <= 1) { out[0] = L'\0'; return; }
    unsigned char enc = data[0];
    const unsigned char *payload = data + 1;
    int payloadSize = dataSize - 1;

    if (enc == 0) {
        // ID3v2 enc 0 = ISO-8859-1 (codepage 28591); fallback to CP_ACP if unsupported
        int len = MultiByteToWideChar(28591, 0, (const char*)payload, payloadSize, out, maxLen - 1);
        if (len <= 0) len = MultiByteToWideChar(CP_ACP, 0, (const char*)payload, payloadSize, out, maxLen - 1);
        out[len > 0 ? len : 0] = L'\0';
    } else if (enc == 1 && payloadSize >= 2) {
        unsigned short bom = (payload[0] | (payload[1] << 8));
        if (bom == 0xFEFF) {
            int wchars = (payloadSize - 2) / 2;
            if (wchars >= maxLen) wchars = maxLen - 1;
            memcpy(out, payload + 2, (size_t)(wchars * 2));
            out[wchars] = L'\0';
        } else if (bom == 0xFFFE) {
            int wchars = (payloadSize - 2) / 2;
            if (wchars >= maxLen) wchars = maxLen - 1;
            for (int i = 0; i < wchars; ++i) out[i] = (wchar_t)((payload[2 + i*2] << 8) | payload[3 + i*2]);
            out[wchars] = L'\0';
        } else {
            int len = MultiByteToWideChar(CP_UTF8, 0, (const char*)payload, payloadSize, out, maxLen - 1);
            out[len > 0 ? len : 0] = L'\0';
        }
    } else if (enc == 2 && payloadSize >= 2) {
        // UTF-16BE without BOM
        int wchars = payloadSize / 2;
        if (wchars >= maxLen) wchars = maxLen - 1;
        for (int i = 0; i < wchars; ++i) out[i] = (wchar_t)((payload[i*2] << 8) | payload[i*2 + 1]);
        out[wchars] = L'\0';
    } else if (enc == 3) {
        int len = MultiByteToWideChar(CP_UTF8, 0, (const char*)payload, payloadSize, out, maxLen - 1);
        out[len > 0 ? len : 0] = L'\0';
    } else {
        int len = MultiByteToWideChar(28591, 0, (const char*)payload, payloadSize, out, maxLen - 1);
        if (len <= 0) len = MultiByteToWideChar(CP_ACP, 0, (const char*)payload, payloadSize, out, maxLen - 1);
        out[len > 0 ? len : 0] = L'\0';
    }
}

// Compute real MP3 duration (Xing/Info/VBRI VBR header or CBR bitrate fallback)
static long ComputeMp3DurationMs(HANDLE hFile, DWORD audioStartOffset, long fileSize) {
    if (hFile == INVALID_HANDLE_VALUE || fileSize <= (long)audioStartOffset + 32) return 0;
    LARGE_INTEGER li;
    li.QuadPart = (LONGLONG)audioStartOffset;
    if (!SetFilePointerEx(hFile, li, NULL, FILE_BEGIN)) return 0;

    unsigned char buf[16384];
    DWORD got = 0;
    if (!ReadFile(hFile, buf, sizeof(buf), &got, NULL) || got < 128) return 0;

    static const int srTable[4][3] = {
        {11025, 12000, 8000},   // MPEG 2.5
        {0, 0, 0},              // reserved
        {22050, 24000, 16000},  // MPEG 2
        {44100, 48000, 32000}   // MPEG 1
    };
    static const int brV1L3[16] = {0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0};
    static const int brV2L3[16] = {0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0};

    for (DWORD i = 0; i + 4 < got; i++) {
        if (buf[i] == 0xFF && (buf[i + 1] & 0xE0) == 0xE0) {
            int ver = (buf[i + 1] >> 3) & 3;
            int layer = (buf[i + 1] >> 1) & 3;
            int brIdx = (buf[i + 2] >> 4) & 15;
            int srIdx = (buf[i + 2] >> 2) & 3;
            int chan = (buf[i + 3] >> 6) & 3;
            if (ver == 1 || layer == 0 || brIdx == 0 || brIdx == 15 || srIdx == 3) continue;

            int sr = srTable[ver][srIdx];
            if (sr <= 0) continue;

            int samplesPerFrame = (layer == 3) ? 384 : ((ver == 3 || layer == 2) ? 1152 : 576);
            int brKbps = (ver == 3) ? brV1L3[brIdx] : brV2L3[brIdx];
            if (layer != 3 && layer != 1) brKbps = 128; // Layer II fallback
            if (brKbps <= 0) continue;

            // Check Xing / Info VBR header
            int sideInfo = (ver == 3) ? ((chan == 3) ? 17 : 32) : ((chan == 3) ? 9 : 17);
            DWORD xOff = i + 4 + (DWORD)sideInfo;
            if (xOff + 12 <= got && (memcmp(buf + xOff, "Xing", 4) == 0 || memcmp(buf + xOff, "Info", 4) == 0)) {
                unsigned int flags = read_be32(buf + xOff + 4);
                if (flags & 1) {
                    unsigned int frames = read_be32(buf + xOff + 8);
                    if (frames > 0) {
                        return (long)(((long long)frames * samplesPerFrame * 1000LL) / sr);
                    }
                }
            }
            // Check VBRI VBR header
            DWORD vOff = i + 4 + 32;
            if (vOff + 18 <= got && memcmp(buf + vOff, "VBRI", 4) == 0) {
                unsigned int frames = read_be32(buf + vOff + 14);
                if (frames > 0) {
                    return (long)(((long long)frames * samplesPerFrame * 1000LL) / sr);
                }
            }

            // CBR estimate from remaining audio payload bytes
            long long audioBytes = (long long)fileSize - (long long)(audioStartOffset + i);
            if (audioBytes > 0) {
                return (long)((audioBytes * 8LL) / brKbps);
            }
        }
    }
    return 0;
}

static void CopyMp4Utf8(const unsigned char *buf, DWORD len, wchar_t *out, int maxLen) {
    if (!buf || len == 0 || maxLen <= 1) return;
    int w = MultiByteToWideChar(CP_UTF8, 0, (const char*)buf, (int)len, out, maxLen - 1);
    if (w <= 0) w = MultiByteToWideChar(28591, 0, (const char*)buf, (int)len, out, maxLen - 1);
    out[w > 0 ? w : 0] = L'\0';
}

// Walk MP4/M4A atom hierarchy (moov -> mvhd / udta -> meta -> ilst) for tags, duration, and cover art
static void ScanMp4Atoms(const unsigned char *buf, DWORD start, DWORD end, QueueTrack *track, unsigned char **outArt, DWORD *outArtLen) {
    DWORD pos = start;
    while (pos + 8 <= end) {
        unsigned int sz32 = read_be32(buf + pos);
        unsigned long long atomSz = sz32;
        DWORD hdrLen = 8;
        if (sz32 == 1 && pos + 16 <= end) {
            atomSz = read_be64(buf + pos + 8);
            hdrLen = 16;
        } else if (sz32 == 0) {
            atomSz = end - pos;
        }
        if (atomSz < hdrLen || pos + atomSz > end) break;

        const unsigned char *tag = buf + pos + 4;
        DWORD childStart = pos + hdrLen;
        DWORD childEnd = pos + (DWORD)atomSz;

        if (memcmp(tag, "moov", 4) == 0 || memcmp(tag, "udta", 4) == 0 || memcmp(tag, "ilst", 4) == 0) {
            ScanMp4Atoms(buf, childStart, childEnd, track, outArt, outArtLen);
        } else if (memcmp(tag, "meta", 4) == 0) {
            if (childStart + 4 <= childEnd) {
                ScanMp4Atoms(buf, childStart + 4, childEnd, track, outArt, outArtLen);
            }
        } else if (memcmp(tag, "mvhd", 4) == 0 && track && childStart + 24 <= childEnd) {
            unsigned char ver = buf[childStart];
            if (ver == 0 && childStart + 20 <= childEnd) {
                unsigned int ts = read_be32(buf + childStart + 12);
                unsigned int dur = read_be32(buf + childStart + 16);
                if (ts > 0 && dur > 0) track->durationMs = (long)(((unsigned long long)dur * 1000ULL) / ts);
            } else if (ver == 1 && childStart + 32 <= childEnd) {
                unsigned int ts = read_be32(buf + childStart + 20);
                unsigned long long dur = read_be64(buf + childStart + 24);
                if (ts > 0 && dur > 0) track->durationMs = (long)((dur * 1000ULL) / ts);
            }
        } else if (childStart + 16 <= childEnd && memcmp(buf + childStart + 4, "data", 4) == 0) {
            unsigned int dataSz = read_be32(buf + childStart);
            if (dataSz >= 16 && childStart + dataSz <= childEnd) {
                const unsigned char *val = buf + childStart + 16;
                DWORD valLen = dataSz - 16;
                if (track) {
                    if (tag[0] == 0xA9 && memcmp(tag + 1, "nam", 3) == 0) CopyMp4Utf8(val, valLen, track->title, 256);
                    else if (tag[0] == 0xA9 && memcmp(tag + 1, "ART", 3) == 0) CopyMp4Utf8(val, valLen, track->artist, 256);
                    else if (memcmp(tag, "aART", 4) == 0) CopyMp4Utf8(val, valLen, track->albumArtist, 256);
                    else if (tag[0] == 0xA9 && memcmp(tag + 1, "alb", 3) == 0) CopyMp4Utf8(val, valLen, track->album, 256);
                    else if (tag[0] == 0xA9 && memcmp(tag + 1, "day", 3) == 0) {
                        CopyMp4Utf8(val, valLen, track->year, 32);
                        int yr = 0;
                        if (swscanf(track->year, L"%d", &yr) == 1 && yr > 0) track->yearVal = yr;
                    } else if (memcmp(tag, "trkn", 4) == 0 && valLen >= 6) {
                        int tn = (val[2] << 8) | val[3];
                        int tc = (val[4] << 8) | val[5];
                        if (tn > 0) track->trackNum = tn;
                        if (tc > 0) track->trackCountVal = tc;
                        swprintf(track->track, 32, L"%d", track->trackNum);
                    } else if (memcmp(tag, "disk", 4) == 0 && valLen >= 4) {
                        int dn = (val[2] << 8) | val[3];
                        if (dn > 0) track->discNum = dn;
                    } else if (memcmp(tag, "cpil", 4) == 0 && valLen >= 1 && val[0] != 0) {
                        track->isCompilation = 1;
                    }
                }
                if (outArt && outArtLen && *outArt == NULL && memcmp(tag, "covr", 4) == 0 && valLen > 16) {
                    *outArt = (unsigned char*)malloc(valLen);
                    if (*outArt) {
                        memcpy(*outArt, val, valLen);
                        *outArtLen = valLen;
                    }
                }
            }
        }
        pos = childEnd;
    }
}

static void ParseMp4MetadataAndArt(HANDLE hFile, long fileSize, QueueTrack *track, unsigned char **outArt, DWORD *outArtLen) {
    if (hFile == INVALID_HANDLE_VALUE || fileSize < 16) return;
    LARGE_INTEGER liZero = {0};
    SetFilePointerEx(hFile, liZero, NULL, FILE_BEGIN);

    // Scan top-level atoms to locate 'moov' without loading huge 'mdat' audio buffers
    long long pos = 0;
    while (pos + 8 <= fileSize) {
        unsigned char ah[16];
        LARGE_INTEGER li;
        li.QuadPart = pos;
        SetFilePointerEx(hFile, li, NULL, FILE_BEGIN);
        DWORD got = 0;
        if (!ReadFile(hFile, ah, 16, &got, NULL) || got < 8) break;

        unsigned int sz32 = read_be32(ah);
        unsigned long long atomSz = sz32;
        DWORD hdrLen = 8;
        if (sz32 == 1 && got >= 16) {
            atomSz = read_be64(ah + 8);
            hdrLen = 16;
        } else if (sz32 == 0) {
            atomSz = (unsigned long long)(fileSize - pos);
        }
        if (atomSz < hdrLen || pos + (long long)atomSz > fileSize) break;

        if (memcmp(ah + 4, "moov", 4) == 0 && atomSz <= 16 * 1024 * 1024) {
            DWORD moovPayload = (DWORD)(atomSz - hdrLen);
            unsigned char *moovBuf = (unsigned char*)malloc(moovPayload);
            if (moovBuf) {
                li.QuadPart = pos + hdrLen;
                SetFilePointerEx(hFile, li, NULL, FILE_BEGIN);
                DWORD rBytes = 0;
                if (ReadFile(hFile, moovBuf, moovPayload, &rBytes, NULL) && rBytes > 0) {
                    ScanMp4Atoms(moovBuf, 0, rBytes, track, outArt, outArtLen);
                }
                free(moovBuf);
            }
            break;
        }
        pos += (long long)atomSz;
    }
}

// Extract embedded JPEG/PNG artwork from either ID3v2 APIC (MP3) or MP4 covr (M4A/AAC)
static int ExtractTrackArtwork(const wchar_t *filePath, unsigned char **outArt, DWORD *outArtLen) {
    if (!filePath || !outArt || !outArtLen) return 0;
    *outArt = NULL;
    *outArtLen = 0;

    HANDLE hFile = CreateFileW(filePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER liSize;
    long fileSize = GetFileSizeEx(hFile, &liSize) ? (long)liSize.QuadPart : 0;

    const wchar_t *ext = wcsrchr(filePath, L'.');
    if (ext && (_wcsicmp(ext, L".m4a") == 0 || _wcsicmp(ext, L".aac") == 0 || _wcsicmp(ext, L".alac") == 0 || _wcsicmp(ext, L".mp4") == 0)) {
        ParseMp4MetadataAndArt(hFile, fileSize, NULL, outArt, outArtLen);
        CloseHandle(hFile);
        return (*outArt != NULL && *outArtLen > 0);
    }

    if (fileSize > 1024 && fileSize < 100 * 1024 * 1024) {
        DWORD toRead = fileSize > 4 * 1024 * 1024 ? 4 * 1024 * 1024 : (DWORD)fileSize;
        unsigned char *hdrBuf = (unsigned char*)malloc(toRead);
        DWORD dwReadArt = 0;
        if (hdrBuf && ReadFile(hFile, hdrBuf, toRead, &dwReadArt, NULL)) {
            for (DWORD bi = 0; bi + 30 < dwReadArt; bi++) {
                if (memcmp(hdrBuf + bi, "APIC", 4) == 0) {
                    DWORD frameSzSyncsafe = ((DWORD)hdrBuf[bi+4] << 21) | ((DWORD)hdrBuf[bi+5] << 14) | ((DWORD)hdrBuf[bi+6] << 7) | (DWORD)hdrBuf[bi+7];
                    DWORD frameSzBe = ((DWORD)hdrBuf[bi+4] << 24) | ((DWORD)hdrBuf[bi+5] << 16) | ((DWORD)hdrBuf[bi+6] << 8) | (DWORD)hdrBuf[bi+7];
                    DWORD frameSz = (frameSzSyncsafe > 0 && bi + 10 + frameSzSyncsafe <= dwReadArt) ? frameSzSyncsafe : frameSzBe;
                    if (bi + 10 + frameSz > dwReadArt) frameSz = dwReadArt - (bi + 10);

                    DWORD soi = 0, eoi = 0;
                    int isPng = 0;
                    for (DWORD si = bi + 10; si + 8 < bi + 10 + frameSz; si++) {
                        if (hdrBuf[si] == 0xFF && hdrBuf[si+1] == 0xD8) { soi = si; break; }
                        if (hdrBuf[si] == 0x89 && hdrBuf[si+1] == 0x50 && hdrBuf[si+2] == 0x4E && hdrBuf[si+3] == 0x47) { soi = si; isPng = 1; break; }
                    }
                    if (soi > 0) {
                        if (isPng) {
                            for (DWORD ei = bi + 10 + frameSz - 8; ei >= soi + 8; ei--) {
                                if (memcmp(hdrBuf + ei, "IEND", 4) == 0) { eoi = ei + 8; break; }
                            }
                        } else {
                            for (DWORD ei = bi + 10 + frameSz - 2; ei >= soi + 2; ei--) {
                                if (hdrBuf[ei] == 0xFF && hdrBuf[ei+1] == 0xD9) { eoi = ei + 2; break; }
                            }
                        }
                        if (eoi > soi) {
                            DWORD imgLen = eoi - soi;
                            *outArt = (unsigned char*)malloc(imgLen);
                            if (*outArt) {
                                memcpy(*outArt, hdrBuf + soi, imgLen);
                                *outArtLen = imgLen;
                            }
                            break;
                        }
                    }
                }
            }
            free(hdrBuf);
        }
    }
    CloseHandle(hFile);
    return (*outArt != NULL && *outArtLen > 0);
}

int ReadAudioMetadata(const wchar_t *filePath, QueueTrack *track) {
    if (!filePath || !IsSupportedAudioFile(filePath)) return 0;
    memset(track, 0, sizeof(QueueTrack));
    wcsncpy(track->filePath, filePath, MAX_PATH - 1);

    const wchar_t *fn = wcsrchr(filePath, L'\\');
    if (!fn) fn = wcsrchr(filePath, L'/');
    fn = fn ? fn + 1 : filePath;
    wcsncpy(track->title, fn, 255);
    wchar_t *dot = wcsrchr(track->title, L'.');
    if (dot) *dot = L'\0';

    const wchar_t *ext = wcsrchr(filePath, L'.');
    if (ext) {
        WideCharToMultiByte(CP_UTF8, 0, ext, -1, track->fileExt, sizeof(track->fileExt), NULL, NULL);
        for (int k = 0; track->fileExt[k]; k++) track->fileExt[k] = (char)tolower((unsigned char)track->fileExt[k]);
        if (strcmp(track->fileExt, ".m4a") == 0 || strcmp(track->fileExt, ".aac") == 0 || strcmp(track->fileExt, ".alac") == 0) {
            track->isMp4 = 1;
        }
    } else {
        strcpy(track->fileExt, ".mp3");
    }

    wcscpy(track->artist, L"Unknown Artist");
    wcscpy(track->album, L"Unknown Album");
    track->albumArtist[0] = L'\0';
    wcscpy(track->track, L"-");
    wcscpy(track->year, L"-");
    track->discNum = 1;
    track->trackNum = 1;
    track->trackCountVal = 1;
    track->yearVal = 2024;
    track->durationMs = 210000;
    track->isCompilation = 0;

    HANDLE hFile = CreateFileW(filePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return 0;
    track->fileSize = (long)GetFileSize(hFile, NULL);

    if (track->isMp4) {
        ParseMp4MetadataAndArt(hFile, track->fileSize, track, NULL, NULL);
        CloseHandle(hFile);
        return 1;
    }

    unsigned char header[10];
    DWORD bytesRead = 0;
    if (!ReadFile(hFile, header, 10, &bytesRead, NULL) || bytesRead < 10 || memcmp(header, "ID3", 3) != 0) {
        long mp3Dur = ComputeMp3DurationMs(hFile, 0, track->fileSize);
        if (mp3Dur > 0) track->durationMs = mp3Dur;
        CloseHandle(hFile);
        return 1;
    }

    int majorVer = header[3];
    unsigned int tagSize = read_syncsafe(header + 6);
    if (tagSize > 8 * 1024 * 1024) tagSize = 8 * 1024 * 1024;
    unsigned char *tagBuf = (unsigned char*)malloc(tagSize);
    if (!tagBuf) { CloseHandle(hFile); return 1; }

    long parsedTlenMs = 0;
    if (ReadFile(hFile, tagBuf, tagSize, &bytesRead, NULL)) {
        unsigned int offset = 0;
        while (offset + 10 <= bytesRead) {
            char frameID[5] = {0};
            memcpy(frameID, tagBuf + offset, 4);
            if (frameID[0] == 0) break;
            unsigned int frameSize = (majorVer == 4) ? read_syncsafe(tagBuf + offset + 4) : read_be32(tagBuf + offset + 4);
            if (offset + 10 + frameSize > bytesRead) break;

            const unsigned char *data = tagBuf + offset + 10;
            if (strcmp(frameID, "TIT2") == 0) parse_text_frame(data, frameSize, track->title, 256);
            else if (strcmp(frameID, "TPE1") == 0) parse_text_frame(data, frameSize, track->artist, 256);
            else if (strcmp(frameID, "TPE2") == 0) parse_text_frame(data, frameSize, track->albumArtist, 256);
            else if (strcmp(frameID, "TALB") == 0) parse_text_frame(data, frameSize, track->album, 256);
            else if (strcmp(frameID, "TLEN") == 0) {
                wchar_t tlenStr[32] = {0};
                parse_text_frame(data, frameSize, tlenStr, 32);
                long v = _wtol(tlenStr);
                if (v > 0) parsedTlenMs = v;
            }
            else if (strcmp(frameID, "TCMP") == 0) {
                if (frameSize > 0 && (data[0] == '1' || (frameSize > 1 && data[1] == '1'))) {
                    track->isCompilation = 1;
                }
            }
            else if (strcmp(frameID, "TRCK") == 0) {
                parse_text_frame(data, frameSize, track->track, 32);
                int tn = 0, tc = 0;
                if (swscanf(track->track, L"%d/%d", &tn, &tc) >= 1) {
                    track->trackNum = tn;
                    if (tc > 0) track->trackCountVal = tc;
                }
            }
            else if (strcmp(frameID, "TYER") == 0 || strcmp(frameID, "TDRC") == 0) {
                parse_text_frame(data, frameSize, track->year, 32);
                int yr = 0;
                if (swscanf(track->year, L"%d", &yr) == 1) track->yearVal = yr;
            }
            else if (strcmp(frameID, "TPOS") == 0) {
                wchar_t discStr[32] = {0};
                parse_text_frame(data, frameSize, discStr, 32);
                int dn = 0;
                if (swscanf(discStr, L"%d", &dn) == 1) track->discNum = dn;
            }

            offset += 10 + frameSize;
        }
    }

    free(tagBuf);
    if (parsedTlenMs > 0) {
        track->durationMs = parsedTlenMs;
    } else {
        long mp3Dur = ComputeMp3DurationMs(hFile, 10 + tagSize, track->fileSize);
        if (mp3Dur > 0) track->durationMs = mp3Dur;
    }
    CloseHandle(hFile);
    return 1;
}

// Draw gradient helper
static void DrawGradient(HDC hdc, RECT rect, COLORREF topColor, COLORREF bottomColor) {
    TRIVERTEX vertex[2];
    vertex[0].x = rect.left; vertex[0].y = rect.top;
    vertex[0].Red = (COLOR16)(GetRValue(topColor) << 8);
    vertex[0].Green = (COLOR16)(GetGValue(topColor) << 8);
    vertex[0].Blue = (COLOR16)(GetBValue(topColor) << 8);
    vertex[0].Alpha = 0x0000;

    vertex[1].x = rect.right; vertex[1].y = rect.bottom;
    vertex[1].Red = (COLOR16)(GetRValue(bottomColor) << 8);
    vertex[1].Green = (COLOR16)(GetGValue(bottomColor) << 8);
    vertex[1].Blue = (COLOR16)(GetBValue(bottomColor) << 8);
    vertex[1].Alpha = 0x0000;

    GRADIENT_RECT gRect = {0, 1};
    GradientFill(hdc, vertex, 2, &gRect, 1, GRADIENT_FILL_RECT_V);
}

// Track hover state for modern buttons
static LRESULT CALLBACK ModernButtonSubclass(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_MOUSEMOVE: {
        if (!GetPropW(hWnd, L"HoverTracking")) {
            TRACKMOUSEEVENT tme;
            tme.cbSize = sizeof(TRACKMOUSEEVENT);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hWnd;
            TrackMouseEvent(&tme);
            SetPropW(hWnd, L"HoverTracking", (HANDLE)1);
            SetPropW(hWnd, L"IsHovered", (HANDLE)1);
            InvalidateRect(hWnd, NULL, FALSE);
        }
        break;
    }
    case WM_MOUSELEAVE: {
        RemovePropW(hWnd, L"HoverTracking");
        RemovePropW(hWnd, L"IsHovered");
        InvalidateRect(hWnd, NULL, FALSE);
        break;
    }
    case WM_DESTROY: {
        RemovePropW(hWnd, L"HoverTracking");
        RemovePropW(hWnd, L"IsHovered");
        WNDPROC oldProc = (WNDPROC)GetPropW(hWnd, L"OldProc");
        RemovePropW(hWnd, L"OldProc");
        if (oldProc) {
            SetWindowLongPtrW(hWnd, GWLP_WNDPROC, (LONG_PTR)oldProc);
            return CallWindowProcW(oldProc, hWnd, msg, wParam, lParam);
        }
        break;
    }
    }
    WNDPROC oldProc = (WNDPROC)GetPropW(hWnd, L"OldProc");
    if (oldProc) return CallWindowProcW(oldProc, hWnd, msg, wParam, lParam);
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

static void SubclassModernButton(HWND hBtn) {
    if (!hBtn) return;
    WNDPROC oldProc = (WNDPROC)SetWindowLongPtrW(hBtn, GWLP_WNDPROC, (LONG_PTR)ModernButtonSubclass);
    SetPropW(hBtn, L"OldProc", (HANDLE)oldProc);
}

// Render custom glossy modern button with high-DPI Segoe UI, subtle gradient, specular sheen & hover
static void DrawGlossyButton(DRAWITEMSTRUCT *dis, int isHovered, const wchar_t *text,
                             COLORREF topCol, COLORREF botCol,
                             COLORREF hovTopCol, COLORREF hovBotCol,
                             COLORREF pressTopCol, COLORREF pressBotCol,
                             COLORREF disTopCol, COLORREF disBotCol,
                             COLORREF borderCol, COLORREF borderHovCol,
                             COLORREF textCol, COLORREF textDisCol,
                             COLORREF sheenCol, int cornerRadius, HFONT hFont) {
    int w = dis->rcItem.right - dis->rcItem.left;
    int h = dis->rcItem.bottom - dis->rcItem.top;
    if (w <= 0 || h <= 0) return;

    HDC memDC = CreateCompatibleDC(dis->hDC);
    HBITMAP memBmp = CreateCompatibleBitmap(dis->hDC, w, h);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    // Parent background fill behind the rounded corners
    RECT rcFull = {0, 0, w, h};
    HBRUSH bgBrush = CreateSolidBrush(COLOR_TOOLBAR_BOT);
    FillRect(memDC, &rcFull, bgBrush);
    DeleteObject(bgBrush);

    int isDisabled = (dis->itemState & ODS_DISABLED);
    int isPressed = (dis->itemState & ODS_SELECTED);

    COLORREF curTop = topCol;
    COLORREF curBot = botCol;
    COLORREF curBorder = borderCol;
    COLORREF curText = textCol;
    COLORREF curSheen = sheenCol;

    if (isDisabled) {
        curTop = disTopCol;
        curBot = disBotCol;
        curBorder = RGB(218, 222, 228);
        curText = textDisCol;
        curSheen = 0;
    } else if (isPressed) {
        curTop = pressTopCol;
        curBot = pressBotCol;
        curBorder = borderCol;
        curText = textCol;
        curSheen = 0;
    } else if (isHovered) {
        curTop = hovTopCol;
        curBot = hovBotCol;
        curBorder = borderHovCol;
        curText = textCol;
        curSheen = sheenCol;
    }

    // Clip to rounded rectangle
    HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, cornerRadius, cornerRadius);
    SelectClipRgn(memDC, rgn);

    // Vertical gradient
    DrawGradient(memDC, rcFull, curTop, curBot);

    // Apple liquid gloss specular arch (subtle lighter gradient in top 45%)
    if (curSheen != 0 && !isPressed && !isDisabled && h > 14) {
        RECT rcTopArch = {0, 0, w, h * 9 / 20};
        COLORREF archTop = RGB(
            GetRValue(curTop) + (255 - GetRValue(curTop)) * 3 / 10,
            GetGValue(curTop) + (255 - GetGValue(curTop)) * 3 / 10,
            GetBValue(curTop) + (255 - GetBValue(curTop)) * 3 / 10
        );
        DrawGradient(memDC, rcTopArch, archTop, curTop);
    }

    // Glossy top specular reflection highlight (Apple sheen)
    if (curSheen != 0 && !isPressed && !isDisabled && h > 10) {
        HPEN sheenPen = CreatePen(PS_SOLID, 1, curSheen);
        HGDIOBJ oldP = SelectObject(memDC, sheenPen);
        int margin = cornerRadius / 2;
        if (margin < 3) margin = 3;
        MoveToEx(memDC, margin, 1, NULL);
        LineTo(memDC, w - margin, 1);
        SelectObject(memDC, oldP);
        DeleteObject(sheenPen);
    }

    SelectClipRgn(memDC, NULL);
    DeleteObject(rgn);

    // Rounded Border
    HPEN bPen = CreatePen(PS_SOLID, 1, curBorder);
    HGDIOBJ oldPen = SelectObject(memDC, bPen);
    HGDIOBJ oldBrush = SelectObject(memDC, GetStockObject(NULL_BRUSH));
    RoundRect(memDC, 0, 0, w, h, cornerRadius, cornerRadius);
    SelectObject(memDC, oldBrush);
    SelectObject(memDC, oldPen);
    DeleteObject(bPen);

    // Subtle bottom rim depth bevel
    if (!isPressed && !isDisabled && h > 12) {
        COLORREF botDepth = RGB(
            GetRValue(curBorder) * 8 / 10,
            GetGValue(curBorder) * 8 / 10,
            GetBValue(curBorder) * 8 / 10
        );
        HPEN botDepthPen = CreatePen(PS_SOLID, 1, botDepth);
        HGDIOBJ oldP = SelectObject(memDC, botDepthPen);
        int margin = cornerRadius / 2 + 1;
        MoveToEx(memDC, margin, h - 2, NULL);
        LineTo(memDC, w - margin, h - 2);
        SelectObject(memDC, oldP);
        DeleteObject(botDepthPen);
    }

    // Draw text
    SetBkMode(memDC, TRANSPARENT);
    SetTextColor(memDC, curText);
    HGDIOBJ oldFont = SelectObject(memDC, hFont);
    RECT rcText = {0, 0, w, h};
    if (isPressed) {
        OffsetRect(&rcText, 1, 1);
    }
    DrawTextW(memDC, text, -1, &rcText, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(memDC, oldFont);

    // Copy to button DC
    BitBlt(dis->hDC, dis->rcItem.left, dis->rcItem.top, w, h, memDC, 0, 0, SRCCOPY);

    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

// Reveal local audio file in Windows Explorer
static void RevealInExplorer(const wchar_t *path) {
    if (!path || path[0] == L'\0') return;
    wchar_t param[MAX_PATH + 32];
    swprintf(param, sizeof(param)/sizeof(wchar_t), L"/select,\"%ls\"", path);
    ShellExecuteW(NULL, L"open", L"explorer.exe", param, NULL, SW_SHOWNORMAL);
}

// Copy selected tracks info to Windows Clipboard
static void CopySelectedToClipboard(HWND hList) {
    int selCount = ListView_GetSelectedCount(hList);
    if (selCount <= 0) return;

    size_t estLen = (size_t)selCount * 512 + 64;
    wchar_t *buf = (wchar_t*)malloc(estLen * sizeof(wchar_t));
    if (!buf) return;
    buf[0] = L'\0';

    int row = -1;
    while ((row = ListView_GetNextItem(hList, row, LVNI_SELECTED)) != -1) {
        wchar_t title[256] = {0};
        wchar_t artist[256] = {0};
        if (g_activeView == VIEW_DEVICE_LIBRARY) {
            ListView_GetItemText(hList, row, 1, title, 256);
            ListView_GetItemText(hList, row, 2, artist, 256);
        } else {
            ListView_GetItemText(hList, row, 2, title, 256);
            ListView_GetItemText(hList, row, 3, artist, 256);
        }
        wchar_t line[512];
        if (artist[0] != L'\0') {
            swprintf(line, 512, L"%ls - %ls\r\n", artist, title);
        } else {
            swprintf(line, 512, L"%ls\r\n", title);
        }
        if (wcslen(buf) + wcslen(line) < estLen) {
            wcscat(buf, line);
        }
    }

    if (OpenClipboard(g_hMainWnd)) {
        EmptyClipboard();
        size_t bytes = (wcslen(buf) + 1) * sizeof(wchar_t);
        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (hMem) {
            void *pMem = GlobalLock(hMem);
            if (pMem) {
                memcpy(pMem, buf, bytes);
                GlobalUnlock(hMem);
                SetClipboardData(CF_UNICODETEXT, hMem);
            }
        }
        CloseClipboard();
    }
    free(buf);
}

// Search Edit Subclass to handle Escape key
static WNDPROC s_oldEditProc = NULL;
static LRESULT CALLBACK SearchEditSubclass(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KEYDOWN && wParam == VK_ESCAPE) {
        SetWindowTextW(hWnd, L"");
        if (g_hListView) SetFocus(g_hListView);
        return 0;
    }
    return CallWindowProcW(s_oldEditProc, hWnd, msg, wParam, lParam);
}

// Switch between Library View and Transfer Queue View
void SwitchView(ActiveView view) {
    g_activeView = view;

    while (ListView_DeleteColumn(g_hListView, 0));

    LVCOLUMNW lvc;
    memset(&lvc, 0, sizeof(LVCOLUMNW));
    lvc.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM | LVCF_FMT;

    if (view == VIEW_DEVICE_LIBRARY) {
        lvc.iSubItem = 0; lvc.cx = 40;  lvc.fmt = LVCFMT_CENTER; lvc.pszText = L"#";           ListView_InsertColumn(g_hListView, 0, &lvc);
        lvc.iSubItem = 1; lvc.cx = 240; lvc.fmt = LVCFMT_LEFT;   lvc.pszText = L"Title";       ListView_InsertColumn(g_hListView, 1, &lvc);
        lvc.iSubItem = 2; lvc.cx = 160; lvc.fmt = LVCFMT_LEFT;   lvc.pszText = L"Artist";      ListView_InsertColumn(g_hListView, 2, &lvc);
        lvc.iSubItem = 3; lvc.cx = 170; lvc.fmt = LVCFMT_LEFT;   lvc.pszText = L"Album";       ListView_InsertColumn(g_hListView, 3, &lvc);
        lvc.iSubItem = 4; lvc.cx = 60;  lvc.fmt = LVCFMT_RIGHT;  lvc.pszText = L"Time";        ListView_InsertColumn(g_hListView, 4, &lvc);
        lvc.iSubItem = 5; lvc.cx = 65;  lvc.fmt = LVCFMT_RIGHT;  lvc.pszText = L"Size";        ListView_InsertColumn(g_hListView, 5, &lvc);
        lvc.iSubItem = 6; lvc.cx = 110; lvc.fmt = LVCFMT_LEFT;   lvc.pszText = L"Location";    ListView_InsertColumn(g_hListView, 6, &lvc);

        EnableWindow(g_hBtnExport, TRUE);
        ShowWindow(g_hBtnRemove, SW_HIDE);
        ShowWindow(g_hBtnClear, SW_HIDE);
        ShowWindow(g_hBtnSyncQueue, SW_HIDE);
    } else {
        lvc.iSubItem = 0; lvc.cx = 40;  lvc.fmt = LVCFMT_CENTER; lvc.pszText = L"#";           ListView_InsertColumn(g_hListView, 0, &lvc);
        lvc.iSubItem = 1; lvc.cx = 145; lvc.fmt = LVCFMT_LEFT;   lvc.pszText = L"Status";      ListView_InsertColumn(g_hListView, 1, &lvc);
        lvc.iSubItem = 2; lvc.cx = 220; lvc.fmt = LVCFMT_LEFT;   lvc.pszText = L"Title";       ListView_InsertColumn(g_hListView, 2, &lvc);
        lvc.iSubItem = 3; lvc.cx = 160; lvc.fmt = LVCFMT_LEFT;   lvc.pszText = L"Artist";      ListView_InsertColumn(g_hListView, 3, &lvc);
        lvc.iSubItem = 4; lvc.cx = 160; lvc.fmt = LVCFMT_LEFT;   lvc.pszText = L"Album";       ListView_InsertColumn(g_hListView, 4, &lvc);
        lvc.iSubItem = 5; lvc.cx = 75;  lvc.fmt = LVCFMT_RIGHT;  lvc.pszText = L"Size";        ListView_InsertColumn(g_hListView, 5, &lvc);
        lvc.iSubItem = 6; lvc.cx = 260; lvc.fmt = LVCFMT_LEFT;   lvc.pszText = L"Local Path";  ListView_InsertColumn(g_hListView, 6, &lvc);

        EnableWindow(g_hBtnExport, FALSE);
        ShowWindow(g_hBtnRemove, SW_SHOW);
        ShowWindow(g_hBtnClear, SW_SHOW);
        ShowWindow(g_hBtnSyncQueue, SW_SHOW);
    }

    PopulateListView();
    InvalidateRect(g_hMainWnd, NULL, FALSE);
}

// Populate ListView rows based on current view and search filter
void PopulateListView() {
    SendMessage(g_hListView, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(g_hListView);

    wchar_t filter[128] = {0};
    if (g_hSearchEdit) {
        GetWindowTextW(g_hSearchEdit, filter, 128);
        for (int i = 0; filter[i]; ++i) filter[i] = towlower(filter[i]);
    }

    LVITEMW lvi;
    memset(&lvi, 0, sizeof(LVITEMW));
    lvi.mask = LVIF_TEXT;

    if (g_activeView == VIEW_DEVICE_LIBRARY) {
        int rowIdx = 0;
        for (int i = 0; i < g_deviceTrackCount; ++i) {
            DeviceTrack *dt = &g_deviceTracks[i];

            wchar_t wTitle[256] = {0};
            wchar_t wArtist[256] = {0};
            wchar_t wAlbum[256] = {0};
            MultiByteToWideChar(CP_UTF8, 0, dt->title, -1, wTitle, 256);
            MultiByteToWideChar(CP_UTF8, 0, dt->artist, -1, wArtist, 256);
            MultiByteToWideChar(CP_UTF8, 0, dt->album, -1, wAlbum, 256);

            // Filter check
            if (filter[0] != L'\0') {
                wchar_t lowT[256], lowA[256], lowAl[256];
                int lenT = wcslen(wTitle); for (int k = 0; k < lenT; ++k) lowT[k] = towlower(wTitle[k]); lowT[lenT] = 0;
                int lenA = wcslen(wArtist); for (int k = 0; k < lenA; ++k) lowA[k] = towlower(wArtist[k]); lowA[lenA] = 0;
                int lenAl = wcslen(wAlbum); for (int k = 0; k < lenAl; ++k) lowAl[k] = towlower(wAlbum[k]); lowAl[lenAl] = 0;

                if (!wcsstr(lowT, filter) && !wcsstr(lowA, filter) && !wcsstr(lowAl, filter)) {
                    continue;
                }
            }

            lvi.iItem = rowIdx;
            lvi.iSubItem = 0;
            wchar_t numStr[16];
            swprintf(numStr, 16, L"%d", rowIdx + 1);
            lvi.pszText = numStr;
            ListView_InsertItem(g_hListView, &lvi);

            ListView_SetItemText(g_hListView, rowIdx, 1, wTitle);
            ListView_SetItemText(g_hListView, rowIdx, 2, wArtist);
            ListView_SetItemText(g_hListView, rowIdx, 3, wAlbum);

            wchar_t timeStr[32];
            int mins = (int)(dt->durationMs / 60000);
            int secs = (int)((dt->durationMs % 60000) / 1000);
            swprintf(timeStr, 32, L"%d:%02d", mins, secs);
            ListView_SetItemText(g_hListView, rowIdx, 4, timeStr);

            wchar_t sizeStr[32];
            swprintf(sizeStr, 32, L"%.1f MB", (double)dt->fileSize / (1024.0 * 1024.0));
            ListView_SetItemText(g_hListView, rowIdx, 5, sizeStr);

            wchar_t locStr[64];
            MultiByteToWideChar(CP_UTF8, 0, dt->location, -1, locStr, 64);
            ListView_SetItemText(g_hListView, rowIdx, 6, locStr);

            LvSetParam(g_hListView, rowIdx, (LPARAM)i);
            rowIdx++;
        }

        swprintf(g_statusText, 256, L"Showing %d of %d songs in iPhone library", rowIdx, g_deviceTrackCount);
    } else {
        // VIEW_TRANSFER_QUEUE
        for (int i = 0; i < g_queueCount; ++i) {
            QueueTrack *qt = &g_queue[i];

            lvi.iItem = i;
            lvi.iSubItem = 0;
            wchar_t numStr[16];
            swprintf(numStr, 16, L"%d", i + 1);
            lvi.pszText = numStr;
            ListView_InsertItem(g_hListView, &lvi);

            const wchar_t *st = L"Ready to Sync";
            if (qt->status == STATUS_DUPLICATE) st = L"✓ In Library (Skipped)";
            else if (qt->status == STATUS_SYNCING) st = L"⚡ Syncing...";
            else if (qt->status == STATUS_SYNCED) st = L"✓ Synced to iPhone";
            else if (qt->status == STATUS_ERROR) st = L"❌ Error";

            ListView_SetItemText(g_hListView, i, 1, (LPWSTR)st);
            ListView_SetItemText(g_hListView, i, 2, qt->title);
            ListView_SetItemText(g_hListView, i, 3, qt->artist);
            ListView_SetItemText(g_hListView, i, 4, qt->album);

            wchar_t sizeStr[32];
            swprintf(sizeStr, 32, L"%.2f MB", (double)qt->fileSize / (1024.0 * 1024.0));
            ListView_SetItemText(g_hListView, i, 5, sizeStr);
            ListView_SetItemText(g_hListView, i, 6, qt->filePath);
        }

        if (g_queueCount == 0) {
            swprintf(g_statusText, 256, L"Queue is empty. Drop music files here or click 'Push Album'.");
        } else {
            int newCnt = 0, dupCnt = 0;
            for (int i = 0; i < g_queueCount; ++i) {
                if (g_queue[i].isDuplicate) dupCnt++;
                else newCnt++;
            }
            if (dupCnt > 0) {
                swprintf(g_statusText, 256, L"Queue: %d tracks (%d new, %d already synced)", g_queueCount, newCnt, dupCnt);
            } else {
                swprintf(g_statusText, 256, L"Queue: %d tracks ready to sync", g_queueCount);
            }
        }
    }

    if (g_hSidebar && g_hItemQueue) {
        wchar_t qTitle[64];
        swprintf(qTitle, 64, L"⚡ Transfer Queue (%d)", g_queueCount);
        TVITEMW tviQ; memset(&tviQ, 0, sizeof(tviQ));
        tviQ.hItem = g_hItemQueue; tviQ.mask = TVIF_TEXT; tviQ.pszText = qTitle;
        SendMessageW(g_hSidebar, TVM_SETITEMW, 0, (LPARAM)&tviQ);
    }

    SendMessage(g_hListView, WM_SETREDRAW, TRUE, 0);
    UpdateSelectedArtworkPreview();
    UpdateWindow(g_hListView);
}

static int g_lastSkippedDuplicates = 0;

void AddFileToQueue(const wchar_t *filePath) {
    if (!filePath || !IsSupportedAudioFile(filePath)) return;
    if (g_queueCount >= MAX_QUEUE_TRACKS) return;
    for (int i = 0; i < g_queueCount; ++i) {
        if (_wcsicmp(g_queue[i].filePath, filePath) == 0) return;
    }

    QueueTrack t;
    if (!ReadAudioMetadata(filePath, &t)) return;

    // Do NOT add music to the queue when it's already on the phone!
    if (IsDuplicateOnDevice(t.title, t.artist, t.album)) {
        g_lastSkippedDuplicates++;
        return;
    }

    t.isDuplicate = 0;
    t.status = STATUS_READY;
    g_queue[g_queueCount++] = t;
}

void AddFolderToQueue(const wchar_t *folderPath) {
    wchar_t searchPath[MAX_PATH];
    swprintf(searchPath, MAX_PATH, L"%ls\\*", folderPath);

    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(searchPath, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;

    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        wchar_t fullPath[MAX_PATH];
        swprintf(fullPath, MAX_PATH, L"%ls\\%ls", folderPath, fd.cFileName);

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            AddFolderToQueue(fullPath);
        } else {
            if (IsSupportedAudioFile(fd.cFileName)) {
                AddFileToQueue(fullPath);
            }
        }
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);
}

// Determine unified Album Artist & Compilation status for any track in an album
static void ResolveAlbumArtistForTrack(QueueTrack *t, wchar_t *outAlbumArtist, int maxLen, int *outIsComp) {
    *outIsComp = t->isCompilation;
    if (t->albumArtist[0] != L'\0') {
        wcsncpy(outAlbumArtist, t->albumArtist, maxLen - 1);
        outAlbumArtist[maxLen - 1] = L'\0';
        return;
    }

    // Check if any other track in the queue with the same album has an explicit albumArtist
    for (int k = 0; k < g_queueCount; ++k) {
        if (_wcsicmp(g_queue[k].album, t->album) == 0 && g_queue[k].albumArtist[0] != L'\0') {
            wcsncpy(outAlbumArtist, g_queue[k].albumArtist, maxLen - 1);
            outAlbumArtist[maxLen - 1] = L'\0';
            return;
        }
    }

    // Count artist occurrences among tracks in the same album
    int totalAlbumTracks = 0;
    int maxCount = 0;
    const wchar_t *dominantArtist = t->artist;

    for (int i = 0; i < g_queueCount; ++i) {
        if (_wcsicmp(g_queue[i].album, t->album) == 0) {
            totalAlbumTracks++;
            int c = 0;
            for (int j = 0; j < g_queueCount; ++j) {
                if (_wcsicmp(g_queue[j].album, t->album) == 0 && _wcsicmp(g_queue[j].artist, g_queue[i].artist) == 0) {
                    c++;
                }
            }
            if (c > maxCount) {
                maxCount = c;
                dominantArtist = g_queue[i].artist;
            }
        }
    }

    if (maxCount >= (totalAlbumTracks + 2) / 3 || maxCount >= 2) {
        wcsncpy(outAlbumArtist, dominantArtist, maxLen - 1);
        outAlbumArtist[maxLen - 1] = L'\0';
    } else {
        wcsncpy(outAlbumArtist, L"Various Artists", maxLen - 1);
        outAlbumArtist[maxLen - 1] = L'\0';
        *outIsComp = 1;
    }
}

// Push Album directly to iPhone
void OnPushAlbumClicked() {
    if (!g_deviceConnected || !g_currentDeviceId) {
        MessageBoxW(g_hMainWnd, L"Connect your iPhone via USB first.", L"iPhone Not Connected", MB_ICONWARNING);
        return;
    }

    BROWSEINFOW bi;
    memset(&bi, 0, sizeof(BROWSEINFOW));
    bi.hwndOwner = g_hMainWnd;
    bi.lpszTitle = L"Select an album folder:";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;

    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return;

    wchar_t albumFolder[MAX_PATH];
    if (!SHGetPathFromIDListW(pidl, albumFolder)) {
        CoTaskMemFree(pidl);
        return;
    }
    CoTaskMemFree(pidl);

    // Save previous count
    int prevQueueCount = g_queueCount;
    g_lastSkippedDuplicates = 0;
    AddFolderToQueue(albumFolder);
    int addedCount = g_queueCount - prevQueueCount;

    if (addedCount == 0) {
        if (g_lastSkippedDuplicates > 0) {
            wchar_t alreadyMsg[512];
            swprintf(alreadyMsg, 512, L"All %d track%ls in this folder are already on your iPhone.",
                     g_lastSkippedDuplicates, g_lastSkippedDuplicates == 1 ? L"" : L"s");
            MessageBoxW(g_hMainWnd, alreadyMsg, L"Already on iPhone", MB_ICONINFORMATION);
        } else {
            MessageBoxW(g_hMainWnd, L"No supported audio files found in folder.", L"No Audio Files", MB_ICONINFORMATION);
        }
        return;
    }

    wchar_t *albumName = g_queue[prevQueueCount].album;
    wchar_t artistName[256] = {0};
    int isComp = 0;
    ResolveAlbumArtistForTrack(&g_queue[prevQueueCount], artistName, 256, &isComp);

    wchar_t confirmMsg[512];
    if (g_lastSkippedDuplicates > 0) {
        swprintf(confirmMsg, 512, L"Transfer %d new track%ls from \"%ls\" to your iPhone?\n(%d duplicate track%ls already on device were skipped)",
                 addedCount, addedCount == 1 ? L"" : L"s", albumName,
                 g_lastSkippedDuplicates, g_lastSkippedDuplicates == 1 ? L"" : L"s");
    } else {
        swprintf(confirmMsg, 512, L"Transfer %d track%ls from \"%ls\" to your iPhone?",
                 addedCount, addedCount == 1 ? L"" : L"s", albumName);
    }

    if (MessageBoxW(g_hMainWnd, confirmMsg, L"Push Album", MB_YESNO | MB_ICONQUESTION) == IDYES) {
        // Start push worker thread
        CreateThread(NULL, 0, SyncQueueWorker, NULL, 0, NULL);
    } else {
        // Switch to queue so user can inspect
        SwitchView(VIEW_TRANSFER_QUEUE);
        SendMessageW(g_hSidebar, TVM_SELECTITEM, TVGN_CARET, (LPARAM)g_hItemQueue);
    }
}

void OnAddTracksClicked() {
    wchar_t fileBuf[32768] = {0};
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(OPENFILENAMEW));
    ofn.lStructSize = sizeof(OPENFILENAMEW);
    ofn.hwndOwner = g_hMainWnd;
    ofn.lpstrFilter = L"Music Files (*.mp3;*.m4a;*.aac;*.alac;*.flac;*.wav;*.aiff;*.aif)\0*.mp3;*.m4a;*.aac;*.alac;*.flac;*.wav;*.aiff;*.aif\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = 32768;
    ofn.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;

    if (GetOpenFileNameW(&ofn)) {
        wchar_t *p = fileBuf;
        wchar_t dir[MAX_PATH];
        wcsncpy(dir, p, MAX_PATH - 1);
        p += wcslen(p) + 1;

        int prevQueueCount = g_queueCount;
        g_lastSkippedDuplicates = 0;

        if (*p == L'\0') {
            AddFileToQueue(dir);
        } else {
            while (*p) {
                wchar_t fullPath[MAX_PATH];
                swprintf(fullPath, MAX_PATH, L"%ls\\%ls", dir, p);
                AddFileToQueue(fullPath);
                p += wcslen(p) + 1;
            }
        }
        int added = g_queueCount - prevQueueCount;
        if (added > 0) {
            SwitchView(VIEW_TRANSFER_QUEUE);
            SendMessageW(g_hSidebar, TVM_SELECTITEM, TVGN_CARET, (LPARAM)g_hItemQueue);
        } else if (g_lastSkippedDuplicates > 0) {
            wchar_t alreadyMsg[512];
            swprintf(alreadyMsg, 512, L"%d track%ls already on your iPhone (0 added to queue).",
                     g_lastSkippedDuplicates, g_lastSkippedDuplicates == 1 ? L" is" : L"s are");
            MessageBoxW(g_hMainWnd, alreadyMsg, L"Already on iPhone", MB_ICONINFORMATION);
        }
    }
}

// CopyTrans Feature: Export selected tracks from iPhone directly to a folder on PC
void ExportSelectedTracks() {
    if (g_activeView != VIEW_DEVICE_LIBRARY || !g_deviceConnected || !g_currentDeviceId) return;

    int selCount = ListView_GetSelectedCount(g_hListView);
    if (selCount == 0) {
        MessageBoxW(g_hMainWnd, L"Select tracks to export first.", L"Export", MB_ICONINFORMATION);
        return;
    }

    BROWSEINFOW bi;
    memset(&bi, 0, sizeof(BROWSEINFOW));
    bi.hwndOwner = g_hMainWnd;
    bi.lpszTitle = L"Select destination folder on PC:";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;

    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return;

    wchar_t destFolder[MAX_PATH];
    if (!SHGetPathFromIDListW(pidl, destFolder)) {
        CoTaskMemFree(pidl);
        return;
    }
    CoTaskMemFree(pidl);

    AppleSession sess;
    if (!Apple_StartSession(&sess, g_currentDeviceId, g_currentDeviceUdid)) {
        MessageBoxW(g_hMainWnd, L"Failed to connect to device storage.", L"Export Error", MB_ICONERROR);
        return;
    }

    Apple_PostNotification(&sess, "com.apple.itunes-mobdev.syncWillStart");
    Sleep(200);

    int exported = 0;
    int idx = -1;
    while ((idx = ListView_GetNextItem(g_hListView, idx, LVNI_SELECTED)) != -1) {
        int origIdx = (int)LvGetParam(g_hListView, idx);
        if (origIdx < 0 || origIdx >= g_deviceTrackCount) continue;
        DeviceTrack *dt = &g_deviceTracks[origIdx];

        char remotePath[512];
        snprintf(remotePath, sizeof(remotePath), "/%s/%s", dt->remoteDir, dt->location);

        unsigned long long hRemote = 0;
        if (Apple_AfcOpenFile(&sess, remotePath, AFC_MODE_RDONLY, &hRemote) == 0 && hRemote) {
            wchar_t wTitle[256] = {0};
            wchar_t wArtist[256] = {0};
            MultiByteToWideChar(CP_UTF8, 0, dt->title, -1, wTitle, 256);
            MultiByteToWideChar(CP_UTF8, 0, dt->artist, -1, wArtist, 256);

            for (int k = 0; wTitle[k]; ++k) if (wcschr(L"\\/:*?\"<>|", wTitle[k])) wTitle[k] = L'_';
            for (int k = 0; wArtist[k]; ++k) if (wcschr(L"\\/:*?\"<>|", wArtist[k])) wArtist[k] = L'_';

            wchar_t wExt[16] = L".mp3";
            const char *dotLoc = strrchr(dt->location, '.');
            if (dotLoc && strlen(dotLoc) < 12) {
                MultiByteToWideChar(CP_UTF8, 0, dotLoc, -1, wExt, 16);
            }

            wchar_t outPath[MAX_PATH];
            swprintf(outPath, MAX_PATH, L"%ls\\%ls - %ls%ls", destFolder, wArtist, wTitle, wExt);

            FILE *fOut = _wfopen(outPath, L"wb");
            if (fOut) {
                char chunk[32768];
                unsigned long long rBytes = 0;
                while (Apple_AfcReadFile(&sess, hRemote, chunk, sizeof(chunk), &rBytes) == 0 && rBytes > 0) {
                    fwrite(chunk, 1, (size_t)rBytes, fOut);
                    rBytes = 0;
                }
                fclose(fOut);
                exported++;
            }
            Apple_AfcCloseFile(&sess, hRemote);
        }
    }

    Apple_StopSession(&sess);

    wchar_t msg[256];
    swprintf(msg, 256, L"Exported %d track%ls to:\n%ls", exported, exported == 1 ? L"" : L"s", destFolder);
    MessageBoxW(g_hMainWnd, msg, L"Export Complete", MB_ICONINFORMATION);
}

// Load library from local cached SQLite db
int LoadLocalCachedLibrary() {
    if (!pSqlOpen || !pSqlPrepare) return 0;
    sqlite3 *db = NULL;
    if (pSqlOpen(g_localDbPath, &db) != 0 || !db) return 0;
    if (pSqlExec) pSqlExec(db, "PRAGMA wal_checkpoint(TRUNCATE);", NULL, NULL, NULL);

    if (!g_deviceTracks) {
        g_deviceTracks = (DeviceTrack*)malloc(sizeof(DeviceTrack) * MAX_DEVICE_TRACKS);
    }
    g_deviceTrackCount = 0;
    g_deviceAudioTotalBytes = 0;

    const char *query = 
        "SELECT item.item_pid, "
        "       COALESCE(item_extra.title, 'Unknown Title'), "
        "       COALESCE(item_artist.item_artist, 'Unknown Artist'), "
        "       COALESCE(album.album, 'Unknown Album'), "
        "       COALESCE(item_extra.location, ''), "
        "       COALESCE(base_location.path, 'iTunes_Control/Music/F00'), "
        "       COALESCE(item_extra.file_size, 0), "
        "       COALESCE(item_extra.total_time_ms, 0), "
        "       COALESCE(item.track_number, 0), "
        "       COALESCE(at_alb.artwork_token, at_item.artwork_token, '') "
        "FROM item "
        "LEFT JOIN item_extra ON item.item_pid=item_extra.item_pid "
        "LEFT JOIN item_artist ON item.item_artist_pid=item_artist.item_artist_pid "
        "LEFT JOIN album ON item.album_pid=album.album_pid "
        "LEFT JOIN base_location ON item.base_location_id=base_location.base_location_id "
        "LEFT JOIN artwork_token at_alb ON (item.album_pid=at_alb.entity_pid AND at_alb.entity_type=4) "
        "LEFT JOIN artwork_token at_item ON (item.item_pid=at_item.entity_pid AND at_item.entity_type=0);";

    sqlite3_stmt *stmt = NULL;
    if (pSqlPrepare(db, query, -1, &stmt, NULL) == 0 && stmt) {
        while (pSqlStep(stmt) == 100 && g_deviceTrackCount < MAX_DEVICE_TRACKS) {
            DeviceTrack *dt = &g_deviceTracks[g_deviceTrackCount];
            dt->item_pid = pSqlColInt64(stmt, 0);
            const char *t = (const char*)pSqlColText(stmt, 1);
            const char *a = (const char*)pSqlColText(stmt, 2);
            const char *al = (const char*)pSqlColText(stmt, 3);
            const char *loc = (const char*)pSqlColText(stmt, 4);
            const char *dir = (const char*)pSqlColText(stmt, 5);
            long long fSize = pSqlColInt64(stmt, 6);
            long long dur = pSqlColInt64(stmt, 7);
            int trk = (int)pSqlColInt64(stmt, 8);
            const char *tok = (const char*)pSqlColText(stmt, 9);

            snprintf(dt->title, sizeof(dt->title), "%s", t ? t : "");
            snprintf(dt->artist, sizeof(dt->artist), "%s", a ? a : "");
            snprintf(dt->album, sizeof(dt->album), "%s", al ? al : "");
            NormalizeStr(dt->title, dt->normTitle, sizeof(dt->normTitle));
            NormalizeStr(dt->artist, dt->normArtist, sizeof(dt->normArtist));
            NormalizeStr(dt->album, dt->normAlbum, sizeof(dt->normAlbum));
            snprintf(dt->location, sizeof(dt->location), "%s", loc ? loc : "");
            snprintf(dt->remoteDir, sizeof(dt->remoteDir), "%s", dir ? dir : "iTunes_Control/Music/F00");
            snprintf(dt->artworkToken, sizeof(dt->artworkToken), "%s", tok ? tok : "");
            dt->fileSize = fSize;
            dt->durationMs = dur;
            dt->trackNum = trk;

            g_deviceAudioTotalBytes += fSize;
            g_deviceTrackCount++;
        }
        pSqlFinalize(stmt);
    }
    pSqlClose(db);
    return 1;
}

static void GetArtworkCacheDir(char *outDir, int maxLen) {
    char tempPath[MAX_PATH] = {0};
    if (GetTempPathA(MAX_PATH, tempPath) > 0) {
        snprintf(outDir, maxLen, "%sEyeChoons_Artwork_%lu", tempPath, GetCurrentProcessId());
    } else {
        snprintf(outDir, maxLen, "EyeChoons_Artwork_%lu", GetCurrentProcessId());
    }
    CreateDirectoryA(outDir, NULL);
}

static void CleanupTempArtwork() {
    char cacheDir[MAX_PATH];
    char tempPath[MAX_PATH] = {0};
    if (GetTempPathA(MAX_PATH, tempPath) > 0) {
        snprintf(cacheDir, sizeof(cacheDir), "%sEyeChoons_Artwork_%lu", tempPath, GetCurrentProcessId());
    } else {
        snprintf(cacheDir, sizeof(cacheDir), "EyeChoons_Artwork_%lu", GetCurrentProcessId());
    }

    char searchPattern[MAX_PATH];
    snprintf(searchPattern, sizeof(searchPattern), "%s\\*.*", cacheDir);

    WIN32_FIND_DATAA ffd;
    HANDLE hFind = FindFirstFileA(searchPattern, &ffd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (!(ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                char filePath[MAX_PATH];
                snprintf(filePath, sizeof(filePath), "%s\\%s", cacheDir, ffd.cFileName);
                DeleteFileA(filePath);
            }
        } while (FindNextFileA(hFind, &ffd));
        FindClose(hFind);
    }
    RemoveDirectoryA(cacheDir);
}

static void CleanupStaleTempFiles() {
    char tempPath[MAX_PATH] = {0};
    if (GetTempPathA(MAX_PATH, tempPath) <= 0) return;

    char searchDb[MAX_PATH];
    snprintf(searchDb, sizeof(searchDb), "%sEyeChoons_*.db*", tempPath);
    WIN32_FIND_DATAA ffd;
    HANDLE hFind = FindFirstFileA(searchDb, &ffd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (!(ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                char full[MAX_PATH];
                snprintf(full, sizeof(full), "%s%s", tempPath, ffd.cFileName);
                if (g_localDbPath[0] == '\0' || _stricmp(full, g_localDbPath) != 0) {
                    DeleteFileA(full);
                }
            }
        } while (FindNextFileA(hFind, &ffd));
        FindClose(hFind);
    }
}

static void PreCacheDeviceArtwork(AppleSession *pSess) {
    if (!pSess) return;

    char cacheDir[MAX_PATH];
    GetArtworkCacheDir(cacheDir, sizeof(cacheDir));

    char visitedTokens[512][32];
    int visitedCount = 0;

    for (int i = 0; i < g_deviceTrackCount && visitedCount < 512; i++) {
        if (!g_devThreadRunning) break;
        const char *tok = g_deviceTracks[i].artworkToken;
        if (!tok || !tok[0]) continue;

        int seen = 0;
        for (int v = 0; v < visitedCount; v++) {
            if (strcmp(visitedTokens[v], tok) == 0) { seen = 1; break; }
        }
        if (seen) continue;
        strncpy(visitedTokens[visitedCount++], tok, 31);

        char localJpg[MAX_PATH];
        snprintf(localJpg, sizeof(localJpg), "%s\\%s.jpg", cacheDir, tok);

        wchar_t wLocalJpg[MAX_PATH];
        MultiByteToWideChar(CP_UTF8, 0, localJpg, -1, wLocalJpg, MAX_PATH);

        WIN32_FILE_ATTRIBUTE_DATA fad;
        if (GetFileAttributesExW(wLocalJpg, GetFileExInfoStandard, &fad) && !(fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            if (fad.nFileSizeLow > 0 || fad.nFileSizeHigh > 0) continue; // Already valid on disk
            DeleteFileW(wLocalJpg); // Delete corrupt 0-byte file
        }

        char sha1Hex[41] = {0};
        calc_sha1((const unsigned char*)tok, strlen(tok), sha1Hex);

        char remotePath[256];
        snprintf(remotePath, sizeof(remotePath), "/iTunes_Control/iTunes/Artwork/Originals/%.2s/%s", sha1Hex, sha1Hex + 2);

        unsigned long long hRemote = 0;
        if (Apple_AfcOpenFile(pSess, remotePath, AFC_MODE_RDONLY, &hRemote) == 0 && hRemote) {
            FILE *fOut = fopen(localJpg, "wb");
            if (fOut) {
                char buf[65536];
                unsigned long long bytesRead = 0;
                unsigned long long totalRead = 0;
                while (Apple_AfcReadFile(pSess, hRemote, buf, sizeof(buf), &bytesRead) == 0 && bytesRead > 0) {
                    if (!g_devThreadRunning) break;
                    fwrite(buf, 1, (size_t)bytesRead, fOut);
                    totalRead += bytesRead;
                    bytesRead = 0;
                }
                fclose(fOut);
                if (totalRead == 0 || !g_devThreadRunning) DeleteFileA(localJpg);
            }
            Apple_AfcCloseFile(pSess, hRemote);
        }
    }
}

// Pull iPhone database and read all tracks
int LoadDeviceLibrary() {
    AppleSession sess;
    if (!Apple_StartSession(&sess, g_currentDeviceId, g_currentDeviceUdid)) return 0;

    char localWal[MAX_PATH], localShm[MAX_PATH];
    snprintf(localWal, sizeof(localWal), "%s-wal", g_localDbPath);
    snprintf(localShm, sizeof(localShm), "%s-shm", g_localDbPath);
    DeleteFileA(localWal);
    DeleteFileA(localShm);

    unsigned long long file = 0;
    int r = Apple_AfcOpenFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb", AFC_MODE_RDONLY, &file);
    if (r == 0 && file) {
        FILE *localF = fopen(g_localDbPath, "wb");
        if (localF) {
            char *buf = (char*)malloc(262144);
            if (buf) {
                unsigned long long bytesRead = 0;
                while (Apple_AfcReadFile(&sess, file, buf, 262144, &bytesRead) == 0 && bytesRead > 0) {
                    if (!g_devThreadRunning) break;
                    fwrite(buf, 1, (size_t)bytesRead, localF);
                    bytesRead = 0;
                }
                free(buf);
            }
            fclose(localF);
        }
        Apple_AfcCloseFile(&sess, file);
        DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-wal", localWal);
        DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-shm", localShm);
    }

    int ok = LoadLocalCachedLibrary();
    if (ok) {
        PreCacheDeviceArtwork(&sess);
    }
    Apple_StopSession(&sess);
    return ok;
}

static void CleanupTempDatabase() {
    if (g_localDbPath[0] != '\0') {
        DeleteFileA(g_localDbPath);
        char tmpWal[MAX_PATH], tmpShm[MAX_PATH];
        snprintf(tmpWal, sizeof(tmpWal), "%s-wal", g_localDbPath);
        DeleteFileA(tmpWal);
        snprintf(tmpShm, sizeof(tmpShm), "%s-shm", g_localDbPath);
        DeleteFileA(tmpShm);
    }
    CleanupTempArtwork();
}

DWORD WINAPI DeviceMonitorThread(LPVOID param) {
    while (g_devThreadRunning) {
        int devId = 0;
        char udid[64] = {0};
        int found = Apple_FindDevice(&devId, udid, sizeof(udid));
        if (found) {
            if (!g_deviceConnected || g_currentDeviceId != devId) {
                g_currentDeviceId = devId;
                strncpy(g_currentDeviceUdid, udid, sizeof(g_currentDeviceUdid) - 1);
                int ok = LoadDeviceLibrary();
                if (ok) {
                    g_deviceConnected = 1;
                    wcsncpy(g_deviceName, L"iPhone Connected", 255);
                    PostMessageW(g_hMainWnd, WM_APP_DEVICE_CONNECTED, 0, 0);
                }
            }
        } else {
            if (g_deviceConnected) {
                g_deviceConnected = 0;
                g_currentDeviceId = 0;
                CleanupTempDatabase();
                if (g_deviceTracks) {
                    free(g_deviceTracks);
                    g_deviceTracks = NULL;
                    g_deviceTrackCount = 0;
                    g_deviceAudioTotalBytes = 0;
                }
                PostMessageW(g_hMainWnd, WM_APP_DEVICE_DISCONNECTED, 0, 0);
            }
        }
        Sleep(1000);
    }
    return 0;
}

// Decode one UTF-8 codepoint from s[*idx] and advance *idx
static unsigned int NextUtf8Codepoint(const unsigned char *s, int *idx) {
    unsigned char b0 = s[*idx];
    if (b0 < 0x80) {
        (*idx)++;
        return b0;
    }
    if ((b0 & 0xE0) == 0xC0 && (s[*idx + 1] & 0xC0) == 0x80) {
        unsigned int cp = ((b0 & 0x1F) << 6) | (s[*idx + 1] & 0x3F);
        (*idx) += 2;
        return cp;
    }
    if ((b0 & 0xF0) == 0xE0 && (s[*idx + 1] & 0xC0) == 0x80 && (s[*idx + 2] & 0xC0) == 0x80) {
        unsigned int cp = ((b0 & 0x0F) << 12) | ((s[*idx + 1] & 0x3F) << 6) | (s[*idx + 2] & 0x3F);
        (*idx) += 3;
        return cp;
    }
    if ((b0 & 0xF8) == 0xF0 && (s[*idx + 1] & 0xC0) == 0x80 && (s[*idx + 2] & 0xC0) == 0x80 && (s[*idx + 3] & 0xC0) == 0x80) {
        unsigned int cp = ((b0 & 0x07) << 18) | ((s[*idx + 1] & 0x3F) << 12) | ((s[*idx + 2] & 0x3F) << 6) | (s[*idx + 3] & 0x3F);
        (*idx) += 4;
        return cp;
    }
    (*idx)++;
    return b0;
}

// Fold codepoint to uppercase ASCII letter/digit, 0 if ignorable punctuation/space, or -1 if non-Latin script
static int FoldCodepointToSortChar(unsigned int cp) {
    if (cp >= 'a' && cp <= 'z') return (int)(cp - 32);
    if (cp >= 'A' && cp <= 'Z') return (int)cp;
    if (cp >= '0' && cp <= '9') return (int)cp;

    // Latin-1 Supplement
    if ((cp >= 0xC0 && cp <= 0xC6) || (cp >= 0xE0 && cp <= 0xE6)) return 'A';
    if (cp == 0xC7 || cp == 0xE7) return 'C';
    if ((cp >= 0xC8 && cp <= 0xCB) || (cp >= 0xE8 && cp <= 0xEB)) return 'E';
    if ((cp >= 0xCC && cp <= 0xCF) || (cp >= 0xEC && cp <= 0xEF)) return 'I';
    if (cp == 0xD0 || cp == 0xF0) return 'D';
    if (cp == 0xD1 || cp == 0xF1) return 'N';
    if ((cp >= 0xD2 && cp <= 0xD6) || cp == 0xD8 || (cp >= 0xF2 && cp <= 0xF6) || cp == 0xF8) return 'O';
    if ((cp >= 0xD9 && cp <= 0xDC) || (cp >= 0xF9 && cp <= 0xFC)) return 'U';
    if (cp == 0xDD || cp == 0xFD || cp == 0xFF || cp == 0x178) return 'Y';
    if (cp == 0xDF || cp == 0x17F) return 'S';
    if (cp == 0xDE || cp == 0xFE) return 'T';

    // Latin Extended-A
    if (cp >= 0x100 && cp <= 0x105) return 'A';
    if (cp >= 0x106 && cp <= 0x10D) return 'C';
    if (cp >= 0x10E && cp <= 0x111) return 'D';
    if (cp >= 0x112 && cp <= 0x11B) return 'E';
    if (cp >= 0x11C && cp <= 0x123) return 'G';
    if (cp >= 0x124 && cp <= 0x127) return 'H';
    if (cp >= 0x128 && cp <= 0x131) return 'I';
    if (cp >= 0x134 && cp <= 0x135) return 'J';
    if (cp >= 0x136 && cp <= 0x138) return 'K';
    if (cp >= 0x139 && cp <= 0x142) return 'L';
    if (cp >= 0x143 && cp <= 0x14B) return 'N';
    if (cp >= 0x14C && cp <= 0x151) return 'O';
    if (cp >= 0x154 && cp <= 0x159) return 'R';
    if (cp >= 0x15A && cp <= 0x161) return 'S';
    if (cp >= 0x162 && cp <= 0x167) return 'T';
    if (cp >= 0x168 && cp <= 0x173) return 'U';
    if (cp >= 0x174 && cp <= 0x175) return 'W';
    if (cp >= 0x176 && cp <= 0x177) return 'Y';
    if (cp >= 0x179 && cp <= 0x17E) return 'Z';
    if (cp == 0x192) return 'F';

    // Punctuation, whitespace, smart quotes/dashes
    if (cp <= 0x2F || (cp >= 0x3A && cp <= 0x40) || (cp >= 0x5B && cp <= 0x60) ||
        (cp >= 0x7B && cp <= 0xBF) || (cp >= 0x2000 && cp <= 0x206F) || (cp >= 0x3000 && cp <= 0x303F)) {
        return 0;
    }
    return -1;
}

// Apple MediaLibrary section bucket: 0..25 = A..Z, 26 = '#' (digits/non-Latin), 27 = empty
static int ComputeSectionFromText(const char *utf8) {
    if (!utf8 || !utf8[0]) return 27;
    const unsigned char *s = (const unsigned char *)utf8;
    int i = 0;
    while (s[i]) {
        unsigned int cp = NextUtf8Codepoint(s, &i);
        int f = FoldCodepointToSortChar(cp);
        if (f == 0) continue;
        if (f >= 'A' && f <= 'Z') return f - 'A';
        return 26;
    }
    return 26;
}

static void GetEyeChoonsConfigDir(char *outDir, int maxLen) {
    char appData[MAX_PATH] = {0};
    if (GetEnvironmentVariableA("APPDATA", appData, MAX_PATH) > 0) {
        snprintf(outDir, maxLen, "%s\\EyeChoons", appData);
        CreateDirectoryA(outDir, NULL);
    } else {
        snprintf(outDir, maxLen, ".");
    }
}

static void LoadSortOverrides(void) {
    g_sortOverrideCount = 0;
    char dir[MAX_PATH], path[MAX_PATH];
    GetEyeChoonsConfigDir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s\\sort_overrides.txt", dir);
    FILE *fp = fopen(path, "r");
    if (!fp) return;
    char line[600];
    while (fgets(line, sizeof(line), fp) && g_sortOverrideCount < MAX_SORT_OVERRIDES) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) line[--len] = '\0';
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0' || *p == '#') continue;
        char *arrow = strstr(p, "=>");
        if (!arrow) continue;
        *arrow = '\0';
        char *lhs = p;
        char *rhs = arrow + 2;
        size_t lLen = strlen(lhs);
        while (lLen > 0 && (lhs[lLen - 1] == ' ' || lhs[lLen - 1] == '\t')) lhs[--lLen] = '\0';
        while (*rhs == ' ' || *rhs == '\t') rhs++;
        size_t rLen = strlen(rhs);
        while (rLen > 0 && (rhs[rLen - 1] == ' ' || rhs[rLen - 1] == '\t')) rhs[--rLen] = '\0';
        if (lhs[0] && rhs[0]) {
            strncpy(g_sortOverrides[g_sortOverrideCount].matchName, lhs, 255);
            g_sortOverrides[g_sortOverrideCount].matchName[255] = '\0';
            strncpy(g_sortOverrides[g_sortOverrideCount].sortAs, rhs, 255);
            g_sortOverrides[g_sortOverrideCount].sortAs[255] = '\0';
            g_sortOverrideCount++;
        }
    }
    fclose(fp);
}

static void SaveSortOverridesFromText(const char *utf8Text) {
    char dir[MAX_PATH], path[MAX_PATH];
    GetEyeChoonsConfigDir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s\\sort_overrides.txt", dir);
    FILE *fp = fopen(path, "wb");
    if (fp) {
        if (utf8Text) fwrite(utf8Text, 1, strlen(utf8Text), fp);
        fclose(fp);
    }
    LoadSortOverrides();
}

static void LoadAppSettings(void) {
    char dir[MAX_PATH], path[MAX_PATH];
    GetEyeChoonsConfigDir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s\\settings.ini", dir);
    g_sortRegime = (SortRegime)GetPrivateProfileIntA("Sorting", "Regime", SORT_REGIME_APPLE, path);
    if (g_sortRegime < 0 || g_sortRegime > SORT_REGIME_STRIP_TRACK_NUMS) g_sortRegime = SORT_REGIME_APPLE;
    g_transcodeMode = (TranscodeMode)GetPrivateProfileIntA("Sync", "TranscodeMode", TRANSCODE_OFF, path);
    if (g_transcodeMode < 0 || g_transcodeMode > TRANSCODE_AUTO_128) g_transcodeMode = TRANSCODE_OFF;
    LoadSortOverrides();
}

static void SaveAppSettings(void) {
    char dir[MAX_PATH], path[MAX_PATH], buf[32];
    GetEyeChoonsConfigDir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s\\settings.ini", dir);
    snprintf(buf, sizeof(buf), "%d", (int)g_sortRegime);
    WritePrivateProfileStringA("Sorting", "Regime", buf, path);
    snprintf(buf, sizeof(buf), "%d", (int)g_transcodeMode);
    WritePrivateProfileStringA("Sync", "TranscodeMode", buf, path);
}

static const char *FindCustomSortOverride(const char *rawUtf8) {
    if (!rawUtf8 || !rawUtf8[0]) return NULL;
    for (int i = 0; i < g_sortOverrideCount; i++) {
        if (strcmp(rawUtf8, g_sortOverrides[i].matchName) == 0) {
            return g_sortOverrides[i].sortAs;
        }
    }
    return NULL;
}

// Map TranscodeMode -> AAC target bitrate (kbps) and lossy re-encode cutoff (kbps)
static int GetTranscodeModeParams(TranscodeMode mode, int *outTargetKbps, int *outLossyThresholdKbps) {
    int targetKbps = 192;
    int thresholdKbps = 220;
    switch (mode) {
    case TRANSCODE_AUTO_256: targetKbps = 256; thresholdKbps = 270; break;
    case TRANSCODE_AUTO_192: targetKbps = 192; thresholdKbps = 220; break;
    case TRANSCODE_AUTO_160: targetKbps = 160; thresholdKbps = 192; break;
    case TRANSCODE_AUTO_128: targetKbps = 128; thresholdKbps = 160; break;
    default: return 0;
    }
    if (outTargetKbps) *outTargetKbps = targetKbps;
    if (outLossyThresholdKbps) *outLossyThresholdKbps = thresholdKbps;
    return 1;
}

static int IsLosslessAudioExt(const char *ext) {
    if (!ext || !ext[0]) return 0;
    return (_stricmp(ext, ".flac") == 0 || _stricmp(ext, ".alac") == 0 ||
            _stricmp(ext, ".wav") == 0 || _stricmp(ext, ".aiff") == 0 || _stricmp(ext, ".aif") == 0);
}

// Determine whether a queued track should be lossy-transcoded to AAC-LC (.m4a)
static int ShouldTranscodeTrack(const QueueTrack *t, int *outTargetKbps) {
    int targetKbps = 0, lossyThresholdKbps = 0;
    if (!t || !GetTranscodeModeParams(g_transcodeMode, &targetKbps, &lossyThresholdKbps)) return 0;
    if (outTargetKbps) *outTargetKbps = targetKbps;

    if (IsLosslessAudioExt(t->fileExt)) return 1;

    long dur = t->durationMs > 0 ? t->durationMs : 210000;
    long estKbps = (long)(((long long)t->fileSize * 8LL) / dur);
    return (estKbps > lossyThresholdKbps) ? 1 : 0;
}

// Determine whether an existing iPhone library track qualifies for AAC-LC re-encoding
static int ShouldReencodeDeviceTrack(const char *location, int audioFormat, long long fileSize, long long durationMs, int dbBitRate, TranscodeMode mode, int *outTargetKbps, int *outIsLossless) {
    int targetKbps = 0, lossyThresholdKbps = 0;
    if (!location || !location[0] || !GetTranscodeModeParams(mode, &targetKbps, &lossyThresholdKbps)) return 0;
    if (outTargetKbps) *outTargetKbps = targetKbps;

    const char *dot = strrchr(location, '.');
    int isLossless = (audioFormat == 601 || (dot && IsLosslessAudioExt(dot))) ? 1 : 0;
    if (outIsLossless) *outIsLossless = isLossless;
    if (isLossless) return 1;

    long long estKbps = 0;
    if (durationMs > 0 && fileSize > 0) {
        estKbps = (fileSize * 8LL) / durationMs;
    } else if (dbBitRate > 0) {
        estKbps = dbBitRate;
    }
    return (estKbps > (long long)lossyThresholdKbps) ? 1 : 0;
}

static int GetOptimalTranscodeWorkers(int totalItems) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    int n = (int)si.dwNumberOfProcessors;
    if (n < 2) n = 2;
    if (n > 8) n = 8;
    if (totalItems > 0 && n > totalItems) n = totalItems;
    return n;
}

// Native Windows Media Foundation AAC-LC transcoder core (requires COM + MFStartup active on thread)
static int MFTranscodeToM4ACore(const wchar_t *srcPath, const wchar_t *dstPath, UINT32 targetBitrateBps) {
    IMFSourceReader *pReader = NULL;
    IMFSinkWriter *pWriter = NULL;
    IMFAttributes *pAttr = NULL;
    IMFMediaType *pPcmReq = NULL;
    IMFMediaType *pPcmActual = NULL;
    IMFMediaType *pOutType = NULL;
    DWORD streamIdx = 0;

    if (SUCCEEDED(MFCreateAttributes(&pAttr, 2)) && pAttr) {
        IMFAttributes_SetUINT32(pAttr, &MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
        IMFAttributes_SetUINT32(pAttr, &MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    }

    HRESULT hr = MFCreateSourceReaderFromURL(srcPath, pAttr, &pReader);
    if (FAILED(hr)) goto cleanup;

    hr = IMFSourceReader_SetStreamSelection(pReader, MF_SOURCE_READER_ALL_STREAMS, FALSE);
    if (FAILED(hr)) goto cleanup;
    hr = IMFSourceReader_SetStreamSelection(pReader, MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);
    if (FAILED(hr)) goto cleanup;

    hr = MFCreateMediaType(&pPcmReq);
    if (FAILED(hr)) goto cleanup;
    IMFMediaType_SetGUID(pPcmReq, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(pPcmReq, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
    IMFMediaType_SetUINT32(pPcmReq, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    IMFMediaType_SetUINT32(pPcmReq, &MF_MT_AUDIO_NUM_CHANNELS, 2);
    IMFMediaType_SetUINT32(pPcmReq, &MF_MT_AUDIO_SAMPLES_PER_SECOND, 44100);
    IMFMediaType_SetUINT32(pPcmReq, &MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
    IMFMediaType_SetUINT32(pPcmReq, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 44100 * 4);
    hr = IMFSourceReader_SetCurrentMediaType(pReader, MF_SOURCE_READER_FIRST_AUDIO_STREAM, NULL, pPcmReq);
    if (FAILED(hr)) goto cleanup;

    hr = IMFSourceReader_GetCurrentMediaType(pReader, MF_SOURCE_READER_FIRST_AUDIO_STREAM, &pPcmActual);
    if (FAILED(hr)) goto cleanup;

    UINT32 sr = 44100, ch = 2;
    IMFMediaType_GetUINT32(pPcmActual, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &sr);
    IMFMediaType_GetUINT32(pPcmActual, &MF_MT_AUDIO_NUM_CHANNELS, &ch);
    if (ch > 2) ch = 2;
    if (sr != 44100 && sr != 48000) sr = 44100;

    hr = MFCreateSinkWriterFromURL(dstPath, NULL, pAttr, &pWriter);
    if (FAILED(hr)) goto cleanup;

    hr = MFCreateMediaType(&pOutType);
    if (FAILED(hr)) goto cleanup;
    IMFMediaType_SetGUID(pOutType, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(pOutType, &MF_MT_SUBTYPE, &MFAudioFormat_AAC);
    IMFMediaType_SetUINT32(pOutType, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    IMFMediaType_SetUINT32(pOutType, &MF_MT_AUDIO_SAMPLES_PER_SECOND, sr);
    IMFMediaType_SetUINT32(pOutType, &MF_MT_AUDIO_NUM_CHANNELS, ch);
    IMFMediaType_SetUINT32(pOutType, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, targetBitrateBps / 8);

    hr = IMFSinkWriter_AddStream(pWriter, pOutType, &streamIdx);
    if (FAILED(hr)) goto cleanup;

    hr = IMFSinkWriter_SetInputMediaType(pWriter, streamIdx, pPcmActual, NULL);
    if (FAILED(hr)) goto cleanup;

    hr = IMFSinkWriter_BeginWriting(pWriter);
    if (FAILED(hr)) goto cleanup;

    while (1) {
        DWORD flags = 0;
        LONGLONG ts = 0;
        IMFSample *pSample = NULL;
        hr = IMFSourceReader_ReadSample(pReader, MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &flags, &ts, &pSample);
        if (FAILED(hr)) break;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            if (pSample) IMFSample_Release(pSample);
            hr = S_OK;
            break;
        }
        if (pSample) {
            hr = IMFSinkWriter_WriteSample(pWriter, streamIdx, pSample);
            IMFSample_Release(pSample);
            if (FAILED(hr)) break;
        }
    }
    if (SUCCEEDED(hr)) {
        hr = IMFSinkWriter_Finalize(pWriter);
    }

cleanup:
    if (pOutType) IMFMediaType_Release(pOutType);
    if (pPcmActual) IMFMediaType_Release(pPcmActual);
    if (pPcmReq) IMFMediaType_Release(pPcmReq);
    if (pAttr) IMFAttributes_Release(pAttr);
    if (pWriter) IMFSinkWriter_Release(pWriter);
    if (pReader) IMFSourceReader_Release(pReader);
    return SUCCEEDED(hr);
}

// Standalone one-shot wrapper for MFTranscodeToM4ACore
static int MFTranscodeToM4A(const wchar_t *srcPath, const wchar_t *dstPath, UINT32 targetBitrateBps) {
    HRESULT hrCo = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    int didCoInit = SUCCEEDED(hrCo);
    HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
    if (FAILED(hr)) {
        if (didCoInit) CoUninitialize();
        return 0;
    }
    int ok = MFTranscodeToM4ACore(srcPath, dstPath, targetBitrateBps);
    MFShutdown();
    if (didCoInit) CoUninitialize();
    return ok;
}

// Compute default sort string honoring active g_sortRegime & custom overrides
static void ComputeDefaultSortTextForRole(const char *inUtf8, char *outSort, int maxLen, int isTitle) {
    if (!inUtf8 || !outSort || maxLen <= 0) return;

    const char *ovr = FindCustomSortOverride(inUtf8);
    if (ovr) {
        strncpy(outSort, ovr, (size_t)(maxLen - 1));
        outSort[maxLen - 1] = '\0';
        return;
    }

    const char *p = inUtf8;
    while (*p == ' ' || *p == '\t') p++;

    // Optionally strip leading track numbers ("01 ", "1-02 ", "03 - ") on titles
    if (isTitle && g_sortRegime == SORT_REGIME_STRIP_TRACK_NUMS) {
        const char *q = p;
        if (isdigit((unsigned char)*q)) {
            while (isdigit((unsigned char)*q)) q++;
            if (*q == '-' && isdigit((unsigned char)q[1])) {
                q++;
                while (isdigit((unsigned char)*q)) q++;
            }
            while (*q == ' ' || *q == '.' || *q == '-') q++;
            if (*q != '\0' && q != p && (q[-1] == ' ' || q[-1] == '.' || q[-1] == '-')) {
                p = q;
            }
        }
    }

    const char *after = p;
    if (g_sortRegime != SORT_REGIME_LITERAL) {
        if (_strnicmp(p, "The ", 4) == 0) after = p + 4;
        else if (_strnicmp(p, "An ", 3) == 0) after = p + 3;
        else if (_strnicmp(p, "A ", 2) == 0) after = p + 2;
        while (after != p && (*after == ' ' || *after == '\t')) after++;
    }
    const char *chosen = (*after != '\0') ? after : p;

    strncpy(outSort, chosen, (size_t)(maxLen - 1));
    outSort[maxLen - 1] = '\0';
}

static void ComputeDefaultSortText(const char *inUtf8, char *outSort, int maxLen) {
    ComputeDefaultSortTextForRole(inUtf8, outSort, maxLen, 0);
}

static void BuildNormSortKeyStr(const char *utf8, char *outKey, int maxLen) {
    if (!outKey || maxLen <= 0) return;
    outKey[0] = '\0';
    if (!utf8 || !utf8[0]) return;

    const unsigned char *s = (const unsigned char *)utf8;
    int i = 0, o = 0, started = 0, prevSpace = 0;
    while (s[i] && o < maxLen - 5) {
        int startIdx = i;
        unsigned int cp = NextUtf8Codepoint(s, &i);
        int f = FoldCodepointToSortChar(cp);
        if (f == 0) {
            if (started && !prevSpace) {
                outKey[o++] = ' ';
                prevSpace = 1;
            }
            continue;
        }
        started = 1;
        prevSpace = 0;
        if (f > 0) {
            outKey[o++] = (char)f;
        } else {
            int byteLen = i - startIdx;
            if (o + byteLen < maxLen - 1) {
                memcpy(outKey + o, s + startIdx, (size_t)byteLen);
                o += byteLen;
            }
        }
    }
    while (o > 0 && outKey[o - 1] == ' ') o--;
    outKey[o] = '\0';
}

typedef struct {
    char *name;
    char *normKey;
    int section;
} SortMapEntry;

static int NaturalStrCmp(const char *a, const char *b) {
    const unsigned char *pa = (const unsigned char *)a;
    const unsigned char *pb = (const unsigned char *)b;
    while (*pa && *pb) {
        if (*pa >= '0' && *pa <= '9' && *pb >= '0' && *pb <= '9') {
            while (*pa == '0') pa++;
            while (*pb == '0') pb++;
            const unsigned char *ea = pa;
            const unsigned char *eb = pb;
            while (*ea >= '0' && *ea <= '9') ea++;
            while (*eb >= '0' && *eb <= '9') eb++;
            int lenA = (int)(ea - pa);
            int lenB = (int)(eb - pb);
            if (lenA != lenB) return lenA - lenB;
            while (pa < ea) {
                if (*pa != *pb) return (int)*pa - (int)*pb;
                pa++;
                pb++;
            }
            continue;
        }
        if (*pa != *pb) return (int)*pa - (int)*pb;
        pa++;
        pb++;
    }
    if (*pa != *pb) return *pa ? 1 : -1;
    return 0;
}

static int CompareSortEntries(const void *pa, const void *pb) {
    const SortMapEntry *ea = (const SortMapEntry *)pa;
    const SortMapEntry *eb = (const SortMapEntry *)pb;
    int numFirst = (g_sortRegime == SORT_REGIME_NUMBERS_FIRST);
    int buckA = numFirst ? ((ea->section == 26) ? 0 : 1) : ((ea->section == 26) ? 1 : 0);
    int buckB = numFirst ? ((eb->section == 26) ? 0 : 1) : ((eb->section == 26) ? 1 : 0);
    if (buckA != buckB) return buckA - buckB;

    int cmp = NaturalStrCmp(ea->normKey, eb->normKey);
    if (cmp != 0) return cmp;
    int icmp = _stricmp(ea->name, eb->name);
    if (icmp != 0) return icmp;
    return strcmp(ea->name, eb->name);
}

static int CompareRawStrings(const void *pa, const void *pb) {
    const char *const *sa = (const char *const *)pa;
    const char *const *sb = (const char *const *)pb;
    return strcmp(*sa, *sb);
}

static int BuildAppleSortKeyBlob(const char *utf8, int section, unsigned char *outBlob, int maxBlob) {
    if (!outBlob || maxBlob < 8) return 0;
    int o = 0;
    outBlob[o++] = (section >= 26) ? 0x31 : 0x30;
    const unsigned char *s = (const unsigned char *)(utf8 ? utf8 : "");
    int i = 0;
    while (s[i] && o < maxBlob - 5) {
        int startIdx = i;
        unsigned int cp = NextUtf8Codepoint(s, &i);
        int f = FoldCodepointToSortChar(cp);
        if (f >= 'A' && f <= 'Z') {
            outBlob[o++] = (unsigned char)(0x2B + 2 * (f - 'A'));
        } else if (f >= '0' && f <= '9') {
            outBlob[o++] = 0x10;
            outBlob[o++] = (unsigned char)(0x02 + (f - '0'));
        } else if (cp == ' ') {
            outBlob[o++] = 0x04;
        } else if (cp == '-') {
            outBlob[o++] = 0x05;
        } else if (cp == '&') {
            outBlob[o++] = 0x06;
        } else if (f < 0) {
            int blen = i - startIdx;
            for (int k = 0; k < blen && o < maxBlob - 4; k++) {
                outBlob[o++] = s[startIdx + k];
            }
        }
    }
    outBlob[o++] = 0x01;
    outBlob[o++] = 0x01;
    outBlob[o++] = 0x00;
    return o;
}

static void EncodeGroupingKey(const char *src, char *hexOut, int maxHexLen) {
    if (!src || !hexOut || maxHexLen < 8) return;
    unsigned char temp[512];
    const unsigned char *s = (const unsigned char *)src;
    int i = 0, o = 0;
    while (s[i] && o < (int)sizeof(temp) - 2) {
        unsigned int cp = NextUtf8Codepoint(s, &i);
        int u = FoldCodepointToSortChar(cp);
        if (u >= 'A' && u <= 'Z') {
            temp[o++] = (unsigned char)(0x2B + 2 * (u - 'A'));
        } else if (cp == ' ') {
            temp[o++] = 0x04;
        } else if (u >= '0' && u <= '9') {
            temp[o++] = 0x10;
            temp[o++] = (unsigned char)(0x02 + (u - '0'));
        } else if (cp == '&') {
            temp[o++] = 0x06;
        } else if (cp == '-') {
            temp[o++] = 0x05;
        }
    }
    if (o * 2 + 4 < maxHexLen) {
        int ho = 0;
        hexOut[ho++] = 'X';
        hexOut[ho++] = '\'';
        for (int k = 0; k < o; k++) {
            sprintf(hexOut + ho, "%02X", temp[k]);
            ho += 2;
        }
        hexOut[ho++] = '\'';
        hexOut[ho] = '\0';
    } else {
        strcpy(hexOut, "X''");
    }
}

typedef struct {
    long long pid;
    char *sortVal;
} PendingSortUpdate;

static void NormalizeTableSortColumn(sqlite3 *db, const char *selectSql, const char *updateSql, int isTitle) {
    if (!pSqlPrepare || !pSqlBindText) return;
    sqlite3_stmt *st = NULL;
    if (pSqlPrepare(db, selectSql, -1, &st, NULL) != 0 || !st) return;

    int cap = 256, count = 0;
    PendingSortUpdate *updates = (PendingSortUpdate *)malloc(sizeof(PendingSortUpdate) * cap);
    if (!updates) { pSqlFinalize(st); return; }

    while (pSqlStep(st) == 100) {
        long long pid = pSqlColInt64(st, 0);
        const char *raw = (const char *)pSqlColText(st, 1);
        const char *curSort = (const char *)pSqlColText(st, 2);
        if (!raw || !raw[0]) continue;

        char defSort[1024];
        ComputeDefaultSortTextForRole(raw, defSort, sizeof(defSort), isTitle);
        const char *ovr = FindCustomSortOverride(raw);

        int needsUpdate = 0;
        if (ovr && (!curSort || strcmp(curSort, ovr) != 0)) {
            needsUpdate = 1;
        } else if (!curSort || !curSort[0]) {
            needsUpdate = 1;
        } else if (g_sortRegime == SORT_REGIME_LITERAL) {
            if (strcmp(curSort, raw) != 0) {
                char artStripped[1024] = {0};
                if (_strnicmp(raw, "The ", 4) == 0 && raw[4]) {
                    snprintf(artStripped, sizeof(artStripped), "%s", raw + 4);
                } else if (_strnicmp(raw, "An ", 3) == 0 && raw[3]) {
                    snprintf(artStripped, sizeof(artStripped), "%s", raw + 3);
                } else if (_strnicmp(raw, "A ", 2) == 0 && raw[2]) {
                    snprintf(artStripped, sizeof(artStripped), "%s", raw + 2);
                }
                if (artStripped[0] && strcmp(curSort, artStripped) == 0) {
                    needsUpdate = 1;
                }
            }
        } else {
            if (strcmp(curSort, raw) == 0 && strcmp(defSort, raw) != 0) {
                needsUpdate = 1;
            } else if (isTitle && g_sortRegime == SORT_REGIME_STRIP_TRACK_NUMS && strcmp(defSort, curSort) != 0) {
                char artOnly[1024] = {0};
                if (_strnicmp(raw, "The ", 4) == 0 && raw[4]) {
                    snprintf(artOnly, sizeof(artOnly), "%s", raw + 4);
                } else if (_strnicmp(raw, "An ", 3) == 0 && raw[3]) {
                    snprintf(artOnly, sizeof(artOnly), "%s", raw + 3);
                } else if (_strnicmp(raw, "A ", 2) == 0 && raw[2]) {
                    snprintf(artOnly, sizeof(artOnly), "%s", raw + 2);
                } else {
                    snprintf(artOnly, sizeof(artOnly), "%s", raw);
                }
                if (strcmp(curSort, artOnly) == 0) needsUpdate = 1;
            }
        }
        if (needsUpdate) {
            if (count >= cap) {
                cap *= 2;
                PendingSortUpdate *grown = (PendingSortUpdate *)realloc(updates, sizeof(PendingSortUpdate) * cap);
                if (!grown) break;
                updates = grown;
            }
            updates[count].pid = pid;
            updates[count].sortVal = _strdup(defSort);
            if (updates[count].sortVal) count++;
        }
    }
    pSqlFinalize(st);

    if (count > 0) {
        sqlite3_stmt *up = NULL;
        if (pSqlPrepare(db, updateSql, -1, &up, NULL) == 0 && up) {
            for (int i = 0; i < count; i++) {
                pSqlBindText(up, 1, updates[i].sortVal, -1, SQLITE_TRANSIENT_CB);
                pSqlBindInt64(up, 2, updates[i].pid);
                pSqlStep(up);
                if (pSqlReset) pSqlReset(up);
            }
            pSqlFinalize(up);
        }
    }
    for (int i = 0; i < count; i++) free(updates[i].sortVal);
    free(updates);
}

static void CollectSortStringsFromQuery(sqlite3 *db, const char *sql, char ***arr, int *count, int *cap) {
    sqlite3_stmt *st = NULL;
    if (pSqlPrepare(db, sql, -1, &st, NULL) != 0 || !st) return;
    while (pSqlStep(st) == 100) {
        const char *txt = (const char *)pSqlColText(st, 0);
        if (!txt || !txt[0]) continue;
        if (*count >= *cap) {
            int newCap = (*cap == 0) ? 1024 : (*cap * 2);
            char **grown = (char **)realloc(*arr, sizeof(char *) * newCap);
            if (!grown) break;
            *arr = grown;
            *cap = newCap;
        }
        char *dup = _strdup(txt);
        if (dup) (*arr)[(*count)++] = dup;
    }
    pSqlFinalize(st);
}

// Rebuild Apple MediaLibrary sort_map and all entity *_order / *_order_section / item_search columns
static int RebuildSortMapAndOrders(sqlite3 *db) {
    if (!db || !pSqlPrepare || !pSqlExec || !pSqlBindText || !pSqlBindInt64 || !pSqlBindBlob) return 0;

    // 1. Ensure sort_* columns match the active sorting regime & custom overrides
    NormalizeTableSortColumn(db,
        "SELECT item_pid, title, sort_title FROM item_extra;",
        "UPDATE item_extra SET sort_title = ?1 WHERE item_pid = ?2;", 1);
    NormalizeTableSortColumn(db,
        "SELECT album_pid, album, sort_album FROM album;",
        "UPDATE album SET sort_album = ?1 WHERE album_pid = ?2;", 0);
    NormalizeTableSortColumn(db,
        "SELECT album_artist_pid, album_artist, sort_album_artist FROM album_artist;",
        "UPDATE album_artist SET sort_album_artist = ?1 WHERE album_artist_pid = ?2;", 0);
    NormalizeTableSortColumn(db,
        "SELECT item_artist_pid, item_artist, sort_item_artist FROM item_artist;",
        "UPDATE item_artist SET sort_item_artist = ?1 WHERE item_artist_pid = ?2;", 0);
    NormalizeTableSortColumn(db,
        "SELECT composer_pid, composer, sort_composer FROM composer;",
        "UPDATE composer SET sort_composer = ?1 WHERE composer_pid = ?2;", 0);

    // 2. Collect all raw and sort strings across all sortable entities
    char **rawList = NULL;
    int rawCount = 0, rawCap = 0;
    const char *queries[] = {
        "SELECT DISTINCT title FROM item_extra WHERE title IS NOT NULL AND title != '';",
        "SELECT DISTINCT sort_title FROM item_extra WHERE sort_title IS NOT NULL AND sort_title != '';",
        "SELECT DISTINCT album FROM album WHERE album IS NOT NULL AND album != '';",
        "SELECT DISTINCT sort_album FROM album WHERE sort_album IS NOT NULL AND sort_album != '';",
        "SELECT DISTINCT album_artist FROM album_artist WHERE album_artist IS NOT NULL AND album_artist != '';",
        "SELECT DISTINCT sort_album_artist FROM album_artist WHERE sort_album_artist IS NOT NULL AND sort_album_artist != '';",
        "SELECT DISTINCT item_artist FROM item_artist WHERE item_artist IS NOT NULL AND item_artist != '';",
        "SELECT DISTINCT sort_item_artist FROM item_artist WHERE sort_item_artist IS NOT NULL AND sort_item_artist != '';",
        "SELECT DISTINCT composer FROM composer WHERE composer IS NOT NULL AND composer != '';",
        "SELECT DISTINCT sort_composer FROM composer WHERE sort_composer IS NOT NULL AND sort_composer != '';",
        "SELECT DISTINCT genre FROM genre WHERE genre IS NOT NULL AND genre != '';"
    };
    for (int q = 0; q < (int)(sizeof(queries) / sizeof(queries[0])); q++) {
        CollectSortStringsFromQuery(db, queries[q], &rawList, &rawCount, &rawCap);
    }

    if (rawCount == 0) {
        free(rawList);
        return 1;
    }

    // 3. Deduplicate by exact string
    qsort(rawList, (size_t)rawCount, sizeof(char *), CompareRawStrings);
    int uniqCount = 0;
    for (int i = 0; i < rawCount; i++) {
        if (uniqCount == 0 || strcmp(rawList[i], rawList[uniqCount - 1]) != 0) {
            rawList[uniqCount++] = rawList[i];
        } else {
            free(rawList[i]);
        }
    }

    // 4. Build sort entries and sort in calibrated Apple Music order (A..Z then '#')
    SortMapEntry *entries = (SortMapEntry *)malloc(sizeof(SortMapEntry) * uniqCount);
    if (!entries) {
        for (int i = 0; i < uniqCount; i++) free(rawList[i]);
        free(rawList);
        return 0;
    }
    for (int i = 0; i < uniqCount; i++) {
        char normBuf[1024];
        BuildNormSortKeyStr(rawList[i], normBuf, sizeof(normBuf));
        entries[i].name = rawList[i];
        entries[i].normKey = _strdup(normBuf);
        entries[i].section = ComputeSectionFromText(rawList[i]);
    }
    free(rawList);

    qsort(entries, (size_t)uniqCount, sizeof(SortMapEntry), CompareSortEntries);

    // 5. Rewrite sort_map cleanly
    pSqlExec(db, "DELETE FROM sort_map;", NULL, NULL, NULL);
    pSqlExec(db, "INSERT INTO sort_map (name, name_order, name_section, sort_key) VALUES ('', 0, 27, X'');", NULL, NULL, NULL);

    sqlite3_stmt *insSm = NULL;
    if (pSqlPrepare(db, "INSERT OR REPLACE INTO sort_map (name, name_order, name_section, sort_key) VALUES (?1, ?2, ?3, ?4);", -1, &insSm, NULL) == 0 && insSm) {
        for (int i = 0; i < uniqCount; i++) {
            long long rankOrder = ((long long)(i + 1)) << 32;
            unsigned char blob[512];
            int blobLen = BuildAppleSortKeyBlob(entries[i].name, entries[i].section, blob, sizeof(blob));
            pSqlBindText(insSm, 1, entries[i].name, -1, SQLITE_TRANSIENT_CB);
            pSqlBindInt64(insSm, 2, rankOrder);
            pSqlBindInt64(insSm, 3, (long long)entries[i].section);
            pSqlBindBlob(insSm, 4, blob, blobLen, SQLITE_TRANSIENT_CB);
            pSqlStep(insSm);
            if (pSqlReset) pSqlReset(insSm);
        }
        pSqlFinalize(insSm);
    }

    for (int i = 0; i < uniqCount; i++) {
        free(entries[i].name);
        free(entries[i].normKey);
    }
    free(entries);

    // 6. Synchronize all entity order & section columns from sort_map
    pSqlExec(db,
        "UPDATE album_artist SET "
        "    name_order = COALESCE((SELECT name_order FROM sort_map WHERE name = album_artist.album_artist), 0), "
        "    sort_order = COALESCE((SELECT name_order FROM sort_map WHERE name = COALESCE(NULLIF(album_artist.sort_album_artist, ''), album_artist.album_artist)), 0), "
        "    sort_order_section = COALESCE((SELECT name_section FROM sort_map WHERE name = COALESCE(NULLIF(album_artist.sort_album_artist, ''), album_artist.album_artist)), 27);",
        NULL, NULL, NULL);

    pSqlExec(db,
        "UPDATE item SET "
        "    title_order = COALESCE((SELECT sm.name_order FROM item_extra e JOIN sort_map sm ON sm.name = COALESCE(NULLIF(e.sort_title, ''), e.title) WHERE e.item_pid = item.item_pid), 0), "
        "    title_order_section = COALESCE((SELECT sm.name_section FROM item_extra e JOIN sort_map sm ON sm.name = COALESCE(NULLIF(e.sort_title, ''), e.title) WHERE e.item_pid = item.item_pid), 27), "
        "    album_order = COALESCE((SELECT sm.name_order FROM album a JOIN sort_map sm ON sm.name = COALESCE(NULLIF(a.sort_album, ''), a.album) WHERE a.album_pid = item.album_pid), 0), "
        "    album_order_section = COALESCE((SELECT sm.name_section FROM album a JOIN sort_map sm ON sm.name = COALESCE(NULLIF(a.sort_album, ''), a.album) WHERE a.album_pid = item.album_pid), 27), "
        "    album_artist_order = COALESCE((SELECT sm.name_order FROM album_artist aa JOIN sort_map sm ON sm.name = COALESCE(NULLIF(aa.sort_album_artist, ''), aa.album_artist) WHERE aa.album_artist_pid = item.album_artist_pid), 0), "
        "    album_artist_order_section = COALESCE((SELECT sm.name_section FROM album_artist aa JOIN sort_map sm ON sm.name = COALESCE(NULLIF(aa.sort_album_artist, ''), aa.album_artist) WHERE aa.album_artist_pid = item.album_artist_pid), 27), "
        "    item_artist_order = COALESCE((SELECT sm.name_order FROM item_artist ia JOIN sort_map sm ON sm.name = COALESCE(NULLIF(ia.sort_item_artist, ''), ia.item_artist) WHERE ia.item_artist_pid = item.item_artist_pid), 0), "
        "    item_artist_order_section = COALESCE((SELECT sm.name_section FROM item_artist ia JOIN sort_map sm ON sm.name = COALESCE(NULLIF(ia.sort_item_artist, ''), ia.item_artist) WHERE ia.item_artist_pid = item.item_artist_pid), 27), "
        "    composer_order = COALESCE((SELECT sm.name_order FROM composer c JOIN sort_map sm ON sm.name = COALESCE(NULLIF(c.sort_composer, ''), c.composer) WHERE c.composer_pid = item.composer_pid), 0), "
        "    composer_order_section = COALESCE((SELECT sm.name_section FROM composer c JOIN sort_map sm ON sm.name = COALESCE(NULLIF(c.sort_composer, ''), c.composer) WHERE c.composer_pid = item.composer_pid), 27), "
        "    genre_order = COALESCE((SELECT sm.name_order FROM genre g JOIN sort_map sm ON sm.name = g.genre WHERE g.genre_id = item.genre_id), 0), "
        "    genre_order_section = COALESCE((SELECT sm.name_section FROM genre g JOIN sort_map sm ON sm.name = g.genre WHERE g.genre_id = item.genre_id), 27);",
        NULL, NULL, NULL);

    pSqlExec(db,
        "UPDATE item_search SET "
        "    search_title = COALESCE((SELECT title_order FROM item WHERE item.item_pid = item_search.item_pid), 0), "
        "    search_album = COALESCE((SELECT album_order FROM item WHERE item.item_pid = item_search.item_pid), 0), "
        "    search_artist = COALESCE((SELECT item_artist_order FROM item WHERE item.item_pid = item_search.item_pid), 0), "
        "    search_composer = COALESCE((SELECT composer_order FROM item WHERE item.item_pid = item_search.item_pid), 0), "
        "    search_album_artist = COALESCE((SELECT album_artist_order FROM item WHERE item.item_pid = item_search.item_pid), 0);",
        NULL, NULL, NULL);

    return uniqCount;
}

// Compact Self-Contained SHA-1 for Artwork Caching
static void sha1_transform(unsigned int state[5], const unsigned char buffer[64]) {
    unsigned int a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];
    unsigned int w[80];
    for (int i = 0; i < 16; i++) {
        w[i] = ((unsigned int)buffer[i*4] << 24) | ((unsigned int)buffer[i*4+1] << 16) |
               ((unsigned int)buffer[i*4+2] << 8) | ((unsigned int)buffer[i*4+3]);
    }
    for (int i = 16; i < 80; i++) {
        unsigned int val = w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16];
        w[i] = (val << 1) | (val >> 31);
    }
    for (int i = 0; i < 80; i++) {
        unsigned int f, k;
        if (i < 20) { f = (b & c) | ((~b) & d); k = 0x5A827999; }
        else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
        else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
        else { f = b ^ c ^ d; k = 0xCA62C1D6; }
        unsigned int temp = ((a << 5) | (a >> 27)) + f + e + k + w[i];
        e = d; d = c; c = (b << 30) | (b >> 2); b = a; a = temp;
    }
    state[0] += a; state[1] += b; state[2] += c; state[3] += d; state[4] += e;
}

static void calc_sha1(const unsigned char *data, size_t len, char hexOut[41]) {
    unsigned int state[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
    unsigned long long bitLen = (unsigned long long)len * 8;
    size_t i = 0;
    while (i + 64 <= len) {
        sha1_transform(state, data + i);
        i += 64;
    }
    unsigned char pad[128] = {0};
    size_t rem = len - i;
    memcpy(pad, data + i, rem);
    pad[rem] = 0x80;
    size_t padLen = (rem < 56) ? 64 : 128;
    for (int k = 0; k < 8; k++) pad[padLen - 8 + k] = (unsigned char)((bitLen >> ((7 - k) * 8)) & 0xFF);
    for (size_t k = 0; k < padLen; k += 64) sha1_transform(state, pad + k);
    snprintf(hexOut, 41, "%08x%08x%08x%08x%08x", state[0], state[1], state[2], state[3], state[4]);
}

// Flat C GDI+ definitions for pre-rendered artwork caches
typedef void GpImage;
typedef void GpBitmap;
typedef void GpGraphics;

typedef struct {
    UINT32 GdiplusVersion;
    void *DebugEventCallback;
    BOOL SuppressBackgroundThread;
    BOOL SuppressExternalCodecs;
} GdiplusStartupInput;

typedef int (WINAPI *GdiplusStartup_t)(ULONG_PTR *, const GdiplusStartupInput *, void *);
typedef void (WINAPI *GdiplusShutdown_t)(ULONG_PTR);
typedef int (WINAPI *GdipCreateBitmapFromStream_t)(IStream *, GpBitmap **);
typedef int (WINAPI *GdipCreateBitmapFromScan0_t)(INT, INT, INT, INT, BYTE *, GpBitmap **);
typedef int (WINAPI *GdipGetImageGraphicsContext_t)(GpImage *, GpGraphics **);
typedef int (WINAPI *GdipSetInterpolationMode_t)(GpGraphics *, INT);
typedef int (WINAPI *GdipDrawImageRectRectI_t)(GpGraphics *, GpImage *, INT, INT, INT, INT, INT, INT, INT, INT, INT, void *, void *, void *);
typedef int (WINAPI *GdipSaveImageToStream_t)(GpImage *, IStream *, const CLSID *, const void *);
typedef int (WINAPI *GdipDisposeImage_t)(GpImage *);
typedef int (WINAPI *GdipDeleteGraphics_t)(GpGraphics *);
typedef int (WINAPI *GdipGetImageWidth_t)(GpImage *, UINT *);
typedef int (WINAPI *GdipGetImageHeight_t)(GpImage *, UINT *);
typedef int (WINAPI *GdipCreateFromHDC_t)(HDC, GpGraphics **);
typedef int (WINAPI *GdipDrawImageRectI_t)(GpGraphics *, GpImage *, INT, INT, INT, INT);
typedef int (WINAPI *GdipCreateBitmapFromFile_t)(const WCHAR *, GpBitmap **);

static HMODULE g_hGdi = NULL;
static ULONG_PTR g_gdiToken = 0;
static GdiplusShutdown_t pGdiShutdown = NULL;
static GdipCreateBitmapFromStream_t pCreateBmpFromStream = NULL;
static GdipCreateBitmapFromScan0_t pCreateBmp = NULL;
static GdipGetImageGraphicsContext_t pGetCtx = NULL;
static GdipSetInterpolationMode_t pSetInterp = NULL;
static GdipDrawImageRectRectI_t pDraw = NULL;
static GdipSaveImageToStream_t pSaveToStream = NULL;
static GdipDisposeImage_t pDispose = NULL;
static GdipDeleteGraphics_t pDelCtx = NULL;
static GdipGetImageWidth_t pGetWidth = NULL;
static GdipGetImageHeight_t pGetHeight = NULL;
static GdipCreateFromHDC_t pGetCtxHdc = NULL;
static GdipDrawImageRectI_t pDrawRectI = NULL;
static GdipCreateBitmapFromFile_t pCreateBmpFromFile = NULL;

static HWND g_hArtPreview = NULL;
static GpBitmap *g_pPreviewBitmap = NULL;
static wchar_t g_previewTitle[256] = {0};
static wchar_t g_previewArtist[256] = {0};
static wchar_t g_previewAlbum[256] = {0};
static wchar_t g_currentPreviewKey[MAX_PATH] = {0};

static const CLSID clsidJPEG = {0x557cf401, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};

// Genuine Apple ImageIO Exif APP1 header template (ColorSpace=1 sRGB, PixelXDimension, PixelYDimension)
static const unsigned char s_appleExifPrefix[182] = {
    0xff, 0xe1, 0x0f, 0xfe, 0x45, 0x78, 0x69, 0x66, 0x00, 0x00, 0x4d, 0x4d, 0x00, 0x2a, 0x00, 0x00,
    0x00, 0x08, 0x00, 0x05, 0x01, 0x1a, 0x00, 0x05, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x4a,
    0x01, 0x1b, 0x00, 0x05, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x52, 0x01, 0x28, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x01, 0x00, 0x02, 0x00, 0x00, 0x02, 0x13, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01,
    0x00, 0x01, 0x00, 0x00, 0x87, 0x69, 0x00, 0x04, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x5a,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x48, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x48,
    0x00, 0x00, 0x00, 0x01, 0x00, 0x07, 0x90, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x04, 0x30, 0x32,
    0x32, 0x31, 0x91, 0x01, 0x00, 0x07, 0x00, 0x00, 0x00, 0x04, 0x01, 0x02, 0x03, 0x00, 0xa0, 0x00,
    0x00, 0x07, 0x00, 0x00, 0x00, 0x04, 0x30, 0x31, 0x30, 0x30, 0xa0, 0x01, 0x00, 0x03, 0x00, 0x00,
    0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0xa0, 0x02, 0x00, 0x04, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00,
    0x02, 0x2c, 0xa0, 0x03, 0x00, 0x04, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x02, 0x2c, 0xa4, 0x06,
    0x00, 0x03, 0x00, 0x00, 0x00, 0x01,
};

// 100% In-Memory Apple Music thumbnail generation & direct AFC upload
static void GenerateAndUploadThumbnails(AppleSession *pSess, const unsigned char *origJpgBytes, size_t origJpgLen, const char *sha1TokHex) {
    if (!pSess || !pCreateBmpFromStream || !pCreateBmp || !pSaveToStream || !pGetWidth || !pGetHeight || !origJpgBytes || origJpgLen < 4) return;

    HGLOBAL hMemIn = GlobalAlloc(GMEM_MOVEABLE, origJpgLen);
    if (!hMemIn) return;
    void *pMemIn = GlobalLock(hMemIn);
    if (!pMemIn) { GlobalFree(hMemIn); return; }
    memcpy(pMemIn, origJpgBytes, origJpgLen);
    GlobalUnlock(hMemIn);

    IStream *pInStream = NULL;
    if (CreateStreamOnHGlobal(hMemIn, TRUE, &pInStream) != S_OK || !pInStream) {
        GlobalFree(hMemIn);
        return;
    }

    GpBitmap *srcBmp = NULL;
    if (pCreateBmpFromStream(pInStream, &srcBmp) == 0 && srcBmp) {
        UINT origW = 0, origH = 0;
        pGetWidth((GpImage*)srcBmp, &origW);
        pGetHeight((GpImage*)srcBmp, &origH);

        static const int thumbSizes[] = {144, 150, 180, 390, 480, 531, 556};
        static int s_cacheDirsCreated = 0;
        if (!s_cacheDirsCreated) {
            for (int k = 0; k < sizeof(thumbSizes)/sizeof(thumbSizes[0]); k++) {
                char d[128];
                snprintf(d, sizeof(d), "/iTunes_Control/iTunes/Artwork/Caches/%dx%d", thumbSizes[k], thumbSizes[k]);
                Apple_AfcMakeDir(pSess, d);
            }
            s_cacheDirsCreated = 1;
        }

        for (int i = 0; i < sizeof(thumbSizes)/sizeof(thumbSizes[0]); i++) {
            int s = thumbSizes[i];
            GpBitmap *thumbBmp = NULL;
            if (pCreateBmp(s, s, 0, 0x26200A, NULL, &thumbBmp) == 0 && thumbBmp) {
                GpGraphics *g = NULL;
                pGetCtx((GpImage*)thumbBmp, &g);
                if (g) {
                    pSetInterp(g, 7);
                    pDraw(g, (GpImage*)srcBmp, 0, 0, s, s, 0, 0, (INT)origW, (INT)origH, 2, NULL, NULL, NULL);
                    pDelCtx(g);
                }

                IStream *pOutStream = NULL;
                if (CreateStreamOnHGlobal(NULL, TRUE, &pOutStream) == S_OK && pOutStream) {
                    if (pSaveToStream((GpImage*)thumbBmp, pOutStream, &clsidJPEG, NULL) == 0) {
                        HGLOBAL hMemOut = NULL;
                        if (GetHGlobalFromStream(pOutStream, &hMemOut) == S_OK && hMemOut) {
                            STATSTG stg;
                            if (IStream_Stat(pOutStream, &stg, STATFLAG_NONAME) == S_OK) {
                                size_t inSize = (size_t)stg.cbSize.QuadPart;
                                unsigned char *rawJpg = (unsigned char*)GlobalLock(hMemOut);
                                if (rawJpg && inSize > 4) {
                                    unsigned char app1[4096];
                                    memset(app1, 0, sizeof(app1));
                                    memcpy(app1, s_appleExifPrefix, sizeof(s_appleExifPrefix));
                                    app1[160] = 0; app1[161] = 0; app1[162] = (unsigned char)((s >> 8) & 0xFF); app1[163] = (unsigned char)(s & 0xFF);
                                    app1[172] = 0; app1[173] = 0; app1[174] = (unsigned char)((s >> 8) & 0xFF); app1[175] = (unsigned char)(s & 0xFF);

                                    size_t offset = 2;
                                    if (rawJpg[2] == 0xFF && rawJpg[3] == 0xE0) {
                                        size_t app0Len = ((size_t)rawJpg[4] << 8) | rawJpg[5];
                                        offset = 4 + app0Len;
                                    }

                                    size_t totalLen = 2 + 4096 + (inSize > offset ? (inSize - offset) : 0);
                                    unsigned char *fullThumb = (unsigned char*)malloc(totalLen);
                                    if (fullThumb) {
                                        fullThumb[0] = 0xFF; fullThumb[1] = 0xD8;
                                        memcpy(fullThumb + 2, app1, 4096);
                                        if (inSize > offset) {
                                            memcpy(fullThumb + 4098, rawJpg + offset, inSize - offset);
                                        }

                                        char dirSub[128], remThumb[256];
                                        snprintf(dirSub, sizeof(dirSub), "/iTunes_Control/iTunes/Artwork/Caches/%dx%d/%.2s", s, s, sha1TokHex);
                                        snprintf(remThumb, sizeof(remThumb), "%s/%s", dirSub, sha1TokHex + 2);

                                        Apple_AfcMakeDir(pSess, dirSub);

                                        unsigned long long hRemote = 0;
                                        if (Apple_AfcOpenFile(pSess, remThumb, AFC_MODE_RW, &hRemote) == 0 && hRemote) {
                                            Apple_AfcWriteFile(pSess, hRemote, fullThumb, (unsigned long long)totalLen);
                                            Apple_AfcCloseFile(pSess, hRemote);
                                        }
                                        free(fullThumb);
                                    }
                                    GlobalUnlock(hMemOut);
                                }
                            }
                        }
                    }
                    IStream_Release(pOutStream);
                }
                pDispose((GpImage*)thumbBmp);
            }
        }
        pDispose((GpImage*)srcBmp);
    }
    IStream_Release(pInStream);
}

static GpBitmap* LoadBitmapForTrack(const wchar_t *filePath) {
    if (!pCreateBmpFromStream) return NULL;

    // 1. Check for folder image in same directory
    wchar_t dirPath[MAX_PATH];
    wcsncpy(dirPath, filePath, MAX_PATH - 1);
    dirPath[MAX_PATH - 1] = L'\0';
    wchar_t *lastSlash = wcsrchr(dirPath, L'\\');
    if (lastSlash) {
        *lastSlash = L'\0';
        const wchar_t *artNames[] = { L"cover.jpg", L"folder.jpg", L"front.jpg", L"album.jpg", L"cover.png", L"folder.png" };
        for (int i = 0; i < 6; ++i) {
            wchar_t imgPath[MAX_PATH];
            swprintf(imgPath, MAX_PATH, L"%ls\\%ls", dirPath, artNames[i]);
            DWORD attr = GetFileAttributesW(imgPath);
            if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
                GpBitmap *bmp = NULL;
                if (pCreateBmpFromFile && pCreateBmpFromFile(imgPath, &bmp) == 0 && bmp) {
                    return bmp;
                }
            }
        }
    }

    // 2. Scan audio file for embedded APIC (ID3v2)
    HANDLE hFile = CreateFileW(filePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return NULL;

    DWORD dwSize = GetFileSize(hFile, NULL);
    if (dwSize < 1024) { CloseHandle(hFile); return NULL; }

    DWORD toRead = dwSize > 4 * 1024 * 1024 ? 4 * 1024 * 1024 : dwSize;
    unsigned char *buf = (unsigned char*)malloc(toRead);
    if (!buf) { CloseHandle(hFile); return NULL; }

    DWORD dwRead = 0;
    GpBitmap *resBmp = NULL;
    if (ReadFile(hFile, buf, toRead, &dwRead, NULL) && dwRead > 64) {
        for (DWORD i = 0; i + 30 < dwRead; ++i) {
            if (memcmp(buf + i, "APIC", 4) == 0) {
                DWORD fSync = ((DWORD)buf[i+4] << 21) | ((DWORD)buf[i+5] << 14) | ((DWORD)buf[i+6] << 7) | (DWORD)buf[i+7];
                DWORD fBe = ((DWORD)buf[i+4] << 24) | ((DWORD)buf[i+5] << 16) | ((DWORD)buf[i+6] << 8) | (DWORD)buf[i+7];
                DWORD frameSz = (fSync > 0 && i + 10 + fSync <= dwRead) ? fSync : fBe;
                if (i + 10 + frameSz > dwRead) frameSz = dwRead - (i + 10);

                DWORD soi = 0, eoi = 0;
                int isPng = 0;
                for (DWORD s = i + 10; s + 8 < i + 10 + frameSz; ++s) {
                    if (buf[s] == 0xFF && buf[s+1] == 0xD8) {
                        soi = s;
                        break;
                    }
                    if (buf[s] == 0x89 && buf[s+1] == 0x50 && buf[s+2] == 0x4E && buf[s+3] == 0x47) {
                        soi = s;
                        isPng = 1;
                        break;
                    }
                }
                if (soi > 0) {
                    if (isPng) {
                        for (DWORD e = i + 10 + frameSz - 8; e >= soi + 8; --e) {
                            if (memcmp(buf + e, "IEND", 4) == 0) {
                                eoi = e + 8;
                                break;
                            }
                        }
                    } else {
                        for (DWORD e = i + 10 + frameSz - 2; e >= soi + 2; --e) {
                            if (buf[e] == 0xFF && buf[e+1] == 0xD9) {
                                eoi = e + 2;
                                break;
                            }
                        }
                    }
                    if (eoi > soi) {
                        DWORD len = eoi - soi;
                        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, len);
                        if (hMem) {
                            void *pMem = GlobalLock(hMem);
                            if (pMem) {
                                memcpy(pMem, buf + soi, len);
                                GlobalUnlock(hMem);
                                IStream *pStream = NULL;
                                if (CreateStreamOnHGlobal(hMem, TRUE, &pStream) == S_OK && pStream) {
                                    pCreateBmpFromStream(pStream, &resBmp);
                                    IStream_Release(pStream);
                                }
                            } else {
                                GlobalFree(hMem);
                            }
                        }
                    }
                }
                break;
            }
        }
    }
    free(buf);
    CloseHandle(hFile);
    return resBmp;
}

static int FetchDeviceArtworkToCache(const char *token, wchar_t *outCachePath, int maxLen) {
    if (!token || !token[0]) return 0;

    char cacheDir[MAX_PATH];
    GetArtworkCacheDir(cacheDir, sizeof(cacheDir));

    char localJpg[MAX_PATH];
    snprintf(localJpg, sizeof(localJpg), "%s\\%s.jpg", cacheDir, token);

    MultiByteToWideChar(CP_UTF8, 0, localJpg, -1, outCachePath, maxLen);
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (GetFileAttributesExW(outCachePath, GetFileExInfoStandard, &fad) && !(fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        if (fad.nFileSizeLow > 0 || fad.nFileSizeHigh > 0) return 1;
        DeleteFileW(outCachePath);
    }

    if (!g_deviceConnected || g_currentDeviceId == 0) {
        return 0;
    }

    char sha1Hex[41] = {0};
    calc_sha1((const unsigned char*)token, strlen(token), sha1Hex);

    char remotePath[256];
    snprintf(remotePath, sizeof(remotePath), "/iTunes_Control/iTunes/Artwork/Originals/%.2s/%s", sha1Hex, sha1Hex + 2);

    AppleSession sess;
    if (!Apple_StartSession(&sess, g_currentDeviceId, g_currentDeviceUdid)) return 0;

    int success = 0;
    unsigned long long hRemote = 0;
    if (Apple_AfcOpenFile(&sess, remotePath, AFC_MODE_RDONLY, &hRemote) == 0 && hRemote) {
        FILE *fOut = fopen(localJpg, "wb");
        if (fOut) {
            char buf[65536];
            unsigned long long bytesRead = 0;
            unsigned long long totalRead = 0;
            while (Apple_AfcReadFile(&sess, hRemote, buf, sizeof(buf), &bytesRead) == 0 && bytesRead > 0) {
                fwrite(buf, 1, (size_t)bytesRead, fOut);
                totalRead += bytesRead;
                bytesRead = 0;
            }
            fclose(fOut);
            if (totalRead > 0) {
                success = 1;
            } else {
                DeleteFileA(localJpg);
            }
        }
        Apple_AfcCloseFile(&sess, hRemote);
    }
    Apple_StopSession(&sess);

    return success;
}

static LRESULT CALLBACK ArtPreviewWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        RECT rc;
        GetClientRect(hWnd, &rc);
        if (rc.right <= rc.left || rc.bottom <= rc.top) {
            EndPaint(hWnd, &ps);
            return 0;
        }

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
        HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

        // Sidebar background
        HBRUSH bgBrush = CreateSolidBrush(COLOR_SIDEBAR_BG);
        FillRect(memDC, &rc, bgBrush);
        DeleteObject(bgBrush);

        // Modern White Card Container with rounded corners
        RECT rcCard = { 2, 2, rc.right - 2, rc.bottom - 2 };

        // Ambient soft card shadow
        RECT rcShadow = { rcCard.left - 1, rcCard.top, rcCard.right + 1, rcCard.bottom + 2 };
        HPEN shPen = CreatePen(PS_SOLID, 1, RGB(232, 236, 244));
        HBRUSH shBrush = CreateSolidBrush(RGB(232, 236, 244));
        HGDIOBJ oldShP = SelectObject(memDC, shPen);
        HGDIOBJ oldShB = SelectObject(memDC, shBrush);
        RoundRect(memDC, rcShadow.left, rcShadow.top, rcShadow.right, rcShadow.bottom, 14, 14);
        SelectObject(memDC, oldShB);
        SelectObject(memDC, oldShP);
        DeleteObject(shBrush);
        DeleteObject(shPen);

        // Modern White Card Container with rounded corners
        HPEN cardBorderPen = CreatePen(PS_SOLID, 1, RGB(216, 220, 230));
        HGDIOBJ oldPen = SelectObject(memDC, cardBorderPen);
        HBRUSH cardBrush = CreateSolidBrush(RGB(255, 255, 255));
        HGDIOBJ oldBrush = SelectObject(memDC, cardBrush);
        RoundRect(memDC, rcCard.left, rcCard.top, rcCard.right, rcCard.bottom, 12, 12);
        SelectObject(memDC, oldBrush);
        DeleteObject(cardBrush);
        SelectObject(memDC, oldPen);
        DeleteObject(cardBorderPen);

        // Artwork Display Area
        int cardW = rcCard.right - rcCard.left;
        int cardH = rcCard.bottom - rcCard.top;
        int imgSize = cardW - 12;
        if (imgSize > cardH - 52) imgSize = cardH - 52;
        if (imgSize < 40) imgSize = 40;

        int imgX = rcCard.left + (cardW - imgSize) / 2;
        int imgY = rcCard.top + 6;
        RECT rcImg = { imgX, imgY, imgX + imgSize, imgY + imgSize };

        if (g_pPreviewBitmap && pGetCtxHdc && pDrawRectI && pDelCtx && pSetInterp) {
            GpGraphics *graphics = NULL;
            if (pGetCtxHdc(memDC, &graphics) == 0 && graphics) {
                pSetInterp(graphics, 7); // HighQualityBicubic
                UINT origW = 0, origH = 0;
                if (pGetWidth) pGetWidth((GpImage*)g_pPreviewBitmap, &origW);
                if (pGetHeight) pGetHeight((GpImage*)g_pPreviewBitmap, &origH);

                int drawW = imgSize;
                int drawH = imgSize;
                int drawX = rcImg.left;
                int drawY = rcImg.top;
                if (origW > 0 && origH > 0) {
                    if ((long long)origW * drawH > (long long)origH * drawW) {
                        int scaledH = (int)(((long long)origH * drawW) / origW);
                        drawY += (drawH - scaledH) / 2;
                        drawH = scaledH;
                    } else {
                        int scaledW = (int)(((long long)origW * drawH) / origH);
                        drawX += (drawW - scaledW) / 2;
                        drawW = scaledW;
                    }
                }
                pDrawRectI(graphics, (GpImage*)g_pPreviewBitmap, drawX, drawY, drawW, drawH);
                pDelCtx(graphics);
            }

            // Subtle border around artwork
            HPEN artBorder = CreatePen(PS_SOLID, 1, RGB(220, 224, 230));
            HGDIOBJ pOld = SelectObject(memDC, artBorder);
            HGDIOBJ bOld = SelectObject(memDC, GetStockObject(NULL_BRUSH));
            Rectangle(memDC, rcImg.left, rcImg.top, rcImg.right, rcImg.bottom);

            // Specular sheen highlight along top edge of artwork
            HPEN sheenPen = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
            SelectObject(memDC, sheenPen);
            MoveToEx(memDC, rcImg.left + 2, rcImg.top + 1, NULL);
            LineTo(memDC, rcImg.right - 2, rcImg.top + 1);
            SelectObject(memDC, bOld);
            SelectObject(memDC, pOld);
            DeleteObject(artBorder);
            DeleteObject(sheenPen);
        } else {
            // Vinyl Record Placeholder
            int cx = (rcImg.left + rcImg.right) / 2;
            int cy = (rcImg.top + rcImg.bottom) / 2 - 10;
            int r = (imgSize / 2) - 18;
            if (r > 14) {
                // Vinyl outer body
                HPEN dPen = CreatePen(PS_SOLID, 1, RGB(28, 32, 40));
                HGDIOBJ pP = SelectObject(memDC, dPen);
                HBRUSH dBrush = CreateSolidBrush(RGB(34, 38, 48));
                HGDIOBJ pB = SelectObject(memDC, dBrush);
                Ellipse(memDC, cx - r, cy - r, cx + r, cy + r);

                // Vinyl sound grooves
                HPEN gPen = CreatePen(PS_SOLID, 1, RGB(52, 58, 70));
                SelectObject(memDC, gPen);
                SelectObject(memDC, GetStockObject(NULL_BRUSH));
                int rG1 = r * 5 / 6;
                Ellipse(memDC, cx - rG1, cy - rG1, cx + rG1, cy + rG1);
                int rG2 = r * 4 / 6;
                Ellipse(memDC, cx - rG2, cy - rG2, cx + rG2, cy + rG2);
                int rG3 = r * 3 / 6;
                Ellipse(memDC, cx - rG3, cy - rG3, cx + rG3, cy + rG3);

                // Center vinyl label (Apple Music Accent)
                int rLabel = r / 3;
                HPEN labelPen = CreatePen(PS_SOLID, 1, RGB(220, 30, 68));
                SelectObject(memDC, labelPen);
                HBRUSH labelBrush = CreateSolidBrush(RGB(255, 45, 85));
                SelectObject(memDC, labelBrush);
                Ellipse(memDC, cx - rLabel, cy - rLabel, cx + rLabel, cy + rLabel);

                // Center spindle hole
                int rHole = 3;
                HBRUSH holeBrush = CreateSolidBrush(RGB(255, 255, 255));
                SelectObject(memDC, holeBrush);
                HPEN holePen = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
                SelectObject(memDC, holePen);
                Ellipse(memDC, cx - rHole, cy - rHole, cx + rHole, cy + rHole);

                SelectObject(memDC, pB);
                SelectObject(memDC, pP);
                DeleteObject(holePen);
                DeleteObject(holeBrush);
                DeleteObject(labelBrush);
                DeleteObject(labelPen);
                DeleteObject(gPen);
                DeleteObject(dBrush);
                DeleteObject(dPen);
            }

            HFONT hPhFont = CreateFontW(11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            HGDIOBJ oldF = SelectObject(memDC, hPhFont);
            SetBkMode(memDC, TRANSPARENT);
            SetTextColor(memDC, RGB(145, 152, 164));
            RECT rcNoArt = { rcImg.left + 4, cy + r + 2, rcImg.right - 4, rcImg.bottom - 2 };
            const wchar_t *phText = g_previewTitle[0] ? L"No Artwork Available" : L"Select a Track";
            DrawTextW(memDC, phText, -1, &rcNoArt, DT_CENTER | DT_SINGLELINE | DT_NOPREFIX);
            SelectObject(memDC, oldF);
            DeleteObject(hPhFont);
        }

        // Hairline divider
        HPEN divPen = CreatePen(PS_SOLID, 1, RGB(236, 240, 246));
        HGDIOBJ pDivOld = SelectObject(memDC, divPen);
        MoveToEx(memDC, rcCard.left + 10, rcImg.bottom + 6, NULL);
        LineTo(memDC, rcCard.right - 10, rcImg.bottom + 6);
        SelectObject(memDC, pDivOld);
        DeleteObject(divPen);

        // Track Title & Artist typography
        SetBkMode(memDC, TRANSPARENT);
        HFONT hTitleF = CreateFontW(12, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        HGDIOBJ oldF = SelectObject(memDC, hTitleF);
        SetTextColor(memDC, RGB(24, 28, 38));
        RECT rcT = { rcCard.left + 4, rcImg.bottom + 9, rcCard.right - 4, rcImg.bottom + 25 };
        const wchar_t *dispTitle = g_previewTitle[0] ? g_previewTitle : L"—";
        DrawTextW(memDC, dispTitle, -1, &rcT, DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        HFONT hArtF = CreateFontW(11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        SelectObject(memDC, hArtF);
        SetTextColor(memDC, COLOR_TEXT_MUTED);
        RECT rcA = { rcCard.left + 4, rcImg.bottom + 26, rcCard.right - 4, rcImg.bottom + 42 };
        const wchar_t *dispArtist = g_previewArtist[0] ? g_previewArtist : L"";
        DrawTextW(memDC, dispArtist, -1, &rcA, DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        SelectObject(memDC, oldF);
        DeleteObject(hTitleF);
        DeleteObject(hArtF);

        BitBlt(hdc, 0, 0, rc.right, rc.bottom, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDC);

        EndPaint(hWnd, &ps);
        return 0;
    }
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

void UpdateSelectedArtworkPreview() {
    if (!g_hArtPreview) return;

    int sel = ListView_GetNextItem(g_hListView, -1, LVNI_SELECTED);
    if (sel < 0) {
        g_previewTitle[0] = L'\0';
        g_previewArtist[0] = L'\0';
        g_previewAlbum[0] = L'\0';
        g_currentPreviewKey[0] = L'\0';
        if (g_pPreviewBitmap && pDispose) {
            pDispose((GpImage*)g_pPreviewBitmap);
            g_pPreviewBitmap = NULL;
        }
        InvalidateRect(g_hArtPreview, NULL, FALSE);
        return;
    }

    if (g_activeView == VIEW_TRANSFER_QUEUE) {
        if (sel >= g_queueCount) return;
        QueueTrack *t = &g_queue[sel];

        if (wcscmp(g_currentPreviewKey, t->filePath) == 0 && g_pPreviewBitmap) {
            return;
        }
        wcsncpy(g_currentPreviewKey, t->filePath, MAX_PATH - 1);
        wcsncpy(g_previewTitle, t->title, 255);
        wcsncpy(g_previewArtist, t->artist, 255);
        wcsncpy(g_previewAlbum, t->album, 255);

        if (g_pPreviewBitmap && pDispose) {
            pDispose((GpImage*)g_pPreviewBitmap);
            g_pPreviewBitmap = NULL;
        }
        g_pPreviewBitmap = LoadBitmapForTrack(t->filePath);
        InvalidateRect(g_hArtPreview, NULL, FALSE);
    } else {
        int idx = (int)LvGetParam(g_hListView, sel);
        if (idx < 0 || idx >= g_deviceTrackCount) return;
        DeviceTrack *dt = &g_deviceTracks[idx];

        wchar_t wTitle[256] = {0}, wArtist[256] = {0}, wAlbum[256] = {0};
        MultiByteToWideChar(CP_UTF8, 0, dt->title, -1, wTitle, 255);
        MultiByteToWideChar(CP_UTF8, 0, dt->artist, -1, wArtist, 255);
        MultiByteToWideChar(CP_UTF8, 0, dt->album, -1, wAlbum, 255);

        wchar_t tokenKey[MAX_PATH];
        swprintf(tokenKey, MAX_PATH, L"DEV_%lld_%hs", dt->item_pid, dt->artworkToken);

        if (wcscmp(g_currentPreviewKey, tokenKey) == 0 && g_pPreviewBitmap) {
            return;
        }
        wcsncpy(g_currentPreviewKey, tokenKey, MAX_PATH - 1);
        wcsncpy(g_previewTitle, wTitle, 255);
        wcsncpy(g_previewArtist, wArtist, 255);
        wcsncpy(g_previewAlbum, wAlbum, 255);

        if (g_pPreviewBitmap && pDispose) {
            pDispose((GpImage*)g_pPreviewBitmap);
            g_pPreviewBitmap = NULL;
        }

        if (dt->artworkToken[0]) {
            wchar_t localArtPath[MAX_PATH] = {0};
            if (FetchDeviceArtworkToCache(dt->artworkToken, localArtPath, MAX_PATH)) {
                if (pCreateBmpFromFile) {
                    pCreateBmpFromFile(localArtPath, &g_pPreviewBitmap);
                }
            }
        }
        InvalidateRect(g_hArtPreview, NULL, FALSE);
    }
}

static void EscapeSqlQuotes(const char *in, char *out, int maxLen) {
    if (!in || !out || maxLen <= 0) return;
    int o = 0;
    for (int k = 0; in[k] && o < maxLen - 2; ++k) {
        if (in[k] == '\'') out[o++] = '\'';
        out[o++] = in[k];
    }
    out[o] = '\0';
}

#define SYNC_TX_NONE        0
#define SYNC_TX_QUEUED      1
#define SYNC_TX_TRANSCODING 2
#define SYNC_TX_READY       3
#define SYNC_TX_FALLBACK    4
#define SYNC_TX_CONSUMED    5

typedef struct {
    volatile LONG state;
    wchar_t tempM4aPath[MAX_PATH];
    long txSize;
    int txKbps;
} SyncTxSlot;

typedef struct {
    SyncTxSlot *slots;
    int count;
    int currentUploadIdx;
    int abortFlag;
    int activeWorkers;
    wchar_t tempDirW[MAX_PATH];
    DWORD procId;
    CRITICAL_SECTION cs;
} SyncTxPool;

static DWORD WINAPI SyncTxWorkerThread(LPVOID param) {
    SyncTxPool *pool = (SyncTxPool *)param;
    if (!pool) return 0;

    HRESULT hrCo = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    int didCoInit = SUCCEEDED(hrCo);
    HRESULT hrMf = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
    int didMf = SUCCEEDED(hrMf);

    while (didMf) {
        int claimIdx = -1;
        int waitBackpressure = 0;

        EnterCriticalSection(&pool->cs);
        if (pool->abortFlag) {
            LeaveCriticalSection(&pool->cs);
            break;
        }
        int startIdx = pool->currentUploadIdx;
        if (startIdx < 0) startIdx = 0;

        int readyAhead = 0;
        for (int j = startIdx; j < pool->count; j++) {
            LONG st = pool->slots[j].state;
            if (st == SYNC_TX_READY) readyAhead++;
        }

        if (readyAhead >= 24 && pool->slots[startIdx].state != SYNC_TX_QUEUED) {
            waitBackpressure = 1;
        } else {
            for (int j = startIdx; j < pool->count; j++) {
                if (pool->slots[j].state == SYNC_TX_QUEUED) {
                    pool->slots[j].state = SYNC_TX_TRANSCODING;
                    claimIdx = j;
                    break;
                }
            }
        }
        LeaveCriticalSection(&pool->cs);

        if (waitBackpressure) {
            Sleep(15);
            continue;
        }
        if (claimIdx < 0) break;

        wchar_t outPath[MAX_PATH] = {0};
        swprintf(outPath, MAX_PATH, L"%lsEyeChoons_tx_%lu_%d.m4a", pool->tempDirW, pool->procId, claimIdx);
        DeleteFileW(outPath);

        int ok = MFTranscodeToM4ACore(g_queue[claimIdx].filePath, outPath, (UINT32)(pool->slots[claimIdx].txKbps * 1000));
        long validSize = 0;
        if (ok) {
            WIN32_FILE_ATTRIBUTE_DATA fad;
            if (GetFileAttributesExW(outPath, GetFileExInfoStandard, &fad)) {
                unsigned long long sz = ((unsigned long long)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
                if (sz > 1024 && sz < 0x7FFFFFFFULL) validSize = (long)sz;
            }
        }

        EnterCriticalSection(&pool->cs);
        if (validSize > 0) {
            wcsncpy(pool->slots[claimIdx].tempM4aPath, outPath, MAX_PATH - 1);
            pool->slots[claimIdx].tempM4aPath[MAX_PATH - 1] = L'\0';
            pool->slots[claimIdx].txSize = validSize;
            pool->slots[claimIdx].state = SYNC_TX_READY;
        } else {
            DeleteFileW(outPath);
            pool->slots[claimIdx].state = SYNC_TX_FALLBACK;
        }
        LeaveCriticalSection(&pool->cs);
    }

    EnterCriticalSection(&pool->cs);
    pool->activeWorkers--;
    LeaveCriticalSection(&pool->cs);

    if (didMf) MFShutdown();
    if (didCoInit) CoUninitialize();
    return 0;
}

// True Direct Sync Engine (Strict iTunes MediaLibrary Spec)
DWORD WINAPI SyncQueueWorker(LPVOID param) {
    (void)param;
    if (!g_deviceConnected || !g_currentDeviceId) {
        MessageBoxW(g_hMainWnd, L"Connect your iPhone via USB to continue.", L"iPhone Not Connected", MB_ICONWARNING);
        return 0;
    }
    if (g_isSyncing) {
        MessageBoxW(g_hMainWnd, L"A transfer or repair operation is currently in progress.", L"Busy", MB_ICONINFORMATION);
        return 0;
    }

    int toSyncCount = 0;
    for (int i = 0; i < g_queueCount; ++i) {
        if (!g_queue[i].isDuplicate && g_queue[i].status != STATUS_SYNCED) {
            toSyncCount++;
        }
    }

    if (toSyncCount == 0) {
        MessageBoxW(g_hMainWnd, L"All queued tracks are already on your iPhone.", L"Nothing to Sync", MB_ICONINFORMATION);
        return 0;
    }

    SetSyncUiLocked(1);

    AppleSession sess;
    if (!Apple_StartSession(&sess, g_currentDeviceId, g_currentDeviceUdid)) {
        SetSyncUiLocked(0);
        MessageBoxW(g_hMainWnd, L"Failed to connect to device via native AFC.", L"Sync Error", MB_ICONERROR);
        return 0;
    }

    // 1. Notify iOS that iTunes sync will start (releases DB locks & suspends background indexer)
    Apple_PostNotification(&sess, "com.apple.itunes-mobdev.syncWillStart");
    Sleep(300);

    // Pull latest MediaLibrary.sqlitedb (+ WAL/SHM) right before modifying so recent phone plays/edits aren't overwritten
    char syncWal[MAX_PATH], syncShm[MAX_PATH];
    snprintf(syncWal, sizeof(syncWal), "%s-wal", g_localDbPath);
    snprintf(syncShm, sizeof(syncShm), "%s-shm", g_localDbPath);
    DeleteFileA(syncWal);
    DeleteFileA(syncShm);
    if (!DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb", g_localDbPath)) {
        Apple_PostNotification(&sess, "com.apple.itunes-mobdev.syncDidFinish");
        Apple_StopSession(&sess);
        SetSyncUiLocked(0);
        MessageBoxW(g_hMainWnd, L"Failed to pull latest MediaLibrary.sqlitedb from iPhone.", L"Sync Error", MB_ICONERROR);
        return 0;
    }
    DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-wal", syncWal);
    DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-shm", syncShm);

    sqlite3 *db = NULL;
    if (pSqlOpen(g_localDbPath, &db) != 0 || !db) {
        Apple_PostNotification(&sess, "com.apple.itunes-mobdev.syncDidFinish");
        Apple_StopSession(&sess);
        SetSyncUiLocked(0);
        return 0;
    }

    pSqlExec(db, "PRAGMA wal_checkpoint(TRUNCATE);", NULL, NULL, NULL);
    pSqlExec(db, "PRAGMA synchronous = OFF;", NULL, NULL, NULL);
    pSqlExec(db, "PRAGMA cache_size = -64000;", NULL, NULL, NULL);
    pSqlExec(db, "PRAGMA temp_store = MEMORY;", NULL, NULL, NULL);
    pSqlExec(db, "BEGIN TRANSACTION;", NULL, NULL, NULL);

    long long maxItemPid = 16777217;
    long long maxArtistPid = 33554433;
    long long maxAlbumPid = 67108865;
    long long maxAlbArtPid = 117440513;
    long long maxRev = 0;
    long long maxArtTokVal = 1000;

    sqlite3_stmt *sMax = NULL;
    if (pSqlPrepare(db, "SELECT COALESCE(MAX(p), 16777217) FROM (SELECT MAX(item_pid) AS p FROM item UNION SELECT MAX(entity_pid) AS p FROM entity_revision WHERE class = 0);", -1, &sMax, NULL) == 0 && sMax) {
        if (pSqlStep(sMax) == 100) maxItemPid = pSqlColInt64(sMax, 0);
        pSqlFinalize(sMax);
    }
    if (pSqlPrepare(db, "SELECT COALESCE(MAX(p), 33554433) FROM (SELECT MAX(item_artist_pid) AS p FROM item_artist UNION SELECT MAX(entity_pid) AS p FROM entity_revision WHERE class = 2);", -1, &sMax, NULL) == 0 && sMax) {
        if (pSqlStep(sMax) == 100) maxArtistPid = pSqlColInt64(sMax, 0);
        pSqlFinalize(sMax);
    }
    if (pSqlPrepare(db, "SELECT COALESCE(MAX(p), 67108865) FROM (SELECT MAX(album_pid) AS p FROM album UNION SELECT MAX(entity_pid) AS p FROM entity_revision WHERE class = 4);", -1, &sMax, NULL) == 0 && sMax) {
        if (pSqlStep(sMax) == 100) maxAlbumPid = pSqlColInt64(sMax, 0);
        pSqlFinalize(sMax);
    }
    if (pSqlPrepare(db, "SELECT COALESCE(MAX(p), 117440513) FROM (SELECT MAX(album_artist_pid) AS p FROM album_artist UNION SELECT MAX(entity_pid) AS p FROM entity_revision WHERE class = 7);", -1, &sMax, NULL) == 0 && sMax) {
        if (pSqlStep(sMax) == 100) maxAlbArtPid = pSqlColInt64(sMax, 0);
        pSqlFinalize(sMax);
    }
    if (pSqlPrepare(db, "SELECT COALESCE(MAX(revision), 0) FROM entity_revision;", -1, &sMax, NULL) == 0 && sMax) {
        if (pSqlStep(sMax) == 100) maxRev = pSqlColInt64(sMax, 0);
        pSqlFinalize(sMax);
    }
    if (pSqlPrepare(db, "SELECT COALESCE(MAX(CAST(artwork_token AS INTEGER)), 1000) FROM artwork;", -1, &sMax, NULL) == 0 && sMax) {
        if (pSqlStep(sMax) == 100) maxArtTokVal = pSqlColInt64(sMax, 0);
        pSqlFinalize(sMax);
    }
    long long baseSyncRev = maxRev;

    #define MAX_CREATED_ENTITIES 4096
    long long *createdAlbumPids = (long long*)calloc(MAX_CREATED_ENTITIES, sizeof(long long)); int numCreatedAlbums = 0;
    long long *createdAlbArtPids = (long long*)calloc(MAX_CREATED_ENTITIES, sizeof(long long)); int numCreatedAlbArts = 0;
    long long *createdItemArtPids = (long long*)calloc(MAX_CREATED_ENTITIES, sizeof(long long)); int numCreatedItemArts = 0;

    // Fast in-memory caches to eliminate redundant SQLite queries
    #define MAX_CACHED_ITEMS 256
    typedef struct {
        char name[256];
        long long itemArtistPid;
        long long artOrder;
        int artSection;
    } CachedArtist;

    typedef struct {
        char name[256];
        long long albArtPid;
        long long albArtOrder;
        int albArtSection;
    } CachedAlbArt;

    typedef struct {
        char name[256];
        long long albArtPid;
        long long albumPid;
        long long albOrder;
        int albSection;
    } CachedAlbum;

    CachedArtist artCache[MAX_CACHED_ITEMS]; int artCacheCount = 0;
    CachedAlbArt albArtCache[MAX_CACHED_ITEMS]; int albArtCacheCount = 0;
    CachedAlbum albCache[MAX_CACHED_ITEMS]; int albCacheCount = 0;

    long long artAlbumPids[MAX_CACHED_ITEMS];
    char artTokens[MAX_CACHED_ITEMS][32];
    int artAlbumCount = 0;

    char *audioChunk = (char*)malloc(256 * 1024);
    unsigned long long createdFDirs = 0;

    int syncedCount = 0;
    int attemptCount = 0;
    int errorCount = 0;
    srand((unsigned int)time(NULL));

    // Start multi-core AAC pre-transcoding worker pool if any queued tracks need transcoding
    SyncTxSlot *txSlots = (SyncTxSlot *)calloc((size_t)(g_queueCount > 0 ? g_queueCount : 1), sizeof(SyncTxSlot));
    SyncTxPool txPool;
    memset(&txPool, 0, sizeof(txPool));
    HANDLE hTxWorkers[8] = {0};
    int nTxWorkers = 0;
    int txQueuedTotal = 0;

    if (txSlots) {
        for (int i = 0; i < g_queueCount; ++i) {
            QueueTrack *qt = &g_queue[i];
            if (qt->isDuplicate || qt->status == STATUS_SYNCED) continue;
            int kbps = 0;
            if (ShouldTranscodeTrack(qt, &kbps)) {
                txSlots[i].state = SYNC_TX_QUEUED;
                txSlots[i].txKbps = kbps;
                txQueuedTotal++;
            }
        }
        if (txQueuedTotal > 0) {
            txPool.slots = txSlots;
            txPool.count = g_queueCount;
            txPool.procId = GetCurrentProcessId();
            GetTempPathW(MAX_PATH, txPool.tempDirW);
            InitializeCriticalSection(&txPool.cs);
            int wantWorkers = GetOptimalTranscodeWorkers(txQueuedTotal);
            txPool.activeWorkers = wantWorkers;
            for (int w = 0; w < wantWorkers; w++) {
                hTxWorkers[nTxWorkers] = CreateThread(NULL, 0, SyncTxWorkerThread, &txPool, 0, NULL);
                if (hTxWorkers[nTxWorkers]) {
                    nTxWorkers++;
                } else {
                    EnterCriticalSection(&txPool.cs);
                    txPool.activeWorkers--;
                    LeaveCriticalSection(&txPool.cs);
                }
            }
        }
    }

    for (int i = 0; i < g_queueCount; ++i) {
        QueueTrack *t = &g_queue[i];
        if (t->isDuplicate || t->status == STATUS_SYNCED) continue;

        if (txQueuedTotal > 0) {
            EnterCriticalSection(&txPool.cs);
            txPool.currentUploadIdx = i;
            LeaveCriticalSection(&txPool.cs);
        }

        t->status = STATUS_SYNCING;
        attemptCount++;

        swprintf(g_statusText, 256, L"⚡ Syncing (%d of %d): %ls - %ls", attemptCount, toSyncCount, t->artist, t->title);
        RECT rcClient;
        GetClientRect(g_hMainWnd, &rcClient);
        RECT rcBottom = {0, rcClient.bottom - 42, rcClient.right, rcClient.bottom};
        InvalidateRect(g_hMainWnd, &rcBottom, FALSE);
        UpdateWindow(g_hMainWnd);
        if (g_activeView == VIEW_TRANSFER_QUEUE) {
            ListView_SetItemText(g_hListView, i, 1, L"⚡ Syncing...");
        }

        const char *extStr = t->fileExt[0] ? t->fileExt : ".mp3";
        int actualIsMp4 = t->isMp4;
        long actualFileSize = t->fileSize;
        int actualBitRate = 320;
        if (t->durationMs > 0 && t->fileSize > 0) {
            long long estKbps = ((long long)t->fileSize * 8LL) / t->durationMs;
            if (estKbps >= 64 && estKbps <= 1600) actualBitRate = (int)estKbps;
        }

        wchar_t uploadSrcPath[MAX_PATH];
        wcsncpy(uploadSrcPath, t->filePath, MAX_PATH - 1);
        uploadSrcPath[MAX_PATH - 1] = L'\0';
        wchar_t wTempTx[MAX_PATH] = {0};
        int didTranscode = 0;

        if (txSlots && txSlots[i].state != SYNC_TX_NONE) {
            int announcedWait = 0;
            while (1) {
                EnterCriticalSection(&txPool.cs);
                LONG st = txSlots[i].state;
                int activeW = txPool.activeWorkers;
                LeaveCriticalSection(&txPool.cs);

                if (st == SYNC_TX_READY || st == SYNC_TX_FALLBACK || activeW <= 0) break;

                if (!announcedWait) {
                    announcedWait = 1;
                    swprintf(g_statusText, 256, L"🔄 Parallel AAC %dk (%dx workers) %d/%d: %ls - %ls",
                             txSlots[i].txKbps, nTxWorkers > 0 ? nTxWorkers : 1, attemptCount, toSyncCount, t->artist, t->title);
                    InvalidateRect(g_hMainWnd, &rcBottom, FALSE);
                    UpdateWindow(g_hMainWnd);
                    if (g_activeView == VIEW_TRANSFER_QUEUE) {
                        ListView_SetItemText(g_hListView, i, 1, L"🔄 Transcoding...");
                    }
                }
                Sleep(15);
            }

            EnterCriticalSection(&txPool.cs);
            LONG finalSt = txSlots[i].state;
            if (finalSt == SYNC_TX_READY) {
                wcsncpy(wTempTx, txSlots[i].tempM4aPath, MAX_PATH - 1);
                wTempTx[MAX_PATH - 1] = L'\0';
                wcsncpy(uploadSrcPath, wTempTx, MAX_PATH - 1);
                uploadSrcPath[MAX_PATH - 1] = L'\0';
                extStr = ".m4a";
                actualIsMp4 = 1;
                actualFileSize = txSlots[i].txSize;
                actualBitRate = txSlots[i].txKbps;
                didTranscode = 1;
                txSlots[i].state = SYNC_TX_CONSUMED;
            }
            LeaveCriticalSection(&txPool.cs);

            if (announcedWait) {
                swprintf(g_statusText, 256, L"⚡ Syncing (%d of %d): %ls - %ls", attemptCount, toSyncCount, t->artist, t->title);
                InvalidateRect(g_hMainWnd, &rcBottom, FALSE);
                UpdateWindow(g_hMainWnd);
                if (g_activeView == VIEW_TRANSFER_QUEUE) {
                    ListView_SetItemText(g_hListView, i, 1, L"⚡ Syncing...");
                }
            }
        }

        int fIdx = rand() % 50;
        char randChars[5] = {0};
        for (int k = 0; k < 4; ++k) randChars[k] = 'A' + (rand() % 26);

        char remoteDir[128];
        snprintf(remoteDir, sizeof(remoteDir), "/iTunes_Control/Music/F%02d", fIdx);
        char remotePath[256];
        snprintf(remotePath, sizeof(remotePath), "%s/%s%s", remoteDir, randChars, extStr);

        // Upload audio file (original or transcoded .m4a) with 256 KB buffer and verify full transfer before touching DB
        if (!(createdFDirs & (1ULL << fIdx))) {
            Apple_AfcMakeDir(&sess, remoteDir);
            createdFDirs |= (1ULL << fIdx);
        }

        int uploadOk = 0;
        HANDLE hLocal = CreateFileW(uploadSrcPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (hLocal != INVALID_HANDLE_VALUE) {
            unsigned long long hRemote = 0;
            if (Apple_AfcOpenFile(&sess, remotePath, AFC_MODE_RW, &hRemote) == 0 && hRemote) {
                uploadOk = 1;
                if (audioChunk) {
                    DWORD rBytes = 0;
                    while (ReadFile(hLocal, audioChunk, 256 * 1024, &rBytes, NULL) && rBytes > 0) {
                        if (Apple_AfcWriteFile(&sess, hRemote, audioChunk, (unsigned long long)rBytes) != 0) {
                            uploadOk = 0;
                            break;
                        }
                    }
                } else {
                    uploadOk = 0;
                }
                if (Apple_AfcCloseFile(&sess, hRemote) != 0) uploadOk = 0;
                if (!uploadOk) Apple_AfcRemovePath(&sess, remotePath);
            }
            CloseHandle(hLocal);
        }
        if (didTranscode) {
            DeleteFileW(wTempTx);
        }
        if (!uploadOk) {
            t->status = STATUS_ERROR;
            errorCount++;
            if (g_activeView == VIEW_TRANSFER_QUEUE) {
                ListView_SetItemText(g_hListView, i, 1, L"✗ Upload Failed");
            }
            continue;
        }
        syncedCount++;

        char artistUtf8[256] = {0}, titleUtf8[256] = {0}, albumUtf8[256] = {0};
        WideCharToMultiByte(CP_UTF8, 0, t->artist, -1, artistUtf8, sizeof(artistUtf8), NULL, NULL);
        WideCharToMultiByte(CP_UTF8, 0, t->title, -1, titleUtf8, sizeof(titleUtf8), NULL, NULL);
        WideCharToMultiByte(CP_UTF8, 0, t->album, -1, albumUtf8, sizeof(albumUtf8), NULL, NULL);

        // Escape single quotes for SQL safety & compute default sort strings (stripping leading The/An/A)
        char sortArtistRaw[512] = {0}, sortAlbArtRaw[512] = {0};
        ComputeDefaultSortText(artistUtf8, sortArtistRaw, sizeof(sortArtistRaw));

        char escArtist[512] = {0}, escTitle[512] = {0}, escAlbum[512] = {0}, sortArtist[512] = {0};
        EscapeSqlQuotes(artistUtf8, escArtist, sizeof(escArtist));
        EscapeSqlQuotes(titleUtf8, escTitle, sizeof(escTitle));
        EscapeSqlQuotes(albumUtf8, escAlbum, sizeof(escAlbum));
        EscapeSqlQuotes(sortArtistRaw, sortArtist, sizeof(sortArtist));

        // Resolve Album Artist and Compilation status
        wchar_t albArtW[256] = {0};
        int isComp = 0;
        ResolveAlbumArtistForTrack(t, albArtW, 256, &isComp);

        char albArtUtf8[256] = {0};
        WideCharToMultiByte(CP_UTF8, 0, albArtW, -1, albArtUtf8, sizeof(albArtUtf8), NULL, NULL);
        ComputeDefaultSortText(albArtUtf8, sortAlbArtRaw, sizeof(sortAlbArtRaw));

        char escAlbArt[512] = {0}, sortAlbArt[512] = {0};
        EscapeSqlQuotes(albArtUtf8, escAlbArt, sizeof(escAlbArt));
        EscapeSqlQuotes(sortAlbArtRaw, sortAlbArt, sizeof(sortAlbArt));

        long long newItemPid = ++maxItemPid;

        // 1. Item Artist (item_artist - track performer, cached for speed)
        long long currentArtistPid = 0;
        long long artOrder = 0;
        int artSection = ComputeSectionFromText(sortArtistRaw);

        for (int a = 0; a < artCacheCount; a++) {
            if (strcmp(artCache[a].name, escArtist) == 0) {
                currentArtistPid = artCache[a].itemArtistPid;
                artOrder = artCache[a].artOrder;
                artSection = artCache[a].artSection;
                break;
            }
        }

        if (currentArtistPid == 0) {
            sqlite3_stmt *sArt = NULL;
            char sqlArtFind[512];
            snprintf(sqlArtFind, sizeof(sqlArtFind), "SELECT item_artist_pid FROM item_artist WHERE item_artist = '%s' LIMIT 1;", escArtist);
            if (pSqlPrepare(db, sqlArtFind, -1, &sArt, NULL) == 0 && sArt) {
                if (pSqlStep(sArt) == 100) currentArtistPid = pSqlColInt64(sArt, 0);
                pSqlFinalize(sArt);
            }
            if (currentArtistPid == 0) {
                currentArtistPid = ++maxArtistPid;
                if (createdItemArtPids && numCreatedItemArts < MAX_CREATED_ENTITIES) createdItemArtPids[numCreatedItemArts++] = currentArtistPid;
                char gkArt[128];
                EncodeGroupingKey(artistUtf8, gkArt, sizeof(gkArt));
                char sqlArtIns[1024];
                snprintf(sqlArtIns, sizeof(sqlArtIns), 
                    "INSERT OR IGNORE INTO item_artist (item_artist_pid, item_artist, sort_item_artist, representative_item_pid, grouping_key) VALUES (%lld, '%s', '%s', %lld, %s);",
                    currentArtistPid, escArtist, sortArtist, newItemPid, gkArt);
                pSqlExec(db, sqlArtIns, NULL, NULL, NULL);
            }

            if (artCacheCount < MAX_CACHED_ITEMS) {
                strncpy(artCache[artCacheCount].name, escArtist, 255);
                artCache[artCacheCount].name[255] = '\0';
                artCache[artCacheCount].itemArtistPid = currentArtistPid;
                artCache[artCacheCount].artOrder = artOrder;
                artCache[artCacheCount].artSection = artSection;
                artCacheCount++;
            }
        }

        // 2. Album Artist (album_artist - unified album performer, cached for speed)
        long long currentAlbArtPid = 0;
        long long albArtOrder = 0;
        int albArtSection = ComputeSectionFromText(sortAlbArtRaw);

        for (int a = 0; a < albArtCacheCount; a++) {
            if (strcmp(albArtCache[a].name, escAlbArt) == 0) {
                currentAlbArtPid = albArtCache[a].albArtPid;
                albArtOrder = albArtCache[a].albArtOrder;
                albArtSection = albArtCache[a].albArtSection;
                break;
            }
        }

        if (currentAlbArtPid == 0) {
            sqlite3_stmt *sAlbArt = NULL;
            char sqlAlbArtFind[512];
            snprintf(sqlAlbArtFind, sizeof(sqlAlbArtFind), "SELECT album_artist_pid FROM album_artist WHERE album_artist = '%s' LIMIT 1;", escAlbArt);
            if (pSqlPrepare(db, sqlAlbArtFind, -1, &sAlbArt, NULL) == 0 && sAlbArt) {
                if (pSqlStep(sAlbArt) == 100) currentAlbArtPid = pSqlColInt64(sAlbArt, 0);
                pSqlFinalize(sAlbArt);
            }
            if (currentAlbArtPid == 0) {
                currentAlbArtPid = ++maxAlbArtPid;
                if (createdAlbArtPids && numCreatedAlbArts < MAX_CREATED_ENTITIES) createdAlbArtPids[numCreatedAlbArts++] = currentAlbArtPid;
                char gkAlbArt[128];
                EncodeGroupingKey(albArtUtf8, gkAlbArt, sizeof(gkAlbArt));
                long long syncIdArt = ((long long)rand() << 32) | rand();
                char sqlAlbArtIns[1024];
                snprintf(sqlAlbArtIns, sizeof(sqlAlbArtIns),
                    "INSERT OR IGNORE INTO album_artist (album_artist_pid, album_artist, sort_album_artist, representative_item_pid, name_order, sort_order, sort_order_section, sync_id, grouping_key) VALUES (%lld, '%s', '%s', %lld, 0, 0, %d, %lld, %s);",
                    currentAlbArtPid, escAlbArt, sortAlbArt, newItemPid, albArtSection, syncIdArt, gkAlbArt);
                pSqlExec(db, sqlAlbArtIns, NULL, NULL, NULL);
            }

            if (albArtCacheCount < MAX_CACHED_ITEMS) {
                strncpy(albArtCache[albArtCacheCount].name, escAlbArt, 255);
                albArtCache[albArtCacheCount].name[255] = '\0';
                albArtCache[albArtCacheCount].albArtPid = currentAlbArtPid;
                albArtCache[albArtCacheCount].albArtOrder = albArtOrder;
                albArtCache[albArtCacheCount].albArtSection = albArtSection;
                albArtCacheCount++;
            }
        }

        // 3. Album (album - single unified row per album, cached for speed)
        long long currentAlbumPid = 0;
        long long albOrder = 0;
        char sortAlbumRaw[512] = {0};
        ComputeDefaultSortText(albumUtf8, sortAlbumRaw, sizeof(sortAlbumRaw));
        int albSection = ComputeSectionFromText(sortAlbumRaw);

        for (int a = 0; a < albCacheCount; a++) {
            if (strcmp(albCache[a].name, escAlbum) == 0 && (isComp ? 1 : (albCache[a].albArtPid == currentAlbArtPid))) {
                currentAlbumPid = albCache[a].albumPid;
                albOrder = albCache[a].albOrder;
                albSection = albCache[a].albSection;
                break;
            }
        }

        if (currentAlbumPid == 0) {
            char sortAlbum[512] = {0};
            EscapeSqlQuotes(sortAlbumRaw, sortAlbum, sizeof(sortAlbum));

            sqlite3_stmt *sAlb = NULL;
            char sqlAlbFind[512];
            if (isComp) {
                snprintf(sqlAlbFind, sizeof(sqlAlbFind), "SELECT album_pid FROM album WHERE album = '%s' AND (all_compilations = 1 OR album_artist_pid = %lld) LIMIT 1;", escAlbum, currentAlbArtPid);
            } else {
                snprintf(sqlAlbFind, sizeof(sqlAlbFind), "SELECT album_pid FROM album WHERE album = '%s' AND album_artist_pid = %lld LIMIT 1;", escAlbum, currentAlbArtPid);
            }
            if (pSqlPrepare(db, sqlAlbFind, -1, &sAlb, NULL) == 0 && sAlb) {
                if (pSqlStep(sAlb) == 100) currentAlbumPid = pSqlColInt64(sAlb, 0);
                pSqlFinalize(sAlb);
            }
            if (currentAlbumPid == 0) {
                currentAlbumPid = ++maxAlbumPid;
                if (createdAlbumPids && numCreatedAlbums < MAX_CREATED_ENTITIES) createdAlbumPids[numCreatedAlbums++] = currentAlbumPid;
                char gkAlb[128];
                EncodeGroupingKey(albumUtf8, gkAlb, sizeof(gkAlb));
                long long syncIdAlb = ((long long)rand() << 32) | rand();
                char sqlAlbIns[1024];
                snprintf(sqlAlbIns, sizeof(sqlAlbIns), 
                    "INSERT OR IGNORE INTO album (album_pid, album, sort_album, album_artist_pid, representative_item_pid, album_year, album_type, keep_local_status, all_compilations, sync_id, feed_url, grouping_key) VALUES (%lld, '%s', '%s', %lld, %lld, %d, 1, 2, %d, %lld, '', %s);",
                    currentAlbumPid, escAlbum, sortAlbum, currentAlbArtPid, newItemPid, t->yearVal, isComp ? 1 : 0, syncIdAlb, gkAlb);
                pSqlExec(db, sqlAlbIns, NULL, NULL, NULL);
            }

            if (albCacheCount < MAX_CACHED_ITEMS) {
                strncpy(albCache[albCacheCount].name, escAlbum, 255);
                albCache[albCacheCount].name[255] = '\0';
                albCache[albCacheCount].albArtPid = currentAlbArtPid;
                albCache[albCacheCount].albumPid = currentAlbumPid;
                albCache[albCacheCount].albOrder = albOrder;
                albCache[albCacheCount].albSection = albSection;
                albCacheCount++;
            }
        }

        char sortTitleRaw[512] = {0}, sortTitle[512] = {0};
        ComputeDefaultSortTextForRole(titleUtf8, sortTitleRaw, sizeof(sortTitleRaw), 1);
        EscapeSqlQuotes(sortTitleRaw, sortTitle, sizeof(sortTitle));
        int titleSection = ComputeSectionFromText(sortTitleRaw);
        long long titleOrder = 0;

        long nowMacEpoch = (long)(time(NULL) - 978307200);
        int baseLocationId = 3840 + fIdx;
        char qBase[128];
        snprintf(qBase, sizeof(qBase), "SELECT base_location_id FROM base_location WHERE path LIKE '%%/F%02d' LIMIT 1;", fIdx);
        sqlite3_stmt *sBase = NULL;
        if (pSqlPrepare(db, qBase, -1, &sBase, NULL) == 0 && sBase) {
            if (pSqlStep(sBase) == 100) baseLocationId = (int)pSqlColInt64(sBase, 0);
            pSqlFinalize(sBase);
        }
        long durationMs = t->durationMs > 0 ? t->durationMs : 210000;
        long long durationSamples = (long long)(durationMs * 44.1);

        // 4-9. Consolidated Track Metadata Batch (orders & sort_map calibrated in RebuildSortMapAndOrders before COMMIT)
        char locStr[32];
        snprintf(locStr, sizeof(locStr), "%s%s", randChars, extStr);
        long long syncIdItem = ((long long)rand() << 32) | rand();
        int locKindId = actualIsMp4 ? 12 : 42;
        int audioFmt = actualIsMp4 ? 502 : 301;

        char sqlTrackBatch[6144];
        snprintf(sqlTrackBatch, sizeof(sqlTrackBatch),
            // 4. Item
            "INSERT INTO item ("
            "item_pid, media_type, item_artist_pid, item_artist_order, item_artist_order_section, "
            "album_pid, album_order, album_order_section, album_artist_pid, album_artist_order, album_artist_order_section, "
            "title_order, title_order_section, disc_number, track_number, episode_sort_id, base_location_id, "
            "in_my_library, keep_local, keep_local_status, date_added, date_downloaded"
            ") VALUES ("
            "%lld, 8, %lld, %lld, %d, "
            "%lld, %lld, %d, %lld, %lld, %d, "
            "%lld, %d, %d, %d, %d, %d, "
            "1, 1, 2, %ld, %ld.0"
            ");"
            // 5. Item Extra
            "INSERT INTO item_extra ("
            "item_pid, title, sort_title, disc_count, track_count, total_time_ms, year, location, file_size, location_kind_id, media_kind, date_modified"
            ") VALUES ("
            "%lld, '%s', '%s', 1, %d, %ld.0, %d, '%s', %ld, %d, 1, %ld"
            ");"
            // 5b. Update item_state
            "UPDATE item_state SET is_valid_content_type = 1, is_placeholder = 0, cloud_id = 0, sync_id = 0, radio_station_id = 0, keep_local_managed_status_reason = 0, is_library_added = 1, keep_local_enable_state = 1, keep_local_managed_status = 2, has_non_purgeable_asset = 1, media_type = 8, title = '%s', location = '%s' WHERE item_pid = %lld;"
            // 6. Item Playback
            "INSERT OR REPLACE INTO item_playback ("
            "item_pid, audio_format, bit_rate, codec_type, codec_subtype, duration, gapless_heuristic_info, "
            "gapless_encoding_delay, gapless_encoding_drain, gapless_last_frame_resynch, has_video, sample_rate, start_time_ms, stop_time_ms"
            ") VALUES ("
            "%lld, %d, %d, 0, 0, %lld, 1, 528, 2287, %lld, 0, 44100.0, 0.0, 0.0"
            ");"
            // 7. Item Store
            "INSERT OR REPLACE INTO item_store (item_pid, sync_id, sync_in_my_library, cloud_status, store_item_id) VALUES (%lld, %lld, 1, 0, 0);"
            // 8. Item Search
            "INSERT OR REPLACE INTO item_search (item_pid, search_title, search_album, search_artist, search_album_artist, search_composer) VALUES (%lld, %lld, %lld, %lld, %lld, 0);"
            // 9. Item Video, Chapter, Lyrics, Stats
            "INSERT OR IGNORE INTO item_video (item_pid) VALUES (%lld);"
            "INSERT OR IGNORE INTO chapter (item_pid, chapter_data) VALUES (%lld, NULL);"
            "INSERT OR IGNORE INTO lyrics (item_pid, checksum, lyrics) VALUES (%lld, 0, '');"
            "INSERT OR IGNORE INTO item_stats (item_pid, user_rating, play_count_user, play_count_recent, has_been_played, date_accessed) VALUES (%lld, 0, 0, 0, 0, %ld.0);",
            newItemPid, currentArtistPid, artOrder, artSection,
            currentAlbumPid, albOrder, albSection, currentAlbArtPid, albArtOrder, albArtSection,
            titleOrder, titleSection, t->discNum > 0 ? t->discNum : 1, t->trackNum > 0 ? t->trackNum : 1, t->trackNum > 0 ? t->trackNum : 1, baseLocationId,
            nowMacEpoch, nowMacEpoch,
            newItemPid, escTitle, sortTitle, t->trackCountVal > 0 ? t->trackCountVal : 1,
            durationMs, t->yearVal > 0 ? t->yearVal : 2024,
            locStr, actualFileSize, locKindId, nowMacEpoch,
            escTitle, locStr, newItemPid,
            newItemPid, audioFmt, actualBitRate, durationSamples, durationSamples > 1000000 ? durationSamples - 1000000 : 0,
            newItemPid, syncIdItem,
            newItemPid, titleOrder, albOrder, artOrder, albArtOrder,
            newItemPid, newItemPid, newItemPid, newItemPid, nowMacEpoch);
        pSqlExec(db, sqlTrackBatch, NULL, NULL, NULL);

        // 11. Artwork extraction & upload (Apple spec - Optimized: Once per album!)
        int foundArtIdx = -1;
        for (int a = 0; a < artAlbumCount; a++) {
            if (artAlbumPids[a] == currentAlbumPid) {
                foundArtIdx = a;
                break;
            }
        }

        // Check if album already had artwork in device library from earlier syncs
        if (foundArtIdx == -1) {
            sqlite3_stmt *sExistTok = NULL;
            char sqlExistTok[512];
            snprintf(sqlExistTok, sizeof(sqlExistTok), "SELECT artwork_token FROM artwork_token WHERE entity_pid = %lld AND entity_type = 4 LIMIT 1;", currentAlbumPid);
            if (pSqlPrepare(db, sqlExistTok, -1, &sExistTok, NULL) == 0 && sExistTok) {
                if (pSqlStep(sExistTok) == 100) {
                    const char *exTok = (const char*)pSqlColText(sExistTok, 0);
                    if (exTok && exTok[0] != '\0' && artAlbumCount < MAX_CACHED_ITEMS) {
                        artAlbumPids[artAlbumCount] = currentAlbumPid;
                        strncpy(artTokens[artAlbumCount], exTok, 31);
                        artTokens[artAlbumCount][31] = '\0';
                        foundArtIdx = artAlbumCount++;
                    }
                }
                pSqlFinalize(sExistTok);
            }
        }

        if (foundArtIdx >= 0) {
            // Fast path: Album artwork already uploaded! Link this track to the album token instantly!
            const char *cachedTok = artTokens[foundArtIdx];
            char sqlArtLink[1024];
            snprintf(sqlArtLink, sizeof(sqlArtLink),
                "INSERT OR REPLACE INTO artwork_token (entity_pid, entity_type, artwork_token, artwork_type, artwork_source_type, artwork_variant_type, background_color, primary_text_color, secondary_text_color, tertiary_text_color, quaternary_text_color, gradient_text_color, gradient_color, gradient_size_start, gradient_size_end) VALUES (%lld, 0, '%s', 1, 300, 0, '', '', '', '', '', '', '', -1.0, -1.0);"
                "INSERT OR REPLACE INTO best_artwork_token (entity_pid, entity_type, artwork_type, available_artwork_token, fetchable_artwork_token, fetchable_artwork_source_type, artwork_variant_type) VALUES (%lld, 0, 1, '%s', '', 0, 0);",
                newItemPid, cachedTok,
                newItemPid, cachedTok);
            pSqlExec(db, sqlArtLink, NULL, NULL, NULL);
        } else {
            // Full path: First track of this album with artwork - extract (MP3 APIC or M4A covr) and upload once
            unsigned char *artBuf = NULL;
            DWORD artLen = 0;
            if (ExtractTrackArtwork(t->filePath, &artBuf, &artLen) && artBuf && artLen > 0) {
                char artTok[32];
                snprintf(artTok, sizeof(artTok), "%lld", ++maxArtTokVal);

                char sha1TokHex[41] = {0};
                calc_sha1((const unsigned char*)artTok, strlen(artTok), sha1TokHex);

                char dir1[128], dir2[128], remArt[256];
                snprintf(dir1, sizeof(dir1), "/iTunes_Control/iTunes/Artwork/Originals");
                snprintf(dir2, sizeof(dir2), "/iTunes_Control/iTunes/Artwork/Originals/%.2s", sha1TokHex);
                snprintf(remArt, sizeof(remArt), "%s/%s", dir2, sha1TokHex + 2);

                Apple_AfcMakeDir(&sess, dir1);
                Apple_AfcMakeDir(&sess, dir2);

                unsigned long long hRemoteArt = 0;
                if (Apple_AfcOpenFile(&sess, remArt, AFC_MODE_RW, &hRemoteArt) == 0 && hRemoteArt) {
                    Apple_AfcWriteFile(&sess, hRemoteArt, artBuf, (unsigned long long)artLen);
                    Apple_AfcCloseFile(&sess, hRemoteArt);
                }

                char cacheDir[MAX_PATH];
                GetArtworkCacheDir(cacheDir, sizeof(cacheDir));
                char localCachePath[MAX_PATH];
                snprintf(localCachePath, sizeof(localCachePath), "%s\\%s.jpg", cacheDir, artTok);
                FILE *fLocalArt = fopen(localCachePath, "wb");
                if (fLocalArt) {
                    fwrite(artBuf, 1, artLen, fLocalArt);
                    fclose(fLocalArt);
                }

                GenerateAndUploadThumbnails(&sess, artBuf, (size_t)artLen, sha1TokHex);

                char relPath[128];
                snprintf(relPath, sizeof(relPath), "%.2s/%s", sha1TokHex, sha1TokHex + 2);

                char sqlArtIns[3072];
                snprintf(sqlArtIns, sizeof(sqlArtIns),
                    "INSERT OR REPLACE INTO artwork (artwork_token, artwork_source_type, relative_path, artwork_type, interest_data, artwork_variant_type) "
                    "VALUES ('%s', 300, '%s', 6, CAST('{\"ColorAnalysis\":{\"1\":{\"primaryTextColorLight\":\"YES\",\"secondaryTextColorLight\":\"YES\",\"secondaryTextColor\":\"#C8B8A8\",\"tertiaryTextColorLight\":\"NO\",\"primaryTextColor\":\"#E8E0D8\",\"tertiaryTextColor\":\"#A09080\",\"backgroundColorLight\":\"NO\",\"backgroundColor\":\"#1A1618\"}}}' AS BLOB), 0);"
                    "INSERT OR REPLACE INTO artwork_token (entity_pid, entity_type, artwork_token, artwork_type, artwork_source_type, artwork_variant_type, background_color, primary_text_color, secondary_text_color, tertiary_text_color, quaternary_text_color, gradient_text_color, gradient_color, gradient_size_start, gradient_size_end) VALUES (%lld, 4, '%s', 6, 300, 0, '', '', '', '', '', '', '', -1.0, -1.0);"
                    "INSERT OR REPLACE INTO best_artwork_token (entity_pid, entity_type, artwork_type, available_artwork_token, fetchable_artwork_token, fetchable_artwork_source_type, artwork_variant_type) VALUES (%lld, 4, 6, '%s', '', 0, 0);"
                    "INSERT OR REPLACE INTO artwork_token (entity_pid, entity_type, artwork_token, artwork_type, artwork_source_type, artwork_variant_type, background_color, primary_text_color, secondary_text_color, tertiary_text_color, quaternary_text_color, gradient_text_color, gradient_color, gradient_size_start, gradient_size_end) VALUES (%lld, 0, '%s', 1, 300, 0, '', '', '', '', '', '', '', -1.0, -1.0);"
                    "INSERT OR REPLACE INTO best_artwork_token (entity_pid, entity_type, artwork_type, available_artwork_token, fetchable_artwork_token, fetchable_artwork_source_type, artwork_variant_type) VALUES (%lld, 0, 1, '%s', '', 0, 0);",
                    artTok, relPath,
                    currentAlbumPid, artTok,
                    currentAlbumPid, artTok,
                    newItemPid, artTok,
                    newItemPid, artTok);
                pSqlExec(db, sqlArtIns, NULL, NULL, NULL);

                if (artAlbumCount < MAX_CACHED_ITEMS) {
                    artAlbumPids[artAlbumCount] = currentAlbumPid;
                    strncpy(artTokens[artAlbumCount], artTok, 31);
                    artTokens[artAlbumCount][31] = '\0';
                    artAlbumCount++;
                }
                free(artBuf);
            }
        }

        // 12. Entity Revision (Track: class=0)
        maxRev++;
        char sqlRev[512];
        snprintf(sqlRev, sizeof(sqlRev),
            "INSERT OR REPLACE INTO entity_revision (revision, entity_pid, class, deleted, revision_type) VALUES (%lld, %lld, 0, 0, 0);",
            maxRev, newItemPid);
        pSqlExec(db, sqlRev, NULL, NULL, NULL);

        t->status = STATUS_SYNCED;
        if (g_activeView == VIEW_TRANSFER_QUEUE) {
            ListView_SetItemText(g_hListView, i, 1, L"✓ Synced to iPhone");
        }
    }

    if (txQueuedTotal > 0) {
        EnterCriticalSection(&txPool.cs);
        txPool.abortFlag = 1;
        LeaveCriticalSection(&txPool.cs);
        if (nTxWorkers > 0) {
            WaitForMultipleObjects((DWORD)nTxWorkers, hTxWorkers, TRUE, INFINITE);
            for (int w = 0; w < nTxWorkers; w++) CloseHandle(hTxWorkers[w]);
        }
        DeleteCriticalSection(&txPool.cs);
        for (int j = 0; j < g_queueCount; j++) {
            if (txSlots[j].state == SYNC_TX_READY && txSlots[j].tempM4aPath[0]) {
                DeleteFileW(txSlots[j].tempM4aPath);
            }
        }
    }
    if (txSlots) free(txSlots);
    if (audioChunk) free(audioChunk);

    // Entity Revision for Albums (class=4), Album Artists (class=7), Item Artists (class=2)
    for (int a = 0; a < numCreatedAlbums; ++a) {
        maxRev++;
        char sqlRevAlb[512];
        snprintf(sqlRevAlb, sizeof(sqlRevAlb),
            "INSERT OR REPLACE INTO entity_revision (revision, entity_pid, class, deleted, revision_type) VALUES (%lld, %lld, 4, 0, 0);",
            maxRev, createdAlbumPids[a]);
        pSqlExec(db, sqlRevAlb, NULL, NULL, NULL);
    }

    for (int a = 0; a < numCreatedAlbArts; ++a) {
        maxRev++;
        char sqlRevArt[512];
        snprintf(sqlRevArt, sizeof(sqlRevArt),
            "INSERT OR REPLACE INTO entity_revision (revision, entity_pid, class, deleted, revision_type) VALUES (%lld, %lld, 7, 0, 0);",
            maxRev, createdAlbArtPids[a]);
        pSqlExec(db, sqlRevArt, NULL, NULL, NULL);
    }

    for (int a = 0; a < numCreatedItemArts; ++a) {
        maxRev++;
        char sqlRevIArt[512];
        snprintf(sqlRevIArt, sizeof(sqlRevIArt),
            "INSERT OR REPLACE INTO entity_revision (revision, entity_pid, class, deleted, revision_type) VALUES (%lld, %lld, 2, 0, 0);",
            maxRev, createdItemArtPids[a]);
        pSqlExec(db, sqlRevIArt, NULL, NULL, NULL);
    }

    free(createdAlbumPids);
    free(createdAlbArtPids);
    free(createdItemArtPids);

    // Rebuild sort_map & calibrated alphabetical orders across entire library
    RebuildSortMapAndOrders(db);

    // Update _MLDatabaseProperties sync timestamp and revision
    // Notice: MLSyncClientLastSyncedRevision is anchored to baseSyncRev so medialibraryd processes all new revisions (> baseSyncRev)
    long nowMacEpoch = (long)(time(NULL) - 978307200);
    char sqlProp[512];
    snprintf(sqlProp, sizeof(sqlProp),
        "UPDATE _MLDatabaseProperties SET value = '%lld' WHERE key = 'MLSyncClientLastSyncedRevision';"
        "UPDATE _MLDatabaseProperties SET value = '%ld.0' WHERE key = 'MPDateLastSynced';",
        baseSyncRev, nowMacEpoch);
    pSqlExec(db, sqlProp, NULL, NULL, NULL);

    pSqlExec(db, "COMMIT;", NULL, NULL, NULL);

    // Checkpoint & flush WAL to master database file
    pSqlExec(db, "PRAGMA wal_checkpoint(TRUNCATE);", NULL, NULL, NULL);
    pSqlExec(db, "PRAGMA journal_mode=DELETE;", NULL, NULL, NULL);
    pSqlClose(db);

    // Push updated MediaLibrary.sqlitedb back to iPhone over AFC
    int dbUpOk = UploadAfcFile(&sess, g_localDbPath, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb");
    if (dbUpOk) {
        Apple_AfcRemovePath(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-wal");
        Apple_AfcRemovePath(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-shm");
    }

    // Notify iOS that sync finished -> instantly reloads MediaLibrary without reboot!
    Apple_PostNotification(&sess, "com.apple.itunes-mobdev.syncDidFinish");
    Sleep(200);

    Apple_StopSession(&sess);
    SetSyncUiLocked(0);

    // Refresh in-memory list and UI view
    LoadLocalCachedLibrary();
    PopulateListView();

    // Update Sidebar
    wchar_t libTitle[64];
    swprintf(libTitle, 64, L"🎵 Library (%d)", g_deviceTrackCount);
    TVITEMW tvi;
    memset(&tvi, 0, sizeof(tvi));
    tvi.hItem = g_hItemLibrary;
    tvi.mask = TVIF_TEXT;
    tvi.pszText = libTitle;
    SendMessageW(g_hSidebar, TVM_SETITEMW, 0, (LPARAM)&tvi);

    // Automatically switch to Library View so user sees the new album
    SendMessageW(g_hSidebar, TVM_SELECTITEM, TVGN_CARET, (LPARAM)g_hItemLibrary);

    if (!dbUpOk) {
        swprintf(g_statusText, 256, L"Sync error: Failed to upload MediaLibrary.sqlitedb.");
        InvalidateRect(g_hMainWnd, NULL, FALSE);
        MessageBoxW(g_hMainWnd, L"Failed to upload updated MediaLibrary.sqlitedb to iPhone.", L"Sync Error", MB_ICONERROR);
        return 0;
    }

    swprintf(g_statusText, 256, L"Sync complete. %d added%ls.", syncedCount, errorCount > 0 ? L" (some failed)" : L"");
    InvalidateRect(g_hMainWnd, NULL, FALSE);

    wchar_t doneMsg[256];
    swprintf(doneMsg, 256, L"Sync complete.\n%d track%ls added to library%ls",
             syncedCount, syncedCount == 1 ? L"" : L"s",
             errorCount > 0 ? L"\n(Warning: one or more tracks failed to upload.)" : L".");
    MessageBoxW(g_hMainWnd, doneMsg, L"Sync Complete", errorCount > 0 ? MB_ICONWARNING : MB_ICONINFORMATION);
    return 0;
}

static void GetAppDataBackupDir(char *outDir, int maxLen) {
    char appData[MAX_PATH] = {0};
    if (GetEnvironmentVariableA("APPDATA", appData, MAX_PATH) > 0) {
        snprintf(outDir, maxLen, "%s\\EyeChoons\\Backups", appData);
        char parent[MAX_PATH];
        snprintf(parent, sizeof(parent), "%s\\EyeChoons", appData);
        CreateDirectoryA(parent, NULL);
    } else {
        snprintf(outDir, maxLen, "Backups");
    }
    CreateDirectoryA(outDir, NULL);
}

static int DownloadAfcFile(AppleSession *pSess, const char *remotePath, const char *localPath) {
    unsigned long long h = 0;
    if (Apple_AfcOpenFile(pSess, remotePath, AFC_MODE_RDONLY, &h) != 0 || !h) return 0;
    FILE *fp = fopen(localPath, "wb");
    if (!fp) {
        Apple_AfcCloseFile(pSess, h);
        return 0;
    }
    const unsigned long long dlChunk = 1048576ULL; // 1 MB AFC reads for high USB throughput
    char *buf = (char*)malloc((size_t)dlChunk);
    if (!buf) {
        fclose(fp);
        Apple_AfcCloseFile(pSess, h);
        return 0;
    }
    unsigned long long nRead = 0;
    while (Apple_AfcReadFile(pSess, h, buf, dlChunk, &nRead) == 0 && nRead > 0) {
        fwrite(buf, 1, (size_t)nRead, fp);
        nRead = 0;
    }
    free(buf);
    fclose(fp);
    Apple_AfcCloseFile(pSess, h);
    return 1;
}

static int UploadAfcFile(AppleSession *pSess, const char *localPath, const char *remotePath) {
    FILE *fp = fopen(localPath, "rb");
    if (!fp) return 0;
    unsigned long long h = 0;
    if (Apple_AfcOpenFile(pSess, remotePath, AFC_MODE_WRONLY, &h) != 0 || !h) {
        fclose(fp);
        return 0;
    }
    const size_t ulChunk = 262144;
    char *buf = (char*)malloc(ulChunk);
    if (!buf) {
        fclose(fp);
        Apple_AfcCloseFile(pSess, h);
        return 0;
    }
    size_t r = 0;
    int ok = 1;
    while ((r = fread(buf, 1, ulChunk, fp)) > 0) {
        if (Apple_AfcWriteFile(pSess, h, buf, (unsigned long long)r) != 0) {
            ok = 0;
            break;
        }
    }
    free(buf);
    fclose(fp);
    if (Apple_AfcCloseFile(pSess, h) != 0) ok = 0;
    return ok;
}

static int g_libSortCol = 0;
static int g_libSortAsc = 1;

static int CompareDeviceTracks(const void *pa, const void *pb) {
    const DeviceTrack *a = (const DeviceTrack *)pa;
    const DeviceTrack *b = (const DeviceTrack *)pb;
    int cmp = 0;
    switch (g_libSortCol) {
    case 1:
        cmp = _stricmp(a->title, b->title);
        break;
    case 2:
        cmp = _stricmp(a->artist, b->artist);
        if (cmp == 0) cmp = _stricmp(a->album, b->album);
        if (cmp == 0) cmp = (a->trackNum - b->trackNum);
        break;
    case 3:
        cmp = _stricmp(a->album, b->album);
        if (cmp == 0) cmp = (a->trackNum - b->trackNum);
        if (cmp == 0) cmp = _stricmp(a->title, b->title);
        break;
    case 4:
        cmp = (a->durationMs < b->durationMs) ? -1 : ((a->durationMs > b->durationMs) ? 1 : 0);
        break;
    case 5:
        cmp = (a->fileSize < b->fileSize) ? -1 : ((a->fileSize > b->fileSize) ? 1 : 0);
        break;
    case 6:
        cmp = _stricmp(a->location, b->location);
        break;
    default:
        cmp = (a->item_pid < b->item_pid) ? -1 : ((a->item_pid > b->item_pid) ? 1 : 0);
        break;
    }
    if (cmp == 0) cmp = (a->item_pid < b->item_pid) ? -1 : ((a->item_pid > b->item_pid) ? 1 : 0);
    return g_libSortAsc ? cmp : -cmp;
}

typedef struct {
    long long *pids;
    char (*paths)[256];
    int count;
} DeleteDeviceJob;

DWORD WINAPI DeleteDeviceTracksWorker(LPVOID param) {
    DeleteDeviceJob *job = (DeleteDeviceJob *)param;
    if (!job) return 0;

    if (!g_deviceConnected || !g_currentDeviceId || g_isSyncing) {
        free(job->pids);
        free(job->paths);
        free(job);
        return 0;
    }

    SetSyncUiLocked(1);
    swprintf(g_statusText, 256, L"Deleting %d track%ls from iPhone...", job->count, job->count == 1 ? L"" : L"s");
    InvalidateRect(g_hMainWnd, NULL, FALSE);

    AppleSession sess;
    if (!Apple_StartSession(&sess, g_currentDeviceId, g_currentDeviceUdid)) {
        SetSyncUiLocked(0);
        free(job->pids);
        free(job->paths);
        free(job);
        MessageBoxW(g_hMainWnd, L"Failed to connect to iPhone via native AFC.", L"Delete Error", MB_ICONERROR);
        return 0;
    }

    Apple_PostNotification(&sess, "com.apple.itunes-mobdev.syncWillStart");
    Sleep(250);

    char delWal[MAX_PATH], delShm[MAX_PATH];
    snprintf(delWal, sizeof(delWal), "%s-wal", g_localDbPath);
    snprintf(delShm, sizeof(delShm), "%s-shm", g_localDbPath);
    DeleteFileA(delWal);
    DeleteFileA(delShm);

    if (!DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb", g_localDbPath)) {
        Apple_PostNotification(&sess, "com.apple.itunes-mobdev.syncDidFinish");
        Apple_StopSession(&sess);
        SetSyncUiLocked(0);
        free(job->pids);
        free(job->paths);
        free(job);
        MessageBoxW(g_hMainWnd, L"Failed to download MediaLibrary.sqlitedb.", L"Delete Error", MB_ICONERROR);
        return 0;
    }
    DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-wal", delWal);
    DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-shm", delShm);

    sqlite3 *db = NULL;
    if (pSqlOpen(g_localDbPath, &db) != 0 || !db) {
        Apple_PostNotification(&sess, "com.apple.itunes-mobdev.syncDidFinish");
        Apple_StopSession(&sess);
        SetSyncUiLocked(0);
        free(job->pids);
        free(job->paths);
        free(job);
        return 0;
    }

    pSqlExec(db, "PRAGMA wal_checkpoint(TRUNCATE);", NULL, NULL, NULL);
    pSqlExec(db, "BEGIN TRANSACTION;", NULL, NULL, NULL);

    long long maxRev = 0;
    sqlite3_stmt *sRev = NULL;
    if (pSqlPrepare(db, "SELECT COALESCE(MAX(revision), 0) FROM entity_revision;", -1, &sRev, NULL) == 0 && sRev) {
        if (pSqlStep(sRev) == 100) maxRev = pSqlColInt64(sRev, 0);
        pSqlFinalize(sRev);
    }

    int deletedCount = 0;
    for (int i = 0; i < job->count; i++) {
        if (job->paths[i][0]) {
            Apple_AfcRemovePath(&sess, job->paths[i]);
        }
        char sqlDel[1024];
        snprintf(sqlDel, sizeof(sqlDel),
            "DELETE FROM item_extra WHERE item_pid = %lld;"
            "DELETE FROM item_state WHERE item_pid = %lld;"
            "DELETE FROM item_playback WHERE item_pid = %lld;"
            "DELETE FROM item_stats WHERE item_pid = %lld;"
            "DELETE FROM item_store WHERE item_pid = %lld;"
            "DELETE FROM item_search WHERE item_pid = %lld;"
            "DELETE FROM item_video WHERE item_pid = %lld;"
            "DELETE FROM chapter WHERE item_pid = %lld;"
            "DELETE FROM lyrics WHERE item_pid = %lld;"
            "DELETE FROM container_item WHERE item_pid = %lld;"
            "DELETE FROM artwork_token WHERE entity_type = 0 AND entity_pid = %lld;"
            "DELETE FROM best_artwork_token WHERE entity_type = 0 AND entity_pid = %lld;"
            "DELETE FROM item WHERE item_pid = %lld;"
            "INSERT OR REPLACE INTO entity_revision (revision, entity_pid, class, deleted, revision_type) VALUES (%lld, %lld, 0, 1, 0);",
            job->pids[i], job->pids[i], job->pids[i], job->pids[i],
            job->pids[i], job->pids[i], job->pids[i], job->pids[i],
            job->pids[i], job->pids[i], job->pids[i], job->pids[i],
            job->pids[i], ++maxRev, job->pids[i]);
        if (pSqlExec(db, sqlDel, NULL, NULL, NULL) == 0) deletedCount++;
    }

    // Prune empty albums, orphaned artists, and invalid representative items
    pSqlExec(db,
        "DELETE FROM artwork_token WHERE entity_type = 4 AND entity_pid NOT IN (SELECT DISTINCT album_pid FROM item WHERE album_pid > 0);"
        "DELETE FROM best_artwork_token WHERE entity_type = 4 AND entity_pid NOT IN (SELECT DISTINCT album_pid FROM item WHERE album_pid > 0);"
        "DELETE FROM album WHERE album_pid NOT IN (SELECT DISTINCT album_pid FROM item WHERE album_pid > 0);"
        "DELETE FROM album_artist WHERE album_artist_pid NOT IN (SELECT DISTINCT album_artist_pid FROM item WHERE album_artist_pid > 0 UNION SELECT DISTINCT album_artist_pid FROM album WHERE album_artist_pid > 0);"
        "DELETE FROM item_artist WHERE item_artist_pid NOT IN (SELECT DISTINCT item_artist_pid FROM item WHERE item_artist_pid > 0);"
        "UPDATE album SET representative_item_pid = (SELECT item_pid FROM item WHERE item.album_pid = album.album_pid LIMIT 1) WHERE representative_item_pid NOT IN (SELECT item_pid FROM item);",
        NULL, NULL, NULL);

    RebuildSortMapAndOrders(db);

    long nowMac = (long)(time(NULL) - 978307200);
    char sqlProp[256];
    snprintf(sqlProp, sizeof(sqlProp), "UPDATE _MLDatabaseProperties SET value = '%ld.0' WHERE key = 'MPDateLastSynced';", nowMac);
    pSqlExec(db, sqlProp, NULL, NULL, NULL);

    pSqlExec(db, "COMMIT;", NULL, NULL, NULL);
    pSqlExec(db, "PRAGMA wal_checkpoint(TRUNCATE);", NULL, NULL, NULL);
    pSqlExec(db, "PRAGMA journal_mode=DELETE;", NULL, NULL, NULL);
    pSqlClose(db);

    int upOk = UploadAfcFile(&sess, g_localDbPath, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb");
    if (upOk) {
        Apple_AfcRemovePath(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-wal");
        Apple_AfcRemovePath(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-shm");
    }
    Apple_PostNotification(&sess, "com.apple.itunes-mobdev.syncDidFinish");
    Sleep(200);
    Apple_StopSession(&sess);

    free(job->pids);
    free(job->paths);
    free(job);

    SetSyncUiLocked(0);
    LoadLocalCachedLibrary();
    if (g_libSortCol != 0 || !g_libSortAsc) {
        qsort(g_deviceTracks, (size_t)g_deviceTrackCount, sizeof(DeviceTrack), CompareDeviceTracks);
    }
    PopulateListView();

    wchar_t libTitle[64];
    swprintf(libTitle, 64, L"🎵 Library (%d)", g_deviceTrackCount);
    TVITEMW tvi;
    memset(&tvi, 0, sizeof(tvi));
    tvi.hItem = g_hItemLibrary;
    tvi.mask = TVIF_TEXT;
    tvi.pszText = libTitle;
    SendMessageW(g_hSidebar, TVM_SETITEMW, 0, (LPARAM)&tvi);

    swprintf(g_statusText, 256, L"%ls %d track%ls deleted.", upOk ? L"Complete:" : L"Error:", deletedCount, deletedCount == 1 ? L"" : L"s");
    InvalidateRect(g_hMainWnd, NULL, FALSE);
    return 0;
}

void OnDeleteDeviceTracksClicked() {
    if (g_activeView != VIEW_DEVICE_LIBRARY || !g_deviceConnected || !g_currentDeviceId) return;
    if (g_isSyncing) {
        MessageBoxW(g_hMainWnd, L"A transfer or repair operation is currently in progress.", L"Busy", MB_ICONINFORMATION);
        return;
    }

    int selCount = ListView_GetSelectedCount(g_hListView);
    if (selCount <= 0) return;

    wchar_t confirm[512];
    swprintf(confirm, 512,
        L"Permanently delete %d selected track%ls from your iPhone?\n\n"
        L"The audio files will be removed from iPhone storage and MediaLibrary will be updated.",
        selCount, selCount == 1 ? L"" : L"s");
    if (MessageBoxW(g_hMainWnd, confirm, L"Delete from iPhone", MB_YESNO | MB_ICONWARNING) != IDYES) return;

    DeleteDeviceJob *job = (DeleteDeviceJob *)malloc(sizeof(DeleteDeviceJob));
    if (!job) return;
    job->pids = (long long *)malloc(sizeof(long long) * selCount);
    job->paths = (char (*)[256])calloc((size_t)selCount, 256);
    job->count = 0;
    if (!job->pids || !job->paths) {
        free(job->pids); free(job->paths); free(job);
        return;
    }

    int idx = -1;
    while ((idx = ListView_GetNextItem(g_hListView, idx, LVNI_SELECTED)) != -1 && job->count < selCount) {
        int origIdx = (int)LvGetParam(g_hListView, idx);
        if (origIdx < 0 || origIdx >= g_deviceTrackCount) continue;
        DeviceTrack *dt = &g_deviceTracks[origIdx];
        job->pids[job->count] = dt->item_pid;
        if (dt->location[0]) {
            snprintf(job->paths[job->count], 256, "/%s/%s", dt->remoteDir, dt->location);
        }
        job->count++;
    }
    if (job->count == 0) {
        free(job->pids); free(job->paths); free(job);
        return;
    }
    CreateThread(NULL, 0, DeleteDeviceTracksWorker, job, 0, NULL);
}

DWORD WINAPI RepairLibraryWorker(LPVOID param) {
    (void)param;
    if (g_isSyncing) return 0;
    SetSyncUiLocked(1);

    swprintf(g_statusText, 256, L"Connecting to iPhone for library repair...");
    InvalidateRect(g_hMainWnd, NULL, FALSE);

    AppleSession sess;
    if (!Apple_StartSession(&sess, g_currentDeviceId, g_currentDeviceUdid)) {
        swprintf(g_statusText, 256, L"Repair failed: Could not connect to device.");
        InvalidateRect(g_hMainWnd, NULL, FALSE);
        MessageBoxW(g_hMainWnd, L"Failed to connect to iPhone.\nPlease ensure device is connected and unlocked.", L"Repair Error", MB_ICONERROR);
        SetSyncUiLocked(0);
        return 0;
    }

    swprintf(g_statusText, 256, L"Downloading MediaLibrary from iPhone...");
    InvalidateRect(g_hMainWnd, NULL, FALSE);

    char tempDb[MAX_PATH], tempWal[MAX_PATH], tempShm[MAX_PATH];
    char tempPath[MAX_PATH] = {0};
    GetTempPathA(MAX_PATH, tempPath);
    snprintf(tempDb, sizeof(tempDb), "%sEyeChoons_Repair_%lu.db", tempPath, GetCurrentProcessId());
    snprintf(tempWal, sizeof(tempWal), "%s-wal", tempDb);
    snprintf(tempShm, sizeof(tempShm), "%s-shm", tempDb);

    DeleteFileA(tempDb);
    DeleteFileA(tempWal);
    DeleteFileA(tempShm);

    if (!DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb", tempDb)) {
        swprintf(g_statusText, 256, L"Repair failed: Could not read MediaLibrary.sqlitedb from iPhone.");
        InvalidateRect(g_hMainWnd, NULL, FALSE);
        Apple_StopSession(&sess);
        SetSyncUiLocked(0);
        return 0;
    }
    DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-wal", tempWal);
    DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-shm", tempShm);

    // Save timestamped safety backup
    char backupDir[MAX_PATH];
    GetAppDataBackupDir(backupDir, sizeof(backupDir));
    SYSTEMTIME st;
    GetLocalTime(&st);
    char backupPath[MAX_PATH];
    snprintf(backupPath, sizeof(backupPath), "%s\\MediaLibrary_Backup_%04d%02d%02d_%02d%02d%02d.sqlitedb",
             backupDir, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    CopyFileA(tempDb, backupPath, FALSE);

    swprintf(g_statusText, 256, L"Opening database and auditing physical files...");
    InvalidateRect(g_hMainWnd, NULL, FALSE);

    sqlite3 *db = NULL;
    if (pSqlOpen(tempDb, &db) != 0 || !db) {
        swprintf(g_statusText, 256, L"Repair failed: Could not open database.");
        InvalidateRect(g_hMainWnd, NULL, FALSE);
        Apple_StopSession(&sess);
        SetSyncUiLocked(0);
        return 0;
    }

    // Checkpoint WAL
    pSqlExec(db, "PRAGMA wal_checkpoint(TRUNCATE);", NULL, NULL, NULL);

    // Audit tracks
    const char *qAudit = 
        "SELECT item.item_pid, "
        "       album.album_pid, "
        "       base_location.path, "
        "       item_extra.location "
        "FROM item "
        "LEFT JOIN album ON item.album_pid = album.album_pid "
        "LEFT JOIN base_location ON item.base_location_id = base_location.base_location_id "
        "LEFT JOIN item_extra ON item.item_pid = item_extra.item_pid;";

    sqlite3_stmt *stmt = NULL;
    typedef struct {
        long long itemPid;
        long long albumPid;
        char remotePath[512];
        int fileExists;
    } RepTrack;

    RepTrack *repTracks = (RepTrack*)malloc(sizeof(RepTrack) * 16384);
    int repTrackCount = 0;

    if (pSqlPrepare(db, qAudit, -1, &stmt, NULL) == 0 && stmt) {
        while (pSqlStep(stmt) == 100 && repTrackCount < 16384) {
            RepTrack *t = &repTracks[repTrackCount++];
            t->itemPid = pSqlColInt64(stmt, 0);
            t->albumPid = pSqlColInt64(stmt, 1);
            const char *bpath = (const char*)pSqlColText(stmt, 2);
            const char *loc = (const char*)pSqlColText(stmt, 3);
            if (bpath && loc && loc[0]) {
                snprintf(t->remotePath, sizeof(t->remotePath), "/%s/%s", bpath, loc);
            } else {
                t->remotePath[0] = '\0';
            }
            t->fileExists = 0;
        }
        pSqlFinalize(stmt);
    }

    int verifiedFilesCount = 0;
    int ghostTracksCount = 0;

    for (int i = 0; i < repTrackCount; i++) {
        if (i % 50 == 0) {
            swprintf(g_statusText, 256, L"Auditing physical files: %d / %d...", i + 1, repTrackCount);
            InvalidateRect(g_hMainWnd, NULL, FALSE);
        }
        if (repTracks[i].remotePath[0] != '\0') {
            unsigned long long hChk = 0;
            if (Apple_AfcOpenFile(&sess, repTracks[i].remotePath, AFC_MODE_RDONLY, &hChk) == 0 && hChk) {
                Apple_AfcCloseFile(&sess, hChk);
                repTracks[i].fileExists = 1;
                verifiedFilesCount++;
            } else {
                repTracks[i].fileExists = 0;
                ghostTracksCount++;
            }
        } else {
            repTracks[i].fileExists = 0;
            ghostTracksCount++;
        }
    }

    swprintf(g_statusText, 256, L"Pruning ghost tracks and incomplete albums...");
    InvalidateRect(g_hMainWnd, NULL, FALSE);

    // Delete ghost tracks
    for (int i = 0; i < repTrackCount; i++) {
        if (!repTracks[i].fileExists) {
            char sqlDel[512];
            snprintf(sqlDel, sizeof(sqlDel),
                "DELETE FROM item_extra WHERE item_pid = %lld;"
                "DELETE FROM item_state WHERE item_pid = %lld;"
                "DELETE FROM item_playback WHERE item_pid = %lld;"
                "DELETE FROM item_stats WHERE item_pid = %lld;"
                "DELETE FROM item_store WHERE item_pid = %lld;"
                "DELETE FROM container_item WHERE item_pid = %lld;"
                "DELETE FROM item WHERE item_pid = %lld;"
                "DELETE FROM artwork_token WHERE entity_type = 0 AND entity_pid = %lld;",
                repTracks[i].itemPid, repTracks[i].itemPid, repTracks[i].itemPid, repTracks[i].itemPid,
                repTracks[i].itemPid, repTracks[i].itemPid, repTracks[i].itemPid, repTracks[i].itemPid);
            pSqlExec(db, sqlDel, NULL, NULL, NULL);
        }
    }

    // Delete empty albums
    pSqlExec(db,
        "DELETE FROM artwork_token WHERE entity_type = 4 AND entity_pid NOT IN (SELECT DISTINCT album_pid FROM item WHERE album_pid > 0);"
        "DELETE FROM album WHERE album_pid NOT IN (SELECT DISTINCT album_pid FROM item WHERE album_pid > 0);",
        NULL, NULL, NULL);

    // Delete orphaned artists & companion rows
    pSqlExec(db,
        "DELETE FROM album_artist WHERE album_artist_pid NOT IN (SELECT DISTINCT album_artist_pid FROM item WHERE album_artist_pid > 0 UNION SELECT DISTINCT album_artist_pid FROM album WHERE album_artist_pid > 0);"
        "DELETE FROM item_artist WHERE item_artist_pid NOT IN (SELECT DISTINCT item_artist_pid FROM item WHERE item_artist_pid > 0);"
        "DELETE FROM artwork_token WHERE (entity_type = 4 AND entity_pid NOT IN (SELECT album_pid FROM album)) OR (entity_type = 0 AND entity_pid NOT IN (SELECT item_pid FROM item));"
        "DELETE FROM best_artwork_token WHERE (entity_type = 4 AND entity_pid NOT IN (SELECT album_pid FROM album)) OR (entity_type = 0 AND entity_pid NOT IN (SELECT item_pid FROM item));"
        "DELETE FROM item_store WHERE item_pid NOT IN (SELECT item_pid FROM item);"
        "DELETE FROM item_search WHERE item_pid NOT IN (SELECT item_pid FROM item);"
        "DELETE FROM item_video WHERE item_pid NOT IN (SELECT item_pid FROM item);"
        "DELETE FROM chapter WHERE item_pid NOT IN (SELECT item_pid FROM item);"
        "DELETE FROM lyrics WHERE item_pid NOT IN (SELECT item_pid FROM item);",
        NULL, NULL, NULL);

    swprintf(g_statusText, 256, L"Normalizing metadata, sort fields, and playback counters...");
    InvalidateRect(g_hMainWnd, NULL, FALSE);

    // Fix item_playback duration, sample_rate, format
    pSqlExec(db,
        "UPDATE item_playback "
        "SET sample_rate = 44100.0, "
        "    audio_format = 301, "
        "    bit_rate = CASE WHEN bit_rate = 0 THEN 320 ELSE bit_rate END, "
        "    gapless_heuristic_info = 1, "
        "    gapless_encoding_delay = 528, "
        "    gapless_encoding_drain = 2287, "
        "    duration = CAST((SELECT total_time_ms FROM item_extra WHERE item_extra.item_pid = item_playback.item_pid) * 44.1 AS INTEGER) "
        "WHERE duration = 0 OR duration IS NULL OR sample_rate = 0 OR sample_rate IS NULL;", NULL, NULL, NULL);

    pSqlExec(db,
        "UPDATE item_playback "
        "SET gapless_last_frame_resynch = CASE WHEN duration > 1000000 THEN duration - 1000000 ELSE 0 END "
        "WHERE gapless_last_frame_resynch = 0 AND duration > 0;", NULL, NULL, NULL);

    // Normalize visibility and state flags
    pSqlExec(db, "UPDATE item SET media_type = 8, in_my_library = 1, keep_local = 1, keep_local_status = 2;", NULL, NULL, NULL);
    pSqlExec(db,
        "UPDATE item_state SET "
        "    is_valid_content_type = 1, "
        "    is_placeholder = 0, "
        "    is_library_added = 1, "
        "    keep_local_enable_state = 1, "
        "    keep_local_managed_status = 2, "
        "    has_non_purgeable_asset = 1, "
        "    media_type = 8;", NULL, NULL, NULL);
    pSqlExec(db, "UPDATE item_extra SET media_kind = 1, is_user_disabled = 0;", NULL, NULL, NULL);

    // Fix invalid album representative items
    pSqlExec(db,
        "UPDATE album "
        "SET representative_item_pid = (SELECT item_pid FROM item WHERE item.album_pid = album.album_pid LIMIT 1) "
        "WHERE representative_item_pid NOT IN (SELECT item_pid FROM item);", NULL, NULL, NULL);

    swprintf(g_statusText, 256, L"Rebuilding alphabetical sort map and section indexes...");
    InvalidateRect(g_hMainWnd, NULL, FALSE);

    pSqlExec(db, "BEGIN TRANSACTION;", NULL, NULL, NULL);
    RebuildSortMapAndOrders(db);

    long long repMaxRev = 0;
    sqlite3_stmt *sRepRev = NULL;
    if (pSqlPrepare(db, "SELECT COALESCE(MAX(revision), 0) FROM entity_revision;", -1, &sRepRev, NULL) == 0 && sRepRev) {
        if (pSqlStep(sRepRev) == 100) repMaxRev = pSqlColInt64(sRepRev, 0);
        pSqlFinalize(sRepRev);
    }
    sqlite3_stmt *sAlbRev = NULL;
    if (pSqlPrepare(db, "SELECT album_pid FROM album;", -1, &sAlbRev, NULL) == 0 && sAlbRev) {
        while (pSqlStep(sAlbRev) == 100) {
            long long apid = pSqlColInt64(sAlbRev, 0);
            char sqlR[256];
            snprintf(sqlR, sizeof(sqlR), "INSERT OR REPLACE INTO entity_revision (revision, entity_pid, class, deleted, revision_type) VALUES (%lld, %lld, 4, 0, 1);", ++repMaxRev, apid);
            pSqlExec(db, sqlR, NULL, NULL, NULL);
        }
        pSqlFinalize(sAlbRev);
    }
    long repNowMac = (long)(time(NULL) - 978307200);
    char sqlRepProp[256];
    snprintf(sqlRepProp, sizeof(sqlRepProp), "UPDATE _MLDatabaseProperties SET value = '%ld.0' WHERE key = 'MPDateLastSynced';", repNowMac);
    pSqlExec(db, sqlRepProp, NULL, NULL, NULL);

    pSqlExec(db, "COMMIT;", NULL, NULL, NULL);

    swprintf(g_statusText, 256, L"Compacting database and vacuuming...");
    InvalidateRect(g_hMainWnd, NULL, FALSE);

    pSqlExec(db, "PRAGMA journal_mode = DELETE;", NULL, NULL, NULL);
    pSqlExec(db, "VACUUM;", NULL, NULL, NULL);
    pSqlClose(db);
    free(repTracks);

    swprintf(g_statusText, 256, L"Uploading repaired database to iPhone...");
    InvalidateRect(g_hMainWnd, NULL, FALSE);

    Apple_PostNotification(&sess, "com.apple.itunes-mobdev.syncWillStart");
    Sleep(200);

    int upOk = UploadAfcFile(&sess, tempDb, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb");
    if (upOk) {
        Apple_AfcRemovePath(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-wal");
        Apple_AfcRemovePath(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-shm");
        Apple_PostNotification(&sess, "com.apple.itunes-mobdev.syncDidFinish");
        Sleep(300);
        swprintf(g_statusText, 256, L"Library repair complete. %d tracks verified.", verifiedFilesCount);
    } else {
        swprintf(g_statusText, 256, L"Error: Failed to upload repaired database.");
    }

    Apple_StopSession(&sess);
    DeleteFileA(tempDb);
    DeleteFileA(tempWal);
    DeleteFileA(tempShm);

    // Reload UI
    LoadDeviceLibrary();
    PopulateListView();

    SetSyncUiLocked(0);
    InvalidateRect(g_hMainWnd, NULL, FALSE);

    wchar_t summaryMsg[1024];
    swprintf(summaryMsg, 1024,
        L"Comprehensive Library Repair Complete!\n\n"
        L"• Verified Physical Tracks: %d\n"
        L"• Ghost Tracks Removed: %d\n"
        L"• Alphabetical Sort Map & Section Indexes: Rebuilt\n"
        L"• Playback Durations & Visibility Flags: Restored\n"
        L"• Database VACUUM: Finished\n\n"
        L"Safety backup created at:\n%hs",
        verifiedFilesCount, ghostTracksCount, backupPath);

    MessageBoxW(g_hMainWnd, summaryMsg, L"Library Repair Finished", MB_ICONINFORMATION);
    return 0;
}

void OnRepairLibraryClicked() {
    if (!g_deviceConnected || !g_currentDeviceId) {
        MessageBoxW(g_hMainWnd, L"Please connect your iPhone via USB first.", L"iPhone Not Connected", MB_ICONWARNING);
        return;
    }
    if (g_isSyncing) {
        MessageBoxW(g_hMainWnd, L"A transfer or sync operation is currently in progress.", L"Busy", MB_ICONINFORMATION);
        return;
    }
    int res = MessageBoxW(g_hMainWnd, 
        L"The Comprehensive Library Repair will perform the following actions:\n\n"
        L"1. Verify every physical audio file on iPhone storage against the database.\n"
        L"2. Prune ghost tracks, orphaned rows, and empty album shells.\n"
        L"3. Rebuild the global alphabetical sort_map and A-Z/# section indexes.\n"
        L"4. Normalize playback durations and Apple Music visibility flags.\n"
        L"5. Compact, vacuum, and reload MediaLibrary without rebooting your phone.\n\n"
        L"A safety backup of your database will be created before any changes.\n\n"
        L"Do you want to proceed with the repair?",
        L"Repair iPhone Music Library", MB_YESNO | MB_ICONQUESTION);
    if (res == IDYES) {
        CreateThread(NULL, 0, RepairLibraryWorker, NULL, 0, NULL);
    }
}

#define IDC_OPT_SORTREGIME 3001
#define IDC_OPT_OVERRIDES  3002
#define IDC_OPT_TRANSCODE  3003
#define IDC_OPT_APPLYSORT  3004
#define IDC_OPT_LOADDB     3005
#define IDC_OPT_REENCODE   3006

static void BumpEntityRevisionsForTable(sqlite3 *db, const char *selectSql, int classId, long long *ioMaxRev) {
    if (!pSqlPrepare || !pSqlExec) return;
    sqlite3_stmt *st = NULL;
    if (pSqlPrepare(db, selectSql, -1, &st, NULL) == 0 && st) {
        while (pSqlStep(st) == 100) {
            long long pid = pSqlColInt64(st, 0);
            char sqlR[256];
            snprintf(sqlR, sizeof(sqlR), "INSERT OR REPLACE INTO entity_revision (revision, entity_pid, class, deleted, revision_type) VALUES (%lld, %lld, %d, 0, 1);", ++(*ioMaxRev), pid, classId);
            pSqlExec(db, sqlR, NULL, NULL, NULL);
        }
        pSqlFinalize(st);
    }
}

DWORD WINAPI ApplySortRegimeWorker(LPVOID param) {
    (void)param;
    if (!g_deviceConnected || !g_currentDeviceId) {
        MessageBoxW(g_hMainWnd, L"Please connect your iPhone via USB first.", L"iPhone Not Connected", MB_ICONWARNING);
        return 0;
    }
    if (!pSqlOpen || !pSqlPrepare || !pSqlStep || !pSqlExec || !pSqlFinalize) {
        MessageBoxW(g_hMainWnd, L"Database engine (winsqlite3.dll) is unavailable.", L"Database Error", MB_ICONERROR);
        return 0;
    }

    SetSyncUiLocked(1);
    swprintf(g_statusText, 256, L"Applying custom sort rules to iPhone...");
    InvalidateRect(g_hMainWnd, NULL, FALSE);

    AppleSession sess;
    if (!Apple_StartSession(&sess, g_currentDeviceId, g_currentDeviceUdid)) {
        swprintf(g_statusText, 256, L"Sort update failed: Could not connect to device.");
        InvalidateRect(g_hMainWnd, NULL, FALSE);
        MessageBoxW(g_hMainWnd, L"Failed to connect to iPhone.\nPlease ensure device is connected and unlocked.", L"Sort Error", MB_ICONERROR);
        SetSyncUiLocked(0);
        return 0;
    }

    char tempPath[MAX_PATH] = {0}, tempDb[MAX_PATH], tempWal[MAX_PATH], tempShm[MAX_PATH];
    GetTempPathA(MAX_PATH, tempPath);
    snprintf(tempDb, sizeof(tempDb), "%sEyeChoons_Sort_%lu.db", tempPath, GetCurrentProcessId());
    snprintf(tempWal, sizeof(tempWal), "%s-wal", tempDb);
    snprintf(tempShm, sizeof(tempShm), "%s-shm", tempDb);
    DeleteFileA(tempDb);
    DeleteFileA(tempWal);
    DeleteFileA(tempShm);

    if (!DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb", tempDb)) {
        swprintf(g_statusText, 256, L"Sort update failed: Could not read MediaLibrary.sqlitedb.");
        InvalidateRect(g_hMainWnd, NULL, FALSE);
        Apple_StopSession(&sess);
        SetSyncUiLocked(0);
        return 0;
    }
    DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-wal", tempWal);
    DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-shm", tempShm);

    // Safety backup before modifying DB
    char backupDir[MAX_PATH];
    GetAppDataBackupDir(backupDir, sizeof(backupDir));
    SYSTEMTIME st;
    GetLocalTime(&st);
    char backupPath[MAX_PATH];
    snprintf(backupPath, sizeof(backupPath), "%s\\MediaLibrary_SortBackup_%04d%02d%02d_%02d%02d%02d.sqlitedb",
             backupDir, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    CopyFileA(tempDb, backupPath, FALSE);

    sqlite3 *db = NULL;
    if (pSqlOpen(tempDb, &db) != 0 || !db) {
        swprintf(g_statusText, 256, L"Sort update failed: Could not open database.");
        InvalidateRect(g_hMainWnd, NULL, FALSE);
        Apple_StopSession(&sess);
        SetSyncUiLocked(0);
        return 0;
    }

    pSqlExec(db, "PRAGMA wal_checkpoint(TRUNCATE);", NULL, NULL, NULL);
    pSqlExec(db, "BEGIN TRANSACTION;", NULL, NULL, NULL);

    int sortMapEntries = RebuildSortMapAndOrders(db);

    long long maxRev = 0;
    sqlite3_stmt *sRev = NULL;
    if (pSqlPrepare(db, "SELECT COALESCE(MAX(revision), 0) FROM entity_revision;", -1, &sRev, NULL) == 0 && sRev) {
        if (pSqlStep(sRev) == 100) maxRev = pSqlColInt64(sRev, 0);
        pSqlFinalize(sRev);
    }
    BumpEntityRevisionsForTable(db, "SELECT album_pid FROM album;", 4, &maxRev);
    BumpEntityRevisionsForTable(db, "SELECT album_artist_pid FROM album_artist;", 7, &maxRev);

    long nowMac = (long)(time(NULL) - 978307200);
    char sqlProp[256];
    snprintf(sqlProp, sizeof(sqlProp), "UPDATE _MLDatabaseProperties SET value = '%ld.0' WHERE key = 'MPDateLastSynced';", nowMac);
    pSqlExec(db, sqlProp, NULL, NULL, NULL);
    pSqlExec(db, "COMMIT;", NULL, NULL, NULL);

    pSqlExec(db, "PRAGMA journal_mode = DELETE;", NULL, NULL, NULL);
    pSqlExec(db, "VACUUM;", NULL, NULL, NULL);
    pSqlClose(db);

    swprintf(g_statusText, 256, L"Uploading updated sort index to iPhone...");
    InvalidateRect(g_hMainWnd, NULL, FALSE);

    Apple_PostNotification(&sess, "com.apple.itunes-mobdev.syncWillStart");
    Sleep(200);

    int upOk = UploadAfcFile(&sess, tempDb, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb");
    if (upOk) {
        Apple_AfcRemovePath(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-wal");
        Apple_AfcRemovePath(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-shm");
        Apple_PostNotification(&sess, "com.apple.itunes-mobdev.syncDidFinish");
        Sleep(300);
        swprintf(g_statusText, 256, L"Custom sorting applied (%d sort_map entries).", sortMapEntries);
    } else {
        swprintf(g_statusText, 256, L"Error: Failed to upload updated database.");
    }

    Apple_StopSession(&sess);
    DeleteFileA(tempDb);
    DeleteFileA(tempWal);
    DeleteFileA(tempShm);

    LoadDeviceLibrary();
    PopulateListView();
    SetSyncUiLocked(0);
    InvalidateRect(g_hMainWnd, NULL, FALSE);

    if (upOk) {
        wchar_t msg[512];
        swprintf(msg, 512,
            L"Custom sorting rules applied to iPhone!\n\n"
            L"• Updated sort_map entries: %d\n"
            L"• Custom override rules active: %d\n\n"
            L"Re-open Apple Music or wait a moment for the library index to refresh.",
            sortMapEntries, g_sortOverrideCount);
        MessageBoxW(g_hMainWnd, msg, L"Sorting Updated", MB_ICONINFORMATION);
    } else {
        MessageBoxW(g_hMainWnd, L"Failed to upload updated database to iPhone.", L"Sort Error", MB_ICONERROR);
    }
    return 0;
}

#define REENC_PENDING_DL  0
#define REENC_DOWNLOADED  1
#define REENC_TRANSCODING 2
#define REENC_READY_UL    3
#define REENC_SKIPPED     4
#define REENC_DONE        5

typedef struct {
    long long itemPid;
    char title[256];
    char artist[256];
    char origLocation[64];
    char remoteDir[64];
    char origRemotePath[256];
    char newLocation[64];
    char newRemotePath[256];
    char localSrcA[MAX_PATH];
    char localDstA[MAX_PATH];
    long long origSize;
    long long newSize;
    long long durationMs;
    int audioFormat;
    int bitRate;
    int isLossless;
    int converted;
    volatile LONG pipeState;
} ReencodeCand;

typedef struct {
    ReencodeCand *cands;
    int candCount;
    int targetKbps;
    int allDownloaded;
    int stop;
    int activeWorkers;
    CRITICAL_SECTION cs;
} ReencodeTxPool;

static DWORD WINAPI ReencodeTxWorkerThread(LPVOID param) {
    ReencodeTxPool *pool = (ReencodeTxPool *)param;
    if (!pool) return 0;

    HRESULT hrCo = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    int didCoInit = SUCCEEDED(hrCo);
    HRESULT hrMf = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
    int didMf = SUCCEEDED(hrMf);

    while (didMf) {
        int claimIdx = -1;

        EnterCriticalSection(&pool->cs);
        if (pool->stop) {
            LeaveCriticalSection(&pool->cs);
            break;
        }
        for (int i = 0; i < pool->candCount; i++) {
            if (pool->cands[i].pipeState == REENC_DOWNLOADED) {
                pool->cands[i].pipeState = REENC_TRANSCODING;
                claimIdx = i;
                break;
            }
        }
        int doneWait = (claimIdx < 0 && pool->allDownloaded);
        LeaveCriticalSection(&pool->cs);

        if (doneWait) break;
        if (claimIdx < 0) {
            Sleep(10);
            continue;
        }

        ReencodeCand *c = &pool->cands[claimIdx];
        wchar_t wSrc[MAX_PATH], wDst[MAX_PATH];
        MultiByteToWideChar(CP_ACP, 0, c->localSrcA, -1, wSrc, MAX_PATH);
        MultiByteToWideChar(CP_ACP, 0, c->localDstA, -1, wDst, MAX_PATH);

        int txOk = MFTranscodeToM4ACore(wSrc, wDst, (UINT32)(pool->targetKbps * 1000));
        DeleteFileA(c->localSrcA);

        long long dstSize = 0;
        WIN32_FILE_ATTRIBUTE_DATA fadDst;
        if (txOk && GetFileAttributesExA(c->localDstA, GetFileExInfoStandard, &fadDst)) {
            dstSize = (long long)(((unsigned long long)fadDst.nFileSizeHigh << 32) | fadDst.nFileSizeLow);
        }

        int keep = (txOk && dstSize > 1024 && (c->isLossless || c->origSize <= 0 || dstSize < c->origSize));
        EnterCriticalSection(&pool->cs);
        if (keep) {
            c->newSize = dstSize;
            c->pipeState = REENC_READY_UL;
        } else {
            DeleteFileA(c->localDstA);
            c->pipeState = REENC_SKIPPED;
        }
        LeaveCriticalSection(&pool->cs);
    }

    EnterCriticalSection(&pool->cs);
    pool->activeWorkers--;
    LeaveCriticalSection(&pool->cs);

    if (didMf) MFShutdown();
    if (didCoInit) CoUninitialize();
    return 0;
}

typedef struct {
    long long *pids;
    int selectedCount;
    TranscodeMode mode;
} ReencodeJob;

static int ApplyReencodeDbUpdates(sqlite3 *db, const ReencodeCand *cands, int candCount, int targetKbps, long nowMac) {
    if (!db || !cands || !pSqlPrepare || !pSqlStep || !pSqlFinalize || !pSqlBindText || !pSqlBindInt64 || !pSqlExec) return 0;

    long long maxRev = 0;
    sqlite3_stmt *sRev = NULL;
    if (pSqlPrepare(db, "SELECT COALESCE(MAX(revision), 0) FROM entity_revision;", -1, &sRev, NULL) == 0 && sRev) {
        if (pSqlStep(sRev) == 100) maxRev = pSqlColInt64(sRev, 0);
        pSqlFinalize(sRev);
    }

    sqlite3_stmt *upExtra = NULL, *upState = NULL, *upPlayback = NULL, *insRev = NULL;
    pSqlPrepare(db, "UPDATE item_extra SET location = ?1, file_size = ?2, location_kind_id = 12, date_modified = ?3 WHERE item_pid = ?4;", -1, &upExtra, NULL);
    pSqlPrepare(db, "UPDATE item_state SET location = ?1 WHERE item_pid = ?2;", -1, &upState, NULL);
    pSqlPrepare(db, "UPDATE item_playback SET audio_format = 502, bit_rate = ?1, codec_type = 0, codec_subtype = 0 WHERE item_pid = ?2;", -1, &upPlayback, NULL);
    pSqlPrepare(db, "INSERT OR REPLACE INTO entity_revision (revision, entity_pid, class, deleted, revision_type) VALUES (?1, ?2, 0, 0, 1);", -1, &insRev, NULL);

    int updated = 0;
    for (int i = 0; i < candCount; i++) {
        if (!cands[i].converted) continue;
        if (upExtra) {
            pSqlBindText(upExtra, 1, cands[i].newLocation, -1, SQLITE_TRANSIENT_CB);
            pSqlBindInt64(upExtra, 2, cands[i].newSize);
            pSqlBindInt64(upExtra, 3, (long long)nowMac);
            pSqlBindInt64(upExtra, 4, cands[i].itemPid);
            pSqlStep(upExtra);
            if (pSqlReset) pSqlReset(upExtra);
        }
        if (upState) {
            pSqlBindText(upState, 1, cands[i].newLocation, -1, SQLITE_TRANSIENT_CB);
            pSqlBindInt64(upState, 2, cands[i].itemPid);
            pSqlStep(upState);
            if (pSqlReset) pSqlReset(upState);
        }
        if (upPlayback) {
            pSqlBindInt64(upPlayback, 1, (long long)targetKbps);
            pSqlBindInt64(upPlayback, 2, cands[i].itemPid);
            pSqlStep(upPlayback);
            if (pSqlReset) pSqlReset(upPlayback);
        }
        if (insRev) {
            pSqlBindInt64(insRev, 1, ++maxRev);
            pSqlBindInt64(insRev, 2, cands[i].itemPid);
            pSqlStep(insRev);
            if (pSqlReset) pSqlReset(insRev);
        }
        updated++;
    }

    if (upExtra) pSqlFinalize(upExtra);
    if (upState) pSqlFinalize(upState);
    if (upPlayback) pSqlFinalize(upPlayback);
    if (insRev) pSqlFinalize(insRev);

    char sqlProp[256];
    snprintf(sqlProp, sizeof(sqlProp), "UPDATE _MLDatabaseProperties SET value = '%ld.0' WHERE key = 'MPDateLastSynced';", nowMac);
    pSqlExec(db, sqlProp, NULL, NULL, NULL);
    return updated;
}

static int IsPidInReencodeJob(const ReencodeJob *job, long long pid) {
    if (!job || job->selectedCount <= 0 || !job->pids) return 1;
    for (int i = 0; i < job->selectedCount; i++) {
        if (job->pids[i] == pid) return 1;
    }
    return 0;
}

DWORD WINAPI ReencodeLibraryWorker(LPVOID param) {
    ReencodeJob *job = (ReencodeJob *)param;
    if (!job) return 0;

    int targetKbps = 192, cutoffKbps = 220;
    if (!GetTranscodeModeParams(job->mode, &targetKbps, &cutoffKbps) || !g_deviceConnected || !g_currentDeviceId) {
        free(job->pids);
        free(job);
        return 0;
    }
    if (!pSqlOpen || !pSqlPrepare || !pSqlStep || !pSqlFinalize || !pSqlExec) {
        MessageBoxW(g_hMainWnd, L"Database engine (winsqlite3.dll) is unavailable.", L"Database Error", MB_ICONERROR);
        free(job->pids);
        free(job);
        return 0;
    }

    SetSyncUiLocked(1);
    swprintf(g_statusText, 256, L"Scanning iPhone library for tracks above %d kbps...", cutoffKbps);
    InvalidateRect(g_hMainWnd, NULL, FALSE);

    AppleSession sess;
    if (!Apple_StartSession(&sess, g_currentDeviceId, g_currentDeviceUdid)) {
        swprintf(g_statusText, 256, L"Re-encode failed: Could not connect to iPhone.");
        InvalidateRect(g_hMainWnd, NULL, FALSE);
        MessageBoxW(g_hMainWnd, L"Failed to connect to iPhone.\nPlease ensure device is connected and unlocked.", L"Connection Error", MB_ICONERROR);
        free(job->pids);
        free(job);
        SetSyncUiLocked(0);
        return 0;
    }

    char tempPath[MAX_PATH] = {0}, tempDb[MAX_PATH], tempWal[MAX_PATH], tempShm[MAX_PATH];
    GetTempPathA(MAX_PATH, tempPath);
    snprintf(tempDb, sizeof(tempDb), "%sEyeChoons_Reenc_%lu.db", tempPath, GetCurrentProcessId());
    snprintf(tempWal, sizeof(tempWal), "%s-wal", tempDb);
    snprintf(tempShm, sizeof(tempShm), "%s-shm", tempDb);
    DeleteFileA(tempDb);
    DeleteFileA(tempWal);
    DeleteFileA(tempShm);

    if (!DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb", tempDb)) {
        swprintf(g_statusText, 256, L"Re-encode failed: Could not read MediaLibrary.sqlitedb.");
        InvalidateRect(g_hMainWnd, NULL, FALSE);
        Apple_StopSession(&sess);
        free(job->pids);
        free(job);
        SetSyncUiLocked(0);
        return 0;
    }
    DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-wal", tempWal);
    DownloadAfcFile(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-shm", tempShm);

    // Safety backup before modifying DB or audio files
    char backupDir[MAX_PATH];
    GetAppDataBackupDir(backupDir, sizeof(backupDir));
    SYSTEMTIME stTime;
    GetLocalTime(&stTime);
    char backupPath[MAX_PATH];
    snprintf(backupPath, sizeof(backupPath), "%s\\MediaLibrary_ReencBackup_%04d%02d%02d_%02d%02d%02d.sqlitedb",
             backupDir, stTime.wYear, stTime.wMonth, stTime.wDay, stTime.wHour, stTime.wMinute, stTime.wSecond);
    CopyFileA(tempDb, backupPath, FALSE);

    sqlite3 *db = NULL;
    if (pSqlOpen(tempDb, &db) != 0 || !db) {
        swprintf(g_statusText, 256, L"Re-encode failed: Could not open MediaLibrary database.");
        InvalidateRect(g_hMainWnd, NULL, FALSE);
        Apple_StopSession(&sess);
        DeleteFileA(tempDb); DeleteFileA(tempWal); DeleteFileA(tempShm);
        free(job->pids); free(job);
        SetSyncUiLocked(0);
        return 0;
    }
    pSqlExec(db, "PRAGMA wal_checkpoint(TRUNCATE);", NULL, NULL, NULL);

    int cap = 256, candCount = 0;
    ReencodeCand *cands = (ReencodeCand *)calloc((size_t)cap, sizeof(ReencodeCand));
    const char *qScan =
        "SELECT i.item_pid, "
        "       COALESCE(ie.title, 'Unknown Title'), "
        "       COALESCE(ia.item_artist, 'Unknown Artist'), "
        "       COALESCE(ie.location, ''), "
        "       COALESCE(bl.path, 'iTunes_Control/Music/F00'), "
        "       COALESCE(ie.file_size, 0), "
        "       COALESCE(ie.total_time_ms, 0), "
        "       COALESCE(ip.audio_format, 0), "
        "       COALESCE(ip.bit_rate, 0) "
        "FROM item i "
        "JOIN item_extra ie ON i.item_pid = ie.item_pid "
        "LEFT JOIN item_artist ia ON i.item_artist_pid = ia.item_artist_pid "
        "LEFT JOIN item_playback ip ON i.item_pid = ip.item_pid "
        "LEFT JOIN base_location bl ON i.base_location_id = bl.base_location_id;";

    sqlite3_stmt *stmt = NULL;
    if (cands && pSqlPrepare(db, qScan, -1, &stmt, NULL) == 0 && stmt) {
        while (pSqlStep(stmt) == 100) {
            long long pid = pSqlColInt64(stmt, 0);
            if (!IsPidInReencodeJob(job, pid)) continue;
            const char *title = (const char *)pSqlColText(stmt, 1);
            const char *artist = (const char *)pSqlColText(stmt, 2);
            const char *loc = (const char *)pSqlColText(stmt, 3);
            const char *dir = (const char *)pSqlColText(stmt, 4);
            long long fSize = pSqlColInt64(stmt, 5);
            long long durMs = pSqlColInt64(stmt, 6);
            int afmt = (int)pSqlColInt64(stmt, 7);
            int br = (int)pSqlColInt64(stmt, 8);
            int dummyKbps = 0, isLossless = 0;

            if (!ShouldReencodeDeviceTrack(loc, afmt, fSize, durMs, br, job->mode, &dummyKbps, &isLossless)) {
                continue;
            }
            if (candCount >= cap) {
                int newCap = cap * 2;
                ReencodeCand *grown = (ReencodeCand *)realloc(cands, sizeof(ReencodeCand) * (size_t)newCap);
                if (!grown) break;
                memset(grown + cap, 0, sizeof(ReencodeCand) * (size_t)(newCap - cap));
                cands = grown;
                cap = newCap;
            }
            ReencodeCand *c = &cands[candCount++];
            c->itemPid = pid;
            snprintf(c->title, sizeof(c->title), "%s", title ? title : "");
            snprintf(c->artist, sizeof(c->artist), "%s", artist ? artist : "");
            snprintf(c->origLocation, sizeof(c->origLocation), "%s", loc ? loc : "");
            snprintf(c->remoteDir, sizeof(c->remoteDir), "%s", dir ? dir : "iTunes_Control/Music/F00");
            snprintf(c->origRemotePath, sizeof(c->origRemotePath), "/%s/%s", c->remoteDir, c->origLocation);
            c->origSize = fSize;
            c->durationMs = durMs;
            c->audioFormat = afmt;
            c->bitRate = br;
            c->isLossless = isLossless;
        }
        pSqlFinalize(stmt);
    }

    if (candCount == 0) {
        pSqlClose(db);
        Apple_StopSession(&sess);
        DeleteFileA(tempDb); DeleteFileA(tempWal); DeleteFileA(tempShm);
        free(cands);
        free(job->pids);
        free(job);
        SetSyncUiLocked(0);
        swprintf(g_statusText, 256, L"No qualifying tracks exceeded the AAC %d kbps cutoff.", targetKbps);
        InvalidateRect(g_hMainWnd, NULL, FALSE);
        wchar_t msgEmpty[256];
        swprintf(msgEmpty, 256, L"No tracks in the selected scope are lossless or above %d kbps.\nYour library is already compact!", cutoffKbps);
        MessageBoxW(g_hMainWnd, msgEmpty, L"Library Already Optimized", MB_ICONINFORMATION);
        return 0;
    }

    srand((unsigned int)(time(NULL) ^ GetTickCount()));
    int convertedCount = 0;
    int skippedCount = 0;
    long long bytesBefore = 0;
    long long bytesAfter = 0;

    DWORD procId = GetCurrentProcessId();
    for (int i = 0; i < candCount; i++) {
        const char *dot = strrchr(cands[i].origLocation, '.');
        const char *srcExt = (dot && strlen(dot) < 12) ? dot : ".mp3";
        snprintf(cands[i].localSrcA, sizeof(cands[i].localSrcA), "%sEyeChoons_rsrc_%lu_%d%s", tempPath, procId, i, srcExt);
        snprintf(cands[i].localDstA, sizeof(cands[i].localDstA), "%sEyeChoons_rdst_%lu_%d.m4a", tempPath, procId, i);
        DeleteFileA(cands[i].localSrcA);
        DeleteFileA(cands[i].localDstA);
        cands[i].pipeState = REENC_PENDING_DL;
    }

    ReencodeTxPool txPool;
    memset(&txPool, 0, sizeof(txPool));
    txPool.cands = cands;
    txPool.candCount = candCount;
    txPool.targetKbps = targetKbps;
    InitializeCriticalSection(&txPool.cs);

    int wantWorkers = GetOptimalTranscodeWorkers(candCount);
    int maxInFlight = wantWorkers * 2;
    HANDLE hWorkers[8] = {0};
    int nWorkers = 0;
    txPool.activeWorkers = wantWorkers;
    for (int w = 0; w < wantWorkers; w++) {
        hWorkers[nWorkers] = CreateThread(NULL, 0, ReencodeTxWorkerThread, &txPool, 0, NULL);
        if (hWorkers[nWorkers]) {
            nWorkers++;
        } else {
            EnterCriticalSection(&txPool.cs);
            txPool.activeWorkers--;
            LeaveCriticalSection(&txPool.cs);
        }
    }

    int nextDlIdx = 0;
    int resolvedCount = 0;
    while (resolvedCount < candCount) {
        int ulIdx = -1;
        int inFlight = 0;
        int workersLeft = 0;

        EnterCriticalSection(&txPool.cs);
        for (int j = 0; j < candCount; j++) {
            LONG st = cands[j].pipeState;
            if (st == REENC_SKIPPED) {
                cands[j].pipeState = REENC_DONE;
                skippedCount++;
                resolvedCount++;
            } else if (st == REENC_READY_UL && ulIdx < 0) {
                ulIdx = j;
            }
            if (st == REENC_DOWNLOADED || st == REENC_TRANSCODING || st == REENC_READY_UL) {
                inFlight++;
            }
        }
        workersLeft = txPool.activeWorkers;
        LeaveCriticalSection(&txPool.cs);

        if (ulIdx >= 0) {
            ReencodeCand *c = &cands[ulIdx];
            char randChars[5] = {0};
            for (int attempt = 0; attempt < 8; attempt++) {
                for (int k = 0; k < 4; ++k) randChars[k] = 'A' + (rand() % 26);
                snprintf(c->newLocation, sizeof(c->newLocation), "%s.m4a", randChars);
                if (_stricmp(c->newLocation, c->origLocation) != 0) break;
            }
            snprintf(c->newRemotePath, sizeof(c->newRemotePath), "/%s/%s", c->remoteDir, c->newLocation);

            int uploaded = UploadAfcFile(&sess, c->localDstA, c->newRemotePath);
            DeleteFileA(c->localDstA);
            if (uploaded) {
                c->converted = 1;
                convertedCount++;
                bytesBefore += c->origSize;
                bytesAfter += c->newSize;
            } else {
                Apple_AfcRemovePath(&sess, c->newRemotePath);
                skippedCount++;
            }

            EnterCriticalSection(&txPool.cs);
            c->pipeState = REENC_DONE;
            LeaveCriticalSection(&txPool.cs);
            resolvedCount++;

            double savedMb = (double)(bytesBefore - bytesAfter) / (1024.0 * 1024.0);
            if (savedMb < 0.0) savedMb = 0.0;
            swprintf(g_statusText, 256, L"Re-encoding (%dx parallel) %d/%d AAC %dk | Reclaimed %.1f MB",
                     nWorkers > 0 ? nWorkers : 1, resolvedCount, candCount, targetKbps, savedMb);
            InvalidateRect(g_hMainWnd, NULL, FALSE);
            continue;
        }

        if (nextDlIdx < candCount && inFlight < maxInFlight) {
            ReencodeCand *c = &cands[nextDlIdx++];
            wchar_t wTitle[128] = {0}, wArtist[128] = {0};
            MultiByteToWideChar(CP_UTF8, 0, c->title, -1, wTitle, 128);
            MultiByteToWideChar(CP_UTF8, 0, c->artist, -1, wArtist, 128);
            double savedMb = (double)(bytesBefore - bytesAfter) / (1024.0 * 1024.0);
            if (savedMb < 0.0) savedMb = 0.0;
            swprintf(g_statusText, 256, L"Re-encoding (%dx parallel) %d/%d AAC %dk: %ls - %ls (%.1f MB saved)",
                     nWorkers > 0 ? nWorkers : 1, resolvedCount + 1, candCount, targetKbps, wArtist, wTitle, savedMb);
            InvalidateRect(g_hMainWnd, NULL, FALSE);

            int dlOk = DownloadAfcFile(&sess, c->origRemotePath, c->localSrcA);
            if (dlOk && c->origSize <= 0) {
                WIN32_FILE_ATTRIBUTE_DATA fadSrc;
                if (GetFileAttributesExA(c->localSrcA, GetFileExInfoStandard, &fadSrc)) {
                    c->origSize = (long long)(((unsigned long long)fadSrc.nFileSizeHigh << 32) | fadSrc.nFileSizeLow);
                }
            }

            EnterCriticalSection(&txPool.cs);
            if (dlOk) {
                c->pipeState = REENC_DOWNLOADED;
            } else {
                DeleteFileA(c->localSrcA);
                c->pipeState = REENC_DONE;
                skippedCount++;
                resolvedCount++;
            }
            if (nextDlIdx >= candCount) {
                txPool.allDownloaded = 1;
            }
            LeaveCriticalSection(&txPool.cs);
            continue;
        }

        if (workersLeft <= 0 && nextDlIdx >= candCount) {
            // Drain any remaining unuploaded/unskipped states if workers exited early
            EnterCriticalSection(&txPool.cs);
            int anyPending = 0;
            for (int j = 0; j < candCount; j++) {
                LONG st = cands[j].pipeState;
                if (st == REENC_READY_UL || st == REENC_SKIPPED) anyPending = 1;
                else if (st == REENC_DOWNLOADED || st == REENC_TRANSCODING) {
                    DeleteFileA(cands[j].localSrcA);
                    DeleteFileA(cands[j].localDstA);
                    cands[j].pipeState = REENC_DONE;
                    skippedCount++;
                    resolvedCount++;
                }
            }
            LeaveCriticalSection(&txPool.cs);
            if (!anyPending) break;
        }
        Sleep(10);
    }

    EnterCriticalSection(&txPool.cs);
    txPool.stop = 1;
    txPool.allDownloaded = 1;
    LeaveCriticalSection(&txPool.cs);
    if (nWorkers > 0) {
        WaitForMultipleObjects((DWORD)nWorkers, hWorkers, TRUE, INFINITE);
        for (int w = 0; w < nWorkers; w++) CloseHandle(hWorkers[w]);
    }
    DeleteCriticalSection(&txPool.cs);

    int upDbOk = 0;
    if (convertedCount > 0) {
        swprintf(g_statusText, 256, L"Updating MediaLibrary database for %d re-encoded tracks...", convertedCount);
        InvalidateRect(g_hMainWnd, NULL, FALSE);

        long nowMac = (long)(time(NULL) - 978307200);
        pSqlExec(db, "BEGIN TRANSACTION;", NULL, NULL, NULL);
        ApplyReencodeDbUpdates(db, cands, candCount, targetKbps, nowMac);
        pSqlExec(db, "COMMIT;", NULL, NULL, NULL);
        pSqlExec(db, "PRAGMA journal_mode = DELETE;", NULL, NULL, NULL);
        pSqlExec(db, "VACUUM;", NULL, NULL, NULL);
        pSqlClose(db);
        db = NULL;

        Apple_PostNotification(&sess, "com.apple.itunes-mobdev.syncWillStart");
        Sleep(200);

        upDbOk = UploadAfcFile(&sess, tempDb, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb");
        if (upDbOk) {
            Apple_AfcRemovePath(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-wal");
            Apple_AfcRemovePath(&sess, "/iTunes_Control/iTunes/MediaLibrary.sqlitedb-shm");
            // Delete old source audio files ONLY after DB commit + upload succeeded!
            for (int i = 0; i < candCount; i++) {
                if (cands[i].converted && strcmp(cands[i].origRemotePath, cands[i].newRemotePath) != 0) {
                    Apple_AfcRemovePath(&sess, cands[i].origRemotePath);
                }
            }
            Apple_PostNotification(&sess, "com.apple.itunes-mobdev.syncDidFinish");
            Sleep(300);
        } else {
            for (int i = 0; i < candCount; i++) {
                if (cands[i].converted) {
                    Apple_AfcRemovePath(&sess, cands[i].newRemotePath);
                }
            }
        }
    }

    if (db) pSqlClose(db);
    Apple_StopSession(&sess);
    DeleteFileA(tempDb); DeleteFileA(tempWal); DeleteFileA(tempShm);
    free(cands);
    free(job->pids);
    free(job);

    LoadDeviceLibrary();
    PopulateListView();
    SetSyncUiLocked(0);

    double totalBeforeMb = (double)bytesBefore / (1024.0 * 1024.0);
    double totalAfterMb = (double)bytesAfter / (1024.0 * 1024.0);
    double reclaimedMb = totalBeforeMb - totalAfterMb;
    if (reclaimedMb < 0.0) reclaimedMb = 0.0;
    double pctSaved = (bytesBefore > 0) ? (100.0 * (double)(bytesBefore - bytesAfter) / (double)bytesBefore) : 0.0;

    if (convertedCount == 0 || !upDbOk) {
        swprintf(g_statusText, 256, L"Re-encode finished: %d skipped, DB uploaded=%d.", skippedCount, upDbOk);
    } else {
        swprintf(g_statusText, 256, L"Re-encoded %d tracks to AAC %dk (Reclaimed %.1f MB).",
                 convertedCount, targetKbps, reclaimedMb);
    }
    InvalidateRect(g_hMainWnd, NULL, FALSE);

    if (upDbOk && convertedCount > 0) {
        wchar_t summary[1024];
        swprintf(summary, 1024,
            L"iPhone Library Re-encoding Complete!\n\n"
            L"• Target Format: AAC-LC (.m4a) at %d kbps\n"
            L"• Tracks Re-encoded: %d\n"
            L"• Tracks Skipped / Already Compact: %d\n"
            L"• Before Size: %.2f MB -> After Size: %.2f MB\n"
            L"• Space Reclaimed: %.2f MB (%.1f%% smaller)\n\n"
            L"Safety backup saved to:\n%hs",
            targetKbps, convertedCount, skippedCount,
            totalBeforeMb, totalAfterMb, reclaimedMb, pctSaved, backupPath);
        MessageBoxW(g_hMainWnd, summary, L"Library Re-encoding Complete", MB_ICONINFORMATION);
    } else if (convertedCount > 0 && !upDbOk) {
        MessageBoxW(g_hMainWnd, L"Failed to upload updated MediaLibrary.sqlitedb to iPhone. Original tracks were preserved.", L"Re-encode Upload Error", MB_ICONERROR);
    } else {
        MessageBoxW(g_hMainWnd, L"No tracks were replaced (all qualifying candidates were already compact or unavailable).", L"Re-encode Finished", MB_ICONINFORMATION);
    }
    return 0;
}

void OnReencodeLibraryClicked(int selectedOnly) {
    if (!g_deviceConnected || !g_currentDeviceId) {
        MessageBoxW(g_hMainWnd, L"Please connect your iPhone via USB first.", L"iPhone Not Connected", MB_ICONWARNING);
        return;
    }
    if (g_isSyncing) {
        MessageBoxW(g_hMainWnd, L"A transfer or sync operation is currently in progress.", L"Busy", MB_ICONINFORMATION);
        return;
    }

    TranscodeMode mode = (g_transcodeMode != TRANSCODE_OFF) ? g_transcodeMode : TRANSCODE_AUTO_192;
    int targetKbps = 192, cutoffKbps = 220;
    GetTranscodeModeParams(mode, &targetKbps, &cutoffKbps);

    ReencodeJob *job = (ReencodeJob *)calloc(1, sizeof(ReencodeJob));
    if (!job) return;
    job->mode = mode;

    if (selectedOnly && g_activeView == VIEW_DEVICE_LIBRARY) {
        int selCount = ListView_GetSelectedCount(g_hListView);
        if (selCount <= 0) {
            free(job);
            return;
        }
        job->pids = (long long *)malloc(sizeof(long long) * (size_t)selCount);
        if (!job->pids) { free(job); return; }
        int idx = -1;
        while ((idx = ListView_GetNextItem(g_hListView, idx, LVNI_SELECTED)) != -1 && job->selectedCount < selCount) {
            int origIdx = (int)LvGetParam(g_hListView, idx);
            if (origIdx < 0 || origIdx >= g_deviceTrackCount) continue;
            job->pids[job->selectedCount++] = g_deviceTracks[origIdx].item_pid;
        }
        if (job->selectedCount == 0) {
            free(job->pids); free(job);
            return;
        }
    }

    wchar_t prompt[768];
    if (selectedOnly) {
        swprintf(prompt, 768,
            L"Re-encode qualifying files among %d selected iPhone track%ls to AAC-LC %d kbps (.m4a)?\n\n"
            L"• Converts lossless (ALAC/FLAC/WAV) and high-bitrate audio above %d kbps.\n"
            L"• Tracks already at or below %d kbps are skipped to avoid quality loss.\n"
            L"• Tags, artwork, playlists, and play counts remain intact.\n"
            L"• Automatic backup of MediaLibrary.sqlitedb created before changes.",
            job->selectedCount, job->selectedCount == 1 ? L"" : L"s",
            targetKbps, cutoffKbps, cutoffKbps);
    } else {
        swprintf(prompt, 768,
            L"Scan and re-encode qualifying tracks across your entire iPhone library to AAC-LC %d kbps (.m4a)?\n\n"
            L"• Converts lossless (ALAC/FLAC/WAV) and high-bitrate audio above %d kbps.\n"
            L"• Tracks already at or below %d kbps are skipped to prevent pointless loss.\n"
            L"• Artwork, tags, playlists, and play counts remain untouched.\n"
            L"• Automatic backup of MediaLibrary.sqlitedb created before changes.",
            targetKbps, cutoffKbps, cutoffKbps);
    }

    if (MessageBoxW(g_hMainWnd, prompt, L"Re-encode iPhone Library to AAC", MB_YESNO | MB_ICONQUESTION) != IDYES) {
        free(job->pids);
        free(job);
        return;
    }

    CreateThread(NULL, 0, ReencodeLibraryWorker, job, 0, NULL);
}

typedef struct {
    HWND hDlg;
    HWND hComboSort;
    HWND hEditOverrides;
    HWND hComboTranscode;
    HWND hBtnApplyNow;
    HWND hBtnReencodeLib;
    HFONT hFontTitle;
    HFONT hFontBody;
    HFONT hFontMono;
    int done;
    int resultAction; // 0 = cancel, 1 = save, 2 = save + apply sort, 3 = save + reencode lib
} OptionsDlgState;

static void PopulateOverridesFromLocalDb(HWND hEditOverrides) {
    if (!g_localDbPath[0] || !pSqlOpen || !pSqlPrepare || !pSqlStep || !pSqlFinalize) {
        MessageBoxW(hEditOverrides, L"No cached iPhone database found yet. Refresh or connect your iPhone first.", L"No Cached DB", MB_ICONINFORMATION);
        return;
    }

    sqlite3 *db = NULL;
    if (pSqlOpen(g_localDbPath, &db) != 0 || !db) {
        MessageBoxW(hEditOverrides, L"Could not open cached local database.", L"Database Error", MB_ICONWARNING);
        return;
    }

    int curLenW = GetWindowTextLengthW(hEditOverrides);
    wchar_t *curW = (wchar_t *)calloc((size_t)(curLenW + 2), sizeof(wchar_t));
    if (curW && curLenW > 0) GetWindowTextW(hEditOverrides, curW, curLenW + 1);
    int curU8Len = WideCharToMultiByte(CP_UTF8, 0, curW ? curW : L"", -1, NULL, 0, NULL, NULL);
    char *curU8 = (char *)calloc((size_t)(curU8Len + 1), 1);
    if (curU8 && curU8Len > 0) WideCharToMultiByte(CP_UTF8, 0, curW ? curW : L"", -1, curU8, curU8Len, NULL, NULL);
    if (curW) free(curW);

    size_t bufCap = (size_t)(curU8Len + 32768);
    char *outU8 = (char *)calloc(bufCap, 1);
    if (!outU8) { free(curU8); pSqlClose(db); return; }
    if (curU8 && curU8[0]) {
        strncpy(outU8, curU8, bufCap - 1);
        size_t sl = strlen(outU8);
        if (sl > 0 && outU8[sl - 1] != '\n') strncat(outU8, "\r\n", bufCap - sl - 1);
    }
    free(curU8);

    const char *queries[4] = {
        "SELECT DISTINCT album_artist, sort_album_artist FROM album_artist WHERE album_artist IS NOT NULL AND sort_album_artist IS NOT NULL;",
        "SELECT DISTINCT item_artist, sort_item_artist FROM item_artist WHERE item_artist IS NOT NULL AND sort_item_artist IS NOT NULL;",
        "SELECT DISTINCT album, sort_album FROM album WHERE album IS NOT NULL AND sort_album IS NOT NULL;",
        "SELECT DISTINCT title, sort_title FROM item_extra WHERE title IS NOT NULL AND sort_title IS NOT NULL;"
    };

    int addedCount = 0;
    for (int q = 0; q < 4; q++) {
        sqlite3_stmt *st = NULL;
        if (pSqlPrepare(db, queries[q], -1, &st, NULL) != 0 || !st) continue;
        while (pSqlStep(st) == 100) {
            const char *raw = (const char *)pSqlColText(st, 0);
            const char *srt = (const char *)pSqlColText(st, 1);
            if (!raw || !raw[0] || !srt || !srt[0]) continue;
            if (strcmp(raw, srt) == 0) continue;

            // Skip standard Apple article-stripping ("The "/"An "/"A ") so only true custom overrides surface
            char artStripped[512] = {0};
            if (_strnicmp(raw, "The ", 4) == 0 && raw[4]) snprintf(artStripped, sizeof(artStripped), "%s", raw + 4);
            else if (_strnicmp(raw, "An ", 3) == 0 && raw[3]) snprintf(artStripped, sizeof(artStripped), "%s", raw + 3);
            else if (_strnicmp(raw, "A ", 2) == 0 && raw[2]) snprintf(artStripped, sizeof(artStripped), "%s", raw + 2);
            if (artStripped[0] && strcmp(srt, artStripped) == 0) continue;

            char needle[600];
            snprintf(needle, sizeof(needle), "%s =>", raw);
            if (strstr(outU8, needle) != NULL) continue;

            char line[1200];
            snprintf(line, sizeof(line), "%s => %s\r\n", raw, srt);
            if (strlen(outU8) + strlen(line) + 1 < bufCap) {
                strcat(outU8, line);
                addedCount++;
            }
        }
        pSqlFinalize(st);
    }
    pSqlClose(db);

    int wNeeded = MultiByteToWideChar(CP_UTF8, 0, outU8, -1, NULL, 0);
    wchar_t *newW = (wchar_t *)calloc((size_t)(wNeeded + 1), sizeof(wchar_t));
    if (newW) {
        MultiByteToWideChar(CP_UTF8, 0, outU8, -1, newW, wNeeded);
        SetWindowTextW(hEditOverrides, newW);
        free(newW);
    }
    free(outU8);

    if (addedCount == 0) {
        MessageBoxW(GetParent(hEditOverrides), L"No additional custom sort_ overrides were found in the local database cache.", L"Load Complete", MB_ICONINFORMATION);
    }
}

static LRESULT CALLBACK OptionsWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    OptionsDlgState *st = (OptionsDlgState *)GetWindowLongPtrW(hWnd, GWLP_USERDATA);
    switch (msg) {
    case WM_CLOSE:
        if (st) { st->resultAction = 0; st->done = 1; }
        DestroyWindow(hWnd);
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (!st) break;
        if (id == IDCANCEL) {
            st->resultAction = 0;
            st->done = 1;
            DestroyWindow(hWnd);
            return 0;
        } else if (id == IDC_OPT_LOADDB) {
            PopulateOverridesFromLocalDb(st->hEditOverrides);
            return 0;
        } else if (id == IDOK || id == IDC_OPT_APPLYSORT || id == IDC_OPT_REENCODE) {
            int sr = (int)SendMessageW(st->hComboSort, CB_GETCURSEL, 0, 0);
            if (sr < 0 || sr > SORT_REGIME_STRIP_TRACK_NUMS) sr = SORT_REGIME_APPLE;
            int tm = (int)SendMessageW(st->hComboTranscode, CB_GETCURSEL, 0, 0);
            if (tm < 0 || tm > TRANSCODE_AUTO_128) tm = TRANSCODE_OFF;

            if (id == IDC_OPT_REENCODE && tm == TRANSCODE_OFF) {
                MessageBoxW(hWnd,
                    L"Select an AAC target bitrate (e.g. AAC 192 kbps - Blind-Test Sweet Spot) in the Transcode dropdown before re-encoding your library.",
                    L"Choose Target Bitrate", MB_ICONINFORMATION);
                SetFocus(st->hComboTranscode);
                return 0;
            }

            int lenW = GetWindowTextLengthW(st->hEditOverrides);
            wchar_t *wBuf = (wchar_t *)calloc((size_t)(lenW + 2), sizeof(wchar_t));
            if (wBuf && lenW > 0) GetWindowTextW(st->hEditOverrides, wBuf, lenW + 1);
            int u8Len = WideCharToMultiByte(CP_UTF8, 0, wBuf ? wBuf : L"", -1, NULL, 0, NULL, NULL);
            char *u8Buf = (char *)calloc((size_t)(u8Len + 1), 1);
            if (u8Buf && u8Len > 0) WideCharToMultiByte(CP_UTF8, 0, wBuf ? wBuf : L"", -1, u8Buf, u8Len, NULL, NULL);
            if (wBuf) free(wBuf);

            g_sortRegime = sr;
            g_transcodeMode = tm;
            SaveSortOverridesFromText(u8Buf ? u8Buf : "");
            if (u8Buf) free(u8Buf);
            SaveAppSettings();

            if (id == IDC_OPT_APPLYSORT) st->resultAction = 2;
            else if (id == IDC_OPT_REENCODE) st->resultAction = 3;
            else st->resultAction = 1;
            st->done = 1;
            DestroyWindow(hWnd);
            return 0;
        }
        break;
    }
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

void ShowOptionsDialog(void) {
    OptionsDlgState state;
    memset(&state, 0, sizeof(state));

    RECT rcMain;
    GetWindowRect(g_hMainWnd, &rcMain);
    int dlgW = 556, dlgH = 500;
    int posX = rcMain.left + ((rcMain.right - rcMain.left) - dlgW) / 2;
    int posY = rcMain.top + ((rcMain.bottom - rcMain.top) - dlgH) / 2;

    HWND hDlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        L"EyeChoonsOptionsDlg",
        L"Eye Choons Settings - Sorting & Transcoding",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        posX, posY, dlgW, dlgH,
        g_hMainWnd, NULL, GetModuleHandleW(NULL), NULL);
    if (!hDlg) return;

    state.hDlg = hDlg;
    SetWindowLongPtrW(hDlg, GWLP_USERDATA, (LONG_PTR)&state);

    state.hFontTitle = CreateFontW(16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    state.hFontBody = CreateFontW(14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    state.hFontMono = CreateFontW(14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");

    HWND hLbl1 = CreateWindowW(L"STATIC", L"Alphabetical Sorting Regime",
        WS_VISIBLE | WS_CHILD, 18, 14, 490, 22, hDlg, NULL, NULL, NULL);
    SendMessageW(hLbl1, WM_SETFONT, (WPARAM)state.hFontTitle, TRUE);

    state.hComboSort = CreateWindowW(L"COMBOBOX", L"",
        WS_VISIBLE | WS_CHILD | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
        18, 40, 490, 140, hDlg, (HMENU)IDC_OPT_SORTREGIME, NULL, NULL);
    SendMessageW(state.hComboSort, WM_SETFONT, (WPARAM)state.hFontBody, TRUE);
    SendMessageW(state.hComboSort, CB_ADDSTRING, 0, (LPARAM)L"Apple Standard (Strip 'The / An / A', # at end)");
    SendMessageW(state.hComboSort, CB_ADDSTRING, 0, (LPARAM)L"Strict Alphabetical (Keep 'The / An / A', # at end)");
    SendMessageW(state.hComboSort, CB_ADDSTRING, 0, (LPARAM)L"Numbers & Symbols First (# before A-Z, strip 'The / An / A')");
    SendMessageW(state.hComboSort, CB_ADDSTRING, 0, (LPARAM)L"Strip Track Numbers from Titles ('01. Song' -> 'Song')");
    SendMessageW(state.hComboSort, CB_SETCURSEL, (WPARAM)g_sortRegime, 0);

    HWND hLbl2 = CreateWindowW(L"STATIC", L"Custom Sort Overrides (one per line: Name => Sort As)",
        WS_VISIBLE | WS_CHILD, 18, 76, 360, 20, hDlg, NULL, NULL, NULL);
    SendMessageW(hLbl2, WM_SETFONT, (WPARAM)state.hFontBody, TRUE);

    HWND hBtnLoadDb = CreateWindowW(L"BUTTON", L"Load from DB",
        WS_VISIBLE | WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
        396, 72, 112, 24, hDlg, (HMENU)IDC_OPT_LOADDB, NULL, NULL);
    SendMessageW(hBtnLoadDb, WM_SETFONT, (WPARAM)state.hFontBody, TRUE);

    state.hEditOverrides = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_VISIBLE | WS_CHILD | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_WANTRETURN,
        18, 100, 490, 175, hDlg, (HMENU)IDC_OPT_OVERRIDES, NULL, NULL);
    SendMessageW(state.hEditOverrides, WM_SETFONT, (WPARAM)state.hFontMono, TRUE);

    // Populate override editor from %APPDATA%\EyeChoons\sort_overrides.txt (converting \n -> \r\n)
    char dir[MAX_PATH], ovrPath[MAX_PATH];
    GetEyeChoonsConfigDir(dir, sizeof(dir));
    snprintf(ovrPath, sizeof(ovrPath), "%s\\sort_overrides.txt", dir);
    FILE *fp = fopen(ovrPath, "rb");
    if (fp) {
        fseek(fp, 0, SEEK_END);
        long sz = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        if (sz > 0 && sz < 1024 * 1024) {
            char *raw = (char *)malloc((size_t)sz + 1);
            char *crlf = (char *)malloc((size_t)sz * 2 + 1);
            if (raw && crlf) {
                size_t nr = fread(raw, 1, (size_t)sz, fp);
                raw[nr] = '\0';
                size_t o = 0;
                for (size_t k = 0; k < nr; k++) {
                    if (raw[k] == '\r') continue;
                    if (raw[k] == '\n') { crlf[o++] = '\r'; crlf[o++] = '\n'; }
                    else crlf[o++] = raw[k];
                }
                crlf[o] = '\0';
                int wLen = MultiByteToWideChar(CP_UTF8, 0, crlf, -1, NULL, 0);
                wchar_t *wTxt = (wchar_t *)calloc((size_t)(wLen + 1), sizeof(wchar_t));
                if (wTxt) {
                    MultiByteToWideChar(CP_UTF8, 0, crlf, -1, wTxt, wLen);
                    SetWindowTextW(state.hEditOverrides, wTxt);
                    free(wTxt);
                }
            }
            if (raw) free(raw);
            if (crlf) free(crlf);
        }
        fclose(fp);
    }

    HWND hLblTip = CreateWindowW(L"STATIC", L"Example:  Janet Jackson => Jackson, Janet   |   The Weeknd => Weeknd",
        WS_VISIBLE | WS_CHILD, 18, 280, 490, 18, hDlg, NULL, NULL, NULL);
    SendMessageW(hLblTip, WM_SETFONT, (WPARAM)state.hFontBody, TRUE);

    HWND hLbl3 = CreateWindowW(L"STATIC", L"Lossy Transcoding & Library Re-encoding (AAC-LC .m4a)",
        WS_VISIBLE | WS_CHILD, 18, 312, 510, 22, hDlg, NULL, NULL, NULL);
    SendMessageW(hLbl3, WM_SETFONT, (WPARAM)state.hFontTitle, TRUE);

    state.hComboTranscode = CreateWindowW(L"COMBOBOX", L"",
        WS_VISIBLE | WS_CHILD | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
        18, 338, 510, 150, hDlg, (HMENU)IDC_OPT_TRANSCODE, NULL, NULL);
    SendMessageW(state.hComboTranscode, WM_SETFONT, (WPARAM)state.hFontBody, TRUE);
    SendMessageW(state.hComboTranscode, CB_ADDSTRING, 0, (LPARAM)L"Off - Keep Original Audio Files");
    SendMessageW(state.hComboTranscode, CB_ADDSTRING, 0, (LPARAM)L"Auto -> AAC 256 kbps (Full Transparency Plateau)");
    SendMessageW(state.hComboTranscode, CB_ADDSTRING, 0, (LPARAM)L"Auto -> AAC 192 kbps (Recommended: Blind-Test Sweet Spot)");
    SendMessageW(state.hComboTranscode, CB_ADDSTRING, 0, (LPARAM)L"Auto -> AAC 160 kbps (Near-Transparent Space Saver)");
    SendMessageW(state.hComboTranscode, CB_ADDSTRING, 0, (LPARAM)L"Auto -> AAC 128 kbps (Compact Size, Good Quality)");
    SendMessageW(state.hComboTranscode, CB_SETCURSEL, (WPARAM)g_transcodeMode, 0);

    HWND hLblTxTip = CreateWindowW(L"STATIC", L"Blind ABX sweet spot: 160-192 kbps AAC (~256k = total transparency plateau).",
        WS_VISIBLE | WS_CHILD, 18, 368, 510, 18, hDlg, NULL, NULL, NULL);
    SendMessageW(hLblTxTip, WM_SETFONT, (WPARAM)state.hFontBody, TRUE);

    state.hBtnApplyNow = CreateWindowW(L"BUTTON", L"Apply Sort to iPhone",
        WS_VISIBLE | WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
        18, 412, 158, 32, hDlg, (HMENU)IDC_OPT_APPLYSORT, NULL, NULL);
    SendMessageW(state.hBtnApplyNow, WM_SETFONT, (WPARAM)state.hFontBody, TRUE);

    state.hBtnReencodeLib = CreateWindowW(L"BUTTON", L"Re-encode Library...",
        WS_VISIBLE | WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
        182, 412, 158, 32, hDlg, (HMENU)IDC_OPT_REENCODE, NULL, NULL);
    SendMessageW(state.hBtnReencodeLib, WM_SETFONT, (WPARAM)state.hFontBody, TRUE);

    if (!g_deviceConnected || !g_currentDeviceId || g_isSyncing) {
        EnableWindow(state.hBtnApplyNow, FALSE);
        EnableWindow(state.hBtnReencodeLib, FALSE);
    }

    HWND hBtnSave = CreateWindowW(L"BUTTON", L"Save",
        WS_VISIBLE | WS_CHILD | WS_TABSTOP | BS_DEFPUSHBUTTON,
        362, 412, 80, 32, hDlg, (HMENU)IDOK, NULL, NULL);
    SendMessageW(hBtnSave, WM_SETFONT, (WPARAM)state.hFontBody, TRUE);

    HWND hBtnCancel = CreateWindowW(L"BUTTON", L"Cancel",
        WS_VISIBLE | WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
        448, 412, 80, 32, hDlg, (HMENU)IDCANCEL, NULL, NULL);
    SendMessageW(hBtnCancel, WM_SETFONT, (WPARAM)state.hFontBody, TRUE);

    EnableWindow(g_hMainWnd, FALSE);
    MSG msg;
    while (!state.done && GetMessageW(&msg, NULL, 0, 0)) {
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(g_hMainWnd, TRUE);
    SetForegroundWindow(g_hMainWnd);

    DeleteObject(state.hFontTitle);
    DeleteObject(state.hFontBody);
    DeleteObject(state.hFontMono);

    if (state.resultAction == 1) {
        swprintf(g_statusText, 256, L"Settings saved (%d custom sort override rules).", g_sortOverrideCount);
        InvalidateRect(g_hMainWnd, NULL, FALSE);
    } else if (state.resultAction == 2) {
        CreateThread(NULL, 0, ApplySortRegimeWorker, NULL, 0, NULL);
    } else if (state.resultAction == 3) {
        OnReencodeLibraryClicked(0);
    }
}

static void ApplyModernVisualStyles(HWND hWnd) {
    HMODULE hDwm = LoadLibraryA("dwmapi.dll");
    if (hDwm) {
        typedef HRESULT (WINAPI *DwmSetWindowAttribute_t)(HWND, DWORD, LPCVOID, DWORD);
        DwmSetWindowAttribute_t pDwm = (DwmSetWindowAttribute_t)GetProcAddress(hDwm, "DwmSetWindowAttribute");
        if (pDwm) {
            DWORD cornerPref = 2; // DWMWCP_ROUND
            pDwm(hWnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &cornerPref, sizeof(cornerPref));
        }
    }

    HMODULE hUx = LoadLibraryA("uxtheme.dll");
    if (hUx) {
        typedef HRESULT (WINAPI *SetWindowTheme_t)(HWND, LPCWSTR, LPCWSTR);
        SetWindowTheme_t pSetTheme = (SetWindowTheme_t)GetProcAddress(hUx, "SetWindowTheme");
        if (pSetTheme) {
            if (g_hListView) pSetTheme(g_hListView, L"Explorer", NULL);
            if (g_hSidebar) pSetTheme(g_hSidebar, L"Explorer", NULL);
        }
    }
}

// Window Procedure
LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        HFONT hFont = CreateFontW(14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

        HFONT hFontBold = CreateFontW(14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                      CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

        // Action Buttons in Header Toolbar (Custom Owner-Drawn Glossy Buttons)
        g_hBtnPushAlbum = CreateWindowW(L"BUTTON", L"💿 Push Album",
            WS_VISIBLE | WS_CHILD | BS_OWNERDRAW,
            330, 10, 135, 32, hWnd, (HMENU)IDC_BTN_PUSHALBUM, NULL, NULL);
        SubclassModernButton(g_hBtnPushAlbum);

        g_hBtnAddTracks = CreateWindowW(L"BUTTON", L"➕ Add Files",
            WS_VISIBLE | WS_CHILD | BS_OWNERDRAW,
            475, 11, 100, 30, hWnd, (HMENU)IDC_BTN_ADDTRACKS, NULL, NULL);
        SubclassModernButton(g_hBtnAddTracks);

        g_hBtnExport = CreateWindowW(L"BUTTON", L"📥 Export",
            WS_VISIBLE | WS_CHILD | BS_OWNERDRAW,
            585, 11, 90, 30, hWnd, (HMENU)IDC_BTN_EXPORT, NULL, NULL);
        SubclassModernButton(g_hBtnExport);

        g_hBtnRefresh = CreateWindowW(L"BUTTON", L"🔄 Refresh",
            WS_VISIBLE | WS_CHILD | BS_OWNERDRAW,
            685, 11, 85, 30, hWnd, (HMENU)IDC_BTN_REFRESH, NULL, NULL);
        SubclassModernButton(g_hBtnRefresh);

        g_hBtnRepairLib = CreateWindowW(L"BUTTON", L"🔧 Repair",
            WS_VISIBLE | WS_CHILD | BS_OWNERDRAW,
            775, 11, 85, 30, hWnd, (HMENU)IDC_BTN_REPAIRLIB, NULL, NULL);
        SubclassModernButton(g_hBtnRepairLib);

        g_hBtnOptions = CreateWindowW(L"BUTTON", L"⚙ Settings",
            WS_VISIBLE | WS_CHILD | BS_OWNERDRAW,
            866, 11, 86, 30, hWnd, (HMENU)IDC_BTN_OPTIONS, NULL, NULL);
        SubclassModernButton(g_hBtnOptions);

        // Instant Filter Search Box
        g_hSearchEdit = CreateWindowExW(0, L"EDIT", L"",
            WS_VISIBLE | WS_CHILD | ES_AUTOHSCROLL,
            960, 14, 150, 22, hWnd, (HMENU)IDC_EDIT_SEARCH, NULL, NULL);
        SendMessageW(g_hSearchEdit, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessageW(g_hSearchEdit, EM_SETCUEBANNER, TRUE, (LPARAM)L"Search tracks (Ctrl+F)...");
        s_oldEditProc = (WNDPROC)SetWindowLongPtrW(g_hSearchEdit, GWLP_WNDPROC, (LONG_PTR)SearchEditSubclass);

        // Left Sidebar (Clean TreeView Source List)
        g_hSidebar = CreateWindowExW(0, WC_TREEVIEWW, L"",
            WS_VISIBLE | WS_CHILD | TVS_SHOWSELALWAYS | TVS_FULLROWSELECT | TVS_NOHSCROLL,
            0, 52, 220, 350, hWnd, (HMENU)IDC_TREE_SIDEBAR, NULL, NULL);
        SendMessageW(g_hSidebar, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessageW(g_hSidebar, TVM_SETBKCOLOR, 0, (LPARAM)COLOR_SIDEBAR_BG);
        SendMessageW(g_hSidebar, TVM_SETITEMHEIGHT, 28, 0);

        // Album Art Preview Box in Sidebar
        HINSTANCE hInst = (HINSTANCE)GetWindowLongPtrW(hWnd, GWLP_HINSTANCE);
        g_hArtPreview = CreateWindowExW(0, L"EyeChoonsArtPreview", L"",
            WS_VISIBLE | WS_CHILD | WS_CLIPCHILDREN,
            15, 410, 190, 240, hWnd, (HMENU)IDC_ART_PREVIEW, hInst, NULL);

        // Populate Sidebar
        TVINSERTSTRUCTW tvis;
        memset(&tvis, 0, sizeof(tvis));
        tvis.hParent = TVI_ROOT;
        tvis.hInsertAfter = TVI_LAST;
        tvis.item.mask = TVIF_TEXT | TVIF_STATE;
        tvis.item.state = TVIS_EXPANDED | TVIS_BOLD;
        tvis.item.stateMask = TVIS_EXPANDED | TVIS_BOLD;

        tvis.item.pszText = L"📱 iPhone";
        HTREEITEM hDev = (HTREEITEM)SendMessageW(g_hSidebar, TVM_INSERTITEMW, 0, (LPARAM)&tvis);

        tvis.hParent = hDev;
        tvis.item.state = TVIS_BOLD;
        wchar_t libTitle[64];
        swprintf(libTitle, 64, L"🎵 Library (%d)", g_deviceTrackCount);
        tvis.item.pszText = libTitle;
        g_hItemLibrary = (HTREEITEM)SendMessageW(g_hSidebar, TVM_INSERTITEMW, 0, (LPARAM)&tvis);

        tvis.item.pszText = L"⚡ Transfer Queue (0)";
        g_hItemQueue = (HTREEITEM)SendMessageW(g_hSidebar, TVM_INSERTITEMW, 0, (LPARAM)&tvis);

        SendMessageW(g_hSidebar, TVM_SELECTITEM, TVGN_CARET, (LPARAM)g_hItemLibrary);

        // Main ListView
        g_hListView = CreateWindowExW(0, WC_LISTVIEWW, L"",
            WS_VISIBLE | WS_CHILD | LVS_REPORT | LVS_SHOWSELALWAYS,
            220, 52, 850, 560, hWnd, (HMENU)IDC_LIST_MAIN, NULL, NULL);
        SendMessageW(g_hListView, WM_SETFONT, (WPARAM)hFont, TRUE);
        ListView_SetExtendedListViewStyle(g_hListView, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

        // Compact, clean 20px row height for high information density with minimal whitespace
        HIMAGELIST hRowSpacing = ImageList_Create(1, 20, ILC_COLOR32, 1, 1);
        ListView_SetImageList(g_hListView, hRowSpacing, LVSIL_SMALL);

        ApplyModernVisualStyles(hWnd);

        // Sync Queue Button (only shown when in queue view)
        g_hBtnSyncQueue = CreateWindowW(L"BUTTON", L"⚡ Sync Queue",
            WS_CHILD | BS_OWNERDRAW,
            870, 618, 140, 28, hWnd, (HMENU)IDC_BTN_SYNCQUEUE, NULL, NULL);
        SubclassModernButton(g_hBtnSyncQueue);

        // Remove & Clear buttons at bottom left for queue management
        g_hBtnRemove = CreateWindowW(L"BUTTON", L"Remove",
            WS_CHILD | BS_OWNERDRAW,
            12, 622, 75, 24, hWnd, (HMENU)IDC_BTN_REMOVE, NULL, NULL);
        SubclassModernButton(g_hBtnRemove);

        g_hBtnClear = CreateWindowW(L"BUTTON", L"Clear",
            WS_CHILD | BS_OWNERDRAW,
            92, 622, 65, 24, hWnd, (HMENU)IDC_BTN_CLEAR, NULL, NULL);
        SubclassModernButton(g_hBtnClear);

        DragAcceptFiles(hWnd, TRUE);

        // Initial setup & immediate library display
        SwitchView(VIEW_DEVICE_LIBRARY);

        // Start Background Apple Mobile Device Thread
        g_hDevThread = CreateThread(NULL, 0, DeviceMonitorThread, NULL, 0, NULL);
        break;
    }

    case WM_GETMINMAXINFO: {
        MINMAXINFO *mmi = (MINMAXINFO*)lParam;
        mmi->ptMinTrackSize.x = 1040;
        mmi->ptMinTrackSize.y = 540;
        return 0;
    }

    case WM_SIZE: {
        int width = LOWORD(lParam);
        int height = HIWORD(lParam);
        if (width < 400 || height < 300) break;

        // Position Top Action Buttons
        int right = width - 15;
        int btnY = 11;
        int btnH = 30;

        int searchW = width > 1180 ? 190 : 150;
        int searchX = right - searchW;
        MoveWindow(g_hSearchEdit, searchX + 26, btnY + 5, searchW - 34, 20, TRUE);
        right -= (searchW + 10);

        int optionsW = 86;
        if (g_hBtnOptions) MoveWindow(g_hBtnOptions, right - optionsW, btnY, optionsW, btnH, TRUE);
        right -= (optionsW + 6);

        int refreshW = 80;
        MoveWindow(g_hBtnRefresh, right - refreshW, btnY, refreshW, btnH, TRUE);
        right -= (refreshW + 6);

        int repairW = 78;
        if (g_hBtnRepairLib) MoveWindow(g_hBtnRepairLib, right - repairW, btnY, repairW, btnH, TRUE);
        right -= (repairW + 6);

        int exportW = 82;
        MoveWindow(g_hBtnExport, right - exportW, btnY, exportW, btnH, TRUE);
        right -= (exportW + 6);

        int addW = 95;
        MoveWindow(g_hBtnAddTracks, right - addW, btnY, addW, btnH, TRUE);
        right -= (addW + 6);

        int pushW = 130;
        MoveWindow(g_hBtnPushAlbum, right - pushW, btnY - 1, pushW, btnH + 2, TRUE);

        // Sidebar & Main ListView
        int topY = 52;
        int botH = 40;
        int sideW = 220;
        int mainH = height - topY - botH;
        int mainW = width - sideW;

        int previewW = sideW - 30; // 190px
        int previewH = previewW + 50; // 240px
        int treeH = mainH - previewH - 12;
        if (treeH < 120) {
            treeH = 120;
            previewH = mainH - treeH - 12;
        }

        MoveWindow(g_hSidebar, 0, topY, sideW, treeH, TRUE);
        if (g_hArtPreview) {
            MoveWindow(g_hArtPreview, 15, topY + treeH + 6, previewW, previewH, TRUE);
        }
        MoveWindow(g_hListView, sideW, topY, mainW, mainH, TRUE);

        // Bottom Left Buttons
        MoveWindow(g_hBtnRemove, 12, height - 32, 75, 24, TRUE);
        MoveWindow(g_hBtnClear, 92, height - 32, 65, 24, TRUE);
        MoveWindow(g_hBtnSyncQueue, width - 155, height - 34, 140, 28, TRUE);

        InvalidateRect(hWnd, NULL, FALSE);
        break;
    }

    case WM_APP_DEVICE_CONNECTED: {
        wchar_t libTitle[64];
        swprintf(libTitle, 64, L"🎵 Library (%d)", g_deviceTrackCount);
        TVITEMW tvi;
        memset(&tvi, 0, sizeof(tvi));
        tvi.hItem = g_hItemLibrary;
        tvi.mask = TVIF_TEXT;
        tvi.pszText = libTitle;
        SendMessageW(g_hSidebar, TVM_SETITEMW, 0, (LPARAM)&tvi);

        CheckDuplicates();
        PopulateListView();
        InvalidateRect(hWnd, NULL, FALSE);
        break;
    }

    case WM_APP_DEVICE_DISCONNECTED: {
        if (g_pPreviewBitmap && pDispose) {
            pDispose((GpImage*)g_pPreviewBitmap);
            g_pPreviewBitmap = NULL;
        }
        CleanupTempArtwork();

        TVITEMW tvi;
        memset(&tvi, 0, sizeof(tvi));
        tvi.hItem = g_hItemLibrary;
        tvi.mask = TVIF_TEXT;
        tvi.pszText = L"🎵 Library (Disconnected)";
        SendMessageW(g_hSidebar, TVM_SETITEMW, 0, (LPARAM)&tvi);

        PopulateListView();
        InvalidateRect(hWnd, NULL, FALSE);
        break;
    }

    case WM_CTLCOLOREDIT: {
        HDC hdcEdit = (HDC)wParam;
        HWND hwndEdit = (HWND)lParam;
        if (hwndEdit == g_hSearchEdit) {
            SetTextColor(hdcEdit, RGB(25, 30, 40));
            SetBkColor(hdcEdit, RGB(255, 255, 255));
            static HBRUSH s_editBrush = NULL;
            if (!s_editBrush) s_editBrush = CreateSolidBrush(RGB(255, 255, 255));
            return (LRESULT)s_editBrush;
        }
        break;
    }

    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *dis = (DRAWITEMSTRUCT*)lParam;
        if (!dis) break;
        int isHov = (GetPropW(dis->hwndItem, L"IsHovered") != NULL);

        HFONT hBtnFontBold = CreateFontW(13, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                         CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        HFONT hBtnFontSemi = CreateFontW(12, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                         CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        HFONT hBtnFontReg = CreateFontW(11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

        switch (dis->CtlID) {
        case IDC_BTN_PUSHALBUM:
            DrawGlossyButton(dis, isHov, L"💿 Push Album",
                             RGB(255, 45, 85), RGB(218, 18, 58),
                             RGB(255, 75, 112), RGB(236, 32, 72),
                             RGB(192, 12, 48), RGB(165, 8, 38),
                             RGB(240, 242, 246), RGB(228, 231, 237),
                             RGB(190, 12, 48), RGB(255, 95, 130),
                             RGB(255, 255, 255), RGB(160, 168, 180),
                             RGB(255, 155, 180), 8, hBtnFontBold);
            break;
        case IDC_BTN_ADDTRACKS:
            DrawGlossyButton(dis, isHov, L"➕ Add Files",
                             RGB(255, 255, 255), RGB(242, 245, 250),
                             RGB(255, 255, 255), RGB(234, 239, 248),
                             RGB(226, 232, 242), RGB(235, 240, 248),
                             RGB(245, 246, 248), RGB(238, 240, 244),
                             RGB(208, 214, 224), RGB(165, 185, 220),
                             RGB(35, 42, 55), RGB(160, 168, 180),
                             RGB(255, 255, 255), 7, hBtnFontSemi);
            break;
        case IDC_BTN_EXPORT:
            DrawGlossyButton(dis, isHov, L"📥 Export",
                             RGB(255, 255, 255), RGB(242, 245, 250),
                             RGB(255, 255, 255), RGB(234, 239, 248),
                             RGB(226, 232, 242), RGB(235, 240, 248),
                             RGB(245, 246, 248), RGB(238, 240, 244),
                             RGB(208, 214, 224), RGB(165, 185, 220),
                             RGB(35, 42, 55), RGB(160, 168, 180),
                             RGB(255, 255, 255), 7, hBtnFontSemi);
            break;
        case IDC_BTN_REFRESH:
            DrawGlossyButton(dis, isHov, L"🔄 Refresh",
                             RGB(255, 255, 255), RGB(242, 245, 250),
                             RGB(255, 255, 255), RGB(234, 239, 248),
                             RGB(226, 232, 242), RGB(235, 240, 248),
                             RGB(245, 246, 248), RGB(238, 240, 244),
                             RGB(208, 214, 224), RGB(165, 185, 220),
                             RGB(35, 42, 55), RGB(160, 168, 180),
                             RGB(255, 255, 255), 7, hBtnFontSemi);
            break;
        case IDC_BTN_REPAIRLIB:
            DrawGlossyButton(dis, isHov, L"🔧 Repair",
                             RGB(255, 255, 255), RGB(242, 245, 250),
                             RGB(255, 255, 255), RGB(234, 239, 248),
                             RGB(226, 232, 242), RGB(235, 240, 248),
                             RGB(245, 246, 248), RGB(238, 240, 244),
                             RGB(208, 214, 224), RGB(165, 185, 220),
                             RGB(35, 42, 55), RGB(160, 168, 180),
                             RGB(255, 255, 255), 7, hBtnFontSemi);
            break;
        case IDC_BTN_OPTIONS:
            DrawGlossyButton(dis, isHov, L"⚙ Settings",
                             RGB(255, 255, 255), RGB(242, 245, 250),
                             RGB(255, 255, 255), RGB(234, 239, 248),
                             RGB(226, 232, 242), RGB(235, 240, 248),
                             RGB(245, 246, 248), RGB(238, 240, 244),
                             RGB(208, 214, 224), RGB(165, 185, 220),
                             RGB(35, 42, 55), RGB(160, 168, 180),
                             RGB(255, 255, 255), 7, hBtnFontSemi);
            break;
        case IDC_BTN_SYNCQUEUE:
            DrawGlossyButton(dis, isHov, L"⚡ Sync Queue",
                             RGB(0, 122, 255), RGB(0, 95, 205),
                             RGB(32, 145, 255), RGB(0, 115, 225),
                             RGB(0, 80, 175), RGB(0, 68, 150),
                             RGB(240, 242, 246), RGB(228, 231, 237),
                             RGB(0, 85, 190), RGB(80, 170, 255),
                             RGB(255, 255, 255), RGB(160, 168, 180),
                             RGB(120, 190, 255), 8, hBtnFontBold);
            break;
        case IDC_BTN_REMOVE:
            DrawGlossyButton(dis, isHov, L"Remove",
                             RGB(255, 255, 255), RGB(244, 246, 250),
                             RGB(255, 255, 255), RGB(236, 240, 247),
                             RGB(228, 233, 242), RGB(236, 240, 248),
                             RGB(245, 246, 248), RGB(238, 240, 244),
                             RGB(212, 216, 224), RGB(175, 185, 205),
                             RGB(60, 68, 80), RGB(160, 168, 180),
                             RGB(255, 255, 255), 6, hBtnFontReg);
            break;
        case IDC_BTN_CLEAR:
            DrawGlossyButton(dis, isHov, L"Clear",
                             RGB(255, 255, 255), RGB(244, 246, 250),
                             RGB(255, 255, 255), RGB(236, 240, 247),
                             RGB(228, 233, 242), RGB(236, 240, 248),
                             RGB(245, 246, 248), RGB(238, 240, 244),
                             RGB(212, 216, 224), RGB(175, 185, 205),
                             RGB(60, 68, 80), RGB(160, 168, 180),
                             RGB(255, 255, 255), 6, hBtnFontReg);
            break;
        }

        DeleteObject(hBtnFontBold);
        DeleteObject(hBtnFontSemi);
        DeleteObject(hBtnFontReg);
        return TRUE;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);

        if (id == IDC_EDIT_SEARCH && code == EN_CHANGE) {
            PopulateListView();
            break;
        }

        switch (id) {
        case IDC_BTN_PUSHALBUM: OnPushAlbumClicked(); break;
        case IDC_BTN_ADDTRACKS: OnAddTracksClicked(); break;
        case IDC_BTN_EXPORT:    ExportSelectedTracks(); break;
        case IDC_BTN_REFRESH: {
            int devId = 0;
            char udid[64] = {0};
            if (Apple_FindDevice(&devId, udid, sizeof(udid))) {
                g_currentDeviceId = devId;
                strncpy(g_currentDeviceUdid, udid, sizeof(g_currentDeviceUdid) - 1);
                if (LoadDeviceLibrary()) {
                    g_deviceConnected = 1;
                    PostMessageW(hWnd, WM_APP_DEVICE_CONNECTED, 0, 0);
                }
                PopulateListView();
            } else if (g_deviceConnected && g_currentDeviceId) {
                LoadDeviceLibrary();
                PopulateListView();
            }
            break;
        }
        case IDC_BTN_REPAIRLIB: OnRepairLibraryClicked(); break;
        case IDC_BTN_OPTIONS:   ShowOptionsDialog(); break;
        case IDC_BTN_SYNCQUEUE: CreateThread(NULL, 0, SyncQueueWorker, NULL, 0, NULL); break;
        case IDC_BTN_REMOVE: {
            if (g_activeView != VIEW_TRANSFER_QUEUE) break;
            for (int i = g_queueCount - 1; i >= 0; --i) {
                if (ListView_GetItemState(g_hListView, i, LVIS_SELECTED) & LVIS_SELECTED) {
                    for (int j = i; j < g_queueCount - 1; ++j) g_queue[j] = g_queue[j + 1];
                    g_queueCount--;
                }
            }
            PopulateListView();
            break;
        }
        case IDC_BTN_CLEAR: {
            if (g_activeView != VIEW_TRANSFER_QUEUE) break;
            g_queueCount = 0;
            PopulateListView();
            break;
        }
        case IDM_REVEAL_EXPLORER: {
            if (g_activeView == VIEW_TRANSFER_QUEUE) {
                int row = ListView_GetNextItem(g_hListView, -1, LVNI_SELECTED);
                if (row >= 0 && row < g_queueCount) {
                    RevealInExplorer(g_queue[row].filePath);
                }
            }
            break;
        }
        case IDM_REMOVE_QUEUE: {
            SendMessageW(hWnd, WM_COMMAND, MAKEWPARAM(IDC_BTN_REMOVE, 0), 0);
            break;
        }
        case IDM_CLEAR_QUEUE: {
            SendMessageW(hWnd, WM_COMMAND, MAKEWPARAM(IDC_BTN_CLEAR, 0), 0);
            break;
        }
        case IDM_EXPORT_TRACKS: {
            ExportSelectedTracks();
            break;
        }
        case IDM_COPY_INFO: {
            CopySelectedToClipboard(g_hListView);
            break;
        }
        case IDM_SELECT_ALL: {
            ListView_SetItemState(g_hListView, -1, LVIS_SELECTED, LVIS_SELECTED);
            break;
        }
        case IDM_REFRESH_LIB: {
            SendMessageW(hWnd, WM_COMMAND, MAKEWPARAM(IDC_BTN_REFRESH, 0), 0);
            break;
        }
        case IDM_DELETE_DEVICE: {
            OnDeleteDeviceTracksClicked();
            break;
        }
        case IDM_REENCODE_DEVICE: {
            OnReencodeLibraryClicked(1);
            break;
        }
        }
        break;
    }

    case WM_CONTEXTMENU: {
        HWND hTarget = (HWND)wParam;
        if (hTarget == g_hListView) {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            if (pt.x == -1 && pt.y == -1) {
                RECT rc;
                GetWindowRect(g_hListView, &rc);
                pt.x = rc.left + 50; pt.y = rc.top + 50;
            }

            HMENU hMenu = CreatePopupMenu();
            int selCount = ListView_GetSelectedCount(g_hListView);

            if (g_activeView == VIEW_TRANSFER_QUEUE) {
                if (selCount > 0) {
                    AppendMenuW(hMenu, MF_STRING, IDM_REVEAL_EXPLORER, L"📂 Reveal in File Explorer\tDouble-Click");
                    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
                    AppendMenuW(hMenu, MF_STRING, IDM_REMOVE_QUEUE, L"❌ Remove Selected\tDel");
                }
                AppendMenuW(hMenu, MF_STRING, IDM_CLEAR_QUEUE, L"🧹 Clear Entire Queue");
                AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
                AppendMenuW(hMenu, MF_STRING, IDM_COPY_INFO, L"📋 Copy Song Info\tCtrl+C");
                AppendMenuW(hMenu, MF_STRING, IDM_SELECT_ALL, L"Select All\tCtrl+A");
            } else {
                if (selCount > 0) {
                    AppendMenuW(hMenu, MF_STRING, IDM_EXPORT_TRACKS, L"📥 Export Selected Tracks to PC...");
                    AppendMenuW(hMenu, MF_STRING, IDM_REENCODE_DEVICE, L"🗜 Re-encode Selected to AAC...");
                    AppendMenuW(hMenu, MF_STRING, IDM_DELETE_DEVICE, L"🗑 Delete Selected Tracks from iPhone\tDel");
                    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
                }
                AppendMenuW(hMenu, MF_STRING, IDM_COPY_INFO, L"📋 Copy Song Info\tCtrl+C");
                AppendMenuW(hMenu, MF_STRING, IDM_SELECT_ALL, L"Select All\tCtrl+A");
                AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
                AppendMenuW(hMenu, MF_STRING, IDM_REFRESH_LIB, L"🔄 Refresh Library\tF5");
            }

            TrackPopupMenu(hMenu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hWnd, NULL);
            DestroyMenu(hMenu);
            break;
        }
        break;
    }

    // Sidebar Node Selection Switcher & ListView Notifications
    case WM_NOTIFY: {
        LPNMHDR pnmh = (LPNMHDR)lParam;
        if (pnmh->idFrom == IDC_TREE_SIDEBAR && pnmh->code == NM_CUSTOMDRAW) {
            LPNMTVCUSTOMDRAW lptvcd = (LPNMTVCUSTOMDRAW)lParam;
            switch (lptvcd->nmcd.dwDrawStage) {
            case CDDS_PREPAINT: return CDRF_NOTIFYITEMDRAW;
            case CDDS_ITEMPREPAINT: {
                HTREEITEM hItem = (HTREEITEM)lptvcd->nmcd.dwItemSpec;
                if (hItem == TreeView_GetSelection(g_hSidebar)) {
                    lptvcd->clrTextBk = COLOR_SIDEBAR_SEL;
                    lptvcd->clrText = RGB(12, 65, 145);
                } else {
                    lptvcd->clrTextBk = COLOR_SIDEBAR_BG;
                    lptvcd->clrText = RGB(36, 42, 54);
                }
                return CDRF_DODEFAULT;
            }
            }
        } else if (pnmh->idFrom == IDC_TREE_SIDEBAR && pnmh->code == TVN_SELCHANGEDW) {
            LPNMTREEVIEWW pnmtv = (LPNMTREEVIEWW)lParam;
            wchar_t text[64] = {0};
            TVITEMW item;
            item.hItem = pnmtv->itemNew.hItem;
            item.mask = TVIF_TEXT;
            item.pszText = text;
            item.cchTextMax = 64;
            SendMessageW(g_hSidebar, TVM_GETITEMW, 0, (LPARAM)&item);

            if (wcsstr(text, L"Library")) {
                SwitchView(VIEW_DEVICE_LIBRARY);
            } else if (wcsstr(text, L"Queue") || wcsstr(text, L"Transfer")) {
                SwitchView(VIEW_TRANSFER_QUEUE);
            }
        } else if (pnmh->idFrom == IDC_LIST_MAIN && pnmh->code == NM_CUSTOMDRAW) {
            LPNMLVCUSTOMDRAW lplvcd = (LPNMLVCUSTOMDRAW)lParam;
            switch (lplvcd->nmcd.dwDrawStage) {
            case CDDS_PREPAINT: return CDRF_NOTIFYITEMDRAW;
            case CDDS_ITEMPREPAINT: {
                int row = (int)lplvcd->nmcd.dwItemSpec;
                int isSel = (ListView_GetItemState(g_hListView, row, LVIS_SELECTED) & LVIS_SELECTED);
                int hasFocus = (GetFocus() == g_hListView);

                if (isSel) {
                    if (hasFocus) {
                        lplvcd->clrTextBk = COLOR_ZEBRA_SEL;
                        lplvcd->clrText = RGB(255, 255, 255);
                    } else {
                        lplvcd->clrTextBk = RGB(228, 236, 246);
                        lplvcd->clrText = RGB(24, 32, 45);
                    }
                } else {
                    lplvcd->clrTextBk = (row % 2 == 0) ? COLOR_ZEBRA_EVEN : COLOR_ZEBRA_ODD;
                    if (g_activeView == VIEW_TRANSFER_QUEUE && row < g_queueCount) {
                        if (g_queue[row].isDuplicate) lplvcd->clrText = RGB(175, 105, 20);
                        else if (g_queue[row].status == STATUS_SYNCED) lplvcd->clrText = COLOR_TEXT_SUCCESS;
                        else lplvcd->clrText = COLOR_TEXT_PRIMARY;
                    } else {
                        lplvcd->clrText = COLOR_TEXT_PRIMARY;
                    }
                }
                return CDRF_DODEFAULT;
            }
            }
        } else if (pnmh->idFrom == IDC_LIST_MAIN && pnmh->code == NM_DBLCLK) {
            if (g_activeView == VIEW_TRANSFER_QUEUE) {
                LPNMITEMACTIVATE pnmia = (LPNMITEMACTIVATE)lParam;
                if (pnmia->iItem >= 0 && pnmia->iItem < g_queueCount) {
                    RevealInExplorer(g_queue[pnmia->iItem].filePath);
                }
            } else {
                ExportSelectedTracks();
            }
        } else if (pnmh->idFrom == IDC_LIST_MAIN && pnmh->code == LVN_COLUMNCLICK) {
            LPNMLISTVIEW pnmv = (LPNMLISTVIEW)lParam;
            if (g_activeView == VIEW_DEVICE_LIBRARY && g_deviceTracks && g_deviceTrackCount > 0) {
                int col = pnmv->iSubItem;
                if (g_libSortCol == col) g_libSortAsc = !g_libSortAsc;
                else { g_libSortCol = col; g_libSortAsc = 1; }
                qsort(g_deviceTracks, (size_t)g_deviceTrackCount, sizeof(DeviceTrack), CompareDeviceTracks);
                PopulateListView();
            }
        } else if (pnmh->idFrom == IDC_LIST_MAIN && pnmh->code == LVN_KEYDOWN) {
            LPNMLVKEYDOWN pnkd = (LPNMLVKEYDOWN)lParam;
            if (pnkd->wVKey == VK_DELETE) {
                if (g_activeView == VIEW_TRANSFER_QUEUE) {
                    SendMessageW(hWnd, WM_COMMAND, MAKEWPARAM(IDC_BTN_REMOVE, 0), 0);
                } else if (g_activeView == VIEW_DEVICE_LIBRARY) {
                    OnDeleteDeviceTracksClicked();
                }
            }
        } else if (pnmh->idFrom == IDC_LIST_MAIN && pnmh->code == LVN_ITEMCHANGED) {
            LPNMLISTVIEW pnmv = (LPNMLISTVIEW)lParam;
            if (pnmv && (pnmv->uChanged & LVIF_STATE)) {
                if ((pnmv->uNewState & LVIS_SELECTED) || (ListView_GetSelectedCount(g_hListView) == 0)) {
                    int selCount = ListView_GetSelectedCount(g_hListView);
                    if (g_activeView == VIEW_DEVICE_LIBRARY) {
                        if (selCount > 0) {
                            swprintf(g_statusText, 256, L"%d tracks • %d selected", g_deviceTrackCount, selCount);
                        } else {
                            swprintf(g_statusText, 256, L"%d tracks in device library", g_deviceTrackCount);
                        }
                        RECT rcClient; GetClientRect(hWnd, &rcClient);
                        RECT rcBottom = {180, rcClient.bottom - 40, rcClient.right - 260, rcClient.bottom};
                        InvalidateRect(hWnd, &rcBottom, FALSE);
                    }
                    UpdateSelectedArtworkPreview();
                }
            }
        }
        break;
    }

    case WM_DROPFILES: {
        HDROP hDrop = (HDROP)wParam;
        int prevCount = g_queueCount;
        g_lastSkippedDuplicates = 0;
        UINT fileCount = DragQueryFileW(hDrop, 0xFFFFFFFF, NULL, 0);
        for (UINT i = 0; i < fileCount; ++i) {
            wchar_t path[MAX_PATH];
            DragQueryFileW(hDrop, i, path, MAX_PATH);
            DWORD attr = GetFileAttributesW(path);
            if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
                AddFolderToQueue(path);
            } else {
                AddFileToQueue(path);
            }
        }
        DragFinish(hDrop);

        int added = g_queueCount - prevCount;
        if (added > 0) {
            CheckDuplicates();
            SwitchView(VIEW_TRANSFER_QUEUE);
            SendMessageW(g_hSidebar, TVM_SELECTITEM, TVGN_CARET, (LPARAM)g_hItemQueue);
        } else if (g_lastSkippedDuplicates > 0) {
            swprintf(g_statusText, 256, L"%d dropped track%ls already on your iPhone (0 added to queue).",
                     g_lastSkippedDuplicates, g_lastSkippedDuplicates == 1 ? L" is" : L"s are");
            RECT rcClient; GetClientRect(hWnd, &rcClient);
            RECT rcBottom = { 0, rcClient.bottom - 36, rcClient.right, rcClient.bottom };
            InvalidateRect(hWnd, &rcBottom, TRUE);
        }
        break;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);

        RECT clientRc;
        GetClientRect(hWnd, &clientRc);

        // 1. Top Modern Header Bar
        RECT rcHeader = clientRc;
        rcHeader.bottom = 52;
        DrawGradient(hdc, rcHeader, COLOR_TOOLBAR_TOP, COLOR_TOOLBAR_BOT);

        // Top subtle highlight sheen
        HPEN hSheenPen = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
        HGDIOBJ oldPen = SelectObject(hdc, hSheenPen);
        MoveToEx(hdc, 0, 0, NULL); LineTo(hdc, clientRc.right, 0);

        // Bottom dividing border
        HPEN hLinePen = CreatePen(PS_SOLID, 1, COLOR_BORDER_LINE);
        SelectObject(hdc, hLinePen);
        MoveToEx(hdc, 0, 51, NULL); LineTo(hdc, clientRc.right, 51);
        SelectObject(hdc, oldPen);
        DeleteObject(hSheenPen);
        DeleteObject(hLinePen);

        // Glossy Connection Status Pill on Left Header
        RECT rcPill = { 14, 9, 185, 43 };
        HRGN pillRgn = CreateRoundRectRgn(rcPill.left, rcPill.top, rcPill.right + 1, rcPill.bottom + 1, 14, 14);
        SelectClipRgn(hdc, pillRgn);

        if (g_deviceConnected) {
            DrawGradient(hdc, rcPill, RGB(242, 253, 245), RGB(225, 248, 232));
        } else {
            DrawGradient(hdc, rcPill, RGB(250, 251, 252), RGB(241, 243, 246));
        }
        SelectClipRgn(hdc, NULL);
        DeleteObject(pillRgn);

        // Pill border
        HPEN pillBorder = CreatePen(PS_SOLID, 1, g_deviceConnected ? RGB(167, 243, 208) : RGB(225, 229, 235));
        HGDIOBJ oldPillPen = SelectObject(hdc, pillBorder);
        HGDIOBJ oldPillBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        RoundRect(hdc, rcPill.left, rcPill.top, rcPill.right, rcPill.bottom, 14, 14);
        SelectObject(hdc, oldPillBrush);
        SelectObject(hdc, oldPillPen);
        DeleteObject(pillBorder);

        // Status Indicator Dot
        int dotX = 28;
        int dotY = 26;
        if (g_deviceConnected) {
            // Soft green outer glow
            HBRUSH glowBrush = CreateSolidBrush(RGB(167, 243, 208));
            HGDIOBJ oldB = SelectObject(hdc, glowBrush);
            HPEN glowPen = CreatePen(PS_SOLID, 1, RGB(110, 231, 183));
            HGDIOBJ oldP = SelectObject(hdc, glowPen);
            Ellipse(hdc, dotX - 5, dotY - 5, dotX + 6, dotY + 6);

            // Bright emerald core
            HBRUSH dotBrush = CreateSolidBrush(RGB(16, 185, 129));
            SelectObject(hdc, dotBrush);
            HPEN dotPen = CreatePen(PS_SOLID, 1, RGB(5, 150, 105));
            SelectObject(hdc, dotPen);
            Ellipse(hdc, dotX - 3, dotY - 3, dotX + 4, dotY + 4);

            SelectObject(hdc, oldB);
            SelectObject(hdc, oldP);
            DeleteObject(glowBrush);
            DeleteObject(glowPen);
            DeleteObject(dotBrush);
            DeleteObject(dotPen);
        } else {
            HBRUSH dotBrush = CreateSolidBrush(RGB(156, 163, 175));
            HGDIOBJ oldB = SelectObject(hdc, dotBrush);
            HPEN dotPen = CreatePen(PS_SOLID, 1, RGB(107, 114, 128));
            HGDIOBJ oldP = SelectObject(hdc, dotPen);
            Ellipse(hdc, dotX - 4, dotY - 4, dotX + 5, dotY + 5);
            SelectObject(hdc, oldB);
            SelectObject(hdc, oldP);
            DeleteObject(dotBrush);
            DeleteObject(dotPen);
        }

        // Pill text
        SetBkMode(hdc, TRANSPARENT);
        HFONT hPillTitle = CreateFontW(12, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        HFONT hPillSub = CreateFontW(10, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                     CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        SelectObject(hdc, hPillTitle);
        SetTextColor(hdc, g_deviceConnected ? RGB(20, 83, 45) : RGB(75, 85, 99));
        RECT rcPillTitle = { 42, 12, rcPill.right - 6, 26 };
        DrawTextW(hdc, g_deviceConnected ? L"iPhone Connected" : L"iPhone Offline", -1, &rcPillTitle, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

        SelectObject(hdc, hPillSub);
        SetTextColor(hdc, g_deviceConnected ? RGB(22, 101, 52) : RGB(107, 114, 128));
        RECT rcPillSub = { 42, 26, rcPill.right - 6, 40 };
        DrawTextW(hdc, g_deviceConnected ? L"USB High-Speed • Ready" : L"Connect via USB cable", -1, &rcPillSub, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

        DeleteObject(hPillTitle);
        DeleteObject(hPillSub);

        // Modern Pill Search Capsule in Header
        if (g_hSearchEdit && IsWindowVisible(g_hSearchEdit)) {
            RECT rcEdit;
            GetWindowRect(g_hSearchEdit, &rcEdit);
            MapWindowPoints(NULL, hWnd, (LPPOINT)&rcEdit, 2);

            RECT rcCapsule = { rcEdit.left - 24, 11, rcEdit.right + 8, 41 };
            HRGN capRgn = CreateRoundRectRgn(rcCapsule.left, rcCapsule.top, rcCapsule.right + 1, rcCapsule.bottom + 1, 14, 14);
            SelectClipRgn(hdc, capRgn);
            HBRUSH whBrush = CreateSolidBrush(RGB(255, 255, 255));
            FillRect(hdc, &rcCapsule, whBrush);
            DeleteObject(whBrush);
            SelectClipRgn(hdc, NULL);
            DeleteObject(capRgn);

            HPEN capBorder = CreatePen(PS_SOLID, 1, RGB(214, 218, 226));
            HGDIOBJ p1 = SelectObject(hdc, capBorder);
            HGDIOBJ p2 = SelectObject(hdc, GetStockObject(NULL_BRUSH));
            RoundRect(hdc, rcCapsule.left, rcCapsule.top, rcCapsule.right, rcCapsule.bottom, 14, 14);
            SelectObject(hdc, p2);
            SelectObject(hdc, p1);
            DeleteObject(capBorder);

            // Specular top highlight line inside capsule
            HPEN capSheen = CreatePen(PS_SOLID, 1, RGB(248, 250, 253));
            SelectObject(hdc, capSheen);
            MoveToEx(hdc, rcCapsule.left + 7, rcCapsule.top + 1, NULL);
            LineTo(hdc, rcCapsule.right - 7, rcCapsule.top + 1);
            DeleteObject(capSheen);

            // Magnifying Glass Icon (🔍) on left of search capsule
            HFONT hSearchIcoFont = CreateFontW(12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                               CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            SelectObject(hdc, hSearchIcoFont);
            SetTextColor(hdc, RGB(140, 146, 158));
            RECT rcIco = { rcCapsule.left + 7, rcCapsule.top, rcEdit.left - 4, rcCapsule.bottom };
            DrawTextW(hdc, L"🔍", -1, &rcIco, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
            DeleteObject(hSearchIcoFont);
        }

        // Vertical Dividing Line between Sidebar and Main Content
        HPEN hSideDiv = CreatePen(PS_SOLID, 1, COLOR_BORDER_LINE);
        HGDIOBJ oldDivPen = SelectObject(hdc, hSideDiv);
        MoveToEx(hdc, 220, 52, NULL);
        LineTo(hdc, 220, clientRc.bottom - 40);
        SelectObject(hdc, oldDivPen);
        DeleteObject(hSideDiv);

        // Beside pill: track count & audio capacity info (when window has sufficient width)
        if (clientRc.right >= 960) {
            HFONT hStatBold = CreateFontW(12, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                          CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            HFONT hStatMuted = CreateFontW(11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            SelectObject(hdc, hStatBold);
            SetTextColor(hdc, RGB(30, 36, 46));
            RECT rcLibStat = { 198, 12, 320, 26 };
            wchar_t tcStr[64];
            swprintf(tcStr, 64, L"%d tracks", g_deviceTrackCount);
            DrawTextW(hdc, tcStr, -1, &rcLibStat, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

            SelectObject(hdc, hStatMuted);
            SetTextColor(hdc, COLOR_TEXT_MUTED);
            RECT rcLibSub = { 198, 26, 320, 40 };
            wchar_t gbStr[64];
            swprintf(gbStr, 64, L"%.2f GB on device", (double)g_deviceAudioTotalBytes / (1024.0 * 1024.0 * 1024.0));
            DrawTextW(hdc, gbStr, -1, &rcLibSub, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

            DeleteObject(hStatBold);
            DeleteObject(hStatMuted);
        }

        // 2. Bottom Status Bar
        RECT rcBottom = clientRc;
        rcBottom.top = clientRc.bottom - 40;
        DrawGradient(hdc, rcBottom, COLOR_TOOLBAR_TOP, COLOR_TOOLBAR_BOT);

        HPEN botBorderPen = CreatePen(PS_SOLID, 1, COLOR_BORDER_LINE);
        HGDIOBJ oldBotPen = SelectObject(hdc, botBorderPen);
        MoveToEx(hdc, 0, rcBottom.top, NULL); LineTo(hdc, clientRc.right, rcBottom.top);
        SelectObject(hdc, oldBotPen);
        DeleteObject(botBorderPen);

        // Status Text on Bottom Left
        HFONT hFooterFont = CreateFontW(11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        SelectObject(hdc, hFooterFont);
        SetTextColor(hdc, RGB(70, 78, 92));
        RECT rcStat = { 235, rcBottom.top + 8, clientRc.right - 210, rcBottom.bottom - 6 };
        DrawTextW(hdc, g_statusText, -1, &rcStat, DT_SINGLELINE | DT_LEFT | DT_VCENTER);
        DeleteObject(hFooterFont);

        // Capacity pill on Bottom Right (only in Library View when queue button is hidden)
        if (g_activeView == VIEW_DEVICE_LIBRARY) {
            RECT rcCapPill = { clientRc.right - 180, rcBottom.top + 7, clientRc.right - 15, rcBottom.bottom - 7 };
            HRGN capRgn = CreateRoundRectRgn(rcCapPill.left, rcCapPill.top, rcCapPill.right + 1, rcCapPill.bottom + 1, 10, 10);
            SelectClipRgn(hdc, capRgn);
            DrawGradient(hdc, rcCapPill, RGB(255, 255, 255), RGB(242, 245, 250));
            SelectClipRgn(hdc, NULL);
            DeleteObject(capRgn);

            HPEN capBorder = CreatePen(PS_SOLID, 1, RGB(216, 221, 230));
            HGDIOBJ p1 = SelectObject(hdc, capBorder);
            HGDIOBJ p2 = SelectObject(hdc, GetStockObject(NULL_BRUSH));
            RoundRect(hdc, rcCapPill.left, rcCapPill.top, rcCapPill.right, rcCapPill.bottom, 10, 10);
            SelectObject(hdc, p2);
            SelectObject(hdc, p1);
            DeleteObject(capBorder);

            HFONT hCapFont = CreateFontW(11, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                         CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            SelectObject(hdc, hCapFont);
            SetTextColor(hdc, RGB(45, 52, 65));
            wchar_t capText[64];
            swprintf(capText, 64, L"🎵 Audio: %.2f GB", (double)g_deviceAudioTotalBytes / (1024.0 * 1024.0 * 1024.0));
            DrawTextW(hdc, capText, -1, &rcCapPill, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
            DeleteObject(hCapFont);
        }

        EndPaint(hWnd, &ps);
        break;
    }

    case WM_CLOSE:
        DestroyWindow(hWnd);
        break;

    case WM_DESTROY:
        g_devThreadRunning = 0;
        if (g_hDevThread) {
            WaitForSingleObject(g_hDevThread, 3000);
            CloseHandle(g_hDevThread);
            g_hDevThread = NULL;
        }
        if (g_pPreviewBitmap && pDispose) {
            pDispose((GpImage*)g_pPreviewBitmap);
            g_pPreviewBitmap = NULL;
        }
        CleanupTempArtwork();
        CleanupTempDatabase();
        if (g_deviceTracks) {
            free(g_deviceTracks);
            g_deviceTracks = NULL;
        }
        PostQuitMessage(0);
        break;

    default:
        return DefWindowProcW(hWnd, msg, wParam, lParam);
    }
    return 0;
}

// Dynamic Loader for Apple MobileDevice & SQLite3 DLLs
int InitAppleConduits() {
    GetModuleFileNameA(NULL, g_appDir, MAX_PATH);
    char *lastSlash = strrchr(g_appDir, '\\');
    if (lastSlash) *lastSlash = '\0';
    else snprintf(g_appDir, sizeof(g_appDir), ".");

    char tempDir[MAX_PATH] = {0};
    if (GetTempPathA(MAX_PATH, tempDir) > 0) {
        snprintf(g_localDbPath, sizeof(g_localDbPath), "%sEyeChoons_%lu.db", tempDir, GetCurrentProcessId());
    } else {
        snprintf(g_localDbPath, sizeof(g_localDbPath), "EyeChoons_%lu.tmp", GetCurrentProcessId());
    }
    CleanupStaleTempFiles();

    HMODULE hSql = LoadLibraryA("winsqlite3.dll");
    if (!hSql) hSql = LoadLibraryA("sqlite3.dll");
    if (!hSql) return 0;

    pSqlOpen = (sqlite3_open_t)GetProcAddress(hSql, "sqlite3_open");
    pSqlClose = (sqlite3_close_t)GetProcAddress(hSql, "sqlite3_close");
    pSqlPrepare = (sqlite3_prepare_v2_t)GetProcAddress(hSql, "sqlite3_prepare_v2");
    pSqlStep = (sqlite3_step_t)GetProcAddress(hSql, "sqlite3_step");
    pSqlColInt64 = (sqlite3_column_int64_t)GetProcAddress(hSql, "sqlite3_column_int64");
    pSqlColText = (sqlite3_column_text_t)GetProcAddress(hSql, "sqlite3_column_text");
    pSqlFinalize = (sqlite3_finalize_t)GetProcAddress(hSql, "sqlite3_finalize");
    pSqlExec = (sqlite3_exec_t)GetProcAddress(hSql, "sqlite3_exec");
    pSqlErrMsg = (sqlite3_errmsg_t)GetProcAddress(hSql, "sqlite3_errmsg");
    pSqlBindText = (sqlite3_bind_text_t)GetProcAddress(hSql, "sqlite3_bind_text");
    pSqlBindInt64 = (sqlite3_bind_int64_t)GetProcAddress(hSql, "sqlite3_bind_int64");
    pSqlBindBlob = (sqlite3_bind_blob_t)GetProcAddress(hSql, "sqlite3_bind_blob");
    pSqlReset = (sqlite3_reset_t)GetProcAddress(hSql, "sqlite3_reset");

    // Initialize GDI+ once for lifetime of application
    g_hGdi = LoadLibraryA("gdiplus.dll");
    if (g_hGdi) {
        GdiplusStartup_t pGdiStartup = (GdiplusStartup_t)GetProcAddress(g_hGdi, "GdiplusStartup");
        pGdiShutdown = (GdiplusShutdown_t)GetProcAddress(g_hGdi, "GdiplusShutdown");
        pCreateBmpFromStream = (GdipCreateBitmapFromStream_t)GetProcAddress(g_hGdi, "GdipCreateBitmapFromStream");
        pCreateBmp = (GdipCreateBitmapFromScan0_t)GetProcAddress(g_hGdi, "GdipCreateBitmapFromScan0");
        pGetCtx = (GdipGetImageGraphicsContext_t)GetProcAddress(g_hGdi, "GdipGetImageGraphicsContext");
        pSetInterp = (GdipSetInterpolationMode_t)GetProcAddress(g_hGdi, "GdipSetInterpolationMode");
        pDraw = (GdipDrawImageRectRectI_t)GetProcAddress(g_hGdi, "GdipDrawImageRectRectI");
        pSaveToStream = (GdipSaveImageToStream_t)GetProcAddress(g_hGdi, "GdipSaveImageToStream");
        pDispose = (GdipDisposeImage_t)GetProcAddress(g_hGdi, "GdipDisposeImage");
        pDelCtx = (GdipDeleteGraphics_t)GetProcAddress(g_hGdi, "GdipDeleteGraphics");
        pGetWidth = (GdipGetImageWidth_t)GetProcAddress(g_hGdi, "GdipGetImageWidth");
        pGetHeight = (GdipGetImageHeight_t)GetProcAddress(g_hGdi, "GdipGetImageHeight");
        pGetCtxHdc = (GdipCreateFromHDC_t)GetProcAddress(g_hGdi, "GdipCreateFromHDC");
        pDrawRectI = (GdipDrawImageRectI_t)GetProcAddress(g_hGdi, "GdipDrawImageRectI");
        pCreateBmpFromFile = (GdipCreateBitmapFromFile_t)GetProcAddress(g_hGdi, "GdipCreateBitmapFromFile");

        if (pGdiStartup) {
            GdiplusStartupInput input = {1, NULL, FALSE, FALSE};
            pGdiStartup(&g_gdiToken, &input, NULL);
        }
    }

    return 1;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);

    INITCOMMONCONTROLSEX icex;
    icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icex.dwICC = ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icex);

    if (!InitAppleConduits()) {
        MessageBoxW(NULL,
            L"Database engine (winsqlite3.dll) failed to load.\n\n"
            L"Running in limited offline mode.",
            L"Eye Choons", MB_ICONWARNING | MB_OK);
    }

    LoadAppSettings();

    WNDCLASSEXW wco;
    memset(&wco, 0, sizeof(WNDCLASSEXW));
    wco.cbSize = sizeof(WNDCLASSEXW);
    wco.lpfnWndProc = OptionsWndProc;
    wco.hInstance = hInstance;
    wco.hCursor = LoadCursor(NULL, IDC_ARROW);
    wco.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wco.lpszClassName = L"EyeChoonsOptionsDlg";
    RegisterClassExW(&wco);

    WNDCLASSEXW wca;
    memset(&wca, 0, sizeof(WNDCLASSEXW));
    wca.cbSize = sizeof(WNDCLASSEXW);
    wca.lpfnWndProc = ArtPreviewWndProc;
    wca.hInstance = hInstance;
    wca.hCursor = LoadCursor(NULL, IDC_ARROW);
    wca.hbrBackground = (HBRUSH)GetStockObject(NULL_BRUSH);
    wca.lpszClassName = L"EyeChoonsArtPreview";
    RegisterClassExW(&wca);

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(WNDCLASSEXW));
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"EyeChoonsWndClass";
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);

    if (!RegisterClassExW(&wc)) return 0;

    int scrW = GetSystemMetrics(SM_CXSCREEN);
    int scrH = GetSystemMetrics(SM_CYSCREEN);
    int winW = 1100;
    int winH = 720;
    int posX = (scrW - winW) / 2;
    int posY = (scrH - winH) / 2;

    g_hMainWnd = CreateWindowExW(
        0,
        L"EyeChoonsWndClass",
        L"Eye Choons - iPhone Music Manager",
        WS_OVERLAPPEDWINDOW,
        posX, posY, winW, winH,
        NULL, NULL, hInstance, NULL);

    if (!g_hMainWnd) return 0;

    ShowWindow(g_hMainWnd, SW_SHOWNORMAL);
    UpdateWindow(g_hMainWnd);
    SetForegroundWindow(g_hMainWnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        if (msg.message == WM_KEYDOWN) {
            BOOL ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            BOOL shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (ctrl && (msg.wParam == 'A' || msg.wParam == 'a')) {
                ListView_SetItemState(g_hListView, -1, LVIS_SELECTED, LVIS_SELECTED);
                continue;
            }
            if (ctrl && (msg.wParam == 'C' || msg.wParam == 'c') && GetFocus() == g_hListView) {
                CopySelectedToClipboard(g_hListView);
                continue;
            }
            if (ctrl && (msg.wParam == 'F' || msg.wParam == 'f')) {
                SetFocus(g_hSearchEdit);
                SendMessageW(g_hSearchEdit, EM_SETSEL, 0, -1);
                continue;
            }
            if (ctrl && shift && (msg.wParam == 'O' || msg.wParam == 'o')) {
                OnPushAlbumClicked();
                continue;
            }
            if (ctrl && (msg.wParam == 'O' || msg.wParam == 'o')) {
                OnAddTracksClicked();
                continue;
            }
            if (msg.wParam == VK_F5) {
                SendMessageW(g_hMainWnd, WM_COMMAND, MAKEWPARAM(IDC_BTN_REFRESH, 0), 0);
                continue;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_gdiToken && pGdiShutdown) pGdiShutdown(g_gdiToken);
    if (g_hGdi) FreeLibrary(g_hGdi);
    WSACleanup();
    CoUninitialize();

    return (int)msg.wParam;
}
