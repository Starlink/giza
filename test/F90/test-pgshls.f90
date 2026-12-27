! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgshls
! Test the hues of PGSHLS, which has blue at 0, red at 120 and green at 240 degrees
 implicit none
 integer :: nfail

 nfail = 0
 call pgbeg(0, '/null', 1, 1)

 call check(0., 0.5, 1., 0., 0., 1.)
 call check(60., 0.5, 1., 1., 0., 1.)
 call check(120., 0.5, 1., 1., 0., 0.)
 call check(180., 0.5, 1., 1., 1., 0.)
 call check(240., 0.5, 1., 0., 1., 0.)
 call check(300., 0.5, 1., 0., 1., 1.)
 call check(360., 0.5, 1., 0., 0., 1.)
 call check(150., 0.5, 1., 1., 0.5, 0.)

 ! hues outside 0 to 360
 call check(480., 0.5, 1., 1., 0., 0.)
 call check(-240., 0.5, 1., 1., 0., 0.)
 call check(-600., 0.5, 1., 1., 0., 0.)
 call check(-1., 0.5, 1., 0., 1./60., 1.)

 ! other values of lightness and saturation
 call check(120., 0.7, 0.8, 0.94, 0.46, 0.46)
 call check(77., 1., 0., 1., 1., 1.)
 call check(77., 0.5, 0., 0.5, 0.5, 0.5)

 call pgend
 if (nfail > 0) stop 1
 write(*,*) 'PGSHLS test passed'

contains

 subroutine check(hue, lightness, saturation, red, green, blue)
  real, intent(in) :: hue, lightness, saturation, red, green, blue
  real :: r, g, b

  call pgshls(20, hue, lightness, saturation)
  call pgqcr(20, r, g, b)
  if (max(abs(r - red), abs(g - green), abs(b - blue)) > 1.e-5) then
     write(*,*) 'FAIL', hue, lightness, saturation, ' gives', r, g, b
     nfail = nfail + 1
  endif
 end subroutine check

end program test_pgshls
