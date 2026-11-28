#include "panel.h"
#include <locale.h>

static char *format_panel_clock_text(PanelState *state, GDateTime *now)
{
    const char *time_fmt = NULL;
    if (state->use_24h)
        time_fmt = state->show_seconds ? "%H:%M:%S" : "%H:%M";
    else
        time_fmt = state->show_seconds ? "%I:%M:%S %p" : "%I:%M %p";

    if (state->time_only)
        return g_date_time_format(now, time_fmt);

    const char *date_fmt = "%a %d %b";
    switch (state->date_format_idx)
    {
    case 1:
        date_fmt = "%d %b %Y";
        break;
    case 2:
        date_fmt = "%Y-%m-%d";
        break;
    case 3:
        date_fmt = "%d.%m.%Y";
        break;
    case 0:
    default:
        date_fmt = "%a %d %b";
        break;
    }

    char *full_fmt = g_strdup_printf("%s  •  %s", date_fmt, time_fmt);
    char *res = g_date_time_format(now, full_fmt);
    g_free(full_fmt);
    return res;
}

static gboolean update_clock_label(gpointer user_data)
{
    PanelState *state = (PanelState *)user_data;
    if (!state || !state->clock_label)
        return G_SOURCE_REMOVE;

    GDateTime *now = g_date_time_new_now_local();
    if (!now)
        return G_SOURCE_CONTINUE;

    char *formatted = format_panel_clock_text(state, now);
    if (formatted)
    {
        gtk_label_set_text(GTK_LABEL(state->clock_label), formatted);
        g_free(formatted);
    }

    g_date_time_unref(now);
    return G_SOURCE_CONTINUE;
}

void refresh_panel_clock(PanelState *state)
{
    update_clock_label(state);
}

static void on_today_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    PanelState *state = (PanelState *)user_data;
    if (!state || !state->calendar_widget)
        return;

    GDateTime *now = g_date_time_new_now_local();
    if (now)
    {
#if GTK_CHECK_VERSION(4, 20, 0)
        gtk_calendar_set_date(GTK_CALENDAR(state->calendar_widget), now);
#else
        gtk_calendar_select_day(GTK_CALENDAR(state->calendar_widget), now);
#endif
        g_date_time_unref(now);
    }
}

static void hide_calendar_window(PanelState *state)
{
    if (state && state->calendar_window)
        gtk_widget_set_visible(state->calendar_window, FALSE);
}

static gboolean on_calendar_key_pressed(GtkEventControllerKey *ctrl,
                                        guint keyval,
                                        guint keycode,
                                        GdkModifierType mods,
                                        gpointer user_data)
{
    (void)ctrl;
    (void)keycode;
    (void)mods;
    if (keyval == GDK_KEY_Escape)
    {
        hide_calendar_window((PanelState *)user_data);
        return TRUE;
    }
    return FALSE;
}

static void on_calendar_active_changed(GObject *obj, GParamSpec *pspec, gpointer user_data)
{
    (void)pspec;
    PanelState *state = (PanelState *)user_data;
    if (!gtk_window_is_active(GTK_WINDOW(obj)))
        hide_calendar_window(state);
}

static GtkWidget *create_localized_calendar(gboolean start_monday)
{
    char *saved = g_strdup(setlocale(LC_TIME, NULL));
    if (start_monday)
    {
        if (!setlocale(LC_TIME, "en_GB.UTF-8"))
            setlocale(LC_TIME, "de_DE.UTF-8");
    }
    else
    {
        if (!setlocale(LC_TIME, "en_US.UTF-8"))
            setlocale(LC_TIME, "C");
    }

    GtkWidget *cal = gtk_calendar_new();
    if (saved)
    {
        setlocale(LC_TIME, saved);
        g_free(saved);
    }

    gtk_widget_add_css_class(cal, "panel-calendar-widget");
    gtk_widget_set_vexpand(cal, TRUE);
    gtk_widget_set_hexpand(cal, TRUE);
    return cal;
}

void rebuild_panel_calendar_widget(PanelState *state)
{
    if (!state || !state->calendar_vbox || !state->calendar_widget)
        return;

    gtk_box_remove(GTK_BOX(state->calendar_vbox), state->calendar_widget);
    GtkWidget *cal = create_localized_calendar(state->week_start_monday);
    gtk_box_append(GTK_BOX(state->calendar_vbox), cal);
    state->calendar_widget = cal;
    on_today_clicked(NULL, state);
}

static GtkWidget *build_calendar_overlay_window(PanelState *state)
{
    GtkWidget *win = gtk_application_window_new(state->app);
    gtk_window_set_title(GTK_WINDOW(win), "Blurred Panel - Calendar");
    gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
    gtk_window_set_resizable(GTK_WINDOW(win), FALSE);
    gtk_widget_add_css_class(win, "blurred-panel-window");

    gtk_layer_init_for_window(GTK_WINDOW(win));
    gtk_layer_set_layer(GTK_WINDOW(win), GTK_LAYER_SHELL_LAYER_OVERLAY);
    gtk_layer_set_namespace(GTK_WINDOW(win), "blurred-panel");

gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_ON_DEMAND);
gtk_layer_set_exclusive_zone(GTK_WINDOW(win), -1);
gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP,
PANEL_MARGIN_TOP + PANEL_CAPSULE_HEIGHT + 10);
gtk_window_set_default_size(GTK_WINDOW(win), CALENDAR_WIDTH, CALENDAR_HEIGHT);
gtk_widget_set_size_request(win, CALENDAR_WIDTH, CALENDAR_HEIGHT);
GtkEventController *key_ctrl = gtk_event_controller_key_new();
g_signal_connect(key_ctrl, "key-pressed", G_CALLBACK(on_calendar_key_pressed), state);
gtk_widget_add_controller(win, key_ctrl);
g_signal_connect(win, "notify::is-active", G_CALLBACK(on_calendar_active_changed), state);
GtkWidget *overlay = gtk_overlay_new();
gtk_widget_set_size_request(overlay, CALENDAR_WIDTH, CALENDAR_HEIGHT);
GtkWidget *bg = gtk_drawing_area_new();
gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(bg), CALENDAR_WIDTH);
gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(bg), CALENDAR_HEIGHT);
gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(bg), on_draw_panel_calendar, NULL, NULL);
blurred_theme_register_canvas(bg);
gtk_overlay_set_child(GTK_OVERLAY(overlay), bg);
GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
gtk_widget_add_css_class(vbox, "panel-calendar-box");
GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
GtkWidget *title = gtk_label_new("Calendar");
gtk_widget_add_css_class(title, "panel-calendar-title");
gtk_widget_set_hexpand(title, TRUE);
gtk_widget_set_halign(title, GTK_ALIGN_START);
GtkWidget *today_btn = gtk_button_new_with_label("Today");
gtk_widget_add_css_class(today_btn, "panel-today-btn");
g_signal_connect(today_btn, "clicked", G_CALLBACK(on_today_clicked), state);
gtk_box_append(GTK_BOX(header), title);
gtk_box_append(GTK_BOX(header), today_btn);
GtkWidget *calendar = create_localized_calendar(state->week_start_monday);
gtk_box_append(GTK_BOX(vbox), header);
gtk_box_append(GTK_BOX(vbox), calendar);
gtk_overlay_add_overlay(GTK_OVERLAY(overlay), vbox);
gtk_overlay_set_measure_overlay(GTK_OVERLAY(overlay), vbox, TRUE);
gtk_window_set_child(GTK_WINDOW(win), overlay);
state->calendar_vbox = vbox;
state->calendar_widget = calendar;
return win;
}
static void on_clock_clicked(GtkButton *btn, gpointer user_data)
{
(void)btn;
PanelState *state = (PanelState *)user_data;
if (!state || !state->calendar_window)
return;
gboolean visible = gtk_widget_get_visible(state->calendar_window);
if (visible)
{
gtk_widget_set_visible(state->calendar_window, FALSE);
}
else
{
on_today_clicked(NULL, state);
gtk_widget_set_visible(state->calendar_window, TRUE);
gtk_window_present(GTK_WINDOW(state->calendar_window));
}
}
GtkWidget *build_clock_capsule(PanelState *state)
{
GtkWidget *overlay = gtk_overlay_new();
gtk_widget_add_css_class(overlay, "panel-capsule");
GtkWidget *bg = gtk_drawing_area_new();
gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(bg), on_draw_panel_capsule, NULL, NULL);
blurred_theme_register_canvas(bg);
gtk_overlay_set_child(GTK_OVERLAY(overlay), bg);
GtkWidget *btn = gtk_button_new();
gtk_widget_add_css_class(btn, "panel-clock-btn");
gtk_widget_set_valign(btn, GTK_ALIGN_CENTER);
GtkWidget *lbl = gtk_label_new("");
gtk_widget_add_css_class(lbl, "panel-clock-label");
gtk_button_set_child(GTK_BUTTON(btn), lbl);
g_signal_connect(btn, "clicked", G_CALLBACK(on_clock_clicked), state);
gtk_overlay_add_overlay(GTK_OVERLAY(overlay), btn);
gtk_overlay_set_measure_overlay(GTK_OVERLAY(overlay), btn, TRUE);
state->clock_button = btn;
state->clock_label = lbl;
state->calendar_window = build_calendar_overlay_window(state);
update_clock_label(state);
state->clock_timer_id = g_timeout_add_seconds(1, update_clock_label, state);
return overlay;
}
