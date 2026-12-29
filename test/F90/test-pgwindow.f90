! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgwindow
! Test that PGOPEN gives a window of the window program PGPLOT's page and the colors that the
! window was made with, in both styles of pages
 use, intrinsic :: iso_c_binding, only:c_int,c_char,c_null_char
 use giza, only:giza_set_page_style
 implicit none
 interface
    integer(kind=c_int) function setenv(name,value,overwrite) bind(C)
      use, intrinsic :: iso_c_binding, only:c_int,c_char
      character(kind=c_char), intent(in) :: name(*),value(*)
      integer(kind=c_int), value, intent(in) :: overwrite
    end function setenv
 end interface
 character(len=80) :: value
 integer :: length, style, pgopen, ierr
 external :: pgopen

 ierr = setenv('PGPLOT_BACKGROUND'//c_null_char, 'blue'//c_null_char, 1_c_int)
 ierr = setenv('PGPLOT_FOREGROUND'//c_null_char, 'yellow'//c_null_char, 1_c_int)
 do style=0,1
    ierr = giza_set_page_style(style)
    if (pgopen('colors/GWM') /= 1) stop 1
    call check_colors
    call pgqinf('DEV/TYPE', value, length)
    if (length /= 10 .or. value /= 'colors/GWM') stop 2
    ! the pairs of these can be nested, and one of the second kind too many is ignored
    call pgbbuf
    call pgbbuf
    call pgebuf
    call pgpage
    call pgebuf
    call pgebuf
    call pgclos
    ! the window has these colors, whatever is set when it is opened again
    ierr = setenv('PGPLOT_FOREGROUND'//c_null_char, 'red'//c_null_char, 1_c_int)
 enddo
 if (pgopen('/XSERVE') /= 1) stop 3
 call pgclos
 call pgqinf('WRITE ERROR', value, length)
 if (length /= 0) stop 4

 write(*,*) 'PGOPEN window test passed'

contains

 subroutine check_colors
  real :: rgb(3), x1, x2, y1, y2

  call pgqcr(0, rgb(1), rgb(2), rgb(3))
  if (any(rgb /= (/0., 0., 1./))) stop 5
  call pgqcr(1, rgb(1), rgb(2), rgb(3))
  if (any(rgb /= (/1., 1., 0./))) stop 6
  call pgqvsz(3, x1, x2, y1, y2)
  if (nint(x2) /= 780 .or. nint(y2) /= 512) stop 7
 end subroutine check_colors

end program test_pgwindow
