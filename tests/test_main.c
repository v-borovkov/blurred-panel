#include "../src/panel.h"
#include <string.h>

static GtkApplication *create_registered_test_app(const char *app_id)
{
    GtkApplication *app = gtk_application_new(app_id, G_APPLICATION_NON_UNIQUE);
    GError *err = NULL;
    gboolean ok = g_application_register(G_APPLICATION(app), NULL, &err);
    if (err)
    {
        g_warning("g_application_register: %s", err->message);
        g_error_free(err);
    }
    g_assert_true(ok);
    return app;
}

static void test_squircle_drawing_no_leaks(void)
{
    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 320, 48);
    cairo_t *cr = cairo_create(surf);

    on_draw_panel_capsule(NULL, cr, 320, 48, NULL);
    on_draw_panel_calendar(NULL, cr, 560, 460, NULL);

    /* Zero / negative size safety */
    on_draw_panel_capsule(NULL, cr, 0, 0, NULL);
    on_draw_panel_calendar(NULL, cr, -10, 20, NULL);

    cairo_destroy(cr);
    cairo_surface_destroy(surf);
}

static void test_workspaces_capsule_creation(void)
{
    PanelState *state = g_new0(PanelState, 1);
    GtkWidget *cap = build_workspaces_capsule(state);

    g_assert_nonnull(cap);
    g_assert_cmpint(state->ws_count, >=, 1);
    GtkWidget *first_btn = *(state->ws_buttons + 0);
    g_assert_nonnull(first_btn);
    g_assert_true(gtk_widget_has_css_class(first_btn, "panel-ws-btn"));

    cleanup_wayfire_workspaces(state);
    g_object_ref_sink(cap);
    g_object_unref(cap);
    g_free(state);
}

static void test_clock_and_calendar_creation(void)
{
    GtkApplication *app = create_registered_test_app("com.github.blurredpanel.testclock");
    PanelState *state = g_new0(PanelState, 1);
    state->app = app;

    GtkWidget *cap = build_clock_capsule(state);
    g_assert_nonnull(cap);
    g_assert_nonnull(state->clock_label);
    g_assert_nonnull(state->calendar_window);
    g_assert_nonnull(state->calendar_widget);

    const char *text = gtk_label_get_text(GTK_LABEL(state->clock_label));
    g_assert_nonnull(text);
    g_assert_true(strlen(text) > 5);

    if (state->clock_timer_id > 0)
    {
        g_source_remove(state->clock_timer_id);
        state->clock_timer_id = 0;
    }

    gtk_window_destroy(GTK_WINDOW(state->calendar_window));
    g_object_ref_sink(cap);
    g_object_unref(cap);
    g_free(state);
    g_object_unref(app);
}

static void test_clipboard_history_dedup_and_cap(void)
{
    GtkApplication *app = create_registered_test_app("com.github.blurredpanel.testclip");
    PanelState *state = g_new0(PanelState, 1);
    state->app = app;

    GtkWidget *btn = build_clipboard_control(state);
    g_assert_nonnull(btn);
    g_assert_nonnull(state->clip_window);

    /* Push more than MAX_CLIP_HISTORY items + duplicate check */
    for (int i = 0; i < MAX_CLIP_HISTORY + 5; i++)
    {
        char *entry = g_strdup_printf("snippet-%d", i);
        push_clipboard_entry(state, entry);
        g_free(entry);
    }

    g_assert_cmpuint(g_list_length(state->clip_history), ==, MAX_CLIP_HISTORY);

    /* Re-pushing an older item moves it to the front without increasing count */
    push_clipboard_entry(state, "snippet-10");
    g_assert_cmpuint(g_list_length(state->clip_history), ==, MAX_CLIP_HISTORY);
    g_assert_cmpstr((const char *)state->clip_history->data, ==, "snippet-10");

    cleanup_clipboard_control(state);
    g_assert_null(state->clip_history);

    gtk_window_destroy(GTK_WINDOW(state->clip_window));
    g_object_ref_sink(btn);
    g_object_unref(btn);
    g_free(state);
    g_object_unref(app);
}

static void test_keyboard_control_lifecycle(void)
{
    GtkApplication *app = create_registered_test_app("com.github.blurredpanel.testkbd");
    PanelState *state = g_new0(PanelState, 1);
    state->app = app;

    GtkWidget *btn = build_keyboard_control(state);
    g_assert_nonnull(btn);
    g_assert_cmpint(state->kbd_count, >=, 1);
    g_assert_nonnull(state->kbd_label);

    cleanup_keyboard_control(state);
    g_assert_cmpint(state->kbd_count, ==, 0);

    gtk_window_destroy(GTK_WINDOW(state->kbd_window));
    g_object_ref_sink(btn);
    g_object_unref(btn);
    g_free(state);
    g_object_unref(app);
}

static void test_wpctl_volume_parser(void)
{
    double pct = 0.0;
    gboolean muted = FALSE;

    parse_wpctl_volume("Volume: 0.74", &pct, &muted);
    g_assert_cmpfloat_with_epsilon(pct, 74.0, 0.01);
    g_assert_false(muted);

    parse_wpctl_volume("Volume: 0.35 [MUTED]", &pct, &muted);
    g_assert_cmpfloat_with_epsilon(pct, 35.0, 0.01);
    g_assert_true(muted);

    parse_wpctl_volume("Volume: 1.50", &pct, &muted);
    g_assert_cmpfloat_with_epsilon(pct, 100.0, 0.01);
    g_assert_false(muted);
}

static void test_sni_service_arg_and_pixmap_parsing(void)
{
    char *bus = NULL;
    char *path = NULL;

    /* Case 1: Object path only -> uses sender bus name */
    sni_parse_service_arg("/org/ayatana/NotificationItem/telegram/Menu", ":1.42", &bus, &path);
    g_assert_cmpstr(bus, ==, ":1.42");
    g_assert_cmpstr(path, ==, "/org/ayatana/NotificationItem/telegram/Menu");
    g_free(bus);
    g_free(path);

    /* Case 2: Bus name only -> defaults to /StatusNotifierItem */
    sni_parse_service_arg(":1.99", ":1.99", &bus, &path);
    g_assert_cmpstr(bus, ==, ":1.99");
    g_assert_cmpstr(path, ==, "/StatusNotifierItem");
    g_free(bus);
    g_free(path);

    /* Case 3: Combined bus + path */
    sni_parse_service_arg("org.kde.StatusNotifierItem-123-1/StatusNotifierItem", ":1.10", &bus, &path);
    g_assert_cmpstr(bus, ==, "org.kde.StatusNotifierItem-123-1");
    g_assert_cmpstr(path, ==, "/StatusNotifierItem");
    g_free(bus);
    g_free(path);

    /* ARGB32 -> GdkTexture conversion (16 bytes = 2x2 pixels) */
    const guint8 *argb = (const guint8 *)"\xFF\xFF\x80\x00\xFF\x10\x20\x30\x80\x40\x50\x60\x00\x00\x00\x00";
    GdkTexture *tex = sni_texture_from_argb32(2, 2, argb, 16);
    g_assert_nonnull(tex);
    g_assert_cmpint(gdk_texture_get_width(tex), ==, 2);
    g_assert_cmpint(gdk_texture_get_height(tex), ==, 2);
    g_object_unref(tex);

    /* Invalid short buffer returns NULL safely */
    g_assert_null(sni_texture_from_argb32(4, 4, argb, 16));
}

static void test_workspaces_four_and_add_button(void)
{
    PanelState state;
    memset(&state, 0, sizeof(state));
    state.app = GTK_APPLICATION(g_application_get_default());

    GtkWidget *cap = build_workspaces_capsule(&state);
    g_assert_nonnull(cap);
    g_object_ref_sink(cap);

    /* Ensure default 4-workspace layout + '+' button when Wayfire socket is absent */
    if (!g_getenv("WAYFIRE_SOCKET"))
    {
        g_assert_cmpint(state.ws_count, ==, 4);
        g_assert_nonnull(state.ws_add_button);
        g_assert_true(GTK_IS_BUTTON(state.ws_add_button));
    }

    cleanup_wayfire_workspaces(&state);
    g_object_unref(cap);
}

static void test_mako_notifications_control(void)
{
    PanelState state;
    memset(&state, 0, sizeof(state));
    state.app = gtk_application_new("com.github.blurredpanel.test.notif", G_APPLICATION_DEFAULT_FLAGS);
    g_application_register(G_APPLICATION(state.app), NULL, NULL);

    GtkWidget *btn = build_notifications_control(&state);
    g_assert_nonnull(btn);
    g_assert_nonnull(state.notif_window);
    g_assert_nonnull(state.notif_list_box);
    g_object_ref_sink(btn);

    refresh_notifications_state(&state);
    g_assert_nonnull(gtk_widget_get_first_child(state.notif_list_box));

    gtk_window_destroy(GTK_WINDOW(state.notif_window));
    g_object_unref(btn);
    g_object_unref(state.app);
}

static void test_bluetooth_and_battery_controls(void)
{
    PanelState state;
    memset(&state, 0, sizeof(state));
    state.app = gtk_application_new("com.github.blurredpanel.test.hw", G_APPLICATION_DEFAULT_FLAGS);
    g_application_register(G_APPLICATION(state.app), NULL, NULL);

    GtkWidget *bt_btn = build_bluetooth_control(&state);
    g_assert_nonnull(bt_btn);
    g_assert_nonnull(state.bt_window);
    g_object_ref_sink(bt_btn);
    refresh_bluetooth_state(&state);

    GtkWidget *bat_btn = build_battery_control(&state);
    g_assert_nonnull(bat_btn);
    g_assert_nonnull(state.bat_window);
    g_object_ref_sink(bat_btn);
    refresh_battery_state(&state);

    gtk_window_destroy(GTK_WINDOW(state.bt_window));
    gtk_window_destroy(GTK_WINDOW(state.bat_window));
    g_object_unref(bt_btn);
    g_object_unref(bat_btn);
    g_object_unref(state.app);
}

static void test_panel_config_and_calendar_week_start(void)
{
    PanelState state;
    memset(&state, 0, sizeof(state));
    state.app = gtk_application_new("com.github.blurredpanel.test.cfg", G_APPLICATION_DEFAULT_FLAGS);
    g_application_register(G_APPLICATION(state.app), NULL, NULL);

    load_panel_config(&state);
    state.font_size = 15;
    state.time_only = TRUE;
    state.use_24h = FALSE;
    apply_panel_font_css(&state);

    GtkWidget *clk = build_clock_capsule(&state);
    g_assert_nonnull(clk);
    g_object_ref_sink(clk);

    state.week_start_monday = FALSE;
    rebuild_panel_calendar_widget(&state);
    g_assert_nonnull(state.calendar_widget);

    if (state.clock_timer_id > 0)
    {
        g_source_remove(state.clock_timer_id);
        state.clock_timer_id = 0;
    }
    if (state.font_css_provider)
        g_object_unref(state.font_css_provider);
    gtk_window_destroy(GTK_WINDOW(state.calendar_window));
    g_object_unref(clk);
    g_object_unref(state.app);
}

int main(int argc, char **argv)
{
    g_setenv("GSK_RENDERER", "cairo", FALSE);
    g_setenv("GTK_A11Y", "none", FALSE);
    g_setenv("GDK_DEBUG", "no-portals", FALSE);

    g_test_init(&argc, &argv, NULL);
    g_log_set_always_fatal(G_LOG_LEVEL_CRITICAL | G_LOG_LEVEL_ERROR);
    gtk_init();

    g_test_add_func("/panel/squircle_drawing", test_squircle_drawing_no_leaks);
    g_test_add_func("/panel/workspaces_capsule", test_workspaces_capsule_creation);
    g_test_add_func("/panel/clock_and_calendar", test_clock_and_calendar_creation);
    g_test_add_func("/panel/clipboard_history", test_clipboard_history_dedup_and_cap);
    g_test_add_func("/panel/keyboard_control", test_keyboard_control_lifecycle);
    g_test_add_func("/panel/wpctl_volume_parser", test_wpctl_volume_parser);
    g_test_add_func("/panel/sni_parsing_and_pixmap", test_sni_service_arg_and_pixmap_parsing);
    g_test_add_func("/panel/workspaces_four_and_add_button", test_workspaces_four_and_add_button);
    g_test_add_func("/panel/mako_notifications_control", test_mako_notifications_control);
    g_test_add_func("/panel/bluetooth_and_battery_controls", test_bluetooth_and_battery_controls);
    g_test_add_func("/panel/config_and_calendar_week_start", test_panel_config_and_calendar_week_start);

    return g_test_run();
}