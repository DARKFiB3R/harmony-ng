/* cmd_control.h: the sliders and selects of a plugin's manifest (docs/PLUGINS.md "Sliders and
 * selects"): which entries are refused, and the step a slider's value is moved to */
#include "cmd_control.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int g_failed;

static void check(int cond, const char *name) {
    printf("  %s %s\n", cond ? "PASS" : "FAIL", name);
    if (!cond) g_failed++;
}

/* The first entry with a rule broken in a device_definition with these default and optional commands */
static const char *check_lists(const char *defaults, const char *optionals) {
    static const char *const lists[2] = { "default_commands", "optional_commands" };
    char text[2048];
    snprintf(text, sizeof(text), "{\"default_commands\": [%s], \"optional_commands\": [%s]}", defaults, optionals);
    cJSON *dev_def = cJSON_Parse(text);
    const char *why = dev_def ? NULL : "the test's JSON is broken";
    for (int i = 0; dev_def && i < 2; i++) {
        const cJSON *entry;
        cJSON_ArrayForEach(entry, cJSON_GetObjectItem(dev_def, lists[i])) {
            if (!why) why = cmd_control_check_entry(dev_def, "p", entry);
        }
    }
    cJSON_Delete(dev_def);
    return why;
}

static void accepted(const char *defaults, const char *optionals, const char *name) {
    const char *why = check_lists(defaults, optionals);
    if (why) printf("    refused: %s\n", why);
    check(!why, name);
}

static void refused(const char *defaults, const char *optionals, const char *want, const char *name) {
    const char *why = check_lists(defaults, optionals);
    if (!why || !strstr(why, want)) printf("    got: %s\n", why ? why : "accepted");
    check(why && strstr(why, want), name);
}

#define TEMP "\"name\": \"T\", \"kind\": \"slider\", \"unit\": \"C\", "
#define WHITE "\"name\": \"W\", \"kind\": \"slider\", \"stateField\": \"color_temp\", "
#define COLOUR "\"name\": \"H\", \"kind\": \"slider\", \"stateField\": \"hue\""
#define MODE "\"name\": \"M\", \"kind\": \"select\", "

/* The value a slider of these fields sends for value is want; NAN: it is refused */
static void sends(const char *fields, double value, double want, const char *name) {
    char text[256];
    cmd_control_t control;
    double got = NAN;
    snprintf(text, sizeof(text), "{\"name\": \"T\", \"kind\": \"slider\"%s}", fields);
    cJSON *entry = cJSON_Parse(text);
    const char *why = cmd_control_read(entry, &control);
    int ok = !why && cmd_control_slider_value(&control, value, &got);
    if (ok ? got != want : !isnan(want)) printf("    got %.17g (%s)\n", got, why ? why : "read");
    check(!why && (ok ? got == want : isnan(want)), name);
    cJSON_Delete(entry);
}

static void test_entries(void) {
    printf("[-] entries that are fine\n");
    accepted("{" TEMP "\"range\": [16, 30], \"step\": 0.5, \"stateField\": \"level\"},"
             "{" MODE "\"stateField\": \"mode\", \"options\": [\"Auto\", \"Cool\"]},"
             "{\"name\": \"Vane\", \"kind\": \"select\", \"options\": [\"Up\"]}", "", "the example of PLUGINS.md");
    accepted("{\"name\": \"V\", \"kind\": \"slider\", \"stateField\": \"volume\"}", "", "a volume without a range");
    accepted("{\"name\": \"V\", \"kind\": \"slider\", \"stateField\": \"volume\", \"range\": [0, 100]}", "", "a volume with [0, 100]");
    accepted("{\"name\": \"L\", \"kind\": \"slider\", \"range\": [0, 100]}", "", "a level with [0, 100] alone");
    accepted("{" TEMP "\"range\": [16, 30], \"step\": 1}",
             "{\"name\": \"Timer\", \"kind\": \"slider\", \"stateField\": \"none\", \"range\": [0, 12], \"step\": 0.5, \"unit\": \"h\"},"
             "{\"name\": \"Bass\", \"kind\": \"slider\", \"stateField\": \"none\", \"range\": [-10, 10], \"step\": 1, \"unit\": \"dB\"}",
             "more sliders without a state");
    accepted("{\"name\": \"L\", \"kind\": \"slider\"}, {" WHITE "\"range\": [2000, 6535]}, {" COLOUR "}", "", "a light: level, white and colour");
    accepted("{" WHITE "\"range\": [1, 65535]}", "", "the widest white");
    accepted("{\"name\": \"A\", \"keyCode\": \"X\"}, {\"name\": \"B\", \"keyCode\": \"X\"}", "", "plain buttons may share a keyCode");
    accepted("{\"name\": \"A\", \"options\": 5, \"stateField\": 1}", "", "the fields of a plain command are not looked at");

    printf("[-] entries that are refused\n");
    refused("{\"name\": \"A\", \"kind\": \"dial\"}", "", "kind must be", "an unknown kind");
    refused("{\"name\": \"A\", \"kind\": 1}", "", "kind must be", "a kind that is no text");
    refused("{\"kind\": \"slider\"}", "", "needs a name", "no name");
    refused("{\"name\": \"A\", \"kind\": \"slider\", \"stateField\": \"mode\"}", "", "stateField of a slider", "a slider with mode");
    refused("{" MODE "\"stateField\": \"level\", \"options\": [\"a\"]}", "", "stateField of a select", "a select with level");
    refused("{" TEMP "\"range\": [16, 30]}", "", "together", "no step");
    refused("{\"name\": \"A\", \"kind\": \"slider\", \"range\": [16, 30]}", "", "together", "a range that is no percentage alone");
    refused("{" TEMP "\"range\": [30, 16], \"step\": 1}", "", "range must", "a range the wrong way round");
    refused("{" TEMP "\"range\": [16, 16], \"step\": 1}", "", "range must", "an empty range");
    refused("{" TEMP "\"range\": [16, 10000], \"step\": 100}", "", "range must", "a range past 9999");
    refused("{" TEMP "\"range\": [16], \"step\": 1}", "", "range must", "one number");
    refused("{" TEMP "\"range\": [16, 30], \"step\": 0}", "", "step must", "a step of 0");
    refused("{" TEMP "\"range\": [16, 30], \"step\": 0.013}", "", "step must", "a step under a thousandth");
    refused("{" TEMP "\"range\": [16, 30], \"step\": 15}", "", "step must", "a step over the range");
    refused("{\"name\": \"A\", \"kind\": \"slider\", \"range\": [0, 9], \"step\": 1, \"unit\": \"1234567890123456\"}", "",
            "unit must", "a unit of 16 bytes");
    refused("{" TEMP "\"range\": [0, 100], \"step\": 1, \"stateField\": \"volume\"}", "", "is a percentage", "a volume with step and unit");
    refused("{\"name\": \"V\", \"kind\": \"slider\", \"stateField\": \"volume\", \"range\": [0, 50]}", "", "is a percentage", "a volume to 50");
    refused("{" MODE "\"stateField\": \"color_temp\", \"options\": [\"a\"]}", "", "stateField of a select", "a select with a white");
    refused("{" MODE "\"stateField\": \"hue\", \"options\": [\"a\"]}", "", "stateField of a select", "a select with a colour");
    refused("{\"name\": \"W\", \"kind\": \"slider\", \"stateField\": \"color_temp\"}", "", "needs a range", "a white without a range");
    refused("{" WHITE "\"range\": 2000}", "", "needs a range", "a white whose range is a number");
    refused("{" WHITE "\"range\": [2000]}", "", "needs a range", "a white with one number");
    refused("{" WHITE "\"range\": [2000, 6535, 1]}", "", "needs a range", "a white with three numbers");
    refused("{" WHITE "\"range\": {\"a\": 2000, \"b\": 6535}}", "", "needs a range", "a white with an object as range");
    refused("{" WHITE "\"range\": [6535, 2000]}", "", "needs a range", "a white the wrong way round");
    refused("{" WHITE "\"range\": [2000, 2000]}", "", "needs a range", "an empty white");
    refused("{" WHITE "\"range\": [0, 6535]}", "", "needs a range", "a white from 0");
    refused("{" WHITE "\"range\": [2000, 65536]}", "", "needs a range", "a white past 16 bits");
    refused("{" WHITE "\"range\": [2000.5, 6535]}", "", "needs a range", "a white with a fraction");
    refused("{" WHITE "\"range\": [2000, 6535], \"step\": 1}", "", "no step or unit", "a white with a step");
    refused("{" WHITE "\"range\": [2000, 6535], \"unit\": \"K\"}", "", "no step or unit", "a white with a unit");
    refused("{" COLOUR ", \"range\": [0, 360]}", "", "has no range", "a colour with a range");
    refused("{" COLOUR ", \"step\": 1}", "", "no step or unit", "a colour with a step");
    refused("{" COLOUR ", \"options\": [\"a\"]}", "", "only for a select", "a colour with options");
    refused("{\"name\": \"A\", \"kind\": \"slider\", \"options\": [\"a\"]}", "", "only for a select", "a slider with options");
    refused("{\"name\": \"A\", \"kind\": \"select\"}", "", "1 to 16", "no options");
    refused("{" MODE "\"options\": []}", "", "1 to 16", "empty options");
    refused("{" MODE "\"options\": [\"1\",\"2\",\"3\",\"4\",\"5\",\"6\",\"7\",\"8\",\"9\",\"10\",\"11\",\"12\",\"13\",\"14\",\"15\",\"16\",\"17\"]}",
            "", "1 to 16", "17 options");
    refused("{" MODE "\"options\": [\"a\", \"b\", \"a\"]}", "", "distinct", "an option twice");
    refused("{" MODE "\"options\": [\"a\", 1]}", "", "31 bytes", "an option that is no text");
    refused("{" MODE "\"options\": [\"12345678901234567890123456789012\"]}", "", "31 bytes", "an option of 32 bytes");
    refused("{" MODE "\"options\": [\"<b>\"]}", "", "31 bytes", "an option with <");
    refused("{" MODE "\"options\": [\"a\"], \"range\": [0, 100]}", "", "only for a slider", "a select with a range");
    refused("{" MODE "\"options\": [\"a\"], \"irKeyCode\": \"G:x\"}", "", "irKeyCode", "an infrared alternative");
    refused("{" MODE "\"options\": [\"a\"], \"transport\": \"macro\", \"macroSteps\": []}", "", "sequence", "a sequence");
}

static void test_unique(void) {
    printf("[-] what may appear only once in both lists\n");
    refused("{" MODE "\"keyCode\": \"X\", \"options\": [\"a\"]}", "{\"name\": \"B\", \"keyCode\": \"X\"}", "keyCode", "a keyCode shared with a button");
    refused("{\"name\": \"B\", \"keyCode\": \"PLUGIN:p:M\"}, {" MODE "\"options\": [\"a\"]}", "", "keyCode", "a keyCode made from the name");
    refused("{\"name\": \"A\", \"kind\": \"slider\"}", "{\"name\": \"B\", \"kind\": \"slider\"}", "stateField", "two sliders with the default level");
    refused("{\"name\": \"A\", \"kind\": \"select\", \"stateField\": \"mode\", \"options\": [\"a\"]},"
            "{\"name\": \"B\", \"kind\": \"select\", \"stateField\": \"mode\", \"options\": [\"a\"]}", "", "stateField", "two selects with mode");
    refused("{" COLOUR "}", "{\"name\": \"B\", \"kind\": \"slider\", \"stateField\": \"hue\"}", "stateField", "two colours");
    accepted("{\"name\": \"A\", \"kind\": \"slider\"}, {\"name\": \"B\", \"kind\": \"slider\", \"stateField\": \"volume\"}", "", "level and volume");
}

static void test_values(void) {
    const char *half = ", \"range\": [16, 30], \"step\": 0.5, \"unit\": \"C\"";
    const char *tenth = ", \"range\": [16, 30], \"step\": 0.1, \"unit\": \"C\"";
    const char *four = ", \"range\": [16, 30], \"step\": 4, \"unit\": \"C\"";
    const char *odd = ", \"range\": [0.25, 5.25], \"step\": 1, \"unit\": \"m\"";
    const char *bass = ", \"range\": [-10, 10], \"step\": 2.5, \"unit\": \"dB\"";
    const char *white = ", \"stateField\": \"color_temp\", \"range\": [2000, 6535]";
    const char *colour = ", \"stateField\": \"hue\"";
    printf("[-] the value a slider sends\n");
    sends(half, 21.5, 21.5, "a value on a step");
    sends(half, 21.3, 21.5, "21.3 is moved to 21.5");
    sends(half, 21.2, 21, "21.2 is moved to 21");
    sends(half, 16, 16, "the start");
    sends(half, 30, 30, "the end");
    sends(half, 15.9, NAN, "below the range");
    sends(half, 30.1, NAN, "above the range");
    sends(half, NAN, NAN, "not a number");
    sends(tenth, 21.3, 21.3, "no rounding error in 21.3");
    sends(tenth, 29.99, 30, "no rounding error at the end");
    sends(four, 30, 30, "the end, though it is no whole step");
    sends(four, 29.5, 30, "the end is nearer than the last step");
    sends(four, 29, 30, "half way between the last step and the end goes up");
    sends(four, 28.9, 28, "the last step is nearer than the end");
    sends(four, 26, 28, "half way between two steps goes up");
    sends(odd, 2, 2.25, "steps count from the start of the range");
    sends(bass, -8.7, -7.5, "a range below 0");
    sends("", 35.4, 35, "a percentage is a whole number");
    sends("", 100, 100, "all of a percentage");
    sends("", 100.4, NAN, "above a percentage");
    sends(white, 2700, 2700, "a white in kelvin");
    sends(white, 2701, 2701, "every kelvin");
    sends(white, 2700.4, 2700, "a white is a whole number");
    sends(white, 2000, 2000, "the warmest");
    sends(white, 6535, 6535, "the coldest");
    sends(white, 1999, NAN, "warmer than the light");
    sends(white, 6536, NAN, "colder than the light");
    sends(colour, 0, 0, "red");
    sends(colour, 47, 47, "every degree");
    sends(colour, 239.6, 240, "a colour is a whole number of degrees");
    sends(colour, 360, 360, "red at the other end");
    sends(colour, 361, NAN, "more than the whole wheel");
    sends(colour, -1, NAN, "less than none of it");

    cmd_control_t control;
    cJSON *entry = cJSON_Parse("{" MODE "\"options\": [\"Auto\", \"Cool\"]}");
    check(!cmd_control_read(entry, &control) && cmd_control_has_option(&control, "Cool"), "an option of the select");
    check(!cmd_control_has_option(&control, "cool") && !cmd_control_has_option(&control, ""), "no other text");
    cJSON_Delete(entry);
}

static cmd_value_result_t take(const cJSON *controls, const char *code, const char *value, int at_save,
                               cmd_control_value_t *out) {
    cmd_control_t control;
    const cJSON *entry = cmd_controls_find(controls, code);
    memset(out, 0, sizeof(*out));
    if (!entry || cmd_control_read(entry, &control)) return CMD_VALUE_PLAIN;
    cJSON *v = value ? cJSON_Parse(value) : NULL;
    cmd_value_result_t result = cmd_control_take(&control, v, at_save, out);
    cJSON_Delete(v);
    return result;
}

/* The step a slider of these fields sends for by is want; 0: it is refused with this result */
static void steps(const char *fields, const char *by, double want, cmd_value_result_t result, const char *name) {
    char text[256];
    cmd_control_t control;
    cmd_control_value_t out;
    snprintf(text, sizeof(text), "{\"name\": \"T\", %s}", fields);
    cJSON *entry = cJSON_Parse(text), *j_by = cJSON_Parse(by);
    const char *why = cmd_control_read(entry, &control);
    cmd_value_result_t got = cmd_control_take_by(&control, NULL, j_by, 0, &out);
    if (got != result || out.by != want) printf("    got %d, %.17g (%s)\n", (int)got, out.by, why ? why : "read");
    check(!why && got == result && out.by == want, name);
    cJSON_Delete(entry);
    cJSON_Delete(j_by);
}

static void test_by(void) {
    printf("[-] changed by a step\n");
    accepted("{" TEMP "\"range\": [16, 30], \"step\": 0.5, \"by\": true}", "", "a slider with a unit");
    accepted("{\"name\": \"L\", \"kind\": \"slider\", \"by\": true}", "", "a percentage");
    accepted("{" WHITE "\"range\": [2000, 6500], \"by\": true}", "", "a light's white");
    accepted("{" COLOUR ", \"by\": false}", "", "false is allowed everywhere");
    refused("{" COLOUR ", \"by\": true}", "", "by is only for a slider", "not a colour");
    refused("{" MODE "\"options\": [\"A\"], \"by\": true}", "", "by is only for a slider", "not a select");
    refused("{\"name\": \"L\", \"kind\": \"slider\", \"by\": 5}", "", "true or false", "a number is no mark");

#define HALF "\"kind\": \"slider\", \"range\": [16, 30], \"step\": 0.5, \"unit\": \"C\""
#define TENTH "\"kind\": \"slider\", \"range\": [16, 30], \"step\": 0.1, \"unit\": \"C\", \"by\": true"
    steps(HALF ", \"by\": true", "1", 1, CMD_VALUE_OK, "up");
    steps(HALF ", \"by\": true", "-1.3", -1.5, CMD_VALUE_OK, "down, to whole steps");
    steps(HALF ", \"by\": true", "0.1", 0.5, CMD_VALUE_OK, "less than a step is one step");
    steps(HALF ", \"by\": true", "-0.1", -0.5, CMD_VALUE_OK, "down too");
    steps(HALF ", \"by\": true", "-100", -14, CMD_VALUE_OK, "more than the range is the range");
    steps("\"kind\": \"slider\", \"range\": [0, 0.001], \"step\": 0.000001, \"unit\": \"C\", \"by\": true", "65535", 0.001,
          CMD_VALUE_OK, "also with tiny steps");
    steps(TENTH, "0.3", 0.3, CMD_VALUE_OK, "no rounding error");
    steps("\"kind\": \"slider\", \"by\": true", "-5", -5, CMD_VALUE_OK, "percent");
    steps(HALF ", \"by\": true", "0", 0, CMD_VALUE_BY_REFUSED, "0 changes nothing");
    steps(HALF ", \"by\": true", "65536", 0, CMD_VALUE_BY_REFUSED, "too much");
    steps(HALF ", \"by\": true", "\"1\"", 0, CMD_VALUE_BY_REFUSED, "a text");
    steps(HALF, "1", 0, CMD_VALUE_NO_BY, "a slider without the mark");
    steps("\"kind\": \"select\", \"options\": [\"A\"]", "1", 0, CMD_VALUE_NO_BY, "a select");
    steps("\"range\": [0, 10]", "1", 0, CMD_VALUE_PLAIN, "a plain command");

    cJSON *entry = cJSON_Parse("{\"name\": \"T\", " HALF "}"), *one = cJSON_CreateNumber(1);
    cmd_control_t control;
    cmd_control_value_t out;
    cmd_control_read(entry, &control);
    check(cmd_control_take_by(&control, NULL, one, 1, &out) == CMD_VALUE_OK, "a save does not ask for the mark");
    check(cmd_control_take_by(&control, one, one, 1, &out) == CMD_VALUE_BY_REFUSED, "not together with a value");
    cJSON_Delete(entry);
    cJSON_Delete(one);
}

static void test_take(void) {
    cmd_control_value_t out;
    cJSON *manifest = cJSON_Parse(
        "{\"device_definition\": {\"default_commands\": [{\"name\": \"Power\", \"keyCode\": \"P\"},"
        "{" TEMP "\"range\": [16, 30], \"step\": 0.5}], \"optional_commands\": ["
        "{" MODE "\"keyCode\": \"X\", \"options\": [\"Auto\", \"Cool\"]},"
        "{\"name\": \"Bad\", \"keyCode\": \"B\", \"kind\": \"dial\"}]}}");
    cJSON *controls = cmd_controls_of_manifest(manifest, "p");
    cJSON_Delete(manifest); /* what is kept does not point into it */
    printf("[-] the controls kept in memory, and the value they take\n");
    check(cJSON_GetArraySize(controls) == 2, "only the slider and the select are kept");
    check(take(controls, "P", "1", 0, &out) == CMD_VALUE_PLAIN, "a button is a plain command");
    check(take(controls, "B", "1", 0, &out) == CMD_VALUE_PLAIN, "so is an entry that breaks a rule");
    check(take(controls, "PLUGIN:p:T", "21.3", 0, &out) == CMD_VALUE_OK && out.kind == CMD_CONTROL_SLIDER && out.number == 21.5,
          "a slider's number");
    check(take(controls, "X", "\"Cool\"", 0, &out) == CMD_VALUE_OK && strcmp(out.option, "Cool") == 0, "a select's option");
    check(take(controls, "X", NULL, 0, &out) == CMD_VALUE_MISSING && out.kind == CMD_CONTROL_SELECT, "no value: the kind is told");
    check(take(controls, "X", "null", 0, &out) == CMD_VALUE_MISSING, "null is no value");
    check(take(controls, "X", "\"Dry\"", 0, &out) == CMD_VALUE_REFUSED, "an unknown option is refused at a press");
    check(take(controls, "X", "\"Dry\"", 1, &out) == CMD_VALUE_OK, "and kept at a save");
    check(take(controls, "PLUGIN:p:T", "99", 1, &out) == CMD_VALUE_OK, "a number outside the range is kept at a save");
    check(take(controls, "PLUGIN:p:T", "\"Cool\"", 1, &out) == CMD_VALUE_REFUSED, "a text for a slider is not");
    check(take(controls, "X", "true", 1, &out) == CMD_VALUE_REFUSED, "nor a value that is no text for a select");
    cJSON_Delete(controls);

    manifest = cJSON_Parse("{\"device_definition\": {\"default_commands\": [{\"name\": \"Power\"}]}}");
    check(cmd_controls_of_manifest(manifest, "p") == NULL, "a plugin without controls costs no memory");
    cJSON_Delete(manifest);
    manifest = cJSON_Parse("{}");
    check(cmd_controls_of_manifest(manifest, "p") == NULL, "nor one without a device_definition");
    cJSON_Delete(manifest);
}

int main(void) {
    test_entries();
    test_unique();
    test_values();
    test_take();
    test_by();
    printf(g_failed ? "%d FAILED\n" : "All passed\n", g_failed);
    return g_failed ? 1 : 0;
}
