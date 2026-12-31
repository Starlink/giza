! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgtbox
! Test that PGTBOX draws the box of giza_box_time_float, whose limits are in single precision
! as those of PGSWIN are, and that giza_box_time of the module draws that of the C function.
! On all of these axes but the one from 0, in seconds, the two boxes differ: a limit is some
! seconds from a tick, and only the first box has a label for it.
 use, intrinsic :: iso_c_binding, only:c_char,c_double,c_float,c_int,c_null_char
 use giza, only:giza_box_time,giza_set_window
 implicit none
 character(len=*), parameter :: file = 'test-pgtbox.png', other = 'test-pgtbox-2.png'
 integer, parameter :: n = 4
 real, parameter :: first(n)    = (/0., 176424840., 75204900., 495946800./)
 real, parameter :: last(n)     = (/7200., 176427720., 75206100., 495918000./)
 real, parameter :: interval(n) = (/0., 0., 300., 3600./)
 integer, external :: pgopen
 integer :: i, nfail

 interface
    subroutine box_time_float(xopt,xtick,nxsub,yopt,ytick,nysub) bind(C,name="giza_box_time_float")
      import :: c_char, c_float, c_int
      character(kind=c_char), intent(in) :: xopt(*),yopt(*)
      real(kind=c_float), value, intent(in) :: xtick,ytick
      integer(kind=c_int), value, intent(in) :: nxsub,nysub
    end subroutine box_time_float

    subroutine box_time(xopt,xtick,nxsub,yopt,ytick,nysub) bind(C,name="giza_box_time")
      import :: c_char, c_double, c_int
      character(kind=c_char), intent(in) :: xopt(*),yopt(*)
      real(kind=c_double), value, intent(in) :: xtick,ytick
      integer(kind=c_int), value, intent(in) :: nxsub,nysub
    end subroutine box_time
 end interface

 nfail = 0
 do i = 1, n
    call start(file, i)
    call pgtbox('BNTSIZYH', interval(i), 0, 'BNTSIZYDV', interval(i), 0)
    call pgclos
    call start(other, i)
    call box_time_float('BNTSIZYH'//c_null_char, interval(i), 0_c_int, &
                        'BNTSIZYDV'//c_null_char, interval(i), 0_c_int)
    call pgclos
    if (.not. same_files()) then
       write(*,*) 'FAIL PGTBOX draws another box from ', first(i), ' to ', last(i)
       nfail = nfail + 1
    endif
 enddo

 ! the last limit is four seconds before a minute
 call start(file, 1)
 call giza_set_window(75204656.d0, 75204896.d0, 75204656.d0, 75204896.d0)
 call giza_box_time('BNTSIZYH', 60., 0, 'BNTSIZYDV', 60., 0)
 call pgclos
 call start(other, 1)
 call giza_set_window(75204656.d0, 75204896.d0, 75204656.d0, 75204896.d0)
 call box_time('BNTSIZYH'//c_null_char, 60._c_double, 0_c_int, &
               'BNTSIZYDV'//c_null_char, 60._c_double, 0_c_int)
 call pgclos
 if (.not. same_files()) then
    write(*,*) 'FAIL giza_box_time draws another box than the C function'
    nfail = nfail + 1
 endif

 call remove(file)
 call remove(other)
 if (nfail > 0) stop 1
 write(*,*) 'test of PGTBOX passed'

contains

 ! A page with axis i along both sides
 subroutine start(name, i)
  character(len=*), intent(in) :: name
  integer, intent(in) :: i

  if (pgopen(name//'/PNG') <= 0) stop 2
  call pgsvp(0.2, 0.8, 0.2, 0.8)
  call pgswin(first(i), last(i), first(i), last(i))
 end subroutine start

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

end program test_pgtbox
