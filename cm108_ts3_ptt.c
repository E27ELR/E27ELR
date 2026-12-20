#define _WIN32_WINNT 0x0600
#define WIN32_LEAN_AND_MEAN

#include "ts3plugin.h"
#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")

/*
 * Configuration defaults. These are intentionally illustrative choices, not
 * values supplied by the CM108 datasheet or by the user. Override them here
 * or with CMake target_compile_definitions.
 */
#ifndef CM108_VID
#define CM108_VID 0x0D8Cu
#endif
#ifndef CM108_PID
#define CM108_PID_MIN 0x0008u
#define CM108_PID_MAX 0x000Fu
#endif
#ifndef CM108_GPIO_NUMBER
#define CM108_GPIO_NUMBER 3u
#endif
#ifndef CM108_ASSERTED_HIGH
#define CM108_ASSERTED_HIGH 1
#endif
#ifndef CM108_TARGET_CHANNEL_ID
#define CM108_TARGET_CHANNEL_ID 0ULL
#endif
#ifndef CM108_REPORT_ID
#define CM108_REPORT_ID 0u
#endif
#ifndef CM108_REPORT_DATA_BYTES
#define CM108_REPORT_DATA_BYTES 4u
#endif
#ifndef CM108_REPORT_BUFFER_INCLUDES_ID
#define CM108_REPORT_BUFFER_INCLUDES_ID 1
#endif
#ifndef CM108_REQUIRE_OUTPUT_LENGTH_MATCH
#define CM108_REQUIRE_OUTPUT_LENGTH_MATCH 0
#endif
#ifndef PTT_TX_DELAY_MS
#define PTT_TX_DELAY_MS 0u
#endif
#ifndef PTT_HANG_MS
#define PTT_HANG_MS 300u
#endif
#ifndef PTT_WATCHDOG_MS
#define PTT_WATCHDOG_MS 120000u
#endif

#if CM108_GPIO_NUMBER < 1 || CM108_GPIO_NUMBER > 4
#error CM108_GPIO_NUMBER must be 1, 2, 3, or 4
#endif
#if CM108_REPORT_DATA_BYTES != 4
#error This source currently writes the four CM108 output bytes OR0..OR3
#endif

#if CM108_REPORT_BUFFER_INCLUDES_ID
#define CM108_REPORT_BUFFER_BYTES (CM108_REPORT_DATA_BYTES + 1u)
#else
#define CM108_REPORT_BUFFER_BYTES (CM108_REPORT_DATA_BYTES)
#endif

#ifndef STATUS_TALKING
#define STATUS_TALKING 1
#endif

#ifdef _WIN32
#define TS3PLUGIN_EXPORT __declspec(dllexport)
#else
#define TS3PLUGIN_EXPORT
#endif

#define MAX_TRACKED_TALKERS 128

typedef struct TalkerEntry {
    uint64 serverConnectionHandlerID;
    anyID clientID;
} TalkerEntry;

static struct TS3Functions g_ts3;
static CRITICAL_SECTION g_stateLock;
static HANDLE g_workerThread = NULL;
static LONG g_workerStop = 0;
static BOOL g_pluginInitialized = FALSE;

static TalkerEntry g_talkers[MAX_TRACKED_TALKERS];
static unsigned int g_talkerCount = 0;
static BOOL g_pttAsserted = FALSE;
static BOOL g_watchdogTripped = FALSE;
static ULONGLONG g_pttAssertedAt = 0;
static ULONGLONG g_noTalkersSince = 0;
static ULONGLONG g_talkersSince = 0;

static HANDLE g_hidHandle = INVALID_HANDLE_VALUE;
static USHORT g_hidOutputReportLength = 0;

static void debug_text(const char* text) {
    OutputDebugStringA(text);
}

static int target_channel_is_configured(void) {
    /* Mode B: PTT is permitted only in the configured TeamSpeak channel. */
    return ((uint64)CM108_TARGET_CHANNEL_ID) != 0;
}

static void close_hid_device(void) {
    if (g_hidHandle != INVALID_HANDLE_VALUE) {
        CloseHandle(g_hidHandle);
        g_hidHandle = INVALID_HANDLE_VALUE;
    }
    g_hidOutputReportLength = 0;
}

static HANDLE find_cm108_hid_device(USHORT* outputReportLength) {
    GUID hidGuid;
    HDEVINFO deviceInfo;
    DWORD index;
    HANDLE result = INVALID_HANDLE_VALUE;

    HidD_GetHidGuid(&hidGuid);
    deviceInfo = SetupDiGetClassDevsW(&hidGuid, NULL, NULL,
                                      DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (deviceInfo == INVALID_HANDLE_VALUE) {
        return INVALID_HANDLE_VALUE;
    }

    for (index = 0; ; ++index) {
        SP_DEVICE_INTERFACE_DATA interfaceData;
        DWORD detailBytes = 0;
        PSP_DEVICE_INTERFACE_DETAIL_DATA_W detailData;
        HANDLE candidate;
        HIDD_ATTRIBUTES attributes;
        PHIDP_PREPARSED_DATA preparsedData = NULL;
        HIDP_CAPS caps;

        ZeroMemory(&interfaceData, sizeof(interfaceData));
        interfaceData.cbSize = sizeof(interfaceData);
        if (!SetupDiEnumDeviceInterfaces(deviceInfo, NULL, &hidGuid, index,
                                         &interfaceData)) {
            break;
        }

        SetupDiGetDeviceInterfaceDetailW(deviceInfo, &interfaceData, NULL, 0,
                                         &detailBytes, NULL);
        if (detailBytes == 0) {
            continue;
        }
        detailData = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)malloc(detailBytes);
        if (!detailData) {
            continue;
        }
        detailData->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(deviceInfo, &interfaceData, detailData,
                                              detailBytes, NULL, NULL)) {
            free(detailData);
            continue;
        }

        candidate = CreateFileW(detailData->DevicePath,
                                GENERIC_READ | GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING, 0, NULL);
        free(detailData);
        if (candidate == INVALID_HANDLE_VALUE) {
            continue;
        }

        ZeroMemory(&attributes, sizeof(attributes));
        attributes.Size = sizeof(attributes);
        if (!HidD_GetAttributes(candidate, &attributes) ||
            attributes.VendorID != (USHORT)CM108_VID ||
            attributes.ProductID != (USHORT)CM108_PID) {
            CloseHandle(candidate);
            continue;
        }

        /* The descriptor is consulted for diagnostics/adaptation. The
         * attached CM108 material specifies a 48-byte report descriptor and
         * a 4-byte interrupt-IN packet, but it does not specify a USB report ID. */
        if (!HidD_GetPreparsedData(candidate, &preparsedData) ||
            HidP_GetCaps(preparsedData, &caps) != HIDP_STATUS_SUCCESS) {
            if (preparsedData) {
                HidD_FreePreparsedData(preparsedData);
            }
            CloseHandle(candidate);
            continue;
        }
        if (outputReportLength) {
            *outputReportLength = caps.OutputReportByteLength;
        }
        HidD_FreePreparsedData(preparsedData);
        result = candidate;
        break;
    }

    SetupDiDestroyDeviceInfoList(deviceInfo);
    return result;
}

static int ensure_hid_device(void) {
    if (g_hidHandle != INVALID_HANDLE_VALUE) {
        return 1;
    }
    g_hidHandle = find_cm108_hid_device(&g_hidOutputReportLength);
    if (g_hidHandle == INVALID_HANDLE_VALUE) {
        return 0;
    }
    if (g_hidOutputReportLength != (USHORT)CM108_REPORT_BUFFER_BYTES) {
        debug_text("cm108_ts3_ptt: HID output report length differs from configured buffer; inspect the descriptor.\n");
#if CM108_REQUIRE_OUTPUT_LENGTH_MATCH
        close_hid_device();
        return 0;
#endif
    }
    return 1;
}

static int write_cm108_gpio_level(int asserted) {
    unsigned char report[CM108_REPORT_BUFFER_BYTES];
    unsigned int base = CM108_REPORT_BUFFER_INCLUDES_ID ? 1u : 0u;
    unsigned char gpioMask = (unsigned char)(1u << (CM108_GPIO_NUMBER - 1u));
    unsigned int i;

    if (!ensure_hid_device()) {
        return 0;
    }

    for (i = 0; i < (unsigned int)sizeof(report); ++i) {
        report[i] = 0;
    }

    /* Windows HID output buffers conventionally reserve byte 0 for the
     * report ID. Report ID 0 is used here as an explicit, adaptable default;
     * the CM108 material does not confirm a report-ID value. Set
     * CM108_REPORT_BUFFER_INCLUDES_ID to 0 if the actual descriptor/board
     * expects the four CM108 bytes with no leading report-ID byte. */
    if (CM108_REPORT_BUFFER_INCLUDES_ID) {
        report[0] = (unsigned char)CM108_REPORT_ID;
    }

    /* Datasheet register mapping: OR0 at byte 0, OR1 at byte 1, OR2 at
     * byte 2, OR3 at byte 3. OR0[7:6]=00 selects GPO use; OR2[3:0]
     * selects GPIO4..GPIO1 direction; OR1[3:0] selects output levels. */
    report[base + 0u] = 0x00u;                         /* HID_OR0: GPO */
    report[base + 1u] = asserted && CM108_ASSERTED_HIGH ? gpioMask : 0x00u;
    if (!CM108_ASSERTED_HIGH) {
        report[base + 1u] = asserted ? 0x00u : gpioMask;
    }
    report[base + 2u] = gpioMask;                     /* selected pin output */
    report[base + 3u] = 0x00u;

    if (!HidD_SetOutputReport(g_hidHandle, report, (ULONG)sizeof(report))) {
        close_hid_device();
        return 0;
    }
    return 1;
}

static void set_ptt_state(int asserted) {
    if (write_cm108_gpio_level(asserted)) {
        g_pttAsserted = asserted ? TRUE : FALSE;
        if (g_pttAsserted) {
            g_pttAssertedAt = GetTickCount64();
        } else {
            g_pttAssertedAt = 0;
        }
    }
}

static int find_talker(uint64 serverConnectionHandlerID, anyID clientID) {
    unsigned int i;
    for (i = 0; i < g_talkerCount; ++i) {
        if (g_talkers[i].serverConnectionHandlerID == serverConnectionHandlerID &&
            g_talkers[i].clientID == clientID) {
            return (int)i;
        }
    }
    return -1;
}

static void remove_talker_at(unsigned int index) {
    if (index >= g_talkerCount) {
        return;
    }
    if (index + 1u < g_talkerCount) {
        memmove(&g_talkers[index], &g_talkers[index + 1u],
                (g_talkerCount - index - 1u) * sizeof(g_talkers[0]));
    }
    --g_talkerCount;
}

static void remove_talker(uint64 serverConnectionHandlerID, anyID clientID) {
    int index = find_talker(serverConnectionHandlerID, clientID);
    if (index >= 0) {
        remove_talker_at((unsigned int)index);
    }
}

static void add_talker(uint64 serverConnectionHandlerID, anyID clientID) {
    if (find_talker(serverConnectionHandlerID, clientID) >= 0 ||
        g_talkerCount >= MAX_TRACKED_TALKERS) {
        return;
    }
    if (g_talkerCount == 0) {
        g_talkersSince = GetTickCount64();
    }
    g_talkers[g_talkerCount].serverConnectionHandlerID = serverConnectionHandlerID;
    g_talkers[g_talkerCount].clientID = clientID;
    ++g_talkerCount;
}

static void prune_talkers_outside_target_channel(void) {
    unsigned int i = 0;
    while (i < g_talkerCount) {
        anyID currentChannel = 0;
        unsigned int error;
        if (!target_channel_is_configured() || !g_ts3.getChannelOfClient) {
            g_talkerCount = 0;
            return;
        }
        error = g_ts3.getChannelOfClient(g_talkers[i].serverConnectionHandlerID,
                                         g_talkers[i].clientID, &currentChannel);
        if (error != ERROR_ok || currentChannel != (anyID)CM108_TARGET_CHANNEL_ID) {
            remove_talker_at(i);
        } else {
            ++i;
        }
    }
}

static DWORD WINAPI ptt_worker(LPVOID unused) {
    (void)unused;
    while (InterlockedCompareExchange(&g_workerStop, 0, 0) == 0) {
        ULONGLONG now;
        EnterCriticalSection(&g_stateLock);
        now = GetTickCount64();
        prune_talkers_outside_target_channel();

        if (g_talkerCount > 0) {
            g_noTalkersSince = 0;
            if (g_watchdogTripped) {
                /* A watchdog trip blocks re-arming until all talkers stop. */
                if (g_pttAsserted) {
                    set_ptt_state(FALSE);
                }
            } else if (!g_pttAsserted) {
                /* Wait for the configurable pre-transmit delay after the first
                 * eligible talker appears. If everyone stops first, no PTT. */
                if (g_talkersSince == 0) {
                    g_talkersSince = now;
                }
                if (now - g_talkersSince >= (ULONGLONG)PTT_TX_DELAY_MS) {
                    set_ptt_state(TRUE);
                }
            } else if (now - g_pttAssertedAt >= (ULONGLONG)PTT_WATCHDOG_MS) {
                set_ptt_state(FALSE);
                g_watchdogTripped = TRUE;
            }
        } else {
            g_talkersSince = 0;
            if (g_watchdogTripped) {
                g_watchdogTripped = FALSE;
                g_noTalkersSince = now;
                if (g_pttAsserted) {
                    set_ptt_state(FALSE);
                }
            } else if (g_pttAsserted) {
                if (g_noTalkersSince == 0) {
                    g_noTalkersSince = now;
                } else if (now - g_noTalkersSince >= (ULONGLONG)PTT_HANG_MS) {
                    set_ptt_state(FALSE);
                    g_noTalkersSince = 0;
                }
            } else {
                g_noTalkersSince = now;
            }
        }
        LeaveCriticalSection(&g_stateLock);
        Sleep(10);
    }
    return 0;
}

TS3PLUGIN_EXPORT const char* ts3plugin_name(void) {
    return "CM108 Radio PTT Gateway";
}

TS3PLUGIN_EXPORT const char* ts3plugin_version(void) {
    return "1.0";
}

TS3PLUGIN_EXPORT int ts3plugin_apiVersion(void) {
    return 26;
}

TS3PLUGIN_EXPORT const char* ts3plugin_author(void) {
    return "RoIP Gateway Developer";
}

TS3PLUGIN_EXPORT const char* ts3plugin_description(void) {
    return "Controls CM108 GPIO3 for remote TeamSpeak speech events in the configured channel.";
}

TS3PLUGIN_EXPORT void ts3plugin_setFunctionPointers(const struct TS3Functions funcs) {
    g_ts3 = funcs;
}

TS3PLUGIN_EXPORT void ts3plugin_registerPluginID(const char* id) {
    (void)id;
}

TS3PLUGIN_EXPORT int ts3plugin_offersConfigure(void) {
    return 0;
}

TS3PLUGIN_EXPORT void ts3plugin_configure(void* handle, void* qParentWidget) {
    (void)handle;
    (void)qParentWidget;
}

TS3PLUGIN_EXPORT void ts3plugin_init(void) {
    InitializeCriticalSection(&g_stateLock);
    g_talkerCount = 0;
    g_pttAsserted = FALSE;
    g_watchdogTripped = FALSE;
    g_pttAssertedAt = 0;
    g_noTalkersSince = 0;
    g_talkersSince = 0;
    InterlockedExchange(&g_workerStop, 0);
    g_pluginInitialized = TRUE;

    /* Best-effort safe state on startup. The worker retries if the HID is not
     * present yet. The external radio interface must still be isolated. */
    EnterCriticalSection(&g_stateLock);
    set_ptt_state(FALSE);
    LeaveCriticalSection(&g_stateLock);

    g_workerThread = CreateThread(NULL, 0, ptt_worker, NULL, 0, NULL);
}

TS3PLUGIN_EXPORT void ts3plugin_shutdown(void) {
    if (!g_pluginInitialized) {
        return;
    }

    InterlockedExchange(&g_workerStop, 1);
    if (g_workerThread) {
        WaitForSingleObject(g_workerThread, INFINITE);
        CloseHandle(g_workerThread);
        g_workerThread = NULL;
    }

    EnterCriticalSection(&g_stateLock);
    g_talkerCount = 0;
    g_watchdogTripped = FALSE;
    /* Best-effort safe state on shutdown. */
    set_ptt_state(FALSE);
    close_hid_device();
    LeaveCriticalSection(&g_stateLock);
    DeleteCriticalSection(&g_stateLock);
    g_pluginInitialized = FALSE;
}

TS3PLUGIN_EXPORT void ts3plugin_onTalkStatusChangeEvent(uint64 serverConnectionHandlerID,
                                                         int status,
                                                         int isReceivedWhisper,
                                                         anyID clientID) {
    anyID ownClientID = 0;
    anyID channelID = 0;

    if (!g_pluginInitialized || !target_channel_is_configured()) {
        return;
    }

    EnterCriticalSection(&g_stateLock);

    /* A stop event always removes a tracked speaker. A whisper is never added. */
    if (status != STATUS_TALKING) {
        remove_talker(serverConnectionHandlerID, clientID);
        LeaveCriticalSection(&g_stateLock);
        return;
    }
    if (isReceivedWhisper || !g_ts3.getClientID || !g_ts3.getChannelOfClient) {
        LeaveCriticalSection(&g_stateLock);
        return;
    }
    if (g_ts3.getClientID(serverConnectionHandlerID, &ownClientID) != ERROR_ok ||
        clientID == ownClientID ||
        g_ts3.getChannelOfClient(serverConnectionHandlerID, clientID, &channelID) != ERROR_ok ||
        channelID != (anyID)CM108_TARGET_CHANNEL_ID) {
        LeaveCriticalSection(&g_stateLock);
        return;
    }

    /* Multiple remote speakers are tracked independently. */
    add_talker(serverConnectionHandlerID, clientID);
    LeaveCriticalSection(&g_stateLock);
}
