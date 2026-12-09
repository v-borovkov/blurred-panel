#include "panel.h"
#include <string.h>
#include <stdlib.h>

typedef struct {
    int id;
    gboolean is_active;
    char *app_name;
    char *summary;
    char *body;
} NotifEntry;

static void notif_entry_free(NotifEntry *e)
{
    if (!e)
        return;
    g_free(e->app_name);
    g_free(e->summary);
    g_free(e->body);
    g_free(e);
}

static void parse_mako_output(const char *raw, gboolean is_active, GPtrArray *entries)
{
    if (!raw || !*raw || !entries)
        return;

    char **lines = g_strsplit(raw, "\n", -1);
    NotifEntry *cur = NULL;

    for (int i = 0; lines[i] != NULL; i++)
    {
        const char *line = lines[i];
        if (g_str_has_prefix(line, "Notification "))
        {
            if (cur)
                g_ptr_array_add(entries, cur);

            cur = g_new0(NotifEntry, 1);
            cur->is_active = is_active;

            const char *num_start = line + strlen("Notification ");
            char *colon = strchr(num_start, ':');
            cur->id = atoi(num_start);
            if (colon)
            {
                const char *sum = colon + 1;
                while (*sum == ' ')
                    sum++;
                cur->summary = g_strdup(sum);
            }
        }
        else if (cur && (line[0] == ' ' || line[0] == '\t'))
        {
            const char *trimmed = line;
            while (*trimmed == ' ' || *trimmed == '\t')
                trimmed++;

            if (g_str_has_prefix(trimmed, "App name:"))
            {
                const char *val = trimmed + strlen("App name:");
                while (*val == ' ')
                    val++;
                g_free(cur->app_name);
                cur->app_name = g_strdup(val);
            }
            else if (g_str_has_prefix(trimmed, "Body:"))
            {
                const char *val = trimmed + strlen("Body:");
                while (*val == ' ')
                    val++;
                g_free(cur->body);
                cur->body = g_strdup(val);
            }
            else if (cur->body && !g_str_has_prefix(trimmed, "Desktop entry:") &&
                     !g_str_has_prefix(trimmed, "Category:") &&
                     !g_str_has_prefix(trimmed, "Urgency:") &&
                     !g_str_has_prefix(trimmed, "Actions:"))
            {
                char *joined = g_strdup_printf("%s\n%s", cur->body, trimmed);
                g_free(cur->body);
                cur->body = joined;
            }
        }
    }

    if (cur)
        g_ptr_array_add(entries, cur);

    g_strfreev(lines);
}

static void on_notif_card_clicked(GtkGestureClick *gesture, int n_press, double x, double y, gpointer user_data)
{
    (void)n_press;
    (void)x;
    (void)y;
    PanelState *state = (PanelState *)user_data;
    const char *log_path = (const char *)g_object_get_data(G_OBJECT(gesture), "log-path");

    if (state && state->notif_window)
        gtk_widget_set_visible(state->notif_window, FALSE);

    if (log_path && g_file_test(log_path, G_FILE_TEST_IS_REGULAR))
    {
        char *q = g_shell_quote(log_path);
        char *cmd = g_strdup_printf(
            "sh -c 'if command -v blurred_editor >/dev/null 2>&1; then blurred_editor %s; else foot -e less %s; fi &'",
            q, q);
        g_spawn_command_line_async(cmd, NULL);
        g_free(cmd);
        g_free(q);
    }
    else
    {
        g_spawn_command_line_async(
            "sh -c 'LATEST=$(ls -t /tmp/blurred-crash-*.log 2>/dev/null | head -n 1); "
            "[ -n \"$LATEST\" ] && { if command -v blurred_editor >/dev/null 2>&1; then blurred_editor \"$LATEST\"; else foot -e less \"$LATEST\"; fi; } &'",
            NULL);
    }
}

static void on_notif_dismiss_clicked(GtkButton *btn, gpointer user_data)
{
    PanelState *state = (PanelState *)user_data;
    int id = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "notif-id"));
    gboolean is_active = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "notif-active"));
    if (id > 0)
    {
        if (is_active)
        {
            char *cmd = g_strdup_printf("makoctl dismiss -n %d", id);
            g_free(run_cmd_sync(cmd));
            g_free(cmd);
        }
        if (id > state->notif_cleared_max_id)
            state->notif_cleared_max_id = id;
    }
    refresh_notifications_state(state);
}

static void on_notif_clear_all_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    PanelState *state = (PanelState *)user_data;
    GPtrArray *all = g_ptr_array_new_with_free_func((GDestroyNotify)notif_entry_free);
    char *raw_a = run_cmd_sync("makoctl list 2>/dev/null");
    parse_mako_output(raw_a, TRUE, all);
    g_free(raw_a);
    char *raw_h = run_cmd_sync("makoctl history 2>/dev/null");
    parse_mako_output(raw_h, FALSE, all);
    g_free(raw_h);
    for (guint i = 0; i < all->len; i++)
    {
        const NotifEntry *e = g_ptr_array_index(all, i);
        if (e->id > state->notif_cleared_max_id)
            state->notif_cleared_max_id = e->id;
    }
    g_ptr_array_free(all, TRUE);

    g_free(run_cmd_sync("makoctl dismiss -a 2>/dev/null"));
    g_spawn_command_line_async("sh -c 'systemctl --user restart mako 2>/dev/null || (pkill -x mako && mako &)'", NULL);
    refresh_notifications_state(state);
}

static void on_notif_btn_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    PanelState *state = (PanelState *)user_data;
    refresh_notifications_state(state);
    toggle_status_popup(state, state->notif_window);
}

void refresh_notifications_state(PanelState *state)
{
    if (!state || !state->notif_list_box)
        return;

    GtkWidget *child = gtk_widget_get_first_child(state->notif_list_box);
    while (child)
    {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_box_remove(GTK_BOX(state->notif_list_box), child);
        child = next;
    }

    GPtrArray *entries = g_ptr_array_new_with_free_func((GDestroyNotify)notif_entry_free);

    char *raw_active = run_cmd_sync("makoctl list 2>/dev/null");
    parse_mako_output(raw_active, TRUE, entries);
    g_free(raw_active);

    char *raw_hist = run_cmd_sync("makoctl history 2>/dev/null");
    parse_mako_output(raw_hist, FALSE, entries);
    g_free(raw_hist);

    int count = 0;

    for (guint i = 0; i < entries->len; i++)
    {
        const NotifEntry *e = g_ptr_array_index(entries, i);
        if (e->id > 0 && e->id <= state->notif_cleared_max_id)
            continue;
        count++;

        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        gtk_widget_add_css_class(row, "panel-notif-card");

        GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_widget_set_hexpand(vbox, TRUE);
        gtk_widget_set_valign(vbox, GTK_ALIGN_CENTER);

        char *hdr = g_strdup_printf("%s%s%s",
                                    (e->app_name && *e->app_name) ? e->app_name : "Notification",
                                    (e->summary && *e->summary) ? " — " : "",
                                    (e->summary && *e->summary) ? e->summary : "");
        GtkWidget *title_lbl = gtk_label_new(hdr);
        gtk_widget_set_halign(title_lbl, GTK_ALIGN_START);
        gtk_label_set_ellipsize(GTK_LABEL(title_lbl), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(title_lbl), 34);
        gtk_widget_add_css_class(title_lbl, "panel-popup-title");
        gtk_box_append(GTK_BOX(vbox), title_lbl);
        g_free(hdr);

        if (e->body && *e->body)
        {
            GtkWidget *body_lbl = gtk_label_new(e->body);
            gtk_widget_set_halign(body_lbl, GTK_ALIGN_START);
            gtk_label_set_wrap(GTK_LABEL(body_lbl), TRUE);
            gtk_label_set_wrap_mode(GTK_LABEL(body_lbl), PANGO_WRAP_WORD_CHAR);
            gtk_label_set_max_width_chars(GTK_LABEL(body_lbl), 36);
            gtk_widget_add_css_class(body_lbl, "panel-popup-muted");
            gtk_box_append(GTK_BOX(vbox), body_lbl);

            const char *log_ptr = strstr(e->body, "/tmp/");
            if (log_ptr)
            {
                size_t len = 0;
                while (log_ptr[len] && log_ptr[len] != '\n' && log_ptr[len] != ' ' && log_ptr[len] != '\t')
                    len++;
                if (len > 5)
                {
                    char *log_path = g_strndup(log_ptr, len);
                    GtkGesture *click = gtk_gesture_click_new();
                    g_object_set_data_full(G_OBJECT(click), "log-path", log_path, g_free);
                    g_signal_connect(click, "pressed", G_CALLBACK(on_notif_card_clicked), state);
                    gtk_widget_add_controller(vbox, GTK_EVENT_CONTROLLER(click));
                    gtk_widget_set_cursor_from_name(vbox, "pointer");
                }
            }
        }

        gtk_box_append(GTK_BOX(row), vbox);
        {
            char *found_path = NULL;
            if (e->body)
            {
                const char *lp = strstr(e->body, "/tmp/");
                if (lp)
                {
                    size_t len = 0;
                    while (lp[len] && lp[len] != '\n' && lp[len] != ' ' && lp[len] != '\t')
                        len++;
                    if (len > 5)
                        found_path = g_strndup(lp, len);
                }
            }
            if (found_path || (e->app_name && strstr(e->app_name, "Watchdog")) ||
                (e->summary && strstr(e->summary, "closed unexpectedly")))
            {
                GtkGesture *row_click = gtk_gesture_click_new();
                if (found_path)
                    g_object_set_data_full(G_OBJECT(row_click), "log-path", found_path, g_free);
                g_signal_connect(row_click, "pressed", G_CALLBACK(on_notif_card_clicked), state);
                gtk_widget_add_controller(row, GTK_EVENT_CONTROLLER(row_click));
                gtk_widget_set_cursor_from_name(row, "pointer");
            }
        }

        if (e->id > 0 && e->is_active)
        {
            GtkWidget *xbtn = gtk_button_new_from_icon_name("window-close-symbolic");
            gtk_widget_add_css_class(xbtn, "panel-notif-close-btn");
            gtk_widget_set_halign(xbtn, GTK_ALIGN_END);
            gtk_widget_set_valign(xbtn, GTK_ALIGN_CENTER);
            g_object_set_data(G_OBJECT(xbtn), "notif-id", GINT_TO_POINTER(e->id));
            g_object_set_data(G_OBJECT(xbtn), "notif-active", GINT_TO_POINTER(e->is_active));
            g_signal_connect(xbtn, "clicked", G_CALLBACK(on_notif_dismiss_clicked), state);
            gtk_box_append(GTK_BOX(row), xbtn);
        }

        gtk_box_append(GTK_BOX(state->notif_list_box), row);
    }

    g_ptr_array_free(entries, TRUE);

    if (count == 0)
    {
        GtkWidget *empty = gtk_label_new("No notifications in Mako history");
        gtk_widget_add_css_class(empty, "panel-popup-muted");
        gtk_widget_set_margin_top(empty, 24);
        gtk_box_append(GTK_BOX(state->notif_list_box), empty);
    }

    if (state->notif_badge_label)
    {
        if (count > 0)
        {
            char *btxt = g_strdup_printf("%d", count);
            gtk_label_set_text(GTK_LABEL(state->notif_badge_label), btxt);
            gtk_widget_set_visible(state->notif_badge_label, TRUE);
            g_free(btxt);
        }
        else
        {
            gtk_widget_set_visible(state->notif_badge_label, FALSE);
        }
    }
}

GtkWidget *build_notifications_control(PanelState *state)
{
    GtkWidget *btn = gtk_button_new();
    gtk_widget_add_css_class(btn, "panel-status-btn");
    gtk_widget_set_tooltip_text(btn, "Notification History (Mako)");

    GtkWidget *hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget *icon = gtk_image_new_from_icon_name("preferences-system-notifications-symbolic");
    gtk_image_set_pixel_size(GTK_IMAGE(icon), 16);
    state->notif_icon = icon;

    GtkWidget *badge = gtk_label_new("");
    gtk_widget_add_css_class(badge, "panel-kbd-label");
    gtk_widget_set_visible(badge, FALSE);
    state->notif_badge_label = badge;

    gtk_box_append(GTK_BOX(hbox), icon);
    gtk_box_append(GTK_BOX(hbox), badge);
    gtk_button_set_child(GTK_BUTTON(btn), hbox);

    state->notif_button = btn;
    g_signal_connect(btn, "clicked", G_CALLBACK(on_notif_btn_clicked), state);

    GtkWidget *vbox = NULL;
    state->notif_window = create_status_overlay_window(
        state, "Notifications", STATUS_POPUP_WIDTH + 30, 360, &vbox);

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *title = gtk_label_new("Notifications");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_widget_set_hexpand(title, TRUE);
    gtk_widget_add_css_class(title, "panel-popup-title");

    GtkWidget *clear_btn = gtk_button_new_with_label("Clear All");
    gtk_widget_add_css_class(clear_btn, "panel-mute-btn");
    g_signal_connect(clear_btn, "clicked", G_CALLBACK(on_notif_clear_all_clicked), state);

    gtk_box_append(GTK_BOX(hdr), title);
    gtk_box_append(GTK_BOX(hdr), clear_btn);
    gtk_box_append(GTK_BOX(vbox), hdr);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);

    GtkWidget *list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
    gtk_box_append(GTK_BOX(vbox), scroll);
    state->notif_list_box = list;

    return btn;
}
