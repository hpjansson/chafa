/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*- */

/* Copyright (C) 2018-2025 Hans Petter Jansson
 *
 * This file is part of Chafa, a program that shows pictures on text terminals.
 *
 * Chafa is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published
 * by the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Chafa is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with Chafa.  If not, see <http://www.gnu.org/licenses/>. */

#include "config.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>

#include <jpeglib.h>
#include <jerror.h>

#include <chafa.h>
#include "chicle-jpeg-loader.h"
#include "chicle-util.h"

/* ----------------------- *
 * Global macros and types *
 * ----------------------- */

#undef ENABLE_DEBUG

#define BYTES_PER_PIXEL 3
#define ROWSTRIDE_ALIGN 16
#define IMAGE_BUFFER_SIZE_MAX (0xffffffffU >> 2)

#define PAD_TO_N(p, n) (((p) + ((n) - 1)) & ~((unsigned) (n) - 1))
#define ROWSTRIDE_PAD(rowstride) (PAD_TO_N ((rowstride), (ROWSTRIDE_ALIGN)))

struct JpegLoader
{
    ChicleFileMapping *mapping;
    const guint8 *file_data;
    size_t file_data_len;
    gpointer frame_data;
    gint width, height, rowstride;
};

/* ----------------------- *
 * Exif orientation reader *
 * ----------------------- */

static guint16
read_uint16 (const guchar *p, gboolean is_big_endian)
{
    return is_big_endian ?
        ((p [0] << 8) | p [1]) :
        ((p [1] << 8) | p [0]);
}

static guint32
read_uint32 (const guchar *p, gboolean is_big_endian)
{
    return is_big_endian ?
        ((p [0] << 24) | (p [1] << 16) | (p [2] << 8) | p [3]) :
        ((p [3] << 24) | (p [2] << 16) | (p [1] << 8) | p [0]);
}

static ChicleRotationType
read_orientation (JpegLoader *loader)
{
    const guchar *p0, *end;
    size_t len;
    ChicleRotationType rot = CHICLE_ROTATION_NONE;
    gboolean is_big_endian;
    guint n, m, o;

    p0 = loader->file_data;
    len = loader->file_data_len;
    end = p0 + len;

    /* Assume we already checked the JPEG header. Now find the Exif header. */
    p0 += 2;

    for (;;)
    {
        if (p0 + 20 > end)
            goto out;

        /* Get app type */
        if (read_uint16 (p0, TRUE) < 0xffdb)
            goto out;
        p0 += 2;

        /* Get marker length; note length field includes itself */
        n = read_uint16 (p0, TRUE);
        if (n < 2 || p0 + n > end)
            goto out;

        if (!memcmp (p0 + 2, "Exif\0\0", 6))
        {
            p0 += 8;
            break;
        }

        /* Not an Exif marker; skip it */
        p0 += n;
    }

    /* Get byte order */
    m = read_uint16 (p0, TRUE);
    if (m == 0x4949)
        is_big_endian = FALSE;
    else if (m == 0x4d4d)
        is_big_endian = TRUE;
    else
        goto out;

    /* Tag mark */
    if (read_uint16 (p0 + 2, is_big_endian) != 0x002a)
        goto out;

    /* First IFD offset */
    m = read_uint32 (p0 + 4, is_big_endian);
    if (m > 0xffff)
        goto out;
    if (p0 + m + 2 > end)
        goto out;
    if (m + 2 > n)
        goto out;

    /* Number of directory entries in this IFD */
    o = read_uint16 (p0 + m, is_big_endian);
    m += 2;

    for (;;)
    {
        guint16 tagnum;

        if (!o)
            goto out;
        if (p0 + m + 12 > end)
            goto out;
        if (m + 12 > n)
            goto out;

        tagnum = read_uint16 (p0 + m, is_big_endian);
        if (tagnum == 0x0112)
            break;

        o--;
        m += 12;
    }

    m = read_uint16 (p0 + m + 8, is_big_endian);
    if (m > 9)
        goto out;

    rot = m;

out:
    return rot;
}

/* ----------- *
 * JPEG loader *
 * ----------- */

/* --- Memory source --- */

/* libjpeg-turbo can provide jpeg_mem_src (), and usually does. However, we
 * supply our own for strict conformance with libjpeg v6b. */

static void
init_source (G_GNUC_UNUSED j_decompress_ptr cinfo)
{
}

static boolean
fill_input_buffer (j_decompress_ptr cinfo)
{
    static const JOCTET eoi [2] = { 0xff, JPEG_EOI };
    struct jpeg_source_mgr *src = (struct jpeg_source_mgr *) cinfo->src;

    /* The file ends too early. Do like libjpeg's own source managers and insert
     * an end marker, so we can still show the part that's there. */
    WARNMS (cinfo, JWRN_JPEG_EOF);

    src->next_input_byte = eoi;
    src->bytes_in_buffer = sizeof (eoi);
    return TRUE;
}

static void
skip_input_data (j_decompress_ptr cinfo, long num_bytes)
{
    struct jpeg_source_mgr *src = (struct jpeg_source_mgr *) cinfo->src;

    if (num_bytes < 0)
        return;

    num_bytes = MIN ((size_t) num_bytes, src->bytes_in_buffer);

    src->next_input_byte += (size_t) num_bytes;
    src->bytes_in_buffer -= (size_t) num_bytes;
}

static void
term_source (G_GNUC_UNUSED j_decompress_ptr cinfo)
{
}

static void
my_jpeg_mem_src (j_decompress_ptr cinfo, const void *buffer, long nbytes)
{
    struct jpeg_source_mgr *src;

    if (cinfo->src == NULL)
    {
        cinfo->src = (struct jpeg_source_mgr *)
            (*cinfo->mem->alloc_small) ((j_common_ptr) cinfo, JPOOL_PERMANENT,
                                        sizeof (struct jpeg_source_mgr));
    }

    src = (struct jpeg_source_mgr *) cinfo->src;
    src->init_source = init_source;
    src->fill_input_buffer = fill_input_buffer;
    src->skip_input_data = skip_input_data;
    src->resync_to_restart = jpeg_resync_to_restart;  /* Use default method */
    src->term_source = term_source;
    src->bytes_in_buffer = nbytes;
    src->next_input_byte = (const JOCTET *) buffer;
}

/* --- Error handler --- */

struct my_jpeg_error_mgr
{
    struct jpeg_error_mgr jerr;
    jmp_buf setjmp_buffer;
};

static void
my_jpeg_error_exit (j_common_ptr cinfo)
{
    struct my_jpeg_error_mgr *my_jerr = (struct my_jpeg_error_mgr *) cinfo->err;

    longjmp (my_jerr->setjmp_buffer, 1);
}

static void
my_jpeg_output_message (G_GNUC_UNUSED j_common_ptr cinfo)
{
}

/* --- Magic probe --- */

static gboolean
have_any_apptype_magic (ChicleFileMapping *mapping)
{
    guchar magic [4] = { 0xff, 0xd8, 0xff, 0x00 };
    guchar n;

    for (n = 0xe0; n <= 0xef; n++)
    {
        magic [3] = n; /* APPn */
        if (chicle_file_mapping_has_magic (mapping, 0, magic, 4))
            return TRUE;
    }

    magic [3] = 0xdb; /* DQT */
    if (chicle_file_mapping_has_magic (mapping, 0, magic, 4))
        return TRUE;

    magic [3] = 0xfe; /* COM */
    return chicle_file_mapping_has_magic (mapping, 0, magic, 4);
}

/* --- Loader --- */

static JpegLoader *
chicle_jpeg_loader_new (void)
{
    return g_new0 (JpegLoader, 1);
}

static guchar
convert_cmyk_ch_to_rgb (gint k, gint cmy)
{
    gint v = k * cmy + 128;
    v = ((v >> 8) + v) >> 8;
    return (guchar) CLAMP (k - v, 0, 255);
}

static void
convert_cmyk_pixel_to_rgb (const guchar *cmyk, guchar *rgb)
{
    gint c, m, y, k;

    c = cmyk [0];
    m = cmyk [1];
    y = cmyk [2];
    k = cmyk [3];

    rgb [0] = convert_cmyk_ch_to_rgb (k, 255 - c);
    rgb [1] = convert_cmyk_ch_to_rgb (k, 255 - m);
    rgb [2] = convert_cmyk_ch_to_rgb (k, 255 - y);
}

static void
convert_cmyk_row_to_rgb (const guchar *cmyk, guchar *rgb, gint width)
{
    gint i;

    for (i = 0; i < width; i++)
        convert_cmyk_pixel_to_rgb (cmyk + 4 * i, rgb + 3 * i);
}

/* If we're outputting to a much smaller target, use DCT scaling and save a
 * bunch of effort */
static void
select_dct_scaling (struct jpeg_decompress_struct *cinfo,
                    gint target_width, gint target_height)
{
    gdouble ratio;
    guint denom;

    if (target_width < 1 || target_height < 1
        || cinfo->image_width < 1 || cinfo->image_height < 1)
        return;

    /* Use the larger output dimension */
    ratio = MAX (cinfo->image_width / (gdouble) target_width,
                 cinfo->image_height / (gdouble) target_height);

    /* Stick to fractions with libjpeg-turbo fast paths */
    if (ratio >= 8.0)
        denom = 8;
    else if (ratio >= 4.0)
        denom = 4;
    else if (ratio >= 2.0)
        denom = 2;
    else
        return;

    cinfo->scale_num = 1;
    cinfo->scale_denom = denom;
}

JpegLoader *
chicle_jpeg_loader_new_from_mapping (ChicleFileMapping *mapping,
                                     gint target_width, gint target_height)
{
    guint width, height;
    guint rowstride;
    struct jpeg_decompress_struct cinfo = { 0 };
    struct my_jpeg_error_mgr my_jerr;
    JpegLoader * volatile loader = NULL;
    gpointer frame_data = NULL;
    volatile gboolean convert_cmyk_to_rgb = FALSE;
    guchar *cmyk_buf = NULL;
    volatile gboolean have_decompress = FALSE;
    volatile gboolean success = FALSE;

    g_return_val_if_fail (mapping != NULL, NULL);

    /* Check magic */

    if (!have_any_apptype_magic (mapping))
        goto out;

    loader = chicle_jpeg_loader_new ();
    loader->mapping = mapping;

    /* Get file data */

    loader->file_data = chicle_file_mapping_get_data (loader->mapping, &loader->file_data_len);
    if (!loader->file_data)
        goto out;

    /* Prepare to decode */

    cinfo.err = jpeg_std_error ((struct jpeg_error_mgr *) &my_jerr);
    my_jerr.jerr.error_exit = my_jpeg_error_exit;
    my_jerr.jerr.output_message = my_jpeg_output_message;

    if (setjmp (my_jerr.setjmp_buffer))
    {
#ifdef ENABLE_DEBUG
        static gchar jpeg_error_msg [JMSG_LENGTH_MAX];

        (*cinfo.err->format_message) ((j_common_ptr) &cinfo, jpeg_error_msg);
        g_printerr ("JPEG error: %s\n", jpeg_error_msg);
#endif
        goto out;
    }

    jpeg_create_decompress (&cinfo);
    cinfo.mem->max_memory_to_use = IMAGE_BUFFER_SIZE_MAX;
    have_decompress = TRUE;

    my_jpeg_mem_src (&cinfo, loader->file_data, loader->file_data_len);
    (void) jpeg_read_header (&cinfo, TRUE);

    if (cinfo.jpeg_color_space == JCS_CMYK
        || cinfo.jpeg_color_space == JCS_YCCK)
    {
        convert_cmyk_to_rgb = TRUE;
        cinfo.out_color_space = JCS_CMYK;
    }
    else
    {
        cinfo.out_color_space = JCS_RGB;
    }

    cinfo.output_components = 3;

    select_dct_scaling (&cinfo, target_width, target_height);
    jpeg_start_decompress (&cinfo);

    width = cinfo.output_width;
    height = cinfo.output_height;

    if (!chicle_calc_image_buffer_size (width, height, BYTES_PER_PIXEL,
                                        IMAGE_BUFFER_SIZE_MAX, NULL))
        goto out;

    rowstride = ROWSTRIDE_PAD (width * BYTES_PER_PIXEL);
    if (height * rowstride > IMAGE_BUFFER_SIZE_MAX)
        goto out;

    frame_data = g_malloc (height * (guint64) rowstride);

    /* Decoding loop */

    if (convert_cmyk_to_rgb)
        cmyk_buf = g_malloc (width * 4);

    while (cinfo.output_scanline < height)
    {
        guchar *row_data = ((guchar *) frame_data) + cinfo.output_scanline * rowstride;

        if (convert_cmyk_to_rgb)
        {
            if (jpeg_read_scanlines (&cinfo, &cmyk_buf, 1) < 1)
                goto out;

            convert_cmyk_row_to_rgb (cmyk_buf, row_data, width);
        }
        else
        {
            if (jpeg_read_scanlines (&cinfo, &row_data, 1) < 1)
                goto out;
        }
    }

    /* Orientation and cleanup */

    (void) jpeg_finish_decompress (&cinfo);

    chicle_rotate_image (&frame_data, &width, &height, &rowstride, 3,
                         chicle_invert_rotation (read_orientation (loader)));

    loader->frame_data = frame_data;
    loader->width = (gint) width;
    loader->height = (gint) height;
    loader->rowstride = (gint) rowstride;

    success = TRUE;

out:
    g_free (cmyk_buf);

    if (have_decompress)
        jpeg_destroy_decompress (&cinfo);

    if (!success)
    {
        if (frame_data)
            g_free (frame_data);

        if (loader)
        {
            g_free (loader);
            loader = NULL;
        }
    }

    return loader;
}

void
chicle_jpeg_loader_destroy (JpegLoader *loader)
{
    if (loader->mapping)
        chicle_file_mapping_destroy (loader->mapping);

    if (loader->frame_data)
        free (loader->frame_data);

    g_free (loader);
}

gboolean
chicle_jpeg_loader_get_is_animation (JpegLoader *loader)
{
    g_return_val_if_fail (loader != NULL, 0);

    return FALSE;
}

gconstpointer
chicle_jpeg_loader_get_frame_data (JpegLoader *loader,
                                   ChafaPixelType *pixel_type_out,
                                   gint *width_out,
                                   gint *height_out,
                                   gint *rowstride_out)
{
    g_return_val_if_fail (loader != NULL, NULL);

    if (pixel_type_out)
        *pixel_type_out = CHAFA_PIXEL_RGB8;
    if (width_out)
        *width_out = loader->width;
    if (height_out)
        *height_out = loader->height;
    if (rowstride_out)
        *rowstride_out = loader->rowstride;

    return loader->frame_data;
}

gint
chicle_jpeg_loader_get_frame_delay (JpegLoader *loader)
{
    g_return_val_if_fail (loader != NULL, 0);

    return 0;
}

void
chicle_jpeg_loader_goto_first_frame (JpegLoader *loader)
{
    g_return_if_fail (loader != NULL);
}

gboolean
chicle_jpeg_loader_goto_next_frame (JpegLoader *loader)
{
    g_return_val_if_fail (loader != NULL, FALSE);

    return FALSE;
}
