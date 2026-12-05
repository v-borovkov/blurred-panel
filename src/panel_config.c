#include "panel.h"
#include <locale.h>

static char *get_panel_ini_path(void)
{
    char *dir = g_build_filename(g_get_user_config_dir(), "blurred_panel", NULL);
    g_mkdir_with_parents(dir, 0755);
    char *path = g_build_filename(dir, "panel.ini", NULL);
    g_free(dir);
    return path;
}

void apply_panel_font_css(PanelState *state)
{
    if (!state || !gdk_display_get_default())
        return;

    if (!state->font_css_provider)
    {
        state->font_css_provider = gtk_css_provider_new();
        gtk_style_context_add_provider_for_display(
            gdk_display_get_default(),
            GTK_STYLE_PROVIDER(state->font_css_provider),
            GTK_STYLE_PROVIDER_PRIORITY_USER);
    }

    int sz = CLAMP(state->font_size > 0 ? state->font_size : 13, 10, 20);
    char *css = g_strdup_printf(
        ".panel-clock-label, button.panel-ws-btn, .panel-kbd-label {\n"
        "    font-size: %dpx;\n"
        "}\n",
        sz);
    gtk_css_provider_load_from_string(state->font_css_provider, css);
    g_free(css);
}

void load_panel_config(PanelState *state)
{
    if (!state)
        return;

    state->week_start_monday = TRUE;
    state->use_24h = TRUE;
    state->show_seconds = FALSE;
    state->time_only = FALSE;
    state->date_format_idx = 0;
    state->font_size = 13;
    state->show_clipboard = TRUE;
    state->show_keyboard = TRUE;
    state->show_notifications = TRUE;

    char *path = get_panel_ini_path();
    GKeyFile *kf = g_key_file_new();
    if (g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL))
    {
        if (g_key_file_has_key(kf, "Panel", "week_start_monday", NULL))
            state->week_start_monday = g_key_file_get_boolean(kf, "Panel", "week_start_monday", NULL);
        if (g_key_file_has_key(kf, "Panel", "use_24h", NULL))
            state->use_24h = g_key_file_get_boolean(kf, "Panel", "use_24h", NULL);
        if (g_key_file_has_key(kf, "Panel", "show_seconds", NULL))
            state->show_seconds = g_key_file_get_boolean(kf, "Panel", "show_seconds", NULL);
        if (g_key_file_has_key(kf, "Panel", "time_only", NULL))
            state->time_only = g_key_file_get_boolean(kf, "Panel", "time_only", NULL);
        if (g_key_file_has_key(kf, "Panel", "date_format_idx", NULL))
            state->date_format_idx = CLAMP(g_key_file_get_integer(kf, "Panel", "date_format_idx", NULL), 0, 3);
        if (g_key_file_has_key(kf, "Panel", "font_size", NULL))
            state->font_size = CLAMP(g_key_file_get_integer(kf, "Panel", "font_size", NULL), 10, 20);
        if (g_key_file_has_key(kf, "Panel", "show_clipboard", NULL))
            state->show_clipboard = g_key_file_get_boolean(kf, "Panel", "show_clipboard", NULL);
        if (g_key_file_has_key(kf, "Panel", "show_keyboard", NULL))
            state->show_keyboard = g_key_file_get_boolean(kf, "Panel", "show_keyboard", NULL);
        if (g_key_file_has_key(kf, "Panel", "show_notifications", NULL))
            state->show_notifications = g_key_file_get_boolean(kf, "Panel", "show_notifications", NULL);
    }
    g_key_file_free(kf);
    g_free(path);
}

void apply_panel_config_live(PanelState *state)
{
    if (!state)
        return;

    gboolean prev_monday = state->week_start_monday;
    load_panel_config(state);
    apply_panel_font_css(state);

    if (state->clip_button)
        gtk_widget_set_visible(state->clip_button, state->show_clipboard);
    if (state->kbd_button)
        gtk_widget_set_visible(state->kbd_button, state->show_keyboard);
    if (state->notif_button)
        gtk_widget_set_visible(state->notif_button, state->show_notifications);

    if (state->calendar_widget && prev_monday != state->week_start_monday)
        rebuild_panel_calendar_widget(state);

    refresh_panel_clock(state);

    if (state->app && state->clock_window && state->status_window && gtk_widget_get_mapped(state->clock_window))
        recreate_panel_capsule_windows(state);
}

static guint panel_ini_timer_id = 0;

static gboolean on_panel_ini_debounced_cb(gpointer user_data)
{
    panel_ini_timer_id = 0;
    apply_panel_config_live((PanelState *)user_data);
    return G_SOURCE_REMOVE;
}

static void on_panel_ini_changed(GFileMonitor *mon,
                                 GFile *file,
                                 GFile *other_file,
                                 GFileMonitorEvent event_type,
                                 gpointer user_data)
{
    (void)mon;
    (void)file;
    (void)other_file;
    if (event_type != G_FILE_MONITOR_EVENT_CHANGED &&
        event_type != G_FILE_MONITOR_EVENT_CREATED &&
        event_type != G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT)
        return;

    if (panel_ini_timer_id != 0)
        g_source_remove(panel_ini_timer_id);
    panel_ini_timer_id = g_timeout_add(80, on_panel_ini_debounced_cb, user_data);
}

void init_panel_config_monitor(PanelState *state)
{
    if (!state)
        return;

    char *path = get_panel_ini_path();
    GFile *f = g_file_new_for_path(path);
    GFileMonitor *mon = g_file_monitor_file(f, G_FILE_MONITOR_NONE, NULL, NULL);
    if (mon)
    {
        g_signal_connect(mon, "changed", G_CALLBACK(on_panel_ini_changed), state);
        state->panel_ini_monitor = mon;
    }
    g_object_unref(f);
    g_free(path);
}
