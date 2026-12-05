#include "panel.h"
#include <string.h>
static void on_bt_power_toggled(GObject *obj, GParamSpec *pspec, gpointer user_data)
{
(void)pspec;
PanelState *state = (PanelState *)user_data;
if (!state || state->bt_updating_ui)
return;
gboolean on = gtk_switch_get_active(GTK_SWITCH(obj));
g_free(run_cmd_sync(on ? "bluetoothctl power on" : "bluetoothctl power off"));
refresh_bluetooth_state(state);
}
static void on_bt_device_clicked(GtkButton *btn, gpointer user_data)
{
PanelState *state = (PanelState *)user_data;
const char *mac = g_object_get_data(G_OBJECT(btn), "bt-mac");
gboolean connected = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "bt-connected"));
if (!mac || !*mac)
return;
char *cmd = g_strdup_printf("bluetoothctl %s %s", connected ? "disconnect" : "connect", mac);
g_spawn_command_line_async(cmd, NULL);
g_free(cmd);
if (state && state->bt_status_label)
gtk_label_set_text(GTK_LABEL(state->bt_status_label), connected ? "Disconnecting..." : "Connecting...");
}
static void on_bt_btn_clicked(GtkButton *btn, gpointer user_data)
{
(void)btn;
PanelState *state = (PanelState *)user_data;
refresh_bluetooth_state(state);
toggle_status_popup(state, state->bt_window);
}
void refresh_bluetooth_state(PanelState *state)
{
if (!state || !state->bt_button)
return;
char *show_out = run_cmd_sync("timeout 1 bluetoothctl show </dev/null 2>/dev/null");
if (!show_out || strstr(show_out, "Controller ") == NULL)
{
g_free(show_out);
gtk_widget_set_visible(state->bt_button, FALSE);
return;
}
gtk_widget_set_visible(state->bt_button, TRUE);
gboolean powered = (strstr(show_out, "Powered: yes") != NULL);
g_free(show_out);
state->bt_updating_ui = TRUE;
if (state->bt_power_switch)
gtk_switch_set_active(GTK_SWITCH(state->bt_power_switch), powered);
state->bt_updating_ui = FALSE;
if (state->bt_icon)
{
gtk_image_set_from_icon_name(
GTK_IMAGE(state->bt_icon),
powered ? "bluetooth-active-symbolic" : "bluetooth-disabled-symbolic");
}
if (!state->bt_dev_list)
return;
GtkWidget *child = gtk_widget_get_first_child(state->bt_dev_list);
while (child)
{
GtkWidget *next = gtk_widget_get_next_sibling(child);
gtk_box_remove(GTK_BOX(state->bt_dev_list), child);
child = next;
}
if (!powered)
{
if (state->bt_status_label)
gtk_label_set_text(GTK_LABEL(state->bt_status_label), "Bluetooth is turned off");
return;
}
char *devs = run_cmd_sync("timeout 1 bluetoothctl devices Paired </dev/null 2>/dev/null");
int connected_cnt = 0;
int total_cnt = 0;
if (devs && *devs)
{
char **lines = g_strsplit(devs, "\n", -1);
for (int i = 0; lines && lines[i]; i++)
{
if (!g_str_has_prefix(lines[i], "Device "))
continue;
char *p = lines[i] + 7;
char *sp = strchr(p, ' ');
if (!sp)
continue;
*sp = '\0';
const char *mac = p;
const char *name = sp + 1;
char *info_cmd = g_strdup_printf("timeout 1 bluetoothctl info %s </dev/null 2>/dev/null", mac);
char *info = run_cmd_sync(info_cmd);
g_free(info_cmd);
gboolean is_conn = (info && strstr(info, "Connected: yes") != NULL);
g_free(info);
if (is_conn)
connected_cnt++;
total_cnt++;
char *lbl = g_strdup_printf("%s%s", is_conn ? "● " : "", name);
GtkWidget *row_btn = gtk_button_new_with_label(lbl);
g_free(lbl);
gtk_widget_add_css_class(row_btn, "panel-popup-row-btn");
if (is_conn)
gtk_widget_add_css_class(row_btn, "active");
g_object_set_data_full(G_OBJECT(row_btn), "bt-mac", g_strdup(mac), g_free);
g_object_set_data(G_OBJECT(row_btn), "bt-connected", GINT_TO_POINTER(is_conn));
g_signal_connect(row_btn, "clicked", G_CALLBACK(on_bt_device_clicked), state);
gtk_box_append(GTK_BOX(state->bt_dev_list), row_btn);
}
g_strfreev(lines);
}
g_free(devs);
if (state->bt_status_label)
{
char *st = (connected_cnt > 0)
? g_strdup_printf("%d device%s connected", connected_cnt, connected_cnt > 1 ? "s" : "")
: g_strdup(total_cnt > 0 ? "No devices connected" : "No paired Bluetooth devices");
gtk_label_set_text(GTK_LABEL(state->bt_status_label), st);
g_free(st);
}
}
GtkWidget *build_bluetooth_control(PanelState *state)
{
GtkWidget *btn = gtk_button_new();
gtk_widget_add_css_class(btn, "panel-status-btn");
gtk_widget_set_tooltip_text(btn, "Bluetooth");
GtkWidget *icon = gtk_image_new_from_icon_name("bluetooth-active-symbolic");
gtk_image_set_pixel_size(GTK_IMAGE(icon), 16);
gtk_button_set_child(GTK_BUTTON(btn), icon);
state->bt_icon = icon;
state->bt_button = btn;
g_signal_connect(btn, "clicked", G_CALLBACK(on_bt_btn_clicked), state);
GtkWidget *vbox = NULL;
state->bt_window = create_status_overlay_window(
state, "Bluetooth", STATUS_POPUP_WIDTH, 280, &vbox);
GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
GtkWidget *title = gtk_label_new("Bluetooth");
gtk_widget_set_halign(title, GTK_ALIGN_START);
gtk_widget_set_hexpand(title, TRUE);
gtk_widget_add_css_class(title, "panel-popup-title");
GtkWidget *sw = gtk_switch_new();
gtk_widget_set_valign(sw, GTK_ALIGN_CENTER);
g_signal_connect(sw, "notify::active", G_CALLBACK(on_bt_power_toggled), state);
state->bt_power_switch = sw;
gtk_box_append(GTK_BOX(hdr), title);
gtk_box_append(GTK_BOX(hdr), sw);
gtk_box_append(GTK_BOX(vbox), hdr);
GtkWidget *sub = gtk_label_new("Checking adapter...");
gtk_widget_set_halign(sub, GTK_ALIGN_START);
gtk_widget_add_css_class(sub, "panel-popup-subtitle");
gtk_box_append(GTK_BOX(vbox), sub);
state->bt_status_label = sub;
GtkWidget *scroll = gtk_scrolled_window_new();
gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
gtk_widget_set_vexpand(scroll, TRUE);
GtkWidget *list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
gtk_box_append(GTK_BOX(vbox), scroll);
state->bt_dev_list = list;
return btn;
}
