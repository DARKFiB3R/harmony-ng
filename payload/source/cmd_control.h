#ifndef CMD_CONTROL_H
#define CMD_CONTROL_H

/* Sliders and selects of a plugin device (docs/PLUGINS.md "Sliders and selects"): the "kind" of a
 * default_commands or optional_commands entry with its stateField, range, step, unit and options.
 * The manifest is the only source of these fields, so what is read here points into it. */

#include "cJSON.h"
#include "ha_catalog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum { CMD_CONTROL_NONE = 0, CMD_CONTROL_SLIDER, CMD_CONTROL_SELECT } cmd_control_kind_t;

typedef struct {
    cmd_control_kind_t kind;
    const char *state_field;  /* "none": drawn without a state */
    double min, max, step;    /* slider, in its own unit; a percentage is 0, 100, 1; a colour 0, 360, 1 */
    const char *unit;         /* NULL for a percentage, a light's white or colour, and a select */
    const cJSON *options;     /* select: the array of the manifest */
    int by;                   /* slider: the plugin can change it by a step ("by") */
} cmd_control_t;

/* The fields of a control one after the other, NULL after the last */
static inline const char *cmd_control_field_name(size_t index) {
    static const char *const names[] = { "kind", "stateField", "range", "step", "unit", "options", "by" };
    return index < sizeof(names) / sizeof(names[0]) ? names[index] : NULL;
}

/* A field that is there and not null */
static inline const cJSON *cmd_control_field(const cJSON *entry, const char *name) {
    const cJSON *field = cJSON_GetObjectItemCaseSensitive(entry, name);
    return field && !cJSON_IsNull(field) ? field : NULL;
}

/* 1 for a text of 1 to max bytes without '<', '>' or control characters */
static inline int cmd_control_text_ok(const cJSON *text, size_t max) {
    if (!cJSON_IsString(text) || !text->valuestring) return 0;
    size_t len = strlen(text->valuestring);
    if (len < 1 || len > max) return 0;
    for (const unsigned char *p = (const unsigned char *)text->valuestring; *p; p++) {
        if (*p < 0x20 || *p == 0x7f || *p == '<' || *p == '>') return 0;
    }
    return 1;
}

/* Reads stateField, or takes the default of the kind. NULL, or what is wrong */
static inline const char *cmd_control_read_state_field(const cJSON *entry, cmd_control_t *out) {
    static const char *const of_slider[] = { "level", "volume", "color_temp", "hue", "none", NULL };
    static const char *const of_select[] = { "mode", "fan_mode", "none", NULL };
    int slider = out->kind == CMD_CONTROL_SLIDER;
    const cJSON *field = cmd_control_field(entry, "stateField");
    out->state_field = slider ? "level" : "none";
    if (!field) return NULL;
    for (const char *const *name = slider ? of_slider : of_select; *name; name++) {
        if (!cJSON_IsString(field) || strcmp(field->valuestring, *name) != 0) continue;
        out->state_field = *name;
        return NULL;
    }
    return slider ? "stateField of a slider must be level, volume, color_temp, hue or none"
                  : "stateField of a select must be mode, fan_mode or none";
}

/* A whole number of kelvin a remote can get: 16 bits (RF_MSG_HA_STATE) */
static inline int cmd_control_kelvin_ok(const cJSON *number) {
    return cJSON_IsNumber(number) && number->valuedouble >= 1 && number->valuedouble <= 65535 &&
           number->valuedouble == (double)(int)number->valuedouble;
}

/* A light's white, in whole kelvin from the warmest to the coldest. NULL, or what is wrong */
static inline const char *cmd_control_read_white(const cJSON *range, cmd_control_t *out) {
    const cJSON *warmest = cJSON_IsArray(range) ? cJSON_GetArrayItem(range, 0) : NULL;
    const cJSON *coldest = cJSON_IsArray(range) ? cJSON_GetArrayItem(range, 1) : NULL;
    if (cJSON_GetArraySize(range) != 2 || !cmd_control_kelvin_ok(warmest) || !cmd_control_kelvin_ok(coldest) ||
        warmest->valuedouble >= coldest->valuedouble)
        return "a slider with stateField color_temp needs a range of two whole numbers from 1 to 65535, the lower one first";
    out->min = warmest->valuedouble;
    out->max = coldest->valuedouble;
    out->step = 1;
    return NULL;
}

/* Reads range, step and unit of a slider: all three, or a percentage; a light's white has the range
 * alone, its colour none. NULL, or what is wrong */
static inline const char *cmd_control_read_slider(const cJSON *entry, cmd_control_t *out) {
    const cJSON *range = cmd_control_field(entry, "range");
    const cJSON *step = cmd_control_field(entry, "step");
    const cJSON *unit = cmd_control_field(entry, "unit");
    if (cmd_control_field(entry, "options")) return "options are only for a select";

    int white = strcmp(out->state_field, "color_temp") == 0, colour = strcmp(out->state_field, "hue") == 0;
    if ((white || colour) && (step || unit)) return "a slider with stateField color_temp or hue has no step or unit";
    if (white) return cmd_control_read_white(range, out);
    if (colour) {
        if (range) return "a slider with stateField hue has no range: it is 0 to 360 degrees";
        out->max = 360;
        out->step = 1;
        return NULL;
    }

    out->min = 0;
    out->max = 100;
    out->step = 1;
    if (!range && !step && !unit) return NULL;

    const cJSON *low = cJSON_IsArray(range) ? cJSON_GetArrayItem(range, 0) : NULL;
    const cJSON *high = cJSON_IsArray(range) ? cJSON_GetArrayItem(range, 1) : NULL;
    if (range && (cJSON_GetArraySize(range) != 2 || !cJSON_IsNumber(low) || !cJSON_IsNumber(high) ||
                  !(low->valuedouble >= HA_RANGE_MIN) || !(high->valuedouble <= HA_RANGE_MAX) ||
                  !(low->valuedouble < high->valuedouble)))
        return "range must be two numbers from -999 to 9999, the lower one first";

    /* a percentage may say so, for a Hub that knows only the range of a plain command */
    int is_percentage = range && !step && !unit && low->valuedouble == 0 && high->valuedouble == 100;
    if (is_percentage) return NULL;
    if (strcmp(out->state_field, "volume") == 0)
        return "a slider with stateField volume is a percentage: only range [0, 100], no step or unit";
    if (!range || !step || !unit) return "a slider needs range, step and unit together, or none of them";

    /* a remote sends thousandths of the range: a smaller step would get lost */
    double width = high->valuedouble - low->valuedouble;
    if (!cJSON_IsNumber(step) || !(step->valuedouble * 1000 >= width * 0.999999) ||
        !(step->valuedouble <= width * 1.000001))
        return "step must be from a thousandth of the range to all of it";
    if (!cmd_control_text_ok(unit, HA_UNIT_MAX)) return "unit must be 1 to 15 bytes without <, > or control characters";
    out->min = low->valuedouble;
    out->max = high->valuedouble;
    out->step = step->valuedouble;
    out->unit = unit->valuestring;
    return NULL;
}

/* 1 when text is one of the select's options */
static inline int cmd_control_has_option(const cmd_control_t *control, const char *text) {
    const cJSON *option;
    cJSON_ArrayForEach(option, control->options) {
        if (cJSON_IsString(option) && strcmp(option->valuestring, text) == 0) return 1;
    }
    return 0;
}

/* Reads the options of a select. NULL, or what is wrong */
static inline const char *cmd_control_read_select(const cJSON *entry, cmd_control_t *out) {
    const cJSON *options = cmd_control_field(entry, "options");
    if (cmd_control_field(entry, "range") || cmd_control_field(entry, "step") || cmd_control_field(entry, "unit"))
        return "range, step and unit are only for a slider";
    int count = cJSON_IsArray(options) ? cJSON_GetArraySize(options) : 0;
    if (count < 1 || count > HA_MAX_OPTIONS) return "a select needs 1 to 16 options";

    const cJSON *option, *other;
    cJSON_ArrayForEach(option, options) {
        if (!cmd_control_text_ok(option, HA_OPTION_MAX))
            return "options must be 1 to 31 bytes without <, > or control characters";
        for (other = option->next; other; other = other->next) {
            if (cJSON_IsString(other) && strcmp(other->valuestring, option->valuestring) == 0)
                return "options must be distinct";
        }
    }
    out->options = options;
    return NULL;
}

/* Reads "by": true for a slider a key may change by a step. A colour has no up and down. NULL, or
 * what is wrong */
static inline const char *cmd_control_read_by(const cJSON *entry, cmd_control_t *out) {
    const cJSON *by = cmd_control_field(entry, "by");
    if (!by) return NULL;
    if (!cJSON_IsBool(by)) return "by must be true or false";
    out->by = cJSON_IsTrue(by);
    if (out->by && (out->kind != CMD_CONTROL_SLIDER || strcmp(out->state_field, "hue") == 0))
        return "by is only for a slider, not with stateField hue";
    return NULL;
}

/* Reads one entry of the manifest into out; kind is CMD_CONTROL_NONE for a plain command, whose
 * other fields are not looked at. NULL, or what is wrong with it */
static inline const char *cmd_control_read(const cJSON *entry, cmd_control_t *out) {
    memset(out, 0, sizeof(*out));
    const cJSON *kind = cmd_control_field(entry, "kind");
    if (!kind) return NULL;
    if (cJSON_IsString(kind) && strcmp(kind->valuestring, "slider") == 0) out->kind = CMD_CONTROL_SLIDER;
    else if (cJSON_IsString(kind) && strcmp(kind->valuestring, "select") == 0) out->kind = CMD_CONTROL_SELECT;
    else return "kind must be slider or select";

    const char *why = cmd_control_read_state_field(entry, out);
    if (!why) why = cmd_control_read_by(entry, out);
    if (why) return why;
    return out->kind == CMD_CONTROL_SLIDER ? cmd_control_read_slider(entry, out) : cmd_control_read_select(entry, out);
}

/* 1 when a manifest entry, or a command a client sends back as it got it, is a slider or select */
static inline int cmd_control_has_kind(const cJSON *entry) {
    const char *kind = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(entry, "kind"));
    return kind && (strcmp(kind, "slider") == 0 || strcmp(kind, "select") == 0);
}

static inline void cmd_control_remove_fields(cJSON *cmd) {
    for (size_t f = 0; cmd_control_field_name(f); f++)
        cJSON_DeleteItemFromObjectCaseSensitive(cmd, cmd_control_field_name(f));
}

/* Takes the control's fields off a device command that was cloned from a manifest entry: they stay
 * in the manifest alone, so an update of the plugin can change them. A plain command keeps its range. */
static inline void cmd_control_strip_clone(cJSON *cmd) {
    if (cmd_control_has_kind(cmd)) cmd_control_remove_fields(cmd);
}

/* Moves value to the slider's nearest step, counted from the start of the range. The end of the range
 * counts as a step too, also when it is no whole step away. 0 when value is outside the range */
static inline int cmd_control_slider_value(const cmd_control_t *control, double value, double *out) {
    if (!(value >= control->min && value <= control->max)) return 0;
    /* the small addition: half way between two steps goes up, whatever the rounding error */
    long steps = (long)((value - control->min) / control->step + 0.5 + 1e-9);
    while (steps > 0 && control->min + steps * control->step > control->max + control->step * 1e-6) steps--;
    double nearest = control->min + steps * control->step;
    int end_is_nearer = control->max - value <= value - nearest + control->step * 1e-9;
    if (end_is_nearer) nearest = control->max;
    /* 16 + 53 * 0.1 is not quite 21.3: ten digits are more than any step needs */
    char text[40];
    snprintf(text, sizeof(text), "%.10g", nearest);
    *out = strtod(text, NULL);
    return 1;
}

/* Moves "by" to whole steps of the slider, at least one: less than a step would change nothing. More
 * than the whole range counts as the range, so the number of steps stays small */
static inline double cmd_control_slider_by(const cmd_control_t *control, double by) {
    double width = control->max - control->min, size = by < 0 ? -by : by;
    if (size > width) size = width;
    double steps = (double)(long)(size / control->step + 0.5 + 1e-9);
    if (steps < 1) steps = 1;
    /* 3 * 0.1 is not quite 0.3, as in cmd_control_slider_value() */
    char text[40];
    snprintf(text, sizeof(text), "%.10g", (by < 0 ? -steps : steps) * control->step);
    return strtod(text, NULL);
}

/* A checked value for a control: the slider's number on its step, or the select's option, or
 * instead of them how much the slider changes */
typedef struct {
    cmd_control_kind_t kind; /* also set when the value is missing or refused */
    double number;
    double by; /* 0 for none */
    char option[HA_OPTION_MAX + 1];
} cmd_control_value_t;

typedef enum {
    CMD_VALUE_OK = 0,
    CMD_VALUE_MISSING,       /* a control, and no value was given */
    CMD_VALUE_REFUSED,       /* a control that does not take this value */
    CMD_VALUE_BY_REFUSED,    /* "by" is no number other than 0, or came with a value */
    CMD_VALUE_NO_BY,         /* "by" for a select, or for a slider the manifest does not mark */
    CMD_VALUE_PLAIN,         /* no control: a plain command */
    CMD_VALUE_NOT_INSTALLED  /* the plugin is not there: nobody knows what the command is */
} cmd_value_result_t;

/* 1 for a value some slider or select could take: all that can be said without the manifest */
static inline int cmd_control_value_kind_ok(cmd_control_kind_t kind, const cJSON *value) {
    int number = cJSON_IsNumber(value) && value->valuedouble == value->valuedouble;
    int text = cmd_control_text_ok(value, HA_OPTION_MAX);
    if (kind == CMD_CONTROL_SLIDER) return number;
    if (kind == CMD_CONTROL_SELECT) return text;
    return number || text;
}

/* Checks value for a control and puts it in out. at_save: a binding or step is saved, which only
 * needs a value of the right kind: an update of the plugin can drop an option or narrow a range,
 * and must not make every later save fail (docs/API.md 12.4) */
static inline cmd_value_result_t cmd_control_take(const cmd_control_t *control, const cJSON *value, int at_save,
                                                  cmd_control_value_t *out) {
    memset(out, 0, sizeof(*out));
    out->kind = control->kind;
    if (control->kind == CMD_CONTROL_NONE) return CMD_VALUE_PLAIN;
    if (!value || cJSON_IsNull(value)) return CMD_VALUE_MISSING;
    if (!cmd_control_value_kind_ok(control->kind, value)) return CMD_VALUE_REFUSED;
    if (at_save) return CMD_VALUE_OK;
    if (control->kind == CMD_CONTROL_SLIDER)
        return cmd_control_slider_value(control, value->valuedouble, &out->number) ? CMD_VALUE_OK : CMD_VALUE_REFUSED;
    if (!cmd_control_has_option(control, value->valuestring)) return CMD_VALUE_REFUSED;
    snprintf(out->option, sizeof(out->option), "%s", value->valuestring);
    return CMD_VALUE_OK;
}

/* 1 for a "by" some slider could take, given without a value */
static inline int cmd_control_by_ok(const cJSON *value, const cJSON *by) {
    return (!value || cJSON_IsNull(value)) && cJSON_IsNumber(by) && by->valuedouble >= -HA_BY_MAX &&
           by->valuedouble <= HA_BY_MAX && by->valuedouble != 0;
}

/* The same for "by", how much a slider changes, given instead of a value. The plugin adds it: the
 * Hub's state can be old, or none. at_save: the manifest need not mark the slider, as with an option
 * an update dropped */
static inline cmd_value_result_t cmd_control_take_by(const cmd_control_t *control, const cJSON *value, const cJSON *by,
                                                     int at_save, cmd_control_value_t *out) {
    memset(out, 0, sizeof(*out));
    out->kind = control->kind;
    if (control->kind == CMD_CONTROL_NONE) return CMD_VALUE_PLAIN;
    if (control->kind != CMD_CONTROL_SLIDER) return CMD_VALUE_NO_BY;
    if (!cmd_control_by_ok(value, by)) return CMD_VALUE_BY_REFUSED;
    if (at_save) return CMD_VALUE_OK;
    if (!control->by) return CMD_VALUE_NO_BY;
    out->by = cmd_control_slider_by(control, by->valuedouble);
    return CMD_VALUE_OK;
}

/* The code a manifest entry's command has on a device: its keyCode, or PLUGIN:<id>:<name> */
static inline void cmd_control_key_code(const cJSON *entry, const char *plugin_id, char *out, size_t out_size) {
    const char *code = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(entry, "keyCode"));
    const char *name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(entry, "name"));
    if (code && code[0]) snprintf(out, out_size, "%s", code);
    else snprintf(out, out_size, "PLUGIN:%s:%s", plugin_id, name ? name : "");
}

/* What is wrong between a control and the other entries of both lists, or NULL: the Hub finds a
 * control by its keyCode, and a state field can be shown by one control only */
static inline const char *cmd_control_check_unique(const cJSON *dev_def, const char *plugin_id, const cJSON *entry,
                                                   const cmd_control_t *control) {
    static const char *const lists[2] = { "default_commands", "optional_commands" };
    char code[256], other_code[256];
    cmd_control_key_code(entry, plugin_id, code, sizeof(code));
    for (int i = 0; i < 2; i++) {
        const cJSON *list = cJSON_GetObjectItemCaseSensitive(dev_def, lists[i]), *other;
        cJSON_ArrayForEach(other, (cJSON_IsArray(list) ? list : NULL)) {
            cmd_control_t other_control;
            if (other == entry) continue;
            cmd_control_key_code(other, plugin_id, other_code, sizeof(other_code));
            if (strcmp(code, other_code) == 0) return "its keyCode is used twice";
            if (cmd_control_read(other, &other_control) || other_control.kind == CMD_CONTROL_NONE) continue;
            if (strcmp(control->state_field, "none") != 0 &&
                strcmp(control->state_field, other_control.state_field) == 0)
                return "its stateField is used twice (use \"none\" for a control without a state)";
        }
    }
    return NULL;
}

/* All rules for one entry of a manifest at the install. NULL, or what is wrong with it */
static inline const char *cmd_control_check_entry(const cJSON *dev_def, const char *plugin_id, const cJSON *entry) {
    cmd_control_t control;
    const char *why = cmd_control_read(entry, &control);
    if (why || control.kind == CMD_CONTROL_NONE) return why;
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(entry, "name");
    const char *transport = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(entry, "transport"));
    if (!cJSON_IsString(name) || !name->valuestring[0]) return "a slider or select needs a name";
    if (cJSON_GetObjectItemCaseSensitive(entry, "macroSteps") || (transport && strcmp(transport, "macro") == 0))
        return "a command sequence cannot have a kind";
    if (cJSON_GetObjectItemCaseSensitive(entry, "irKeyCode"))
        return "irKeyCode cannot be used with a kind: an infrared code cannot carry the value";
    return cmd_control_check_unique(dev_def, plugin_id, entry, &control);
}

/* The controls of a manifest for the memory of the Hub: an array with the keyCode and the fields
 * above of each, NULL when there are none (most plugins). An entry that breaks a rule, in a folder
 * put there by hand, counts as a plain command. */
static inline cJSON *cmd_controls_of_manifest(const cJSON *manifest, const char *plugin_id) {
    static const char *const lists[2] = { "default_commands", "optional_commands" };
    const cJSON *dev_def = cJSON_GetObjectItemCaseSensitive(manifest, "device_definition");
    cJSON *controls = NULL;
    for (int i = 0; i < 2; i++) {
        const cJSON *list = cJSON_GetObjectItemCaseSensitive(dev_def, lists[i]), *entry;
        cJSON_ArrayForEach(entry, (cJSON_IsArray(list) ? list : NULL)) {
            char code[256];
            if (!cmd_control_field(entry, "kind") || cmd_control_check_entry(dev_def, plugin_id, entry)) continue;
            cJSON *copy = cJSON_CreateObject();
            cmd_control_key_code(entry, plugin_id, code, sizeof(code));
            cJSON_AddStringToObject(copy, "keyCode", code);
            for (size_t f = 0; cmd_control_field_name(f); f++) {
                const cJSON *field = cmd_control_field(entry, cmd_control_field_name(f));
                if (field) cJSON_AddItemToObject(copy, cmd_control_field_name(f), cJSON_Duplicate(field, 1));
            }
            if (!controls) controls = cJSON_CreateArray();
            cJSON_AddItemToArray(controls, copy);
        }
    }
    return controls;
}

/* The control with this keyCode in what cmd_controls_of_manifest() gave, or NULL */
static inline const cJSON *cmd_controls_find(const cJSON *controls, const char *key_code) {
    const cJSON *entry;
    cJSON_ArrayForEach(entry, controls) {
        const char *code = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(entry, "keyCode"));
        if (code && strcmp(code, key_code) == 0) return entry;
    }
    return NULL;
}

#endif
