#include "panel.h"

static void rebuild_clipboard_list_ui(PanelState *state);

static void on_clip_item_clicked(GtkButton *btn, gpointer user_data)
{
    PanelState *state = (PanelState *)user_data;
    const char *text = (const char *)g_object_get_data(G_OBJECT(btn), "clip-text");
    if (!state || !text)
        return;

    state->ignore_next_clip = TRUE;
    GdkDisplay *display = gdk_display_get_default();
    if (display)
    {
        GdkClipboard *cb = gdk_display_get_clipboard(display);
        if (cb)
            gdk_clipboard_set_text(cb, text);
    }

    char *quoted = g_shell_quote(text);
    char *cmd = g_strdup_printf("sh -c 'command -v wl-copy >/dev/null && wl-copy -- %s'", quoted);
    g_spawn_command_line_async(cmd, NULL);
    g_free(cmd);
    g_free(quoted);

    gtk_widget_set_visible(state->clip_window, FALSE);
}

static void on_clip_clear_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    PanelState *state = (PanelState *)user_data;
    if (!state)
        return;

    g_list_free_full(state->clip_history, g_free);
    state->clip_history = NULL;
    rebuild_clipboard_list_ui(state);
}

void push_clipboard_entry(PanelState *state, const char *text)
{
    if (!state || !text || !*text)
        return;

    for (GList *l = state->clip_history; l != NULL; l = l->next)
    {
        if (g_strcmp0((const char *)l->data, text) == 0)
        {
            g_free(l->data);
            state->clip_history = g_list_delete_link(state->clip_history, l);
            break;
        }
    }

    state->clip_history = g_list_prepend(state->clip_history, g_strdup(text));

    while (g_list_length(state->clip_history) > MAX_CLIP_HISTORY)
    {
        GList *last = g_list_last(state->clip_history);
        g_free(last->data);
        state->clip_history = g_list_delete_link(state->clip_history, last);
    }

    rebuild_clipboard_list_ui(state);
}

static void rebuild_clipboard_list_ui(PanelState *state)
{
    if (!state || !state->clip_list_box)
        return;

    GtkWidget *child = gtk_widget_get_first_child(state->clip_list_box);
    while (child)
    {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_box_remove(GTK_BOX(state->clip_list_box), child);
        child = next;
    }

    if (!state->clip_history)
    {
        GtkWidget *empty = gtk_label_new("Clipboard history is empty");
        gtk_widget_add_css_class(empty, "panel-popup-muted");
        gtk_widget_set_margin_top(empty, 24);
        gtk_box_append(GTK_BOX(state->clip_list_box), empty);
        return;
    }

    for (GList *l = state->clip_history; l != NULL; l = l->next)
    {
        const char *full_text = (const char *)l->data;
        char *single_line = g_strdelimit(g_strdup(full_text), "\n\r\t", ' ');
        g_strstrip(single_line);

        GtkWidget *btn = gtk_button_new();
        gtk_widget_add_css_class(btn, "panel-popup-row-btn");

        GtkWidget *lbl = gtk_label_new(single_line);
        gtk_label_set_ellipsize(GTK_LABEL(lbl), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(lbl), 34);
        gtk_widget_set_halign(lbl, GTK_ALIGN_START);
        gtk_button_set_child(GTK_BUTTON(btn), lbl);

        g_object_set_data_full(G_OBJECT(btn), "clip-text", g_strdup(full_text), g_free);
        g_signal_connect(btn, "clicked", G_CALLBACK(on_clip_item_clicked), state);

        gtk_box_append(GTK_BOX(state->clip_list_box), btn);
        g_free(single_line);
    }
}

static void on_clipboard_read_done(GObject *source_object, GAsyncResult *res, gpointer user_data)
{
    PanelState *state = (PanelState *)user_data;
    GdkClipboard *cb = GDK_CLIPBOARD(source_object);
    char *text = gdk_clipboard_read_text_finish(cb, res, NULL);
    if (text)
    {
        if (state->ignore_next_clip)
            state->ignore_next_clip = FALSE;
        else
            push_clipboard_entry(state, text);
        g_free(text);
    }
}

static void on_gdk_clipboard_changed(GdkClipboard *cb, gpointer user_data)
{
    PanelState *state = (PanelState *)user_data;
    gdk_clipboard_read_text_async(cb, NULL, on_clipboard_read_done, state);
}

static void on_clip_button_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    PanelState *state = (PanelState *)user_data;

    char *wl_out = run_cmd_sync("sh -c 'command -v wl-paste >/dev/null && wl-paste --no-newline 2>/dev/null'");
    if (wl_out && *wl_out)
        push_clipboard_entry(state, wl_out);
    g_free(wl_out);

    toggle_status_popup(state, state->clip_window);
}

static GtkWidget *build_clipboard_popup(PanelState *state)
{
    GtkWidget *vbox = NULL;
    GtkWidget *win = create_status_overlay_window(
        state, "Blurred Panel - Clipboard", STATUS_POPUP_WIDTH, 360, &vbox);

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *title = gtk_label_new("Clipboard");
    gtk_widget_add_css_class(title, "panel-popup-title");
    gtk_widget_set_hexpand(title, TRUE);
    gtk_widget_set_halign(title, GTK_ALIGN_START);

    GtkWidget *clear_btn = gtk_button_new_with_label("Clear");
    gtk_widget_add_css_class(clear_btn, "panel-today-btn");
    g_signal_connect(clear_btn, "clicked", G_CALLBACK(on_clip_clear_clicked), state);

    gtk_box_append(GTK_BOX(hdr), title);
    gtk_box_append(GTK_BOX(hdr), clear_btn);
    gtk_box_append(GTK_BOX(vbox), hdr);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);

    GtkWidget *list_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list_box);
    gtk_box_append(GTK_BOX(vbox), scroll);

    state->clip_list_box = list_box;
    rebuild_clipboard_list_ui(state);

    GdkDisplay *display = gdk_display_get_default();
    if (display)
    {
        GdkClipboard *cb = gdk_display_get_clipboard(display);
        if (cb)
        {
            g_signal_connect(cb, "changed", G_CALLBACK(on_gdk_clipboard_changed), state);
            gdk_clipboard_read_text_async(cb, NULL, on_clipboard_read_done, state);
        }
    }

    return win;
}

GtkWidget *build_clipboard_control(PanelState *state)
{
    GtkWidget *clip_btn = gtk_button_new_from_icon_name("edit-paste-symbolic");
    gtk_widget_add_css_class(clip_btn, "panel-status-btn");
    gtk_widget_set_tooltip_text(clip_btn, "Clipboard History");
    g_signal_connect(clip_btn, "clicked", G_CALLBACK(on_clip_button_clicked), state);

    state->clip_button = clip_btn;
    state->clip_window = build_clipboard_popup(state);
    return clip_btn;
}

void cleanup_clipboard_control(PanelState *state)
{
    if (!state)
        return;

    g_list_free_full(state->clip_history, g_free);
    state->clip_history = NULL;
}