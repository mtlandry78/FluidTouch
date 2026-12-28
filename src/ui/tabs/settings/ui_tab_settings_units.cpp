#include "ui/tabs/settings/ui_tab_settings_units.h"
#include "ui/ui_theme.h"
#include "ui/units.h"
#include "config.h"
#include <Arduino.h>

// The screens read the units when they are built, so a change needs a restart
static void showRestartDialog() {
    lv_obj_t *backdrop = lv_obj_create(lv_layer_top());
    lv_obj_set_size(backdrop, SCREEN_WIDTH, SCREEN_HEIGHT);
    lv_obj_set_style_bg_color(backdrop, UITheme::BG_BLACK, 0);
    lv_obj_set_style_bg_opa(backdrop, LV_OPA_50, 0);
    lv_obj_set_style_border_width(backdrop, 0, 0);
    lv_obj_clear_flag(backdrop, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *dialog = lv_obj_create(backdrop);
    lv_obj_set_size(dialog, 520, 210);
    lv_obj_center(dialog);
    lv_obj_set_style_bg_color(dialog, UITheme::BG_MEDIUM, 0);
    lv_obj_set_style_border_width(dialog, 3, 0);
    lv_obj_set_style_border_color(dialog, UITheme::UI_WARNING, 0);
    lv_obj_set_style_pad_all(dialog, 20, 0);
    lv_obj_clear_flag(dialog, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *message = lv_label_create(dialog);
    lv_label_set_text(message, "The new units show after a restart.\nRestart the display now?");
    lv_obj_set_style_text_font(message, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(message, UITheme::TEXT_LIGHT, 0);
    lv_obj_set_style_text_align(message, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(message, LV_ALIGN_TOP_MID, 0, 10);

    lv_obj_t *btn_restart = lv_button_create(dialog);
    lv_obj_set_size(btn_restart, 220, 50);
    lv_obj_align(btn_restart, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_set_style_bg_color(btn_restart, UITheme::UI_WARNING, 0);
    lv_obj_t *lbl_restart = lv_label_create(btn_restart);
    lv_label_set_text(lbl_restart, LV_SYMBOL_REFRESH " Restart");
    lv_obj_set_style_text_font(lbl_restart, &lv_font_montserrat_18, 0);
    lv_obj_center(lbl_restart);
    lv_obj_add_event_cb(btn_restart, [](lv_event_t *e) { ESP.restart(); }, LV_EVENT_CLICKED, nullptr);

    lv_obj_t *btn_later = lv_button_create(dialog);
    lv_obj_set_size(btn_later, 220, 50);
    lv_obj_align(btn_later, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    lv_obj_set_style_bg_color(btn_later, UITheme::BG_BUTTON, 0);
    lv_obj_t *lbl_later = lv_label_create(btn_later);
    lv_label_set_text(lbl_later, "Later");
    lv_obj_set_style_text_font(lbl_later, &lv_font_montserrat_18, 0);
    lv_obj_center(lbl_later);
    lv_obj_add_event_cb(btn_later, [](lv_event_t *e) {
        lv_obj_delete((lv_obj_t*)lv_event_get_user_data(e));
    }, LV_EVENT_CLICKED, backdrop);
}

void UITabSettingsUnits::create(lv_obj_t *tab) {
    lv_obj_t *title = lv_label_create(tab);
    lv_label_set_text(title, "UNITS");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(title, UITheme::TEXT_DISABLED, 0);
    lv_obj_set_pos(title, 20, 20);

    lv_obj_t *label = lv_label_create(tab);
    lv_label_set_text(label, "Show lengths in:");
    lv_obj_set_style_text_font(label, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(label, UITheme::TEXT_LIGHT, 0);
    lv_obj_set_pos(label, 20, 72);

    // Same order as Units::Mode
    lv_obj_t *dropdown = lv_dropdown_create(tab);
    lv_dropdown_set_options(dropdown, "Millimeters\nInches\nFeet and inches");
    lv_dropdown_set_selected(dropdown, Units::mode());
    lv_obj_set_size(dropdown, 240, 45);
    lv_obj_set_pos(dropdown, 200, 60);
    lv_obj_set_style_text_font(dropdown, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_font(lv_dropdown_get_list(dropdown), &lv_font_montserrat_18, 0);
    lv_obj_add_event_cb(dropdown, [](lv_event_t *e) {
        Units::Mode mode = (Units::Mode)lv_dropdown_get_selected((lv_obj_t*)lv_event_get_target(e));
        Units::save(mode);
        if (mode != Units::mode()) showRestartDialog();
    }, LV_EVENT_VALUE_CHANGED, nullptr);

    lv_obj_t *help = lv_label_create(tab);
    lv_label_set_text(help,
        "Positions, jog buttons, feed rates and job sizes use the units chosen here.\n\n"
        "With inches, the jog buttons move 1', 1\", 1/4\" and smaller. The step sizes\n"
        "in Settings > Jog are for millimeters only, so they are not used.\n\n"
        "Numbers you type in Settings > Jog, Settings > Probe and the Probe page\n"
        "are always millimeters.\n\n"
        "G-code files cut the same size either way.");
    lv_obj_set_style_text_font(help, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(help, UITheme::TEXT_MEDIUM, 0);
    lv_obj_set_pos(help, 20, 135);
}
