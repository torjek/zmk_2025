/*
 * Copyright (c) 2026 MonoTypist
 *
 * SPDX-License-Identifier: MIT
 */

/*
 * "&tmacro N": types macro N, which the owner wrote in the layout editor on the website.
 *
 * ZMK Studio cannot store a macro, but it can store keys. So the macros are kept as keys: the layer
 * "Macro storage" (never switched on) holds "&mdata A B" on every position, and each of its two
 * numbers is one step of a macro. Positions 0, 1, 2, ... give the steps A0 B0 A1 B1 A2 ..., and the
 * macros follow one another in that list, each ended by a 0: macro 0 runs up to the first 0, macro 1
 * up to the second, and so on. A list of zeros is eight empty macros. ZMK saves, discards and resets
 * these keys like any other, so the macros need nothing of their own.
 *
 * A step (32 bits) is a ZMK key number, as "&kp" takes it, or a pause:
 *   0                        the end of the macro
 *   page 0x07 (keyboard)     bits 8-15: 0 taps the key with its modifiers (LG(LS(S)) is Win+Shift+S),
 *                            1 presses it and keeps it down, 2 lets it go
 *   other pages (consumer)   taps the key
 *   page 0, bits 12-15 = 1   a pause of (bits 0-11) x 10 ms after the step before it
 * Keys still held when the macro ends are let go.
 */

#define DT_DRV_COMPAT zmk_behavior_mt_macro

#include <string.h>

#include <zephyr/device.h>
#include <drivers/behavior.h>
#include <zephyr/logging/log.h>

#include <dt-bindings/zmk/hid_usage_pages.h>
#include <zmk/behavior.h>
#include <zmk/behavior_queue.h>
#include <zmk/keymap.h>
#include <zmk/matrix.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#if DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT)

#define MT_MACRO_SLOTS 8
#define MT_MAX_HELD 8

#define MT_DATA_NAME DEVICE_DT_NAME(DT_INST(0, zmk_behavior_mt_data))
#define MT_KP_NAME DEVICE_DT_NAME(DT_INST(0, zmk_behavior_key_press))

#define STEP_PAGE(s) (((s) >> 16) & 0xFF)
#define STEP_FLAG(s) (((s) >> 8) & 0xFF)
#define STEP_KEY(s) ((s) & ~(uint32_t)0xFF00)
#define STEP_IS_PAUSE(s) (STEP_PAGE(s) == 0 && (((s) >> 12) & 0xF) == 1)
#define STEP_PAUSE_MS(s) (((s) & 0xFFF) * 10)
#define FLAG_TAP 0
#define FLAG_PRESS 1
#define FLAG_RELEASE 2

struct mt_macro_config {
    uint8_t storage_layer;
    uint32_t tap_ms;
    uint32_t wait_ms;
};

#if IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA)

static const struct behavior_parameter_value_metadata param1_values[] = {
    {
        .display_name = "Macro",
        .type = BEHAVIOR_PARAMETER_VALUE_TYPE_RANGE,
        .range = {.min = 0, .max = MT_MACRO_SLOTS - 1},
    },
};

static const struct behavior_parameter_metadata_set param_metadata_set[] = {{
    .param1_values = param1_values,
    .param1_values_len = ARRAY_SIZE(param1_values),
}};

static const struct behavior_parameter_metadata metadata = {
    .sets_len = ARRAY_SIZE(param_metadata_set),
    .sets = param_metadata_set,
};

#endif /* IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA) */

/* Step i of the storage layer; a position that is not "&mdata" (changed by hand) counts as 0. */
static uint32_t step_at(uint8_t layer, int i) {
    const struct zmk_behavior_binding *b = zmk_keymap_get_layer_binding_at_idx(layer, i / 2);
    if (b == NULL || b->behavior_dev == NULL || strcmp(b->behavior_dev, MT_DATA_NAME) != 0) {
        return 0;
    }
    return (i % 2) ? b->param2 : b->param1;
}

static struct zmk_behavior_binding kp(uint32_t key) {
    return (struct zmk_behavior_binding){
#if IS_ENABLED(CONFIG_ZMK_BEHAVIOR_LOCAL_IDS_IN_BINDINGS)
        .local_id = zmk_behavior_get_local_id(MT_KP_NAME),
#endif
        .behavior_dev = MT_KP_NAME,
        .param1 = key,
        .param2 = 0,
    };
}

static int mt_macro_binding_pressed(struct zmk_behavior_binding *binding,
                                    struct zmk_behavior_binding_event event) {
    const struct device *dev = zmk_behavior_get_binding(binding->behavior_dev);
    const struct mt_macro_config *cfg = dev->config;
    const uint32_t slot = binding->param1;
    const int steps = ZMK_KEYMAP_LEN * 2;

    /* Where macro "slot" starts: after the slot-th 0. */
    int i = 0;
    for (uint32_t seen = 0; seen < slot && i < steps; i++) {
        if (step_at(cfg->storage_layer, i) == 0) {
            seen++;
        }
    }

    uint32_t held[MT_MAX_HELD];
    int nheld = 0;
    bool full = false;
    for (; i < steps && !full; i++) {
        const uint32_t s = step_at(cfg->storage_layer, i);
        if (s == 0) {
            break;
        }
        if (STEP_IS_PAUSE(s) || STEP_PAGE(s) == 0) {
            continue; /* pauses are added to the step before them, below */
        }
        /* the pauses that follow this step */
        uint32_t after = cfg->wait_ms;
        for (int j = i + 1; j < steps; j++) {
            const uint32_t n = step_at(cfg->storage_layer, j);
            if (!STEP_IS_PAUSE(n)) {
                break;
            }
            after += STEP_PAUSE_MS(n);
        }
        const bool keyboard = STEP_PAGE(s) == HID_USAGE_KEY;
        const uint8_t flag = keyboard ? STEP_FLAG(s) : FLAG_TAP;
        const struct zmk_behavior_binding key = kp(keyboard ? STEP_KEY(s) : s);
        int err = 0;
        if (flag == FLAG_PRESS) {
            err = zmk_behavior_queue_add(&event, key, true, after);
            if (!err && nheld < MT_MAX_HELD) {
                held[nheld++] = key.param1;
            }
        } else if (flag == FLAG_RELEASE) {
            err = zmk_behavior_queue_add(&event, key, false, after);
            for (int h = 0; h < nheld; h++) {
                if (held[h] == key.param1) {
                    held[h] = held[--nheld];
                    break;
                }
            }
        } else {
            err = zmk_behavior_queue_add(&event, key, true, cfg->tap_ms);
            if (!err) {
                err = zmk_behavior_queue_add(&event, key, false, after);
                if (err) {
                    /* the press is queued: let the key go directly, so it cannot stay down */
                    zmk_behavior_invoke_binding(&key, event, false);
                }
            }
        }
        if (err < 0) {
            LOG_ERR("tmacro: behaviour queue is full (err %d), macro %d cut short", err, (int)slot);
            full = true;
        }
    }

    /* Keys the macro pressed and did not let go */
    for (int h = 0; h < nheld; h++) {
        const struct zmk_behavior_binding key = kp(held[h]);
        if (full || zmk_behavior_queue_add(&event, key, false, 0) < 0) {
            zmk_behavior_invoke_binding(&key, event, false);
        }
    }
    return ZMK_BEHAVIOR_OPAQUE;
}

static int mt_macro_binding_released(struct zmk_behavior_binding *binding,
                                     struct zmk_behavior_binding_event event) {
    return ZMK_BEHAVIOR_OPAQUE;
}

static const struct behavior_driver_api behavior_mt_macro_driver_api = {
    .binding_pressed = mt_macro_binding_pressed,
    .binding_released = mt_macro_binding_released,
#if IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA)
    .parameter_metadata = &metadata,
#endif /* IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA) */
};

#define MT_MACRO_INST(n)                                                                           \
    static const struct mt_macro_config mt_macro_config_##n = {                                    \
        .storage_layer = DT_INST_PROP(n, storage_layer),                                           \
        .tap_ms = DT_INST_PROP(n, tap_ms),                                                         \
        .wait_ms = DT_INST_PROP(n, wait_ms),                                                       \
    };                                                                                             \
    BEHAVIOR_DT_INST_DEFINE(n, NULL, NULL, NULL, &mt_macro_config_##n, POST_KERNEL,                \
                            CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &behavior_mt_macro_driver_api);

DT_INST_FOREACH_STATUS_OKAY(MT_MACRO_INST)

#endif /* DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT) */
