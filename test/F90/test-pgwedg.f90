! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgwedg
! Test that PGWEDG draws on PGPLOT's pages what pgwedg.f does: the image that
! PGIMAG or PGGRAY makes of 100 values, with the same levels in the same order.
! It is the one of PGGRAY if there is only a letter for the edge. Neither of
! them draws anything if the range goes beyond the array
 use giza, only:giza_set_page_style,giza_page_style_pgplot
 implicit none
 character(len=*), parameter :: file = 'test-pgwedg.svg'
 integer :: nfail

 nfail = 0
 if (giza_set_page_style(giza_page_style_pgplot) /= 0) stop 2
 call check_bar('RI', 0., 1.)
 call check_bar('RI', 1., 0.)
 call check_bar('RG', 0., 1.)
 call check_bar('RG', 1., 0.)
 call check_bar('R', 0., 1.)
 call check_bar('R', 1., 0.)

 call check_range(2, 100, .true.)
 call check_range(3, 100, .false.)
 call check_range(2, 101, .false.)

 if (nfail > 0) stop 1
 write(*,*) 'PGWEDG test passed'

contains

 subroutine check_bar(side, fg, bg)
  character(len=*), intent(in) :: side
  real,             intent(in) :: fg, bg
  integer, parameter  :: n = 100
  real, parameter     :: tr(6) = (/ 0., 1., 0., 0., 0., 1. /)
  character(len=5000) :: bar, image, reversed
  real    :: values(1,n)
  integer :: i

  do i = 1, n
     values(1,i) = real(i - 1)/real(n - 1)
  enddo

  call open_page
  call pgwedg(side, 1., 4., fg, bg, ' ')
  call pgend
  call read_image(bar)

  call open_page
  if (side == 'RI') then
     call pgimag(values, 1, n, 1, 1, 1, n, fg, bg, tr)
  else
     call pggray(values, 1, n, 1, 1, 1, n, fg, bg, tr)
  endif
  call pgend
  call read_image(image)

  call open_page
  call pgwedg(side, 1., 4., bg, fg, ' ')
  call pgend
  call read_image(reversed)

  if (bar == ' ' .or. bar /= image .or. bar == reversed) then
     write(*,*) 'FAIL ', side, ' with foreground ', fg, ' and background ', bg
     nfail = nfail + 1
  endif
 end subroutine check_bar

 ! Whether there is an image of the elements up to (I2,J2) of an array of 2 by 100
 subroutine check_range(i2, j2, is_drawn)
  integer, intent(in) :: i2, j2
  logical, intent(in) :: is_drawn
  real, parameter     :: tr(6) = (/ 0., 1., 0., 0., 0., 1. /)
  character(len=5000) :: image, gray
  ! more elements than the array is said to have
  real    :: values(3*101)
  integer :: i

  values = (/ (real(i), i = 1, size(values)) /)
  call open_page
  call pgimag(values, 2, 100, 1, i2, 1, j2, 0., 300., tr)
  call pgend
  call read_image(image)

  call open_page
  call pggray(values, 2, 100, 1, i2, 1, j2, 0., 300., tr)
  call pgend
  call read_image(gray)

  if (((image /= ' ') .neqv. is_drawn) .or. ((gray /= ' ') .neqv. is_drawn)) then
     write(*,*) 'FAIL range up to ', i2, ' and ', j2
     nfail = nfail + 1
  endif
 end subroutine check_range

 subroutine open_page
  integer, external :: pgopen

  if (pgopen(file//'/SVG') <= 0) stop 3
  ! colors that PGGRAY does not have
  call pgctab((/ 0., 1. /), (/ 1., 0. /), (/ 0., 1. /), (/ 1., 1. /), 2, 1., 0.5)
  call pgsvp(0.2, 0.7, 0.2, 0.8)
  call pgswin(0.5, 1.5, 0.5, 100.5)
  ! a page without anything on it leaves the file as it is
  call pgmove(0.5, 0.5)
  call pgdraw(1.5, 0.5)
 end subroutine open_page

 ! The pixels of the only image in the file, as they are written there
 subroutine read_image(pixels)
  character(len=*), intent(out) :: pixels
  character(len=5000) :: line
  integer :: ios, iunit, start

  pixels = ' '
  open(newunit=iunit, file=file, status='old', action='read')
  do
     read(iunit, '(a)', iostat=ios) line
     if (ios /= 0) exit
     start = index(line, 'data:image/png;base64,')
     if (start > 0) pixels = line(start:start + index(line(start:), '"') - 1)
  enddo
  close(iunit)
 end subroutine read_image

end program test_pgwedg
