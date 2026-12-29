! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgdefaults
! Test the variables of PGPLOT that give what a program leaves open: PGPLOT_DEV
! and PGPLOT_TYPE for PGOPEN and PGBEG, and PGPLOT_ENVOPT for PGENV
 use, intrinsic :: iso_c_binding, only:c_char,c_int,c_null_char
 implicit none
 character(len=*), parameter :: file = 'test-pgdefaults.png', other = 'test-pgdefaults-2.png'
 ! a name that gives no type, and is not that of the program
 character(len=*), parameter :: plain = 'test-pgdefaults-3'
 integer, external :: pgopen, pgbeg
 integer :: nfail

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
