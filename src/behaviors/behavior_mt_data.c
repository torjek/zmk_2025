/*
 * Copyright (c) 2026 MonoTypist
 *
 * SPDX-License-Identifier: MIT
 */

/*
 * "&mdata A B": two steps of a macro, kept on the layer "Macro storage" (see behavior_mt_macro.c).
 * Pressing it does nothing; the layer is never switched on. The parameters are declared as any
 * number, so ZMK Studio (and the website's layout editor) can store every step: a key with its
 * modifiers, a key marked "hold" or "let go", or a pause.
 */

#define DT_DRV_COMPAT zmk_behavior_mt_data

#include <zephyr/device.h>
#include <drivers/behavior.h>

#include <zmk/behavior.h>

#if DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT)

#if IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA)

/* Any step below 2^31, or a plain key (a key with Right Win sets the top bit). */
static const struct behavior_parameter_value_metadata step_values[] = {
    {
        .display_name = "Step",
        .type = BEHAVIOR_PARAMETER_VALUE_TYPE_RANGE,
        .range = {.min = 0, .max = INT32_MAX},
    },
    {
        .display_name = "Key",
        .type = BEHAVIOR_PARAMETER_VALUE_TYPE_HID_USAGE,
    },
};

static const struct behavior_parameter_metadata_set param_metadata_set[] = {{
    .param1_values = step_values,
    .param1_values_len = ARRAY_SIZE(step_values),
    .param2_values = step_values,
    .param2_values_len = ARRAY_SIZE(step_values),
}};

static const struct behavior_parameter_metadata metadata = {
    .sets_len = ARRAY_SIZE(param_metadata_set),
    .sets = param_metadata_set,
};

#endif /* IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA) */

static int mt_data_binding_pressed(struct zmk_behavior_binding *binding,
                                   struct zmk_behavior_binding_event event) {
    return ZMK_BEHAVIOR_OPAQUE;
}

static int mt_data_binding_released(struct zmk_behavior_binding *binding,
                                    struct zmk_behavior_binding_event event) {
    return ZMK_BEHAVIOR_OPAQUE;
}

static const struct behavior_driver_api behavior_mt_data_driver_api = {
    .binding_pressed = mt_data_binding_pressed,
    .binding_released = mt_data_binding_released,
#if IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA)
    .parameter_metadata = &metadata,
#endif /* IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA) */
};

#define MT_DATA_INST(n)                                                                            \
    BEHAVIOR_DT_INST_DEFINE(n, NULL, NULL, NULL, NULL, POST_KERNEL,                                \
                            CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &behavior_mt_data_driver_api);

DT_INST_FOREACH_STATUS_OKAY(MT_DATA_INST)

#endif /* DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT) */
