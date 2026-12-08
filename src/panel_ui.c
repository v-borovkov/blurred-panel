#include "panel.h"

static void load_panel_css(void)
{
    GtkCssProvider *provider = gtk_css_provider_new();
    if (g_file_test("src/panel.css", G_FILE_TEST_EXISTS))
        gtk_css_provider_load_from_path(provider, "src/panel.css");
    else if (g_file_test("/usr/share/blurred-panel/panel.css", G_FILE_TEST_EXISTS))
        gtk_css_provider_load_from_path(provider, "/usr/share/blurred-panel/panel.css");

    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(),
        GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
}

char *run_cmd_sync(const char *cmd)
{
    char *stdout_buf = NULL;
    gint exit_status = 0;
    if (g_spawn_command_line_sync(cmd, &stdout_buf, NULL, &exit_status, NULL))
        return stdout_buf;

    g_free(stdout_buf);
    return NULL;
}

static void hide_all_status_popups(PanelState *state, const GtkWidget *except_win)
{
    if (!state)
        return;

    if (state->clip_window && state->clip_window != except_win)
        gtk_widget_set_visible(state->clip_window, FALSE);
    if (state->kbd_window && state->kbd_window != except_win)
        gtk_widget_set_visible(state->kbd_window, FALSE);
    if (state->audio_window && state->audio_window != except_win)
        gtk_widget_set_visible(state->audio_window, FALSE);
    if (state->net_window && state->net_window != except_win)
        gtk_widget_set_visible(state->net_window, FALSE);
    if (state->bt_window && state->bt_window != except_win)
        gtk_widget_set_visible(state->bt_window, FALSE);
    if (state->bat_window && state->bat_window != except_win)
        gtk_widget_set_visible(state->bat_window, FALSE);
    if (state->notif_window && state->notif_window != except_win)
        gtk_widget_set_visible(state->notif_window, FALSE);
    if (state->sni_menu_window && state->sni_menu_window != except_win)
        gtk_widget_set_visible(state->sni_menu_window, FALSE);
    if (state->calendar_window && state->calendar_window != except_win)
        gtk_widget_set_visible(state->calendar_window, FALSE);
}

static gboolean on_popup_key_pressed(GtkEventControllerKey *ctrl,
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
        gtk_widget_set_visible(GTK_WIDGET(user_data), FALSE);
        return TRUE;
    }
    return FALSE;
}

static void on_popup_active_changed(GObject *obj, GParamSpec *pspec, gpointer user_data)
{
    (void)pspec;
    (void)user_data;
    if (!gtk_window_is_active(GTK_WINDOW(obj)))
        gtk_widget_set_visible(GTK_WIDGET(obj), FALSE);
}

GtkWidget *create_status_overlay_window(PanelState *state,
                                        const char *title,
                                        int width,
                                        int height,
                                        GtkWidget **out_content_vbox)
{
    GtkWidget *win = gtk_application_window_new(state->app);
    gtk_window_set_title(GTK_WINDOW(win), title);
    gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
    gtk_window_set_resizable(GTK_WINDOW(win), TRUE);
    gtk_widget_add_css_class(win, "blurred-panel-window");

    gtk_layer_init_for_window(GTK_WINDOW(win));
    gtk_layer_set_layer(GTK_WINDOW(win), GTK_LAYER_SHELL_LAYER_OVERLAY);
    gtk_layer_set_namespace(GTK_WINDOW(win), "blurred-panel");
    gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_ON_DEMAND);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(win), -1);

    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
    gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP,
                         PANEL_MARGIN_TOP + PANEL_CAPSULE_HEIGHT + 10);
    gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_RIGHT, PANEL_MARGIN_SIDE);

    gtk_window_set_default_size(GTK_WINDOW(win), width, height);
    gtk_widget_set_size_request(win, width, height);

    GtkEventController *key_ctrl = gtk_event_controller_key_new();
    g_signal_connect(key_ctrl, "key-pressed", G_CALLBACK(on_popup_key_pressed), win);
    gtk_widget_add_controller(win, key_ctrl);

    g_signal_connect(win, "notify::is-active", G_CALLBACK(on_popup_active_changed), NULL);

    GtkWidget *overlay = gtk_overlay_new();
    gtk_widget_set_size_request(overlay, width, height);

    GtkWidget *bg = gtk_drawing_area_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(bg), width);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(bg), height);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(bg), on_draw_panel_calendar, NULL, NULL);
    blurred_theme_register_canvas(bg);
    gtk_overlay_set_child(GTK_OVERLAY(overlay), bg);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_add_css_class(vbox, "panel-status-popup-box");

    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), vbox);
    gtk_overlay_set_measure_overlay(GTK_OVERLAY(overlay), vbox, TRUE);
    gtk_window_set_child(GTK_WINDOW(win), overlay);

    if (out_content_vbox)
        *out_content_vbox = vbox;
    return win;
}

void toggle_status_popup(PanelState *state, GtkWidget *popup_win)
{
    if (!state || !popup_win)
        return;

    gboolean was_visible = gtk_widget_get_visible(popup_win);
    hide_all_status_popups(state, popup_win);

    if (was_visible)
    {
        gtk_widget_set_visible(popup_win, FALSE);
    }
    else
    {
        gtk_widget_set_visible(popup_win, TRUE);
        gtk_window_present(GTK_WINDOW(popup_win));
    }
}

static GtkWidget *create_capsule_layer_window(GtkApplication *app,
                                              const char *title,
                                              gboolean anchor_left,
                                              gboolean anchor_right,
                                              gboolean own_exclusive_zone,
                                              GtkWidget *child)
{
    GtkWidget *win = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(win), title);
    gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
    gtk_window_set_resizable(GTK_WINDOW(win), TRUE);
    gtk_widget_add_css_class(win, "blurred-panel-window");

    gtk_layer_init_for_window(GTK_WINDOW(win));
    gtk_layer_set_layer(GTK_WINDOW(win), GTK_LAYER_SHELL_LAYER_TOP);
    gtk_layer_set_namespace(GTK_WINDOW(win), "blurred-panel");

    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_LEFT, anchor_left);
    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_RIGHT, anchor_right);

    gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, PANEL_MARGIN_TOP);
    if (anchor_left)
        gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_LEFT, PANEL_MARGIN_SIDE);
    if (anchor_right)
        gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_RIGHT, PANEL_MARGIN_SIDE);

    if (own_exclusive_zone)
        gtk_layer_auto_exclusive_zone_enable(GTK_WINDOW(win));
    else
        gtk_layer_set_exclusive_zone(GTK_WINDOW(win), -1);

    /* Let GTK natural width drive the surface size cleanly on every add/remove */
    gtk_window_set_default_size(GTK_WINDOW(win), 140, PANEL_CAPSULE_HEIGHT);
    gtk_widget_set_size_request(win, 120, PANEL_CAPSULE_HEIGHT);
    gtk_window_set_child(GTK_WINDOW(win), child);
    return win;
}

void set_panel_fullscreen_mode(PanelState *state, gboolean fullscreen, gboolean reserve_exclusive)
{
    if (!state || !state->ws_window || !state->clock_window || !state->status_window)
        return;
    if (state->is_fullscreen == fullscreen && state->is_fs_exclusive == reserve_exclusive)
        return;
    if (state->is_fullscreen && fullscreen && state->is_fs_exclusive != reserve_exclusive)
    {
        state->is_fs_exclusive = reserve_exclusive;
        gtk_layer_set_exclusive_zone(GTK_WINDOW(state->ws_window), reserve_exclusive ? PANEL_FULLSCREEN_HEIGHT : -1);
        return;
    }

    state->is_fullscreen = fullscreen;
    state->is_fs_exclusive = reserve_exclusive;
    hide_all_status_popups(state, NULL);

    if (fullscreen)
    {
        if (state->clock_capsule && gtk_widget_get_parent(state->clock_capsule) == state->clock_window)
        {
            g_object_ref(state->clock_capsule);
            gtk_window_set_child(GTK_WINDOW(state->clock_window), NULL);
        }
        if (state->status_capsule && gtk_widget_get_parent(state->status_capsule) == state->status_window)
        {
            g_object_ref(state->status_capsule);
            gtk_window_set_child(GTK_WINDOW(state->status_window), NULL);
        }
        if (state->ws_capsule && gtk_widget_get_parent(state->ws_capsule) == state->ws_window)
        {
            g_object_ref(state->ws_capsule);
            gtk_window_set_child(GTK_WINDOW(state->ws_window), NULL);
        }

        gtk_widget_set_visible(state->clock_window, FALSE);
        gtk_widget_set_visible(state->status_window, FALSE);

        GtkWidget *overlay = gtk_overlay_new();
        gtk_widget_add_css_class(overlay, "panel-fullscreen-bar");

        GtkWidget *bg = gtk_drawing_area_new();
        gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(bg), on_draw_panel_capsule, NULL, NULL);
        blurred_theme_register_canvas(bg);
        gtk_overlay_set_child(GTK_OVERLAY(overlay), bg);

        GtkWidget *cbox = gtk_center_box_new();
        gtk_widget_add_css_class(cbox, "panel-fullscreen-inner");
        gtk_widget_set_valign(cbox, GTK_ALIGN_CENTER);

        if (state->ws_capsule)
        {
            gtk_center_box_set_start_widget(GTK_CENTER_BOX(cbox), state->ws_capsule);
            g_object_unref(state->ws_capsule);
        }
        if (state->clock_capsule)
        {
            gtk_center_box_set_center_widget(GTK_CENTER_BOX(cbox), state->clock_capsule);
            g_object_unref(state->clock_capsule);
        }
        if (state->status_capsule)
        {
            gtk_center_box_set_end_widget(GTK_CENTER_BOX(cbox), state->status_capsule);
            g_object_unref(state->status_capsule);
        }

        gtk_overlay_add_overlay(GTK_OVERLAY(overlay), cbox);
        gtk_overlay_set_measure_overlay(GTK_OVERLAY(overlay), cbox, TRUE);
        state->fs_center_box = cbox;

        gtk_widget_add_css_class(state->ws_window, "panel-fullscreen-bar");
        gtk_layer_set_layer(GTK_WINDOW(state->ws_window), GTK_LAYER_SHELL_LAYER_OVERLAY);
        gtk_layer_set_anchor(GTK_WINDOW(state->ws_window), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
        gtk_layer_set_anchor(GTK_WINDOW(state->ws_window), GTK_LAYER_SHELL_EDGE_LEFT, TRUE);
        gtk_layer_set_anchor(GTK_WINDOW(state->ws_window), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
        gtk_layer_set_margin(GTK_WINDOW(state->ws_window), GTK_LAYER_SHELL_EDGE_TOP, 0);
        gtk_layer_set_margin(GTK_WINDOW(state->ws_window), GTK_LAYER_SHELL_EDGE_LEFT, 0);
        gtk_layer_set_margin(GTK_WINDOW(state->ws_window), GTK_LAYER_SHELL_EDGE_RIGHT, 0);
        gtk_layer_set_exclusive_zone(GTK_WINDOW(state->ws_window), reserve_exclusive ? PANEL_FULLSCREEN_HEIGHT : -1);

        gtk_widget_set_size_request(state->ws_window, -1, PANEL_FULLSCREEN_HEIGHT);
        gtk_window_set_default_size(GTK_WINDOW(state->ws_window), -1, PANEL_FULLSCREEN_HEIGHT);
        gtk_window_set_child(GTK_WINDOW(state->ws_window), overlay);
    }
    else
    {
        if (state->fs_center_box)
        {
            if (state->ws_capsule)
                g_object_ref(state->ws_capsule);
            if (state->clock_capsule)
                g_object_ref(state->clock_capsule);
            if (state->status_capsule)
                g_object_ref(state->status_capsule);

            gtk_center_box_set_start_widget(GTK_CENTER_BOX(state->fs_center_box), NULL);
            gtk_center_box_set_center_widget(GTK_CENTER_BOX(state->fs_center_box), NULL);
            gtk_center_box_set_end_widget(GTK_CENTER_BOX(state->fs_center_box), NULL);
            state->fs_center_box = NULL;
        }

        gtk_widget_remove_css_class(state->ws_window, "panel-fullscreen-bar");
        gtk_layer_set_layer(GTK_WINDOW(state->ws_window), GTK_LAYER_SHELL_LAYER_TOP);
        gtk_layer_set_anchor(GTK_WINDOW(state->ws_window), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
        gtk_layer_set_anchor(GTK_WINDOW(state->ws_window), GTK_LAYER_SHELL_EDGE_LEFT, TRUE);
        gtk_layer_set_anchor(GTK_WINDOW(state->ws_window), GTK_LAYER_SHELL_EDGE_RIGHT, FALSE);
        gtk_layer_set_margin(GTK_WINDOW(state->ws_window), GTK_LAYER_SHELL_EDGE_TOP, PANEL_MARGIN_TOP);
        gtk_layer_set_margin(GTK_WINDOW(state->ws_window), GTK_LAYER_SHELL_EDGE_LEFT, PANEL_MARGIN_SIDE);
        gtk_layer_set_margin(GTK_WINDOW(state->ws_window), GTK_LAYER_SHELL_EDGE_RIGHT, 0);
        gtk_layer_set_exclusive_zone(GTK_WINDOW(state->ws_window), -1);
        gtk_widget_set_size_request(state->ws_window, 120, PANEL_CAPSULE_HEIGHT);
        gtk_window_set_default_size(GTK_WINDOW(state->ws_window), 140, PANEL_CAPSULE_HEIGHT);

        if (state->ws_capsule)
        {
            gtk_window_set_child(GTK_WINDOW(state->ws_window), state->ws_capsule);
            g_object_unref(state->ws_capsule);
        }
        if (state->clock_capsule)
        {
            gtk_window_set_child(GTK_WINDOW(state->clock_window), state->clock_capsule);
            g_object_unref(state->clock_capsule);
        }
        if (state->status_capsule)
        {
            gtk_window_set_child(GTK_WINDOW(state->status_window), state->status_capsule);
            g_object_unref(state->status_capsule);
        }

        gtk_widget_set_visible(state->clock_window, TRUE);
        gtk_widget_set_visible(state->status_window, TRUE);
        gtk_window_present(GTK_WINDOW(state->clock_window));
        gtk_window_present(GTK_WINDOW(state->status_window));
    }
}

void recreate_panel_capsule_windows(PanelState *state)
{
    if (!state || !state->app)
        return;
    if (state->is_fullscreen)
        set_panel_fullscreen_mode(state, FALSE, FALSE);

    /* Rebuild Clock Capsule + Layer-Shell Window */
    if (state->clock_timer_id > 0)
    {
        g_source_remove(state->clock_timer_id);
        state->clock_timer_id = 0;
    }
    GtkWidget *old_cal = state->calendar_window;
    GtkWidget *old_clk = state->clock_window;
    GtkWidget *clock_capsule = build_clock_capsule(state);
    state->clock_capsule = clock_capsule;
    state->clock_window = create_capsule_layer_window(
        state->app, "Blurred Panel - Clock", FALSE, FALSE, TRUE, clock_capsule);
    gtk_window_present(GTK_WINDOW(state->clock_window));
    if (old_cal && GTK_IS_WINDOW(old_cal))
        gtk_window_destroy(GTK_WINDOW(old_cal));
    if (old_clk && GTK_IS_WINDOW(old_clk))
        gtk_window_destroy(GTK_WINDOW(old_clk));

    /* Rebuild Status Capsule + Layer-Shell Window */
    cleanup_panel_status(state);
    if (state->clip_window && GTK_IS_WINDOW(state->clip_window))
        gtk_window_destroy(GTK_WINDOW(state->clip_window));
    if (state->kbd_window && GTK_IS_WINDOW(state->kbd_window))
        gtk_window_destroy(GTK_WINDOW(state->kbd_window));
    if (state->audio_window && GTK_IS_WINDOW(state->audio_window))
        gtk_window_destroy(GTK_WINDOW(state->audio_window));
    if (state->net_window && GTK_IS_WINDOW(state->net_window))
        gtk_window_destroy(GTK_WINDOW(state->net_window));
    if (state->bt_window && GTK_IS_WINDOW(state->bt_window))
        gtk_window_destroy(GTK_WINDOW(state->bt_window));
    if (state->bat_window && GTK_IS_WINDOW(state->bat_window))
        gtk_window_destroy(GTK_WINDOW(state->bat_window));
    if (state->notif_window && GTK_IS_WINDOW(state->notif_window))
        gtk_window_destroy(GTK_WINDOW(state->notif_window));
    if (state->sni_menu_window && GTK_IS_WINDOW(state->sni_menu_window))
        gtk_window_destroy(GTK_WINDOW(state->sni_menu_window));

    state->clip_window = NULL;
    state->kbd_window = NULL;
    state->audio_window = NULL;
    state->net_window = NULL;
    state->bt_window = NULL;
    state->bat_window = NULL;
    state->notif_window = NULL;
    state->sni_menu_window = NULL;

    GtkWidget *old_st = state->status_window;
    GtkWidget *status_capsule = build_status_capsule(state);
    state->status_capsule = status_capsule;
    state->status_window = create_capsule_layer_window(
        state->app, "Blurred Panel - Status", FALSE, TRUE, FALSE, status_capsule);
    gtk_window_present(GTK_WINDOW(state->status_window));
    if (old_st && GTK_IS_WINDOW(old_st))
        gtk_window_destroy(GTK_WINDOW(old_st));

    if (state->clip_button)
        gtk_widget_set_visible(state->clip_button, state->show_clipboard);
    if (state->kbd_button)
        gtk_widget_set_visible(state->kbd_button, state->show_keyboard);
    if (state->notif_button)
        gtk_widget_set_visible(state->notif_button, state->show_notifications);
}

void activate_panel(GtkApplication *app, gpointer user_data)
{
    (void)user_data;

    PanelState *state = g_new0(PanelState, 1);
    state->app = app;
    load_panel_config(state);
    apply_panel_font_css(state);
    g_object_set_data(G_OBJECT(app), "panel-state", state);

    load_panel_css();

    GtkWidget *ws_capsule = build_workspaces_capsule(state);
    GtkWidget *clock_capsule = build_clock_capsule(state);
    GtkWidget *status_capsule = build_status_capsule(state);

    state->ws_capsule = ws_capsule;
    state->clock_capsule = clock_capsule;
    state->status_capsule = status_capsule;

    state->ws_window = create_capsule_layer_window(
        app, "Blurred Panel - Workspaces", TRUE, FALSE, FALSE, ws_capsule);

    state->clock_window = create_capsule_layer_window(
        app, "Blurred Panel - Clock", FALSE, FALSE, TRUE, clock_capsule);

    state->status_window = create_capsule_layer_window(
        app, "Blurred Panel - Status", FALSE, TRUE, FALSE, status_capsule);

    gtk_window_present(GTK_WINDOW(state->ws_window));
    gtk_window_present(GTK_WINDOW(state->clock_window));
    gtk_window_present(GTK_WINDOW(state->status_window));
    apply_panel_config_live(state);
    init_panel_config_monitor(state);
}