#include "panel.h"
#include <string.h>

void parse_wpctl_volume(const char *out, double *out_pct, gboolean *out_muted)
{
    *out_pct = 50.0;
    *out_muted = FALSE;
    if (!out)
        return;

    if (strstr(out, "[MUTED]"))
        *out_muted = TRUE;

    const char *colon = strchr(out, ':');
    if (colon)
    {
        double val = g_ascii_strtod(colon + 1, NULL);
        if (val >= 0.0)
            *out_pct = CLAMP(val * 100.0, 0.0, 100.0);
    }
}

void refresh_audio_state(PanelState *state)
{
    if (!state)
        return;

    double spk_pct = 50.0, mic_pct = 50.0;
    gboolean spk_muted = FALSE, mic_muted = FALSE;

    char *spk_out = run_cmd_sync("wpctl get-volume @DEFAULT_AUDIO_SINK@");
    parse_wpctl_volume(spk_out, &spk_pct, &spk_muted);
    g_free(spk_out);

    char *mic_out = run_cmd_sync("wpctl get-volume @DEFAULT_AUDIO_SOURCE@");
    parse_wpctl_volume(mic_out, &mic_pct, &mic_muted);
    g_free(mic_out);

    if (state->spk_icon)
    {
        const char *icon = "audio-volume-high-symbolic";
        if (spk_muted || spk_pct <= 0.5)
            icon = "audio-volume-muted-symbolic";
        else if (spk_pct < 35.0)
            icon = "audio-volume-low-symbolic";
        else if (spk_pct < 70.0)
            icon = "audio-volume-medium-symbolic";
        gtk_image_set_from_icon_name(GTK_IMAGE(state->spk_icon), icon);
    }

    if (state->mic_icon)
    {
        gtk_image_set_from_icon_name(
            GTK_IMAGE(state->mic_icon),
            mic_muted ? "microphone-sensitivity-muted-symbolic" : "audio-input-microphone-symbolic");
    }

    state->audio_updating_ui = TRUE;
    if (state->spk_scale)
        gtk_range_set_value(GTK_RANGE(state->spk_scale), spk_pct);
    if (state->mic_scale)
        gtk_range_set_value(GTK_RANGE(state->mic_scale), mic_pct);

    if (state->spk_pct_label)
    {
        char *txt = g_strdup_printf("%d%%", (int)(spk_pct + 0.5));
        gtk_label_set_text(GTK_LABEL(state->spk_pct_label), txt);
        g_free(txt);
    }
    if (state->mic_pct_label)
    {
        char *txt = g_strdup_printf("%d%%", (int)(mic_pct + 0.5));
        gtk_label_set_text(GTK_LABEL(state->mic_pct_label), txt);
        g_free(txt);
    }

    if (state->spk_mute_btn)
    {
        if (spk_muted)
            gtk_widget_add_css_class(state->spk_mute_btn, "muted");
        else
            gtk_widget_remove_css_class(state->spk_mute_btn, "muted");
    }
    if (state->mic_mute_btn)
    {
        if (mic_muted)
            gtk_widget_add_css_class(state->mic_mute_btn, "muted");
        else
            gtk_widget_remove_css_class(state->mic_mute_btn, "muted");
    }
    state->audio_updating_ui = FALSE;
}

static void on_spk_scale_changed(GtkRange *range, gpointer user_data)
{
    PanelState *state = (PanelState *)user_data;
    if (!state || state->audio_updating_ui)
        return;

    int pct = (int)(gtk_range_get_value(range) + 0.5);
    char *cmd = g_strdup_printf("wpctl set-volume @DEFAULT_AUDIO_SINK@ %d%%", pct);
    g_spawn_command_line_async(cmd, NULL);
    g_free(cmd);

    char *txt = g_strdup_printf("%d%%", pct);
    gtk_label_set_text(GTK_LABEL(state->spk_pct_label), txt);
    g_free(txt);
}

static void on_mic_scale_changed(GtkRange *range, gpointer user_data)
{
    PanelState *state = (PanelState *)user_data;
    if (!state || state->audio_updating_ui)
        return;

    int pct = (int)(gtk_range_get_value(range) + 0.5);
    char *cmd = g_strdup_printf("wpctl set-volume @DEFAULT_AUDIO_SOURCE@ %d%%", pct);
    g_spawn_command_line_async(cmd, NULL);
    g_free(cmd);

    char *txt = g_strdup_printf("%d%%", pct);
    gtk_label_set_text(GTK_LABEL(state->mic_pct_label), txt);
    g_free(txt);
}

static void on_spk_mute_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    PanelState *state = (PanelState *)user_data;
    char *out = run_cmd_sync("wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle");
    g_free(out);
    refresh_audio_state(state);
}

static void on_mic_mute_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    PanelState *state = (PanelState *)user_data;
    char *out = run_cmd_sync("wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle");
    g_free(out);
    refresh_audio_state(state);
}

static void on_audio_button_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    PanelState *state = (PanelState *)user_data;
    refresh_audio_state(state);
    toggle_status_popup(state, state->audio_window);
}

static GtkWidget *build_audio_popup(PanelState *state)
{
    GtkWidget *vbox = NULL;
    GtkWidget *win = create_status_overlay_window(
        state, "Blurred Panel - Audio", STATUS_POPUP_WIDTH, 210, &vbox);

    GtkWidget *title = gtk_label_new("Audio & Microphone");
    gtk_widget_add_css_class(title, "panel-popup-title");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(vbox), title);

    /* Output Row */
    GtkWidget *spk_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *spk_mute = gtk_button_new_from_icon_name("audio-volume-high-symbolic");
    gtk_widget_add_css_class(spk_mute, "panel-mute-btn");
    g_signal_connect(spk_mute, "clicked", G_CALLBACK(on_spk_mute_clicked), state);

    GtkWidget *spk_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0.0, 100.0, 1.0);
    gtk_widget_add_css_class(spk_scale, "panel-audio-scale");
    gtk_widget_set_hexpand(spk_scale, TRUE);
    g_signal_connect(spk_scale, "value-changed", G_CALLBACK(on_spk_scale_changed), state);

    GtkWidget *spk_pct = gtk_label_new("50%");
    gtk_widget_add_css_class(spk_pct, "panel-popup-pct");
    gtk_widget_set_size_request(spk_pct, 40, -1);

    gtk_box_append(GTK_BOX(spk_row), spk_mute);
    gtk_box_append(GTK_BOX(spk_row), spk_scale);
    gtk_box_append(GTK_BOX(spk_row), spk_pct);
    gtk_box_append(GTK_BOX(vbox), spk_row);

    /* Input Row */
    GtkWidget *mic_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *mic_mute = gtk_button_new_from_icon_name("audio-input-microphone-symbolic");
    gtk_widget_add_css_class(mic_mute, "panel-mute-btn");
    g_signal_connect(mic_mute, "clicked", G_CALLBACK(on_mic_mute_clicked), state);

    GtkWidget *mic_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0.0, 100.0, 1.0);
    gtk_widget_add_css_class(mic_scale, "panel-audio-scale");
    gtk_widget_set_hexpand(mic_scale, TRUE);
    g_signal_connect(mic_scale, "value-changed", G_CALLBACK(on_mic_scale_changed), state);

    GtkWidget *mic_pct = gtk_label_new("50%");
    gtk_widget_add_css_class(mic_pct, "panel-popup-pct");
    gtk_widget_set_size_request(mic_pct, 40, -1);

    gtk_box_append(GTK_BOX(mic_row), mic_mute);
    gtk_box_append(GTK_BOX(mic_row), mic_scale);
    gtk_box_append(GTK_BOX(mic_row), mic_pct);
    gtk_box_append(GTK_BOX(vbox), mic_row);

    state->spk_mute_btn = spk_mute;
    state->spk_scale = spk_scale;
    state->spk_pct_label = spk_pct;
    state->mic_mute_btn = mic_mute;
    state->mic_scale = mic_scale;
    state->mic_pct_label = mic_pct;

    return win;
}

GtkWidget *build_audio_control(PanelState *state)
{
    GtkWidget *audio_btn = gtk_button_new();
    gtk_widget_add_css_class(audio_btn, "panel-status-btn");
    gtk_widget_set_tooltip_text(audio_btn, "Audio & Microphone");

    GtkWidget *audio_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *spk_icon = gtk_image_new_from_icon_name("audio-volume-high-symbolic");
    GtkWidget *mic_icon = gtk_image_new_from_icon_name("audio-input-microphone-symbolic");
    gtk_box_append(GTK_BOX(audio_box), spk_icon);
    gtk_box_append(GTK_BOX(audio_box), mic_icon);
    gtk_button_set_child(GTK_BUTTON(audio_btn), audio_box);
    g_signal_connect(audio_btn, "clicked", G_CALLBACK(on_audio_button_clicked), state);

    state->audio_button = audio_btn;
    state->spk_icon = spk_icon;
    state->mic_icon = mic_icon;
    state->audio_window = build_audio_popup(state);
    return audio_btn;
}