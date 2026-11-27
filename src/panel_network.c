#include "panel.h"
#include <string.h>

static void on_wifi_ssid_clicked(GtkButton *btn, gpointer user_data)
{
    PanelState *state = (PanelState *)user_data;
    const char *ssid = (const char *)g_object_get_data(G_OBJECT(btn), "wifi-ssid");
    if (!state || !ssid)
        return;

    char *quoted = g_shell_quote(ssid);
    char *cmd = g_strdup_printf("nmcli device wifi connect %s", quoted);
    g_spawn_command_line_async(cmd, NULL);
    g_free(cmd);
    g_free(quoted);

    gtk_widget_set_visible(state->net_window, FALSE);
}

static void on_net_rescan_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    refresh_network_state((PanelState *)user_data, TRUE);
}

void refresh_network_state(PanelState *state, gboolean scan_wifi)
{
    if (!state)
        return;

    char *nmcli_path = g_find_program_in_path("nmcli");
    if (!nmcli_path)
    {
        if (state->net_status_label)
            gtk_label_set_text(GTK_LABEL(state->net_status_label), "NetworkManager (nmcli) not found");
        return;
    }
    g_free(nmcli_path);

    char *dev_out = run_cmd_sync("nmcli -t -f TYPE,STATE,CONNECTION device");
    gboolean wired = FALSE;
    gboolean wifi = FALSE;
    char *active_conn = NULL;

    if (dev_out)
    {
        char **lines = g_strsplit(dev_out, "\n", -1);
        for (int i = 0; lines && *(lines + i); i++)
        {
            const char *line = *(lines + i);
            if (strstr(line, ":connected:"))
            {
                char **cols = g_strsplit(line, ":", 3);
                if (cols && *(cols + 0) && *(cols + 1) && *(cols + 2))
                {
                    const char *dev_type = *(cols + 0);
                    const char *conn_name = *(cols + 2);
                    if (g_strcmp0(dev_type, "ethernet") == 0)
                    {
                        wired = TRUE;
                        g_free(active_conn);
                        active_conn = g_strdup(conn_name);
                    }
                    else if (g_strcmp0(dev_type, "wifi") == 0 && !wired)
                    {
                        wifi = TRUE;
                        g_free(active_conn);
                        active_conn = g_strdup(conn_name);
                    }
                }
                g_strfreev(cols);
            }
        }
        g_strfreev(lines);
        g_free(dev_out);
    }

    if (state->net_icon)
    {
        const char *icon = "network-offline-symbolic";
        if (wired)
            icon = "network-wired-symbolic";
        else if (wifi)
            icon = "network-wireless-signal-excellent-symbolic";
        gtk_image_set_from_icon_name(GTK_IMAGE(state->net_icon), icon);
    }

    if (state->net_status_label)
    {
        char *status = NULL;
        if (wired)
            status = g_strdup_printf("Connected (Wired): %s", active_conn ? active_conn : "Ethernet");
        else if (wifi)
            status = g_strdup_printf("Connected (Wi-Fi): %s", active_conn ? active_conn : "Wireless");
        else
            status = g_strdup("Disconnected");

        gtk_label_set_text(GTK_LABEL(state->net_status_label), status);
        g_free(status);
    }
    g_free(active_conn);

    if (!scan_wifi || !state->net_wifi_list)
        return;

    GtkWidget *child = gtk_widget_get_first_child(state->net_wifi_list);
    while (child)
    {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_box_remove(GTK_BOX(state->net_wifi_list), child);
        child = next;
    }

    char *wifi_out = run_cmd_sync("nmcli -t -f IN-USE,SSID,SIGNAL device wifi list");
    if (!wifi_out || !*wifi_out)
    {
        g_free(wifi_out);
        GtkWidget *none = gtk_label_new("No Wi-Fi networks found");
        gtk_widget_add_css_class(none, "panel-popup-muted");
        gtk_box_append(GTK_BOX(state->net_wifi_list), none);
        return;
    }

    char **lines = g_strsplit(wifi_out, "\n", 12);
    int added = 0;
    for (int i = 0; lines && *(lines + i) && added < 8; i++)
    {
        const char *line = *(lines + i);
        if (!*line)
            continue;
        char **cols = g_strsplit(line, ":", 3);
        if (cols && *(cols + 0) && *(cols + 1) && **(cols + 1) && *(cols + 2))
        {
            const char *in_use_str = *(cols + 0);
            const char *ssid_str = *(cols + 1);
            const char *sig_str = *(cols + 2);

            gboolean in_use = (g_strcmp0(in_use_str, "*") == 0);
            GtkWidget *btn = gtk_button_new();
            gtk_widget_add_css_class(btn, "panel-popup-row-btn");
            if (in_use)
                gtk_widget_add_css_class(btn, "active");

            GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
            GtkWidget *ssid_lbl = gtk_label_new(ssid_str);
            gtk_widget_set_hexpand(ssid_lbl, TRUE);
            gtk_widget_set_halign(ssid_lbl, GTK_ALIGN_START);
            gtk_label_set_ellipsize(GTK_LABEL(ssid_lbl), PANGO_ELLIPSIZE_END);

            char *sig = g_strdup_printf("%s%%", sig_str);
            GtkWidget *sig_lbl = gtk_label_new(sig);
            gtk_widget_add_css_class(sig_lbl, "panel-popup-pct");
            g_free(sig);

            gtk_box_append(GTK_BOX(row), ssid_lbl);
            gtk_box_append(GTK_BOX(row), sig_lbl);
            gtk_button_set_child(GTK_BUTTON(btn), row);

            g_object_set_data_full(G_OBJECT(btn), "wifi-ssid", g_strdup(ssid_str), g_free);
            g_signal_connect(btn, "clicked", G_CALLBACK(on_wifi_ssid_clicked), state);
            gtk_box_append(GTK_BOX(state->net_wifi_list), btn);
            added++;
        }
        g_strfreev(cols);
    }
    g_strfreev(lines);
    g_free(wifi_out);
}

static void on_net_button_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    PanelState *state = (PanelState *)user_data;
    refresh_network_state(state, TRUE);
    toggle_status_popup(state, state->net_window);
}

static GtkWidget *build_network_popup(PanelState *state)
{
    GtkWidget *vbox = NULL;
    GtkWidget *win = create_status_overlay_window(
        state, "Blurred Panel - Network", STATUS_POPUP_WIDTH, 380, &vbox);

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *title = gtk_label_new("Network");
    gtk_widget_add_css_class(title, "panel-popup-title");
    gtk_widget_set_hexpand(title, TRUE);
    gtk_widget_set_halign(title, GTK_ALIGN_START);

    GtkWidget *scan_btn = gtk_button_new_with_label("Rescan");
    gtk_widget_add_css_class(scan_btn, "panel-today-btn");
    g_signal_connect(scan_btn, "clicked", G_CALLBACK(on_net_rescan_clicked), state);

    gtk_box_append(GTK_BOX(hdr), title);
    gtk_box_append(GTK_BOX(hdr), scan_btn);
    gtk_box_append(GTK_BOX(vbox), hdr);

    GtkWidget *status_lbl = gtk_label_new("Checking connection...");
    gtk_widget_add_css_class(status_lbl, "panel-popup-subtitle");
    gtk_widget_set_halign(status_lbl, GTK_ALIGN_START);
    gtk_label_set_ellipsize(GTK_LABEL(status_lbl), PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(vbox), status_lbl);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);

    GtkWidget *wifi_list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), wifi_list);
    gtk_box_append(GTK_BOX(vbox), scroll);

    state->net_status_label = status_lbl;
    state->net_wifi_list = wifi_list;
    return win;
}

GtkWidget *build_network_control(PanelState *state)
{
    GtkWidget *net_btn = gtk_button_new();
    gtk_widget_add_css_class(net_btn, "panel-status-btn");
    gtk_widget_set_tooltip_text(net_btn, "Network");
    GtkWidget *net_icon = gtk_image_new_from_icon_name("network-wireless-signal-excellent-symbolic");
    gtk_button_set_child(GTK_BUTTON(net_btn), net_icon);
    g_signal_connect(net_btn, "clicked", G_CALLBACK(on_net_button_clicked), state);

    state->net_button = net_btn;
    state->net_icon = net_icon;
    state->net_window = build_network_popup(state);
    return net_btn;
}