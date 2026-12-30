! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pghist_arguments
! Test that PGHIST without data, without a range or without bins does nothing, as pghist.f:
! it does not start a page, and the window and the pen stay. A histogram that can be drawn
! moves the pen to the upper end of the range.
 implicit none
 real, parameter :: values(5) = (/1., 3., 3.5, 6., 8./)
 integer :: nfail, flag

 nfail = 0
 call pgbeg(0, 'test-pghist-arguments.png/png', 1, 1)
 call pgask(.false.)
 call pgenv(0., 10., 0., 4., 0, 0)
 do flag = 0, 5
    call pgmove(2., 1.)
    call pghist(0, values, 0., 10., 5, flag)
    call check('no data', flag, 2., 1.)
    call pghist(5, values, 3., 3., 5, flag)
    call check('no range', flag, 2., 1.)
    call pghist(5, values, 10., 0., 5, flag)
    call check('a reversed range', flag, 2., 1.)
    call pghist(5, values, 0., 10., 0, flag)
    call check('no bins', flag, 2., 1.)
 enddo
 call pghist(5, values, 0., 10., 5, 1)
 call check('all arguments', 1, 10., 0.)
 call pgend
 if (nfail > 0) stop 1
 write(*,*) 'PGHIST arguments test passed'

contains

 subroutine check(name, option, x, y)
  character(len=*), intent(in) :: name
  integer, intent(in) :: option
  real, intent(in) :: x, y
  real :: x1, x2, y1, y2, xpen, ypen

  call pgqwin(x1, x2, y1, y2)
  call pgqpos(xpen, ypen)
  if (max(abs(x1), abs(x2 - 10.), abs(y1), abs(y2 - 4.)) > 0. &
      .or. max(abs(xpen - x), abs(ypen - y)) > 0.001) then
     write(*,*) 'FAILED: ', name, ', option ', option, ': window ', x1, x2, y1, y2, &
                ' pen ', xpen, ypen
     nfail = nfail + 1
  endif
 end subroutine check

end program test_pghist_arguments
