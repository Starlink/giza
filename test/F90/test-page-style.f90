!
! The style of page, set from Fortran: the names that PGOPEN gives to files,
! the size of the view surface, the changes that PGPAP makes, the colors that
! PGOPEN and PGSCRN set, and the numbers of fonts
!
program test_page_style
 use giza, only:giza_set_page_style,giza_get_page_style,giza_page_style_giza,giza_page_style_pgplot
 implicit none
 integer :: nfail, ierr, style

 nfail = 0
 call set_variable('PGPLOT_PS_COLOR', ' ')
 call set_variable('PGPLOT_BACKGROUND', ' ')
 call set_variable('PGPLOT_FOREGROUND', ' ')
 call set_variable('PGPLOT_PS_FONT', ' ')

 ierr = giza_set_page_style(giza_page_style_pgplot)
 call check(ierr == 0, 'set PGPLOT style')
 call giza_get_page_style(style)
 call check(style == giza_page_style_pgplot, 'get PGPLOT style')
 call check_page('/CPS', 'pgplot.ps', 10.5, 7.8)
 call check_page('page-style-a.ps/VCPS', 'page-style-a.ps', 7.8, 10.5)
 call check_paper(0., 0.5, 10.5, 5.25, 1.)
 call check_paper(0., 1., 7.8, 7.8, 1.)
 call check_paper(0., 2., 3.9, 7.8, 1.)
 call check_paper(4., 1.5, 4., 6., 1.)
 call check_paper(-1., 1., 10.5, 7.8, 2.)    ! ignored
 call check_paper(4., 0., 10.5, 7.8, 2.)
 call check_line_styles
 call check_line_width(1, 1., 1)
 call check_line_width(4, 4., 4)
 call check_line_width(201, 201., 201)
 call check_line_width(0, 1., 1)       ! invalid
 call check_line_width(202, 1., 1)
 call check_colours('page-style-d.ps/CPS', (/1., 0./), (/1., 0., 0./), 0.33)
 call check_colours('page-style-d.ps/PS', (/1., 0./), (/0., 0., 0./), 0.33)
 call check_colours('test-page-style.svg/SVG', (/1., 0./), (/1., 0., 0./), 0.33)
 call check_colours('page-style-d.png/PNG', (/0., 1./), (/1., 0., 0./), 0.333)
 call set_variable('PGPLOT_BACKGROUND', 'Black')
 call set_variable('PGPLOT_FOREGROUND', 'WHITE')
 call check_colours('page-style-d.ps/CPS', (/0., 1./), (/1., 0., 0./), 0.33)
 call set_variable('PGPLOT_BACKGROUND', ' ')
 call set_variable('PGPLOT_FOREGROUND', ' ')
 call check_names(.true.)
 call check_fonts(' ', 'Times')
 call check_fonts('no', 'Times')
 call check_fonts('Courier', 'Courier')

 ierr = giza_set_page_style(giza_page_style_giza)
 call check(ierr == 0, 'set Giza style')
 call giza_get_page_style(style)
 call check(style == giza_page_style_giza, 'get Giza style')
 call check_page('/CPS', 'giza.ps', 8.5, 6.375)
 call check_page('page-style-b/VCPS', 'page-style-b.ps', 6.375, 8.5)
 call check_paper(4., 1.5, 4., 6., 2.)
 call check_paper(0., 1., 8., 6., 2.)
 call check_line_width(1, 1., 2)
 call check_line_width(4, 2.5, 5)
 call check_names(.false.)

 ! an unknown style is refused
 ierr = giza_set_page_style(99)
 call check(ierr /= 0, 'refuse a style')
 call giza_get_page_style(style)
 call check(style == giza_page_style_giza, 'keep the style')

 if (nfail > 0) then
    print*,'test-page-style: ',nfail,' checks failed'
    stop 1
 endif

contains

 subroutine check(ok, what)
  logical, intent(in) :: ok
  character(len=*), intent(in) :: what

  if (ok) return
  print*,'check failed: ',what
  nfail = nfail + 1

 end subroutine check

 ! start a page on a device, whose file and size in inches are given
 subroutine check_page(device, file, width, height)
  character(len=*), intent(in) :: device, file
  real, intent(in) :: width, height
  integer, external :: PGOPEN
  integer :: unit, ios
  real :: x1, x2, y1, y2
  logical :: there

  open(newunit=unit, file=file, status='old', iostat=ios)
  if (ios == 0) close(unit, status='delete')

  if (PGOPEN(device) <= 0) then
     call check(.false., 'open '//device)
     return
  endif
  call PGQVSZ(1, x1, x2, y1, y2)
  call check(abs(x2 - x1 - width) < 0.001, 'width of '//device)
  call check(abs(y2 - y1 - height) < 0.001, 'height of '//device)
  call PGPAGE
  call PGCLOS

  inquire(file=file, exist=there)
  call check(there, 'file '//file)

 end subroutine check_page

 ! PGPAP, and the size in inches and character height after it. When the
 ! height is 1 the viewport is the standard one.
 subroutine check_paper(paper_width, aspect, width, height, ch)
  real, intent(in) :: paper_width, aspect, width, height, ch
  integer, external :: PGOPEN
  real :: x1, x2, y1, y2, size, before(4), after(4)
  character(len=40) :: what

  write(what, '(a,f5.1,a,f5.1)') ' of PGPAP', paper_width, ',', aspect
  if (PGOPEN('page-style-c.ps/CPS') <= 0) then
     call check(.false., 'open'//what)
     return
  endif
  call PGSCH(2.)
  call PGSVP(0.2, 0.3, 0.4, 0.5)
  call PGPAP(paper_width, aspect)
  call PGQVSZ(1, x1, x2, y1, y2)
  call check(abs(x2 - x1 - width) < 0.01, 'width'//what)
  call check(abs(y2 - y1 - height) < 0.01, 'height'//what)
  call PGQCH(size)
  call check(abs(size - ch) < 0.001, 'character height'//what)

  call PGQVP(0, before(1), before(2), before(3), before(4))
  if (ch < 1.5) then
     call PGSCH(1.)
     call PGVSTD
     call PGQVP(0, after(1), after(2), after(3), after(4))
  else
     after = (/0.2, 0.3, 0.4, 0.5/)
  endif
  call check(all(abs(after - before) < 0.001), 'viewport'//what)
  call PGCLOS

 end subroutine check_paper

 ! PGQLS returns the number that was given to PGSLS
 subroutine check_line_styles
  integer, external :: PGOPEN
  integer :: i, ls

  if (PGOPEN('page-style-d.ps/CPS') <= 0) then
     call check(.false., 'open for line styles')
     return
  endif
  do i=1,5
     call PGSLS(i)
     call PGQLS(ls)
     call check(ls == i, 'line style')
  enddo
  call PGCLOS

 end subroutine check_line_styles

 ! PGSLW, the width that Giza has after it, and what PGQLW returns
 subroutine check_line_width(lw, width, returned)
  use giza, only:giza_get_line_width
  integer, intent(in) :: lw, returned
  real, intent(in) :: width
  integer, external :: PGOPEN
  integer :: lw_out
  real :: giza_lw

  if (PGOPEN('page-style-d.ps/CPS') <= 0) then
     call check(.false., 'open for line width')
     return
  endif
  call PGSLW(lw)
  call giza_get_line_width(giza_lw)
  call PGQLW(lw_out)
  call PGCLOS
  call check(abs(giza_lw - width) < 1.e-6, 'line width')
  call check(lw_out == returned, 'line width returned')

 end subroutine check_line_width

 ! the levels of colors 0 and 1, which are grays, color 2, and the level of 14
 subroutine check_colours(device, levels, red, dark)
  character(len=*), intent(in) :: device
  real, intent(in) :: levels(2), red(3), dark
  integer, external :: PGOPEN
  real :: rgb(3)
  integer :: i

  if (PGOPEN(device) <= 0) then
     call check(.false., 'open '//device)
     return
  endif
  do i=0,1
     call PGQCR(i, rgb(1), rgb(2), rgb(3))
     call check(all(abs(rgb - levels(i+1)) < 1.e-5), 'color 0 or 1 of '//device)
  enddo
  call PGQCR(2, rgb(1), rgb(2), rgb(3))
  call check(all(abs(rgb - red) < 1.e-5), 'color 2 of '//device)
  call PGQCR(14, rgb(1), rgb(2), rgb(3))
  call check(all(abs(rgb - dark) < 1.e-5), 'color 14 of '//device)
  call PGCLOS

 end subroutine check_colours

 subroutine set_variable(name, value)
  use, intrinsic :: iso_c_binding, only:c_int,c_char,c_null_char
  character(len=*), intent(in) :: name, value
  integer(kind=c_int) :: ierr
  interface
     integer(kind=c_int) function setenv(name, value, overwrite) bind(C)
      import :: c_int, c_char
      character(kind=c_char), dimension(*), intent(in) :: name, value
      integer(kind=c_int), value :: overwrite
     end function setenv
  end interface

  ierr = setenv(name//c_null_char, value//c_null_char, 1_c_int)
  call check(ierr == 0, 'set '//name)

 end subroutine set_variable

 ! PGSCRN with names that are padded with blanks. PGPLOT's file of names is
 ! used only on its pages.
 subroutine check_names(pgplot)
  logical, intent(in) :: pgplot
  integer, external :: PGOPEN
  character(len=40) :: name
  real :: r, g, b
  integer :: unit, ier

  open(newunit=unit, file='test-page-style.txt', status='replace')
  write(unit, '(a)') ' 51 102 204 Two Words', ' 51  51  51 red'
  close(unit)
  call set_variable('PGPLOT_RGB', 'test-page-style.txt')

  if (PGOPEN('page-style-d.ps/CPS') <= 0) then
     call check(.false., 'open for names')
     return
  endif
  name = 'Red'
  call PGSCRN(20, name, ier)
  call PGQCR(20, r, g, b)
  call check(ier == 0, 'known name')
  call check(abs(r - merge(0.2, 1., pgplot)) < 1.e-5, 'red')
  name = 'two words'
  call PGSCRN(20, name, ier)
  call check(ier == merge(0, 1, pgplot), 'name with a blank in it')
  call PGQCR(20, r, g, b)
  if (pgplot) call check(all(abs((/r, g, b/) - (/0.2, 0.4, 0.8/)) < 1.e-5), &
                         'color with a blank in its name')
  name = 'no such color'
  call PGSCRN(20, name, ier)
  call check(ier == 1, 'unknown name')
  call PGCLOS

  open(newunit=unit, file='test-page-style.txt')
  close(unit, status='delete')

 end subroutine check_names

 ! PGQCF returns the number of the font: 1 for a new device, and then that given
 ! to PGSCF, or 1 if there is no such font. PGPLOT_PS_FONT does not change it, and
 ! is the family of font 2 if that is installed.
 subroutine check_fonts(variable, family)
  use, intrinsic :: iso_c_binding, only:c_int,c_char
  character(len=*), intent(in) :: variable, family
  integer, external :: PGOPEN
  integer, parameter :: given(6) = (/2, 3, 4, 1, 5, 0/)
  integer, parameter :: returned(6) = (/2, 3, 4, 1, 1, 1/)
  character(len=20) :: name
  integer :: i, font
  interface
     subroutine giza_get_font(font, n) bind(C)
      import :: c_int, c_char
      character(kind=c_char), dimension(*), intent(inout) :: font
      integer(kind=c_int), value :: n
     end subroutine giza_get_font
  end interface

  call set_variable('PGPLOT_PS_FONT', variable)
  if (PGOPEN('page-style-d.ps/CPS') <= 0) then
     call check(.false., 'open for fonts')
     return
  endif
  call PGQCF(font)
  call check(font == 1, 'first font with '//variable)
  do i=1,size(given)
     call PGSCF(given(i))
     call PGQCF(font)
     call check(font == returned(i), 'font returned with '//variable)
  enddo
  call PGSCF(2)
  name = ' '
  call giza_get_font(name, len(name, kind=c_int))
  call check(same_letters(name, family) .or. same_letters(name, 'Times'), &
             'family with '//variable)
  call PGSAVE
  call PGSCF(3)
  call PGUNSA
  call PGQCF(font)
  call check(font == 2, 'font after PGUNSA with '//variable)
  call PGCLOS
  call set_variable('PGPLOT_PS_FONT', ' ')

 end subroutine check_fonts

 ! whether a name begins with another, in letters of either case
 logical function same_letters(name, start)
  character(len=*), intent(in) :: name, start
  integer :: i

  same_letters = len(name) >= len(start)
  do i=1,min(len(name), len(start))
     if (ior(iachar(name(i:i)), 32) /= ior(iachar(start(i:i)), 32)) same_letters = .false.
  enddo

 end function same_letters

end program test_page_style
