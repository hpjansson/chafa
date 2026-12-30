#include "config.h"

#include <stdio.h>
#include <glib.h>
#include <glib/gstdio.h>

#include "chicle-file-mapping.h"

static void
file_mapping_test_snapshot (void)
{
    ChicleFileMapping *first, *second;
    GError *error = NULL;
    g_autofree gchar *dir = g_dir_make_tmp ("chafa-file-mapping-XXXXXX", &error);
    g_autofree gchar *path = NULL;
    FILE *stream;
    gconstpointer data;
    gsize length;

    g_assert_no_error (error);
    path = g_build_filename (dir, "frame", NULL);
    g_assert_true (g_file_set_contents (path, "old", 3, &error));
    g_assert_no_error (error);

    first = chicle_file_mapping_new (path);
    chicle_file_mapping_set_snapshot (first, TRUE);
    g_assert_true (chicle_file_mapping_open_now (first, &error));
    g_assert_no_error (error);

    /* Update the existing file, not just its directory entry. */
    stream = g_fopen (path, "r+b");
    g_assert_nonnull (stream);
    g_assert_cmpuint (fwrite ("new", 1, 3, stream), ==, 3);
    g_assert_cmpint (fclose (stream), ==, 0);

    g_assert_true (chicle_file_mapping_has_magic (first, 0, "old", 3));
    data = chicle_file_mapping_get_data (first, &length);
    g_assert_nonnull (data);
    g_assert_cmpmem (data, length, "old", 3);

    second = chicle_file_mapping_new (path);
    chicle_file_mapping_set_snapshot (second, TRUE);
    g_assert_true (chicle_file_mapping_open_now (second, &error));
    g_assert_no_error (error);
    data = chicle_file_mapping_get_data (second, &length);
    g_assert_nonnull (data);
    g_assert_cmpmem (data, length, "new", 3);

    chicle_file_mapping_destroy (second);
    chicle_file_mapping_destroy (first);
    g_assert_cmpint (g_unlink (path), ==, 0);
    g_assert_cmpint (g_rmdir (dir), ==, 0);
}

int
main (int argc, char *argv [])
{
    g_test_init (&argc, &argv, NULL);
    g_test_add_func ("/file-mapping/snapshot", file_mapping_test_snapshot);
    return g_test_run ();
}
