! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgqvp
! Test that PGQVP measures the viewport from the bottom left corner in all
! units. The viewports are not centred on the page, because the distances from
! the top and from the bottom would then be the same.
 implicit none
 integer :: nfail

 nfail = 0
 call test_device('test-pgqvp.png/png')
 call test_device('test-pgqvp.pdf/pdf')
 call test_device('test-pgqvp.ps/cps')

 if (nfail > 0) stop 1
 write(*,*) 'PGQVP test passed'

contains

 subroutine test_device(device)
  character(len=*), intent(in) :: device
  integer :: i

  write(*,*) device
  call pgbeg(0, device, 1, 1)
  call pgpap(8., 0.5)
  call pgpage

  call pgsvp(0.1, 0.4, 0.6, 0.9)
  do i = 1, 3
     call check_units(i, 0.1, 0.4, 0.6, 0.9)
  enddo

  call pgsvp(0.2, 0.9, 0.1, 0.3)
  do i = 1, 3
     call check_units(i, 0.2, 0.9, 0.1, 0.3)
  enddo

  ! a viewport set in inches is returned unchanged
  call pgvsiz(1., 3., 2.5, 3.5)
  call check_viewport('pgvsiz', 1, 1., 3., 2.5, 3.5)
  call pgend
 end subroutine test_device

 subroutine check_units(units, x1, x2, y1, y2)
  integer, intent(in) :: units
  real,    intent(in) :: x1, x2, y1, y2
  character(len=8) :: label
  real :: xmin, xmax, ymin, ymax

  call pgqvsz(units, xmin, xmax, ymin, ymax)
  write(label,'(a,i1)') 'units ', units
  call check_viewport(trim(label), units, x1*xmax, x2*xmax, y1*ymax, y2*ymax)
 end subroutine check_units

 subroutine check_viewport(label, units, x1, x2, y1, y2)
  character(len=*), intent(in) :: label
  integer,          intent(in) :: units
  real,             intent(in) :: x1, x2, y1, y2
  real :: got(4), expected(4)

  call pgqvp(units, got(1), got(2), got(3), got(4))
  expected = (/x1, x2, y1, y2/)
  if (any(abs(got - expected) > 0.005*maxval(expected))) then
     write(*,*) 'FAIL ', label, ': got ', got, ' expected ', expected
     nfail = nfail + 1
  endif
 end subroutine check_viewport

end program test_pgqvp
