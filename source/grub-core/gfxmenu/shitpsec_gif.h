#ifndef SHITPSEC_GIF_H
#define SHITPSEC_GIF_H

#define SP_GIF_MAX_FRAMES 120
#define SP_GIF_SIDE 180
#define SP_GIF_BYTES (SP_GIF_SIDE * SP_GIF_SIDE * 4)

typedef struct
{
  unsigned char *data;
  unsigned size, pos;
} sp_stream;

typedef struct
{
  unsigned count;
  unsigned duration;
  unsigned delay[SP_GIF_MAX_FRAMES];
  unsigned char *frame[SP_GIF_MAX_FRAMES];
} sp_gif;

static int
sg_byte (sp_stream *s)
{
  if (s->pos >= s->size)
    return -1;
  return s->data[s->pos++];
}

static int
sg_word (sp_stream *s)
{
  int a = sg_byte (s);
  int b = sg_byte (s);
  if (a < 0 || b < 0)
    return -1;
  return a | (b << 8);
}

static int
sg_skip (sp_stream *s)
{
  int n;
  while ((n = sg_byte (s)) > 0)
    {
      if ((unsigned) n > s->size - s->pos)
        return 0;
      s->pos += n;
    }
  return n == 0;
}

static int
sg_palette (sp_stream *s, unsigned char *p, unsigned n)
{
  if (n * 3 > s->size - s->pos)
    return 0;
  grub_memcpy (p, s->data + s->pos, n * 3);
  s->pos += n * 3;
  return 1;
}

static void
sg_free (sp_gif *g)
{
  unsigned i;
  if (!g)
    return;
  for (i = 0; i < g->count; i++)
    grub_free (g->frame[i]);
  grub_free (g);
}

/* Decode a GIF LZW image into bounded palette indices. */
static int
sg_lzw (const unsigned char *src, unsigned len,
        unsigned char *out, unsigned capacity, int minimum)
{
  unsigned short prefix[4096];
  unsigned char suffix[4096], stack[4096];

  unsigned clear, end, next, bits;
  unsigned pos = 0, bit = 0, written = 0;
  int old = -1;
  unsigned first = 0;

  if (minimum < 2 || minimum > 8)
    return 0;

  clear = 1U << minimum;
  end = clear + 1;
  next = end + 1;
  bits = minimum + 1;

  while (bit + bits <= len * 8)
    {
      unsigned code = 0, i, cur, top = 0;

      for (i = 0; i < bits; i++)
        {
          pos = bit + i;
          code |= ((src[pos / 8] >> (pos % 8)) & 1U) << i;
        }

      bit += bits;

      if (code == clear)
        {
          next = end + 1;
          bits = minimum + 1;
          old = -1;
          continue;
        }

      if (code == end)
        return written == capacity;

      if (code > next || code >= 4096)
        return 0;

      cur = code;

      if (cur == next)
        {
          if (old < 0)
            return 0;
          stack[top++] = first;
          cur = old;
        }

      while (cur >= clear)
        {
          if (cur <= end || cur >= next || top >= 4095)
            return 0;
          stack[top++] = suffix[cur];
          cur = prefix[cur];
        }

      first = cur;
      stack[top++] = first;

      while (top)
        {
          if (written >= capacity)
            return 0;
          out[written++] = stack[--top];
        }

      if (old >= 0 && next < 4096)
        {
          prefix[next] = old;
          suffix[next] = first;
          next++;

          if (next == (1U << bits) && bits < 12)
            bits++;
        }

      old = code;
    }

  return 0;
}

static sp_gif *
sg_load (const char *path)
{
  grub_file_t f;
  sp_stream s = {0, 0, 0};
  sp_gif *g = 0;
  unsigned char global[768], local[768];
  unsigned char *canvas = 0, *saved = 0;
  unsigned char *indices = 0, *compressed = 0;
  int w, h, packed, marker;
  int transparent = -1, disposal = 0;
  unsigned delay = 100, global_count = 0;
  unsigned decoded_pixels = 0;

  grub_off_t size;

  f = grub_file_open (path, GRUB_FILE_TYPE_CONFIG);
  if (!f)
    return 0;

  size = grub_file_size (f);

  if (size < 13 || size > 4 * 1024 * 1024)
    {
      grub_file_close (f);
      return 0;
    }

  s.size = size;
  s.data = grub_malloc (s.size);

  if (!s.data)
    {
      grub_file_close (f);
      return 0;
    }

  if (grub_file_read (f, s.data, s.size)
      != (grub_ssize_t) s.size)
    {
      grub_file_close (f);
      goto fail;
    }

  grub_file_close (f);

  if (grub_memcmp (s.data, "GIF87a", 6) &&
      grub_memcmp (s.data, "GIF89a", 6))
    goto fail;

  s.pos = 6;
  w = sg_word (&s);
  h = sg_word (&s);
  packed = sg_byte (&s);

  if (w < 1 || h < 1 || w > 512 || h > 512 || packed < 0)
    goto fail;

  sg_byte (&s);
  sg_byte (&s);

  if (packed & 128)
    {
      global_count = 2U << (packed & 7);
      if (!sg_palette (&s, global, global_count))
        goto fail;
    }

  g = grub_zalloc (sizeof (*g));
  canvas = grub_zalloc (w * h * 4);
  saved = grub_malloc (w * h * 4);
  indices = grub_malloc (w * h);
  compressed = grub_malloc (s.size);

  if (!g || !canvas || !saved || !indices || !compressed)
    goto fail;

  while ((marker = sg_byte (&s)) >= 0)
    {
      if (marker == 0x3b)
        {
          if (!g->count)
            goto fail;
          goto success;
        }

      if (marker == 0x21)
        {
          int label = sg_byte (&s);

          if (label == 0xf9)
            {
              int p, d, t;

              if (sg_byte (&s) != 4)
                goto fail;

              p = sg_byte (&s);
              d = sg_word (&s);
              t = sg_byte (&s);

              if (p < 0 || d < 0 || t < 0 || sg_byte (&s) != 0)
                goto fail;

              disposal = (p >> 2) & 7;
              transparent = (p & 1) ? t : -1;
              delay = d ? d * 10 : 100;

              if (delay < 20)
                delay = 20;
            }
          else if (!sg_skip (&s))
            goto fail;

          continue;
        }

      if (marker == 0x2c)
        {
          int x = sg_word (&s);
          int y = sg_word (&s);
          int iw = sg_word (&s);
          int ih = sg_word (&s);
          int flags = sg_byte (&s);
          int minimum, n;
          unsigned used = 0, row, col, k = 0;
          unsigned palette_count = global_count;
          unsigned char *palette = global;
          unsigned char *dst;

          if (x < 0 || y < 0 || iw < 1 || ih < 1 ||
              flags < 0 || x + iw > w || y + ih > h)
            goto fail;

          if (g->count >= SP_GIF_MAX_FRAMES)
            goto fail;

          /* Limit total GIF decoding workload. */
          if ((unsigned)(iw * ih) >
              16777216U - decoded_pixels)
            goto fail;

          decoded_pixels += (unsigned)(iw * ih);

          /* Reject undefined disposal methods. */
          if (disposal > 3)
            goto fail;


          if (flags & 128)
            {
              palette_count = 2U << (flags & 7);
              if (!sg_palette (&s, local, palette_count))
                goto fail;
              palette = local;
            }

          if (!palette_count)
            goto fail;

          minimum = sg_byte (&s);

          while ((n = sg_byte (&s)) > 0)
            {
              if ((unsigned)n > s.size - s.pos ||
                  (unsigned)n > s.size - used)
                goto fail;

              grub_memcpy (compressed + used, s.data + s.pos, n);
              used += n;
              s.pos += n;
            }

          if (n < 0 || !sg_lzw (compressed, used, indices,
                               iw * ih, minimum))
            goto fail;

          if (disposal == 3)
            grub_memcpy (saved, canvas, w * h * 4);

          {
            unsigned pass;
            unsigned starts[4] = {0, 4, 2, 1};
            unsigned steps[4] = {8, 8, 4, 2};
            unsigned passes = (flags & 64) ? 4 : 1;

            for (pass = 0; pass < passes; pass++)
              for (row = (flags & 64) ? starts[pass] : 0;
                   row < (unsigned)ih;
                   row += (flags & 64) ? steps[pass] : 1)
                for (col = 0; col < (unsigned)iw; col++)
                  {
                    unsigned c = indices[k++];
                    unsigned off = ((y + row) * w + x + col) * 4;

                    if ((int)c == transparent)
                      continue;

                    if (c >= palette_count)
                      goto fail;

                    canvas[off] = palette[c * 3];
                    canvas[off + 1] = palette[c * 3 + 1];
                    canvas[off + 2] = palette[c * 3 + 2];
                    canvas[off + 3] = 255;
                  }
          }

          dst = grub_zalloc (SP_GIF_BYTES);

          if (!dst)
            goto fail;

          /* Preserve aspect ratio inside a 180x180 canvas. */
          {
            unsigned dw = SP_GIF_SIDE, dh = SP_GIF_SIDE;
            unsigned ox, oy;

            if (w > h)
              dh = SP_GIF_SIDE * h / w;
            else
              dw = SP_GIF_SIDE * w / h;

            if (!dw) dw = 1;
            if (!dh) dh = 1;

            ox = (SP_GIF_SIDE - dw) / 2;
            oy = (SP_GIF_SIDE - dh) / 2;

            for (row = 0; row < dh; row++)
              for (col = 0; col < dw; col++)
                grub_memcpy (
                  dst + ((row + oy) * SP_GIF_SIDE + col + ox) * 4,
                  canvas + ((row * h / dh) * w + col * w / dw) * 4,
                  4);
          }

          g->frame[g->count] = dst;
          g->delay[g->count++] = delay;
          g->duration += delay;

          if (disposal == 2)
            for (row = 0; row < (unsigned)ih; row++)
              grub_memset (canvas + ((y + row) * w + x) * 4,
                           0, iw * 4);
          else if (disposal == 3)
            grub_memcpy (canvas, saved, w * h * 4);

          disposal = 0;
          transparent = -1;
          delay = 100;
          continue;
        }

      goto fail;
    }

fail:
  sg_free (g);
  g = 0;

success:
  grub_free (canvas);
  grub_free (saved);
  grub_free (indices);
  grub_free (compressed);
  grub_free (s.data);
  grub_errno = GRUB_ERR_NONE;
  return g;
}

#endif
