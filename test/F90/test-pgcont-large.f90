! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgcont_large
! Test that PGCONT and PGCONB can contour an array that is too large to be
! copied to the stack.
 implicit none
 integer, parameter :: n = 3000
 real,    parameter :: blank = -1000.
 real, allocatable  :: image(:,:)
 real    :: tr(6), levels(3)
 integer :: i, j

 allocate(image(n,n))
 do j = 1, n
    do i = 1, n
       image(i,j) = sin(0.004*real(i))*cos(0.004*real(j))
    enddo
 enddo

 tr = (/ 0., 1., 0., 0., 0., 1. /)
 levels = (/ -0.5, 0.1, 0.5 /)

 call pgbeg(0, 'test-pgcont-large.pdf/PDF', 1, 1)
 call pgenv(0., real(n+1), 0., real(n+1), 1, 0)
 call pgcont(image, n, n, 1, n, 1, n, levels, 3, tr)

 image(n/2,:) = blank
 call pgenv(0., real(n+1), 0., real(n+1), 1, 0)
 call pgconb(image, n, n, 1, n, 1, n, levels, 3, tr, blank)
 call pgend

 deallocate(image)
 write(*,*) 'Contours of a large array drawn'

end program test_pgcont_large
