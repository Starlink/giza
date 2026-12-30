! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgfunctions
! Test the window of PGFUNX, PGFUNY and PGFUNT if they start a page: 5% of the range of the
! function is left on both sides of it, or 1 if it is constant.
 implicit none
 integer :: nfail

 nfail = 0
 if (pgopen_png('test-pgfunctions.png') <= 0) stop 2

 call pgfunx(parabola, 20, -1., 3., 0)
 call check('PGFUNX', -1., 3., -0.45, 9.45)
 call pgfuny(parabola, 20, -1., 3., 0)
 call check('PGFUNY', -0.45, 9.45, -1., 3.)
 call pgfunt(parabola, negative, 20, -1., 3., 0)
 call check('PGFUNT', -0.45, 9.45, -3.2, 1.2)

 call pgfunx(constant, 20, -1., 3., 0)
 call check('PGFUNX of a constant', -1., 3., 1., 3.)
 call pgfuny(constant, 20, -1., 3., 0)
 call check('PGFUNY of a constant', 1., 3., -1., 3.)
 call pgfunt(constant, constant, 20, -1., 3., 0)
 call check('PGFUNT of constants', 1., 3., 1., 3.)
 call pgclos

 open(unit=11, file='test-pgfunctions.png', status='old')
 close(11, status='delete')
 if (nfail > 0) stop 1
 write(*,*) 'test of functions passed'

contains

 integer function pgopen_png(name)
  character(len=*), intent(in) :: name
  integer, external :: pgopen

  pgopen_png = pgopen(name//'/PNG')
  if (pgopen_png > 0) call pgask(.false.)
 end function pgopen_png

 real function parabola(x)
  real, intent(in) :: x

  parabola = x**2
 end function parabola

 real function negative(x)
  real, intent(in) :: x

  negative = -x
 end function negative

 real function constant(x)
  real, intent(in) :: x

  constant = 2. + 0.*x
 end function constant

 subroutine check(name, x1, x2, y1, y2)
  character(len=*), intent(in) :: name
  real, intent(in) :: x1, x2, y1, y2
  real :: window(4)

  call pgqwin(window(1), window(2), window(3), window(4))
  if (any(abs(window - (/x1, x2, y1, y2/)) > 1.e-5)) then
     write(*,*) 'FAILED: ', name, ' has the window ', window
     nfail = nfail + 1
  endif
 end subroutine check

end program test_pgfunctions
