#include "panel.h"

static void apply_keyboard_layout(PanelState *state, int idx)
{
    if (!state || state->kbd_count <= 0)
        return;

    state->kbd_index = ((idx % state->kbd_count) + state->kbd_count) % state->kbd_count;
    const char *code = state->kbd_layouts[state->kbd_index];

    char *upper = g_ascii_strup(code, -1);
    gtk_label_set_text(GTK_LABEL(state->kbd_label), upper);
    g_free(upper);

    char *wf_cfg = g_build_filename(g_get_user_config_dir(), "wayfire.ini", NULL);
    GKeyFile *kf = g_key_file_new();
    if (g_key_file_load_from_file(kf, wf_cfg, G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS, NULL))
    {
        GString *ordered = g_string_new(code);
        for (int i = 0; i < state->kbd_count; i++)
        {
            if (i != state->kbd_index)
            {
                g_string_append_c(ordered, ',');
                g_string_append(ordered, state->kbd_layouts[i]);
            }
        }
        g_key_file_set_string(kf, "input", "xkb_layout", ordered->str);
        g_key_file_save_to_file(kf, wf_cfg, NULL);
        g_string_free(ordered, TRUE);
    }
    g_key_file_free(kf);
    g_free(wf_cfg);
}

static void on_kbd_row_clicked(GtkButton *btn, gpointer user_data)
{
    PanelState *state = (PanelState *)user_data;
    int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "kbd-idx"));
    apply_keyboard_layout(state, idx);
    gtk_widget_set_visible(state->kbd_window, FALSE);
}

static void on_kbd_left_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    PanelState *state = (PanelState *)user_data;
    apply_keyboard_layout(state, state->kbd_index + 1);
}

static void on_kbd_right_clicked(GtkGestureClick *gesture, int n_press, double x, double y, gpointer user_data)
{
    (void)gesture;
    (void)n_press;
    (void)x;
    (void)y;
    PanelState *state = (PanelState *)user_data;
    toggle_status_popup(state, state->kbd_window);
}

static void load_keyboard_layouts(PanelState *state)
{
    char *wf_cfg = g_build_filename(g_get_user_config_dir(), "wayfire.ini", NULL);
    GKeyFile *kf = g_key_file_new();
    char *raw = NULL;

    if (g_key_file_load_from_file(kf, wf_cfg, G_KEY_FILE_NONE, NULL))
        raw = g_key_file_get_string(kf, "input", "xkb_layout", NULL);

    g_key_file_free(kf);
    g_free(wf_cfg);

    if (!raw || !*raw)
    {
        g_free(raw);
        raw = g_strdup("us,de");
    }

    char **parts = g_strsplit(raw, ",", MAX_KBD_LAYOUTS);
    state->kbd_count = 0;
    for (int i = 0; parts && parts[i] && state->kbd_count < MAX_KBD_LAYOUTS; i++)
    {
        g_strstrip(parts[i]);
        if (*parts[i])
            state->kbd_layouts[state->kbd_count++] = g_strdup(parts[i]);
    }
    g_strfreev(parts);
    g_free(raw);

    if (state->kbd_count == 0)
    {
        state->kbd_layouts[0] = g_strdup("us");
        state->kbd_count = 1;
    }
}

static GtkWidget *build_keyboard_popup(PanelState *state)
{
    GtkWidget *vbox = NULL;
    int h = 84 + state->kbd_count * 44;
    GtkWidget *win = create_status_overlay_window(
        state, "Blurred Panel - Keyboard", 240, h, &vbox);

    GtkWidget *title = gtk_label_new("Keyboard Layout");
    gtk_widget_add_css_class(title, "panel-popup-title");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(vbox), title);

    GtkWidget *list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    for (int i = 0; i < state->kbd_count; i++)
    {
        char *upper = g_ascii_strup(state->kbd_layouts[i], -1);
        char *label = g_strdup_printf("Layout: %s", upper);
        GtkWidget *btn = gtk_button_new_with_label(label);
        gtk_widget_add_css_class(btn, "panel-popup-row-btn");
        g_object_set_data(G_OBJECT(btn), "kbd-idx", GINT_TO_POINTER(i));
        g_signal_connect(btn, "clicked", G_CALLBACK(on_kbd_row_clicked), state);
        gtk_box_append(GTK_BOX(list), btn);
        g_free(label);
        g_free(upper);
    }

    gtk_box_append(GTK_BOX(vbox), list);
    state->kbd_list_box = list;
    return win;
}

GtkWidget *build_keyboard_control(PanelState *state)
{
    load_keyboard_layouts(state);
    state->kbd_window = build_keyboard_popup(state);

    GtkWidget *kbd_btn = gtk_button_new();
    gtk_widget_add_css_class(kbd_btn, "panel-status-btn");
    gtk_widget_add_css_class(kbd_btn, "panel-kbd-btn");
    gtk_widget_set_tooltip_text(kbd_btn, "Keyboard Layout (Left-click: cycle, Right-click: menu)");

    char *init_upper = g_ascii_strup(state->kbd_layouts[0], -1);
    GtkWidget *kbd_lbl = gtk_label_new(init_upper);
    g_free(init_upper);
    gtk_widget_add_css_class(kbd_lbl, "panel-kbd-label");
    gtk_button_set_child(GTK_BUTTON(kbd_btn), kbd_lbl);
    g_signal_connect(kbd_btn, "clicked", G_CALLBACK(on_kbd_left_clicked), state);

    GtkGesture *kbd_rclick = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(kbd_rclick), GDK_BUTTON_SECONDARY);
    g_signal_connect(kbd_rclick, "pressed", G_CALLBACK(on_kbd_right_clicked), state);
    gtk_widget_add_controller(kbd_btn, GTK_EVENT_CONTROLLER(kbd_rclick));

    state->kbd_button = kbd_btn;
    state->kbd_label = kbd_lbl;
    return kbd_btn;
}

void cleanup_keyboard_control(PanelState *state)
{
    if (!state)
        return;

    for (int i = 0; i < state->kbd_count; i++)
    {
        g_free(state->kbd_layouts[i]);
        state->kbd_layouts[i] = NULL;
    }
    state->kbd_count = 0;
}