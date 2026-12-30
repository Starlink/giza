! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgrnd
! Test the round numbers of PGRND, and the numbers of minor intervals that go with them,
! and the same from giza_round in both precisions
 use giza, only:giza_round
 implicit none
 real, parameter :: x(8) = (/0.7, 1., 3., 13., 0.03, -4.5, 0., 1.5e6/)
 real, parameter :: rounded(8) = (/1., 2., 5., 20., 0.05, -5., 0., 2.e6/)
 integer, parameter :: nsub(8) = (/5, 2, 5, 2, 5, 5, 2, 2/)
 real, external :: pgrnd
 integer :: i, n, nfail

 nfail = 0
 do i = 1, 8
    n = -1
    call check('PGRND', pgrnd(x(i), n))
    n = -1
    call check('giza_round in single precision', giza_round(x(i), n))
    n = -1
    call check('giza_round in double precision', real(giza_round(real(x(i), kind(1.d0)), n)))
 enddo
 if (nfail > 0) stop 1
 write(*,*) 'PGRND test passed'

contains

 subroutine check(name, found)
  character(len=*), intent(in) :: name
  real, intent(in) :: found

  if (abs(found - rounded(i)) > 1.e-5*abs(rounded(i)) .or. n /= nsub(i)) then
     write(*,*) 'FAILED: ', name, ' of ', x(i), ': ', found, ' with ', n, &
                ' intervals and not ', rounded(i), ' with ', nsub(i)
     nfail = nfail + 1
  endif
 end subroutine check

end program test_pgrnd
