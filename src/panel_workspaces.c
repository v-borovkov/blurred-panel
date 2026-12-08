#include "panel.h"
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <glob.h>

static gboolean send_wayfire_ipc_json(int fd, const char *json_str)
{
    if (fd < 0 || !json_str)
        return FALSE;

    uint32_t len = (uint32_t)strlen(json_str);
    if (write(fd, &len, sizeof(len)) != (ssize_t)sizeof(len))
        return FALSE;
    if (write(fd, json_str, len) != (ssize_t)len)
        return FALSE;
    return TRUE;
}

static char *read_wayfire_ipc_json(int fd)
{
    uint32_t len = 0;
    ssize_t r = read(fd, &len, sizeof(len));
    if (r != (ssize_t)sizeof(len) || len == 0 || len > 1024 * 1024)
        return NULL;

    char *buf = g_malloc0(len + 1);
    size_t total = 0;
    while (total < len)
    {
        ssize_t n = read(fd, buf + total, len - total);
        if (n <= 0)
        {
            g_free(buf);
            return NULL;
        }
        total += (size_t)n;
    }
    return buf;
}

static int try_connect_path(const char *path)
{
    if (!path || !*path)
        return -1;

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    g_strlcpy(addr.sun_path, path, sizeof(addr.sun_path));

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0)
    {
        close(fd);
        return -1;
    }
    return fd;
}

static int connect_wayfire_socket(void)
{
    const char *sock_path = g_getenv("WAYFIRE_SOCKET");
    int fd = try_connect_path(sock_path);
    if (fd >= 0)
        return fd;

    glob_t g;
    if (glob("/tmp/wayfire-wayland-*.socket", 0, NULL, &g) == 0)
    {
        for (size_t i = 0; i < g.gl_pathc; i++)
        {
            fd = try_connect_path(g.gl_pathv[i]);
            if (fd >= 0)
                break;
        }
        globfree(&g);
    }
    return fd;
}

static void update_workspace_buttons_ui(PanelState *state)
{
    if (!state)
        return;

    int active_idx = state->active_ws_y * state->ws_cols + state->active_ws_x;
    for (int i = 0; i < state->ws_count && i < MAX_WORKSPACES; i++)
    {
        if (!state->ws_buttons[i])
            continue;
        if (i == active_idx)
            gtk_widget_add_css_class(state->ws_buttons[i], "active");
        else
            gtk_widget_remove_css_class(state->ws_buttons[i], "active");
    }
}

static gboolean extract_int_field(const char *json, const char *key, int *out_val)
{
    if (!json || !key || !out_val)
        return FALSE;

    char *pattern = g_strdup_printf("\"%s\"", key);
    const char *pos = strstr(json, pattern);
    size_t pat_len = strlen(pattern);
    g_free(pattern);

    if (!pos)
        return FALSE;

    const char *colon = strchr(pos + pat_len, ':');
    if (!colon)
        return FALSE;

    *out_val = atoi(colon + 1);
    return TRUE;
}

static void parse_workspace_json(PanelState *state, const char *json)
{
    if (!state || !json)
        return;

    const char *ws_obj = strstr(json, "\"new-workspace\"");
    if (!ws_obj)
        ws_obj = strstr(json, "\"workspace\"");
    if (!ws_obj)
        ws_obj = json;

    int cols = 0, rows = 0;
    if (extract_int_field(ws_obj, "grid_width", &cols) &&
        extract_int_field(ws_obj, "grid_height", &rows))
    {
        if (cols > 0 && rows > 0 && cols * rows <= MAX_WORKSPACES)
        {
            state->ws_cols = cols;
            state->ws_rows = rows;
            state->ws_count = cols * rows;
        }
    }

    int x = 0, y = 0;
    if (extract_int_field(ws_obj, "x", &x))
        state->active_ws_x = x;
    if (extract_int_field(ws_obj, "y", &y))
        state->active_ws_y = y;
}

static void switch_wayfire_workspace(PanelState *state, int idx)
{
    if (!state || idx < 0 || idx >= state->ws_count)
        return;

    int target_x = idx % state->ws_cols;
    int target_y = idx / state->ws_cols;

    state->active_ws_x = target_x;
    state->active_ws_y = target_y;
    update_workspace_buttons_ui(state);

    int fd = connect_wayfire_socket();
    if (fd < 0)
    {
        g_warning("Wayfire IPC socket not found. Ensure 'ipc', 'ipc-rules', and 'vswitch' are in [core] plugins and restart Wayfire.");
        return;
    }

    char *payload = g_strdup_printf(
        "{\"method\":\"vswitch/set-workspace\",\"data\":{\"x\":%d,\"y\":%d,\"output-id\":%d}}",
        target_x, target_y, state->focused_output_id);
    if (send_wayfire_ipc_json(fd, payload))
    {
        char *reply = read_wayfire_ipc_json(fd);
        g_free(reply);
    }
    g_free(payload);
    close(fd);
}

static void on_workspace_clicked(GtkButton *btn, gpointer user_data)
{
    PanelState *state = (PanelState *)user_data;
    int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "ws-index"));
    switch_wayfire_workspace(state, idx);
}

static void refresh_wayfire_fullscreen_state(PanelState *state)
{
    if (!state)
        return;
    int fd = connect_wayfire_socket();
    if (fd < 0)
        return;

    int out_w = 0, out_h = 0;
    if (send_wayfire_ipc_json(fd, "{\"method\":\"window-rules/get-focused-output\"}"))
    {
        char *oreply = read_wayfire_ipc_json(fd);
        if (oreply)
        {
            extract_int_field(oreply, "id", &state->focused_output_id);
            const char *geom = strstr(oreply, "\"geometry\"");
            if (geom)
            {
                extract_int_field(geom, "width", &out_w);
                extract_int_field(geom, "height", &out_h);
            }
            g_free(oreply);
        }
    }

    gboolean any_fs = FALSE;
    gboolean any_max = FALSE;
    if (send_wayfire_ipc_json(fd, "{\"method\":\"window-rules/list-views\"}"))
    {
        char *reply = read_wayfire_ipc_json(fd);
        if (reply)
        {
            const char *p = reply;
            while ((p = strchr(p, '{')) != NULL)
            {
                int depth = 0;
                const char *end = p;
                while (*end)
                {
                    if (*end == '{') depth++;
                    else if (*end == '}') {
                        depth--;
                        if (depth == 0) break;
                    }
                    end++;
                }
                if (*end != '}')
                    break;

                g_autofree char *chunk = g_strndup(p, (gsize)(end - p + 1));
                p = end + 1;

                if (!strstr(chunk, "\"fullscreen\""))
                    continue;
                if (strstr(chunk, "\"role\": \"toplevel\"") == NULL && strstr(chunk, "\"role\":\"toplevel\"") == NULL)
                    continue;

                gboolean mapped = (strstr(chunk, "\"mapped\": false") == NULL && strstr(chunk, "\"mapped\":false") == NULL);
                gboolean minimized = (strstr(chunk, "\"minimized\": true") != NULL || strstr(chunk, "\"minimized\":true") != NULL);
                int out_id = state->focused_output_id;
                extract_int_field(chunk, "output-id", &out_id);

                if (!mapped || minimized || out_id != state->focused_output_id)
                    continue;

                if (strstr(chunk, "\"fullscreen\": true") != NULL || strstr(chunk, "\"fullscreen\":true") != NULL)
                    any_fs = TRUE;

                int tiled_edges = 0;
                if (extract_int_field(chunk, "tiled-edges", &tiled_edges) && tiled_edges == 15)
                    any_max = TRUE;

                const char *vgeom = strstr(chunk, "\"geometry\"");
                if (vgeom && out_w > 0 && out_h > 0)
                {
                    int vx = 0, vy = 0, vw = 0, vh = 0;
                    extract_int_field(vgeom, "x", &vx);
                    extract_int_field(vgeom, "y", &vy);
                    extract_int_field(vgeom, "width", &vw);
                    extract_int_field(vgeom, "height", &vh);
                    /* Check if window spans full active workspace viewport */
                    int mod_x = ((vx % out_w) + out_w) % out_w;
                    int mod_y = ((vy % out_h) + out_h) % out_h;
                    if (mod_x <= 4 && mod_y <= 56 && vw >= out_w - 8 && vh >= out_h - 64)
                        any_max = TRUE;
                }
            }
            g_free(reply);
        }
    }
    close(fd);
    set_panel_fullscreen_mode(state, (any_fs || any_max), (!any_fs && any_max));
}

static gboolean on_wayfire_ipc_event(GIOChannel *source, GIOCondition cond, gpointer user_data)
{
    (void)source;
    PanelState *state = (PanelState *)user_data;
    if (!state || (cond & (G_IO_HUP | G_IO_ERR)))
        return G_SOURCE_REMOVE;

    char *msg = read_wayfire_ipc_json(state->wf_ipc_fd);
    if (!msg)
        return G_SOURCE_REMOVE;

    if (strstr(msg, "wset-workspace-changed") || strstr(msg, "\"workspace\""))
    {
        parse_workspace_json(state, msg);
        update_workspace_buttons_ui(state);
    }
    if (strstr(msg, "view-fullscreen") || strstr(msg, "view-tiled") || strstr(msg, "view-mapped") ||
        strstr(msg, "view-unmapped") || strstr(msg, "view-minimized") ||
        strstr(msg, "view-focused") || strstr(msg, "wset-workspace-changed"))
    {
        refresh_wayfire_fullscreen_state(state);
    }

    g_free(msg);
    return G_SOURCE_CONTINUE;
}

static void rebuild_workspace_buttons(PanelState *state);

static void on_add_workspace_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    PanelState *state = (PanelState *)user_data;
    if (!state || state->ws_count >= MAX_WORKSPACES)
        return;

    int new_cols = state->ws_cols + 1;
    int new_rows = state->ws_rows > 0 ? state->ws_rows : 1;
    if (new_cols * new_rows > MAX_WORKSPACES)
        return;

    char *wf_path = g_build_filename(g_get_user_config_dir(), "wayfire.ini", NULL);
    char *contents = NULL;
    if (g_file_get_contents(wf_path, &contents, NULL, NULL))
    {
        char **lines = g_strsplit(contents, "\n", -1);
        gboolean in_core = FALSE;
        for (int i = 0; lines && lines[i]; i++)
        {
            char *trimmed = g_strstrip(g_strdup(lines[i]));
            if (trimmed[0] == '[')
                in_core = (g_strcmp0(trimmed, "[core]") == 0);
            else if (in_core && g_str_has_prefix(trimmed, "vwidth"))
            {
                g_free(lines[i]);
                lines[i] = g_strdup_printf("vwidth = %d", new_cols);
            }
            g_free(trimmed);
        }
        char *updated = g_strjoinv("\n", lines);
        g_file_set_contents(wf_path, updated, -1, NULL);
        g_free(updated);
        g_strfreev(lines);
        g_free(contents);
    }
    g_free(wf_path);

    state->ws_cols = new_cols;
    state->ws_rows = new_rows;
    state->ws_count = new_cols * new_rows;
    rebuild_workspace_buttons(state);
    switch_wayfire_workspace(state, state->ws_count - 1);
}

static void rebuild_workspace_buttons(PanelState *state)
{
    GtkWidget *child = gtk_widget_get_first_child(state->ws_box);
    while (child)
    {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_box_remove(GTK_BOX(state->ws_box), child);
        child = next;
    }

    for (int i = 0; i < state->ws_count && i < MAX_WORKSPACES; i++)
    {
        char *label = g_strdup_printf("%d", i + 1);
        GtkWidget *btn = gtk_button_new_with_label(label);
        g_free(label);

        gtk_widget_add_css_class(btn, "panel-ws-btn");
        g_object_set_data(G_OBJECT(btn), "ws-index", GINT_TO_POINTER(i));
        g_signal_connect(btn, "clicked", G_CALLBACK(on_workspace_clicked), state);

        state->ws_buttons[i] = btn;
        gtk_box_append(GTK_BOX(state->ws_box), btn);
    }

    state->ws_add_button = NULL;
    if (state->ws_count < MAX_WORKSPACES)
    {
        GtkWidget *add_btn = gtk_button_new_with_label("+");
        gtk_widget_add_css_class(add_btn, "panel-ws-btn");
        gtk_widget_set_tooltip_text(add_btn, "Add Workspace");
        g_signal_connect(add_btn, "clicked", G_CALLBACK(on_add_workspace_clicked), state);
        state->ws_add_button = add_btn;
        gtk_box_append(GTK_BOX(state->ws_box), add_btn);
    }

    update_workspace_buttons_ui(state);
}

void init_wayfire_workspaces(PanelState *state)
{
    state->ws_cols = 4;
    state->ws_rows = 1;
    state->ws_count = 4;
    state->active_ws_x = 0;
    state->active_ws_y = 0;
    state->focused_output_id = 1;
    state->wf_ipc_fd = -1;

    int qfd = connect_wayfire_socket();
    if (qfd >= 0)
    {
        int wset_id = 1;
        if (send_wayfire_ipc_json(qfd, "{\"method\":\"window-rules/get-focused-output\"}"))
        {
            char *reply = read_wayfire_ipc_json(qfd);
            if (reply)
            {
                parse_workspace_json(state, reply);
                extract_int_field(reply, "id", &state->focused_output_id);
                extract_int_field(reply, "wset-index", &wset_id);
                g_free(reply);
            }
        }

        char *wset_req = g_strdup_printf("{\"method\":\"wset/info\",\"data\":{\"id\":%d}}", wset_id);
        if (send_wayfire_ipc_json(qfd, wset_req))
        {
            char *wset_reply = read_wayfire_ipc_json(qfd);
            if (wset_reply)
            {
                parse_workspace_json(state, wset_reply);
                g_free(wset_reply);
            }
        }
        g_free(wset_req);
        close(qfd);
    }

    rebuild_workspace_buttons(state);

    int efd = connect_wayfire_socket();
    if (efd >= 0)
    {
        if (send_wayfire_ipc_json(efd,
            "{\"method\":\"window-rules/events/watch\",\"data\":{\"events\":[\"wset-workspace-changed\",\"view-fullscreen\",\"view-tiled\",\"view-mapped\",\"view-unmapped\",\"view-minimized\",\"view-focused\"]}}"))
        {
            char *ack = read_wayfire_ipc_json(efd);
            g_free(ack);

            state->wf_ipc_fd = efd;
            GIOChannel *chan = g_io_channel_unix_new(efd);
            state->wf_ipc_watch_id = g_io_add_watch(chan, G_IO_IN | G_IO_HUP | G_IO_ERR,
                                                    on_wayfire_ipc_event, state);
            g_io_channel_unref(chan);
        }
        else
        {
            close(efd);
        }
    }
}

void cleanup_wayfire_workspaces(PanelState *state)
{
    if (!state)
        return;

    if (state->wf_ipc_watch_id > 0)
    {
        g_source_remove(state->wf_ipc_watch_id);
        state->wf_ipc_watch_id = 0;
    }
    if (state->wf_ipc_fd >= 0)
    {
        close(state->wf_ipc_fd);
        state->wf_ipc_fd = -1;
    }
}

GtkWidget *build_workspaces_capsule(PanelState *state)
{
    GtkWidget *overlay = gtk_overlay_new();
    gtk_widget_add_css_class(overlay, "panel-capsule");

    GtkWidget *bg = gtk_drawing_area_new();
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(bg), on_draw_panel_capsule, NULL, NULL);
    blurred_theme_register_canvas(bg);
    gtk_overlay_set_child(GTK_OVERLAY(overlay), bg);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_add_css_class(box, "panel-capsule-content");
    gtk_widget_set_valign(box, GTK_ALIGN_CENTER);

    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), box);
    gtk_overlay_set_measure_overlay(GTK_OVERLAY(overlay), box, TRUE);
    state->ws_box = box;

    init_wayfire_workspaces(state);
    refresh_wayfire_fullscreen_state(state);
    return overlay;
}