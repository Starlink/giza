! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgdefaults
! Test the variables of PGPLOT that give what a program leaves open: PGPLOT_DEV
! and PGPLOT_TYPE for PGOPEN and PGBEG, and PGPLOT_ENVOPT for PGENV and for the
! routines that call it to start a page
 use, intrinsic :: iso_c_binding, only:c_char,c_int,c_null_char
 implicit none
 character(len=*), parameter :: file = 'test-pgdefaults.png', other = 'test-pgdefaults-2.png'
 ! a name that gives no type, and is not that of the program
 character(len=*), parameter :: plain = 'test-pgdefaults-3'
 character(len=*), parameter :: routines(4) = (/'PGHIST', 'PGFUNX', 'PGFUNY', 'PGFUNT'/)
 integer, external :: pgopen, pgbeg
 integer :: nfail, routine

 interface
    integer(kind=c_int) function setenv(name,value,overwrite) bind(C)
      import :: c_char, c_int
      character(kind=c_char), intent(in) :: name(*),value(*)
      integer(kind=c_int), intent(in), value :: overwrite
    end function setenv
 end interface

 nfail = 0
 call set('PGPLOT_DEV', file//'/PNG')
 call set('PGPLOT_TYPE', ' ')
 call set('PGPLOT_ENVOPT', ' ')

 call check('a blank name', pgopen(' ') > 0, file//'/PNG')
 call check('a blank name for PGBEG', pgbeg(0, ' ', 1, 1) == 1, file//'/PNG')
 call check('a name', pgopen(other//'/TPNG') > 0, other//'/TPNG')

 call set('PGPLOT_TYPE', 'VCPS')
 call check('a name without a type', pgopen(plain) > 0, plain//'/VCPS')

 call set('PGPLOT_ENVOPT', 'IV')
 call draw(file, 0, ' ')
 call draw(other, -2, 'BCNSTIV')
 if (.not. same_files()) call fail('PGENV has not the options of PGPLOT_ENVOPT')
 call draw(file, -1, ' ')
 call draw(other, -2, 'BC')
 if (.not. same_files()) call fail('PGENV has options for a box without numbers')

 do routine = 1, 4
    call draw_curve(file, routine, .true.)
    call draw_curve(other, routine, .false.)
    if (.not. same_files()) call fail(routines(routine)//' has not the options of PGPLOT_ENVOPT')
 enddo

 call remove(file)
 call remove(other)
 if (nfail > 0) stop 1
 write(*,*) 'test of the variables passed'

contains

 subroutine set(name, value)
  character(len=*), intent(in) :: name, value

  if (setenv(name//c_null_char, value//c_null_char, 1_c_int) /= 0) stop 2
 end subroutine set

 subroutine fail(text)
  character(len=*), intent(in) :: text

  write(*,*) 'FAIL ', text
  nfail = nfail + 1
 end subroutine fail

 ! Check the device that is open, and close it
 subroutine check(text, opened, expected)
  character(len=*), intent(in) :: text, expected
  logical, intent(in) :: opened
  character(len=100) :: name
  integer :: length

  name = ' '
  if (opened) then
     call pgqinf('DEV/TYPE', name, length)
     call pgclos
  endif
  if (name /= expected) call fail(text//' opens "'//trim(name)//'"')
 end subroutine check

 subroutine draw(name, axis, options)
  character(len=*), intent(in) :: name, options
  integer, intent(in) :: axis

  if (pgopen(name//'/PNG') <= 0) stop 3
  call pgenv(-1., 3., -2., 5., 0, axis)
  if (options /= ' ') call pgbox(options, 0., 0, options, 0., 0)
  call pgclos
 end subroutine draw

 ! A curve in the box that the routine draws, or in the same one from PGBOX
 subroutine draw_curve(name, routine, with_box)
  character(len=*), intent(in) :: name
  integer, intent(in) :: routine
  logical, intent(in) :: with_box
  real, parameter :: values(5) = (/1., 3., 3.5, 6., 8./)
  integer :: flag

  if (pgopen(name//'/PNG') <= 0) stop 3
  flag = 0
  if (.not. with_box) then
     flag = 1
     if (routine == 1) call pgenv(0., 10., 0., 5., 0, -2)
     if (routine == 2) call pgenv(-1., 2., -1., 1., 0, -2)
     if (routine == 3) call pgenv(-1., 1., -1., 2., 0, -2)
     if (routine == 4) call pgenv(-1., 1., -1., 1., 0, -2)
     call pgbox('BCNSTIV', 0., 0, 'BCNSTIV', 0., 0)
  endif
  if (routine == 1) call pghist(5, values, 0., 10., 5, flag)
  if (routine == 2) call pgfunx(constant, 4, -1., 2., flag)
  if (routine == 3) call pgfuny(constant, 4, -1., 2., flag)
  if (routine == 4) call pgfunt(constant, constant, 4, -1., 2., flag)
  call pgclos
 end subroutine draw_curve

 real function constant(x)
  real, intent(in) :: x

  constant = 0.*x
 end function constant

 logical function same_files()
  character(len=1) :: a, b
  integer :: status_a, status_b

  open(unit=11, file=file, access='stream', form='unformatted', status='old')
  open(unit=12, file=other, access='stream', form='unformatted', status='old')
  same_files = .true.
  do
     read(11, iostat=status_a) a
     read(12, iostat=status_b) b
     if (status_a /= 0 .or. status_b /= 0) exit
     if (a /= b) same_files = .false.
  enddo
  if ((status_a == 0) .neqv. (status_b == 0)) same_files = .false.
  close(11)
  close(12)
 end function same_files

 subroutine remove(name)
  character(len=*), intent(in) :: name

  open(unit=11, file=name, status='old')
  close(11, status='delete')
 end subroutine remove

end program test_pgdefaults
