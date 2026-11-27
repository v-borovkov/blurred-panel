#include "panel.h"
#include <string.h>

typedef struct
{
    PanelState *state;
    char *key;
    char *bus_name;
    char *obj_path;
    char *menu_path;
    char *display_title;
    GtkWidget *button;
    GtkWidget *image;
    guint prop_signal_id;
} SniTrayItem;

typedef struct
{
    GDBusConnection *conn;
    char *bus_name;
    char *menu_path;
    int item_id;
    GtkWidget *menu_window;
} SniMenuEntryData;

static const char SNI_WATCHER_XML[] =
    "<node>"
    "  <interface name='org.kde.StatusNotifierWatcher'>"
    "    <method name='RegisterStatusNotifierItem'>"
    "      <arg type='s' name='service' direction='in'/>"
    "    </method>"
    "    <method name='RegisterStatusNotifierHost'>"
    "      <arg type='s' name='service' direction='in'/>"
    "    </method>"
    "    <property name='RegisteredStatusNotifierItems' type='as' access='read'/>"
    "    <property name='IsStatusNotifierHostRegistered' type='b' access='read'/>"
    "    <property name='ProtocolVersion' type='i' access='read'/>"
    "    <signal name='StatusNotifierItemRegistered'>"
    "      <arg type='s' name='service'/>"
    "    </signal>"
    "    <signal name='StatusNotifierItemUnregistered'>"
    "      <arg type='s' name='service'/>"
    "    </signal>"
    "    <signal name='StatusNotifierHostRegistered'/>"
    "  </interface>"
    "</node>";

static void free_sni_menu_entry(gpointer data)
{
    SniMenuEntryData *ed = (SniMenuEntryData *)data;
    if (!ed)
        return;
    g_free(ed->bus_name);
    g_free(ed->menu_path);
    g_free(ed);
}

static void sync_status_capsule_geometry(PanelState *state)
{
    if (!state)
        return;

    if (state->tray_box && state->sni_items)
    {
        guint count = g_hash_table_size(state->sni_items);
        gtk_widget_set_visible(state->tray_box, count > 0);
    }

    if (state->status_bg)
        gtk_widget_queue_draw(state->status_bg);
    if (state->status_window)
    {
        gtk_widget_queue_resize(state->status_window);
        gtk_widget_queue_draw(state->status_window);
    }
}

static void free_sni_tray_item(gpointer data)
{
    SniTrayItem *item = (SniTrayItem *)data;
    if (!item)
        return;

    PanelState *state = item->state;

    if (state && state->sni_conn && item->prop_signal_id > 0)
    {
        g_dbus_connection_signal_unsubscribe(state->sni_conn, item->prop_signal_id);
        item->prop_signal_id = 0;
    }

    if (state && state->tray_box && item->button)
    {
        gtk_box_remove(GTK_BOX(state->tray_box), item->button);
    }

    g_free(item->key);
    g_free(item->bus_name);
    g_free(item->obj_path);
    g_free(item->menu_path);
    g_free(item->display_title);
    g_free(item);
}

void sni_parse_service_arg(const char *arg, const char *sender, char **out_bus, char **out_path)
{
    if (!out_bus || !out_path)
        return;

    *out_bus = NULL;
    *out_path = NULL;

    if (!arg || !*arg)
    {
        *out_bus = g_strdup(sender ? sender : "");
        *out_path = g_strdup("/StatusNotifierItem");
        return;
    }

    if (*arg == '/')
    {
        *out_bus = g_strdup(sender ? sender : "");
        *out_path = g_strdup(arg);
    }
    else
    {
        const char *slash = strchr(arg, '/');
        if (slash)
        {
            *out_bus = g_strndup(arg, (gsize)(slash - arg));
            *out_path = g_strdup(slash);
        }
        else
        {
            *out_bus = g_strdup(arg);
            *out_path = g_strdup("/StatusNotifierItem");
        }
    }
}

GdkTexture *sni_texture_from_argb32(int width, int height, const guint8 *argb_data, gsize len)
{
    if (width <= 0 || height <= 0 || !argb_data)
        return NULL;

    gsize expected = (gsize)width * (gsize)height * 4;
    if (len < expected)
        return NULL;

    guint8 *rgba = g_malloc(expected);
    for (gsize i = 0; i < expected; i += 4)
    {
        guint8 a = *(argb_data + i + 0);
        guint8 r = *(argb_data + i + 1);
        guint8 g = *(argb_data + i + 2);
        guint8 b = *(argb_data + i + 3);
        *(rgba + i + 0) = r;
        *(rgba + i + 1) = g;
        *(rgba + i + 2) = b;
        *(rgba + i + 3) = a;
    }

    GBytes *bytes = g_bytes_new_take(rgba, expected);
    GdkTexture *tex = gdk_memory_texture_new(width, height, GDK_MEMORY_R8G8B8A8, bytes, (gsize)width * 4);
    g_bytes_unref(bytes);
    return tex;
}

static GVariant *get_sni_property_sync(GDBusConnection *conn,
                                       const char *bus_name,
                                       const char *obj_path,
                                       const char *prop_name)
{
    GVariant *res = g_dbus_connection_call_sync(
        conn,
        bus_name,
        obj_path,
        "org.freedesktop.DBus.Properties",
        "Get",
        g_variant_new("(ss)", "org.kde.StatusNotifierItem", prop_name),
        G_VARIANT_TYPE("(v)"),
        G_DBUS_CALL_FLAGS_NONE,
        300,
        NULL,
        NULL);

    if (!res)
        return NULL;

    GVariant *inner = NULL;
    g_variant_get(res, "(v)", &inner);
    g_variant_unref(res);
    return inner;
}

static char *prettify_sni_id(const char *raw_id)
{
    if (!raw_id || !*raw_id)
        return NULL;

    /* Strip reverse-DNS prefix if present (e.g., "org.telegram.desktop" -> "desktop") */
    const char *last_dot = strrchr(raw_id, '.');
    const char *base = (last_dot && *(last_dot + 1)) ? (last_dot + 1) : raw_id;

    char *pretty = g_strdup(base);
    g_strdelimit(pretty, "-_", ' ');
    g_strstrip(pretty);
    if (*pretty)
        *pretty = g_ascii_toupper(*pretty);
    return pretty;
}

static void refresh_sni_item_visuals(SniTrayItem *item)
{
    if (!item || !item->state || !item->state->sni_conn)
        return;

    GDBusConnection *conn = item->state->sni_conn;

    /* 1. Human-readable display title: Title -> Id -> "Tray App" */
    char *resolved_name = NULL;
    GVariant *title_var = get_sni_property_sync(conn, item->bus_name, item->obj_path, "Title");
    if (title_var)
    {
        const char *title = g_variant_get_string(title_var, NULL);
        if (title && *title && *title != ':')
            resolved_name = g_strdup(title);
        g_variant_unref(title_var);
    }

    if (!resolved_name)
    {
        GVariant *id_var = get_sni_property_sync(conn, item->bus_name, item->obj_path, "Id");
        if (id_var)
        {
            const char *id_str = g_variant_get_string(id_var, NULL);
            if (id_str && *id_str && *id_str != ':')
                resolved_name = prettify_sni_id(id_str);
            g_variant_unref(id_var);
        }
    }

    if (!resolved_name)
        resolved_name = g_strdup("Tray Menu");

    g_free(item->display_title);
    item->display_title = resolved_name;
    gtk_widget_set_tooltip_text(item->button, item->display_title);

    /* 2. Menu Object Path (com.canonical.dbusmenu) */
    GVariant *menu_var = get_sni_property_sync(conn, item->bus_name, item->obj_path, "Menu");
    if (menu_var)
    {
        const char *mpath = g_variant_get_string(menu_var, NULL);
        if (mpath && *mpath && g_strcmp0(mpath, "/NO_DBUSMENU") != 0)
        {
            g_free(item->menu_path);
            item->menu_path = g_strdup(mpath);
        }
        g_variant_unref(menu_var);
    }

    /* 3. IconName (+ optional IconThemePath) */
    gboolean icon_set = FALSE;
    GVariant *icon_name_var = get_sni_property_sync(conn, item->bus_name, item->obj_path, "IconName");
    if (icon_name_var)
    {
        const char *icon_name = g_variant_get_string(icon_name_var, NULL);
        if (icon_name && *icon_name)
        {
            if (g_path_is_absolute(icon_name) && g_file_test(icon_name, G_FILE_TEST_EXISTS))
            {
                gtk_image_set_from_file(GTK_IMAGE(item->image), icon_name);
                icon_set = TRUE;
            }
            else
            {
                GVariant *theme_var = get_sni_property_sync(conn, item->bus_name, item->obj_path, "IconThemePath");
                if (theme_var)
                {
                    const char *theme_dir = g_variant_get_string(theme_var, NULL);
                    if (theme_dir && *theme_dir)
                    {
                        GdkDisplay *disp = gdk_display_get_default();
                        if (disp)
                        {
                            GtkIconTheme *theme = gtk_icon_theme_get_for_display(disp);
                            gtk_icon_theme_add_search_path(theme, theme_dir);
                        }
                    }
                    g_variant_unref(theme_var);
                }

                gtk_image_set_from_icon_name(GTK_IMAGE(item->image), icon_name);
                icon_set = TRUE;
            }
        }
        g_variant_unref(icon_name_var);
    }

    /* 4. Fallback to IconPixmap a(iiay) */
    if (!icon_set)
    {
        GVariant *pix_var = get_sni_property_sync(conn, item->bus_name, item->obj_path, "IconPixmap");
        if (pix_var && g_variant_is_of_type(pix_var, G_VARIANT_TYPE("a(iiay)")))
        {
            GVariantIter iter;
            g_variant_iter_init(&iter, pix_var);
            int w = 0, h = 0;
            GVariant *bytes_var = NULL;
            while (g_variant_iter_next(&iter, "(ii@ay)", &w, &h, &bytes_var))
            {
                gsize n_bytes = 0;
                const guint8 *raw = g_variant_get_fixed_array(bytes_var, &n_bytes, sizeof(guint8));
                GdkTexture *tex = sni_texture_from_argb32(w, h, raw, n_bytes);
                if (tex)
                {
                    gtk_image_set_from_paintable(GTK_IMAGE(item->image), GDK_PAINTABLE(tex));
                    g_object_unref(tex);
                    g_variant_unref(bytes_var);
                    icon_set = TRUE;
                    break;
                }
                g_variant_unref(bytes_var);
            }
        }
        if (pix_var)
            g_variant_unref(pix_var);
    }

    if (!icon_set)

        gtk_image_set_from_icon_name(GTK_IMAGE(item->image), "application-x-executable-symbolic");
}
/* -------------------------------------------------------------------------
• Blurred DBusMenu Popover Directly Beneath Right Capsule
• ------------------------------------------------------------------------- */
static void on_dbusmenu_entry_clicked(GtkButton *btn, gpointer user_data)
{
    (void)user_data;
    SniMenuEntryData *ed = (SniMenuEntryData *)g_object_get_data(G_OBJECT(btn), "menu-entry-data");
    if (!ed || !ed->conn)
        return;
    guint32 timestamp = (guint32)(g_get_monotonic_time() / 1000);
    g_dbus_connection_call(
        ed->conn,
        ed->bus_name,
        ed->menu_path,
        "com.canonical.dbusmenu",
        "Event",
        g_variant_new("(isvu)", ed->item_id, "clicked", g_variant_new_string(""), timestamp),
        NULL,
        G_DBUS_CALL_FLAGS_NONE,
        -1,
        NULL,
        NULL,
        NULL);
    if (ed->menu_window)
        gtk_widget_set_visible(ed->menu_window, FALSE);
}
static char *strip_mnemonics(const char *raw)
{
    if (!raw)
        return g_strdup("");
    GString *out = g_string_new(NULL);
    const char und = (char)0x5F;
    for (const char *p = raw; *p; p++)
    {
        if (*p == und && *(p + 1) == und)
        {
            g_string_append_c(out, und);
            p++;
        }
        else if (*p != und)
        {
            g_string_append_c(out, *p);
        }
    }
    return g_string_free(out, FALSE);
}
static void populate_dbusmenu_children(SniTrayItem *item, GVariant *children_var, int depth)
{
    if (!children_var || depth > 2)
        return;
    GVariantIter iter;
    g_variant_iter_init(&iter, children_var);
    GVariant *child_v = NULL;
    while (g_variant_iter_next(&iter, "v", &child_v))
    {
        if (g_variant_is_of_type(child_v, G_VARIANT_TYPE("(ia{sv}av)")))
        {
            gint32 id = 0;
            GVariant *props = NULL;
            GVariant *children_list = NULL;
            g_variant_get(child_v, "(i@a{sv}@av)", &id, &props, &children_list);
            const char *type = NULL;
            const char *label = NULL;
            gboolean visible = TRUE;
            gboolean enabled = TRUE;
            g_variant_lookup(props, "type", "&s", &type);
            g_variant_lookup(props, "label", "&s", &label);
            g_variant_lookup(props, "visible", "b", &visible);
            g_variant_lookup(props, "enabled", "b", &enabled);
            if (visible)
            {
                if (g_strcmp0(type, "separator") == 0)
                {
                    GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
                    gtk_widget_set_margin_top(sep, 3);
                    gtk_widget_set_margin_bottom(sep, 3);
                    gtk_box_append(GTK_BOX(item->state->sni_menu_box), sep);
                }
                else if (label && *label)
                {
                    char *clean = strip_mnemonics(label);
                    char *indented = depth > 0 ? g_strdup_printf("  %s", clean) : g_strdup(clean);
                    GtkWidget *btn = gtk_button_new_with_label(indented);
                    gtk_widget_add_css_class(btn, "panel-popup-row-btn");
                    gtk_widget_set_sensitive(btn, enabled);
                    GtkWidget *lbl = gtk_button_get_child(GTK_BUTTON(btn));
                    if (GTK_IS_LABEL(lbl))
                        gtk_widget_set_halign(lbl, GTK_ALIGN_START);
                    SniMenuEntryData *ed = g_new0(SniMenuEntryData, 1);
                    ed->conn = item->state->sni_conn;
                    ed->bus_name = g_strdup(item->bus_name);
                    ed->menu_path = g_strdup(item->menu_path);
                    ed->item_id = id;
                    ed->menu_window = item->state->sni_menu_window;
                    g_object_set_data_full(G_OBJECT(btn), "menu-entry-data", ed, free_sni_menu_entry);
                    g_signal_connect(btn, "clicked", G_CALLBACK(on_dbusmenu_entry_clicked), NULL);
                    gtk_box_append(GTK_BOX(item->state->sni_menu_box), btn);
                    g_free(indented);
                    g_free(clean);
                }
                if (children_list && g_variant_n_children(children_list) > 0)
                    populate_dbusmenu_children(item, children_list, depth + 1);
            }
            if (props)
                g_variant_unref(props);
            if (children_list)
                g_variant_unref(children_list);
        }
        g_variant_unref(child_v);
    }
}
static gboolean open_styled_dbusmenu(SniTrayItem *item)
{
    if (!item || !item->menu_path || !item->state || !item->state->sni_conn)
        return FALSE;
    GVariant *abt = g_dbus_connection_call_sync(
        item->state->sni_conn,
        item->bus_name,
        item->menu_path,
        "com.canonical.dbusmenu",
        "AboutToShow",
        g_variant_new("(i)", 0),
        G_VARIANT_TYPE("(b)"),
        G_DBUS_CALL_FLAGS_NONE,
        250,
        NULL,
        NULL);
    if (abt)
        g_variant_unref(abt);
    GVariantBuilder builder_props;
    g_variant_builder_init(&builder_props, G_VARIANT_TYPE("as"));
    g_variant_builder_add(&builder_props, "s", "type");
    g_variant_builder_add(&builder_props, "s", "label");
    g_variant_builder_add(&builder_props, "s", "visible");
    g_variant_builder_add(&builder_props, "s", "enabled");
    GVariant *res = g_dbus_connection_call_sync(
        item->state->sni_conn,
        item->bus_name,
        item->menu_path,
        "com.canonical.dbusmenu",
        "GetLayout",
        g_variant_new("(iias)", 0, 2, &builder_props),
        G_VARIANT_TYPE("(u(ia{sv}av))"),
        G_DBUS_CALL_FLAGS_NONE,
        350,
        NULL,
        NULL);
    if (!res)
        return FALSE;
    GtkWidget *child = gtk_widget_get_first_child(item->state->sni_menu_box);
    while (child)
    {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_box_remove(GTK_BOX(item->state->sni_menu_box), child);
        child = next;
    }
    gtk_label_set_text(GTK_LABEL(item->state->sni_menu_title),
                       (item->display_title && *item->display_title) ? item->display_title : "Tray Menu");
    guint32 rev = 0;
    GVariant *root = NULL;
    g_variant_get(res, "(u@(ia{sv}av))", &rev, &root);
    if (root)
    {
        gint32 root_id = 0;
        GVariant *root_props = NULL;
        GVariant *root_children = NULL;
        g_variant_get(root, "(i@a{sv}@av)", &root_id, &root_props, &root_children);
        populate_dbusmenu_children(item, root_children, 0);
        if (root_props)
            g_variant_unref(root_props);
        if (root_children)
            g_variant_unref(root_children);
        g_variant_unref(root);
    }
    g_variant_unref(res);
    if (!gtk_widget_get_first_child(item->state->sni_menu_box))
        return FALSE;
    toggle_status_popup(item->state, item->state->sni_menu_window);
    return TRUE;
}
static void on_sni_item_left_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    SniTrayItem *item = (SniTrayItem *)user_data;
    if (!item || !item->state || !item->state->sni_conn)
        return;
    g_dbus_connection_call(
        item->state->sni_conn,
        item->bus_name,
        item->obj_path,
        "org.kde.StatusNotifierItem",
        "Activate",
        g_variant_new("(ii)", 0, 0),
        NULL,
        G_DBUS_CALL_FLAGS_NONE,
        -1,
        NULL,
        NULL,
        NULL);
}
static void on_sni_item_right_clicked(GtkGestureClick *gesture, int n_press, double x, double y, gpointer user_data)
{
    (void)gesture;
    (void)n_press;
    (void)x;
    (void)y;
    SniTrayItem *item = (SniTrayItem *)user_data;
    if (!item || !item->state || !item->state->sni_conn)
        return;
    if (open_styled_dbusmenu(item))
        return;
    g_dbus_connection_call(
        item->state->sni_conn,
        item->bus_name,
        item->obj_path,
        "org.kde.StatusNotifierItem",
        "ContextMenu",
        g_variant_new("(ii)", 0, 0),
        NULL,
        G_DBUS_CALL_FLAGS_NONE,
        -1,
        NULL,
        NULL,
        NULL);
}
static void on_sni_item_signal(GDBusConnection *conn,
                               const gchar *sender_name,
                               const gchar *object_path,
                               const gchar *interface_name,
                               const gchar *signal_name,
                               GVariant *parameters,
                               gpointer user_data)
{
    (void)conn;
    (void)sender_name;
    (void)object_path;
    (void)interface_name;
    (void)signal_name;
    (void)parameters;
    refresh_sni_item_visuals((SniTrayItem *)user_data);
}
static void register_sni_item(PanelState *state, const char *service_arg, const char *sender)
{
    if (!state || !state->sni_items || !state->tray_box)
        return;
    char *bus_name = NULL;
    char *obj_path = NULL;
    sni_parse_service_arg(service_arg, sender, &bus_name, &obj_path);
    if (!bus_name || !*bus_name)
    {
        g_free(bus_name);
        g_free(obj_path);
        return;
    }
    char *key = g_strdup_printf("%s%s", bus_name, obj_path);
    if (g_hash_table_contains(state->sni_items, key))
    {
        SniTrayItem *existing = g_hash_table_lookup(state->sni_items, key);
        refresh_sni_item_visuals(existing);
        g_free(key);
        g_free(bus_name);
        g_free(obj_path);
        return;
    }
    SniTrayItem *item = g_new0(SniTrayItem, 1);
    item->state = state;
    item->key = key;
    item->bus_name = bus_name;
    item->obj_path = obj_path;
    item->display_title = g_strdup("Tray Menu");
    GtkWidget *btn = gtk_button_new();
    gtk_widget_add_css_class(btn, "panel-status-btn");
    gtk_widget_add_css_class(btn, "panel-tray-btn");
    gtk_widget_set_tooltip_text(btn, item->display_title);
    GtkWidget *img = gtk_image_new_from_icon_name("application-x-executable-symbolic");
    gtk_image_set_pixel_size(GTK_IMAGE(img), 16);
    gtk_button_set_child(GTK_BUTTON(btn), img);
    g_signal_connect(btn, "clicked", G_CALLBACK(on_sni_item_left_clicked), item);
    GtkGesture *rclick = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(rclick), GDK_BUTTON_SECONDARY);
    g_signal_connect(rclick, "pressed", G_CALLBACK(on_sni_item_right_clicked), item);
    gtk_widget_add_controller(btn, GTK_EVENT_CONTROLLER(rclick));
    item->button = btn;
    item->image = img;
    if (state->sni_conn)
    {
        item->prop_signal_id = g_dbus_connection_signal_subscribe(
            state->sni_conn,
            item->bus_name,
            "org.kde.StatusNotifierItem",
            NULL,
            item->obj_path,
            NULL,
            G_DBUS_SIGNAL_FLAGS_NONE,
            on_sni_item_signal,
            item,
            NULL);
    }
    gtk_box_append(GTK_BOX(state->tray_box), btn);
    g_hash_table_insert(state->sni_items, g_strdup(key), item);
    refresh_sni_item_visuals(item);
    sync_status_capsule_geometry(state);
    if (state->sni_conn)
    {
        g_dbus_connection_emit_signal(
            state->sni_conn,
            NULL,
            "/StatusNotifierWatcher",
            "org.kde.StatusNotifierWatcher",
            "StatusNotifierItemRegistered",
            g_variant_new("(s)", key),
            NULL);
    }
}
static void on_dbus_name_owner_changed(GDBusConnection *conn,
                                       const gchar *sender_name,
                                       const gchar *object_path,
                                       const gchar *interface_name,
                                       const gchar *signal_name,
                                       GVariant *parameters,
                                       gpointer user_data)
{
    (void)conn;
    (void)sender_name;
    (void)object_path;
    (void)interface_name;
    (void)signal_name;
    PanelState *state = (PanelState *)user_data;
    if (!state || !state->sni_items)
        return;
    const char *name = NULL;
    const char *old_owner = NULL;
    const char *new_owner = NULL;
    g_variant_get(parameters, "(&s&s&s)", &name, &old_owner, &new_owner);
    if (new_owner && *new_owner == '\0' && name && *name)
    {
        GHashTableIter iter;
        gpointer k, v;
        GList *to_remove = NULL;
        g_hash_table_iter_init(&iter, state->sni_items);
        while (g_hash_table_iter_next(&iter, &k, &v))
        {
            SniTrayItem *item = (SniTrayItem *)v;
            if (g_strcmp0(item->bus_name, name) == 0)
                to_remove = g_list_prepend(to_remove, g_strdup((const char *)k));
        }
        for (GList *l = to_remove; l != NULL; l = l->next)
        {
            const char *rem_key = (const char *)l->data;
            g_hash_table_remove(state->sni_items, rem_key);
            if (state->sni_conn)
            {
                g_dbus_connection_emit_signal(
                    state->sni_conn,
                    NULL,
                    "/StatusNotifierWatcher",
                    "org.kde.StatusNotifierWatcher",
                    "StatusNotifierItemUnregistered",
                    g_variant_new("(s)", rem_key),
                    NULL);
            }
        }
        g_list_free_full(to_remove, g_free);
        sync_status_capsule_geometry(state);
    }
}
static void handle_watcher_method_call(GDBusConnection *conn,
                                       const gchar *sender,
                                       const gchar *object_path,
                                       const gchar *interface_name,
                                       const gchar *method_name,
                                       GVariant *parameters,
                                       GDBusMethodInvocation *invocation,
                                       gpointer user_data)
{
    (void)conn;
    (void)object_path;
    (void)interface_name;
    PanelState *state = (PanelState *)user_data;
    if (g_strcmp0(method_name, "RegisterStatusNotifierItem") == 0)
    {
        const char *service = NULL;
        g_variant_get(parameters, "(&s)", &service);
        register_sni_item(state, service, sender);
        g_dbus_method_invocation_return_value(invocation, NULL);
    }
    else if (g_strcmp0(method_name, "RegisterStatusNotifierHost") == 0)
    {
        g_dbus_method_invocation_return_value(invocation, NULL);
    }
    else
    {
        g_dbus_method_invocation_return_dbus_error(
            invocation, "org.freedesktop.DBus.Error.UnknownMethod", "Unknown method");
    }
}
static GVariant *handle_watcher_get_property(GDBusConnection *conn,
                                             const gchar *sender,
                                             const gchar *object_path,
                                             const gchar *interface_name,
                                             const gchar *property_name,
                                             GError **error,
                                             gpointer user_data)
{
    (void)conn;
    (void)sender;
    (void)object_path;
    (void)interface_name;
    (void)error;
    PanelState *state = (PanelState *)user_data;
    if (g_strcmp0(property_name, "RegisteredStatusNotifierItems") == 0)
    {
        GVariantBuilder builder;
        g_variant_builder_init(&builder, G_VARIANT_TYPE("as"));
        if (state && state->sni_items)
        {
            GHashTableIter iter;
            gpointer k, v;
            g_hash_table_iter_init(&iter, state->sni_items);
            while (g_hash_table_iter_next(&iter, &k, &v))
                g_variant_builder_add(&builder, "s", (const char *)k);
        }
        return g_variant_builder_end(&builder);
    }
    if (g_strcmp0(property_name, "IsStatusNotifierHostRegistered") == 0)
        return g_variant_new_boolean(TRUE);
    if (g_strcmp0(property_name, "ProtocolVersion") == 0)
        return g_variant_new_int32(0);
    return NULL;
}
static const GDBusInterfaceVTable WATCHER_VTABLE = {
    .method_call = handle_watcher_method_call,
    .get_property = handle_watcher_get_property,
    .set_property = NULL};
static void on_sni_bus_acquired(GDBusConnection *conn, const gchar *name, gpointer user_data)
{
    (void)name;
    PanelState *state = (PanelState *)user_data;
    if (!state)
        return;
    state->sni_conn = conn;
    GDBusNodeInfo *introspection = g_dbus_node_info_new_for_xml(SNI_WATCHER_XML, NULL);
    if (introspection && introspection->interfaces && *(introspection->interfaces))
    {
        state->sni_reg_id = g_dbus_connection_register_object(
            conn,
            "/StatusNotifierWatcher",
            *(introspection->interfaces),
            &WATCHER_VTABLE,
            state,
            NULL,
            NULL);
    }
    if (introspection)
        g_dbus_node_info_unref(introspection);
    state->sni_name_watch_id = g_dbus_connection_signal_subscribe(
        conn,
        "org.freedesktop.DBus",
        "org.freedesktop.DBus",
        "NameOwnerChanged",
        "/org/freedesktop/DBus",
        NULL,
        G_DBUS_SIGNAL_FLAGS_NONE,
        on_dbus_name_owner_changed,
        state,
        NULL);
}
static GtkWidget *build_sni_menu_popup(PanelState *state)
{
    GtkWidget *vbox = NULL;
    GtkWidget *win = create_status_overlay_window(
        state, "Blurred Panel - Tray Menu", 280, 340, &vbox);
    GtkWidget *title = gtk_label_new("Tray Menu");
    gtk_widget_add_css_class(title, "panel-popup-title");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(vbox), title);
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    GtkWidget *list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
    gtk_box_append(GTK_BOX(vbox), scroll);
    state->sni_menu_title = title;
    state->sni_menu_box = list;
    return win;
}
void init_sni_tray(PanelState *state)
{
    if (!state)
        return;
    state->sni_menu_window = build_sni_menu_popup(state);
    state->sni_items = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, free_sni_tray_item);
    state->sni_watcher_owner_id = g_bus_own_name(
        G_BUS_TYPE_SESSION,
        "org.kde.StatusNotifierWatcher",
        G_BUS_NAME_OWNER_FLAGS_ALLOW_REPLACEMENT | G_BUS_NAME_OWNER_FLAGS_REPLACE,
        on_sni_bus_acquired,
        NULL,
        NULL,
        state,
        NULL);
}
void cleanup_sni_tray(PanelState *state)
{
    if (!state)
        return;
    if (state->sni_conn)
    {
        if (state->sni_name_watch_id > 0)
        {
            g_dbus_connection_signal_unsubscribe(state->sni_conn, state->sni_name_watch_id);
            state->sni_name_watch_id = 0;
        }
        if (state->sni_reg_id > 0)
        {
            g_dbus_connection_unregister_object(state->sni_conn, state->sni_reg_id);
            state->sni_reg_id = 0;
        }
        state->sni_conn = NULL;
    }
    if (state->sni_watcher_owner_id > 0)
    {
        g_bus_unown_name(state->sni_watcher_owner_id);
        state->sni_watcher_owner_id = 0;
    }
    if (state->sni_items)
    {
        g_hash_table_destroy(state->sni_items);
        state->sni_items = NULL;
    }
}