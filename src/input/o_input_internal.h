#ifndef I_INPUT_INTERNAL_H
#define I_INPUT_INTERNAL_H

#include "o_input.h"

enum{ MAX_INPUT_SUBSCRIBERS = 8};
enum{ MAX_GAMEPAD_CONTROLLERS = 4};

typedef enum OInputEventKind {
    O_INPUT_NONE,
    O_INPUT_KEY_DOWN,
    O_INPUT_KEY_UP,
    O_INPUT_TEXT,
    O_INPUT_MOUSE_MOVE,
    O_INPUT_MOUSE_DOWN,
    O_INPUT_MOUSE_UP,
    O_INPUT_MOUSE_SCROLL,
    O_INPUT_GAMEPAD,
} OInputEventKind;

typedef struct OInputEvent {
    OInputEventKind kind;
    union {
        OKeyEvent key;
        OTextEvent text;
        OMouseMoveEvent move;
        OMouseButtonEvent button;
        OMouseScrollEvent scroll;
        OGamepadEvent gamepad[MAX_GAMEPAD_CONTROLLERS];
    } data;
} OInputEvent;

bool input_platform_gamepad_init(void);

// used the respective platform to push events to our input backend
OInputEvent input_translate_event(void *platformEvent);
OInputEvent input_get_translated_gamepad_event(void);
void input_dispatch_event(OInputEvent event); //definition in TU o_input.c

void input_get_printed_gamepad_event(OGamepadEvent event, char *buffer, size_t *size);

void input_vibrate_controller(uint32_t controllerIndex, float intensity);

#endif
