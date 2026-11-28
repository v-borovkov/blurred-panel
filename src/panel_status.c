#include "panel.h"

static gboolean on_status_poll_tick(gpointer user_data)
{
    PanelState *state = (PanelState *)user_data;
    if (!state)
        return G_SOURCE_REMOVE;

    refresh_audio_state(state);
    refresh_network_state(state, FALSE);
    refresh_bluetooth_state(state);
    refresh_battery_state(state);
    refresh_notifications_state(state);
    return G_SOURCE_CONTINUE;
}

void cleanup_panel_status(PanelState *state)
{
    if (!state)
        return;

    if (state->status_timer_id > 0)
    {
        g_source_remove(state->status_timer_id);
        state->status_timer_id = 0;
    }

    cleanup_sni_tray(state);
    cleanup_clipboard_control(state);
    cleanup_keyboard_control(state);
}

GtkWidget *build_status_capsule(PanelState *state)
{
    GtkWidget *overlay = gtk_overlay_new();
    gtk_widget_add_css_class(overlay, "panel-capsule");

    GtkWidget *bg = gtk_drawing_area_new();
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(bg), on_draw_panel_capsule, NULL, NULL);
    blurred_theme_register_canvas(bg);
    gtk_overlay_set_child(GTK_OVERLAY(overlay), bg);
    state->status_bg = bg;

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_add_css_class(box, "panel-capsule-content");
    gtk_widget_set_valign(box, GTK_ALIGN_CENTER);

    /* StatusNotifierItem (SNI) system tray icons */
    GtkWidget *tray_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_add_css_class(tray_box, "panel-tray-box");
    gtk_widget_set_visible(tray_box, FALSE);
    gtk_box_append(GTK_BOX(box), tray_box);
    state->tray_box = tray_box;
    init_sni_tray(state);

    /* Append the 4 modular status controls */
    gtk_box_append(GTK_BOX(box), build_clipboard_control(state));
    gtk_box_append(GTK_BOX(box), build_keyboard_control(state));
    gtk_box_append(GTK_BOX(box), build_audio_control(state));
    gtk_box_append(GTK_BOX(box), build_network_control(state));
    gtk_box_append(GTK_BOX(box), build_bluetooth_control(state));
    gtk_box_append(GTK_BOX(box), build_battery_control(state));
    gtk_box_append(GTK_BOX(box), build_notifications_control(state));

    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), box);
    gtk_overlay_set_measure_overlay(GTK_OVERLAY(overlay), box, TRUE);

    refresh_audio_state(state);
    refresh_network_state(state, FALSE);
    refresh_bluetooth_state(state);
    refresh_battery_state(state);
    refresh_notifications_state(state);
    state->status_timer_id = g_timeout_add_seconds(5, on_status_poll_tick, state);

    return overlay;
}