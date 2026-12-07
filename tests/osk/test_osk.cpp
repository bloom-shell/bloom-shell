// Real OSK key planning and request sequence, without a compositor or live input.
#define main bloom_application_main
#include "../../src/main.cpp"
#undef main

int failures = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

xkb_keysym_t symbol(xkb_keymap* map, const OskKeyPlan& p) {
    xkb_state* state = xkb_state_new(map);
    xkb_state_update_mask(state, p.depressed, 0, p.locked, 0, 0, p.group);
    const auto sym = xkb_state_key_get_one_sym(state, p.key + 8);
    xkb_state_unref(state);
    return sym;
}

int main() {
    xkb_context* ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    auto toggleMap = [&](const char* options) {
        xkb_rule_names rules{};
        rules.layout = "us,ru";
        rules.options = options;
        return xkb_keymap_new_from_names(ctx, &rules, XKB_KEYMAP_COMPILE_NO_FLAGS);
    };
    xkb_keymap* toggle = toggleMap("grp:alt_shift_toggle");
    xkb_keymap* noToggle = toggleMap("");
    xkb_keymap* ctrlToggle = toggleMap("grp:ctrl_shift_toggle");
    CHECK(toggle && noToggle && ctrlToggle);
    int switched = 0, active = 1;
    OskState sticky{};
    auto changeGroup = [&](int next) { ++switched; active = next; return true; };
    oskModifier(sticky, toggle, active, kOskAlt, changeGroup);
    CHECK(switched == 0 && sticky.mods == kOskAlt);
    oskModifier(sticky, toggle, active, kOskShift, changeGroup);
    CHECK(switched == 1 && active == 0 && sticky.mods == 0 && !sticky.shiftLock);
    oskModifier(sticky, toggle, active, kOskShift, changeGroup);
    CHECK(switched == 1 && sticky.mods == kOskShift);
    oskModifier(sticky, toggle, active, kOskAlt, changeGroup);
    CHECK(switched == 2 && active == 1 && sticky.mods == 0);
    // Release handling must never run the modifier/group decision again.
    App releaseOnly{};
    releaseOnly.osk.mods = kOskAlt;
    oskButton(releaseOnly, 0x110, false);
    CHECK(releaseOnly.osk.mods == kOskAlt && releaseOnly.kbd.active == 0);
    CHECK(oskModifierGroup(noToggle, 0, kOskAlt, kOskShift) == -1);
    CHECK(oskModifierGroup(ctrlToggle, 0, kOskAlt, kOskShift) == -1);
    CHECK(oskModifierGroup(ctrlToggle, 0, kOskCtrl, kOskShift) == 1);
    CHECK(oskModifierGroup(nullptr, 0, kOskAlt, kOskShift) == -1);
    CHECK(oskModifierGroup(toggle, -1, kOskAlt, kOskShift) == -1);
    // Ordinary Shift twice still locks; toggling off and AltGr don't switch.
    sticky = {};
    oskModifier(sticky, toggle, 0, kOskShift, changeGroup);
    oskModifier(sticky, toggle, 0, kOskShift, changeGroup);
    CHECK(sticky.shiftLock && switched == 2);
    oskModifier(sticky, toggle, 0, kOskShift, changeGroup);
    CHECK(!sticky.shiftLock && sticky.mods == 0 && switched == 2);
    oskModifier(sticky, toggle, 0, kOskAltGr, changeGroup);
    CHECK(sticky.mods == kOskAltGr && switched == 2);
    // Failed compositor routing leaves the selections available.
    sticky = {}; sticky.mods = kOskAlt;
    oskModifier(sticky, toggle, 0, kOskShift, [](int) { return false; });
    CHECK(sticky.mods == (kOskAlt | kOskShift));
    xkb_keymap_unref(ctrlToggle);
    xkb_keymap_unref(noToggle);
    xkb_keymap_unref(toggle);
    xkb_rule_names names{};
    names.layout = "us,ru,de";
    names.variant = ",phonetic,";
    xkb_keymap* map = xkb_keymap_new_from_names(ctx, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    CHECK(map);
    if (!map) return 1;
    char* text = xkb_keymap_get_as_string(map, XKB_KEYMAP_FORMAT_TEXT_V1);
    xkb_keymap* roundtrip = xkb_keymap_new_from_string(ctx, text, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
    free(text);
    CHECK(roundtrip && xkb_keymap_num_layouts(roundtrip) == 3);
    OskState state{};
    oskBuildRows("ru", "phonetic", map, 1);
    OskKey q = g_oskRows[1][1]; // physical Q
    CHECK(q.evdev == 16);
    auto p = oskKeyPlan(roundtrip, state, q, 1);
    CHECK(symbol(roundtrip, p) == XKB_KEY_Cyrillic_ya);
    CHECK(q.lv[0] == oskKeysymText(symbol(roundtrip, p)));
    state.mods = kOskShift;
    CHECK(symbol(map, oskKeyPlan(map, state, q, 1)) == XKB_KEY_Cyrillic_YA);
    state.mods = 0; state.caps = true;
    CHECK(symbol(map, oskKeyPlan(map, state, q, 1)) == XKB_KEY_Cyrillic_YA);
    state.mods = kOskShift;
    CHECK(symbol(map, oskKeyPlan(map, state, q, 1)) == XKB_KEY_Cyrillic_ya);
    state = {};
    state.mods = kOskAltGr;
    CHECK(symbol(map, oskKeyPlan(map, state, q, 2)) == XKB_KEY_at);
    state.mods = kOskCtrl | kOskAlt | kOskSuper;
    p = oskKeyPlan(map, state, q, 1);
    CHECK((p.depressed & oskMask(map, XKB_MOD_NAME_CTRL)) != 0);
    CHECK((p.depressed & oskMask(map, XKB_MOD_NAME_ALT)) != 0);
    CHECK((p.depressed & oskMask(map, XKB_MOD_NAME_LOGO)) != 0);
    // Caps must not add/remove Shift from explicit shortcuts.
    state.caps = true;
    OskKey c = q;
    c.evdev = 46; // physical C, with Caps+Ctrl+C and Caps+Ctrl+Shift+C
    for (int modifier : {kOskCtrl, kOskAlt, kOskSuper}) {
        state.mods = modifier;
        CHECK(!(oskKeyPlan(map, state, c, 0).depressed & oskMask(map, XKB_MOD_NAME_SHIFT)));
        state.mods |= kOskShift;
        CHECK((oskKeyPlan(map, state, c, 0).depressed & oskMask(map, XKB_MOD_NAME_SHIFT)) != 0);
    }
    CHECK(!oskKeyPlan(map, state, q, -1).key);
    CHECK(!oskKeyPlan(map, state, q, 3).key);
    CHECK(!oskKeyPlan(nullptr, state, q, 0).key);
    for (const auto& [sym, code] : std::map<std::string, uint32_t>{{"Escape",1},{"BackSpace",14},{"Tab",15},{"Return",28},{"space",57},{"Left",105},{"Right",106},{"Up",103},{"Down",108}}) {
        OskKey k; k.sym = sym; k.kind = 1;
        CHECK(oskEvdev(k) == code);
    }
    std::vector<std::array<uint32_t, 4>> requests;
    auto mods = [&](uint32_t d, uint32_t l, uint32_t locked, uint32_t g) { requests.push_back({d,l,locked,g}); };
    auto key = [&](uint32_t t, uint32_t k, uint32_t s) { requests.push_back({t,k,s,99}); };
    for (int i = 0; i < 10; ++i) oskEmit(p, 123, mods, key);
    CHECK(requests.size() == 40);
    for (size_t i = 0; i < requests.size(); i += 4) {
        CHECK(requests[i][3] == 1 && requests[i+3][3] == 1);
        CHECK(requests[i+1][1] == 16 && requests[i+1][2] == WL_KEYBOARD_KEY_STATE_PRESSED);
        CHECK(requests[i+2][1] == 16 && requests[i+2][2] == WL_KEYBOARD_KEY_STATE_RELEASED);
        CHECK(requests[i+3][0] == 0 && requests[i+3][2] == 0);
    }
    p.group = 0;
    oskEmit(p, 124, mods, key);
    CHECK(requests.back()[3] == 0);
    App app{};
    CHECK(!oskInputReady(app));
    app.osk.mods = kOskCtrl | kOskShift;
    CHECK(!oskStroke(app, q)); // Optional manager missing: no process or protocol requests.
    CHECK(app.osk.mods == (kOskCtrl | kOskShift));
    auto* sentinel = reinterpret_cast<zwp_virtual_keyboard_v1*>(uintptr_t{1});
    app.oskKeyboard = sentinel;
    closeOsk(app);
    CHECK(app.oskKeyboard == sentinel); // Closing the overlay must not remove the device.
    app.oskKeyboard = nullptr;
    oskInputShutdown(app);
    xkb_keymap_unref(roundtrip);
    xkb_keymap_unref(map);
    xkb_context_unref(ctx);
    return failures ? 1 : 0;
}
