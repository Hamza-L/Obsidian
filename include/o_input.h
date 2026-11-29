#ifndef O_INPUT_H
#define O_INPUT_H

#include <stdbool.h>
#include <stdint.h>

typedef struct OInputSubscriber OInputSubscriber;

typedef uint32_t OModKeys;
enum {
    O_MOD_SHIFT = 1u << 0,
    O_MOD_CONTROL = 1u << 1,
    O_MOD_ALT = 1u << 2,
    O_MOD_SUPER = 1u << 3,
    O_MOD_CAPS_LOCK = 1u << 4,
};

typedef enum OKey {
    O_KEY_UNKNOWN = 0,

    O_KEY_A,
    O_KEY_B,
    O_KEY_C,
    O_KEY_D,
    O_KEY_E,
    O_KEY_F,
    O_KEY_G,
    O_KEY_H,
    O_KEY_I,
    O_KEY_J,
    O_KEY_K,
    O_KEY_L,
    O_KEY_M,
    O_KEY_N,
    O_KEY_O,
    O_KEY_P,
    O_KEY_Q,
    O_KEY_R,
    O_KEY_S,
    O_KEY_T,
    O_KEY_U,
    O_KEY_V,
    O_KEY_W,
    O_KEY_X,
    O_KEY_Y,
    O_KEY_Z,

    O_KEY_0,
    O_KEY_1,
    O_KEY_2,
    O_KEY_3,
    O_KEY_4,
    O_KEY_5,
    O_KEY_6,
    O_KEY_7,
    O_KEY_8,
    O_KEY_9,

    O_KEY_ESCAPE,
    O_KEY_ENTER,
    O_KEY_TAB,
    O_KEY_BACKSPACE,
    O_KEY_SPACE,

    O_KEY_LEFT,
    O_KEY_RIGHT,
    O_KEY_UP,
    O_KEY_DOWN,
} OKey;

typedef enum OMouseButton {
    O_MOUSE_BUTTON_LEFT = 0,
    O_MOUSE_BUTTON_RIGHT = 1,
    O_MOUSE_BUTTON_MIDDLE = 2,
    O_MOUSE_BUTTON_OTHER = 3,
} OMouseButton;

typedef enum OGamepadButton {
    O_GAMEPAD_UP = 0x0001,
    O_GAMEPAD_DOWN = 0x0002,
    O_GAMEPAD_LEFT = 0x0004,
    O_GAMEPAD_RIGHT = 0x0008,

    O_GAMEPAD_START = 0x0010,
    O_GAMEPAD_BACK = 0x0020,

    O_GAMEPAD_LEFT_THUMB = 0x0040,
    O_GAMEPAD_RIGHT_THUMB = 0x0080,

    O_GAMEPAD_LEFT_SHOULDER = 0x0100,
    O_GAMEPAD_RIGHT_SHOULDER = 0x0200,

    O_GAMEPAD_A = 0x1000,
    O_GAMEPAD_B = 0x2000,
    O_GAMEPAD_X = 0x4000,
    O_GAMEPAD_Y = 0x8000,
} OGamepadButton;

#define O_MAX_TEXT_CODEPOINTS 8

typedef struct OTextEvent {
    uint32_t codepoints[O_MAX_TEXT_CODEPOINTS];
    uint8_t count;
} OTextEvent;

typedef struct OKeyEvent {
    OKey key;
    OModKeys modifiers;
    uint16_t native_key_code;
    bool is_repeat;
    OTextEvent text;
} OKeyEvent;

typedef struct OMouseButtonEvent {
    OMouseButton button;
    OModKeys modifiers;
    float x , y;
} OMouseButtonEvent;

typedef struct OMouseMoveEvent {
    float x, y;
    float delta_x, delta_y;
} OMouseMoveEvent;

typedef struct OMouseScrollEvent {
    float delta_x, delta_y;
} OMouseScrollEvent;

typedef struct OGamepadEvent {
    int16_t lthumb_x, lthumb_y;
    int16_t rthumb_x, rthumb_y;

    uint8_t  ltrigger, rtrigger;
    uint16_t button;
    uint16_t online;
    uint16_t index;
} OGamepadEvent;

typedef void (*OnKeyFn)(OInputSubscriber *input, OKeyEvent event, void *user_data);
typedef void (*OnTextInputFn)(OInputSubscriber *input, uint32_t codepoint, void *user_data);

typedef void (*OnMouseMoveFn)(OInputSubscriber *input, OMouseMoveEvent event, void *user_data);
typedef void (*OnMouseButtonFn)(OInputSubscriber *input, OMouseButtonEvent event, void *user_data);
typedef void (*OnMouseScrollFn)(OInputSubscriber *input, OMouseScrollEvent event, void *user_data);

typedef void (*OnGamepadInputFn)(OInputSubscriber *input, OGamepadEvent event, void *user_data);

typedef struct OInputCallbacks {
    OnKeyFn on_key_down;
    OnKeyFn on_key_up;
    OnTextInputFn on_text_input;

    OnMouseMoveFn on_mouse_move;
    OnMouseButtonFn on_mouse_down;
    OnMouseButtonFn on_mouse_up;
    OnMouseScrollFn on_mouse_scroll;
    OnGamepadInputFn on_gamepad_input;
} OInputCallbacks;

#define EMPTY_INPUT_CALLBACK (OInputCallbacks) { \
    .on_key_down = NULL,                  \
    .on_key_up = NULL,                    \
    .on_text_input = NULL,          \
\
    .on_mouse_move = NULL,          \
    .on_mouse_down = NULL,        \
    .on_mouse_up = NULL,          \
    .on_mouse_scroll = NULL,       \
    .on_gamepad_input = NULL       \
}

OInputSubscriber *input_subscribe(const OInputCallbacks callbacks, void *userdata);
void input_unsubscribe(OInputSubscriber *subscriber);

#endif //O_INPUT_H
