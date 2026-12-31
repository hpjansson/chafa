#include "config.h"

#include <chafa.h>
#include <stdio.h>

static void
dump_char_buf (const gunichar *char_buf, gint width, gint height)
{
    gint x, y;
    gchar *row, *p;

    row = g_malloc (width * 6 + 1);

    for (y = 0; y < height; y++)
    {
        p = row;

        for (x = 0; x < width; x++)
        {
            gint len;

            len = g_unichar_to_utf8 (char_buf [(y * width) + x], p);
            g_assert (len > 0);
            p += len;
        }

        *(p++) = '\n';
        fwrite (row, sizeof (gchar), p - row, stdout);
    }

    g_free (row);
}

static gunichar *
extract_char_buf (ChafaCanvas *canvas, gint width, gint height)
{
    gunichar *char_buf;
    gint x, y;

    char_buf = g_malloc (width * height * sizeof (gunichar));

    for (y = 0; y < height; y++)
    {
        for (x = 0; x < width; x++)
        {
            char_buf [(y * width) + x] = chafa_canvas_get_char_at (canvas, x, y);
        }
    }

    return char_buf;
}

static gboolean
validate_char_buf (gunichar *char_buf, gint width, gint height,
                   gunichar expected_char)
{
    gint x, y;

    for (y = 0; y < height; y++)
    {
        for (x = 0; x < width; x++)
        {
            if (char_buf [(y * width) + x] != expected_char)
                return FALSE;
        }
    }

    return TRUE;
}

static gboolean
test_color_char (ChafaCanvas *canvas, ChafaPixelType pixel_type,
                 const guint8 *pixel, gunichar expected_char)
{
    gint width, height;
    gunichar *char_buf;
    gboolean result;

    chafa_canvas_config_get_geometry (chafa_canvas_peek_config (canvas),
                                      &width, &height);
    g_assert (width > 0);
    g_assert (height > 0);

    chafa_canvas_draw_all_pixels (canvas,
                                  pixel_type,
                                  pixel,
                                  1, 1, 4);
    char_buf = extract_char_buf (canvas, width, height);

    result = validate_char_buf (char_buf, width, height, expected_char);

    if (!result)
    {
        g_print ("Unexpected canvas buffer (%dx%d, want '%c', ptype %d):\n",
                 width, height,
                 (gchar) expected_char,
                 pixel_type);
        dump_char_buf (char_buf, width, height);
    }

    g_free (char_buf);
    return result;
}

static gboolean
symbols_fgbg_test_bw_canvas (ChafaCanvas *canvas, gchar black_char, gchar white_char)
{
    const guint8 black_pixel_rgba8 [4] = { 0x00, 0x00, 0x00, 0xff };
    const guint8 black_pixel_argb8 [4] = { 0xff, 0x00, 0x00, 0x00 };
    const guint8 white_pixel [4] = { 0xff, 0xff, 0xff, 0xff };
    gboolean result = TRUE;

    result &= test_color_char (canvas,
                               CHAFA_PIXEL_RGBA8_UNASSOCIATED,
                               black_pixel_rgba8,
                               black_char);
    result &= test_color_char (canvas,
                               CHAFA_PIXEL_ARGB8_UNASSOCIATED,
                               black_pixel_argb8,
                               black_char);
    result &= test_color_char (canvas,
                               CHAFA_PIXEL_RGBA8_PREMULTIPLIED,
                               black_pixel_rgba8,
                               black_char);
    result &= test_color_char (canvas,
                               CHAFA_PIXEL_ARGB8_PREMULTIPLIED,
                               black_pixel_argb8,
                               black_char);
    result &= test_color_char (canvas,
                               CHAFA_PIXEL_RGB8,
                               black_pixel_rgba8,
                               black_char);
    result &= test_color_char (canvas,
                               CHAFA_PIXEL_RGBA8_UNASSOCIATED,
                               white_pixel,
                               white_char);
    result &= test_color_char (canvas,
                               CHAFA_PIXEL_RGBA8_PREMULTIPLIED,
                               white_pixel,
                               white_char);
    result &= test_color_char (canvas,
                               CHAFA_PIXEL_BGR8,
                               white_pixel,
                               white_char);

    return result;
}

static gboolean
symbols_fgbg_test_bw_params (ChafaCanvasMode canvas_mode, gboolean fg_only,
                             gint width, gint height,
                             const gchar *selectors, gchar black_char, gchar white_char,
                             gfloat work_factor)
{
    ChafaSymbolMap *symbol_map;
    ChafaCanvasConfig *config;
    ChafaCanvas *canvas, *canvas2;
    gboolean result;

    symbol_map = chafa_symbol_map_new ();
    chafa_symbol_map_apply_selectors (symbol_map, selectors, NULL);

    config = chafa_canvas_config_new ();
    chafa_canvas_config_set_canvas_mode (config, canvas_mode);
    chafa_canvas_config_set_symbol_map (config, symbol_map);
    chafa_canvas_config_set_geometry (config, width, height);
    chafa_canvas_config_set_fg_only_enabled (config, fg_only);
    chafa_canvas_config_set_work_factor (config, work_factor);

    canvas = chafa_canvas_new (config);
    result = symbols_fgbg_test_bw_canvas (canvas, black_char, white_char);

    canvas2 = chafa_canvas_new_similar (canvas);
    chafa_canvas_unref (canvas);
    result |= symbols_fgbg_test_bw_canvas (canvas2, black_char, white_char);
    chafa_canvas_unref (canvas2);

    chafa_canvas_config_unref (config);
    chafa_symbol_map_unref (symbol_map);
    return result;
}

static void
symbols_fgbg_test (void)
{
    gboolean result = TRUE;

    result &= symbols_fgbg_test_bw_params (CHAFA_CANVAS_MODE_FGBG_BGFG, TRUE,
                                           10, 10, "[ a]", ' ', 'a', 0.5f);
    result &= symbols_fgbg_test_bw_params (CHAFA_CANVAS_MODE_FGBG_BGFG, TRUE,
                                           17, 17, "[ .]", ' ', '.', 0.2f);
    result &= symbols_fgbg_test_bw_params (CHAFA_CANVAS_MODE_FGBG_BGFG, TRUE,
                                           1, 1, "[.Q]", '.', 'Q', 0.8f);
    result &= symbols_fgbg_test_bw_params (CHAFA_CANVAS_MODE_FGBG, FALSE,
                                           10, 10, "[ ']", ' ', '\'', 1.0f);
    result &= symbols_fgbg_test_bw_params (CHAFA_CANVAS_MODE_FGBG, TRUE,
                                           23, 23, "[ .]", ' ', '.', 0.05f);
    result &= symbols_fgbg_test_bw_params (CHAFA_CANVAS_MODE_FGBG, FALSE,
                                           3, 3, "[ /]", ' ', '/', 0.2f);
    result &= symbols_fgbg_test_bw_params (CHAFA_CANVAS_MODE_FGBG_BGFG, TRUE,
                                           41, 41, "[ .Q]", ' ', 'Q', 0.5f);
    result &= symbols_fgbg_test_bw_params (CHAFA_CANVAS_MODE_FGBG_BGFG, TRUE,
                                           100, 100, "[ a]", ' ', 'a', 0.2f);

    g_assert (result == TRUE);
}

static void
symbols_fgbg_test_st (void)
{
    chafa_set_n_threads (1);
    symbols_fgbg_test ();
    chafa_set_n_threads (-1);
}

static void
symbols_fgbg_test_mt (void)
{
    chafa_set_n_threads (-1);
    symbols_fgbg_test ();
}

/* Colors must round-trip to specified FG/BG colors in FG/BG modes */
static void
colors_fgbg_test (void)
{
    const guint32 fg_rgb = 0xff0000;  /* Red  */
    const guint32 bg_rgb = 0x0000ff;  /* Blue */
    const guint8 src_pixels [4] = { 0x80, 0x80, 0x80, 0xff };  /* Gray */
    ChafaCanvasMode modes [] =
    {
        CHAFA_CANVAS_MODE_FGBG,
        CHAFA_CANVAS_MODE_FGBG_BGFG
    };
    guint i;

    for (i = 0; i < G_N_ELEMENTS (modes); i++)
    {
        ChafaCanvasConfig *config = chafa_canvas_config_new ();
        ChafaCanvas *canvas;
        gint x, y;

        chafa_canvas_config_set_canvas_mode (config, modes [i]);
        chafa_canvas_config_set_geometry (config, 4, 4);
        chafa_canvas_config_set_fg_color (config, fg_rgb);
        chafa_canvas_config_set_bg_color (config, bg_rgb);

        canvas = chafa_canvas_new (config);
        chafa_canvas_draw_all_pixels (canvas,
                                      CHAFA_PIXEL_RGBA8_UNASSOCIATED,
                                      src_pixels,
                                      1, 1, 4);

        for (y = 0; y < 4; y++)
        {
            for (x = 0; x < 4; x++)
            {
                gint fg = -2, bg = -2;

                chafa_canvas_get_colors_at (canvas, x, y, &fg, &bg);

                g_assert_true (fg == -1
                               || fg == (gint) fg_rgb
                               || fg == (gint) bg_rgb);
                g_assert_true (bg == -1
                               || bg == (gint) fg_rgb
                               || bg == (gint) bg_rgb);
            }
        }

        chafa_canvas_unref (canvas);
        chafa_canvas_config_unref (config);
    }
}

static void
solid_fill_fgbg_test (void)
{
    static const struct
    {
        guint32 dark, light;
        guint8 gray;
        guint32 expected;
    }
    cases [] =
    {
        { 0x000000, 0xffffff,   0, 0x000000 },
        { 0x000000, 0xffffff, 125, 0x000000 },
        { 0x000000, 0xffffff, 127, 0x000000 },
        { 0x000000, 0xffffff, 128, 0xffffff },
        { 0x000000, 0xffffff, 129, 0xffffff },
        { 0x000000, 0xffffff, 255, 0xffffff },
        { 0x000000, 0xc8c8c8, 100, 0x000000 }
    };
    ChafaSymbolMap *symbols = chafa_symbol_map_new ();
    ChafaCanvasConfig *config = chafa_canvas_config_new ();
    guint i;

    g_assert_true (chafa_symbol_map_apply_selectors (symbols, "[ \xe2\x96\x88]", NULL));
    chafa_canvas_config_set_canvas_mode (config, CHAFA_CANVAS_MODE_FGBG_BGFG);
    chafa_canvas_config_set_symbol_map (config, symbols);
    chafa_canvas_config_set_fill_symbol_map (config, symbols);
    chafa_canvas_config_set_geometry (config, 1, 1);
    chafa_canvas_config_set_preprocessing_enabled (config, FALSE);

    for (i = 0; i < G_N_ELEMENTS (cases); i++)
    {
        guint8 gray = cases [i].gray;
        const guint8 pixel [3] = { gray, gray, gray };
        gint inverted;

        for (inverted = 0; inverted <= 1; inverted++)
        {
            guint32 fg_rgb = inverted ? cases [i].dark : cases [i].light;
            guint32 bg_rgb = inverted ? cases [i].light : cases [i].dark;
            ChafaCanvas *canvas;
            gunichar symbol;
            gint fg, bg, visible;

            chafa_canvas_config_set_fg_color (config, fg_rgb);
            chafa_canvas_config_set_bg_color (config, bg_rgb);
            canvas = chafa_canvas_new (config);
            chafa_canvas_draw_all_pixels (canvas, CHAFA_PIXEL_RGB8, pixel, 1, 1, 3);

            symbol = chafa_canvas_get_char_at (canvas, 0, 0);
            g_assert_true (symbol == ' ' || symbol == 0x2588);
            chafa_canvas_get_colors_at (canvas, 0, 0, &fg, &bg);
            visible = symbol == ' ' ? bg : fg;
            g_test_message ("gray=%u, fg=0x%06x, bg=0x%06x", (guint) gray, fg_rgb, bg_rgb);
            g_assert_cmphex (visible < 0 ? bg_rgb : (guint32) visible, ==, cases [i].expected);

            chafa_canvas_unref (canvas);
        }
    }

    chafa_canvas_config_unref (config);
    chafa_symbol_map_unref (symbols);
}

static void
list_symbols_test (void)
{
    ChafaSymbolMap *map = chafa_symbol_map_new ();
    gunichar *symbols;

    /* A wide symbol, overlapping selectors and an excluded symbol. */
    g_assert_true (chafa_symbol_map_apply_selectors (map, "u3042,[CABA]-[B]", NULL));
    symbols = chafa_symbol_map_get_symbols (map);
    g_assert_cmpuint (symbols [0], ==, 'A');
    g_assert_cmpuint (symbols [1], ==, 'C');
    g_assert_cmpuint (symbols [2], ==, 0x3042);
    g_assert_cmpuint (symbols [3], ==, 0);
    g_free (symbols);

    chafa_symbol_map_set_allow_builtin_glyphs (map, FALSE);
    symbols = chafa_symbol_map_get_symbols (map);
    g_assert_cmpuint (symbols [0], ==, 0);
    g_free (symbols);
    chafa_symbol_map_unref (map);
}

int
main (int argc, char *argv [])
{
    g_test_init (&argc, &argv, NULL);

    g_test_add_func ("/canvas/symbols/list", list_symbols_test);
    g_test_add_func ("/canvas/symbols/fgbg/st", symbols_fgbg_test_st);
    g_test_add_func ("/canvas/symbols/fgbg/mt", symbols_fgbg_test_mt);
    g_test_add_func ("/canvas/colors/fgbg", colors_fgbg_test);
    g_test_add_func ("/canvas/colors/solid-fill-fgbg", solid_fill_fgbg_test);

    return g_test_run ();
}
