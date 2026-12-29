/* giza - a scientific plotting library built on cairo
 *
 * Letters are smoothed in gray, also if fontconfig asks for the red, green and blue parts of
 * the pixels of a screen to be used, or the context of a caller does. The test has settings
 * of its own for fontconfig, so that the result is that of any system.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-drawing-private.h"
#include "giza-set-font-private.h"

#include <cairo/cairo.h>
#include <cpgplot.h>
#include <giza.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-gray-text.dir"

/* A link to the file of a font there. In Giza's own style the name of a font loses its end
 * when text is drawn if it is long. */
#define FONT_FILE "font"

/* The device units of PGPLOT's pages in a pixel of an image that such a page is drawn on */
#define UNITS_PER_PIXEL 10

/* Rules by which fontconfig asks for colors. The first one is only for a system that says
 * nothing, and comes before its settings. The others take the place of what it says. */
static const struct
{
  const char *before, *after;
} rules[] = {
  { "<match target=\"pattern\"><edit name=\"rgba\" mode=\"append\"><const>rgb</const></edit>"
    "</match>", "" },
  { "", "<match target=\"pattern\"><edit name=\"rgba\" mode=\"assign\"><const>rgb</const></edit>"
    "</match>" },
  { "", "<match target=\"font\"><edit name=\"rgba\" mode=\"assign\"><const>rgb</const></edit>"
    "</match>" }
};

#define N_RULES ((int) (sizeof (rules) / sizeof (rules[0])))

/* Let fontconfig have the settings of the system, whose fonts are needed, and a rule */
static void
write_settings (int rule)
{
  const char *system_file = getenv ("FONTCONFIG_FILE");
  char path[4096] = "";
  const size_t length = getcwd (path, sizeof (path) - 20) ? strlen (path) : 0;
  FILE *fp = fopen ("settings.conf", "w");

  CHECK (fp != NULL && length > 0);
  if (!fp || length == 0)
    exit (1);
  /* a name without a directory is that of a file in the directory of the system's settings */
  fprintf (fp, "<?xml version=\"1.0\"?>\n<!DOCTYPE fontconfig SYSTEM \"fonts.dtd\">\n"
           "<fontconfig>\n%s\n<include ignore_missing=\"yes\">%s</include>\n%s\n</fontconfig>\n",
           rules[rule].before, system_file && system_file[0] ? system_file : "fonts.conf",
           rules[rule].after);
  fclose (fp);
  snprintf (path + length, sizeof (path) - length, "/settings.conf");
  setenv ("FONTCONFIG_FILE", path, 1);
}

/* The number of pixels whose red, green and blue are not equal, or -1 if there is no text */
static int
coloured_pixels (cairo_surface_t *image)
{
  const unsigned char *first = cairo_image_surface_get_data (image), *row = first;
  const int width = cairo_image_surface_get_width (image);
  const int height = cairo_image_surface_get_height (image);
  int x, y, coloured = 0, drawn = 0;

  CHECK (cairo_surface_status (image) == CAIRO_STATUS_SUCCESS);
  for (y = 0; row && y < height; y++, row += cairo_image_surface_get_stride (image))
    for (x = 0; x < width; x++)
      {
        const unsigned char *pixel = row + 4 * x;

        coloured += pixel[0] != pixel[1] || pixel[1] != pixel[2];
        drawn += memcmp (pixel, first, 4) != 0;
      }
  return drawn > 100 ? coloured : -1;
}

/* A white image and a context for it, which the caller frees */
static cairo_t *
new_paper (int width, int height, cairo_surface_t **image)
{
  cairo_t *context;

  *image = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, width, height);
  context = cairo_create (*image);
  cairo_set_source_rgb (context, 1., 1., 1.);
  cairo_paint (context);
  cairo_set_source_rgb (context, 0., 0., 0.);
  return context;
}

/* Text in all fonts, upright and at an angle, with numbers and a superscript. It is black on
 * white, or white on black. */
static void
draw_text (int is_white)
{
  const float paper = is_white ? 0.f : 1.f, ink = is_white ? 1.f : 0.f;
  int font;

  cpgscr (0, paper, paper, paper);
  cpgscr (1, ink, ink, ink);
  cpgpage ();
  cpgsvp (0.1f, 0.9f, 0.1f, 0.9f);
  cpgswin (0.f, 10.f, 0.f, 10.f);
  cpgbox ("BCNST", 0.f, 0, "BCNSTV", 0.f, 0);
  for (font = 1; font <= 4; font++)
    {
      cpgscf (font);
      cpgsch (1.f);
      cpgtext (0.5f, 2.f * (float) font, "Hamburg x\\u2\\d \\ga");
      cpgsch (2.5f);
      cpgptxt (6.f, 2.f * (float) font - 1.5f, 20.f, 0.f, "Million");
    }
}

static void
check_file (int style)
{
  int is_white;

  CHECK (giza_set_page_style (style) == 0);
  for (is_white = 0; is_white < 2; is_white++)
    {
      cairo_surface_t *image;

      CHECK (cpgopen ("a.png/PNG") > 0);
      draw_text (is_white);
      cpgclos ();

      image = cairo_image_surface_create_from_png ("a.png");
      CHECK (coloured_pixels (image) == 0);
      cairo_surface_destroy (image);
    }
}

/* Text that is drawn again, from the list of what is on a page */
static void
check_list (void)
{
  cairo_surface_t *image;
  cairo_t *context;

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
  CHECK (cpgopen ("a.pdf/PDF") > 0);
  draw_text (0);
  context = new_paper (Dev[id].width / UNITS_PER_PIXEL, Dev[id].height / UNITS_PER_PIXEL, &image);
  cairo_scale (context, 1. / UNITS_PER_PIXEL, 1. / UNITS_PER_PIXEL);
  CHECK (Dev[id].drawing != NULL);
  if (Dev[id].drawing)
    _giza_drawing_replay (Dev[id].drawing, context);
  cairo_destroy (context);
  cpgclos ();

  cairo_surface_flush (image);
  CHECK (coloured_pixels (image) == 0);
  cairo_surface_destroy (image);
}

/* Make FONT_FILE, for which fontconfig is asked for a font of the system. Returns 0 if there
 * is none. */
static int
link_font_file (void)
{
  char name[1024] = "";
  FILE *command = popen ("fc-match -f '%{file}\\n' Courier 2> /dev/null", "r");
  int found = command && fgets (name, sizeof (name), command);

  if (command && pclose (command) != 0)
    found = 0;
  name[strcspn (name, "\n")] = '\0';
  unlink (FONT_FILE);
  return found && name[0] == '/' && symlink (name, FONT_FILE) == 0;
}

/* Text on the context of a caller that asks for colors, in a font of the system and in one
 * from a file, which has no settings. The context has its own options again after that. */
static void
check_context (void)
{
  cairo_font_options_t *options = cairo_font_options_create ();
  cairo_surface_t *image;
  int from_file;

  cairo_font_options_set_antialias (options, CAIRO_ANTIALIAS_SUBPIXEL);
  cairo_font_options_set_subpixel_order (options, CAIRO_SUBPIXEL_ORDER_RGB);
  CHECK (giza_open_device_size_cairo (800., 600., GIZA_UNITS_PIXELS) > 0);
  for (from_file = 0; from_file < 2; from_file++)
    {
      cairo_t *context;

      if (from_file && !link_font_file ())
        {
          fprintf (stderr, "no font file was found\n");
          break;
        }

      context = new_paper (800, 600, &image);
      cairo_set_font_options (context, options);
      CHECK (giza_set_cairo_context (context) == 0);
      giza_set_font (from_file ? FONT_FILE : "Times");
      giza_set_character_height (4.);
      giza_text (0.1, 0.5, "Hamburg");
      CHECK (Dev[id].Font && Dev[id].Font->from_file == from_file);
      giza_release_cairo_context ();
      cairo_surface_flush (image);
      CHECK (coloured_pixels (image) == 0);

      cairo_get_font_options (context, options);
      CHECK (cairo_font_options_get_antialias (options) == CAIRO_ANTIALIAS_SUBPIXEL);
      cairo_destroy (context);
      cairo_surface_destroy (image);
    }
  giza_close_device ();
  cairo_font_options_destroy (options);
}

/* Says so if the settings have no effect on what Cairo draws by itself, as it may have been
 * built without fontconfig, and nothing is tested then */
static void
report_effect (int rule)
{
  cairo_font_face_t *font = _giza_resolve_font ("Times", CAIRO_FONT_SLANT_NORMAL,
                                                CAIRO_FONT_WEIGHT_NORMAL, NULL);
  cairo_surface_t *image;
  cairo_t *context = new_paper (300, 100, &image);

  cairo_set_font_face (context, font);
  cairo_set_font_size (context, 40.);
  cairo_move_to (context, 10., 60.);
  cairo_show_text (context, "Hamburg");
  cairo_destroy (context);
  cairo_font_face_destroy (font);

  cairo_surface_flush (image);
  if (coloured_pixels (image) == 0)
    fprintf (stderr, "rule %d of fontconfig has no effect\n", rule);
  cairo_surface_destroy (image);
}

static void
check_rule (int rule)
{
  write_settings (rule);
  report_effect (rule);
  check_file (GIZA_PAGE_STYLE_GIZA);
  check_file (GIZA_PAGE_STYLE_PGPLOT);
  check_list ();
  check_context ();
}

int
main (void)
{
  int rule;

  unsetenv ("PGPLOT_BACKGROUND");
  unsetenv ("PGPLOT_FOREGROUND");
  unsetenv ("PGPLOT_PS_FONT");
  unsetenv ("GIZA_FONT");

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  /* a program reads the settings once, so each of them has its own */
  for (rule = 0; rule < N_RULES; rule++)
    {
      const pid_t child = fork ();
      int status = 1;

      if (child == 0)
        {
          failures = 0;
          check_rule (rule);
          exit (failures != 0);
        }
      if (child < 0 || waitpid (child, &status, 0) != child || status != 0)
        {
          fprintf (stderr, "rule %d of fontconfig: failed\n", rule);
          failures++;
        }
    }
  return failures != 0;
}
