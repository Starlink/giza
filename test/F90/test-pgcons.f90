! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgcons
! Test that PGCONT chooses the line style if the number of levels is positive,
! and dashes the contours at negative levels, but that PGCONS and PGCONB always
! draw in the current line style. Test also that the contours of PGCONS and PGCONB
! go straight from side to side of a cell, and that the elements beside a cell
! decide which of its corners are connected if a level crosses all of its sides.
 implicit none
 integer, parameter :: n = 20
 real,    parameter :: blank = -1000.
 real    :: image(n,n), bumps(6,6), tr(6), level(1)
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

 ! Two elements that touch at a corner, with a level that is above the mean of the
 ! cell between them. All elements around that cell are low
 bumps = 0.
 bumps(3,3) = 1.
 bumps(4,4) = 1.
 call check_loops('pgcont', 2, 2)
 call check_loops('pgcons', 1, 1)
 call check_loops('pgconb', 1, 1)

 ! a blank element opens the loop, but only that of PGCONB
 bumps(5,5) = blank
 call check_loops('pgcons', 1, 1)
 call check_loops('pgconb', 1, 0)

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

 ! Draw a contour of the two elements, and check the number of lines and how many of
 ! them are closed
 subroutine check_loops(routine, expected, expected_closed)
  character(len=*), intent(in) :: routine
  integer,          intent(in) :: expected, expected_closed
  character(len=40)   :: filename
  character(len=4000) :: line
  integer :: lines, closed, ios, iunit
  real, parameter :: high(1) = (/ 0.75 /)

  filename = 'test-pgcons-loops-'//routine//'.svg'
  call pgbeg(0, trim(filename)//'/svg', 1, 1)
  call pgpage
  call pgsvp(0.1, 0.9, 0.1, 0.9)
  call pgswin(0., 7., 0., 7.)
  select case (routine)
  case ('pgcont')
     call pgcont(bumps, 6, 6, 1, 6, 1, 6, high, 1, tr)
  case ('pgcons')
     call pgcons(bumps, 6, 6, 1, 6, 1, 6, high, 1, tr)
  case ('pgconb')
     call pgconb(bumps, 6, 6, 1, 6, 1, 6, high, 1, tr, blank)
  end select
  call pgend

  ! each line is one element, which ends with Z if the line is closed
  lines = 0
  closed = 0
  open(newunit=iunit, file=filename, status='old', action='read')
  do
     read(iunit, '(a)', iostat=ios) line
     if (ios /= 0) exit
     if (index(line, 'fill="none"') + index(line, 'fill:none;') == 0) cycle
     lines = lines + 1
     if (index(line, ' Z') > 0) closed = closed + 1
  enddo
  close(iunit)

  if (lines /= expected .or. closed /= expected_closed) then
     write(*,*) 'FAIL ', routine, ': ', lines, ' lines, ', closed, ' closed, expected ', &
        expected, ' and ', expected_closed
     nfail = nfail + 1
  endif
 end subroutine check_loops

end program test_pgcons
