! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgcons
! Test that PGCONT chooses the line style if the number of levels is positive,
! and dashes the contours at negative levels, but that PGCONS and PGCONB always
! draw in the current line style.
 implicit none
 integer, parameter :: n = 20
 real    :: image(n,n), tr(6), level(1)
 integer :: i, nfail

 do i = 1, n
    image(i,:) = -real(i)
 enddo
 tr = (/ 0., 1., 0., 0., 0., 1. /)
 level = -5.

 nfail = 0
 call check_dashed('pgcont', 1)
 call check_dashed('pgcons', 0)
 call check_dashed('pgconb', 0)

 if (nfail > 0) stop 1
 write(*,*) 'PGCONS test passed'

contains

 ! Draw a contour at a negative level, with the current line style solid, and
 ! check the number of dashed lines
 subroutine check_dashed(routine, expected)
  character(len=*), intent(in) :: routine
  integer,          intent(in) :: expected
  character(len=40)   :: filename
  character(len=1000) :: line
  integer :: dashed, ios, iunit

  filename = 'test-pgcons-'//routine//'.svg'
  call pgbeg(0, trim(filename)//'/svg', 1, 1)
  call pgenv(0., real(n), 0., real(n), 1, 0)
  call pgsls(1)
  select case (routine)
  case ('pgcont')
     call pgcont(image, n, n, 1, n, 1, n, level, 1, tr)
  case ('pgcons')
     call pgcons(image, n, n, 1, n, 1, n, level, 1, tr)
  case ('pgconb')
     call pgconb(image, n, n, 1, n, 1, n, level, 1, tr, -1000.)
  end select
  call pgend

  ! each line is one element, with its style before its coordinates
  dashed = 0
  open(newunit=iunit, file=filename, status='old', action='read')
  do
     read(iunit, '(a)', iostat=ios) line
     if (ios /= 0) exit
     if (index(line, 'stroke-dasharray') > 0) dashed = dashed + 1
  enddo
  close(iunit)

  if (dashed /= expected) then
     write(*,*) 'FAIL ', routine, ': ', dashed, ' dashed lines, expected ', expected
     nfail = nfail + 1
  endif
 end subroutine check_dashed

end program test_pgcons
