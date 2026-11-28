#include "panel.h"
#include <string.h>
#include <stdlib.h>

static char *json_extract_string_after(const char *start, const char *end, const char *key)
{
    if (!start || !end || start >= end || !key)
        return NULL;

    char *pat = g_strdup_printf("\"%s\"", key);
    const char *p = g_strstr_len(start, end - start, pat);
    size_t plen = strlen(pat);
    g_free(pat);
    if (!p)
        return NULL;

    const char *colon = memchr(p + plen, ':', end - (p + plen));
    if (!colon)
        return NULL;

    const char *q1 = memchr(colon + 1, '"', end - (colon + 1));
    if (!q1)
        return NULL;
    q1++;

    GString *out = g_string_new(NULL);
    for (const char *c = q1; c < end; c++)
    {
        if (*c == '\\' && (c + 1) < end)
        {
            c++;
            switch (*c)
            {
            case 'n':
            case 'r':
            case 't':
                g_string_append_c(out, ' ');
                break;
            case '"':
            case '\\':
            case '/':
                g_string_append_c(out, *c);
                break;
            default:
                g_string_append_c(out, *c);
                break;
            }
        }
        else if (*c == '"')
        {
            return g_string_free(out, FALSE);
        }
        else
        {
            g_string_append_c(out, *c);
        }
    }
    g_string_free(out, TRUE);
    return NULL;
}

static int json_extract_int_after(const char *start, const char *end, const char *key, int fallback)
{
    if (!start || !end || start >= end || !key)
        return fallback;

    char *pat = g_strdup_printf("\"%s\"", key);
    const char *p = g_strstr_len(start, end - start, pat);
    size_t plen = strlen(pat);
    g_free(pat);
    if (!p)
        return fallback;

    const char *colon = memchr(p + plen, ':', end - (p + plen));
    if (!colon)
        return fallback;

    return atoi(colon + 1);
}

static void on_notif_dismiss_clicked(GtkButton *btn, gpointer user_data)
{
    PanelState *state = (PanelState *)user_data;
    int id = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "notif-id"));
    if (id > 0)
    {
        char *cmd = g_strdup_printf("makoctl dismiss -n %d", id);
        g_free(run_cmd_sync(cmd));
        g_free(cmd);
    }
    refresh_notifications_state(state);
}

static void on_notif_clear_all_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    PanelState *state = (PanelState *)user_data;
    g_free(run_cmd_sync("makoctl dismiss -a"));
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

    char *raw = run_cmd_sync("makoctl history 2>/dev/null");
    int count = 0;

    if (raw && *raw != '\0')
    {
        const char *scan = raw;
        const char *end_all = raw + strlen(raw);
        while (scan < end_all)
        {
            const char *app_key = strstr(scan, "\"app-name\"");
            if (!app_key)
                break;

            /* Walk backwards slightly to capture "id" in the same notification object */
            const char *obj_start = app_key;
            for (int back = 0; back < 260 && obj_start > raw; back++, obj_start--)
            {
                if (*obj_start == '{')
                    break;
            }
            const char *next_app = strstr(app_key + 10, "\"app-name\"");
            const char *obj_end = next_app ? next_app : end_all;

            int nid = json_extract_int_after(obj_start, obj_end, "id", 0);
            char *app_name = json_extract_string_after(obj_start, obj_end, "app-name");
            char *summary = json_extract_string_after(obj_start, obj_end, "summary");
            char *body = json_extract_string_after(obj_start, obj_end, "body");

            if (summary || body || app_name)
            {
                count++;
                GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
                gtk_widget_add_css_class(row, "panel-popup-card");

                GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
                gtk_widget_set_hexpand(vbox, TRUE);

                char *hdr = g_strdup_printf("%s%s%s",
                                            (app_name && *app_name) ? app_name : "Notification",
                                            (summary && *summary) ? " — " : "",
                                            (summary && *summary) ? summary : "");
                GtkWidget *title_lbl = gtk_label_new(hdr);
                gtk_widget_set_halign(title_lbl, GTK_ALIGN_START);
                gtk_label_set_ellipsize(GTK_LABEL(title_lbl), PANGO_ELLIPSIZE_END);
                gtk_label_set_max_width_chars(GTK_LABEL(title_lbl), 34);
                gtk_widget_add_css_class(title_lbl, "panel-popup-title");
                gtk_box_append(GTK_BOX(vbox), title_lbl);
                g_free(hdr);

                if (body && *body)
                {
                    GtkWidget *body_lbl = gtk_label_new(body);
                    gtk_widget_set_halign(body_lbl, GTK_ALIGN_START);
                    gtk_label_set_ellipsize(GTK_LABEL(body_lbl), PANGO_ELLIPSIZE_END);
                    gtk_label_set_max_width_chars(GTK_LABEL(body_lbl), 38);
                    gtk_widget_add_css_class(body_lbl, "panel-popup-muted");
                    gtk_box_append(GTK_BOX(vbox), body_lbl);
                }

                gtk_box_append(GTK_BOX(row), vbox);

                if (nid > 0)
                {
                    GtkWidget *xbtn = gtk_button_new_from_icon_name("window-close-symbolic");
                    gtk_widget_add_css_class(xbtn, "panel-mute-btn");
                    gtk_widget_set_valign(xbtn, GTK_ALIGN_CENTER);
                    g_object_set_data(G_OBJECT(xbtn), "notif-id", GINT_TO_POINTER(nid));
                    g_signal_connect(xbtn, "clicked", G_CALLBACK(on_notif_dismiss_clicked), state);
                    gtk_box_append(GTK_BOX(row), xbtn);
                }

                gtk_box_append(GTK_BOX(state->notif_list_box), row);
            }

            g_free(app_name);
            g_free(summary);
            g_free(body);
            scan = app_key + 10;
        }
    }
    g_free(raw);

    if (count == 0)
    {
        GtkWidget *empty = gtk_label_new("No past notifications in Mako history");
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
