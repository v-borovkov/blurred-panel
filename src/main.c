#include "panel.h"

#ifndef UNIT_TEST
static void on_shutdown(GApplication *app, gpointer user_data)
{
    (void)user_data;
    PanelState *state = (PanelState *)g_object_get_data(G_OBJECT(app), "panel-state");
    if (state)
    {
        if (state->clock_timer_id > 0)
        {
            g_source_remove(state->clock_timer_id);
            state->clock_timer_id = 0;
        }
        cleanup_wayfire_workspaces(state);
        cleanup_panel_status(state);
        g_free(state);
    }
}

int main(int argc, char **argv)
{
    if (g_strcmp0(g_getenv("WLR_RENDERER"), "pixman") == 0 || g_file_test("/sys/module/nouveau", G_FILE_TEST_EXISTS))
        g_setenv("GSK_RENDERER", "cairo", TRUE);
    else
        if (g_strcmp0(g_getenv("WLR_RENDERER"), "pixman") == 0 || g_file_test("/sys/module/nouveau", G_FILE_TEST_EXISTS))
        g_setenv("GSK_RENDERER", "cairo", TRUE);
    else
        g_setenv("GSK_RENDERER", "gl", FALSE);
    g_setenv("GTK_A11Y", "none", FALSE);
    g_setenv("NO_AT_BRIDGE", "1", TRUE);
    g_setenv("GIO_USE_PORTALS", "0", TRUE);

    GtkApplication *app = gtk_application_new("com.github.blurredpanel",
                                              G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(activate_panel), NULL);
    g_signal_connect(app, "shutdown", G_CALLBACK(on_shutdown), NULL);

    int status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    return status;
}
#endif /* UNIT_TEST */