#include "ui/tabs/settings/ui_tab_settings_router.h"
#include "ui/ui_theme.h"
#include "ui/machine_config.h"
#include "network/router_control.h"
#include <Arduino.h>

void UITabSettingsRouter::create(lv_obj_t *tab) {
    lv_obj_t *title = lv_label_create(tab);
    lv_label_set_text(title, "ROUTER ON A RELAY");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(title, UITheme::TEXT_DISABLED, 0);
    lv_obj_set_pos(title, 20, 20);

    lv_obj_t *label = lv_label_create(tab);
    lv_label_set_text(label, "FluidNC output:");
    lv_obj_set_style_text_font(label, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(label, UITheme::TEXT_LIGHT, 0);
    lv_obj_set_pos(label, 20, 72);

    // Entry 0 = automatic, 1 = none, 2.. = outputs 0..7
    lv_obj_t *dropdown = lv_dropdown_create(tab);
    lv_dropdown_set_options(dropdown,
        "Find it for me\nNo relay\n0  (M62 P0)\n1  (M62 P1)\n2  (M62 P2)\n3  (M62 P3)\n"
        "4  (M62 P4)\n5  (M62 P5)\n6  (M62 P6)\n7  (M62 P7)");
    int setting = RouterControl::setting();
    lv_dropdown_set_selected(dropdown, setting >= 0 ? setting + 2 : (setting == RouterControl::OUTPUT_NONE ? 1 : 0));
    lv_obj_set_size(dropdown, 240, 45);
    lv_obj_set_pos(dropdown, 200, 60);
    lv_obj_set_style_text_font(dropdown, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_font(lv_dropdown_get_list(dropdown), &lv_font_montserrat_18, 0);
    lv_obj_add_event_cb(dropdown, [](lv_event_t *e) {
        int selected = lv_dropdown_get_selected((lv_obj_t*)lv_event_get_target(e));
        int setting = selected >= 2 ? selected - 2 :
                      selected == 1 ? RouterControl::OUTPUT_NONE : RouterControl::OUTPUT_AUTO;
        int machine = MachineConfigManager::getSelectedMachineIndex();
        MachineConfig config;
        if (machine >= 0 && MachineConfigManager::getMachine(machine, config)) {
            config.router_output = setting;
            MachineConfigManager::saveMachine(machine, config);
        }
        RouterControl::setOutput(setting);
        Serial.printf("[SettingsRouter] Router output set to %d\n", setting);
    }, LV_EVENT_VALUE_CHANGED, nullptr);

    lv_obj_t *help = lv_label_create(tab);
    lv_label_set_text(help,
        "For a router that FluidNC switches with M62 and M63. \"Find it for me\"\n"
        "uses the lowest user output in the FluidNC configuration.\n\n"
        "With an output, the Status tab gets a router button, and STOP ends the\n"
        "job and turns the router off. With \"No relay\", STOP is a hold that you\n"
        "can resume from.\n\n"
        "STOP goes over the same connection as everything else here. Keep a\n"
        "power switch for the router within reach.");
    lv_obj_set_style_text_font(help, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(help, UITheme::TEXT_MEDIUM, 0);
    lv_obj_set_pos(help, 20, 125);
}
