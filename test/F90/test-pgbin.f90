! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgbin
! Test that PGBIN draws the same as PGLINE along the tops of the bins, with x
! at the center of each bin and at its edge.
 implicit none
 real, parameter :: x(4) = (/1., 2., 4., 8./), y(4) = (/3., 5., -2., 1./)
 real, parameter :: centered(5) = (/0.5, 1.5, 3., 6., 10./)
 real, parameter :: uncentered(5) = (/1., 2., 4., 8., 12./)
 integer :: nfail

 nfail = 0
 call check_bins(.true., centered, 'centered')
 call check_bins(.false., uncentered, 'uncentered')

 if (nfail > 0) stop 1
 write(*,*) 'PGBIN test passed'

contains

 subroutine check_bins(center, edges, name)
  logical, intent(in) :: center
  real, intent(in) :: edges(5)
  character(len=*), intent(in) :: name
  character(len=40) :: bins_file, line_file
  character(len=1000) :: line
  real :: line_x(8), line_y(8)
  integer :: i

  do i = 1, 4
     line_x(2*i-1:2*i) = edges(i:i+1)
     line_y(2*i-1:2*i) = y(i)
  enddo

  bins_file = 'test-pgbin-'//name//'.svg'
  call open_plot(bins_file)
  call pgbin(4, x, y, center)
  call pgend
  line_file = 'test-pgbin-'//name//'-line.svg'
  call open_plot(line_file)
  call pgline(8, line_x, line_y)
  call pgend

  line = dashed_line(line_file)
  if (line == ' ' .or. dashed_line(bins_file) /= line) then
     write(*,*) 'FAIL ', name, ' bins are not the line along their tops'
     nfail = nfail + 1
  endif
 end subroutine check_bins

 subroutine open_plot(file)
  character(len=*), intent(in) :: file

  call pgbeg(0, trim(file)//'/svg', 1, 1)
  call pgsvp(0.1, 0.9, 0.1, 0.9)
  call pgswin(0., 13., -4., 7.)
  call pgsls(2)
 end subroutine open_plot

 ! The element of a file for what was drawn with dashes, or blank if there is none.
 ! It has the coordinates of all the points.
 character(len=1000) function dashed_line(file)
  character(len=*), intent(in) :: file
  integer :: iunit, ios

  open(newunit=iunit, file=file, status='old', action='read')
  do
     read(iunit, '(a)', iostat=ios) dashed_line
     if (ios /= 0) dashed_line = ' '
     if (ios /= 0 .or. index(dashed_line, 'stroke-dasharray') > 0) exit
  enddo
  close(iunit)
 end function dashed_line

end program test_pgbin
