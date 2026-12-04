#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <Xinput.h>

#include <stdio.h>

#include "input/o_input_internal.h"
#include "core/o_typedefs.h"

#define KEY_IS_DOWN(vk) ((GetKeyState(vk) & 0x8000) != 0)
#define KEY_IS_TOGGLED(vk) ((GetKeyState(vk) & 0x0001) != 0)
#define GET_SCAN_CODE(lparam) ((uint16_t)LOBYTE(HIWORD(lparam)))
#define GET_KEY_IS_REPEAT(lparam) ((HIWORD(lparam) & KF_REPEAT) != 0)

#define UNICODE_DELETE 0x7F
#define UNICODE_FIRST_PRINTABLE 0x20
#define UNICODE_PRIVATE_USE_FIRST 0xE000
#define UNICODE_PRIVATE_USE_LAST 0xF8FF
#define UTF16_HIGH_SURROGATE_FIRST 0xD800
#define UTF16_LOW_SURROGATE_FIRST 0xDC00
#define UTF16_SURROGATE_PAYLOAD_BITS 10
#define UTF16_SUPPLEMENTARY_PLANE_FIRST 0x10000

typedef DWORD WINAPI xinput_get_state(DWORD dwUserIndex, XINPUT_STATE* pState);
typedef DWORD WINAPI xinput_set_state(DWORD dwUserIndex, XINPUT_VIBRATION* pVibration);
static xinput_get_state *XInputGetState_;
xinput_set_state *XInputSetState_;
#define XInputGetState XInputGetState_
#define XInputSetState XInputSetState_

#define UNUSED(obj) (void)obj

DWORD WINAPI xinput_get_state_stub(DWORD dwUserIndex, XINPUT_STATE *pState) {UNUSED(dwUserIndex); UNUSED(pState); return 0;}
DWORD WINAPI xinput_set_state_stub(DWORD dwUserIndex, XINPUT_VIBRATION *pVibration) {UNUSED(dwUserIndex); UNUSED(pVibration); return 0;}

static struct {
    f32 last_x, last_y;
    bool has_last;
    wchar_t pending_high_surrogate;
} g_ctx;

static inline u32 utf16_decode_pair(u16 high, u16 low) {
    const u32 high_bits = (u32)(high - UTF16_HIGH_SURROGATE_FIRST) << UTF16_SURROGATE_PAYLOAD_BITS;
    const u32 low_bits = (u32)(low - UTF16_LOW_SURROGATE_FIRST);
    return UTF16_SUPPLEMENTARY_PLANE_FIRST + high_bits + low_bits;
}

static inline OModKeys get_modifiers(void) {
    OModKeys mods = 0;
    if (KEY_IS_DOWN(VK_SHIFT)) mods |= O_MOD_SHIFT;
    if (KEY_IS_DOWN(VK_CONTROL)) mods |= O_MOD_CONTROL;
    if (KEY_IS_DOWN(VK_MENU)) mods |= O_MOD_ALT;
    if (KEY_IS_DOWN(VK_LWIN) || KEY_IS_DOWN(VK_RWIN)) mods |= O_MOD_SUPER;
    if (KEY_IS_TOGGLED(VK_CAPITAL)) mods |= O_MOD_CAPS_LOCK;
    return mods;
}

static inline OKey map_key(WPARAM vk) {
    if (vk >= 'A' && vk <= 'Z') return (OKey)(O_KEY_A + (vk - 'A'));
    if (vk >= '0' && vk <= '9') return (OKey)(O_KEY_0 + (vk - '0'));
    switch (vk) {
    case VK_ESCAPE: return O_KEY_ESCAPE;
    case VK_RETURN: return O_KEY_ENTER;
    case VK_TAB: return O_KEY_TAB;
    case VK_BACK: return O_KEY_BACKSPACE;
    case VK_SPACE: return O_KEY_SPACE;
    case VK_LEFT: return O_KEY_LEFT;
    case VK_RIGHT: return O_KEY_RIGHT;
    case VK_UP: return O_KEY_UP;
    case VK_DOWN: return O_KEY_DOWN;
    default: return O_KEY_UNKNOWN;
    }
}

static inline OMouseButton map_mouse_button(UINT msg) {
    switch (msg) {
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: return O_MOUSE_BUTTON_LEFT;
    case WM_RBUTTONDOWN: case WM_RBUTTONUP: return O_MOUSE_BUTTON_RIGHT;
    case WM_MBUTTONDOWN: case WM_MBUTTONUP: return O_MOUSE_BUTTON_MIDDLE;
    default: return O_MOUSE_BUTTON_OTHER;
    }
}

static inline OGamepadButton map_gamepad_button(u16 gamepad) {
    u16 input = 0;
    if(gamepad & XINPUT_GAMEPAD_DPAD_UP) input |= O_GAMEPAD_UP;
    if(gamepad & XINPUT_GAMEPAD_DPAD_DOWN) input |= O_GAMEPAD_DOWN;
    if(gamepad & XINPUT_GAMEPAD_DPAD_LEFT) input |= O_GAMEPAD_LEFT;
    if(gamepad & XINPUT_GAMEPAD_DPAD_RIGHT) input |= O_GAMEPAD_RIGHT;

    if(gamepad & XINPUT_GAMEPAD_START) input |= O_GAMEPAD_START;
    if(gamepad & XINPUT_GAMEPAD_BACK) input |= O_GAMEPAD_BACK;

    if(gamepad & XINPUT_GAMEPAD_LEFT_THUMB) input |= O_GAMEPAD_LEFT_THUMB;
    if(gamepad & XINPUT_GAMEPAD_RIGHT_THUMB) input |= O_GAMEPAD_RIGHT_THUMB;

    if(gamepad & XINPUT_GAMEPAD_LEFT_SHOULDER) input |= O_GAMEPAD_LEFT_SHOULDER;
    if(gamepad & XINPUT_GAMEPAD_RIGHT_SHOULDER) input |= O_GAMEPAD_RIGHT_SHOULDER;

    if(gamepad & XINPUT_GAMEPAD_A) input |= O_GAMEPAD_A;
    if(gamepad & XINPUT_GAMEPAD_B) input |= O_GAMEPAD_B;
    if(gamepad & XINPUT_GAMEPAD_X) input |= O_GAMEPAD_X;
    if(gamepad & XINPUT_GAMEPAD_Y) input |= O_GAMEPAD_Y;
    return input;
}

static inline OInputEvent translate_key(OInputEventKind kind, WPARAM wparam, LPARAM lparam) {
    return (OInputEvent){
        .kind = kind,
        .data.key = {
            .key = map_key(wparam),
            .modifiers = get_modifiers(),
            .native_key_code = GET_SCAN_CODE(lparam),
            .is_repeat = kind == O_INPUT_KEY_DOWN && GET_KEY_IS_REPEAT(lparam),
        },
    };
}

static inline OInputEvent translate_text_input(u32 codepoint) {
    const bool is_control = codepoint < UNICODE_FIRST_PRINTABLE || codepoint == UNICODE_DELETE;
    const bool is_private_use = codepoint >= UNICODE_PRIVATE_USE_FIRST && codepoint <= UNICODE_PRIVATE_USE_LAST;
    if (is_control || is_private_use) return(OInputEvent){0};
    return (OInputEvent){.kind = O_INPUT_TEXT, .data.text = {.codepoints = {codepoint}, .count = 1}};
}

static inline OInputEvent translate_char_input(wchar_t c) {
    if (IS_HIGH_SURROGATE(c)) {
        g_ctx.pending_high_surrogate = c;
        return(OInputEvent){0};
    }

    const wchar_t high = g_ctx.pending_high_surrogate;
    g_ctx.pending_high_surrogate = 0;
    if (IS_SURROGATE_PAIR(high, c)) {
        return translate_text_input(utf16_decode_pair(high, c));
    } else {
        return translate_text_input(c);
    }
}

static inline OInputEvent translate_mouse_move(LPARAM lparam) {
    const f32 x = (f32)GET_X_LPARAM(lparam);
    const f32 y = (f32)GET_Y_LPARAM(lparam);
    const OInputEvent event = {
        .kind = O_INPUT_MOUSE_MOVE,
        .data.move = {
            .x = x,
            .y = y,
            .delta_x = g_ctx.has_last ? x - g_ctx.last_x : 0.0f,
            .delta_y = g_ctx.has_last ? y - g_ctx.last_y : 0.0f,
        },
    };
    g_ctx.last_x = x;
    g_ctx.last_y = y;
    g_ctx.has_last = true;
    return event;
}

static inline OInputEvent translate_mouse_button(OInputEventKind kind, UINT msg, LPARAM lparam) {
    return (OInputEvent){
        .kind = kind,
        .data.button = {
            .button = map_mouse_button(msg),
            .modifiers = get_modifiers(),
            .x = (f32)GET_X_LPARAM(lparam),
            .y = (f32)GET_Y_LPARAM(lparam),
        },
    };
}

static inline OInputEvent translate_scroll(UINT msg, WPARAM wparam) {
    const f32 notches = (f32)GET_WHEEL_DELTA_WPARAM(wparam) / WHEEL_DELTA;
    return (OInputEvent){
        .kind = O_INPUT_MOUSE_SCROLL,
        .data.scroll = {
            .delta_x = msg == WM_MOUSEHWHEEL ? notches : 0.0f,
            .delta_y = msg == WM_MOUSEWHEEL ? notches : 0.0f,
        },
    };
}

static inline OGamepadEvent translate_gamepad_input(XINPUT_GAMEPAD gamepad) {
    return (OGamepadEvent){
        .button = map_gamepad_button(gamepad.wButtons),
        .ltrigger = gamepad.bLeftTrigger,
        .rtrigger = gamepad.bRightTrigger,
        .lthumb_x = gamepad.sThumbLX,
        .lthumb_y = gamepad.sThumbLY,
        .rthumb_x = gamepad.sThumbRX,
        .rthumb_y = gamepad.sThumbRY
    };
}

OInputEvent input_translate_event(void *platformEvent) {
    const MSG *msg = platformEvent;
    OInputEvent event = {0};
    switch (msg->message) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: return translate_key(O_INPUT_KEY_DOWN, msg->wParam, msg->lParam);
    case WM_KEYUP:
    case WM_SYSKEYUP: return translate_key(O_INPUT_KEY_UP, msg->wParam, msg->lParam);
    case WM_CHAR: return translate_char_input((wchar_t)msg->wParam);
    case WM_MOUSEMOVE: return translate_mouse_move(msg->lParam);
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_XBUTTONDOWN: return translate_mouse_button(O_INPUT_MOUSE_DOWN, msg->message, msg->lParam);
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
    case WM_XBUTTONUP: return translate_mouse_button(O_INPUT_MOUSE_UP, msg->message, msg->lParam);
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: return translate_scroll(msg->message, msg->wParam);
    default: break;
    }
    return event;
}

OInputEvent input_get_translated_gamepad_event(void) {
    OInputEvent input = {0};
    XINPUT_STATE controllerState;
    for (DWORD controllerIndex = 0; controllerIndex < XUSER_MAX_COUNT; controllerIndex++) {
        if (XInputGetState(controllerIndex, &controllerState) == ERROR_SUCCESS) {
            input.kind = O_INPUT_GAMEPAD;
            input.data.gamepad[controllerIndex] = translate_gamepad_input(controllerState.Gamepad);
            input.data.gamepad[controllerIndex].online = true;
            input.data.gamepad[controllerIndex].index = controllerIndex;
        }
    }
    return input;
}

void input_get_printed_gamepad_event(OGamepadEvent event, char *buffer, size_t *size) {
    enum { MAX_LINE_LENGTH = 15 };
    if (!buffer) {
        if(size) *size = (MAX_LINE_LENGTH * 9) + 1;
        return;
    }

    char line1[MAX_LINE_LENGTH]  = "gamepad-------\n";
    char line2[MAX_LINE_LENGTH]  = "oooo oooo     \n";
    char line3[MAX_LINE_LENGTH]  = " o          o \n";
    char line4[MAX_LINE_LENGTH]  = " o          o \n";
    char line5[MAX_LINE_LENGTH]  = "    o    o    \n";
    char line6[MAX_LINE_LENGTH]  = "   ooo  ooo   \n";
    char line7[MAX_LINE_LENGTH]  = "    o    o    \n";
    char line8[MAX_LINE_LENGTH]  = "start  :      \n";
    char line9[MAX_LINE_LENGTH]  = "back   :      \n";

    int ltrigger  = event.ltrigger / (UINT8_MAX / 9);
    int rtrigger  = event.rtrigger / (UINT8_MAX / 9);

    if(ltrigger > 0) line3[1] = '0' + ltrigger;
    if(rtrigger > 0) line3[12] = '0' + rtrigger;

    int lthumbx   = event.lthumb_x / (INT16_MAX / 9);
    int lthumby   = event.lthumb_y / (INT16_MAX / 9);

    if(lthumbx > 0) line6[5] = '0' + lthumbx;
    else if(lthumbx < 0) line6[3] = '0' + (-lthumbx);

    if(lthumby > 0) line5[4] = '0' + lthumby;
    else if(lthumby < 0) line7[4] = '0' + (-lthumby);

    int rthumbx   = event.rthumb_x / (INT16_MAX / 9);
    int rthumby   = event.rthumb_y / (INT16_MAX / 9);

    if(rthumbx > 0) line6[10] = '0' + rthumbx;
    else if(rthumbx < 0) line6[8] = '0' + (-rthumbx);

    if(rthumby > 0) line5[9] = '0' + rthumby;
    else if(rthumby < 0) line7[9] = '0' + (-rthumby);

    if(event.button & O_GAMEPAD_UP) line2[5] = '^';
    if(event.button & O_GAMEPAD_DOWN) line2[6] = 'v';
    if(event.button & O_GAMEPAD_LEFT) line2[7] = '<';
    if(event.button & O_GAMEPAD_RIGHT) line2[8] = '>';

    if(event.button & O_GAMEPAD_START) line8[9] = 'x';
    if(event.button & O_GAMEPAD_BACK) line9[9] = 'x';

    if(event.button & O_GAMEPAD_LEFT_THUMB) line6[4] = 'x';
    if(event.button & O_GAMEPAD_RIGHT_THUMB) line6[9] = 'x';

    if(event.button & O_GAMEPAD_LEFT_SHOULDER) line4[1] = 's';
    if(event.button & O_GAMEPAD_RIGHT_SHOULDER) line4[12] = 's';

    if(event.button & O_GAMEPAD_A) line2[0] = 'A';
    if(event.button & O_GAMEPAD_B) line2[1] = 'B';
    if(event.button & O_GAMEPAD_X) line2[2] = 'X';
    if(event.button & O_GAMEPAD_Y) line2[3] = 'Y';

    for (int i = 0; i < MAX_LINE_LENGTH; i++) {
        buffer[i + 0  * MAX_LINE_LENGTH] = line1[i];
        buffer[i + 1  * MAX_LINE_LENGTH] = line2[i];
        buffer[i + 2  * MAX_LINE_LENGTH] = line3[i];
        buffer[i + 3  * MAX_LINE_LENGTH] = line4[i];
        buffer[i + 4  * MAX_LINE_LENGTH] = line5[i];
        buffer[i + 5  * MAX_LINE_LENGTH] = line6[i];
        buffer[i + 6  * MAX_LINE_LENGTH] = line7[i];
        buffer[i + 7  * MAX_LINE_LENGTH] = line8[i];
        buffer[i + 8  * MAX_LINE_LENGTH] = line9[i];
    }
    buffer[9 * MAX_LINE_LENGTH] = '\0';
}

// not needed for win32. oinput is coupled to owindow in win32 which owns the wndproc
bool input_platform_gamepad_init(void) {
    fprintf(stderr, "Initializing gamepad input system.....\t");
    XInputGetState_ = xinput_get_state_stub;
    XInputSetState_ = xinput_set_state_stub;

    HMODULE xinputLib = LoadLibrary(XINPUT_DLL);
    if (xinputLib) {
        XInputGetState_ = (xinput_get_state *)GetProcAddress(xinputLib, "XInputGetState");
        XInputSetState_ = (xinput_set_state *)GetProcAddress(xinputLib, "XInputSetState");
        fprintf(stderr, "SUCCESS\n");
        return true;
    }
    fprintf(stderr, "FAILED\n");
    return false;
}

void input_vibrate_controller(uint32_t controllerIndex, float intensity) {
    XINPUT_VIBRATION vibration;
    vibration.wLeftMotorSpeed = UINT16_MAX * intensity;
    vibration.wLeftMotorSpeed = UINT16_MAX * intensity;
    XInputSetState(controllerIndex, &vibration);
}
