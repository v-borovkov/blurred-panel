#ifndef PANEL_H
#define PANEL_H

#include <gtk/gtk.h>
#include <gtk4-layer-shell.h>
#include "blurred_theme.h"

#define PANEL_CAPSULE_HEIGHT 40
#define PANEL_FULLSCREEN_HEIGHT 28
#define PANEL_MARGIN_TOP 8
#define PANEL_MARGIN_SIDE 14
#define MAX_WORKSPACES 9

#define CALENDAR_WIDTH 560
#define CALENDAR_HEIGHT 460

#define STATUS_POPUP_WIDTH 340
#define MAX_CLIP_HISTORY 12
#define MAX_KBD_LAYOUTS 8

typedef struct {
    GtkApplication *app;

    /* Three independent layer-shell capsule windows aligned on the same top line */
    GtkWidget *ws_window;
    GtkWidget *clock_window;
    GtkWidget *status_window;
    GtkWidget *status_bg;
    GtkWidget *ws_capsule;
    GtkWidget *clock_capsule;
    GtkWidget *status_capsule;
    GtkWidget *fs_center_box;
    gboolean is_fullscreen;
    gboolean is_fs_exclusive;

    /* Left Capsule: Wayfire Workspaces */
    GtkWidget *ws_box;
    GtkWidget *ws_buttons[MAX_WORKSPACES];
    int ws_count;
    int ws_cols;
    int ws_rows;
    int active_ws_x;
    int active_ws_y;
    int focused_output_id;
    int wf_ipc_fd;
    guint wf_ipc_watch_id;

    /* Center Capsule: Date & Clock + Layer-Shell Blurred Calendar Overlay */
    GtkWidget *clock_button;
    GtkWidget *clock_label;
    GtkWidget *calendar_window;
    GtkWidget *calendar_vbox;
    GtkWidget *calendar_widget;
    guint clock_timer_id;

    /* Panel Settings (panel_config.c) */
    gboolean week_start_monday;
    gboolean use_24h;
    gboolean show_seconds;
    gboolean time_only;
    int date_format_idx;
    int font_size;
    gboolean show_clipboard;
    gboolean show_keyboard;
    gboolean show_notifications;
    GtkCssProvider *font_css_provider;
    GFileMonitor *panel_ini_monitor;

    /* Right Capsule: Status & SNI System Tray */
    GtkWidget *tray_box;
    GtkWidget *sni_menu_window;
    GtkWidget *sni_menu_title;
    GtkWidget *sni_menu_box;
    guint sni_watcher_owner_id;
    guint sni_reg_id;
    guint sni_name_watch_id;
    GDBusConnection *sni_conn;
    GHashTable *sni_items; /* key: "bus_name/obj_path" -> SniTrayItem* */

    /* Clipboard (panel_clipboard.c) */
    GtkWidget *clip_button;
    GtkWidget *clip_window;
    GtkWidget *clip_list_box;
    GList *clip_history;
    gboolean ignore_next_clip;

    /* Keyboard Layout (panel_keyboard.c) */
    GtkWidget *kbd_button;
    GtkWidget *kbd_label;
    GtkWidget *kbd_window;
    GtkWidget *kbd_list_box;
    char *kbd_layouts[MAX_KBD_LAYOUTS];
    int kbd_count;
    int kbd_index;

    /* Audio (panel_audio.c) */
    GtkWidget *audio_button;
    GtkWidget *spk_icon;
    GtkWidget *mic_icon;
    GtkWidget *audio_window;
    GtkWidget *spk_scale;
    GtkWidget *mic_scale;
    GtkWidget *spk_mute_btn;
    GtkWidget *mic_mute_btn;
    GtkWidget *spk_pct_label;
    GtkWidget *mic_pct_label;
    gboolean audio_updating_ui;

    /* Network (panel_network.c) */
    GtkWidget *net_button;
    GtkWidget *net_icon;
    GtkWidget *net_window;
    GtkWidget *net_status_label;
    GtkWidget *net_wifi_list;

    /* Notifications (panel_notifications.c) */
    GtkWidget *notif_button;
    GtkWidget *notif_icon;
    GtkWidget *notif_badge_label;
    GtkWidget *notif_window;
    GtkWidget *notif_list_box;
    int notif_cleared_max_id;

    /* Bluetooth (panel_bluetooth.c) */
    GtkWidget *bt_button;
    GtkWidget *bt_icon;
    GtkWidget *bt_window;
    GtkWidget *bt_power_switch;
    GtkWidget *bt_status_label;
    GtkWidget *bt_dev_list;
    gboolean bt_updating_ui;

    /* Battery (panel_battery.c) */
    GtkWidget *bat_button;
    GtkWidget *bat_icon;
    GtkWidget *bat_label;
    GtkWidget *bat_window;
    GtkWidget *bat_detail_label;

    /* Workspaces '+' button */
    GtkWidget *ws_add_button;

    guint status_timer_id;
} PanelState;

/* panel_squircle.c */
void on_draw_panel_capsule(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data);
void on_draw_panel_calendar(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data);

/* panel_workspaces.c */
GtkWidget *build_workspaces_capsule(PanelState *state);
void init_wayfire_workspaces(PanelState *state);
void cleanup_wayfire_workspaces(PanelState *state);

/* panel_clock.c */
GtkWidget *build_clock_capsule(PanelState *state);
void refresh_panel_clock(PanelState *state);
void rebuild_panel_calendar_widget(PanelState *state);

/* panel_config.c */
void load_panel_config(PanelState *state);
void apply_panel_font_css(PanelState *state);
void apply_panel_config_live(PanelState *state);
void init_panel_config_monitor(PanelState *state);

/* panel_tray.c */
void init_sni_tray(PanelState *state);
void cleanup_sni_tray(PanelState *state);
void sni_parse_service_arg(const char *arg, const char *sender, char **out_bus, char **out_path);
GdkTexture *sni_texture_from_argb32(int width, int height, const guint8 *argb_data, gsize len);

/* panel_clipboard.c */
GtkWidget *build_clipboard_control(PanelState *state);
void push_clipboard_entry(PanelState *state, const char *text);
void cleanup_clipboard_control(PanelState *state);

/* panel_keyboard.c */
GtkWidget *build_keyboard_control(PanelState *state);
void cleanup_keyboard_control(PanelState *state);

/* panel_audio.c */
GtkWidget *build_audio_control(PanelState *state);
void parse_wpctl_volume(const char *out, double *out_pct, gboolean *out_muted);
void refresh_audio_state(PanelState *state);

/* panel_network.c */
GtkWidget *build_network_control(PanelState *state);
void refresh_network_state(PanelState *state, gboolean scan_wifi);

/* panel_notifications.c */
GtkWidget *build_notifications_control(PanelState *state);
void refresh_notifications_state(PanelState *state);

/* panel_bluetooth.c */
GtkWidget *build_bluetooth_control(PanelState *state);
void refresh_bluetooth_state(PanelState *state);

/* panel_battery.c */
GtkWidget *build_battery_control(PanelState *state);
void refresh_battery_state(PanelState *state);

/* panel_status.c */
GtkWidget *build_status_capsule(PanelState *state);
void cleanup_panel_status(PanelState *state);

/* panel_ui.c */
void activate_panel(GtkApplication *app, gpointer user_data);
void set_panel_fullscreen_mode(PanelState *state, gboolean merged_bar, gboolean reserve_exclusive);
void recreate_panel_capsule_windows(PanelState *state);
GtkWidget *create_status_overlay_window(PanelState *state,
                                        const char *title,
                                        int width,
                                        int height,
                                        GtkWidget **out_content_vbox);
void toggle_status_popup(PanelState *state, GtkWidget *popup_win);
char *run_cmd_sync(const char *cmd);

#endif /* PANEL_H */