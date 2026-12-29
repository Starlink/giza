/* giza - a scientific plotting library built on cairo
 *
 * The list of steps that a PDF or SVG file in PGPLOT's page style carries: that it is the
 * same when it is read again, and that a file from anybody does no harm.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-drawing-file-private.h"
#include "giza-drivers-private.h"

#include <cairo/cairo-pdf.h>
#include <cairo/cairo-svg.h>
#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-drawing-file.dir"

#define UNITS_PER_INCH 1000.

/* The start of a list up to its pages: the signature, version, length and checksum */
#define HEADER 20

/* The images: one with every color index, and one with a few */
#define WIDTH_OF_ALL 17
#define HEIGHT_OF_ALL 16
#define NPIXELS 3

/* Seconds of the processor and megabytes that this test can take. A list that is wrongly
 * taken to be sound could keep cairo busy forever, or fill the memory of the machine within
 * seconds. The address sanitizer takes some memory for itself. */
#define MAX_SECONDS 60
#if defined (__SANITIZE_ADDRESS__)
#define MAX_MEGABYTES 1200
#elif defined (__has_feature)
#if __has_feature (address_sanitizer)
#define MAX_MEGABYTES 1200
#endif
#endif
#ifndef MAX_MEGABYTES
#define MAX_MEGABYTES 800
#endif

/* The size of a page on pixels, whatever it is on paper, and how many lists are only drawn
 * on pixels for each that is also drawn on the devices for PDF and SVG */
#define PAGE_PIXELS 70.
#define LISTS_PER_FILE 20

static const int types[2] = { GIZA_DEVICE_PDF, GIZA_DEVICE_SVG };

/* Text that looks like what the list is found by */
#define MARKS "</svg> endobj startxref 9 %%EOF xref trailer </metadata> <giza:drawing>"

typedef struct
{
  unsigned char *data;
  size_t length;
} bytes_t;

/*************************************************************
 *
 *  Limits
 *
 *************************************************************/

/* Read by the address sanitizer, if there is one: it keeps some of the memory that has been
 * freed, which is not to be more than all else */
extern const char *__asan_default_options (void);

const char *
__asan_default_options (void)
{
  return "quarantine_size_mb=32";
}

/* Called many times in a second */
static void
check_memory (int signal_number)
{
  static const char message[] = "test-drawing-file: too much memory\n";
  struct rusage usage;
#ifdef __APPLE__
  const long megabyte = 1048576;
#else
  const long megabyte = 1024;
#endif

  (void) signal_number;
  if (getrusage (RUSAGE_SELF, &usage) == 0 && usage.ru_maxrss / megabyte > MAX_MEGABYTES)
    {
      if (write (STDERR_FILENO, message, strlen (message)) < 0)
        _exit (2);
      _exit (1);
    }
}

/* Lets the test fail before it takes too much */
static void
set_limits (void)
{
  struct rlimit seconds;
  const struct itimerval often = { { 0, 5000 }, { 0, 5000 } };
  struct sigaction action;

  CHECK (getrlimit (RLIMIT_CPU, &seconds) == 0);
  if (seconds.rlim_cur == RLIM_INFINITY || seconds.rlim_cur > MAX_SECONDS)
    seconds.rlim_cur = MAX_SECONDS;
  CHECK (setrlimit (RLIMIT_CPU, &seconds) == 0);
  memset (&action, 0, sizeof (action));
  action.sa_handler = check_memory;
  action.sa_flags = SA_RESTART;
  CHECK (sigaction (SIGALRM, &action, NULL) == 0);
  CHECK (setitimer (ITIMER_REAL, &often, NULL) == 0);
}

/*************************************************************
 *
 *  Pages
 *
 *************************************************************/

/* Open a device with a window from 0 to 1 in the middle of the page */
static void
open_device (const char *device, float width)
{
  CHECK (cpgopen (device) > 0);
  cpgpap (width, 0.8f);
  cpgsvp (0.1f, 0.9f, 0.1f, 0.9f);
  cpgswin (0.f, 1.f, 0.f, 1.f);
}

static void
draw_line (float x1, float y1, float x2, float y2)
{
  const float x[2] = { x1, x2 }, y[2] = { y1, y2 };

  cpgline (2, x, y);
}

/* An image of a few pixels, which have an alpha of their own if there is any */
static void
draw_small_image (int has_alpha)
{
  double data[NPIXELS * NPIXELS], alpha[NPIXELS * NPIXELS];
  const double affine[6] = { 0.3 / NPIXELS, 0., 0., 0.3 / NPIXELS, 0.6, 0.1 };
  int i;

  for (i = 0; i < NPIXELS * NPIXELS; i++)
    {
      data[i] = i;
      alpha[i] = i / (NPIXELS * NPIXELS - 1.);
    }
  if (has_alpha)
    giza_render_alpha (NPIXELS, NPIXELS, data, alpha, 0, NPIXELS - 1, 0, NPIXELS - 1, 0., 8.,
                       GIZA_EXTEND_NONE, GIZA_FILTER_NEAREST, affine);
  else
    giza_render (NPIXELS, NPIXELS, data, 0, NPIXELS - 1, 0, NPIXELS - 1, 0., 8.,
                 GIZA_EXTEND_NONE, GIZA_FILTER_NEAREST, affine);
}

/* An image with each color index */
static void
draw_all_colours (void)
{
  int indices[WIDTH_OF_ALL * HEIGHT_OF_ALL], i;

  CHECK (WIDTH_OF_ALL * HEIGHT_OF_ALL == GIZA_COLOUR_INDEX_MAX + 1);
  for (i = 0; i < WIDTH_OF_ALL * HEIGHT_OF_ALL; i++)
    indices[i] = i;
  cpgpixl (indices, WIDTH_OF_ALL, HEIGHT_OF_ALL, 1, WIDTH_OF_ALL, 1, HEIGHT_OF_ALL,
           0.05f, 0.35f, 0.55f, 0.85f);
}

/* Steps of every kind */
static void
draw_page (void)
{
  const float x[4] = { 0.1f, 0.5f, 0.4f, 0.15f }, y[4] = { 0.1f, 0.15f, 0.5f, 0.45f };
  int i;

  cpgeras ();
  cpgscr (16, 0.8f, 0.9f, 1.f);
  cpgsci (16);
  cpgrect (0.f, 1.f, 0.f, 1.f);
  cpgsci (1);
  cpgbox ("BCNST", 0.f, 0, "BCNST", 0.f, 0);
  cpglab ("Wavelength (\\A)", "Fl\xc3\xbcssigkeit \xce\xb1\xce\xb2\xce\xb3", MARKS);
  draw_all_colours ();
  draw_small_image (0);
  draw_small_image (1);
  cpgsci (2);
  cpgsfs (3);
  cpgpoly (4, x, y);
  cpgsfs (4);
  cpgsci (3);
  cpgcirc (0.7f, 0.7f, 0.1f);
  cpgsfs (1);
  cpgcirc (0.75f, 0.75f, 0.1f);
  cpgsls (4);
  cpgslw (7);
  draw_line (0.f, 0.f, 1.f, 1.f);
  cpgsls (2);
  draw_line (1.f, 0.f, 0.f, 1.f);
  cpgsls (1);
  cpgslw (1);
  cpgsci (5);
  for (i = 0; i < 20; i++)
    cpgpt1 (0.05f * (float) i, 0.9f, 4 + i / 10);
  cpgsch (1.7f);
  cpgptxt (0.5f, 0.3f, 30.f, 0.5f, "x\\u2\\d + \\frtext\\fn \xe2\x89\xa4 \xf0\x9d\x9c\x8b");
}

/* A few steps, of every kind too */
static void
draw_little (void)
{
  cpgeras ();
  cpgsfs (3);
  cpgshs (45.f, 10.f, 0.f);
  cpgrect (0.1f, 0.4f, 0.1f, 0.4f);
  cpgsfs (1);
  cpgsls (4);
  draw_line (0.f, 0.f, 0.6f, 1.f);
  cpgsls (1);
  cpgpt1 (0.8f, 0.2f, 4);
  cpgpt1 (0.8f, 0.8f, 4);
  cpgcirc (0.7f, 0.7f, 0.1f);
  draw_small_image (0);
  draw_small_image (1);
  cpgtext (0.3f, 0.5f, "a\xc3\xa9");
}

/* The page of the current device, whose drawing stays that of the device */
static giza_saved_page_t
this_page (void)
{
  const giza_saved_page_t page =
    { Dev[id].page.width, Dev[id].page.height, Dev[id].drawing };

  return page;
}

/* A file with the pages of two devices, or only that of the current one */
static giza_saved_file_t
these_pages (giza_saved_page_t *pages, int npages, const int *devices)
{
  const giza_saved_file_t file = { npages, pages };
  int i;

  for (i = 0; i < npages; i++)
    {
      cpgslct (devices[i]);
      pages[i] = this_page ();
    }
  return file;
}

/* Draw the steps of a page on an image */
static cairo_surface_t *
replay (const giza_saved_page_t *page, double pixels_per_inch, cairo_status_t *status)
{
  const double scale = pixels_per_inch / UNITS_PER_INCH;
  const int width = (int) ceil (pixels_per_inch * page->width);
  const int height = (int) ceil (pixels_per_inch * page->height);
  cairo_surface_t *image = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, width, height);
  cairo_t *context = cairo_create (image);

  cairo_scale (context, scale, scale);
  _giza_drawing_replay (page->drawing, context);
  *status = cairo_status (context);
  cairo_destroy (context);
  cairo_surface_flush (image);
  return image;
}

static int
same_pixels (const giza_saved_page_t *a, const giza_saved_page_t *b, double pixels_per_inch)
{
  cairo_status_t status;
  cairo_surface_t *first = replay (a, pixels_per_inch, &status);
  cairo_surface_t *second = replay (b, pixels_per_inch, &status);
  const size_t size = (size_t) cairo_image_surface_get_stride (first)
    * (size_t) cairo_image_surface_get_height (first);
  const int same = status == CAIRO_STATUS_SUCCESS
    && cairo_image_surface_get_width (first) == cairo_image_surface_get_width (second)
    && cairo_image_surface_get_height (first) == cairo_image_surface_get_height (second)
    && memcmp (cairo_image_surface_get_data (first), cairo_image_surface_get_data (second),
               size) == 0;

  cairo_surface_destroy (first);
  cairo_surface_destroy (second);
  return same;
}

/* Called by cairo to write a file */
static cairo_status_t
write_bytes (void *closure, const unsigned char *data, unsigned int length)
{
  bytes_t *file = closure;

  file->data = realloc (file->data, file->length + length);
  memcpy (file->data + file->length, data, length);
  file->length += length;
  return CAIRO_STATUS_SUCCESS;
}

/* The file that cairo writes with the steps of a page, from a recording for PDF, and for SVG
 * in parts, as a device does with many marks */
static bytes_t
write_page (int type, const giza_saved_page_t *page)
{
  bytes_t file = { NULL, 0 };
  giza_page_t paper;
  cairo_surface_t *surface, *recording;
  cairo_t *context;
  double width, height;

  memset (&paper, 0, sizeof (paper));
  paper.width = page->width;
  paper.height = page->height;
  paper.units_per_inch = UNITS_PER_INCH;
  _giza_page_file_size (&paper, &width, &height);
  if (type == GIZA_DEVICE_SVG)
    {
      surface = cairo_svg_surface_create_for_stream (write_bytes, &file, width, height);
      _giza_page_paint_parts (&paper, page->drawing, surface);
      cairo_surface_destroy (surface);
      return file;
    }

  recording = _giza_page_begin (&paper);
  context = cairo_create (recording);
  _giza_drawing_replay (page->drawing, context);
  cairo_destroy (context);
  surface = cairo_pdf_surface_create_for_stream (write_bytes, &file, width, height);
  cairo_pdf_surface_restrict_to_version (surface, CAIRO_PDF_VERSION_1_4);
  _giza_page_paint (&paper, recording, surface);
  cairo_surface_destroy (surface);
  cairo_surface_finish (recording);
  cairo_surface_destroy (recording);
  return file;
}

/* Where a word is in some bytes, or NULL */
static unsigned char *
find (const bytes_t *bytes, const char *word)
{
  size_t i;

  for (i = 0; i + strlen (word) <= bytes->length; i++)
    if (memcmp (bytes->data + i, word, strlen (word)) == 0)
      return bytes->data + i;
  return NULL;
}

static int
same_bytes (const bytes_t *a, const bytes_t *b)
{
  return a->length == b->length && memcmp (a->data, b->data, a->length) == 0;
}

/* Remove the numbers from the names of images in an SVG file, as cairo goes on counting them
 * from one file to the next. The last two are those before Cairo 1.17.6. */
static void
remove_numbers (bytes_t *file)
{
  static const char *const names[] = { "source-", "surface", "image" };
  size_t i, k, n = 0;

  for (i = 0; i < file->length; i++)
    {
      int is_number = 0;

      for (k = 0; k < 3 && file->data[i] >= '0' && file->data[i] <= '9'; k++)
        {
          const size_t size = strlen (names[k]);

          is_number |= n >= size && memcmp (file->data + n - size, names[k], size) == 0;
        }
      if (!is_number)
        file->data[n++] = file->data[i];
    }
  file->length = n;
}

/* Whether cairo writes the same file for two pages, but for the time that a PDF file has and
 * for the numbers of images */
static int
same_file (int type, const giza_saved_page_t *a, const giza_saved_page_t *b)
{
  static const char date[] = "/CreationDate (D:20261227205822";
  bytes_t files[2] = { write_page (type, a), write_page (type, b) };
  int i, same;

  for (i = 0; i < 2; i++)
    {
      unsigned char *place = find (&files[i], "/CreationDate (D:");

      CHECK ((place != NULL) == (type == GIZA_DEVICE_PDF));
      if (place)
        memcpy (place, date, strlen (date));
      else
        remove_numbers (&files[i]);
    }
  same = same_bytes (&files[0], &files[1]);
  free (files[0].data);
  free (files[1].data);
  return same;
}

/*************************************************************
 *
 *  The bytes of a list
 *
 *************************************************************/

static bytes_t
encode (const giza_saved_file_t *file)
{
  bytes_t list = { NULL, 0 };

  CHECK (_giza_saved_encode (file, &list.data, &list.length) == 0);
  return list;
}

/* Write an integer of 32 bits */
static void
set_32 (unsigned char *data, uint32_t value)
{
  int i;

  for (i = 0; i < 4; i++)
    data[i] = (unsigned char) (value >> (8 * i));
}

/* Correct the length and the checksum of a list after a change */
static void
correct (bytes_t *list)
{
  uint32_t sum = UINT32_C (2166136261);
  size_t i;

  for (i = HEADER; i < list->length; i++)
    sum = (sum ^ list->data[i]) * UINT32_C (16777619);
  set_32 (list->data + 12, (uint32_t) (list->length - HEADER));
  set_32 (list->data + 16, sum);
}

/* Decode a copy of a list that has no byte after it, so that a byte read there is found */
static int
decode (const bytes_t *list, giza_saved_file_t *file)
{
  unsigned char *copy = malloc (list->length > 0 ? list->length : 1);
  int error;

  memcpy (copy, list->data, list->length);
  file->npages = -1;
  file->pages = NULL;
  error = _giza_saved_decode (copy, list->length, file);
  free (copy);
  CHECK (error ? file->npages == 0 && !file->pages : file->npages > 0);
  return error;
}

/* Draw the pages of a list on a device, each as if a program had drawn it. The current
 * device stays that. */
static void
draw_on_device (const char *device, const bytes_t *list)
{
  giza_saved_file_t file;
  int current, i;

  if (decode (list, &file) != 0)
    return;
  cpgqid (&current);
  for (i = 0; i < file.npages; i++)
    {
      giza_saved_page_t *page = &file.pages[i];

      open_device (device, 7.f);
      cpgpap ((float) page->width, (float) (page->height / page->width));
      _giza_drawing_destroy (Dev[id].drawing);
      Dev[id].drawing = page->drawing;
      page->drawing = NULL;
      cpgclos ();
    }
  _giza_saved_free (&file);
  if (current > 0)
    cpgslct (current);
}

/* Decode a list. If that works, draw its pages. Cairo can have an error with them. */
static int
try_list (const bytes_t *list)
{
  static int nread;
  giza_saved_file_t file;
  cairo_status_t status;
  int i;
  const int error = decode (list, &file);

  for (i = 0; i < file.npages; i++)
    {
      const giza_saved_page_t *page = &file.pages[i];

      cairo_surface_destroy (replay (page, PAGE_PIXELS / MAX (page->width, page->height),
                                     &status));
    }
  _giza_saved_free (&file);

  if (!error && nread++ % LISTS_PER_FILE == 0)
    {
      draw_on_device ("again.pdf/PDF", list);
      draw_on_device ("again.svg/SVG", list);
    }
  return error;
}

/* A page comes back as it was: its steps, its pixels, and the files made from it */
static void
check_page (const giza_saved_page_t *page, const giza_saved_page_t *read)
{
  int i;

  CHECK (read->width == page->width && read->height == page->height);
  CHECK (read->drawing->nsteps == page->drawing->nsteps);
  CHECK (read->drawing->holes == page->drawing->holes);
  CHECK (read->drawing->hole_removed == page->drawing->hole_removed);
  CHECK (read->drawing->status == CAIRO_STATUS_SUCCESS);
  for (i = 0; i < page->drawing->nsteps && i < read->drawing->nsteps; i++)
    CHECK (_giza_same_step (&page->drawing->steps[i], &read->drawing->steps[i]));
  CHECK (same_pixels (page, read, 85.));
  CHECK (same_pixels (page, read, 200.));
  for (i = 0; i < 2; i++)
    CHECK (same_file (types[i], page, read));
}

/* Two pages with steps of every kind */
static void
check_same (void)
{
  giza_saved_page_t pages[2];
  giza_saved_file_t file, read;
  bytes_t list, again;
  int devices[2], i, kinds[GIZA_STEP_CLEAR + 1] = { 0 }, outlines = 0, tables = 0;

  open_device ("first.pdf/PDF", 7.f);
  draw_page ();
  cpgqid (&devices[0]);
  open_device ("second.pdf/PDF", 5.5f);
  draw_little ();
  cpgqid (&devices[1]);
  file = these_pages (pages, 2, devices);

  for (i = 0; i < pages[0].drawing->nsteps; i++)
    {
      const giza_step_t *step = &pages[0].drawing->steps[i];

      kinds[step->kind]++;
      outlines += step->outline != NULL;
      tables += step->image && step->image->indices;
    }
  for (i = 0; i <= GIZA_STEP_CLEAR; i++)
    CHECK (kinds[i] > 0);
  CHECK (outlines > 0 && tables == 3);

  list = encode (&file);
  CHECK (_giza_saved_decode (list.data, list.length, &read) == 0);
  CHECK (read.npages == 2);
  for (i = 0; i < 2 && i < read.npages; i++)
    check_page (&pages[i], &read.pages[i]);

  /* and so does the list that is read */
  again = encode (&read);
  CHECK (same_bytes (&list, &again));
  free (list.data);
  free (again.data);

  /* the same list after what cannot be seen has gone */
  _giza_saved_free (&read);
  for (i = 0; i < 2; i++)
    _giza_drawing_prune (pages[i].drawing);
  list = encode (&file);
  CHECK (_giza_saved_decode (list.data, list.length, &read) == 0);
  for (i = 0; i < 2 && i < read.npages; i++)
    {
      CHECK (_giza_drawing_prune (read.pages[i].drawing) == 0);
      check_page (&pages[i], &read.pages[i]);
    }
  _giza_saved_free (&read);
  free (list.data);
  cpgclos ();
  cpgslct (devices[0]);
  cpgclos ();
}

/* The first step of some kind */
static giza_step_t *
first_step (giza_drawing_t *drawing, giza_step_kind_t kind)
{
  int i;

  for (i = 0; i < drawing->nsteps - 1 && drawing->steps[i].kind != kind; i++)
    ;
  CHECK (drawing->steps[i].kind == kind);
  return &drawing->steps[i];
}

/* An image whose pixels are any numbers, and so has no table */
static cairo_surface_t *
random_image (void)
{
  cairo_surface_t *image = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, 50, 40);
  uint32_t pixel = 1;
  int i;

  for (i = 0; i < 50 * 40; i++)
    {
      pixel = pixel * UINT32_C (69069) + 1;
      memcpy (cairo_image_surface_get_data (image) + 4 * i, &pixel, 4);
    }
  cairo_surface_mark_dirty (image);
  return image;
}

/* Steps that are not written as most others are: long paths, points that are not where cairo
 * rounds them to, an image that two steps have, one with transparent pixels of any color, and
 * names with any bytes */
static void
check_special (void)
{
  cairo_surface_t *image = random_image ();
  giza_drawing_t *drawing;
  giza_saved_page_t page;
  giza_saved_file_t file = { 1, &page }, read;
  giza_step_t step, *text, *line;
  float x[500], y[500];
  bytes_t list;
  int i;

  open_device ("special.pdf/PDF", 7.f);
  for (i = 0; i < 500; i++)
    {
      x[i] = (float) i / 500.f;
      y[i] = 0.5f + 0.4f * sinf ((float) i);
    }
  cpgline (500, x, y);
  cpgpoly (500, x, y);
  draw_line (0.1f, 0.2f, 0.3f, 0.4f);
  cpgsci (3);
  cpgtext (0.5f, 0.5f, "first");
  _giza_ink_image (image, NULL, CAIRO_EXTEND_REPEAT, CAIRO_FILTER_BEST, 1);
  cairo_surface_destroy (image);
  drawing = Dev[id].drawing;
  CHECK (drawing->nsteps == 5);

  step = *first_step (drawing, GIZA_STEP_IMAGE);
  step.image->references++;
  step.pen->references++;
  CHECK (_giza_drawing_add (drawing, step));
  line = &drawing->steps[2];
  CHECK (line->kind == GIZA_STEP_LINE);
  line->path->cairo.data[1].point.x += 1e-9;
  text = first_step (drawing, GIZA_STEP_TEXT);
  text->pieces[0].y = M_PI;
  page = this_page ();
  list = encode (&file);
  CHECK (_giza_saved_decode (list.data, list.length, &read) == 0);
  if (read.npages == 1)
    {
      check_page (&page, &read.pages[0]);
      line = read.pages[0].drawing->steps;
      CHECK (line[4].image == line[5].image && line[4].image->references == 2);
    }
  _giza_saved_free (&read);
  free (list.data);

  text->text[2] = '\n';
  text->font->family[0] = '\x01';
  list = encode (&file);
  CHECK (_giza_saved_decode (list.data, list.length, &read) == 0);
  if (read.npages == 1)
    CHECK (_giza_same_step (text, first_step (read.pages[0].drawing, GIZA_STEP_TEXT)));
  _giza_saved_free (&read);
  free (list.data);

  cpgclos ();
}

/* A page without steps can count as drawn on or not */
static void
check_empty (void)
{
  giza_saved_page_t pages[2] = { { 7., 5., NULL }, { 3., 4., NULL } };
  giza_saved_file_t file = { 2, pages }, read;
  bytes_t list;

  pages[0].drawing = _giza_drawing_create (1);
  pages[1].drawing = _giza_drawing_create (1);
  pages[1].drawing->hole_removed = 1;
  list = encode (&file);
  CHECK (_giza_saved_decode (list.data, list.length, &read) == 0);
  CHECK (read.npages == 2);
  if (read.npages == 2)
    {
      CHECK (!_giza_drawing_has_ink (read.pages[0].drawing));
      CHECK (_giza_drawing_has_ink (read.pages[1].drawing));
      CHECK (read.pages[1].width == 3. && read.pages[1].height == 4.);
    }
  _giza_saved_free (&read);
  _giza_drawing_destroy (pages[0].drawing);
  _giza_drawing_destroy (pages[1].drawing);
  free (list.data);
}

static bytes_t
read_file (const char *name)
{
  bytes_t file = { (unsigned char *) slurp (name), 0 };
  struct stat info;

  CHECK (file.data != NULL && stat (name, &info) == 0);
  if (file.data)
    file.length = (size_t) info.st_size;
  return file;
}

/* The number of pages in the list of a file, or minus the error */
static int
pages_of_file (const char *name, int type)
{
  bytes_t bytes = read_file (name);
  giza_saved_file_t saved;
  const int error = _giza_saved_get (type, bytes.data, bytes.length, &saved);
  const int npages = saved.npages;

  _giza_saved_free (&saved);
  free (bytes.data);
  return error ? -error : npages;
}

/* Draws marks at places all over a page, each of which is a step */
static void
draw_marks (int n, int symbol)
{
  int i;

  for (i = 0; i < n; i++)
    cpgpt1 ((float) (i % 512) / 512.f, (float) i / (float) n, symbol);
}

/* A marker takes a few bytes, and a page can have one for each pixel of two images of 512 by
 * 512 that are plotted against each other. That page would take more memory to write than this
 * test can have, so its list is put in the files of an empty one. */
static void
check_size (void)
{
  const int n = 512 * 512;
  giza_drawing_t *empty = _giza_drawing_create (1);
  giza_saved_page_t page, blank;
  giza_saved_file_t file = { 1, &page }, read;
  bytes_t list, bytes;
  int i;

  open_device ("marks.pdf/PDF", 7.f);
  draw_marks (n, -1);
  page = this_page ();
  CHECK (page.drawing->nsteps == n);
  list = encode (&file);
  CHECK (list.length > 0 && list.length < 13 * (size_t) n);
  free (list.data);
  for (i = 0; i < 2; i++)
    {
      blank = page;
      blank.drawing = empty;
      bytes = write_page (types[i], &blank);
      CHECK (_giza_saved_put (types[i], &bytes.data, &bytes.length, &file) == 0);
      CHECK (_giza_saved_get (types[i], bytes.data, bytes.length, &read) == 0);
      CHECK (read.npages == 1 && read.pages[0].drawing->nsteps == n);
      _giza_saved_free (&read);
      free (bytes.data);
    }

  /* on a page of 1000 inches, on which no two marks touch, cairo would need minutes */
  page.width = page.height = 1000.;
  CHECK (_giza_saved_encode (&file, &list.data, &list.length) == GIZA_SAVED_TOO_MUCH);
  _giza_drawing_destroy (page.drawing);
  Dev[id].drawing = empty;

  /* and with the device */
  draw_marks (30000, 4);
  cpgclos ();
  CHECK (pages_of_file ("marks.pdf", GIZA_DEVICE_PDF) == 1);
}

/*************************************************************
 *
 *  Bytes from anybody
 *
 *************************************************************/

/* Put some bytes at a place of a list, correct its checksum, try it, and restore it */
static int
try_change (const bytes_t *list, size_t place, const void *data, size_t length)
{
  bytes_t changed = { malloc (list->length), list->length };
  int error;

  memcpy (changed.data, list->data, list->length);
  memcpy (changed.data + place, data, MIN (length, list->length - place));
  if (place >= HEADER)
    correct (&changed);
  error = try_list (&changed);
  free (changed.data);
  return error;
}

/* A list that is not whole, or in which anything has been changed, is an error or can be
 * drawn. With the address sanitizer this finds any byte that is read after the end. */
static void
check_damaged (void)
{
  static const unsigned char most[2][5] = {
    { 0xff, 0xff, 0xff, 0xff }, { 0xff, 0xff, 0xff, 0xff, 0x0f }
  };
  giza_saved_page_t page;
  giza_saved_file_t file = { 1, &page };
  bytes_t list, part;
  size_t i;
  int j, nread = 0;

  open_device ("little.pdf/PDF", 7.f);
  draw_little ();
  page = this_page ();
  list = encode (&file);
  CHECK (try_list (&list) == 0);

  for (i = 0; i < list.length; i++)
    {
      part.data = list.data;
      part.length = i;
      CHECK (try_list (&part) == GIZA_SAVED_DAMAGED);
      if (i < HEADER)
        continue;
      part.data = malloc (list.length);
      memcpy (part.data, list.data, list.length);
      correct (&part);
      CHECK (try_list (&part) == GIZA_SAVED_DAMAGED);
      free (part.data);
    }

  for (i = 0; i < list.length; i++)
    {
      const unsigned char old = list.data[i];
      const unsigned char values[5] = {
        old ^ 1, old ^ 0x80, (unsigned char) (old + 1), 0, 0xff
      };

      for (j = 0; j < 5; j++)
        nread += try_change (&list, i, &values[j], 1) == 0;
      if (i >= HEADER)
        {
          nread += try_change (&list, i, most[0], 4) == 0;
          nread += try_change (&list, i, most[1], 5) == 0;
        }
      else if (i < 8)
        CHECK (try_change (&list, i, &values[0], 1) == GIZA_SAVED_DAMAGED);

      /* without a new checksum it is found at once */
      list.data[i] ^= 4;
      CHECK (try_list (&list) == (i >= 8 && i < 12 ? GIZA_SAVED_NEWER : GIZA_SAVED_DAMAGED));
      list.data[i] = old;
    }
  CHECK (nread > 0);

  CHECK (try_change (&list, 8, "\2", 1) == GIZA_SAVED_NEWER);
  CHECK (try_change (&list, 8, "\0", 1) == GIZA_SAVED_DAMAGED);
  free (list.data);
  cpgclos ();
}

/* A list with one page that has one record, with the contents after its first bytes */
static bytes_t
list_with (int type, const void *contents, size_t length)
{
  static const char start[] = "GIZADRAW\1\0\0\0........\1\0\0\0"
    "\0\0\0\0\0\0\x1c\x40\0\0\0\0\0\0\x14\x40\0\1\0\0\0";
  const size_t size = sizeof (start) - 1;
  bytes_t list = { malloc (size + 2 + length), size + 2 + length };

  CHECK (length < 128);
  memcpy (list.data, start, size);
  list.data[size] = (unsigned char) type;
  list.data[size + 1] = (unsigned char) length;
  memcpy (list.data + size + 2, contents, length);
  correct (&list);
  return list;
}

/* An image of a few bytes that claims to have 32767 by 32767 pixels, which are 4 GB */
static void
check_large_image (void)
{
  /* width, height, extend, filter, see_through, and then the form and its contents */
#define LARGE "\xff\xff\1\xff\xff\1\0\3\0"
#define PNG(colour) "\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR\0\0\x7f\xff\0\0\x7f\xff\x08" colour \
  "\0\0\0....\0\0\0\4IDATdata....\0\0\0\0IEND...."
  static const struct
  {
    const char *contents;
    size_t length;
  } tests[] = {
#define TEST(text) { text, sizeof (text) - 1 }
    TEST (LARGE "\0" "\1\2\3\4"),
    TEST (LARGE "\1" "\0\1\0\0\0\xff" PNG ("\0")),
    TEST (LARGE "\2" PNG ("\2")),
    TEST (LARGE "\3" "\x45" PNG ("\2")),
    TEST (LARGE "\4" "\1\2\3\4")
  };
  const clock_t start = clock ();
  size_t i;

  for (i = 0; i < sizeof (tests) / sizeof (tests[0]); i++)
    {
      bytes_t list = list_with (4, tests[i].contents, tests[i].length);

      CHECK (try_list (&list) == GIZA_SAVED_DAMAGED);
      free (list.data);
    }
  CHECK ((double) (clock () - start) / CLOCKS_PER_SEC < 0.5);
}

/* Changes of the page that draw_unsound draws, after each of which cairo would take very long
 * or much memory, or would end the program. The page has a dashed line of many pieces, some
 * text and an image, in this order. */

/* Add a text with a font of its own, which is returned */
static giza_step_font_t *
add_text (giza_saved_page_t *page, const char *family, const char *text)
{
  giza_step_t step = page->drawing->steps[1];
  giza_step_font_t *font = malloc (sizeof (*font));

  *font = *step.font;
  font->references = 1;
  font->family = strdup (family);
  step.font = font;
  step.pen->references++;
  step.text = strdup (text);
  step.npieces = 1;
  step.pieces = malloc (sizeof (*step.pieces));
  step.pieces[0] = page->drawing->steps[1].pieces[0];
  step.pieces[0].length = (int) strlen (text);
  CHECK (_giza_drawing_add (page->drawing, step));
  return font;
}

/* with this the line is up to 1e300 of its units long, and cairo never gets to the end of
 * its dashes */
static void
spoil_line_matrix (giza_saved_page_t *page)
{
  page->drawing->steps[0].pen->matrix.yy = 1.8e-307;
}

/* the inverse of this cannot be inverted, which ends the program */
static void
spoil_image_matrix (giza_saved_page_t *page)
{
  page->drawing->steps[2].pen->matrix.yy = 2.1e-317;
}

static void
spoil_text_matrix (giza_saved_page_t *page)
{
  page->drawing->steps[1].pen->matrix.xx = 0.;
}

static void
spoil_font_matrix (giza_saved_page_t *page)
{
  page->drawing->steps[1].font->matrix.xx = 1.e300;
}

/* in a PDF file the page would become an image */
static void
spoil_operator (giza_saved_page_t *page)
{
  page->drawing->steps[0].pen->op = CAIRO_OPERATOR_XOR;
}

static void
spoil_clip (giza_saved_page_t *page)
{
  page->drawing->steps[0].pen->clip.x2 = 1.e300;
}

static void
spoil_page_size (giza_saved_page_t *page)
{
  page->width = 1.e5;
}

/* a pen of millions of corners */
static void
spoil_width (giza_saved_page_t *page)
{
  page->drawing->steps[0].pen->ndashes = 0;
  page->drawing->steps[0].pen->line_width = 1.e14;
}

/* a thousand lines across the page, each of a million dashes */
static void
spoil_dashes (giza_saved_page_t *page)
{
  page->drawing->steps[0].pen->ndashes = 2;
  page->drawing->steps[0].pen->dashes[0] = page->drawing->steps[0].pen->dashes[1] = 0.003;
}

/* dashes that are beyond the page, which cairo looks at all the same */
static void
spoil_length (giza_saved_page_t *page)
{
  cairo_path_t *path = &page->drawing->steps[0].path->cairo;
  int i;

  page->drawing->steps[0].pen->ndashes = 2;
  page->drawing->steps[0].pen->dashes[0] = page->drawing->steps[0].pen->dashes[1] = 56.;
  for (i = 1; i < path->num_data; i += 2)
    path->data[i].point.x = i % 4 == 1 ? -5.e5 : 5.e5;
}

/* the page in the pixels of the image, which cairo makes for it in a PDF file */
static void
spoil_extend (giza_saved_page_t *page)
{
  giza_step_t *step = &page->drawing->steps[2];

  step->image->extend = CAIRO_EXTEND_PAD;
  step->pen->matrix.xx = step->pen->matrix.yy = 0.2;
}

/* in an SVG file cairo makes an image of the whole page of these two */
static void
cover_large_page (giza_saved_page_t *page, cairo_extend_t extend)
{
  const giza_box_t clip = { 0., 0., 39000., 39000. };

  page->width = page->height = 39.;
  page->drawing->steps[2].image->extend = extend;
  page->drawing->steps[2].pen->clip = clip;
}

static void
spoil_reflection (giza_saved_page_t *page)
{
  cover_large_page (page, CAIRO_EXTEND_REFLECT);
}

static void
spoil_padding (giza_saved_page_t *page)
{
  cover_large_page (page, CAIRO_EXTEND_PAD);
}

/* A small one with many large letters over it, which are drawn there again */
static void
spoil_covered (giza_saved_page_t *page)
{
  const giza_box_t clip = { 1000., 1000., 1500., 1500. };
  int i;

  page->drawing->steps[2].image->extend = CAIRO_EXTEND_PAD;
  page->drawing->steps[2].pen->clip = clip;
  for (i = 0; i < 24; i++)
    {
      giza_step_font_t *font = add_text (page, "Helvetica", "W");

      font->matrix.xx = font->matrix.yy = 3000. + i;
    }
}

/* A step more, which paints the image in another place */
static void
add_image (giza_saved_page_t *page, const giza_box_t *clip)
{
  giza_step_t step = page->drawing->steps[2];

  step.pen = malloc (sizeof (*step.pen));
  *step.pen = *page->drawing->steps[2].pen;
  step.pen->references = 1;
  step.pen->clip = *clip;
  step.image->references++;
  CHECK (_giza_drawing_add (page->drawing, step));
}

/* Small images of that kind on each other. Cairo makes an image for each part of them that
 * others are in, and draws each of these there again. Together they take seconds. */
static void
spoil_overlaps (giza_saved_page_t *page)
{
  int i;

  page->drawing->steps[2].image->extend = CAIRO_EXTEND_PAD;
  for (i = 0; i < 400; i++)
    {
      const double x = 1000. + 7. * i;
      const giza_box_t clip = { x, x, x + 1200., x + 1200. };

      add_image (page, &clip);
    }
  page->drawing->steps[2].pen->clip.x2 = page->drawing->steps[2].pen->clip.x1;
}

/* Cairo cannot make an image that is as long as the first of these, and then the second one
 * ends the program */
static void
spoil_long_image (giza_saved_page_t *page)
{
  const giza_box_t first = { 50., 1000., 115000., 1002. };
  const giza_box_t second = { 100., 3000., 200., 3002. };

  page->width = 120.;
  page->drawing->steps[2].image->extend = CAIRO_EXTEND_PAD;
  page->drawing->steps[2].pen->clip = first;
  add_image (page, &second);
  /* nothing of the line is seen, which alone would take too much there */
  page->drawing->steps[0].pen->clip.x2 = page->drawing->steps[0].pen->clip.x1;
}

/* The area of this one is 40000 of its pixels high. Cairo cannot make an image of it, and then
 * frees memory twice when it completes a PDF file. */
static void
spoil_flat_image (giza_saved_page_t *page)
{
  giza_step_t *step = &page->drawing->steps[2];
  const giza_box_t clip = { 1000., 1000., 1040., 2360. };

  step->image->extend = CAIRO_EXTEND_PAD;
  step->pen->matrix.xx = 0.34;
  step->pen->matrix.yy = 0.034;
  step->pen->clip = clip;
}

/* Cairo has whole units of a recording, so this small area is one of them, which has 30000
 * pixels on each side */
static void
spoil_narrow_image (giza_saved_page_t *page)
{
  giza_step_t *step = &page->drawing->steps[2];
  const giza_box_t clip = { 1000., 1000., 1000.01, 1000.01 };

  step->image->extend = CAIRO_EXTEND_PAD;
  step->pen->matrix.xx = step->pen->matrix.yy = 2.9e-5;
  step->pen->clip = clip;
}

/* Images that are made much larger, for each of which cairo calculates a filter */
static void
spoil_enlarged (giza_saved_page_t *page)
{
  giza_step_t *step = &page->drawing->steps[2];
  const giza_box_t clip = { 1000., 1000., 1010., 1010. };
  int i;

  step->image->filter = CAIRO_FILTER_BEST;
  step->pen->matrix.xx = step->pen->matrix.yy = 2000.;
  for (i = 0; i < 60; i++)
    add_image (page, &clip);
}

/* A small one that is repeated hundreds of times along each side of the page. Pixman looks for
 * each of its pixels from the first repetition on. */
static void
spoil_repeated (giza_saved_page_t *page)
{
  giza_step_t *step = &page->drawing->steps[2];

  step->image->extend = CAIRO_EXTEND_REPEAT;
  step->image->filter = CAIRO_FILTER_BEST;
  step->pen->matrix.xx = step->pen->matrix.yy = 4.;
}

/* On such a page cairo never finds what is in the area of the image */
static void
spoil_large_page (giza_saved_page_t *page)
{
  const giza_box_t clip = { 65000., 75000., 70000., 75200. };

  page->width = page->height = 80.;
  page->drawing->steps[2].image->extend = CAIRO_EXTEND_PAD;
  page->drawing->steps[2].pen->clip = clip;
}

/* cairo has an error after this, and draws nothing more */
static void
spoil_text (giza_saved_page_t *page)
{
  page->drawing->steps[1].text[0] = '\xb0';
}

/* with an image for which an SVG file has a bitmap of the page */
static void
spoil_text_in_bitmap (giza_saved_page_t *page)
{
  const giza_box_t clip = { 0., 0., 7000., 5000. };

  spoil_text (page);
  page->drawing->steps[2].image->extend = CAIRO_EXTEND_PAD;
  page->drawing->steps[2].pen->clip = clip;
}

/* cairo cannot have an image of a character with more than 32767 pixels on a side, and then
 * frees memory twice when it completes a PDF file */
static void
spoil_font_size (giza_saved_page_t *page)
{
  giza_step_font_t *font = page->drawing->steps[1].font;

  font->matrix.xx = font->matrix.yy = 45000.;
}

/* this one is 6.5 times as wide as its font */
static void
spoil_wide_letter (giza_saved_page_t *page)
{
  giza_step_font_t *font = add_text (page, "Helvetica", "\357\267\275");

  font->matrix.xx = font->matrix.yy = 5000.;
}

static void
spoil_font_sides (giza_saved_page_t *page)
{
  page->drawing->steps[1].font->matrix.yy *= 1000.;
}

/* large letters of many sizes, of which cairo makes images for a PDF file */
static void
spoil_letters (giza_saved_page_t *page)
{
  int i;

  for (i = 0; i < 40; i++)
    {
      giza_step_font_t *font = add_text (page, "Helvetica", "W");

      font->matrix.xx = font->matrix.yy = 5000. + i;
    }
}

#ifdef __APPLE__
/* in a PDF file each text would be an image */
static void
spoil_colours (giza_saved_page_t *page)
{
  add_text (page, "Apple Color Emoji", "\360\237\230\200");
}

/* Whether the settings of fontconfig let that font be found */
static int
has_colours (void)
{
  char answer[20] = "";
  FILE *command = popen ("fc-match -f '%{color}\\n' 'Apple Color Emoji' 2> /dev/null", "r");

  if (command && !fgets (answer, sizeof (answer), command))
    answer[0] = '\0';
  if (command)
    pclose (command);
  return strncmp (answer, "True", 4) == 0;
}
#endif

/* fonts that each have to be looked for */
static void
spoil_families (giza_saved_page_t *page)
{
  char name[20];
  int i;

  for (i = 0; i < 300; i++)
    {
      snprintf (name, sizeof (name), "font %d", i);
      add_text (page, name, "a");
    }
}

/* The bytes of a list with a page, whatever that has */
static bytes_t
list_of_any_page (const giza_saved_page_t *page)
{
  static const char start[] = "GIZADRAW\1\0\0\0........\1\0\0\0";
  const size_t size = sizeof (start) - 1;
  giza_saved_pages_t pages;
  bytes_t list;

  memset (&pages, 0, sizeof (pages));
  CHECK (_giza_saved_add_page (&pages, page) == 0);
  list.length = size + pages.pages.length;
  list.data = malloc (list.length);
  memcpy (list.data, start, size);
  memcpy (list.data + size, pages.pages.data, pages.pages.length);
  correct (&list);
  _giza_saved_free_pages (&pages);
  return list;
}

static void
draw_unsound (void)
{
  float x[1000], y[1000];
  int i;

  for (i = 0; i < 1000; i++)
    {
      x[i] = (float) (i % 2);
      y[i] = (float) i / 1000.f;
    }
  cpgsls (2);
  cpgline (1000, x, y);
  cpgtext (0.1f, 0.5f, "The quick brown fox jumps over the lazy dog");
  draw_small_image (0);
  CHECK (Dev[id].drawing->nsteps == 3 && Dev[id].drawing->steps[0].kind == GIZA_STEP_LINE
         && Dev[id].drawing->steps[1].kind == GIZA_STEP_TEXT
         && Dev[id].drawing->steps[2].kind == GIZA_STEP_IMAGE);
}

/* A page that takes too much to draw is not written as a list, and not read */
static void
check_unsound (void)
{
  static const struct
  {
    const char *name;
    void (*spoil) (giza_saved_page_t *page);
  } tests[] = {
    { "nothing", NULL },
    { "matrix of a line", spoil_line_matrix },
    { "matrix of an image", spoil_image_matrix },
    { "matrix of text", spoil_text_matrix },
    { "matrix of a font", spoil_font_matrix },
    { "operator", spoil_operator },
    { "clip", spoil_clip },
    { "size of the page", spoil_page_size },
    { "line width", spoil_width },
    { "dashes", spoil_dashes },
    { "length of a line", spoil_length },
    { "extended image", spoil_extend },
    { "reflected image", spoil_reflection },
    { "padded image", spoil_padding },
    { "padded image with text", spoil_covered },
    { "padded images", spoil_overlaps },
    { "long padded image", spoil_long_image },
    { "flat padded image", spoil_flat_image },
    { "narrow padded image", spoil_narrow_image },
    { "padded image on a large page", spoil_large_page },
    { "enlarged images", spoil_enlarged },
    { "repeated image", spoil_repeated },
    { "text that is not UTF-8", spoil_text },
    { "text that is not UTF-8, in a bitmap", spoil_text_in_bitmap },
    { "size of a font", spoil_font_size },
    { "wide letter", spoil_wide_letter },
    { "sides of a font", spoil_font_sides },
    { "large letters", spoil_letters },
#ifdef __APPLE__
    { "colored font", spoil_colours },
#endif
    { "families of fonts", spoil_families }
  };
  size_t i;

  for (i = 0; i < sizeof (tests) / sizeof (tests[0]); i++)
    {
      giza_saved_page_t page;
      const giza_saved_file_t file = { 1, &page };
      bytes_t list, none = { NULL, 0 };
      int written, read;

#ifdef __APPLE__
      if (tests[i].spoil == spoil_colours && !has_colours ())
        {
          fprintf (stderr, "no colored font was found\n");
          continue;
        }
#endif
      open_device ("unsound.pdf/PDF", 7.f);
      draw_unsound ();
      page = this_page ();
      if (tests[i].spoil)
        tests[i].spoil (&page);
      written = _giza_saved_encode (&file, &none.data, &none.length);
      list = list_of_any_page (&page);
      read = try_list (&list);
      if (written != (tests[i].spoil ? GIZA_SAVED_TOO_MUCH : 0)
          || read != (tests[i].spoil ? GIZA_SAVED_DAMAGED : 0))
        {
          fprintf (stderr, "%s: writing gives %d, reading %d\n", tests[i].name, written, read);
          failures++;
        }
      free (none.data);
      free (list.data);

      /* what is drawn on the page is no longer that of a program */
      _giza_drawing_destroy (Dev[id].drawing);
      Dev[id].drawing = _giza_drawing_create (1);
      cpgclos ();
    }
}

/* A list with a record a number of times. The page is 7 by 5 inches. */
static bytes_t
list_of_records (int type, const bytes_t *contents, int n)
{
  static const char start[] = "GIZADRAW\1\0\0\0........\1\0\0\0"
    "\0\0\0\0\0\0\x1c\x40\0\0\0\0\0\0\x14\x40\0....";
  const size_t size = sizeof (start) - 1;
  bytes_t list = { malloc (size + (size_t) n * (contents->length + 6)), size };
  int i;

  memcpy (list.data, start, size);
  set_32 (list.data + size - 4, (uint32_t) n);
  for (i = 0; i < n; i++)
    {
      size_t length = contents->length;

      list.data[list.length++] = (unsigned char) type;
      for (; length >= 128; length >>= 7)
        list.data[list.length++] = (unsigned char) (length | 128);
      list.data[list.length++] = (unsigned char) length;
      memcpy (list.data + list.length, contents->data, contents->length);
      list.length += contents->length;
    }
  correct (&list);
  return list;
}

/* The contents of the record of a picture in a list, whose first record of all it is not */
static bytes_t
record_of_picture (const giza_step_t *step)
{
  giza_drawing_t drawing;
  giza_saved_page_t page = { 7., 5., &drawing };
  bytes_t list, contents = { NULL, 0 };
  size_t i;
  int shift;

  memset (&drawing, 0, sizeof (drawing));
  drawing.steps = (giza_step_t *) step;
  drawing.nsteps = 1;
  list = list_of_any_page (&page);
  /* the pen is before it, whose length is one or two bytes */
  i = HEADER + 4 + 16 + 1 + 4;
  CHECK (list.data[i] == 1);
  i += 3 + (list.data[i + 1] & 127) + 128 * (size_t) (list.data[i + 2]);
  CHECK (list.data[i] == 4);
  for (i++, shift = 0;; shift += 7)
    {
      contents.length |= (size_t) (list.data[i] & 127) << shift;
      if (list.data[i++] < 128)
        break;
    }
  contents.data = malloc (contents.length);
  memcpy (contents.data, list.data + i, contents.length);
  free (list.data);
  return contents;
}

/* Whether a list with some number of bytes can have some pictures of one size, in a file of
 * some type */
static int
can_have_pictures (int type, int n, int width, int height, size_t length)
{
  giza_costs_t costs;
  int i, are_fine;

  _giza_start_costs (&costs, length);
  _giza_start_page_costs (&costs, 7., 5.);
  for (i = 0; i < n; i++)
    _giza_add_picture_costs (&costs, width, height);
  CHECK (_giza_end_page_costs (&costs, NULL) == 0);
  are_fine = _giza_costs_are_fine (&costs, type == GIZA_DEVICE_SVG, length);
  _giza_free_costs (&costs);
  return are_fine;
}

/* Pictures of equal pixels take up little of a file, and all of them are in memory at the same
 * time. A page can have some with as many as a large detector has, but a small file cannot
 * have 100 million, and none can have as many as take more than 2 GB. */
static void
check_pictures (void)
{
  cairo_surface_t *image = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, 2000, 2000);
  bytes_t picture, list;
  int i;

  for (i = 0; i < 2; i++)
    {
      CHECK (can_have_pictures (types[i], 6, 3000, 3000, 6 * 3000 * 3000));
      CHECK (can_have_pictures (types[i], 1, 10000, 7000, 10000 * 7000));
      CHECK (!can_have_pictures (types[i], 1, 10000, 10000, 389550));
      CHECK (!can_have_pictures (types[i], 3, 10000, 10000, 3 * 10000 * 10000));
    }
  CHECK (!can_have_pictures (GIZA_DEVICE_SVG, 1, 10000, 7000, 272747));

  /* some alpha, so that there is a PNG file for it */
  cairo_image_surface_get_data (image)[3] = 100;
  cairo_surface_mark_dirty (image);
  open_device ("picture.pdf/PDF", 7.f);
  _giza_ink_image (image, NULL, CAIRO_EXTEND_NONE, CAIRO_FILTER_NEAREST, 1);
  cairo_surface_destroy (image);
  picture = record_of_picture (first_step (Dev[id].drawing, GIZA_STEP_IMAGE));

  list = list_of_records (4, &picture, 3);
  CHECK (try_list (&list) == 0);
  free (list.data);
  list = list_of_records (4, &picture, 30);
  CHECK (list.length < 2000000);
  CHECK (try_list (&list) == GIZA_SAVED_DAMAGED);
  free (list.data);
  free (picture.data);
  cpgclos ();
}

/* A text with many different characters, all of which would be near each other in the table of
 * giza-drawing-limits.c, if each had the place that is the first for it */
static void
check_characters (void)
{
  const int n = 150000;
  giza_saved_page_t page;
  giza_step_t *step;
  uint32_t code;
  clock_t start;
  bytes_t list;
  int length = 0, i;

  open_device ("many.pdf/PDF", 7.f);
  cpgsch (0.1f);
  cpgtext (0.1f, 0.5f, "a");
  page = this_page ();
  step = first_step (page.drawing, GIZA_STEP_TEXT);
  free (step->text);
  step->text = malloc (4 * (size_t) n + 1);
  for (code = 0x10000; code < 0x110000 && length < 4 * n; code++)
    {
      const unsigned char bytes[4] = {
        (unsigned char) (0xf0 | code >> 18), (unsigned char) (0x80 | (code >> 12 & 63)),
        (unsigned char) (0x80 | (code >> 6 & 63)), (unsigned char) (0x80 | (code & 63))
      };
      uint32_t character;
      uint64_t place;

      memcpy (&character, bytes, 4);
      place = (UINT64_C (1) << 32 | character) * UINT64_C (0x9e3779b97f4a7c15) >> 32;
      if ((code & 0xfffe) == 0xfffe || (place & 0x7ffff) > 0x7ffff / 6)
        continue;
      memcpy (step->text + length, bytes, 4);
      length += 4;
    }
  CHECK (length == 4 * n);
  step->text[length] = '\0';
  step->pieces[0].length = length;
  list = list_of_any_page (&page);

  for (i = 0; i < 2; i++)
    {
      giza_saved_file_t read;
      int error;

      start = clock ();
      error = decode (&list, &read);
      _giza_saved_free (&read);
      CHECK (error == 0 || error == GIZA_SAVED_DAMAGED);
      CHECK ((double) (clock () - start) / CLOCKS_PER_SEC < 0.5);
    }
  free (list.data);
  _giza_drawing_destroy (Dev[id].drawing);
  Dev[id].drawing = _giza_drawing_create (1);
  cpgclos ();
}

/* A color bar as pgwedg.f draws it, or as an image that is continued beyond its sides, which
 * giza_render can draw */
static void
draw_colour_bar (int is_continued)
{
  const double affine[6] = { 1., 0., 0., 1., 0., 0. };
  float x1, x2, y1, y2;
  double samples[100];
  int i;

  if (!is_continued)
    {
      cpgwedg ("RI", 1.f, 4.f, -1.f, 1.f, "counts");
      return;
    }
  for (i = 0; i < 100; i++)
    samples[i] = i / 99.;
  cpgqvp (0, &x1, &x2, &y1, &y2);
  cpgsvp (x2 + 0.02f * (x2 - x1), x2 + 0.1f * (x2 - x1), y1, y2);
  cpgswin (0.9f, 1.1f, 1.f, 100.f);
  giza_render (1, 100, samples, 0, 0, 0, 99, 0., 1., GIZA_EXTEND_PAD, GIZA_FILTER_DEFAULT,
               affine);
  cpgbox ("BC", 0.f, 0, "BCMST", 0.f, 0);
}

/* Panels that each have an image, a color bar and labels, on a page of the default size */
static void
draw_panels (const char *device, int nx, int ny, int is_continued)
{
  static const float transform[6] = { -0.5f, 1.f, 0.f, -0.5f, 0.f, 1.f };
  float data[64 * 64];
  int i;

  for (i = 0; i < 64 * 64; i++)
    data[i] = sinf (0.1f * (float) (i / 64)) * cosf (0.07f * (float) (i % 64));
  CHECK (cpgopen (device) > 0);
  cpgsubp (nx, ny);
  for (i = 0; i < nx * ny; i++)
    {
      cpgpage ();
      cpgvstd ();
      cpgwnad (0.f, 64.f, 0.f, 64.f);
      cpgimag (data, 64, 64, 1, 64, 1, 64, -1.f, 1.f, transform);
      cpgbox ("BCNST", 0.f, 0, "BCNST", 0.f, 0);
      cpglab ("x", "y", "title");
      draw_colour_bar (is_continued);
    }
  cpgclos ();
}

/* An SVG file has a bitmap of each image that is continued beyond its sides, for which all
 * that is there is drawn again. That is not too much for the color bars of a page. A page in
 * Giza's own style has no list. */
static void
check_panels (void)
{
  static const int panels[][2] = { { 1, 1 }, { 2, 1 }, { 2, 2 }, { 3, 2 }, { 3, 3 } };
  bytes_t file;
  size_t i;
  int is_continued, npages;

  for (i = 0; i < sizeof (panels) / sizeof (panels[0]); i++)
    for (is_continued = 0; is_continued < 2; is_continued++)
      {
        draw_panels ("panels.svg/SVG", panels[i][0], panels[i][1], is_continued);
        npages = pages_of_file ("panels.svg", GIZA_DEVICE_SVG);
        if (npages != 1)
          {
            fprintf (stderr, "%d by %d panels, %s: %d\n", panels[i][0], panels[i][1],
                     is_continued ? "bars that are continued" : "cpgwedg", npages);
            failures++;
          }

        CHECK (giza_set_page_style (GIZA_PAGE_STYLE_GIZA) == 0);
        draw_panels ("own.svg/SVG", panels[i][0], panels[i][1], is_continued);
        CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
        file = read_file ("own.svg");
        CHECK (find (&file, "</svg>") != NULL && find (&file, "giza:drawing") == NULL);
        CHECK (find (&file, "<image") != NULL);
        free (file.data);
      }
}

/* A letter that fills the page, in any language, and an image that is continued to do so */
static void
check_padded (void)
{
  const double data[4] = { 0., 0.3, 0.6, 1. }, affine[6] = { 0.5, 0., 0., 0.5, 0., 0. };

  open_device ("letter.pdf/PDF", 7.f);
  cpgsch (30.f);
  cpgtext (0.1f, 0.1f, "\\gb");
  CHECK (Dev[id].drawing->nsteps == 1
         && Dev[id].drawing->steps[0].font->matrix.xx > 3500.);
  cpgclos ();
  CHECK (pages_of_file ("letter.pdf", GIZA_DEVICE_PDF) == 1);

  open_device ("padded.pdf/PDF", 7.f);
  giza_render (2, 2, data, 0, 1, 0, 1, 0., 1., GIZA_EXTEND_PAD, GIZA_FILTER_DEFAULT, affine);
  cpgclos ();
  CHECK (pages_of_file ("padded.pdf", GIZA_DEVICE_PDF) == 1);

  open_device ("padded.svg/SVG", 7.f);
  giza_render (2, 2, data, 0, 1, 0, 1, 0., 1., GIZA_EXTEND_PAD, GIZA_FILTER_DEFAULT, affine);
  cpgclos ();
  CHECK (pages_of_file ("padded.svg", GIZA_DEVICE_SVG) == 1);
}

/* The name of a file of the system with a font, for which fontconfig is asked. Returns 0 if
 * there is none. */
static int
find_font_file (char *name, int size)
{
  FILE *command = popen ("fc-match -f '%{file}\\n' Courier 2> /dev/null", "r");
  int found = command && fgets (name, size, command);

  if (command && pclose (command) != 0)
    found = 0;
  if (found)
    name[strcspn (name, "\n")] = '\0';
  return found && name[0] == '/';
}

/* Write text on a page with a font that a program has chosen by a name. Returns the number of
 * pages in the list of the file, or minus the error, and the warnings when it is closed. */
static int
write_with_font (const char *family, char **messages)
{
  open_device ("font.pdf/PDF", 7.f);
  giza_set_font (family);
  cpgtext (0.1f, 0.5f, "Hamburg");
  catch_messages ();
  cpgclos ();
  *messages = caught_messages ();
  return pages_of_file ("font.pdf", GIZA_DEVICE_PDF);
}

/* A page that has been read from a list, with a text whose font has a name */
static giza_saved_file_t
read_with_font (const char *family)
{
  giza_saved_page_t page;
  const giza_saved_file_t file = { 1, &page };
  giza_saved_file_t read;
  giza_step_font_t *font;
  bytes_t list;

  open_device ("name.pdf/PDF", 7.f);
  cpgtext (0.1f, 0.5f, "Hamburg");
  page = this_page ();
  font = first_step (page.drawing, GIZA_STEP_TEXT)->font;
  free (font->family);
  font->family = strdup (family);
  list = encode (&file);
  CHECK (_giza_saved_decode (list.data, list.length, &read) == 0);
  free (list.data);
  cpgclos ();
  return read;
}

/* If a list has the name of a file for a font, that is not opened: the font is the one for a
 * name that nobody knows */
static void
check_font_names (const char *const *files, int n)
{
  giza_saved_file_t unknown = read_with_font ("no font has this name");
  int i;

  for (i = 0; i < n; i++)
    {
      giza_saved_file_t read = read_with_font (files[i]);

      CHECK (read.npages == 1 && same_pixels (&unknown.pages[0], &read.pages[0], 50.));
      CHECK (read.npages == 1
             && same_file (GIZA_DEVICE_PDF, &unknown.pages[0], &read.pages[0]));
      _giza_saved_free (&read);
    }
  _giza_saved_free (&unknown);
}

/* A program can have a font from a file, whose name is then that of the font. A list with it
 * would be drawn in another font, so there is none. */
static void
check_font_files (void)
{
  static const char link[] = "font of a file";
  char name[1024];
  const char *files[2] = { link, name };
  char *messages;
  int i;

  if (!find_font_file (name, sizeof (name)))
    {
      fprintf (stderr, "no font file was found\n");
      return;
    }
  remove (link);
  CHECK (symlink (name, link) == 0);

  CHECK (write_with_font ("Helvetica", &messages) == 1);
  CHECK (messages && messages[0] == '\0');
  free (messages);

  check_font_names (files, 2);
  for (i = 0; i < 2; i++)
    {
      CHECK (write_with_font (files[i], &messages) == -GIZA_SAVED_FOREIGN);
      CHECK (count (messages, "Warning") == 1 && count (messages, "font from a file") == 1);
      free (messages);
    }
  /* now giza has them */
  check_font_names (files, 2);
}

/* Pages of a program can go far, too, and have a list */
static void
check_extremes (void)
{
  giza_saved_page_t page;
  const giza_saved_file_t file = { 1, &page };
  float x[1000], y[1000];
  bytes_t list;
  int i;

  for (i = 0; i < 1000; i++)
    {
      x[i] = (float) (i % 2);
      y[i] = (float) i / 1000.f;
    }
  open_device ("extremes.pdf/PDF", 10.f);
  cpgsls (4);
  cpgslw (1);
  cpgline (300, x, y);
  cpgsls (1);
  cpgslw (201);
  cpgline (300, x, y);
  cpgsch (20.f);
  cpgtext (0.f, 0.f, "large");
  cpgsch (0.001f);
  cpgtext (0.f, 0.f, "small");
  cpgslw (3);
  cpgswin (0.f, 1.e-4f, 0.f, 1.e-4f);
  cpgline (1000, x, y);
  draw_small_image (1);
  cpgcirc (0.f, 0.f, 0.5f);
  page = this_page ();
  list = encode (&file);
  CHECK (try_list (&list) == 0);
  free (list.data);
  cpgclos ();
}

/*************************************************************
 *
 *  Files
 *
 *************************************************************/

/* The page of the current device as a file with a list, for which the page is pruned */
static bytes_t
file_with_list (int type, bytes_t *list)
{
  giza_saved_page_t page = this_page ();
  const giza_saved_file_t saved = { 1, &page };
  bytes_t file;

  _giza_drawing_prune (page.drawing);
  file = write_page (type, &page);
  *list = encode (&saved);
  CHECK (_giza_saved_put (type, &file.data, &file.length, &saved) == 0);
  return file;
}

/* What _giza_saved_get returns for a copy of a file that has no byte after it, or -1 if there
 * is a list that is not the expected one. If that is NULL any one is right. */
static int
get (int type, const bytes_t *file, const bytes_t *expected)
{
  unsigned char *copy = malloc (file->length > 0 ? file->length : 1);
  giza_saved_file_t saved = { -1, NULL };
  int error;

  memcpy (copy, file->data, file->length);
  error = _giza_saved_get (type, copy, file->length, &saved);
  CHECK (error ? saved.npages == 0 && !saved.pages : saved.npages > 0);
  if (!error && expected)
    {
      bytes_t list = encode (&saved);

      if (!same_bytes (&list, expected))
        error = -1;
      free (list.data);
    }
  _giza_saved_free (&saved);
  free (copy);
  return error;
}

/* The place in a file where the list with all that belongs to it starts and ends */
static void
find_list (int type, const bytes_t *file, const bytes_t *list, size_t *start, size_t *end)
{
  const char *word = type == GIZA_DEVICE_PDF ? "GIZADRAW" : "<metadata>";
  const unsigned char *place = find (file, word);

  CHECK (place != NULL);
  *start = place ? (size_t) (place - file->data) : 0;
  if (type == GIZA_DEVICE_PDF)
    {
      *end = *start + list->length + strlen ("\nendstream\nendobj\n");
      while (*start > 0 && memcmp (file->data + *start, " 0 obj\n", 7) != 0)
        --*start;
      while (*start > 0 && file->data[*start - 1] != '\n')
        --*start;
    }
  else
    *end = file->length - strlen ("</svg>\n");
}

/* A file with a list has it, in one place, until anything in the file changes */
static void
check_file (int type)
{
  giza_saved_page_t page;
  const giza_saved_file_t saved = { 1, &page };
  bytes_t list, file, part, second;
  size_t i, start, end;

  open_device ("file.pdf/PDF", 7.f);
  draw_little ();
  cpgptxt (0.5f, 0.9f, 0.f, 0.5f, MARKS);
  file = file_with_list (type, &list);
  CHECK (get (type, &file, &list) == 0);
  find_list (type, &file, &list, &start, &end);
  for (i = 0; i < file.length; i++)
    {
      part = file;
      part.length = i;
      CHECK (get (type, &part, NULL) == GIZA_SAVED_FOREIGN);
      file.data[i] ^= 1;
      /* a different list is -1 */
      CHECK (get (type, &file, &list) >= 0);
      if (i < start || i >= end)
        CHECK (get (type, &file, &list) == GIZA_SAVED_FOREIGN);
      file.data[i] ^= 1;
    }
  CHECK (get (type, &file, &list) == 0);

  /* of two lists the last one counts */
  draw_line (0.f, 0.3f, 1.f, 0.3f);
  page = this_page ();
  second = encode (&saved);
  CHECK (_giza_saved_put (type, &file.data, &file.length, &saved) == 0);
  CHECK (get (type, &file, &second) == 0);
  CHECK (!same_bytes (&list, &second));
  free (file.data);

  /* a file that is not as cairo writes it stays as it is */
  file = write_page (type, &page);
  CHECK (get (type, &file, NULL) == GIZA_SAVED_FOREIGN);
  part.data = malloc (file.length);
  for (i = 0; i < 40; i++)
    {
      part.length = i < 20 ? file.length - 1 - i : i - 20;
      memcpy (part.data, file.data, part.length);
      CHECK (_giza_saved_put (type, &part.data, &part.length, &saved) == GIZA_SAVED_FOREIGN);
      CHECK (part.length == (i < 20 ? file.length - 1 - i : i - 20));
      CHECK (memcmp (part.data, file.data, part.length) == 0);
    }
  CHECK (_giza_saved_put (GIZA_DEVICE_PS, &file.data, &file.length, &saved)
         == GIZA_SAVED_FOREIGN);
  CHECK (get (GIZA_DEVICE_PS, &file, NULL) == GIZA_SAVED_FOREIGN);

  free (part.data);
  free (file.data);
  free (second.data);
  free (list.data);
  cpgclos ();
}

/* A file with one line and its list, which qpdf has written again. It still has the list. */
static const char qpdfFile[] =
  "%PDF-1.4\n%\277\367\242\376\n1 0 obj\n<< /Pages 3 0 R /PieceInfo << /Giza << /LastModi"
  "fied (D:20261228161146Z) /Private 4 0 R >> >> /Type /Catalog >>\n"
  "endobj\n2 0 obj\n<< /CreationDate (D:20261228091146+00'00) /Producer (cairo 1.18.6 \\("
  "https://cairographics.org\\)) >>\nendobj\n3 0 obj\n<< /Count 1 /Kids [ 5 0 R ] /Type /"
  "Pages >>\nendobj\n4 0 obj\n<< /Checksum <49b5512f> /Type /GizaDrawing /Length 98 /Filt"
  "er /FlateDecode >>\nstream\nx\234s\367\214rt\011r\014gd``\330\007\304\014\275\352\275 "
  "6\0248\300if \311\330\313\310\304\200\027|\260gbd|b\321\367\370\313\377\014\007$:\231Q"
  "a\016\234\206)\305e\004vq\021\250>\025\007\270\0203\007\003\353\2133\226\317\317X\262r"
  "20\234\231\311\276\345\231\003\003\000\020\336!Yendstream\nendobj\n"
  "5 0 obj\n<< /Contents 6 0 R /Group << /CS /DeviceRGB /I true /S /Transparency /Type /G"
  "roup >> /MediaBox [ 0 0 144 144 ] /Parent 3 0 R /Resources 7 0 R /StructParents 0 /Typ"
  "e /Page >>\nendobj\n6 0 obj\n<< /Filter /FlateDecode /Length 53 >>\n"
  "stream\nx\2343T0\000B]C ahb\242\220\234\313U\010\204\006z\006fF\246`)$&PR\077\321@!"
  "\275XA\277\302\\\301%\237+\020\010\001\240\241\015Dendstream\n"
  "endobj\n7 0 obj\n<< /ExtGState << /a0 << /CA 1 /ca 1 >> >> /XObject << /x7 8 0 R >> >>"
  "\nendobj\n8 0 obj\n<< /BBox [ 0 0 2304 2304 ] /Filter /FlateDecode /Resources 9 0 R /S"
  "ubtype /Form /Type /XObject /Length 116 >>\nstream\nx\234EMA\n"
  "\302@\020\273\347\025y\3014\273\243m}\201 xX=x\020\017\242R\020+\254=\370\375\332JYB&"
  "\011\031HFbFt\231oZ.\032\332\225[\224\027\363y\360\3047\252n\020\273\001\342\204\303"
  "\226\325u\316kkj~\021\270\373\361\211\363\2052\361\216 \356\231\031\346\367\377\275"
  "\365eN\215[\255\310\276\330\245{\361\310\204\204\021\256N!*endstream\n"
  "endobj\n9 0 obj\n<< /ExtGState << /a0 << /CA 1 /ca 1 >> /gs0 << /BM /Normal /CA 1.0 /S"
  "Mask /None /ca 1.0 >> >> >>\nendobj\nxref\n0 10\n0000000000 65535 f \n"
  "0000000015 00000 n \n0000000142 00000 n \n0000000257 00000 n \n"
  "0000000316 00000 n \n0000000524 00000 n \n0000000713 00000 n \n"
  "0000000836 00000 n \n0000000921 00000 n \n0000001179 00000 n \n"
  "trailer << /Info 2 0 R /Root 1 0 R /Size 10 /ID [<11acb3c80715f2f790c2a424c68db3a0><11"
  "acb3c80715f2f790c2a424c68db3a0>] >>\nstartxref\n1291\n%%EOF\n";

/* The same of rsvg-convert, which leaves the list out */
static const char rsvgFile[] =
  "<\077xml version=\"1.0\" encoding=\"UTF-8\"\077>\n<svg xmlns=\"http://www.w3.org/2000/"
  "svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"192\" height=\"192\" viewBo"
  "x=\"0 0 192 192\">\n<defs>\n<clipPath id=\"clip-0\">\n<path clip-rule=\"nonzero\" d=\""
  "M 19.199219 19.199219 L 172.800781 19.199219 L 172.800781 172.800781 L 19.199219 172.8"
  "00781 Z M 19.199219 19.199219 \"/>\n</clipPath>\n</defs>\n<g clip-path=\"url(#clip-0)"
  "\">\n<path fill=\"none\" stroke-width=\"5\" stroke-linecap=\"round\" stroke-linejoin="
  "\"round\" stroke=\"rgb(0%, 0%, 0%)\" stroke-opacity=\"1\" stroke-miterlimit=\"10\" d="
  "\"M 199.991871 1800.008216 L 1800.008216 199.991871 \" transform=\"matrix(0.096, 0, 0,"
  " 0.096, 0, 0)\"/>\n</g>\n</svg>\n";

/* A file that another program has written again may show something else than its list */
static void
check_foreign (void)
{
  giza_saved_file_t saved;

  CHECK (_giza_saved_get (GIZA_DEVICE_PDF, (const unsigned char *) qpdfFile,
                          sizeof (qpdfFile) - 1, &saved) == GIZA_SAVED_FOREIGN);
  CHECK (saved.npages == 0 && !saved.pages);
  CHECK (_giza_saved_get (GIZA_DEVICE_SVG, (const unsigned char *) rsvgFile,
                          sizeof (rsvgFile) - 1, &saved) == GIZA_SAVED_FOREIGN);
  CHECK (saved.npages == 0 && !saved.pages);
}

/* A PDF file to which another program has added something, as it does for a remark, in an
 * update of the same form */
static void
check_update (void)
{
  bytes_t list, file;
  char text[600];
  size_t start, end;

  open_device ("update.pdf/PDF", 7.f);
  draw_little ();
  file = file_with_list (GIZA_DEVICE_PDF, &list);
  find_list (GIZA_DEVICE_PDF, &file, &list, &start, &end);
  snprintf (text, sizeof (text), "900 0 obj\n<< /Type /Annot >>\nendobj\n"
            "xref\n0 1\n0000000000 65535 f \n%d 1\n%010zu 00000 n \n900 1\n%010zu 00000 n \n"
            "trailer\n<< /Size 901\n   /Root %d 0 R\n   /Info 1 0 R\n   /Prev 1\n>>\n"
            "startxref\n%zu\n%%%%EOF\n", atoi ((char *) file.data + end), end, file.length,
            atoi ((char *) file.data + end), file.length + 36);
  CHECK (write_bytes (&file, (unsigned char *) text, (unsigned int) strlen (text)) == 0);
  CHECK (memcmp (find (&file, "/Annot >>\nendobj\n") + 17, "xref", 4) == 0);
  CHECK (get (GIZA_DEVICE_PDF, &file, NULL) == GIZA_SAVED_FOREIGN);
  free (file.data);
  free (list.data);
  cpgclos ();
}

/* The list of the current page as it will be in its file */
static bytes_t
list_of_page (void)
{
  giza_saved_page_t page = this_page ();
  const giza_saved_file_t file = { 1, &page };

  _giza_drawing_prune (page.drawing);
  return encode (&file);
}

/* Whether a file has one page, or more, with these lists */
static void
check_list_of_file (const char *name, int type, int npages, const bytes_t *lists)
{
  bytes_t file = read_file (name);
  giza_saved_file_t saved;
  int i;

  CHECK (_giza_saved_get (type, file.data, file.length, &saved) == 0);
  CHECK (saved.npages == npages);
  for (i = 0; i < npages && i < saved.npages; i++)
    {
      const giza_saved_file_t one = { 1, &saved.pages[i] };
      bytes_t list = encode (&one);

      CHECK (same_bytes (&list, &lists[i]));
      free (list.data);
    }
  _giza_saved_free (&saved);
  free (file.data);
}

/* The files of the devices */
static void
check_devices (void)
{
  bytes_t lists[2], file;

  open_device ("two.pdf/PDF", 7.f);
  draw_page ();
  lists[0] = list_of_page ();
  cpgpap (5.f, 1.4f);
  cpgpage ();
  draw_little ();
  lists[1] = list_of_page ();
  CHECK (fabs (this_page ().width - 5.) < 1e-6 && fabs (this_page ().height - 7.) < 1e-6);
  cpgclos ();
  check_list_of_file ("two.pdf", GIZA_DEVICE_PDF, 2, lists);
  file = read_file ("two.pdf");
  CHECK (file.data && memcmp (file.data, "%PDF-1.4\n", 9) == 0);
  free (file.data);
  free (lists[0].data);
  free (lists[1].data);

  open_device ("two.svg/VSVG", 5.f);
  draw_page ();
  lists[0] = list_of_page ();
  cpgpage ();
  draw_little ();
  lists[1] = list_of_page ();
  cpgclos ();
  check_list_of_file ("two.svg", GIZA_DEVICE_VSVG, 1, &lists[0]);
  check_list_of_file ("two.svg_2", GIZA_DEVICE_VSVG, 1, &lists[1]);
  free (lists[0].data);
  free (lists[1].data);

  /* a page that was only started, which does not replace a file */
  remove ("blank.pdf");
  open_device ("blank.pdf/VPDF", 5.f);
  cpgpage ();
  lists[0] = list_of_page ();
  cpgclos ();
  check_list_of_file ("blank.pdf", GIZA_DEVICE_VPDF, 1, lists);
  free (lists[0].data);

  open_device ("page.ps/PS", 5.f);
  draw_page ();
  cpgclos ();
  file = read_file ("page.ps");
  CHECK (find (&file, "GIZADRAW") == NULL && find (&file, "giza:drawing") == NULL);
  free (file.data);
}

/* A page that is not kept as a list for lack of memory is in the file, which has none */
static void
check_no_list (const char *device, const char *name, int type)
{
  char *messages;
  bytes_t file;

  open_device (device, 5.f);
  _giza_drawing_destroy (Dev[id].drawing);
  Dev[id].drawing = NULL;
  draw_line (0.f, 0.f, 1.f, 1.f);
  if (type == GIZA_DEVICE_PDF)
    cpgpage ();
  draw_line (0.f, 0.f, 1.f, 1.f);
  catch_messages ();
  cpgclos ();
  messages = caught_messages ();
  CHECK (count (messages, "Warning") == 1 && count (messages, name) == 1);
  file = read_file (name);
  CHECK (find (&file, "GIZADRAW") == NULL && find (&file, "giza:drawing") == NULL);
  CHECK (get (type, &file, NULL) == GIZA_SAVED_FOREIGN);
  free (file.data);
  free (messages);
}

int
main (void)
{
  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  set_limits ();
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
  check_same ();
  check_special ();
  check_empty ();
  check_size ();
  check_damaged ();
  check_large_image ();
  check_unsound ();
  check_pictures ();
  check_characters ();
  check_panels ();
  check_padded ();
  check_font_files ();
  check_extremes ();
  check_file (GIZA_DEVICE_PDF);
  check_file (GIZA_DEVICE_SVG);
  check_update ();
  check_foreign ();
  check_devices ();
  check_no_list ("none.pdf/PDF", "none.pdf", GIZA_DEVICE_PDF);
  check_no_list ("none.svg/SVG", "none.svg", GIZA_DEVICE_SVG);

  return failures;
}
