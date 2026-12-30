! giza test program — see COPYING.LESSER in the top-level directory.
! This library is free software; redistribute under the terms of the
! GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
!
program test_pgpnts_symbols
! Test that PGPNTS draws the points for which there is no symbol with the first one, as
! pgpnts.f does. The picture is the same as that of single points with these symbols.
 implicit none
 integer, parameter :: n = 5
 integer, parameter :: symbols(n) = (/3, 7, 4, 6, 11/)
 integer :: nfail

 nfail = 0
 call check(2, (/3, 7, 3, 3, 3/))
 call check(0, (/3, 3, 3, 3, 3/))
 call check(n, symbols)
 if (nfail > 0) stop 1
 write(*,*) 'PGPNTS symbols test passed'

contains

 subroutine check(ns, expected)
  integer, intent(in) :: ns, expected(n)
  character(len=1), allocatable :: one(:), other(:)
  logical :: same

  call draw(ns, symbols, .false., one)
  call draw(ns, expected, .true., other)
  same = size(one) == size(other) .and. size(one) > 0
  if (same) same = all(one == other)
  if (.not. same) then
     write(*,*) 'FAILED: ', ns, ' symbols are not drawn as in PGPLOT'
     nfail = nfail + 1
  endif
 end subroutine check

 subroutine draw(ns, symbol, single, bytes)
  integer, intent(in) :: ns, symbol(n)
  logical, intent(in) :: single
  character(len=1), allocatable, intent(out) :: bytes(:)
  real, parameter :: x(n) = (/1., 3., 5., 7., 9./), y(n) = (/2., 8., 4., 6., 3./)
  character(len=*), parameter :: name = 'test-pgpnts-symbols.png'
  integer :: i, unit, length

  call pgbeg(0, name//'/png', 1, 1)
  call pgenv(0., 10., 0., 10., 0, 0)
  call pgsch(3.)
  if (single) then
     do i = 1, n
        call pgpt1(x(i), y(i), symbol(i))
     enddo
  else
     call pgpnts(n, x, y, symbol, ns)
  endif
  call pgend

  open(newunit=unit, file=name, access='stream', form='unformatted', status='old')
  inquire(unit=unit, size=length)
  allocate(bytes(length))
  read(unit) bytes
  close(unit)
 end subroutine draw

end program test_pgpnts_symbols
