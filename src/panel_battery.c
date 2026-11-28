#include "panel.h"
#include <glob.h>
#include <stdlib.h>
#include <string.h>
static void on_bat_btn_clicked(GtkButton *btn, gpointer user_data)
{
(void)btn;
PanelState *state = (PanelState *)user_data;
refresh_battery_state(state);
toggle_status_popup(state, state->bat_window);
}
void refresh_battery_state(PanelState *state)
{
if (!state || !state->bat_button)
return;
glob_t g;
if (glob("/sys/class/power_supply/BAT*", 0, NULL, &g) != 0 || g.gl_pathc == 0)
{
gtk_widget_set_visible(state->bat_button, FALSE);
return;
}
char *cap_path = g_build_filename(g.gl_pathv[0], "capacity", NULL);
char *stat_path = g_build_filename(g.gl_pathv[0], "status", NULL);
globfree(&g);
char *cap_str = NULL;
char *stat_str = NULL;
g_file_get_contents(cap_path, &cap_str, NULL, NULL);
g_file_get_contents(stat_path, &stat_str, NULL, NULL);
g_free(cap_path);
g_free(stat_path);
if (!cap_str)
{
g_free(stat_str);
gtk_widget_set_visible(state->bat_button, FALSE);
return;
}
int pct = CLAMP(atoi(cap_str), 0, 100);
g_strstrip(stat_str ? stat_str : "");
gboolean charging = (stat_str && (g_strcmp0(stat_str, "Charging") == 0 || g_strcmp0(stat_str, "Full") == 0));
gtk_widget_set_visible(state->bat_button, TRUE);
if (state->bat_label)
{
char *lbl = g_strdup_printf("%d%%", pct);
gtk_label_set_text(GTK_LABEL(state->bat_label), lbl);
g_free(lbl);
}
if (state->bat_icon)
{
int bucket = (pct / 10) * 10;
char *icon_name = charging
? g_strdup_printf("battery-level-%d-charging-symbolic", bucket)
: g_strdup_printf("battery-level-%d-symbolic", bucket);
gtk_image_set_from_icon_name(GTK_IMAGE(state->bat_icon), icon_name);
g_free(icon_name);
}
if (state->bat_detail_label)
{
char *det = g_strdup_printf("Charge: %d%% (%s)", pct, (stat_str && *stat_str) ? stat_str : "Unknown");
gtk_label_set_text(GTK_LABEL(state->bat_detail_label), det);
g_free(det);
}
g_free(cap_str);
g_free(stat_str);
}
GtkWidget *build_battery_control(PanelState *state)
{
GtkWidget *btn = gtk_button_new();
gtk_widget_add_css_class(btn, "panel-status-btn");
gtk_widget_set_tooltip_text(btn, "Battery");
GtkWidget *hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
GtkWidget *icon = gtk_image_new_from_icon_name("battery-level-100-symbolic");
gtk_image_set_pixel_size(GTK_IMAGE(icon), 16);
state->bat_icon = icon;
GtkWidget *lbl = gtk_label_new("100%");
gtk_widget_add_css_class(lbl, "panel-kbd-label");
state->bat_label = lbl;
gtk_box_append(GTK_BOX(hbox), icon);
gtk_box_append(GTK_BOX(hbox), lbl);
gtk_button_set_child(GTK_BUTTON(btn), hbox);
state->bat_button = btn;
g_signal_connect(btn, "clicked", G_CALLBACK(on_bat_btn_clicked), state);
GtkWidget *vbox = NULL;
state->bat_window = create_status_overlay_window(
state, "Battery", STATUS_POPUP_WIDTH - 40, 140, &vbox);
GtkWidget *title = gtk_label_new("Battery & Power");
gtk_widget_set_halign(title, GTK_ALIGN_START);
gtk_widget_add_css_class(title, "panel-popup-title");
gtk_box_append(GTK_BOX(vbox), title);
GtkWidget *det = gtk_label_new("Checking battery...");
gtk_widget_set_halign(det, GTK_ALIGN_START);
gtk_widget_add_css_class(det, "panel-popup-subtitle");
gtk_box_append(GTK_BOX(vbox), det);
state->bat_detail_label = det;
return btn;
}
