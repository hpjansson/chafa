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
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>

#include <tiffio.h>

#include <chafa.h>
#include "chicle-tiff-loader.h"
#include "chicle-util.h"

/* ----------------------- *
 * Global macros and types *
 * ----------------------- */

#define BYTES_PER_PIXEL 4
#define IMAGE_BUFFER_SIZE_MAX (0xffffffffU >> 2)

/* TIFFReadRGBAImage() produces native-endian ABGR words with R in the low
 * byte, which is RGBA in memory on little-endian hosts and ABGR on
 * big-endian ones. */
#if G_BYTE_ORDER == G_BIG_ENDIAN
# define PIXEL_TYPE_PREMULTIPLIED CHAFA_PIXEL_ABGR8_PREMULTIPLIED
# define PIXEL_TYPE_UNASSOCIATED CHAFA_PIXEL_ABGR8_UNASSOCIATED
#else
# define PIXEL_TYPE_PREMULTIPLIED CHAFA_PIXEL_RGBA8_PREMULTIPLIED
# define PIXEL_TYPE_UNASSOCIATED CHAFA_PIXEL_RGBA8_UNASSOCIATED
#endif

struct ChicleTiffLoader
{
    ChicleFileMapping *mapping;
    const guint8 *file_data;
    size_t file_data_len;
    gpointer frame_data;
    guint width, height;
    guint rowstride;
    ChafaPixelType pixel_type;

    toff_t file_pos;
};

/* ----------- *
 * TIFF loader *
 * ----------- */

/* --- Memory source --- */

static tsize_t
my_tiff_read (thandle_t obj, tdata_t buffer, tsize_t size)
{
    ChicleTiffLoader *loader = (ChicleTiffLoader *) obj;

    size = CLAMP (size, 0, (tsize_t) loader->file_data_len - (tsize_t) loader->file_pos);
    memcpy (buffer, loader->file_data + loader->file_pos, size);
    loader->file_pos += size;

    return size;
}

static tsize_t
my_tiff_write (G_GNUC_UNUSED thandle_t obj, G_GNUC_UNUSED tdata_t buffer, G_GNUC_UNUSED tsize_t size)
{
    return 0;
}

static int
my_tiff_close (G_GNUC_UNUSED thandle_t obj)
{
    return 0;
}

static toff_t
my_tiff_seek (thandle_t obj, toff_t pos, int whence)
{
    ChicleTiffLoader *loader = (ChicleTiffLoader *) obj;

    if (whence == SEEK_SET)
    {
        loader->file_pos = pos;
    }
    else if (whence == SEEK_CUR)
    {
        /* Since toff_t is unsigned, we can't seek backwards */
        loader->file_pos += pos;
    }
    else /* whence == SEEK_END */
    {
        /* Since toff_t is unsigned, this is all we can do */
        loader->file_pos = loader->file_data_len;
    }

    loader->file_pos = MIN (loader->file_pos, loader->file_data_len);
    return loader->file_pos;
}

static toff_t
my_tiff_size (thandle_t obj)
{
    ChicleTiffLoader *loader = (ChicleTiffLoader *) obj;

    return loader->file_data_len;
}

static int
my_tiff_map (thandle_t obj, void **base, toff_t *len)
{
    ChicleTiffLoader *loader = (ChicleTiffLoader *) obj;

    /* When the TIFFMap delegate is non-NULL, libtiff will use it preferentially.
     *
     * Our map is read-only, while base points to non-const. Fingers crossed
     * libtiff doesn't actually try to write to it during read operations.
     *
     * The int cast prevents a warning from -Wcast-qual. */

    *base = (void *)(intptr_t) loader->file_data;
    *len = loader->file_data_len;
    return 1;
}

static void
my_tiff_unmap (G_GNUC_UNUSED thandle_t obj, G_GNUC_UNUSED void *base, G_GNUC_UNUSED toff_t len)
{
}

/* --- Error handlers --- */

static void
my_tiff_error_handler (G_GNUC_UNUSED const char *module, G_GNUC_UNUSED const char *format, G_GNUC_UNUSED va_list ap)
{
}

static void
my_tiff_warning_handler (G_GNUC_UNUSED const char *module, G_GNUC_UNUSED const char *format, G_GNUC_UNUSED va_list ap)
{
}

/* --- Loader --- */

#define STDTIFF_HEADER_VERSION 42
#define BIGTIFF_HEADER_VERSION 43

static gboolean
have_tiff_magic (ChicleFileMapping *mapping, gchar tiff_version)
{
    gchar magic_le [4] = { 'I', 'I', 0, 0 };
    gchar magic_be [4] = { 'M', 'M', 0, 0 };

    magic_le [2] = tiff_version;
    magic_be [3] = tiff_version;

    return chicle_file_mapping_has_magic (mapping, 0, magic_le, 4)
        || chicle_file_mapping_has_magic (mapping, 0, magic_be, 4);
}

static ChicleTiffLoader *
chicle_tiff_loader_new (void)
{
    return g_new0 (ChicleTiffLoader, 1);
}

ChicleTiffLoader *
chicle_tiff_loader_new_from_mapping (ChicleFileMapping *mapping)
{
    ChicleTiffLoader *loader = NULL;
    gboolean success = FALSE;
    gpointer frame_data = NULL;
    gsize frame_size;
    TIFF *tiff = NULL;
    uint16_t samples_per_pixel;
    uint16_t orientation;
    uint32_t width, height;

    g_return_val_if_fail (mapping != NULL, NULL);

    if (!(have_tiff_magic (mapping, STDTIFF_HEADER_VERSION)
          || have_tiff_magic (mapping, BIGTIFF_HEADER_VERSION)))
        goto out;

    loader = chicle_tiff_loader_new ();
    loader->mapping = mapping;

    /* Get file data */

    loader->file_data = chicle_file_mapping_get_data (loader->mapping, &loader->file_data_len);
    if (!loader->file_data)
        goto out;

    /* Prepare to decode */

    TIFFSetErrorHandler (my_tiff_error_handler);
    TIFFSetWarningHandler (my_tiff_warning_handler);

    tiff = TIFFClientOpen ("Memory", "r", (thandle_t) loader,
                           my_tiff_read, my_tiff_write, my_tiff_seek, my_tiff_close,
                           my_tiff_size, my_tiff_map, my_tiff_unmap);
    if (!tiff)
        goto out;

    if (!TIFFGetField (tiff, TIFFTAG_IMAGEWIDTH, &width))
        goto out;
    if (!TIFFGetField (tiff, TIFFTAG_IMAGELENGTH, &height))
        goto out;

    /* Bilevel, grayscale and palette images may leave this field out, which
     * means there's one sample per pixel. */
    TIFFGetFieldDefaulted (tiff, TIFFTAG_SAMPLESPERPIXEL, &samples_per_pixel);

    if (!chicle_calc_image_buffer_size (width, height, BYTES_PER_PIXEL,
                                        IMAGE_BUFFER_SIZE_MAX, &frame_size))
        goto out;

    /* An opaque image with unassociated alpha set to 0xff is equivalent to
     * premultiplied alpha. This will speed up resampling later on.
     *
     * For an opaque image, samples_per_pixel will typically be 1 or 3. Other
     * values may indicate there's an alpha channel. libtiff premultiplies
     * unassociated alpha for us, except in interleaved grayscale images. If
     * the EXTRASAMPLES field doesn't specify the kind of alpha, libtiff leaves
     * the colors alone, and we fail safe to unassociated alpha. */

    loader->pixel_type = PIXEL_TYPE_PREMULTIPLIED;

    if (samples_per_pixel == 2 || samples_per_pixel >= 4)
    {
        const uint16_t *extra_samples = NULL;
        uint16_t n_extra_samples = 0;
        uint16_t planar_config;

        TIFFGetFieldDefaulted (tiff, TIFFTAG_PLANARCONFIG, &planar_config);

        if (TIFFGetField (tiff, TIFFTAG_EXTRASAMPLES, &n_extra_samples, &extra_samples)
            && n_extra_samples >= 1 && extra_samples
            && (extra_samples [0] == EXTRASAMPLE_UNSPECIFIED
                || (extra_samples [0] == EXTRASAMPLE_UNASSALPHA
                    && samples_per_pixel == 2 && planar_config == PLANARCONFIG_CONTIG)))
            loader->pixel_type = PIXEL_TYPE_UNASSOCIATED;
    }

    frame_data = g_try_malloc (frame_size);
    if (!frame_data)
        goto out;

    /* Decode the image the way it is stored */

    TIFFGetFieldDefaulted (tiff, TIFFTAG_ORIENTATION, &orientation);

    if (!TIFFReadRGBAImageOriented (tiff, width, height, (uint32_t *) frame_data, orientation, 0))
        goto out;

    /* Finish up. libtiff can mirror images, but it can't turn them on their
     * side, so we have to apply the orientation ourselves. */

    loader->width = width;
    loader->height = height;
    loader->rowstride = width * BYTES_PER_PIXEL;
    loader->frame_data = frame_data;

    chicle_rotate_image (&loader->frame_data, &loader->width, &loader->height,
                         &loader->rowstride, BYTES_PER_PIXEL,
                         chicle_invert_rotation ((ChicleRotationType) orientation));

    success = TRUE;

out:
    if (tiff)
        TIFFClose (tiff);

    if (!success)
    {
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
chicle_tiff_loader_destroy (ChicleTiffLoader *loader)
{
    if (loader->mapping)
        chicle_file_mapping_destroy (loader->mapping);

    g_free (loader->frame_data);
    g_free (loader);
}

gboolean
chicle_tiff_loader_get_is_animation (ChicleTiffLoader *loader)
{
    g_return_val_if_fail (loader != NULL, 0);

    return FALSE;
}

gconstpointer
chicle_tiff_loader_get_frame_data (ChicleTiffLoader *loader,
                                   ChafaPixelType *pixel_type_out,
                                   gint *width_out,
                                   gint *height_out,
                                   gint *rowstride_out)
{
    g_return_val_if_fail (loader != NULL, NULL);

    if (pixel_type_out)
        *pixel_type_out = loader->pixel_type;
    if (width_out)
        *width_out = loader->width;
    if (height_out)
        *height_out = loader->height;
    if (rowstride_out)
        *rowstride_out = loader->rowstride;

    return loader->frame_data;
}

gint
chicle_tiff_loader_get_frame_delay (ChicleTiffLoader *loader)
{
    g_return_val_if_fail (loader != NULL, 0);

    return 0;
}

void
chicle_tiff_loader_goto_first_frame (ChicleTiffLoader *loader)
{
    g_return_if_fail (loader != NULL);
}

gboolean
chicle_tiff_loader_goto_next_frame (ChicleTiffLoader *loader)
{
    g_return_val_if_fail (loader != NULL, FALSE);

    return FALSE;
}
