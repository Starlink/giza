! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgqpos
! Test that PGQPOS and PGDRAW follow the pen in Fortran: after lines, points, areas,
! text and PGERAS, and after a change of the viewport and the window.
 implicit none
 integer :: nfail

 nfail = 0
 call test_device('test-pgqpos.png/png')
 call test_device('test-pgqpos.svg/svg')
 if (nfail > 0) stop 1
 write(*,*) 'PGQPOS test passed'

contains

 subroutine test_device(device)
  character(len=*), intent(in) :: device
  real, parameter :: x(3) = (/1., 3., 6./), y(3) = (/1., 4., 2./)
  real :: xlen, ylen

  write(*,*) device
  call pgbeg(0, device, 1, 1)
  call pgpap(4., 0.75)
  call pgsvp(0.25, 0.75, 0.25, 0.75)
  call pgswin(0., 10., 0., 10.)

  call pgline(3, x, y)
  call check('PGLINE', 6., 2.)
  call pgdraw(8., 8.)
  call check('PGDRAW', 8., 8.)
  call pgpt(3, x, y, -1)
  call check('PGPT', 6., 2.)
  call pgrect(7., 4., 6., 3.)
  call check('PGRECT', 7., 6.)
  call pgpoly(3, x, y)
  call check('PGPOLY', 1., 1.)
  call pglen(4, 'text', xlen, ylen)
  call pgtext(2., 5., 'text  ')
  call check('PGTEXT', 2. + xlen, 5.)

  ! the pen stays where it is on the page
  call pgmove(5., 5.)
  call pgsvp(0.5, 1., 0.5, 1.)
  call check('PGSVP', 0., 0.)
  call pgswin(10., 20., 30., 40.)
  call check('PGSWIN', 10., 30.)
  call pgdraw(15., 35.)
  call check('PGDRAW after PGSWIN', 15., 35.)

  ! the lower left corner of the page
  call pgeras
  call check('PGERAS', 0., 20.)
  call pgend
 end subroutine test_device

 subroutine check(name, x, y)
  character(len=*), intent(in) :: name
  real, intent(in) :: x, y
  real :: xpen, ypen

  call pgqpos(xpen, ypen)
  if (abs(xpen - x) > 0.01 .or. abs(ypen - y) > 0.01) then
     write(*,*) 'FAILED: the pen after ', name, ' is at ', xpen, ypen, ' and not ', x, y
     nfail = nfail + 1
  endif
 end subroutine check

end program test_pgqpos
