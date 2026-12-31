/* giza - a scientific plotting library built on cairo
 *
 * PGPLOT's pages for PostScript, PDF and SVG files: their size and place on
 * the paper, the names of the files, and the thickness of lines.
 *
 * The bounding boxes expected are those of PGPLOT's psdriv.f, in points, and
 * are met to within a point on each side.
 */
#include "check.h"

#include <cairo/cairo.h>
#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-page-pgplot.dir"

typedef struct
{
  int x1, y1, x2, y2;
} box_t;

/* The file name in a device specification */
static const char *
file_of (const char *device)
{
  static char name[2][64];
  static int which;
  const char *slash = strrchr (device, '/');

  which = !which;
  snprintf (name[which], sizeof (name[which]), "%.*s",
            (int) (slash - device), device);
  return name[which];
}

static int
exists (const char *path)
{
  return access (path, F_OK) == 0;
}

static int
near (double a, double b)
{
  return fabs (a - b) < 1.e-3;
}

/* Open a device whose file does not exist yet */
static int
open_new (const char *device)
{
  const char *file = file_of (device);
  int devid;

  if (file[0] != '\0')
    unlink (file);
  devid = cpgopen (device);
  CHECK (devid > 0);
  return devid;
}

/* Make world coordinates inches from the lower left corner of the page */
static void
use_inches (float *width, float *height)
{
  float x1, y1;

  cpgqvsz (1, &x1, width, &y1, height);
  cpgsvp (0., 1., 0., 1.);
  cpgswin (0., *width, 0., *height);
  cpgsfs (2);
}

/* Outline the 1 inch square at the lower left of the page */
static void
draw_corner (void)
{
  float width, height;

  use_inches (&width, &height);
  cpgrect (0., 1., 0., 1.);
}

/* Outline the whole of the page */
static void
draw_full (void)
{
  float width, height;

  use_inches (&width, &height);
  cpgrect (0., width, 0., height);
}

/* Files with one page. The name of the file is returned. */
static const char *
corner_box (const char *device)
{
  open_new (device);
  draw_corner ();
  cpgclos ();
  return file_of (device);
}

static const char *
full_box (const char *device)
{
  open_new (device);
  draw_full ();
  cpgclos ();
  return file_of (device);
}

/* The nth box in a PostScript file with the given name, counting from 1.
 * Returns 0 if there is none or it is not four numbers. */
static int
read_box (const char *file, const char *name, int n, box_t *box)
{
  char *text = slurp (file);
  const char *line = text;
  int found = 0;

  while (line && (line = strstr (line, name)) && --n > 0)
    line += strlen (name);
  if (line)
    found = sscanf (line + strlen (name), "%d %d %d %d",
                    &box->x1, &box->y1, &box->x2, &box->y2) == 4;
  free (text);
  return found;
}

static int
box_is (const char *file, const char *name, int n, int x1, int y1, int x2, int y2)
{
  box_t box = { 0, 0, 0, 0 };

  if (read_box (file, name, n, &box)
      && abs (box.x1 - x1) <= 1 && abs (box.y1 - y1) <= 1
      && abs (box.x2 - x2) <= 1 && abs (box.y2 - y2) <= 1)
    return 1;

  fprintf (stderr, "%s %s %d %d %d %d, not %d %d %d %d\n", file, name,
           box.x1, box.y1, box.x2, box.y2, x1, y1, x2, y2);
  return 0;
}

static int
bbox_is (const char *file, int x1, int y1, int x2, int y2)
{
  return box_is (file, "%%BoundingBox:", 1, x1, y1, x2, y2);
}

static int
page_bbox_is (const char *file, int page, int x1, int y1, int x2, int y2)
{
  return box_is (file, "%%PageBoundingBox:", page, x1, y1, x2, y2);
}

/* The number of times word occurs in a file, which must exist and may hold
 * any bytes */
static int
count_in (const char *file, const char *word)
{
  const size_t length = strlen (word);
  char *text = slurp (file);
  struct stat info;
  size_t i;
  int n = 0;

  if (!text || stat (file, &info) != 0)
    {
      free (text);
      return -1;
    }
  for (i = 0; i + length <= (size_t) info.st_size; i++)
    n += memcmp (text + i, word, length) == 0;
  free (text);
  return n;
}

/* Where PGPLOT puts the page on the paper */
static void
check_layout (void)
{
  char *ps;
  box_t box;

  CHECK (bbox_is (corner_box ("c.ps/CPS"), 514, 18, 587, 91));
  CHECK (bbox_is (corner_box ("c.ps/PS"), 514, 18, 587, 91));
  CHECK (bbox_is (corner_box ("c.ps/VCPS"), 25, 18, 98, 91));
  CHECK (bbox_is (corner_box ("c.ps/VPS"), 25, 18, 98, 91));
  CHECK (bbox_is (full_box ("f.ps/CPS"), 25, 18, 587, 775));
  CHECK (bbox_is (full_box ("f.ps/VCPS"), 25, 18, 587, 775));

  ps = slurp (corner_box ("landscape.ps/CPS"));
  CHECK (ps && strncmp (ps, "%!PS-Adobe-3.0 EPSF-3.0", 23) == 0);
  CHECK (count (ps, "%%Orientation: Landscape") == 1);
  CHECK (count (ps, "%%Pages: 1") == 1);
  free (ps);
  CHECK (count_in (corner_box ("portrait.ps/VCPS"), "%%Orientation: Portrait") == 1);

  setenv ("PGPLOT_PS_WIDTH", "4000", 1);
  setenv ("PGPLOT_PS_HEIGHT", "5000", 1);
  setenv ("PGPLOT_PS_HOFFSET", "1000", 1);
  setenv ("PGPLOT_PS_VOFFSET", "2000", 1);
  CHECK (bbox_is (full_box ("s.ps/CPS"), 72, 144, 361, 505));
  CHECK (bbox_is (full_box ("s.ps/VCPS"), 72, 144, 361, 505));
  /* the size applies to other files, and the offsets do not */
  CHECK (count_in (full_box ("s.svg/VSVG"), "viewBox=\"0 0 288 360\"") == 1);
  CHECK (count_in (full_box ("s.svg/SVG"), "viewBox=\"0 0 360 288\"") == 1);
  /* the paper is as large as it needs to be */
  setenv ("PGPLOT_PS_WIDTH", "9000", 1);
  setenv ("PGPLOT_PS_HEIGHT", "12000", 1);
  CHECK (bbox_is (full_box ("s.ps/VCPS"), 72, 144, 720, 1008));
  CHECK (bbox_is (full_box ("s.ps/CPS"), 72, 144, 720, 1008));
  /* a size must be positive */
  setenv ("PGPLOT_PS_WIDTH", "0", 1);
  setenv ("PGPLOT_PS_HEIGHT", "tall", 1);
  unsetenv ("PGPLOT_PS_HOFFSET");
  unsetenv ("PGPLOT_PS_VOFFSET");
  CHECK (bbox_is (full_box ("s.ps/CPS"), 25, 18, 587, 775));
  unsetenv ("PGPLOT_PS_WIDTH");
  unsetenv ("PGPLOT_PS_HEIGHT");

  setenv ("PGPLOT_PS_BBOX", "MAX", 1);
  CHECK (count_in (corner_box ("m.ps/CPS"), "%%BoundingBox: 25 18 587 774") == 1);
  CHECK (count_in ("m.ps", "%%BoundingBox:") == 1);
  setenv ("PGPLOT_PS_BBOX", "maximum", 1);
  CHECK (count_in (corner_box ("m.ps/VCPS"), "%%BoundingBox: 25 18 587 774") == 1);
  unsetenv ("PGPLOT_PS_BBOX");
  CHECK (read_box (corner_box ("m.ps/CPS"), "%%BoundingBox:", 1, &box) && box.x1 > 500);
}

/* The size of the page as the caller sees it */
static void
check_size (void)
{
  float x1, x2, y1, y2;

  open_new ("q.ps/CPS");
  cpgqvsz (1, &x1, &x2, &y1, &y2);
  CHECK (near (x2 - x1, 10.5) && near (y2 - y1, 7.8));
  cpgqvsz (3, &x1, &x2, &y1, &y2);
  CHECK (near (x2 - x1, 10500) && near (y2 - y1, 7800));
  cpgclos ();

  open_new ("q.ps/VCPS");
  cpgqvsz (1, &x1, &x2, &y1, &y2);
  CHECK (near (x2 - x1, 7.8) && near (y2 - y1, 10.5));
  cpgclos ();

  CHECK (count_in (corner_box ("q.svg/SVG"), "viewBox=\"0 0 756 561.6\"") == 1);
  CHECK (count_in (corner_box ("v.svg/VSVG"), "viewBox=\"0 0 561.6 756\"") == 1);
  /* in points, and not in pixels, which are 3/4 of a point */
  CHECK (count_in ("q.svg", "width=\"756pt\" height=\"561.6pt\"") == 1);
  CHECK (count_in ("v.svg", "width=\"561.6pt\" height=\"756pt\"") == 1);

  /* a size given when the device is opened */
  unlink ("q.ps");
  CHECK (giza_open_device_size ("q.ps/CPS", "pgplot", 152.4, 76.2, GIZA_UNITS_MM) > 0);
  cpgqvsz (1, &x1, &x2, &y1, &y2);
  CHECK (near (x2 - x1, 6) && near (y2 - y1, 3));
  draw_full ();
  cpgclos ();
  CHECK (bbox_is ("q.ps", 25, 18, 242, 451));
}

/* PGPAP. As in psdriv.f, the top of a landscape page stays in place. */
static void
check_paper (void)
{
  float x1, x2, y1, y2;

  open_new ("a.ps/CPS");
  cpgpap (6., 0.5);
  cpgqvsz (1, &x1, &x2, &y1, &y2);
  CHECK (near (x2 - x1, 6) && near (y2 - y1, 3));
  cpgpage ();
  draw_corner ();
  cpgclos ();
  CHECK (bbox_is ("a.ps", 169, 18, 242, 91));
  CHECK (count_in ("a.ps", "%%Pages: 1") == 1);

  open_new ("a.ps/VCPS");
  cpgpap (6., 0.5);
  draw_full ();
  cpgclos ();
  CHECK (bbox_is ("a.ps", 25, 18, 458, 235));

  /* larger than the paper */
  open_new ("a.ps/CPS");
  cpgpap (14., 0.7);
  draw_full ();
  cpgclos ();
  CHECK (bbox_is ("a.ps", 25, 18, 732, 1027));

  open_new ("a.svg/SVG");
  cpgpap (5., 0.5);
  draw_full ();
  cpgclos ();
  CHECK (count_in ("a.svg", "viewBox=\"0 0 360 180\"") == 1);

  /* between pages: what is drawn already keeps its size and place */
  open_new ("a.ps/CPS");
  cpgslw (3);
  draw_corner ();
  cpgpap (4., 0.5);
  cpgpage ();
  draw_full ();
  cpgclos ();
  CHECK (count_in ("a.ps", "%%Pages: 2") == 1);
  CHECK (page_bbox_is ("a.ps", 1, 514, 18, 587, 91));
  CHECK (page_bbox_is ("a.ps", 2, 25, 18, 170, 307));
  /* the box of the file is around both */
  CHECK (bbox_is ("a.ps", 25, 18, 587, 307));

  /* and without a call of PGPAGE, which starts a page all the same */
  open_new ("a.ps/VCPS");
  draw_corner ();
  cpgpap (4., 0.5);
  draw_full ();
  cpgclos ();
  CHECK (count_in ("a.ps", "%%Pages: 2") == 1);
  CHECK (page_bbox_is ("a.ps", 1, 25, 18, 98, 91));
  CHECK (page_bbox_is ("a.ps", 2, 25, 18, 314, 163));

  /* the first panel is used first */
  open_new ("a.ps/VCPS");
  cpgsubp (1, 2);
  cpgpap (6., 1.);
  cpgpage ();
  draw_full ();
  cpgclos ();
  CHECK (bbox_is ("a.ps", 25, 233, 458, 451));
}

/* PGPAP gives a page of the size expected, in inches, and as pgpap.f does sets
 * the character height to 1 and the standard viewport */
static void
paper_is (const char *device, float paper_width, float aspect,
          double width, double height)
{
  float x1, x2, y1, y2, ch;
  float before[4], after[4];
  int i;

  open_new (device);
  cpgsch (2.);
  cpgsvp (0.2, 0.3, 0.4, 0.5);
  cpgpap (paper_width, aspect);

  cpgqvsz (1, &x1, &x2, &y1, &y2);
  CHECK (near (x2 - x1, width) && near (y2 - y1, height));
  if (!near (x2 - x1, width) || !near (y2 - y1, height))
    fprintf (stderr, "%s: %g by %g inches, not %g by %g\n", device,
             x2 - x1, y2 - y1, width, height);

  cpgqch (&ch);
  CHECK (near (ch, 1.));
  cpgqvp (0, &before[0], &before[1], &before[2], &before[3]);
  cpgsch (1.);
  cpgvstd ();
  cpgqvp (0, &after[0], &after[1], &after[2], &after[3]);
  for (i = 0; i < 4; i++)
    CHECK (near (before[i], after[i]));
  cpgclos ();
}

/* PGPAP ignores arguments that are not valid */
static void
paper_is_ignored (float paper_width, float aspect)
{
  float x1, x2, y1, y2, ch;

  open_new ("a.ps/CPS");
  cpgsch (2.);
  draw_corner ();
  cpgpap (paper_width, aspect);
  cpgqvsz (1, &x1, &x2, &y1, &y2);
  CHECK (near (x2 - x1, 10.5) && near (y2 - y1, 7.8));
  cpgqch (&ch);
  CHECK (near (ch, 2.));
  cpgqvp (0, &x1, &x2, &y1, &y2);
  CHECK (near (x1, 0.) && near (x2, 1.) && near (y1, 0.) && near (y2, 1.));
  draw_full ();
  cpgclos ();
  CHECK (count_in ("a.ps", "%%Pages: 1") == 1);
}

/* The rest of what pgpap.f does */
static void
check_paper_shape (void)
{
  /* the largest page of a shape: the page is 0.743 or 1.346 times as high as
   * it is wide */
  paper_is ("a.ps/CPS", 0., 0.5, 10.5, 5.25);
  paper_is ("a.ps/CPS", 0., 1., 7.8, 7.8);
  paper_is ("a.ps/CPS", 0., 2., 3.9, 7.8);
  paper_is ("a.ps/VCPS", 0., 0.5, 7.8, 3.9);
  paper_is ("a.ps/VCPS", 0., 1., 7.8, 7.8);
  paper_is ("a.ps/VCPS", 0., 2., 5.25, 10.5);
  paper_is ("a.pdf/PDF", 0., 1., 7.8, 7.8);
  paper_is ("a.svg/VSVG", 0., 0.5, 7.8, 3.9);
  paper_is ("a.ps/CPS", 4., 1.5, 4., 6.);

  open_new ("a.ps/CPS");
  cpgpap (0., 1.);
  draw_full ();
  cpgclos ();
  CHECK (bbox_is ("a.ps", 25, 18, 587, 580));

  /* the size set by PGPAP does not limit the next, until it has been used */
  open_new ("a.ps/CPS");
  cpgpap (4., 0.5);
  cpgpap (0., 1.);
  draw_full ();
  cpgclos ();
  CHECK (bbox_is ("a.ps", 25, 18, 587, 580));

  /* psdriv.f takes the size of the last page drawn on as its default */
  open_new ("a.ps/CPS");
  cpgpap (4., 0.5);
  draw_corner ();
  cpgpap (0., 1.);
  draw_full ();
  cpgclos ();
  CHECK (page_bbox_is ("a.ps", 1, 97, 18, 170, 91));
  CHECK (page_bbox_is ("a.ps", 2, 25, 18, 170, 163));

  paper_is_ignored (-1., 1.);
  paper_is_ignored (4., 0.);
  paper_is_ignored (0., -1.);
}

/* Pages are counted as they are drawn on */
static void
check_pages (void)
{
  int page;

  open_new ("p.ps/CPS");
  for (page = 0; page < 3; page++)
    {
      cpgpage ();
      draw_corner ();
    }
  cpgclos ();
  CHECK (count_in ("p.ps", "%%Pages: 3") == 1);
  CHECK (page_bbox_is ("p.ps", 3, 514, 18, 587, 91));

  open_new ("p.ps/VCPS");
  cpgpage ();
  draw_corner ();
  cpgpage ();
  cpgpage ();
  draw_full ();
  cpgpage ();
  cpgclos ();
  CHECK (count_in ("p.ps", "%%Pages: 2") == 1);

  /* a page on which nothing is drawn */
  open_new ("empty.ps/CPS");
  cpgpage ();
  cpgclos ();
  CHECK (count_in ("empty.ps", "%%Pages: 1") == 1);
  CHECK (count_in ("empty.ps", "%%BoundingBox: 0 0 0 0") == 1);

  open_new ("empty.pdf/PDF");
  cpgpage ();
  cpgclos ();
  /* after what cairo writes comes the list of what is drawn */
  CHECK (count_in ("empty.pdf", "%%EOF") == 2);

  open_new ("empty.svg/SVG");
  cpgpage ();
  cpgclos ();
  CHECK (count_in ("empty.svg", "</svg>") == 1);

  /* erasing covers the whole of the page, in color 0 */
  open_new ("e.ps/CPS");
  cpgsci (2);
  draw_corner ();
  cpgeras ();
  cpgclos ();
  CHECK (bbox_is ("e.ps", 25, 18, 587, 775));

  /* also of an empty page, which is then output */
  open_new ("e.ps/CPS");
  cpgscr (0, 0., 0., 0.5);
  cpgpage ();
  cpgeras ();
  draw_corner ();
  cpgclos ();
  CHECK (bbox_is ("e.ps", 25, 18, 587, 775));
  CHECK (count_in ("e.ps", "0 0 0.5 rg") >= 1);
  CHECK (count_in ("e.ps", "%%Pages: 1") == 1);

  open_new ("e.ps/VCPS");
  cpgeras ();
  cpgpage ();
  draw_corner ();
  cpgclos ();
  CHECK (count_in ("e.ps", "%%Pages: 2") == 1);
  CHECK (page_bbox_is ("e.ps", 1, 25, 18, 587, 775));
  CHECK (page_bbox_is ("e.ps", 2, 25, 18, 98, 91));

  /* a new page is not painted, whatever color 0 is */
  open_new ("e.ps/VCPS");
  cpgscr (0, 0., 0., 0.5);
  cpgpage ();
  draw_corner ();
  cpgpage ();
  draw_corner ();
  cpgclos ();
  CHECK (page_bbox_is ("e.ps", 1, 25, 18, 98, 91));
  CHECK (page_bbox_is ("e.ps", 2, 25, 18, 98, 91));
}

static void
check_names (void)
{
  static const char *files[] = {
    "pgplot.ps", "pgplot.pdf", "pgplot.svg", "plain", "plain.pdf", "x.pdf",
    "s.svg", "s_1.svg", "s_2.svg", "s_0000.svg", "s_0001.svg", "my plot.v2",
    "h.svg", "h_2.svg"
  };
  const float data[] = { 1.f, 3.f, 3.f, 5.f, 7.f };
  char name[64];
  int length = sizeof (name);
  size_t i;

  for (i = 0; i < sizeof (files) / sizeof (files[0]); i++)
    unlink (files[i]);

  corner_box ("/CPS");
  corner_box ("/PDF");
  corner_box ("/SVG");
  CHECK (exists ("pgplot.ps") && exists ("pgplot.pdf") && exists ("pgplot.svg"));

  corner_box ("plain/PDF");
  CHECK (exists ("plain") && !exists ("plain.pdf"));
  corner_box ("my plot.v2/CPS");
  CHECK (exists ("my plot.v2"));

  CHECK (cpgopen ("x.pdf") > 0);
  cpgqinf ("FILE", name, &length);
  CHECK (strcmp (name, "x.pdf") == 0);
  cpgpage ();
  cpgclos ();
  CHECK (exists ("x.pdf"));

  CHECK (cpgopen ("/CPS") > 0);
  length = sizeof (name);
  cpgqinf ("FILE", name, &length);
  CHECK (strcmp (name, "pgplot.ps") == 0);
  cpgclos ();

  open_new ("s.svg/SVG");
  draw_corner ();
  cpgpage ();
  draw_full ();
  cpgclos ();
  CHECK (exists ("s.svg") && exists ("s_2.svg") && !exists ("s_1.svg"));
  CHECK (!exists ("s_0000.svg") && !exists ("s_0001.svg"));
  CHECK (count_in ("s.svg", "</svg>") == 1 && count_in ("s_2.svg", "</svg>") == 1);

  /* a histogram is something on the first page */
  open_new ("h.svg/SVG");
  cpgswin (0., 10., 0., 5.);
  cpghist (5, data, 0., 10., 5, 1);
  cpgpage ();
  draw_full ();
  cpgclos ();
  CHECK (exists ("h.svg") && exists ("h_2.svg"));
}

/* A file that cannot be written leaves the other device in use */
static void
check_failure (void)
{
  int first, now;

  first = open_new ("ok.ps/CPS");
  CHECK (cpgopen ("no/such/dir/x.ps/CPS") <= 0);
  CHECK (cpgopen ("no/such/dir/x.pdf") <= 0);
  CHECK (cpgopen ("no/such/dir/x.svg/SVG") <= 0);
  cpgqid (&now);
  CHECK (now == first);
  draw_corner ();
  cpgclos ();
  CHECK (bbox_is ("ok.ps", 514, 18, 587, 91));
}

/* Two devices open at once each keep their own page */
static int
interleaved_boxes_match (const char *landscape, const char *portrait)
{
  const int one = open_new (landscape);
  const int two = open_new (portrait);
  float width, height;
  int ok;

  cpgslct (one);
  use_inches (&width, &height);
  cpgrect (0., 0.5, 0., 0.5);
  cpgslct (two);
  use_inches (&width, &height);
  cpgrect (0., 0.5, 0., 0.5);
  cpgslct (one);
  cpgrect (0.5, 1., 0.5, 1.);
  cpgslct (two);
  cpgrect (0.5, 2., 0.5, 1.);
  cpgclos ();
  cpgslct (one);
  cpgclos ();

  ok = bbox_is (file_of (landscape), 514, 18, 587, 91);
  return bbox_is (file_of (portrait), 25, 18, 170, 91) && ok;
}

/* Whether the sides of a box in whole points fit something of this size */
static int
fits (box_t box, double width, double height)
{
  const int x = box.x2 - box.x1, y = box.y2 - box.y1;

  if (x >= floor (width) && x <= ceil (width) + 1
      && y >= floor (height) && y <= ceil (height) + 1)
    return 1;

  fprintf (stderr, "%d by %d points, not %g by %g\n", x, y, width, height);
  return 0;
}

/* The bounding box of a mark drawn 2 inches from the edges of the page */
static box_t
mark_box (int symbol, int line_width, float character_height)
{
  box_t box = { 0, 0, 0, 0 };
  float width, height;

  open_new ("d.ps/VCPS");
  use_inches (&width, &height);
  cpgslw (line_width);
  cpgsch (character_height);
  cpgpt1 (2., 2., symbol);
  cpgclos ();
  CHECK (read_box ("d.ps", "%%BoundingBox:", 1, &box));
  return box;
}

/* Sizes that depend on the scale of the page, in points */
static void
check_marks (void)
{
  static const char *joined[] = { "linecap", "linejoin" };
  static const char *pages[] = { "r.svg", "r_2.svg" };
  /* the lower edge of the line is just above a whole number of points */
  const float x[] = { 2., 4. }, y[] = { 2.104, 2.104 };
  float width, height;
  int cap, page, i;
  box_t box = { 0, 0, 0, 0 };

  /* a horizontal line of width 40 is 0.2 inches thick, with round ends */
  open_new ("w.ps/VCPS");
  use_inches (&width, &height);
  cpgslw (40);
  cpgline (2, x, y);
  cpgclos ();
  CHECK (read_box ("w.ps", "%%BoundingBox:", 1, &box));
  CHECK (fits (box, 144 + 14.4, 14.4));

  /* every page has round ends and corners */
  unlink ("r_2.svg");
  open_new ("r.svg/SVG");
  for (page = 0; page < 2; page++)
    {
      cpgpage ();
      giza_get_line_cap (&cap);
      CHECK (cap == 1);
      draw_corner ();
    }
  cpgclos ();
  for (page = 0; page < 2; page++)
    for (i = 0; i < 2; i++)
      {
        char attribute[32], property[32];

        snprintf (attribute, sizeof (attribute), "%s=\"round\"", joined[i]);
        snprintf (property, sizeof (property), "%s:round", joined[i]);
        CHECK (count_in (pages[page], attribute) >= 1
               || count_in (pages[page], property) >= 1);
      }

  /* a dot is as wide as a line, and symbol 1 grows with the characters */
  CHECK (fits (mark_box (-1, 40, 1.), 14.4, 14.4));
  CHECK (fits (mark_box (1, 1, 20.), 17.28, 17.28));

  /* hatching at 45 degrees, 1/100 of the smaller side of the page apart */
  open_new ("h.svg/SVG");
  use_inches (&width, &height);
  cpgsfs (3);
  cpgshs (45., 10., 0.);
  cpgrect (1., 3., 1., 3.);
  cpgclos ();
  {
    char *svg = slurp ("h.svg");
    const char *path = svg;
    int lines = 0;

    /* the lines of the pattern are one path */
    while (path && (path = strstr (path, " d=\"M")))
      {
        const char *end = strchr (path + 4, '"');
        int moves = 0;

        for (; end && path < end; path++)
          moves += *path == 'M';
        lines = moves > lines ? moves : lines;
      }
    CHECK (lines >= 3 && lines <= 7);
    free (svg);
  }
}

/* Text and images are not redrawn as pictures of the page */
static void
check_contents (void)
{
  const float tr[] = { 0., 0.1, 0., 0., 0., 0.1 };
  float image[7 * 5];
  float width, height;
  char *ps;
  int i;

  for (i = 0; i < 7 * 5; i++)
    image[i] = i;

  open_new ("t.ps/CPS");
  use_inches (&width, &height);
  cpgptxt (2., 2., 0., 0., "Galaxy");
  cpgclos ();
  ps = slurp ("t.ps");
  CHECK (count (ps, "%%BeginResource: font") + count (ps, "/FontType") >= 1);
  CHECK (count (ps, "/ImageType") == 0);
  free (ps);

  open_new ("t.ps/CPS");
  use_inches (&width, &height);
  cpggray (image, 7, 5, 1, 7, 1, 5, 34., 0., tr);
  cpgclos ();
  ps = slurp ("t.ps");
  CHECK (count (ps, "/ImageType") == 1);
  CHECK (count (ps, "/Width 7") >= 1 && count (ps, "/Height 5") >= 1);
  free (ps);
}

/* The number after a word in some text, or 0 if it is not there */
static int
number_after (const char *text, const char *word)
{
  const char *place = text ? strstr (text, word) : NULL;

  return place ? atoi (place + strlen (word)) : 0;
}

/* An SVG file cannot have an image that is continued beyond its sides. Cairo makes a bitmap
 * of the area, which has 300 pixels to the inch. Before 1.17.6 it does not, and repeats the
 * image. */
static void
check_continued_image (void)
{
  const double image[4] = { 0., 0.3, 0.6, 1. };
  const double affine[6] = { 0.5, 0., 0., 0.5, 0., 0. };
  char *svg;

  open_new ("i.svg/SVG");
  cpgpap (8., 0.25);
  cpgsvp (0., 1., 0., 0.5);
  cpgswin (0., 1., 0., 1.);
  giza_render (2, 2, image, 0, 1, 0, 1, 0., 1., GIZA_EXTEND_PAD, GIZA_FILTER_NEAREST, affine);
  cpgclos ();
  svg = slurp ("i.svg");
  CHECK (svg != NULL && count (svg, "<image ") == 1);
  CHECK (abs (number_after (svg, " width=\"") - 576) <= 1);
#if CAIRO_VERSION >= CAIRO_VERSION_ENCODE(1, 17, 6)
  CHECK (abs (number_after (svg ? strstr (svg, "<image ") : NULL, " width=\"") - 2400) <= 2);
  CHECK (abs (number_after (svg ? strstr (svg, "<image ") : NULL, " height=\"") - 300) <= 2);
#endif
  free (svg);
}

/* Seconds of the processor for a page with some number of circles and no frame. It is the
 * shortest of some times, so that one during which the computer did something else does not
 * count. */
static double
time_of_circles (const char *device, int n)
{
  double shortest = HUGE_VAL;
  int repeat, i;

  for (repeat = 0; repeat < 3; repeat++)
    {
      const clock_t start = clock ();
      unsigned int place = 1;

      open_new (device);
      cpgsch (0.3f);
      for (i = 0; i < n; i++)
        {
          float x, y;

          place = place * 69069u + 1u;
          x = (float) (place >> 16) / 65536.f;
          place = place * 69069u + 1u;
          y = (float) (place >> 16) / 65536.f;
          cpgpt1 (x, y, 4);
        }
      cpgclos ();
      shortest = fmin (shortest, (double) (clock () - start) / CLOCKS_PER_SEC);
    }
  return shortest;
}

/* The time for a page goes with the number of its marks. With its square, four times as many
 * would take 16 times as long. */
static void
check_many_marks (void)
{
  static const char *devices[] = { "m.svg/SVG", "v.svg/VSVG", "m.ps/PS" };
  char *svg;
  size_t i;

  for (i = 0; i < sizeof (devices) / sizeof (devices[0]); i++)
    {
      const double few = time_of_circles (devices[i], 2500);
      const double many = time_of_circles (devices[i], 10000);

      if (many > 8. * few)
        {
          fprintf (stderr, "%s: 2500 circles take %.3f s, and 10000 take %.3f s\n", devices[i],
                   few, many);
          failures++;
        }
    }
  svg = slurp ("m.svg");
  CHECK (svg != NULL && count (svg, "<image ") == 0);
  free (svg);
}

static void
check_style (void)
{
  float x1, x2, y1, y2, ch;
  int style;

  giza_get_page_style (&style);
  CHECK (style == GIZA_PAGE_STYLE_PGPLOT);
  CHECK (giza_set_page_style (7) != 0);
  giza_get_page_style (&style);
  CHECK (style == GIZA_PAGE_STYLE_PGPLOT);

  /* the style is that of the next device, and an open one keeps its own */
  open_new ("k.svg/SVG");
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_GIZA) == 0);
  draw_corner ();
  cpgclos ();
  CHECK (count_in ("k.svg", "viewBox=\"0 0 756 561.6\"") == 1);
  CHECK (count_in (corner_box ("k.svg/SVG"), "viewBox=\"0 0 612 459\"") == 1);
  unlink ("giza.svg");
  corner_box ("/SVG");
  CHECK (exists ("giza.svg"));

  /* PGPAP in Giza's style: a width of 0 is an error, and gives 8 by 6 */
  open_new ("k.svg/SVG");
  cpgsch (2.);
  cpgpap (4., 1.5);
  cpgqvsz (1, &x1, &x2, &y1, &y2);
  CHECK (fabs (x2 - x1 - 4.) < 0.01 && fabs (y2 - y1 - 6.) < 0.01);
  cpgqch (&ch);
  CHECK (near (ch, 2.));
  cpgpap (0., 1.);
  cpgqvsz (1, &x1, &x2, &y1, &y2);
  CHECK (fabs (x2 - x1 - 8.) < 0.01 && fabs (y2 - y1 - 6.) < 0.01);
  cpgclos ();
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
}

int
main (void)
{
  static const char *variables[] = {
    "PGPLOT_PS_WIDTH", "PGPLOT_PS_HEIGHT", "PGPLOT_PS_HOFFSET",
    "PGPLOT_PS_VOFFSET", "PGPLOT_PS_BBOX"
  };
  size_t i;

  for (i = 0; i < sizeof (variables) / sizeof (variables[0]); i++)
    unsetenv (variables[i]);

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
  check_layout ();
  check_size ();
  check_paper ();
  check_paper_shape ();
  check_pages ();
  check_names ();
  check_failure ();
  CHECK (interleaved_boxes_match ("i.ps/CPS", "i.ps2/VCPS"));
  check_marks ();
  check_contents ();
  check_continued_image ();
  check_many_marks ();
  check_style ();
  return failures;
}
