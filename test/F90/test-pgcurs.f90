! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgcurs
! Test PGCURS, PGCURSE and PGBAND on a device without a cursor: they return 0 with a character
! of CHAR(0), and the position stays, as in PGPLOT
 implicit none
 character(len=1) :: key
 real :: x, y
 integer :: pgbeg, pgcurs, pgcurse, pgband
 external :: pgbeg, pgcurs, pgcurse, pgband

 if (pgbeg(0, '/null', 1, 1) /= 1) stop 1
 x = 2.
 y = 3.

 key = 'k'
 if (pgcurs(x, y, key) /= 0) stop 2
 if (key /= char(0) .or. x /= 2. .or. y /= 3.) stop 3

 key = 'k'
 if (pgcurse(x, y, key) /= 0) stop 4
 if (key /= char(0) .or. x /= 2. .or. y /= 3.) stop 5

 key = 'k'
 if (pgband(2, 1, 1., 1., x, y, key) /= 0) stop 6
 if (key /= char(0) .or. x /= 2. .or. y /= 3.) stop 7

 call pgend
 write(*,*) 'PGCURS test passed'

end program test_pgcurs
