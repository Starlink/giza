! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgqinf
! Test that PGQINF says after PGEND whether a file could not be written, and which
! of the spare colors have been set. Also test the form of the time, and the question mark
! for what is not known.
 implicit none
 character(len=*), parameter :: name = 'test-pgqinf.pdf'
 character(len=80) :: value
 integer :: length, pgbeg
 external :: pgbeg

 call pgqinf('NOW', value, length)
 if (length /= 17 .or. value(3:3) /= '-' .or. value(7:7) /= '-' .or. value(12:12) /= ' ') stop 7
 if (index('Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec', value(4:6)) == 0) stop 8
 call pgqinf('TYPE', value, length)
 if (length /= 1 .or. value /= '?') stop 9
 call pgqinf('no item', value, length)
 if (length /= 1 .or. value /= '?') stop 10
 call pgqinf('State', value, length)
 if (length /= 6 .or. value /= 'CLOSED') stop 11

 if (pgbeg(0, '/null', 1, 1) /= 1) stop 5
 call pgscr(272, 0.2, 0.4, 0.6)
 call pgqinf('SPARE COLORS', value, length)
 if (length /= 11 .or. value /= '272 273 335') stop 6
 call pgend

 call execute_command_line('rm -rf '//name)
 if (pgbeg(0, name//'/pdf', 1, 1) /= 1) stop 1
 call draw_and_end
 call pgqinf('WRITE ERROR', value, length)
 if (length /= 0 .or. value /= ' ') stop 2

 ! a directory takes the name of the file after it has been checked
 call execute_command_line('rm -f '//name)
 if (pgbeg(0, name//'/pdf', 1, 1) /= 1) stop 3
 call execute_command_line('mkdir '//name)
 call draw_and_end
 call pgqinf('WRITE ERROR', value, length)
 call execute_command_line('rmdir '//name)
 if (length <= len(name) + 2 .or. index(value, name//': ') /= 1) stop 4

 write(*,*) 'PGQINF test passed'

contains

 subroutine draw_and_end
  call pgmove(0., 0.)
  call pgdraw(1., 1.)
  call pgend
 end subroutine draw_and_end

end program test_pgqinf
